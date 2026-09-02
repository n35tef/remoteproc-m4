#!/bin/sh
#
# Build and run the host-side simulation of the Linux side of the RPMsg link.
#
# Compiles the real virtqueue.c, rpmsg.c and command.c natively against mock
# platform services, then drives them through split virtqueues laid out exactly
# as Linux lays them out. This covers what a static ELF check cannot: ring
# geometry, index wrapping, message framing, buffer recycling and the command
# parser.
#
#   ./run-tests.sh        run the tests
#   ./run-tests.sh -v     also show the firmware's trace output
#
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
OUT=${OUT:-$HERE/build}
CC=${CC:-cc}

mkdir -p "$OUT"

# tests/mocks comes first so its stm32mp1.h shadows the real one. Every other
# header is the real thing.
$CC -std=c11 -g -O1 \
	-Wall -Wextra -Wshadow -Wundef \
	-I"$HERE/mocks" -I"$HERE" -I"$ROOT/include" \
	-o "$OUT/sim_test" \
	"$HERE/sim_test.c" \
	"$HERE/mock_impl.c" \
	"$ROOT/src/virtqueue.c" \
	"$ROOT/src/rpmsg.c" \
	"$ROOT/src/command.c"

"$OUT/sim_test" "$@"
