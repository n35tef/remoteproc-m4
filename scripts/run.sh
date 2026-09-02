#!/bin/sh
#
# Drive the M4 coprocessor through the remoteproc sysfs interface.
# Run on the target as root.
#
#   ./run.sh start        load and start the firmware
#   ./run.sh stop         stop it
#   ./run.sh restart      stop, then start
#   ./run.sh status       show state, firmware name and the rpmsg device
#   ./run.sh trace        dump the M4 trace buffer
#   ./run.sh follow       follow the trace buffer
#
set -eu

FIRMWARE=${FIRMWARE:-m4-rpmsg-firmware.elf}

find_rproc() {
	for d in /sys/class/remoteproc/remoteproc*; do
		[ -e "$d/name" ] || continue
		case "$(cat "$d/name")" in
		*m4*|*mcu*) echo "$d"; return 0 ;;
		esac
	done

	# Fall back to the first one; on this SoC there is only ever one.
	for d in /sys/class/remoteproc/remoteproc*; do
		[ -d "$d" ] && { echo "$d"; return 0; }
	done

	return 1
}

RPROC=$(find_rproc) || {
	echo "error: no remoteproc device found." >&2
	echo "Check that &m4_rproc is status = \"okay\" and that CONFIG_STM32_RPROC" >&2
	echo "is enabled: zcat /proc/config.gz | grep STM32_RPROC" >&2
	exit 1
}

RPROC_NAME=$(basename "$RPROC")
DEBUG=/sys/kernel/debug/remoteproc/$RPROC_NAME

state() { cat "$RPROC/state"; }

do_stop() {
	if [ "$(state)" != "offline" ]; then
		echo stop > "$RPROC/state"
	fi
	echo "state: $(state)"
}

do_start() {
	if [ ! -f "/lib/firmware/$FIRMWARE" ]; then
		echo "error: /lib/firmware/$FIRMWARE not found; run deploy.sh" >&2
		exit 1
	fi

	[ "$(state)" = "offline" ] || do_stop

	echo "$FIRMWARE" > "$RPROC/firmware"
	echo start > "$RPROC/state"
	echo "state: $(state)"

	# The rpmsg device appears once the firmware announces its endpoint.
	i=0
	while [ $i -lt 50 ]; do
		if [ -e /dev/ttyRPMSG0 ]; then
			echo "ready: /dev/ttyRPMSG0"
			return 0
		fi
		i=$((i + 1))
		sleep 0.1
	done

	echo "warning: /dev/ttyRPMSG0 did not appear within 5s." >&2
	echo "Check 'dmesg | tail' and './run.sh trace'." >&2
	echo "If the trace shows the endpoint was announced, the kernel is probably" >&2
	echo "missing CONFIG_RPMSG_TTY." >&2
}

case "${1:-status}" in
start)
	do_start
	;;
stop)
	do_stop
	;;
restart)
	do_stop
	do_start
	;;
status)
	echo "device:   $RPROC"
	echo "name:     $(cat "$RPROC/name")"
	echo "state:    $(state)"
	echo "firmware: $(cat "$RPROC/firmware" 2>/dev/null || echo '?')"
	if [ -e /dev/ttyRPMSG0 ]; then
		echo "rpmsg:    /dev/ttyRPMSG0 present"
	else
		echo "rpmsg:    /dev/ttyRPMSG0 absent"
	fi
	;;
trace)
	if [ ! -e "$DEBUG/trace0" ]; then
		echo "error: $DEBUG/trace0 not found." >&2
		echo "Mount debugfs first: mount -t debugfs none /sys/kernel/debug" >&2
		exit 1
	fi
	cat "$DEBUG/trace0"
	;;
follow)
	while true; do
		clear
		cat "$DEBUG/trace0" 2>/dev/null || echo "(no trace buffer)"
		sleep 1
	done
	;;
*)
	echo "usage: $0 {start|stop|restart|status|trace|follow}" >&2
	exit 2
	;;
esac
