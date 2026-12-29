#!/bin/sh
# PureCore Linux host native-DSD installer.
# Installs the snd-usb-audio quirk for PureCore 1209:2468.
# If snd-usb-audio is built into the kernel, boot-loader changes are made
# only after an explicit interactive confirmation.
#
# Usage:
#   sudo sh purecore-linux-setup.sh install [--dry-run]
#   sudo sh purecore-linux-setup.sh uninstall [--dry-run]
#   sh purecore-linux-setup.sh check
set -eu

TOKEN="snd_usb_audio.quirk_alias=12092468:152a8852"
ALIAS_DST="152a8852"
CONF="/etc/modprobe.d/snd-usb-audio-purecore.conf"
STATE="/etc/purecore-linux-quirk.state"
BACKUP_ROOT="/var/backups/purecore-linux-quirk"
MARK="# PureCore native DSD (snd-usb-audio built-in; added by purecore-linux-setup.sh)"
GRUB_LINE='GRUB_CMDLINE_LINUX="$GRUB_CMDLINE_LINUX '"$TOKEN"'"'

DRY_RUN=0
ACTION="install"
BACKUP_RUN=""

# Globals filled by plan_boot()
PLAN_METHOD=""
PLAN_FILES=""
PLAN_NOTE=""
SD_ENTRIES=""
KERNEL_CMDLINE=""
RPI_CMDLINE=""
GRUB_DEFAULT=""
GRUB_GEN=""
GRUB_CFG=""

usage() {
	cat <<EOF
PureCore Linux native DSD installer

  sudo $0 install [--dry-run]
  sudo $0 uninstall [--dry-run]
  $0 check

install:
  - module snd-usb-audio: installs $CONF, reloads the module
    (or asks for reboot if it is busy).
  - built-in snd-usb-audio: detects the active boot loader, shows a
    warning with exact files/commands, and asks for explicit confirmation
    before modifying the kernel command line.  Nothing is edited without
    "yes".
uninstall:
  - removes the modprobe.d file and reverts boot-loader changes recorded
    in $STATE (again with a warning and confirmation).
--dry-run:
  - shows what would be done; makes no changes and asks no consent.
EOF
}

need_root() {
	[ "$(id -u)" -eq 0 ] || {
		echo "Root privileges are required (use sudo)." >&2
		exit 1
	}
}

log() { printf '%s\n' "$*"; }
warn() { printf 'WARNING: %s\n' "$*" >&2; }

confirm() {
	question=$1
	if [ "$DRY_RUN" = 1 ]; then
		log "(dry-run) $question"
		return 1
	fi
	if [ -t 0 ]; then
		printf '%s [y/N]: ' "$question"
		IFS= read -r answer || answer=
	elif [ -c /dev/tty ] && (: </dev/tty >/dev/tty) 2>/dev/null; then
		printf '%s [y/N]: ' "$question" >/dev/tty
		IFS= read -r answer </dev/tty || answer=
	else
		log "No interactive terminal: boot loader was NOT modified." >&2
		return 1
	fi
	case "$answer" in
		y|Y|yes|YES|Yes) return 0 ;;
		*) return 1 ;;
	esac
}

new_backup_run() {
	[ -n "$BACKUP_RUN" ] && return 0
	BACKUP_RUN="$BACKUP_ROOT/$(date +%Y%m%d-%H%M%S)"
}

backup_file() {
	f=$1
	[ -e "$f" ] || return 0
	dest="$BACKUP_RUN$f"
	mkdir -p "$(dirname "$dest")"
	cp -a "$f" "$dest"
	log "Backup: $dest"
}

print_check() {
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
}

run_check() {
	print_check
}

