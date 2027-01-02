#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# PureCore Linux ALSA raw bulk plugin installer.
#
# Builds the plugin from source for the current machine (x86_64, aarch64,
# armv7l/armv6l, i686, riscv64, ...) and installs it without kernel changes.
# Supports Debian/Ubuntu/Raspberry Pi OS/Armbian (apt), Fedora/RHEL/Rocky/
# Alma (dnf/yum), Arch/Manjaro (pacman), openSUSE/SLES (zypper), Alpine/
# postmarketOS (apk), Void (xbps), Gentoo (emerge) and Clear Linux.
#
# Usage:
#   sudo ./purecore-alsa-install.sh              # build + install
#   sudo ./purecore-alsa-install.sh --no-deps    # do not install packages
#   sudo ./purecore-alsa-install.sh --no-loopback # skip snd-aloop bridge service
#   ./purecore-alsa-install.sh --check           # show environment/state
#   sudo ./purecore-alsa-install.sh --uninstall
set -eu

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
MODE=install
INSTALL_DEPS=1
DRY_RUN=0
NO_CONFIG=0
INSTALL_LOOPBACK=1
STATE_FILE=/etc/purecore-alsa.state
DOC_DIR=/usr/share/doc/purecore-alsa
UDEV_RULE=/etc/udev/rules.d/60-purecore-raw.rules
CONF_STATE=""
CONF_MODE=""

for arg in "$@"; do
    case "$arg" in
        install) MODE=install ;;
        uninstall|--uninstall|remove) MODE=uninstall ;;
        check|--check) MODE=check ;;
        --no-deps) INSTALL_DEPS=0 ;;
        --no-config) NO_CONFIG=1 ;;
        --no-loopback) INSTALL_LOOPBACK=0 ;;
        --dry-run) DRY_RUN=1 ;;
        -h|--help)
            sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            echo "Unknown argument: $arg" >&2
            exit 2
            ;;
    esac
done

if [ "$(uname -s 2>/dev/null || echo unknown)" != "Linux" ]; then
    echo "This installer is for Linux hosts only." >&2
    exit 1
fi

ARCH=$(uname -m)
OS_NAME="Linux"
OS_ID=""
OS_LIKE=""
if [ -r /etc/os-release ]; then
    # shellcheck disable=SC1091
    . /etc/os-release
    OS_NAME=${PRETTY_NAME:-${NAME:-Linux}}
    OS_ID=${ID:-}
    OS_LIKE=${ID_LIKE:-}
fi

# Root privilege helper.
if [ "$(id -u)" -eq 0 ]; then
    SUDO=""
elif command -v sudo >/dev/null 2>&1; then
    SUDO="sudo"
elif command -v doas >/dev/null 2>&1; then
    SUDO="doas"
else
    SUDO=""
fi

run_root() {
    if [ "$(id -u)" -eq 0 ]; then
        "$@"
    elif [ -n "$SUDO" ]; then
        $SUDO "$@"
    else
        echo "Root privileges are required (sudo/doas not found)." >&2
        exit 1
    fi
}

