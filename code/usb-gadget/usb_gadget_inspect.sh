#!/usr/bin/env bash
# Read-only inspection of USB gadget/configfs/UDC state on the board.
# Usage: sudo ./usb_gadget_inspect.sh [gadget_name]
# Default gadget name: rockchip. If another name is given and exists, inspect it.

set -u

if [ "$(id -u)" -ne 0 ]; then
    echo "Please run as root: sudo $0 [gadget_name]" >&2
    exit 1
fi

GADGET_NAME="${1:-rockchip}"
GADGET_ROOT="/sys/kernel/config/usb_gadget"
GADGET="$GADGET_ROOT/$GADGET_NAME"

section()
{
    printf '\n===== %s =====\n' "$*"
}

show_file()
{
    printf '%s: ' "${1##*/}"
    if [ -r "$1" ]; then
        cat "$1"
    else
        printf '(missing or unreadable)\n'
    fi
}

section "system and kernel"
printf 'kernel: '; uname -r
printf 'uptime: '; cut -d' ' -f1 /proc/uptime
printf 'configfs mount: '
mount | grep ' on /sys/kernel/config ' || echo 'not mounted'
ls -ld /sys/kernel/config /sys/kernel/config/usb_gadget 2>&1 || true

section "UDC devices and state"
ls -l /sys/class/udc 2>&1 || true
for U in /sys/class/udc/*; do
    [ -e "$U" ] || { echo '(no UDC under /sys/class/udc)'; break; }
    echo "--- $U"
    for f in state current_speed maximum_speed function; do
        show_file "$U/$f"
    done
done

section "gadget $GADGET_NAME (read-only)"
if [ ! -d "$GADGET" ]; then
    echo "gadget directory does not exist: $GADGET"
    echo "available gadgets under $GADGET_ROOT:"
    find "$GADGET_ROOT" -mindepth 1 -maxdepth 1 -type d -printf '  %f\n' 2>/dev/null || true
    exit 0
fi

for f in UDC idVendor idProduct bcdUSB bcdDevice \
         bDeviceClass bDeviceSubClass bDeviceProtocol; do
    show_file "$GADGET/$f"
done

section "strings"
find "$GADGET/strings" -maxdepth 2 -type f \
    -exec sh -c 'for f do printf "%s: " "$f"; cat "$f"; echo; done' sh {} + 2>/dev/null || true

section "configurations and linked functions"
for c in "$GADGET"/configs/*; do
    [ -d "$c" ] || continue
    echo "--- $c"
    find "$c" -maxdepth 3 -printf '%y %p -> %l\n' 2>/dev/null || true
done

section "declared functions"
find "$GADGET/functions" -mindepth 1 -maxdepth 2 -printf '%y %p -> %l\n' 2>/dev/null || true

section "user-space gadget managers"
ps -ef | grep -Ei 'usbdevice|gadget|adbd|rockchip|configfs' | grep -v grep || true
systemctl list-units --all --type=service 2>/dev/null | grep -Ei 'usb|gadget|adbd' || true

section "dmesg (gadget/UDC related, tail)"
dmesg | grep -iE 'dwc3|udc|gadget|usb.*(device|config)|configfs' | tail -40 || true

section "modules"
lsmod | grep -E 'libcomposite|usb_f|dwc3' || true

echo
echo 'Read-only inspection complete; no configfs or UDC files were changed.'