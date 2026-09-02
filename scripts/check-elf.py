#!/usr/bin/env python3
"""
Static validation of the M4 firmware ELF against the STM32MP15 remoteproc
contract. Catches at build time the mistakes that otherwise show up as a silent
"remoteproc0: failed to load" or a coprocessor that starts and immediately
hard faults.

Checks:
  1. Every PT_LOAD segment's p_paddr lies inside a device tree carveout.
     rproc_elf_load_segments() copies to p_paddr, not p_vaddr.
  2. .resource_table has VMA == LMA and is covered by a PT_LOAD.
     rproc_elf_find_loaded_rsc_table() matches the section header's sh_addr
     against loaded segments, so a section whose runtime address differs from
     its load address is simply not found.
  3. The resource table decodes cleanly and its offsets point at the entries
     it claims.
  4. The vector table is at address 0 (the M4 boots with VTOR == 0), the
     initial stack pointer is inside MCU SRAM, and the reset vector has the
     Thumb bit set.

Standalone: no pyelftools, no other dependencies.
"""

import struct
import sys

# From stm32mp151.dtsi. Addresses are in the M4's view, which is what both the
# linker script and the loader's p_paddr use.
CARVEOUTS = [
    ("RETRAM", 0x00000000, 0x10000),
    ("MCUSRAM", 0x10000000, 0x40000),
]

# Regions the firmware must NOT claim: Linux owns them.
LINUX_OWNED = [
    ("vdev0vring0", 0x10040000, 0x1000),
    ("vdev0vring1", 0x10041000, 0x1000),
    ("vdev0buffer", 0x10042000, 0x4000),
]

PT_LOAD = 1

RSC_TYPES = {0: "CARVEOUT", 1: "DEVMEM", 2: "TRACE", 3: "VDEV"}


class Elf:
    def __init__(self, data):
        self.data = data
        if data[:4] != b"\x7fELF":
            raise ValueError("not an ELF file")
        if data[4] != 1:
            raise ValueError("expected a 32-bit ELF")
        if data[5] != 1:
            raise ValueError("expected a little-endian ELF")

        (
            self.e_type,
            self.e_machine,
            _version,
            self.e_entry,
            self.e_phoff,
            self.e_shoff,
            _flags,
            _ehsize,
            self.e_phentsize,
            self.e_phnum,
            self.e_shentsize,
            self.e_shnum,
            self.e_shstrndx,
        ) = struct.unpack_from("<HHIIIIIHHHHHH", data, 16)

        if self.e_machine != 40:
            raise ValueError("expected EM_ARM (40), got %d" % self.e_machine)

        self.segments = []
        for i in range(self.e_phnum):
            off = self.e_phoff + i * self.e_phentsize
            p = dict(
                zip(
                    ("type", "offset", "vaddr", "paddr", "filesz", "memsz",
                     "flags", "align"),
                    struct.unpack_from("<IIIIIIII", data, off),
                )
            )
            self.segments.append(p)

        raw_sections = []
        for i in range(self.e_shnum):
            off = self.e_shoff + i * self.e_shentsize
            s = dict(
                zip(
                    ("name_off", "type", "flags", "addr", "offset", "size",
                     "link", "info", "addralign", "entsize"),
                    struct.unpack_from("<IIIIIIIIII", data, off),
                )
            )
            raw_sections.append(s)

        strtab = raw_sections[self.e_shstrndx]
        self.sections = {}
        for s in raw_sections:
            base = strtab["offset"] + s["name_off"]
            end = data.index(b"\0", base)
            s["name"] = data[base:end].decode("ascii", "replace")
            self.sections[s["name"]] = s

    def section_bytes(self, name):
        s = self.sections[name]
        if s["type"] == 8:  # SHT_NOBITS
            return b"\0" * s["size"]
        return self.data[s["offset"]:s["offset"] + s["size"]]


def region_of(addr, size, regions):
    for name, base, length in regions:
        if addr >= base and addr + size <= base + length:
            return name
    return None


def overlaps(addr, size, regions):
    hits = []
    for name, base, length in regions:
        if addr < base + length and base < addr + size:
            hits.append(name)
    return hits