# ---------------------------------------------------------------- mode ---
detect_mode() {
	# "module", "builtin" or "unknown"
	fn=""
	if command -v modinfo >/dev/null 2>&1; then
		fn=$(modinfo -F filename snd-usb-audio 2>/dev/null || true)
	fi
	if [ -n "$fn" ] && [ "$fn" != "(builtin)" ] && [ -e "$fn" ]; then
		echo module
		return 0
	fi
	if [ "$fn" = "(builtin)" ]; then
		echo builtin
		return 0
	fi
	cfg="/boot/config-$(uname -r)"
	if [ -r "$cfg" ] && grep -q '^CONFIG_SND_USB_AUDIO=y' "$cfg"; then
		echo builtin
		return 0
	fi
	if [ -r /proc/config.gz ] && gzip -dc /proc/config.gz 2>/dev/null |
		grep -q '^CONFIG_SND_USB_AUDIO=y'; then
		echo builtin
		return 0
	fi
	if [ -r "/lib/modules/$(uname -r)/modules.builtin" ] &&
		grep -qE '(^|/)snd[-_]usb[-_]audio\.ko' \
		"/lib/modules/$(uname -r)/modules.builtin"; then
		echo builtin
		return 0
	fi
	if [ -r "$cfg" ] && grep -q '^CONFIG_SND_USB_AUDIO=m' "$cfg"; then
		echo module
		return 0
	fi
	if [ -d /sys/module/snd_usb_audio ]; then
		echo builtin
		return 0
	fi
	echo unknown
}

# ------------------------------------------------------------- modprobe ---
write_modprobe_conf() {
	mkdir -p "$(dirname "$CONF")"
	if [ -f "$CONF" ]; then
		new_backup_run
		backup_file "$CONF" >/dev/null
	fi
	cat >"$CONF" <<EOF
# PureCore USB Audio 1209:2468 — native DSD raw (UAC2 alt setting 2).
# Stock snd-usb-audio needs QUIRK_FLAG_DSD_RAW for this VID/PID.
# quirk_alias borrows quirks of vendor 152a (Thesycon, QUIRK_FLAG_DSD_RAW).
# For a built-in snd-usb-audio use kernel cmdline:
#   $TOKEN
options snd-usb-audio quirk_alias=12092468:$ALIAS_DST
EOF
	log "Installed $CONF"
}

remove_modprobe_conf() {
	if [ -f "$CONF" ]; then
		new_backup_run
		backup_file "$CONF" >/dev/null
		rm -f "$CONF"
		log "Removed $CONF"
	else
		log "$CONF does not exist"
	fi
}

reload_module() {
	if ! command -v modprobe >/dev/null 2>&1; then
		log "modprobe not found — reboot the system."
		return 0
	fi
	if modprobe -r snd-usb-audio 2>/dev/null; then
		if modprobe snd-usb-audio 2>/dev/null; then
			log "snd-usb-audio module reloaded."
		else
			log "Failed to load snd-usb-audio — reboot the system."
		fi
	else
		log "snd-usb-audio is busy or cannot be unloaded — reboot to apply."
	fi
}

# ------------------------------------------------------------ boot plan ---
file_has_token() {
	[ -f "$1" ] && grep -Fq "$TOKEN" "$1"
}

