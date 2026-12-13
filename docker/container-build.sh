#!/bin/bash
set -e

TARGET_NAME="${TARGET_NAME:-WAP610N}"
export PATH="/workspace/tools/arm-uclibc-3.4.6/bin:$PATH"
mkdir -p /workspace/output

echo "--> Step 1: Preparing clean staging rootfs from rootfs-star..."
[ -f /workspace/vendor/mtlk/driver/mtlk.ko ] || { echo "❌ ERROR: vendor/mtlk/driver/mtlk.ko not found"; exit 1; }
[ -d /workspace/rootfs-star ] || { echo "❌ ERROR: rootfs-star not found"; exit 1; }

rm -rf /workspace/rootfs
cp -a /workspace/rootfs-star /workspace/rootfs

ln -sf bin/busybox /workspace/rootfs/init 2>/dev/null || true
ln -sf ../bin/busybox /workspace/rootfs/sbin/init 2>/dev/null || true
ln -sf bin/busybox /workspace/rootfs/linuxrc 2>/dev/null || true
ln -sf busybox /workspace/rootfs/bin/sh 2>/dev/null || true

if [ -f /workspace/kernel/linux-2.6.16-star/arch/arm/boot/bootp/mkcsum.c ]; then
	gcc -O2 /workspace/kernel/linux-2.6.16-star/arch/arm/boot/bootp/mkcsum.c -lz -o /workspace/kernel/linux-2.6.16-star/arch/arm/boot/bootp/mkcsum
	chmod +x /workspace/kernel/linux-2.6.16-star/arch/arm/boot/bootp/mkcsum
fi

which arm-linux-gcc >/dev/null || { echo "❌ ERROR: arm-linux-gcc not in PATH"; exit 1; }
which arm-linux-uclibc-gcc >/dev/null || { echo "❌ ERROR: arm-linux-uclibc-gcc not in PATH"; exit 1; }

echo "--> Step 2: Configuring board target star-6.7.2-mtlk-U-Media-vela..."
./make_nv.sh reconf star-6.7.2-mtlk-U-Media-vela || { echo "❌ ERROR: make_nv.sh reconf failed"; exit 1; }

echo "--> Step 3: Compiling Kernel, Apps, and RootFS (${TARGET_NAME})..."
./make_nv.sh build vendor/mtlk "${TARGET_NAME}" || { echo "❌ ERROR: make_nv.sh build failed"; exit 1; }

if [ -n "${CURRENT_UID:-}" ] && [ -n "${CURRENT_GID:-}" ]; then
	chown -R "${CURRENT_UID}:${CURRENT_GID}" /workspace/output /workspace/images 2>/dev/null || true
else
	chmod -R u+rwX,go+rX /workspace/output /workspace/images 2>/dev/null || true
fi
ls -lh /workspace/output/