def check_segments(elf, errors):
    print("Program headers (loader uses p_paddr):")
    seen_load = False

    for seg in elf.segments:
        if seg["type"] != PT_LOAD:
            continue
        if seg["memsz"] == 0:
            continue

        seen_load = True
        region = region_of(seg["paddr"], seg["memsz"], CARVEOUTS)
        clash = overlaps(seg["paddr"], seg["memsz"], LINUX_OWNED)

        print(
            "  paddr=0x%08x vaddr=0x%08x filesz=%-7d memsz=%-7d %s"
            % (seg["paddr"], seg["vaddr"], seg["filesz"], seg["memsz"],
               region or "OUTSIDE ANY CARVEOUT")
        )

        if region is None:
            errors.append(
                "PT_LOAD at paddr 0x%08x size %d is outside every device tree "
                "carveout; remoteproc will refuse to load it"
                % (seg["paddr"], seg["memsz"])
            )
        if clash:
            errors.append(
                "PT_LOAD at paddr 0x%08x size %d overlaps Linux-owned %s"
                % (seg["paddr"], seg["memsz"], ", ".join(clash))
            )

    if not seen_load:
        errors.append("no loadable segments found")


def check_vectors(elf, errors):
    if ".isr_vector" not in elf.sections:
        errors.append("no .isr_vector section")
        return

    sec = elf.sections[".isr_vector"]
    if sec["addr"] != 0:
        errors.append(
            ".isr_vector is at 0x%08x, but the M4 boots with VTOR == 0"
            % sec["addr"]
        )

    data = elf.section_bytes(".isr_vector")
    expected = (16 + 150) * 4
    if len(data) < expected:
        errors.append(
            ".isr_vector is %d bytes, expected %d (16 system + 150 external)"
            % (len(data), expected)
        )
        return

    sp, reset = struct.unpack_from("<II", data, 0)
    print("\nVector table:")
    print("  initial SP  = 0x%08x" % sp)
    print("  reset       = 0x%08x" % reset)

    if region_of(sp - 4, 4, CARVEOUTS) != "MCUSRAM":
        errors.append("initial stack pointer 0x%08x is not in MCU SRAM" % sp)
    if reset & 1 == 0:
        errors.append(
            "reset vector 0x%08x has the Thumb bit clear; the M4 will fault"
            % reset
        )

    ipcc_rx = struct.unpack_from("<I", data, (16 + 103) * 4)[0]
    ipcc_tx = struct.unpack_from("<I", data, (16 + 104) * 4)[0]
    print("  IPCC_RX1 (103) = 0x%08x" % ipcc_rx)
    print("  IPCC_TX1 (104) = 0x%08x" % ipcc_tx)
    if ipcc_rx == 0:
        errors.append("IPCC_RX1 vector is null")

    nulls = 0
    for i in range(16, 16 + 150):
        if struct.unpack_from("<I", data, i * 4)[0] == 0:
            nulls += 1
    if nulls:
        errors.append(
            "%d external interrupt vectors are null; a spurious interrupt "
            "would branch to address 0" % nulls
        )


