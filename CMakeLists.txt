cmake_minimum_required(VERSION 3.16)

project(m4-rpmsg-firmware C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(TARGET_ELF ${PROJECT_NAME}.elf)

# ---------------------------------------------------------------------------
# Build options
# ---------------------------------------------------------------------------

# Phase 2 peripherals are compiled out by default. Flip one of these on once the
# corresponding device tree change (if any) has been made on the Linux side.
option(M4_ENABLE_UART_TRACE "Mirror trace output to USART2 on header pins 8/10" OFF)

# ---------------------------------------------------------------------------
# Firmware
# ---------------------------------------------------------------------------

add_executable(${TARGET_ELF}
    src/startup.c
    src/system.c
    src/gpio.c
    src/ipcc.c
    src/virtqueue.c
    src/rpmsg.c
    src/rsc_table.c
    src/trace.c
    src/command.c
    src/main.c
)

target_include_directories(${TARGET_ELF} PRIVATE include)

if(M4_ENABLE_UART_TRACE)
    target_compile_definitions(${TARGET_ELF} PRIVATE BOARD_ENABLE_UART_TRACE=1)
endif()

set(CPU_FLAGS -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16)

target_compile_options(${TARGET_ELF} PRIVATE
    ${CPU_FLAGS}
    $<$<CONFIG:Debug>:-Og>
    $<$<CONFIG:Release>:-Os>
    -g3
    -Wall -Wextra -Wshadow -Wundef -Wdouble-promotion
    -ffunction-sections -fdata-sections
    -fno-common
    -fno-builtin
    # The vrings and rpmsg buffers live in memory shared with Linux; never let
    # the compiler assume this core is the only writer.
    -fno-strict-aliasing
)

set(LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/ld/stm32mp15x_m4.ld)

target_link_options(${TARGET_ELF} PRIVATE
    ${CPU_FLAGS}
    -T${LINKER_SCRIPT}
    -nostartfiles
    -specs=nano.specs
    -specs=nosys.specs
    -Wl,--gc-sections
    # RETRAM holds code and the resource table Linux writes into, so the single
    # PT_LOAD covering it is legitimately RWX. There is no MMU or MPU in play.
    -Wl,--no-warn-rwx-segments
    -Wl,--print-memory-usage
    -Wl,-Map=${PROJECT_NAME}.map
)

set_target_properties(${TARGET_ELF} PROPERTIES LINK_DEPENDS ${LINKER_SCRIPT})

add_custom_command(TARGET ${TARGET_ELF} POST_BUILD
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${TARGET_ELF}>
    COMMENT "Firmware size"
)

# ---------------------------------------------------------------------------
# Static verification: remoteproc loads PT_LOAD segments by p_paddr, so every
# segment must land inside a device tree carveout, and the resource table must
# be findable. Failing this at build time beats debugging it on the target.
# ---------------------------------------------------------------------------

add_custom_target(check
    COMMAND ${CMAKE_COMMAND} -E env READELF=${CMAKE_READELF}
            ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-elf.py
            $<TARGET_FILE:${TARGET_ELF}>
    DEPENDS ${TARGET_ELF}
    COMMENT "Validating ELF layout against the STM32MP15 remoteproc carveouts"
    VERBATIM
)

# ---------------------------------------------------------------------------
# Host-side simulation: compiles the real virtqueue/rpmsg/command sources
# natively and drives them through split virtqueues laid out the way Linux lays
# them out. Covers the behaviour a static ELF check cannot reach.
# ---------------------------------------------------------------------------

add_custom_target(sim-test
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run-tests.sh
    COMMENT "Running the host-side RPMsg simulation"
    VERBATIM
)
