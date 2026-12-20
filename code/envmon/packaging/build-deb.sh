#!/usr/bin/env bash
# Usage: bash code/envmon/packaging/build-deb.sh [VERSION]
# Optional: OUTDIR=/tmp/out bash ... (default: <repo>/build)
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
VERSION=${1:-1.0.0-3}
ARCH=arm64
OUTDIR=${OUTDIR:-"$ROOT/build"}
KDIR=${KDIR:-"$HOME/lubancat/kernel"}
KVER=$(make -s -C "$KDIR" ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- kernelrelease)
[ "$KVER" = "4.19.232-labserdev" ] || {
    echo "This package targets the board's 4.19.232-labserdev kernel; got $KVER" >&2
    exit 1
}

make -C "$ROOT/code/envmon" clean
make -C "$ROOT/code/envmon"
for d in 09_labssd 11_labdht 12_labesp; do
    make -C "$ROOT/code/my_drivers/$d" clean
    make -C "$ROOT/code/my_drivers/$d"
done
file "$ROOT/code/envmon/envmon" | grep -q 'ARM aarch64' || {
    echo "envmon is not an AArch64 ELF" >&2
    exit 1
}
for f in "$ROOT"/code/my_drivers/{09_labssd/labssd,11_labdht/labdht11,12_labesp/labesp}.ko; do
    modinfo "$f" | grep -q "vermagic:.*$KVER " || {
        echo "vermagic mismatch: $f" >&2
        exit 1
    }
done

PKG="$OUTDIR/envmon_${VERSION}_${ARCH}"
DEB="$OUTDIR/envmon_${VERSION}_${ARCH}.deb"
rm -rf "$PKG"
mkdir -p "$PKG/DEBIAN" "$PKG/usr/local/bin" \
         "$PKG/etc/systemd/system" "$PKG/etc/modules-load.d" \
         "$PKG/lib/modules/$KVER/extra" "$PKG/usr/share/doc/envmon"
install -m 0755 "$ROOT/code/envmon/envmon" "$PKG/usr/local/bin/envmon"
install -m 0644 "$ROOT/code/envmon/envmon.service" "$PKG/etc/systemd/system/envmon.service"
install -m 0644 "$ROOT/code/envmon/envmon.modules.conf" "$PKG/etc/modules-load.d/envmon.conf"
install -m 0644 "$ROOT/code/envmon/README.md" "$PKG/usr/share/doc/envmon/README.md"
install -m 0644 "$ROOT/code/my_drivers/09_labssd/labssd.ko" "$PKG/lib/modules/$KVER/extra/"
install -m 0644 "$ROOT/code/my_drivers/11_labdht/labdht11.ko" "$PKG/lib/modules/$KVER/extra/"
install -m 0644 "$ROOT/code/my_drivers/12_labesp/labesp.ko" "$PKG/lib/modules/$KVER/extra/"
sed -e "s/@VERSION@/$VERSION/" "$ROOT/code/envmon/packaging/control.in" > "$PKG/DEBIAN/control"
sed -e "s/@KERNEL_RELEASE@/$KVER/" "$ROOT/code/envmon/packaging/postinst.in" > "$PKG/DEBIAN/postinst"
chmod 0755 "$PKG/DEBIAN/postinst"
dpkg-deb --build --root-owner-group "$PKG" "$DEB"
dpkg-deb --info "$DEB" | grep -E 'Package:|Version:|Architecture:'
echo "Built: $DEB"