def check_resource_table(elf, errors):
    if ".resource_table" not in elf.sections:
        errors.append("no .resource_table section; remoteproc cannot find it")
        return

    sec = elf.sections[".resource_table"]
    addr = sec["addr"]

    print("\nResource table:")
    print("  section addr = 0x%08x, size = %d" % (addr, sec["size"]))

    covering = None
    for seg in elf.segments:
        if seg["type"] != PT_LOAD:
            continue
        if seg["vaddr"] <= addr and addr + sec["size"] <= seg["vaddr"] + seg["memsz"]:
            covering = seg
            break

    if covering is None:
        errors.append(
            ".resource_table at 0x%08x is not covered by any PT_LOAD; "
            "rproc_elf_find_loaded_rsc_table() will not find it" % addr
        )
    else:
        lma = covering["paddr"] + (addr - covering["vaddr"])
        print("  load addr    = 0x%08x" % lma)
        if lma != addr:
            errors.append(
                ".resource_table VMA 0x%08x != LMA 0x%08x; remoteproc matches "
                "on the section header address, so it must be loaded there"
                % (addr, lma)
            )

    data = elf.section_bytes(".resource_table")
    if len(data) < 16:
        errors.append("resource table is too short to hold a header")
        return

    ver, num, res0, res1 = struct.unpack_from("<IIII", data, 0)
    print("  ver=%d num=%d reserved=%d,%d" % (ver, num, res0, res1))

    if ver != 1:
        errors.append("resource table version is %d, Linux expects 1" % ver)
    if num == 0 or num > 16:
        errors.append("implausible resource entry count %d" % num)
        return
    if res0 or res1:
        errors.append("reserved fields must be zero")

    offsets = struct.unpack_from("<%dI" % num, data, 16)

    for i, off in enumerate(offsets):
        if off + 4 > len(data):
            errors.append("entry %d offset 0x%x is past the end of the table"
                          % (i, off))
            continue

        rtype = struct.unpack_from("<I", data, off)[0]
        print("  [%d] offset 0x%03x type %d (%s)"
              % (i, off, rtype, RSC_TYPES.get(rtype, "UNKNOWN")))

        if rtype == 3:  # RSC_VDEV
            (vid, notifyid, dfeatures, gfeatures, config_len, status,
             num_vrings) = struct.unpack_from("<IIIIIBB", data, off + 4)
            print("        id=%d notifyid=%d dfeatures=0x%x status=0x%02x "
                  "vrings=%d" % (vid, notifyid, dfeatures, status, num_vrings))

            if vid != 7:
                errors.append("VDEV id is %d, expected 7 (VIRTIO_ID_RPMSG)"
                              % vid)
            if num_vrings != 2:
                errors.append("VDEV declares %d vrings, rpmsg needs 2"
                              % num_vrings)
            if status != 0:
                errors.append("VDEV status must start at 0, found 0x%02x"
                              % status)
            if config_len != 0:
                errors.append("VDEV config_len must be 0, found %d"
                              % config_len)

            vbase = off + 4 + 4 * 5 + 4  # header + 5 u32 + status/num/reserved
            for v in range(num_vrings):
                da, align, vnum, vnotify, pa = struct.unpack_from(
                    "<IIIII", data, vbase + v * 20
                )
                print("        vring%d da=0x%08x align=%d num=%d notifyid=%d"
                      % (v, da, align, vnum, vnotify))
                if da != 0xFFFFFFFF:
                    errors.append(
                        "vring%d da is hardcoded to 0x%08x; use "
                        "FW_RSC_ADDR_ANY so Linux publishes the real address"
                        % (v, da)
                    )
                if vnum == 0 or (vnum & (vnum - 1)) != 0:
                    errors.append("vring%d num %d is not a power of two"
                                  % (v, vnum))
                if align == 0 or (align & (align - 1)) != 0:
                    errors.append("vring%d align %d is not a power of two"
                                  % (v, align))
                if vnotify != v:
                    errors.append(
                        "vring%d notifyid is %d; stm32_rproc maps IPCC channel "
                        "N to virtqueue N, so it should be %d"
                        % (v, vnotify, v)
                    )
                if pa != 0:
                    errors.append("vring%d pa must be 0" % v)

        elif rtype == 2:  # RSC_TRACE
            da, length, reserved = struct.unpack_from("<III", data, off + 4)
            name = data[off + 16:off + 48].split(b"\0")[0].decode(
                "ascii", "replace"
            )
            print("        da=0x%08x len=%d name=%r" % (da, length, name))

            if region_of(da, length, CARVEOUTS) is None:
                errors.append(
                    "trace buffer 0x%08x+%d is outside every carveout, so "
                    "rproc_da_to_va() will fail" % (da, length)
                )
            if reserved != 0:
                errors.append("trace reserved field must be 0")
            if not name:
                errors.append("trace entry has an empty name")


def main():
    if len(sys.argv) != 2:
        print("usage: check-elf.py <firmware.elf>", file=sys.stderr)
        return 2

    with open(sys.argv[1], "rb") as f:
        elf = Elf(f.read())

    print("Checking %s\n" % sys.argv[1])

    errors = []
    check_segments(elf, errors)
    check_vectors(elf, errors)
    check_resource_table(elf, errors)

    print()
    if errors:
        print("FAILED: %d problem(s)" % len(errors))
        for e in errors:
            print("  - %s" % e)
        return 1

    print("OK: ELF layout is consistent with the STM32MP15 remoteproc contract")
    return 0


if __name__ == "__main__":
    sys.exit(main())
