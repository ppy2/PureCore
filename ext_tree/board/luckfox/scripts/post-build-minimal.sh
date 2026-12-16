#!/bin/sh
# Minimal PureCore rootfs post-build: standard steps + remove network/logging leftovers.
set -ve

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
sh "$HERE/post-build.sh"

# No SSH/network services or persistent logs in the minimal rootfs.
rm -f "$TARGET_DIR/etc/init.d/S50dropbear" "$TARGET_DIR/etc/init.d/S40network" \
      "$TARGET_DIR/etc/init.d/S01syslogd" "$TARGET_DIR/etc/init.d/S02klogd" \
      "$TARGET_DIR/etc/init.d/S99dropbear"
rm -rf "$TARGET_DIR/etc/ssh" "$TARGET_DIR/etc/dropbear" "$TARGET_DIR/etc/network" \
       "$TARGET_DIR/etc/ssl" "$TARGET_DIR/usr/share/udhcpc" "$TARGET_DIR/var/log"
rm -f "$TARGET_DIR"/sbin/dropbear* "$TARGET_DIR"/usr/sbin/dropbear* \
      "$TARGET_DIR"/usr/bin/dropbear* "$TARGET_DIR"/usr/bin/ssh* \
      "$TARGET_DIR"/usr/bin/scp "$TARGET_DIR"/usr/bin/sftp \
      "$TARGET_DIR"/usr/sbin/sshd* "$TARGET_DIR"/usr/libexec/ssh-* \
      "$TARGET_DIR/usr/bin/wget" "$TARGET_DIR/usr/bin/curl" \
      "$TARGET_DIR/dev/log" 2>/dev/null || true
mkdir -p "$TARGET_DIR/var/log" "$TARGET_DIR/tmp"
chmod 1777 "$TARGET_DIR/tmp"

# Keep a silent UART login for recovery (no kernel/console logging).
if [ -f "$TARGET_DIR/etc/inittab" ]; then
    grep -q '^ttyS0::respawn:' "$TARGET_DIR/etc/inittab" || \
        printf 'ttyS0::respawn:/sbin/getty -L ttyS0 115200 vt100\n' >> "$TARGET_DIR/etc/inittab"
fi
