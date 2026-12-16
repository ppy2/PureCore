#!/bin/sh

# mdev passes variables via environment:
# $ACTION = add/remove
# $MDEV = device name (e.g. card1)


# Skip internal I2S card
[ "$MDEV" = "card0" ] && exit 0

case "$ACTION" in
    add)
        # USB audio device connected
        sleep 1
        # Stop then start audio services (cleaner than restart)
        /etc/init.d/S01statusmonitor restart
        for service in /etc/init.d/S95*; do
            if [ -x "$service" ]; then
                "$service" stop
                "$service" start &
            fi
        done
        ;;
    remove)
        # USB audio device disconnected

        # Stop audio services to prevent 100% CPU usage (especially librespot)
        # They will be restarted when USB device is reconnected
        for service in /etc/init.d/S95*; do
            [ -x "$service" ] && "$service" stop &
        done
        ;;
esac