detect_pm() {
    case "$OS_ID $OS_LIKE" in
        *debian*|*ubuntu*|*raspbian*|*armbian*|*kali*|*devuan*|*mint*|*pop*|*elementary*|*neon*)
            command -v apt-get >/dev/null 2>&1 && { echo apt; return; } ;;
        *fedora*|*rhel*|*centos*|*rocky*|*almalinux*|*ol*|*nobara*|*bazzite*)
            command -v dnf >/dev/null 2>&1 && { echo dnf; return; }
            command -v yum >/dev/null 2>&1 && { echo yum; return; } ;;
        *arch*|*manjaro*|*endeavouros*|*garuda*)
            command -v pacman >/dev/null 2>&1 && { echo pacman; return; } ;;
        *opensuse*|*suse*|*sles*|*sled*)
            command -v zypper >/dev/null 2>&1 && { echo zypper; return; } ;;
        *alpine*|*postmarketos*)
            command -v apk >/dev/null 2>&1 && { echo apk; return; } ;;
        *void*)
            command -v xbps-install >/dev/null 2>&1 && { echo xbps; return; } ;;
        *gentoo*|*funtoo*)
            command -v emerge >/dev/null 2>&1 && { echo emerge; return; } ;;
        *clear-linux*|*clear*)
            command -v swupd >/dev/null 2>&1 && { echo swupd; return; } ;;
    esac
    command -v apt-get >/dev/null 2>&1 && { echo apt; return; }
    command -v dnf >/dev/null 2>&1 && { echo dnf; return; }
    command -v yum >/dev/null 2>&1 && { echo yum; return; }
    command -v pacman >/dev/null 2>&1 && { echo pacman; return; }
    command -v zypper >/dev/null 2>&1 && { echo zypper; return; }
    command -v apk >/dev/null 2>&1 && { echo apk; return; }
    command -v xbps-install >/dev/null 2>&1 && { echo xbps; return; }
    command -v emerge >/dev/null 2>&1 && { echo emerge; return; }
    command -v swupd >/dev/null 2>&1 && { echo swupd; return; }
    echo none
}

if [ "$OS_ID" = "nixos" ]; then
    echo "NixOS uses an immutable /nix store and has no FHS /usr/lib/alsa-lib." >&2
    echo "Build the plugin in a nix-shell/FHS environment and add pcm.purecore_raw" >&2
    echo "via configuration.nix services.pipewire/alsa or NIXOS_OZONE/FHS; automatic" >&2
    echo "system-wide install is not supported on NixOS." >&2
    exit 1
fi

PM=$(detect_pm)
CC_BIN=""
find_cc() {
    for c in "${CC:-}" cc gcc clang; do
        [ -n "$c" ] || continue
        if command -v "$c" >/dev/null 2>&1; then CC_BIN=$c; return 0; fi
    done
    return 1
}
find_cc || true

deps_ok() {
    [ -n "${CC_BIN:-}" ] || return 1
    command -v make >/dev/null 2>&1 || return 1
    command -v pkg-config >/dev/null 2>&1 || return 1
    pkg-config --exists alsa libusb-1.0 2>/dev/null || return 1
    printf '#include <alsa/asoundlib.h>\n#include <libusb-1.0/libusb.h>\n' |
        "$CC_BIN" -E - >/dev/null 2>&1 || return 1
    return 0
}

install_deps() {
    echo "Installing build dependencies via $PM..."
    case "$PM" in
        apt)
            run_root env DEBIAN_FRONTEND=noninteractive apt-get update
            run_root env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
                build-essential pkg-config libasound2-dev libusb-1.0-0-dev
            ;;
        dnf)
            run_root dnf install -y gcc make pkgconf-pkg-config alsa-lib-devel libusb1-devel ||
                run_root dnf install -y gcc make pkgconfig alsa-lib-devel libusb1-devel
            ;;
        yum)
            run_root yum install -y gcc make pkgconfig alsa-lib-devel libusb1-devel
            ;;
        pacman)
            run_root pacman -S --needed --noconfirm base-devel pkgconf alsa-lib libusb
            ;;
        zypper)
            run_root zypper --non-interactive install gcc make pkg-config alsa-devel libusb-1_0-devel
            ;;
        apk)
            run_root apk add --no-cache build-base pkgconf alsa-lib-dev libusb-dev
            ;;
        xbps)
            run_root xbps-install -Sy base-devel pkgconf alsa-lib-devel libusb-devel
            ;;
        emerge)
            run_root emerge --ask=n --noreplace sys-devel/gcc sys-devel/make dev-util/pkgconf \
                media-libs/alsa-lib dev-libs/libusb
            ;;
        swupd)
            run_root swupd bundle-add c-basic devpkg-alsa-lib devpkg-libusb1 devpkg-pkg-config
            ;;
        *)
            echo "No supported package manager found. Install C compiler, make," >&2
            echo "pkg-config and development headers for ALSA and libusb-1.0, e.g.:" >&2
            echo "  Debian/Ubuntu/Raspberry Pi OS/Armbian:" >&2
            echo "    build-essential pkg-config libasound2-dev libusb-1.0-0-dev" >&2
            echo "  Fedora/RHEL: gcc make pkgconf-pkg-config alsa-lib-devel libusb1-devel" >&2
            echo "  Arch: base-devel pkgconf alsa-lib libusb" >&2
            echo "  openSUSE: gcc make pkg-config alsa-devel libusb-1_0-devel" >&2
            echo "  Alpine: build-base pkgconf alsa-lib-dev libusb-dev" >&2
            return 1
            ;;
    esac
    find_cc || true
}

