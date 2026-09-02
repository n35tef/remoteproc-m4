#!/bin/sh
#
# Exercise the M4 command service over /dev/ttyRPMSG0. Run on the target.
#
#   ./rpmsg_test.sh              run the built-in self test
#   ./rpmsg_test.sh "led on"     send one command and print the reply
#
set -eu

DEV=${DEV:-/dev/ttyRPMSG0}

if [ ! -c "$DEV" ]; then
	echo "error: $DEV not found. Start the firmware with scripts/run.sh start." >&2
	exit 1
fi

# Raw mode: no echo, no line discipline games, and a 1-second read timeout so a
# missing reply shows up as an empty result instead of hanging.
stty -F "$DEV" raw -echo min 0 time 10 2>/dev/null || true

send() {
	printf '%s\n' "$1" > "$DEV"
	# Give the M4 a moment; it polls at worst every 50 ms.
	sleep 0.2
	reply=$(timeout 1 head -c 256 "$DEV" 2>/dev/null || true)
	printf '  %-16s -> %s\n' "$1" "$(printf '%s' "$reply" | tr -d '\r\n')"
}

if [ $# -ge 1 ]; then
	send "$1"
	exit 0
fi

echo "M4 command service self test on $DEV"
echo

send "ping"
send "help"
send "uptime"

echo
echo "LED sequence - watch the LED on header pin 37:"
send "led on"
sleep 1
send "led off"
sleep 1
send "led toggle"
sleep 1
send "gpio rd"

echo
echo "Blinking at 200 ms for 5 seconds:"
send "blink 200"
sleep 5
send "blink 0"
send "led off"

echo
echo "done. If every reply above was empty, check:"
echo "  scripts/run.sh trace     (did the firmware announce its endpoint?)"
echo "  dmesg | tail             (did rpmsg bind a driver?)"