grub_cfg_path() {
	for f in /boot/grub/grub.cfg /boot/grub2/grub.cfg /boot/efi/EFI/*/grub.cfg; do
		if [ -f "$f" ]; then
			echo "$f"
			return 0
		fi
	done
	return 1
}

grub_generator() {
	if command -v update-grub >/dev/null 2>&1; then
		echo update-grub
	elif command -v grub-mkconfig >/dev/null 2>&1; then
		echo grub-mkconfig
	elif command -v grub2-mkconfig >/dev/null 2>&1; then
		echo grub2-mkconfig
	fi
}

run_grub_update() {
	gen=$(grub_generator || true)
	case "$gen" in
		update-grub)
			update-grub
			;;
		grub-mkconfig|grub2-mkconfig)
			cfg=$(grub_cfg_path || true)
			[ -n "$cfg" ] || cfg=/boot/grub/grub.cfg
			"$gen" -o "$cfg"
			;;
		*)
			log "No grub.cfg generator found (update-grub/grub-mkconfig/grub2-mkconfig)." >&2
			return 1
			;;
	esac
}

plan_boot() {
	PLAN_METHOD=""
	PLAN_FILES=""
	PLAN_NOTE=""
	SD_ENTRIES=""
	KERNEL_CMDLINE=""
	RPI_CMDLINE=""
	GRUB_DEFAULT=""
	GRUB_GEN=""
	GRUB_CFG=""

	# 1. Pop!_OS kernelstub (systemd-boot wrapper)
	if command -v kernelstub >/dev/null 2>&1; then
		PLAN_METHOD="kernelstub"
		for f in /boot/loader/entries/*.conf /efi/loader/entries/*.conf; do
			if [ -f "$f" ] && grep -q '^linux[[:space:]]' "$f" 2>/dev/null; then
				PLAN_FILES="$PLAN_FILES $f"
			fi
		done
		PLAN_NOTE="kernelstub -a '$TOKEN' (systemd-boot boot loader)"
		return 0
	fi

	# 2. systemd-boot is the active boot loader
	if ls /sys/firmware/efi/efivars/LoaderInfo-* >/dev/null 2>&1; then
		for f in /boot/loader/entries/*.conf /efi/loader/entries/*.conf; do
			if [ -f "$f" ] && grep -q '^linux[[:space:]]' "$f" 2>/dev/null; then
				SD_ENTRIES="$SD_ENTRIES $f"
				PLAN_FILES="$PLAN_FILES $f"
			fi
		done
		if [ -n "$SD_ENTRIES" ]; then
			PLAN_METHOD="sd_boot"
			PLAN_NOTE="edit the options lines in the systemd-boot entries"
			if [ -f /etc/kernel/cmdline ]; then
				KERNEL_CMDLINE="/etc/kernel/cmdline"
				PLAN_FILES="$PLAN_FILES $KERNEL_CMDLINE"
			else
				PLAN_NOTE="$PLAN_NOTE (for future kernels, add '$TOKEN' to /etc/kernel/cmdline if present)"
			fi
			return 0
		fi
	fi

	# 3. grubby (Fedora/RHEL/SUSE BLS)
	if command -v grubby >/dev/null 2>&1 && grubby --default-kernel >/dev/null 2>&1; then
		PLAN_METHOD="grubby"
		for f in /boot/loader/entries/*.conf; do
			if [ -f "$f" ]; then
				PLAN_FILES="$PLAN_FILES $f"
			fi
		done
		if [ -f /etc/kernel/cmdline ]; then
			KERNEL_CMDLINE="/etc/kernel/cmdline"
			PLAN_FILES="$PLAN_FILES $KERNEL_CMDLINE"
		fi
		PLAN_NOTE="grubby --update-kernel=ALL --args='$TOKEN'"
		return 0
	fi

	# 4. Raspberry Pi / single-line cmdline.txt
	if [ -f /boot/firmware/cmdline.txt ]; then
		RPI_CMDLINE="/boot/firmware/cmdline.txt"
	elif [ -f /boot/cmdline.txt ]; then
		RPI_CMDLINE="/boot/cmdline.txt"
	fi
	if [ -n "$RPI_CMDLINE" ]; then
		PLAN_METHOD="rpi_cmdline"
		PLAN_FILES="$RPI_CMDLINE"
		PLAN_NOTE="append '$TOKEN' to $RPI_CMDLINE"
		return 0
	fi

	# 5. systemd-boot entries without LoaderInfo efivar
	for f in /boot/loader/entries/*.conf /efi/loader/entries/*.conf; do
		if [ -f "$f" ] && grep -q '^linux[[:space:]]' "$f" 2>/dev/null; then
			SD_ENTRIES="$SD_ENTRIES $f"
			PLAN_FILES="$PLAN_FILES $f"
		fi
	done
	if [ -n "$SD_ENTRIES" ]; then
		PLAN_METHOD="sd_boot"
		PLAN_NOTE="edit the options lines in the systemd-boot entries"
		if [ -f /etc/kernel/cmdline ]; then
			KERNEL_CMDLINE="/etc/kernel/cmdline"
			PLAN_FILES="$PLAN_FILES $KERNEL_CMDLINE"
		fi
		return 0
	fi

	# 6. GRUB via /etc/default/grub + mkconfig/update-grub
	GRUB_DEFAULT="/etc/default/grub"
	GRUB_GEN=$(grub_generator || true)
	GRUB_CFG=$(grub_cfg_path || true)
	if [ -f "$GRUB_DEFAULT" ] && [ -n "$GRUB_GEN" ] && [ -n "$GRUB_CFG" ]; then
		PLAN_METHOD="grub_default"
		PLAN_FILES="$GRUB_DEFAULT $GRUB_CFG"
		PLAN_NOTE="append '$TOKEN' to GRUB_CMDLINE_LINUX and regenerate $GRUB_CFG ($GRUB_GEN)"
		return 0
	fi

	# 7. Unknown / custom boot loader
	PLAN_METHOD="unknown"
	return 1
}

print_manual() {
	cat <<EOF

Manual options (if automatic editing is not applicable):
  Debian/Ubuntu GRUB: add "$TOKEN" to GRUB_CMDLINE_LINUX in /etc/default/grub, then update-grub
  Fedora/RHEL:        grubby --update-kernel=ALL --args="$TOKEN"
  systemd-boot:       add "$TOKEN" to the options line of the relevant /boot/loader/entries/*.conf
  Raspberry Pi:       add "$TOKEN" to /boot/firmware/cmdline.txt or /boot/cmdline.txt
  Kernel patch:       linux/patch/0001-ALSA-usb-audio-add-PureCore-1209-2468-QUIRK_FLAG_DSD_RAW.patch
After reboot:
  cat /sys/module/snd_usb_audio/parameters/quirk_alias
  dmesg | grep -i 'quirk alias'
  grep -n DSD_U32_BE /proc/asound/card*/stream0
EOF
}

