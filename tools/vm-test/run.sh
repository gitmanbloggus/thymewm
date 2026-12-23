#!/bin/sh
# Boot ThymeWM inside the blmobile qemu-arm (versatilepb) VM.
#
# The blmobile qemu-arm package repo currently ships an ARMv6 userland, which
# cannot run on the VM's ARM926EJ-S, so this boots the same versatilepb kernel
# with a tiny ARMv5TE initramfs that execs ThymeWM's direct-fb shell instead.
#
# Usage:
#   tools/vm-test/run.sh boot     build the initramfs and start QEMU
#   tools/vm-test/run.sh stop     stop QEMU
#   tools/vm-test/run.sh shot F   screendump the PL110 display to F (png)
#   tools/vm-test/run.sh hmp CMD  send a QEMU monitor command (e.g. sendkey)
#
# Environment (defaults in brackets):
#   QEMU       qemu-system-arm binary            [qemu-system-arm from PATH]
#   ZIMAGE     versatilepb zImage                [<blmobile>/out/qemu-arm/zImage]
#   THYMEWM    ARM ThymeWM binary                [build-arm5/thymewm]
#   CROSS      ARM cross prefix                  [arm-linux-musleabi-]
#   BLMOBILE   blmobile checkout                [/run/media/brewmasters/codestuff/blmobile]
#   WORK       scratch dir                      [/tmp/thymewm-vm]
set -eu

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
blmobile="${BLMOBILE:-/run/media/brewmasters/codestuff/blmobile}"
work="${WORK:-/tmp/thymewm-vm}"
mon="$work/mon.sock"

cmd="${1:-boot}"
case "$cmd" in
boot)
	qemu="${QEMU:-qemu-system-arm}"
	zimage="${ZIMAGE:-$blmobile/out/qemu-arm/zImage}"
	bin="${THYMEWM:-$root/build-arm5/thymewm}"
	cross="${CROSS:-arm-linux-musleabi-}"
	[ -x "$qemu" ] || { echo "run.sh: no qemu-system-arm ($qemu)" >&2; exit 1; }
	[ -f "$zimage" ] || { echo "run.sh: no zImage at $zimage" >&2; exit 1; }
	[ -x "$bin" ] || { echo "run.sh: no ARM thymewm at $bin" >&2; exit 1; }
	mkdir -p "$work"
	"${cross}gcc" -Os -march=armv5te -marm -msoft-float -static \
		-o "$work/init" "$here/init.c"
	rm -rf "$work/root" && mkdir -p "$work/root/usr/bin" "$work/root/usr/share/thymewm/themes"
	cp "$work/init" "$work/root/init"
	cp "$bin" "$work/root/usr/bin/thymewm"
	cp "$root/config/apps.json" "$work/root/usr/share/thymewm/apps.json"
	cp -a "$root/themes/crazyhome-lite" "$work/root/usr/share/thymewm/themes/"
	(cd "$work/root" && find . | cpio -o -H newc 2>/dev/null | gzip -9) \
		> "$work/initrd.cpio.gz"
	rm -f "$mon" "$work/serial.log"
	"$qemu" -M versatilepb -m 128 \
		-kernel "$zimage" -initrd "$work/initrd.cpio.gz" \
		-append "console=ttyAMA0,115200n8" \
		-display none -serial "file:$work/serial.log" \
		-monitor "unix:$mon,server,nowait" -daemonize
	echo "run.sh: VM booted; serial -> $work/serial.log"
	echo "run.sh: monitor -> $mon (use 'run.sh hmp ...')"
	;;
stop)
	pkill -x qemu-system-arm 2>/dev/null || true
	;;
shot)
	[ -n "${2:-}" ] || { echo "usage: run.sh shot FILE.png" >&2; exit 1; }
	python3 "$here/hmp.py" "screendump $work/vm.ppm" > /dev/null
	ffmpeg -y -loglevel error -i "$work/vm.ppm" "$2"
	;;
hmp)
	shift
	python3 "$here/hmp.py" "$@" > /dev/null
	;;
*)
	echo "run.sh: unknown command '$cmd' (boot|stop|shot|hmp)" >&2
	exit 1
	;;
esac
