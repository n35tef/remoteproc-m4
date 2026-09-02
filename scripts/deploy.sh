#!/bin/sh
#
# Install the firmware where remoteproc can find it.
#
# Run on the target (the Odyssey itself), or set DEST to an NFS/SD root you are
# populating from the build host.
#
#   ./deploy.sh                       # copy build/*.elf to /lib/firmware
#   DEST=/mnt/rootfs/lib/firmware ./deploy.sh
#
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
ELF=${ELF:-$HERE/../build/m4-rpmsg-firmware.elf}
DEST=${DEST:-/lib/firmware}
NAME=${NAME:-m4-rpmsg-firmware.elf}

if [ ! -f "$ELF" ]; then
	echo "error: $ELF not found; build it first:" >&2
	echo "  cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake" >&2
	echo "  cmake --build build" >&2
	exit 1
fi

mkdir -p "$DEST"
cp "$ELF" "$DEST/$NAME"
sync

echo "installed $DEST/$NAME"
echo
echo "next:"
echo "  ./run.sh start"