# ------------------------------------------------------------ boot edit ---
backup_plan_files() {
	new_backup_run
	for f in $PLAN_FILES; do
		backup_file "$f"
	done
}

backup_state_files() {
	new_backup_run
	for f in $(read_state_files); do
		backup_file "$f"
	done
}

append_kernel_cmdline() {
	f=$1
	file_has_token "$f" && return 0
	new_backup_run
	backup_file "$f" >/dev/null
	line=$(tr '\n' ' ' <"$f")
	printf '%s %s\n' "$line" "$TOKEN" >"$f"
	log "Modified $f"
}

remove_kernel_cmdline_token() {
	f=$1
	[ -f "$f" ] || return 0
	new_backup_run
	backup_file "$f" >/dev/null
	tok_re=$(printf '%s' "$TOKEN" | sed 's/[.[\*^$()+?{}|]/\\&/g')
	sed -i -e "s/[[:space:]]*$tok_re//g" "$f"
	log "Cleaned $f"
}

edit_sd_entry_add() {
	f=$1
	file_has_token "$f" && return 0
	new_backup_run
	backup_file "$f" >/dev/null
	tmp="$f.purecore.$$"
	awk -v tok="$TOKEN" '
		/^linux[ \t]/ { islinux=1 }
		/^options[ \t]/ && islinux {
			if (index($0, tok) == 0) $0 = $0 " " tok
			seen=1
		}
		{ print }
		END {
			if (islinux && !seen) print "options " tok
		}
	' "$f" >"$tmp"
	cat "$tmp" >"$f"
	rm -f "$tmp"
	log "Modified $f"
}

edit_sd_entry_remove() {
	f=$1
	[ -f "$f" ] || return 0
	new_backup_run
	backup_file "$f" >/dev/null
	tok_re=$(printf '%s' "$TOKEN" | sed 's/[.[\*^$()+?{}|]/\\&/g')
	sed -i -e "/^options[[:space:]]/ s/[[:space:]]*$tok_re//" "$f"
	log "Cleaned $f"
}