alsa_plugin_dir() {
    d=$(pkg-config --variable=libdir alsa 2>/dev/null || true)
    if [ -n "$d" ] && [ -d "$d/alsa-lib" ]; then
        echo "$d/alsa-lib"
        return
    fi
    for cand in /usr/lib/*-linux-gnu/alsa-lib /usr/lib64/alsa-lib \
                /usr/lib/alsa-lib /usr/local/lib/alsa-lib; do
        if [ -d "$cand" ]; then
            echo "$cand"
            return
        fi
    done
    if [ -n "$d" ]; then echo "$d/alsa-lib"; else echo /usr/lib/alsa-lib; fi
}

state_get() {
    key=$1
    [ -r "$STATE_FILE" ] || return 0
    sed -n "s/^${key}=//p" "$STATE_FILE" | head -1
}

remove_config() {
    conf=$(state_get CONF)
    mode=$(state_get CONF_MODE)
    if [ -z "$conf" ]; then
        if [ -f /etc/alsa/conf.d/60-purecore-raw.conf ]; then
            conf=/etc/alsa/conf.d/60-purecore-raw.conf
            mode=file
        elif [ -f /etc/asound.conf ] && grep -q 'pcm.purecore_raw' /etc/asound.conf 2>/dev/null; then
            conf=/etc/asound.conf
            mode=appended
        else
            return 0
        fi
    fi
    if [ "$mode" = "file" ]; then
        [ -f "$conf" ] && run_root rm -f "$conf"
    elif [ "$mode" = "appended" ]; then
        if [ -f "$conf" ] && grep -q '^# BEGIN PureCore ALSA plugin' "$conf" 2>/dev/null; then
            tmp=$(mktemp)
            awk '
                /^# BEGIN PureCore ALSA plugin/ {skip=1; next}
                /^# END PureCore ALSA plugin/ {skip=0; next}
                !skip {print}
            ' "$conf" > "$tmp"
            run_root install -m 0644 "$tmp" "$conf"
            rm -f "$tmp"
        fi
    fi
}

install_config() {
    snippet=$(mktemp)
    cat >"$snippet" <<'EOF'
# PureCore raw bulk PCM/DSD ALSA plugin (installed by purecore-alsa-install.sh)
pcm.purecore_raw {
    type purecore_raw
    time_fill_ms 5
    hint {
        show on
        description "PureCore Raw USB bulk (PCM + native DSD)"
    }
}
EOF
    if [ "$NO_CONFIG" -eq 1 ]; then
        rm -f "$snippet"
        echo "  config:  skipped (--no-config)"
        CONF_STATE=""
        CONF_MODE=""
        return 0
    fi
    uses_confd=0
    if [ -r /usr/share/alsa/alsa.conf ] &&
       grep -q '/etc/alsa/conf.d' /usr/share/alsa/alsa.conf 2>/dev/null; then
        uses_confd=1
    fi
    if [ "$uses_confd" -eq 1 ]; then
        conf=/etc/alsa/conf.d/60-purecore-raw.conf
        run_root install -d /etc/alsa/conf.d
        run_root install -m 0644 "$snippet" "$conf"
        CONF_STATE=$conf
        CONF_MODE=file
    else
        conf=/etc/asound.conf
        if [ ! -f "$conf" ]; then
            run_root sh -c ': > "$1"' sh "$conf"
            run_root chmod 0644 "$conf"
            appended=no
        else
            appended=yes
        fi
        if ! grep -q 'pcm.purecore_raw' "$conf" 2>/dev/null; then
            run_root sh -c '
                {
                    echo ""
                    echo "# BEGIN PureCore ALSA plugin"
                    cat "$1"
                    echo "# END PureCore ALSA plugin"
                } >> "$2"
            ' sh "$snippet" "$conf"
            appended=yes
        fi
        CONF_STATE=$conf
        if [ "$appended" = yes ]; then CONF_MODE=appended; else CONF_MODE=file; fi
    fi
    rm -f "$snippet"
    echo "  config:  $CONF_STATE ($CONF_MODE)"
    return 0
}

if [ "$MODE" = "check" ]; then
    echo "OS:       $OS_NAME"
    echo "Arch:     $ARCH"
    echo "Package:  $PM"
    echo "Compiler: ${CC_BIN:-missing}"
    if deps_ok; then echo "Deps:     OK (alsa, libusb-1.0)"; else echo "Deps:     MISSING"; fi
    plugin_dir=$(alsa_plugin_dir)
    if [ -f "$plugin_dir/libasound_module_pcm_purecore_raw.so" ]; then
        echo "Plugin:   $plugin_dir/libasound_module_pcm_purecore_raw.so"
    else
        echo "Plugin:   not installed ($plugin_dir)"
    fi
    [ -f "$UDEV_RULE" ] && echo "udev:     $UDEV_RULE" || echo "udev:     not installed"
    if [ -f /etc/alsa/conf.d/60-purecore-raw.conf ]; then
        echo "Config:   /etc/alsa/conf.d/60-purecore-raw.conf"
    elif [ -f /etc/asound.conf ] && grep -q 'pcm.purecore_raw' /etc/asound.conf 2>/dev/null; then
        echo "Config:   /etc/asound.conf"
    else
        echo "Config:   not installed"
    fi
    if [ -f /usr/bin/purecore-loopback-bridge ]; then
        echo "Bridge:   /usr/bin/purecore-loopback-bridge"
    else
        echo "Bridge:   not installed"
    fi
    if [ -f /usr/lib/purecore/libpurecore_alsa_alias.so ]; then
        echo "Alias:    /usr/lib/purecore/libpurecore_alsa_alias.so (HQPlayer PureCore Bridge label)"
    fi
    if [ -f /etc/modules-load.d/purecore-loopback.conf ] && grep -q '^snd-aloop$' /etc/modules-load.d/purecore-loopback.conf 2>/dev/null; then
        echo "Loopback: snd-aloop autoload configured"
    else
        echo "Loopback: not configured"
    fi
    if [ -r /proc/asound/cards ]; then
        lb_id=$(awk '/\]: Loopback - /{gsub(/^[ \t]+/, "", $2); print $2}' /proc/asound/cards | tr -d '[]' | head -1)
        [ -n "$lb_id" ] && echo "Loopback: kernel card id '${lb_id}'"
    fi
    if command -v systemctl >/dev/null 2>&1; then
        systemctl is-active --quiet purecore-loopback.service 2>/dev/null &&
            echo "Service:  active" || echo "Service:  inactive/not installed"
    fi
    exit 0
fi

if [ "$MODE" = "uninstall" ]; then
    plugin_dir=$(alsa_plugin_dir)
    echo "Uninstalling PureCore ALSA plugin ($OS_NAME, $ARCH)..."
    if [ "$DRY_RUN" -eq 1 ]; then
        echo "  would remove plugin from $plugin_dir"
        echo "  would remove $UDEV_RULE, ALSA config, docs, loopback bridge/service"
        exit 0
    fi
    if command -v systemctl >/dev/null 2>&1; then
        run_root systemctl disable --now purecore-loopback.service 2>/dev/null || true
    fi
    run_root rm -f /etc/systemd/system/purecore-loopback.service \
        /usr/bin/purecore-loopback-bridge \
        /usr/lib/purecore/libpurecore_alsa_alias.so \
        /etc/modules-load.d/purecore-loopback.conf \
        /etc/modprobe.d/purecore-loopback.conf
    if [ -f /usr/local/share/applications/hqplayer6desktop.desktop ] &&
       grep -q 'libpurecore_alsa_alias.so' /usr/local/share/applications/hqplayer6desktop.desktop 2>/dev/null; then
        run_root rm -f /usr/local/share/applications/hqplayer6desktop.desktop
    fi
    run_root rmdir /usr/lib/purecore 2>/dev/null || true
    if command -v systemctl >/dev/null 2>&1; then
        run_root systemctl daemon-reload 2>/dev/null || true
    fi
    run_root rm -f "$plugin_dir/libasound_module_pcm_purecore_raw.so"
    run_root rm -f "$UDEV_RULE"
    remove_config
    run_root rm -rf "$DOC_DIR" "$STATE_FILE"
    if command -v udevadm >/dev/null 2>&1; then
        $SUDO udevadm control --reload-rules 2>/dev/null || true
        $SUDO udevadm trigger --subsystem-match=usb --attr-match=idVendor=1209 2>/dev/null || true
    fi
    echo "Done."
    exit 0
fi

# ---- install ----
echo "PureCore ALSA raw bulk plugin installer"
echo "  OS:       $OS_NAME"
echo "  Arch:     $ARCH"
echo "  Package:  $PM"

if ! deps_ok; then
    if [ "$INSTALL_DEPS" -eq 1 ]; then
        if [ "$DRY_RUN" -eq 1 ]; then
            echo "  would install build dependencies via $PM"
        else
            install_deps
        fi
    fi
fi
if ! deps_ok; then
    echo "Missing build dependencies (C compiler, make, pkg-config, ALSA and" >&2
    echo "libusb-1.0 development headers). Re-run without --no-deps or install" >&2
    echo "them manually." >&2
    exit 1
fi

plugin_dir=$(alsa_plugin_dir)
echo "  Plugin:   $plugin_dir"
if [ "$DRY_RUN" -eq 1 ]; then
    echo "  would build and install into $plugin_dir"
    echo "  would install udev rule $UDEV_RULE"
    echo "  would install ALSA config"
    if [ "$INSTALL_LOOPBACK" -eq 1 ]; then
        echo "  would install snd-aloop bridge + systemd service"
    fi
    exit 0
fi

build_dir=$(mktemp -d)
trap 'rm -rf "$build_dir"' EXIT
cp "$HERE/Makefile" "$HERE/purecore_raw.h" "$HERE/pcm_purecore_raw.c" \
   "$HERE/purecore_raw_transport.c" "$HERE/purecore_loopback_bridge.c" \
   "$HERE/purecore_alsa_alias.c" "$build_dir/"
echo "Building for $ARCH..."
make -C "$build_dir" CC="$CC_BIN" >/dev/null
so="$build_dir/libasound_module_pcm_purecore_raw.so"
bridge="$build_dir/purecore-loopback-bridge"
alias_so="$build_dir/libpurecore_alsa_alias.so"
[ -f "$so" ] || { echo "Build failed: $so not produced" >&2; exit 1; }
[ -f "$bridge" ] || { echo "Build failed: $bridge not produced" >&2; exit 1; }
[ -f "$alias_so" ] || { echo "Build failed: $alias_so not produced" >&2; exit 1; }

run_root install -d "$plugin_dir"
run_root install -m 0644 "$so" "$plugin_dir/libasound_module_pcm_purecore_raw.so"
echo "  installed plugin"

run_root install -d "$DOC_DIR"
for f in purecore_raw.conf example.asoundrc README.md README.ru.md; do
    if [ -f "$HERE/$f" ]; then
        run_root install -m 0644 "$HERE/$f" "$DOC_DIR/$f"
    fi
done

if [ -d /etc/udev ] || command -v udevadm >/dev/null 2>&1; then
    run_root install -d /etc/udev/rules.d
    run_root install -m 0644 "$HERE/60-purecore-raw.rules" "$UDEV_RULE"
    if command -v udevadm >/dev/null 2>&1; then
        $SUDO udevadm control --reload-rules 2>/dev/null || true
        $SUDO udevadm trigger --subsystem-match=usb --attr-match=idVendor=1209 2>/dev/null || true
    fi
    echo "  installed udev rule: $UDEV_RULE"
else
    echo "  no udev found; ensure /dev/bus/usb is accessible to the audio user"
fi

install_config

loopback_state=no
if [ "$INSTALL_LOOPBACK" -eq 1 ]; then
    run_root install -m 0755 "$bridge" /usr/bin/purecore-loopback-bridge
    run_root install -d /usr/lib/purecore
    run_root install -m 0755 "$alias_so" /usr/lib/purecore/libpurecore_alsa_alias.so
    if [ -f /usr/share/applications/hqplayer6desktop.desktop ]; then
        run_root install -d /usr/local/share/applications
        sed 's|^Exec=.*|Exec=env LD_PRELOAD=/usr/lib/purecore/libpurecore_alsa_alias.so /usr/bin/hqplayer6desktop %U|' \
            /usr/share/applications/hqplayer6desktop.desktop \
            > "$build_dir/hqplayer6desktop.desktop"
        run_root install -m 0644 "$build_dir/hqplayer6desktop.desktop" \
            /usr/local/share/applications/hqplayer6desktop.desktop
        if command -v update-desktop-database >/dev/null 2>&1; then
            $SUDO update-desktop-database -q /usr/local/share/applications 2>/dev/null || true
        fi
        echo "  installed HQPlayer label alias: PureCore Bridge"
    fi
    run_root install -d /etc/modules-load.d
    printf 'snd-aloop\n' > "$build_dir/purecore-loopback.conf"
    run_root install -m 0644 "$build_dir/purecore-loopback.conf" \
        /etc/modules-load.d/purecore-loopback.conf
    printf '# PureCore loopback card id (clearer name in players)\noptions snd-aloop id=PureCoreBridge\n' \
        > "$build_dir/purecore-loopback-modprobe.conf"
    run_root install -d /etc/modprobe.d
    run_root install -m 0644 "$build_dir/purecore-loopback-modprobe.conf" \
        /etc/modprobe.d/purecore-loopback.conf
    run_root install -d /etc/systemd/system
    run_root install -m 0644 "$HERE/purecore-loopback.service" \
        /etc/systemd/system/purecore-loopback.service
    if command -v modprobe >/dev/null 2>&1; then
        run_root modprobe snd-aloop 2>/dev/null || true
    fi
    if command -v systemctl >/dev/null 2>&1; then
        run_root systemctl daemon-reload 2>/dev/null || true
        run_root systemctl enable --now purecore-loopback.service 2>/dev/null || true
    fi
    loopback_state=yes
    echo "  installed loopback bridge: /usr/bin/purecore-loopback-bridge"
    echo "  installed service: purecore-loopback.service (snd-aloop -> purecore_raw)"
else
    echo "  loopback bridge: skipped (--no-loopback)"
fi

run_root sh -c '
    printf "PLUGIN=%s\nUDEV=%s\nCONF=%s\nCONF_MODE=%s\nLOOPBACK=%s\n" "$1" "$2" "$3" "$4" "$5" > "$6"
' sh "$plugin_dir/libasound_module_pcm_purecore_raw.so" "$UDEV_RULE" \
    "$CONF_STATE" "$CONF_MODE" "$loopback_state" "$STATE_FILE"

if command -v aplay >/dev/null 2>&1 && [ "$NO_CONFIG" -eq 0 ]; then
    if aplay -L 2>/dev/null | grep -q '^purecore_raw$'; then
        echo "  ALSA config check: purecore_raw visible"
    fi
fi

echo "Done. Test with:"
echo "  aplay -D purecore_raw -f S32_LE -r 44100 -c 2 file.wav"
echo "  aplay -D purecore_raw -f DSD_U32_BE -r 88200 -c 2 -t raw file.raw"
echo "For MPD/squeezelite select the ALSA PCM device 'purecore_raw'."
echo "Hardware-like loopback: select the ALSA card 'PureCoreBridge' in your player"
echo "(hw:CARD=PureCoreBridge,DEV=0 or DEV=1); both devices work; HQP label is PureCore Bridge."
