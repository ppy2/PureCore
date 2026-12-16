#!/bin/sh
# Show whether the Linux host sees PureCore 1209:2468 and its native DSD alt setting.
# Usage: sh purecore-linux-check.sh

echo "== USB device =="
if command -v lsusb >/dev/null 2>&1; then
	lsusb -d 1209:2468 || echo "PureCore 1209:2468 not found in lsusb"
else
	echo "lsusb not installed (install usbutils)"
fi

echo
echo "== snd-usb-audio quirk_alias =="
value=$(cat /sys/module/snd_usb_audio/parameters/quirk_alias 2>/dev/null || true)
echo "quirk_alias: ${value:-<not readable/loaded>}"
if command -v dmesg >/dev/null 2>&1; then
	dmesg 2>/dev/null | grep -iE 'quirk alias|1209:2468|PureCore' | tail -10 || true
fi

echo
echo "== ALSA cards =="
if [ -r /proc/asound/cards ]; then
	cat /proc/asound/cards
else
	echo "/proc/asound/cards not found"
fi

echo
echo "== UAC2 stream0 formats/rates =="
found=0
for f in /proc/asound/card*/stream0; do
	[ -r "$f" ] || continue
	found=1
	echo "--- $f ---"
	cat "$f"
done
[ "$found" = 1 ] || echo "no /proc/asound/card*/stream0 (device not enumerated?)"

echo
echo "== Verdict =="
if grep -qs 'DSD_U32_BE' /proc/asound/card*/stream0; then
	echo "OK: DSD_U32_BE is exposed by snd-usb-audio."
	echo "Use the card number from /proc/asound/cards (hw:N,0) in your ALSA player."
else
	echo "NO native DSD yet."
	echo "1) Ensure modprobe option quirk_alias=12092468:152a8852 is installed."
	echo "2) Reload snd-usb-audio or reboot (kernel cmdline if built-in)."
	echo "3) Re-run this script; see linux/README.md."
fi