edit_rpi_cmdline_add() {
	f=$1
	file_has_token "$f" && return 0
	new_backup_run
	backup_file "$f" >/dev/null
	line=$(tr '\n' ' ' <"$f" | sed 's/[[:space:]]*$//')
	printf '%s %s\n' "$line" "$TOKEN" >"$f"
	log "Modified $f"
}

edit_rpi_cmdline_remove() {
	f=$1
	[ -f "$f" ] || return 0
	new_backup_run
	backup_file "$f" >/dev/null
	tok_re=$(printf '%s' "$TOKEN" | sed 's/[.[\*^$()+?{}|]/\\&/g')
	sed -i -e "s/[[:space:]]*$tok_re//g" "$f"
	log "Cleaned $f"
}

edit_grub_default_add() {
	f=$1
	if grep -Fq "$TOKEN" "$f"; then
		log "$f already contains $TOKEN — file unchanged."
		return 1
	fi
	new_backup_run
	backup_file "$f" >/dev/null
	printf '\n%s\n%s\n' "$MARK" "$GRUB_LINE" >>"$f"
	log "Modified $f (appended GRUB_CMDLINE_LINUX line)"
	return 0
}

edit_grub_default_remove() {
	f=$1
	[ -f "$f" ] || return 0
	new_backup_run
	backup_file "$f" >/dev/null
	tmp="$f.purecore.$$"
	awk -v m="$MARK" -v l="$GRUB_LINE" '
		$0 != m && $0 != l { print }
	' "$f" >"$tmp"
	cat "$tmp" >"$f"
	rm -f "$tmp"
	log "Cleaned $f (removed PureCore line)"
}

write_state() {
	method=$1
	added=$2
	shift 2
	{
		echo "METHOD=$method"
		echo "ADDED=$added"
		for f in "$@"; do
			echo "FILE=$f"
		done
	} >"$STATE"
	log "Saved state: $STATE"
}

# --------------------------------------------------------------- install ---
# --------------------------------------------------- PipeWire / ACP profile ---
ACP_PROFILE_DIR="/usr/share/alsa-card-profile/mixer/profile-sets"
ACP_PROFILE_SET="$ACP_PROFILE_DIR/purecore.conf"
ACP_UDEV_RULE="/etc/udev/rules.d/91-purecore-acp.rules"
PW_RATES_CONF="/etc/pipewire/pipewire.conf.d/99-purecore-rates.conf"

write_host_profile() {
	if [ "$DRY_RUN" = 1 ]; then
		log "(dry-run) would install $ACP_PROFILE_SET"
		log "(dry-run) would install $ACP_UDEV_RULE"
		if [ -d /etc/pipewire ] || command -v pipewire >/dev/null 2>&1; then
			log "(dry-run) would install $PW_RATES_CONF"
		fi
		return 0
	fi
	if [ ! -d "$ACP_PROFILE_DIR" ]; then
		log "alsa-card-profile not installed — skipping Linux mixer profile."
		return 0
	fi
	new_backup_run
	for f in "$ACP_PROFILE_SET" "$ACP_UDEV_RULE" "$PW_RATES_CONF"; do
		if [ -f "$f" ]; then
			backup_file "$f" >/dev/null
		fi
	done
	cat >"$ACP_PROFILE_SET" <<'EOF'
# PureCore 1209:2468: one card, two PCM devices.
# PCM0 = 7.1 (8ch), PCM1 = stereo 768 kHz.
[General]
auto-profiles = no

[Mapping purecore-71]
device-strings = surround71:%f
channel-map = front-left,front-right,rear-left,rear-right,front-center,lfe,side-left,side-right
paths-output = analog-output analog-output-lineout analog-output-speaker analog-output-headphones analog-output-headphones-2
description = PureCore 7.1 (8ch)
priority = 120
exact-channels = yes

[Mapping purecore-stereo-768]
device-strings = hw:%f,1
channel-map = left,right
paths-output = analog-output analog-output-lineout analog-output-speaker analog-output-headphones analog-output-headphones-2
description = PureCore Stereo 768 (2ch)
priority = 110
exact-channels = yes

[Profile output:purecore-71+stereo-768]
description = PureCore 7.1 + Stereo 768
output-mappings = purecore-71 purecore-stereo-768
priority = 120

[Profile output:purecore-stereo-768]
description = PureCore Stereo 768
output-mappings = purecore-stereo-768
priority = 110

[Profile output:purecore-71]
description = PureCore 7.1
output-mappings = purecore-71
priority = 100
EOF
	mkdir -p "$(dirname "$ACP_UDEV_RULE")"
	cat >"$ACP_UDEV_RULE" <<'EOF'
# PureCore USB Hi-Resolution Audio (1209:2468): custom ACP profile set
# exposing both ALSA PCM devices (7.1 8ch and stereo 768 kHz).
SUBSYSTEM=="sound", KERNEL=="card*", ENV{ID_VENDOR_ID}=="1209", ENV{ID_MODEL_ID}=="2468", ENV{ACP_PROFILE_SET}="purecore.conf"
EOF
	if [ -d /etc/pipewire ] || command -v pipewire >/dev/null 2>&1; then
		mkdir -p "$(dirname "$PW_RATES_CONF")"
		cat >"$PW_RATES_CONF" <<'EOF'
context.properties = {
    default.clock.allowed-rates = [ 44100 48000 88200 96000 176400 192000 352800 384000 705600 768000 ]
}
EOF
		log "Installed $PW_RATES_CONF"
	else
		log "PipeWire not found — skipping $PW_RATES_CONF"
	fi
	log "Installed $ACP_PROFILE_SET"
	log "Installed $ACP_UDEV_RULE"
	if command -v udevadm >/dev/null 2>&1; then
		udevadm control --reload-rules 2>/dev/null || true
		udevadm trigger --action=change --subsystem-match=sound 2>/dev/null || true
	fi
	log "Restart PipeWire/WirePlumber or re-login to apply the card profile:"
	log "  systemctl --user restart wireplumber pipewire pipewire-pulse"
}

remove_host_profile() {
	removed=0
	for f in "$ACP_PROFILE_SET" "$ACP_UDEV_RULE" "$PW_RATES_CONF"; do
		if [ -f "$f" ]; then
			new_backup_run
			backup_file "$f" >/dev/null
			rm -f "$f"
			log "Removed $f"
			removed=1
		fi
	done
	if [ "$removed" = 1 ]; then
		if command -v udevadm >/dev/null 2>&1; then
			udevadm control --reload-rules 2>/dev/null || true
			udevadm trigger --action=change --subsystem-match=sound 2>/dev/null || true
		fi
		log "Restart PipeWire/WirePlumber or re-login to restore the default card profile."
	fi
}

install_module_mode() {
	if [ "$DRY_RUN" = 1 ]; then
		log "(dry-run) snd-usb-audio is built as a module."
		log "(dry-run) would install $CONF"
		log "(dry-run) would reload snd-usb-audio (if not busy)"
		return 0
	fi
	write_modprobe_conf
	reload_module
	log "Done. Check:"
	run_check
}

install_builtin_mode() {
	if ! plan_boot; then
		warn "snd-usb-audio is built into the kernel, but the active boot loader was not recognized."
		warn "No automatic change made; modprobe.d options do not apply to a built-in driver."
		log "Add this kernel command-line parameter: $TOKEN"
		print_manual
		exit 3
	fi

	# Built-in: modprobe.d is not used, but keep it as a harmless fallback
	# if the kernel is later replaced by a modular build.
	if [ "$DRY_RUN" = 1 ]; then
		log "(dry-run) would install $CONF (fallback for a modular kernel)"
	else
		write_modprobe_conf
	fi

	warn "snd-usb-audio is built into the kernel (not a module) —"
	warn "  options snd-usb-audio from modprobe.d are NOT applied to it."
	warn "Native DSD requires this kernel command-line parameter: $TOKEN"
	log ""
	log "Detected boot loader: $PLAN_METHOD"
	log "Planned action: $PLAN_NOTE"
	log "Affected files:"
	for f in $PLAN_FILES; do
		log "  $f"
	done
	new_backup_run
	log "Backups will be created in: $BACKUP_RUN"
	log "A reboot is required after the change."
	log "Revert with '$0 uninstall'."

	if [ "$DRY_RUN" = 1 ]; then
		log "(dry-run) no changes made."
		return 0
	fi

	if ! confirm "Allow modifying the boot loader ($PLAN_METHOD)?"; then
		log "User declined boot loader modification — NO changes made."
		print_manual
		exit 3
	fi

	backup_plan_files
	case "$PLAN_METHOD" in
	kernelstub)
		kernelstub -a "$TOKEN"
		write_state kernelstub 1
		;;
	sd_boot)
		added_files=""
		for f in $SD_ENTRIES; do
			if ! file_has_token "$f"; then
				edit_sd_entry_add "$f"
				added_files="$added_files $f"
			fi
		done
		if [ -n "$KERNEL_CMDLINE" ] && ! file_has_token "$KERNEL_CMDLINE"; then
			append_kernel_cmdline "$KERNEL_CMDLINE"
			added_files="$added_files $KERNEL_CMDLINE"
		fi
		write_state sd_boot 1 $added_files
		;;
	grubby)
		if grubby --info=ALL 2>/dev/null | grep -Fq "$TOKEN"; then
			log "Parameter is already present in grubby entries."
			added_files=""
		else
			grubby --update-kernel=ALL --args="$TOKEN"
			added_files=""
		fi
		if [ -n "$KERNEL_CMDLINE" ] && ! file_has_token "$KERNEL_CMDLINE"; then
			append_kernel_cmdline "$KERNEL_CMDLINE"
			added_files="$added_files $KERNEL_CMDLINE"
		fi
		write_state grubby 1 $added_files
		;;
	rpi_cmdline)
		if file_has_token "$RPI_CMDLINE"; then
			log "$RPI_CMDLINE already contains $TOKEN — file unchanged."
		else
			edit_rpi_cmdline_add "$RPI_CMDLINE"
			write_state rpi_cmdline 1 "$RPI_CMDLINE"
		fi
		;;
	grub_default)
		if edit_grub_default_add "$GRUB_DEFAULT"; then
			grub_changed=1
		else
			grub_changed=0
		fi
		if ! run_grub_update; then
			warn "Failed to regenerate $GRUB_CFG; restoring $GRUB_DEFAULT from backup."
			if [ -f "$BACKUP_RUN$GRUB_DEFAULT" ]; then
				cp -a "$BACKUP_RUN$GRUB_DEFAULT" "$GRUB_DEFAULT"
			fi
			exit 1
		fi
		if [ "$grub_changed" = 1 ]; then
			write_state grub_default 1 "$GRUB_DEFAULT"
		else
			log "Parameter was already in $GRUB_DEFAULT; GRUB configuration updated."
		fi
		;;
	*)
		warn "Unknown edit method: $PLAN_METHOD"
		print_manual
		exit 1
		;;
	esac

	log ""
	log "Done. Parameter added to the boot loader; reboot and verify:"
	log "  cat /sys/module/snd_usb_audio/parameters/quirk_alias"
	log "  dmesg | grep -i 'quirk alias'"
	log "  grep -n DSD_U32_BE /proc/asound/card*/stream0"
}

cmd_install() {
	need_root
	mode=$(detect_mode)
	case "$mode" in
	module)
		install_module_mode
		;;
	builtin)
		install_builtin_mode
		;;
	unknown)
		log "Could not reliably determine whether snd-usb-audio is built in or modular."
		if [ "$DRY_RUN" = 1 ]; then
			log "(dry-run) would install $CONF; module reload skipped."
			log "If the driver is built in, a cmdline change is required (see README)."
		else
			log "Installing $CONF; if the driver is built in, a cmdline change is required (see README)."
			write_modprobe_conf
			reload_module
			run_check
		fi
		;;
	esac
	write_host_profile
}

# ------------------------------------------------------------- uninstall ---
read_state_files() {
	[ -f "$STATE" ] || return 0
	sed -n 's/^FILE=//p' "$STATE"
}

read_state_value() {
	key=$1
	sed -n "s/^${key}=//p" "$STATE" 2>/dev/null | head -n 1
}

cmd_uninstall() {
	need_root
	state_method=""
	state_added=0
	if [ -f "$STATE" ]; then
		state_method=$(read_state_value METHOD || true)
		state_added=$(read_state_value ADDED || true)
		state_added=${state_added:-0}
	fi

	if [ "$DRY_RUN" = 1 ]; then
		if [ -f "$CONF" ]; then
			log "(dry-run) would remove $CONF"
		else
			log "(dry-run) $CONF does not exist"
		fi
		if [ -n "$state_method" ]; then
			log "(dry-run) would remove parameter '$TOKEN' (method=$state_method):"
			for f in $(read_state_files); do
				log "  $f"
			done
		else
			log "(dry-run) no recorded boot loader changes ($STATE does not exist)"
		fi
		return 0
	fi

	if [ -n "$state_method" ]; then
		warn "$STATE records boot loader changes: method=$state_method"
		for f in $(read_state_files); do
			log "  $f"
		done
		log "Parameter '$TOKEN' will be removed from the boot loader (backups: $BACKUP_ROOT)."
		log "A reboot is required after the change."
		if [ "$DRY_RUN" = 1 ]; then
			log "(dry-run) removing modprobe config and boot loader changes skipped"
			return 0
		fi
		if ! confirm "Allow removing the parameter from the boot loader ($state_method)?"; then
			log "Boot loader change NOT reverted. $STATE kept."
			remove_modprobe_conf
			exit 3
		fi

		backup_state_files
		case "$state_method" in
		kernelstub)
			kernelstub -d "$TOKEN"
			;;
		sd_boot)
			for f in $(read_state_files); do
				if [ "$f" = "/etc/kernel/cmdline" ]; then
					remove_kernel_cmdline_token "$f"
				else
					edit_sd_entry_remove "$f"
				fi
			done
			;;
		grubby)
			if command -v grubby >/dev/null 2>&1; then
				grubby --update-kernel=ALL --remove-args="$TOKEN"
			else
				warn "grubby not found — remove the parameter from BLS entries manually."
			fi
			for f in $(read_state_files); do
				if [ "$f" = "/etc/kernel/cmdline" ]; then
					remove_kernel_cmdline_token "$f"
				fi
			done
			;;
		rpi_cmdline)
			for f in $(read_state_files); do
				edit_rpi_cmdline_remove "$f"
			done
			;;
		grub_default)
			if [ "$state_added" = 1 ]; then
				edit_grub_default_remove /etc/default/grub
				if ! run_grub_update; then
					warn "Failed to regenerate GRUB after removing the parameter."
					log "Backup: $BACKUP_RUN/etc/default/grub"
				fi
			fi
			;;
		*)
			warn "Unknown method in state: $state_method; remove the parameter manually."
			;;
		esac
		rm -f "$STATE"
		log "Removed state $STATE"
	fi

	remove_modprobe_conf
	if [ -z "$state_method" ]; then
		if [ "$DRY_RUN" = 1 ]; then
			log "(dry-run) module reload skipped"
		else
			reload_module
		fi
	fi
	remove_host_profile
	log "Done. Reboot the system."
}

cmd_check() {
	print_check
}

# ------------------------------------------------------------------ main ---
while [ $# -gt 0 ]; do
	case "$1" in
	install|uninstall|check)
		ACTION=$1
		;;
	--dry-run)
		DRY_RUN=1
		;;
	-h|--help)
		usage
		exit 0
		;;
	*)
		echo "Unknown argument: $1" >&2
		usage >&2
		exit 2
		;;
	esac
	shift
done

case "$ACTION" in
install) cmd_install ;;
uninstall) cmd_uninstall ;;
check) cmd_check ;;
esac