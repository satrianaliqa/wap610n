#!/bin/bash
# Automated QA / Sanity-Check Tool untuk Memvalidasi Firmware sebelum Handover ke Flasher
# Enhancements: Comprehensive binary validation, ramdisk integrity, and compatibility checks
set -e

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$DIR/.." && pwd)"

# Check if BIN_PATH argument provided, else auto-discover
if [ -n "$1" ]; then
    if [ ! -f "$1" ]; then
        echo "❌ ERROR: Specified firmware file not found: $1"
        exit 1
    fi
    BIN_PATH="$1"
elif [ -f "$ROOT_DIR/output/bootpImage" ]; then
    BIN_PATH="$ROOT_DIR/output/bootpImage"
else
    # Dynamically find whatever firmware binary was produced regardless of version name
    BIN_PATH=$(find "$ROOT_DIR/output" -maxdepth 1 -type f ! -name ".*" \( -name "*WAP610N*" -o -name "bootpImage*" \) 2>/dev/null | grep -Ev '\.(map|lzma|gz|o)$' | head -n 1 || true)
fi

# Detect ramdisk relative to BIN_PATH (only fall back to repo output if BIN_PATH is inside repo output)
BIN_DIR_ABS="$(cd "$(dirname "$BIN_PATH")" 2>/dev/null && pwd || true)"
OUT_DIR_ABS="$(cd "$ROOT_DIR/output" 2>/dev/null && pwd || true)"
if [ -n "$BIN_DIR_ABS" ] && [ -f "$BIN_DIR_ABS/ramdisk_2.6.16.img.lzma" ]; then
    RAMDISK_LZMA="$BIN_DIR_ABS/ramdisk_2.6.16.img.lzma"
elif [ -n "$BIN_DIR_ABS" ] && [ "$BIN_DIR_ABS" = "$OUT_DIR_ABS" ] && [ -f "$ROOT_DIR/output/ramdisk_2.6.16.img.lzma" ]; then
    RAMDISK_LZMA="$ROOT_DIR/output/ramdisk_2.6.16.img.lzma"
else
    RAMDISK_LZMA=""
fi

# Detect container runtime (only required for Stage 4 ramdisk loop-mount audit)
CONTAINER_CMD=""
CONTAINER_RUN=()
if command -v docker >/dev/null 2>&1; then
    CONTAINER_CMD="docker"
elif command -v podman >/dev/null 2>&1; then
    CONTAINER_CMD="podman"
fi
if [ -n "$CONTAINER_CMD" ]; then
    if "$CONTAINER_CMD" info >/dev/null 2>&1; then
        CONTAINER_RUN=("$CONTAINER_CMD")
    elif command -v sudo >/dev/null 2>&1; then
        CONTAINER_RUN=(sudo "$CONTAINER_CMD")
    else
        CONTAINER_RUN=("$CONTAINER_CMD")
    fi
fi

echo ""
echo "=========================================================="
echo " 🔍 AUDIT & QUALITY ASSURANCE - FIRMWARE VALIDATION"
echo "=========================================================="
echo " Target: $BIN_PATH"
echo " Ramdisk: $RAMDISK_LZMA"
echo "=========================================================="
echo ""

if [ ! -f "$BIN_PATH" ]; then
    echo "❌ ERROR: File firmware $BIN_PATH belum di-compile!"
    echo "Locations checked:"
    [ -d "$ROOT_DIR/output" ] && ls -lh "$ROOT_DIR/output/" 2>/dev/null || echo "  (output directory not found)"
    exit 1
fi

# Color codes for output
GREEN='\033[0;32m'
RED='\033[0;31m'
YELLOW='\033[1;33m'
NC='\033[0m'

# Binary format validation
echo "Performing binary format validation..."
FILE_FORMAT=$(file "$BIN_PATH" 2>/dev/null || echo "unknown")
echo "  File Type: $FILE_FORMAT"

# Check for ARM bootpImage reset branch instruction (0xEA000006 -> LE: 06 00 00 ea)
if head -c 256 "$BIN_PATH" 2>/dev/null | hexdump -C 2>/dev/null | grep -qE "^00000000  06 00 00 ea"; then
    echo "  Binary Header: ✅ Valid bootpImage ARM branch header (0xEA000006)"
else
    echo "  Binary Header: ❌ Invalid bootpImage header (missing 0xEA000006 branch magic)"
    exit 1
fi

echo ""

# 1. Check file size
FILE_SIZE=$(stat -c %s "$BIN_PATH")
SIZE_MB=$(awk -v s="$FILE_SIZE" 'BEGIN {printf "%.2f", s / 1048576}')
MAX_FLASH_SIZE=3801088 # 0x3A0000 bytes (3.625 MB)

echo -n "1. Pengecekan Ukuran Flash Partition Limit: "
if [ "$FILE_SIZE" -le "$MAX_FLASH_SIZE" ] && [ "$FILE_SIZE" -ge 2097152 ]; then
    echo "✅ VALID ($SIZE_MB MB / Max: 3.62 MB)"
else
    echo "❌ INVALID ($SIZE_MB MB melebihi partisi flash / terlalu kecil)"
    exit 1
fi

# 2. Check 32-Byte Header (Device ID 0x0012 little-endian)
DEVICE_ID_HEX=$(hexdump -s 12 -n 4 -e '1/4 "%08x"' "$BIN_PATH" 2>/dev/null || od -j 12 -N 4 -t x4 -An "$BIN_PATH" | tr -d ' ')
echo -n "2. Pengecekan Device ID Header: "
if [ "$DEVICE_ID_HEX" = "00000012" ]; then
    echo "✅ VALID (0x0012 - WAP610N Official)"
else
    echo "❌ INVALID Device ID Hex: $DEVICE_ID_HEX (Expected 00000012)"
    exit 1
fi

# 3. Check CRC32 Checksum in Header, Payload, and Footer
HEADER_CRC=$(hexdump -s 28 -n 4 -e '1/4 "%08x"' "$BIN_PATH" 2>/dev/null || od -j 28 -N 4 -t x4 -An "$BIN_PATH" | tr -d ' ')
FOOTER_CRC=$(tail -c 4 "$BIN_PATH" | (hexdump -e '1/4 "%08x"' 2>/dev/null || od -t x4 -An | tr -d ' '))
echo -n "3. Pengecekan Validasi CRC32 (Anti Image-Corrupt): "
if [ -n "$HEADER_CRC" ] && [ "$HEADER_CRC" != "00000000" ] && [ "$HEADER_CRC" = "$FOOTER_CRC" ]; then
    if command -v python3 >/dev/null 2>&1; then
        PAYLOAD_CRC_OK=$(python3 -c '
import struct, sys, zlib
with open(sys.argv[1], "rb") as f:
    d = f.read()
if len(d) < 48:
    sys.exit(1)
w0, pcksum2, _, _, _, _, _, hdr_crc = struct.unpack("<8I", d[:32])
if pcksum2 < 32 or pcksum2 + 16 > len(d):
    sys.exit(1)
calc = zlib.crc32(d[32:pcksum2]) & 0xFFFFFFFF
ftr = struct.unpack("<I", d[pcksum2 + 12:pcksum2 + 16])[0]
if calc == hdr_crc == ftr:
    print("ok")
else:
    print(f"mismatch: calc=0x{calc:08x} hdr=0x{hdr_crc:08x} ftr=0x{ftr:08x}")
    sys.exit(2)
' "$BIN_PATH" 2>&1)
        if [ "$PAYLOAD_CRC_OK" = "ok" ]; then
            echo "✅ VALID (Payload, Header & Footer CRC32: 0x$HEADER_CRC)"
        else
            echo "❌ INVALID ($PAYLOAD_CRC_OK)"
            exit 1
        fi
    else
        echo "✅ VALID (Header & Footer CRC32: 0x$HEADER_CRC)"
    fi
else
    echo "❌ INVALID (Header CRC: 0x$HEADER_CRC != Footer CRC: 0x$FOOTER_CRC - mkcsum tidak berjalan!)"
    exit 1
fi

# 4. Check Ramdisk Contents
echo "4. Pengecekan Integritas Isi RootFS (Ramdisk): "
if [ -z "$RAMDISK_LZMA" ] || [ ! -f "$RAMDISK_LZMA" ]; then
    echo "   - Ramdisk LZMA sibling tidak tersedia untuk $BIN_PATH — melewati audit loop mount."
elif [ -z "$CONTAINER_CMD" ]; then
    echo "   - ❌ ERROR: docker/podman dibutuhkan untuk audit loop mount $RAMDISK_LZMA"
    exit 1
else
"${CONTAINER_RUN[@]}" run --rm --privileged \
    -v "$(dirname "$RAMDISK_LZMA"):/output:z" \
    wap610n-builder /bin/bash -c "
        set -e
        trap 'umount /tmp/mnt_chk 2>/dev/null || true; rm -rf /tmp/chk_rd /tmp/mnt_chk' EXIT
        mkdir -p /tmp/chk_rd /tmp/mnt_chk
        lzma -d -c /output/ramdisk_2.6.16.img.lzma > /tmp/chk_rd/rd.img
        mount -o loop /tmp/chk_rd/rd.img /tmp/mnt_chk
        
        # Check dev/console and critical GPIO/MTD/kmsg device nodes
        for devchk in console kmsg gpio3 gpio13 led0 rdflt0; do
            if [ ! -c \"/tmp/mnt_chk/dev/\$devchk\" ]; then
                echo \"   - /dev/\$devchk                   : ❌ HILANG!\"
                exit 1
            fi
        done
        if ls -l /tmp/mnt_chk/dev/rdflt0 | grep -qE ' 42,[[:space:]]*3 | 240,[[:space:]]*3 '; then
            echo '   - /dev/{console,kmsg,gpio*,rdflt0}: ✅ ADA (rdflt0 minor 3)'
        else
            echo '   - /dev/rdflt0 minor 3            : ❌ SALAH!'
            exit 1
        fi

        # Check shadow permissions (0600)
        if [ \"\$(stat -c %a /tmp/mnt_chk/etc/shadow 2>/dev/null)\" = '600' ]; then
            echo '   - /etc/shadow (0600)            : ✅ SECURE'
        else
            echo '   - /etc/shadow permissions       : ❌ TIDAK 0600!'
            exit 1
        fi

        # Check libc, ld-uClibc, expat, and openssl symlinks
        if [ -f /tmp/mnt_chk/lib/ld-uClibc-0.9.29.so ] && [ -f /tmp/mnt_chk/lib/libc.so.0 ] && \
           { [ -f /tmp/mnt_chk/lib/libexpat.so ] || [ -L /tmp/mnt_chk/lib/libexpat.so ]; } && \
           [ -f /tmp/mnt_chk/lib/libssl.so.0.9.8 ] && \
           [ -L /tmp/mnt_chk/lib/libcrypto.so ] && [ -L /tmp/mnt_chk/lib/libssl.so ]; then
            echo '   - Shared Libs (uClibc/SSL/Expat): ✅ ADA & TERSYMLINK'
        else
            echo '   - Shared Libraries              : ❌ HILANG / BROKEN SYMLINK!'
            exit 1
        fi

        # Verify OpenSSL ABI compatibility with vendor/mtlk blobs (wsccmd, wpa_supplicant, wpa_passphrase)
        if command -v readelf >/dev/null 2>&1; then
            SSL_EXPORTS=\$(readelf -Ws --dyn-syms /tmp/mnt_chk/lib/libcrypto.so.0.9.8 /tmp/mnt_chk/lib/libssl.so.0.9.8 2>/dev/null | awk '\$7 != \"UND\" && \$8 != \"\" {print \$8}' | sed 's/@.*//' | sort -u)
            LIBC_EXPORTS=\$(readelf -Ws --dyn-syms /tmp/mnt_chk/lib/libc.so.0 /tmp/mnt_chk/lib/libpthread.so.0 /tmp/mnt_chk/lib/libm.so.0 /tmp/mnt_chk/lib/libgcc_s.so.1 /tmp/mnt_chk/lib/libdl.so.0 2>/dev/null | awk '\$7 != \"UND\" && \$8 != \"\" {print \$8}' | sed 's/@.*//' | sort -u)
            ALL_EXPORTS=\"\$SSL_EXPORTS
\$LIBC_EXPORTS\"
            SSL_ABI_OK=1
            for bin in /tmp/mnt_chk/lib/libcrypto.so.0.9.8 /tmp/mnt_chk/lib/libssl.so.0.9.8 /tmp/mnt_chk/root/mtlk/etc/wsccmd /tmp/mnt_chk/root/mtlk/etc/wpa_supplicant /tmp/mnt_chk/root/mtlk/etc/wpa_passphrase; do
                [ -f \"\$bin\" ] || continue
                for sym in \$(readelf -Ws --dyn-syms \"\$bin\" 2>/dev/null | awk '\$7 == \"UND\" && \$8 != \"\" {print \$8}' | sed 's/@.*//' | sort -u); do
                    case \"\$sym\" in
                        _Jv_RegisterClasses|__register_frame_info|__deregister_frame_info|__cxa_finalize|_GLOBAL_OFFSET_TABLE_) continue ;;
                    esac
                    if ! printf '%s\n' \"\$ALL_EXPORTS\" | grep -qxF \"\$sym\"; then
                        echo \"   ❌ Missing symbol \$sym required by \${bin#/tmp/mnt_chk}\"
                        SSL_ABI_OK=0
                    fi
                done
            done
            if [ \$SSL_ABI_OK -eq 1 ]; then
                echo '   - OpenSSL ABI vs Vendor Blobs   : ✅ KOMPATIBEL (All symbols resolved)'
            else
                echo '   - OpenSSL ABI vs Vendor Blobs   : ❌ BROKEN SYMBOL IMPORT!'
                exit 1
            fi
        fi

        # Check busybox init
        if [ -x /tmp/mnt_chk/bin/busybox ] && [ -L /tmp/mnt_chk/sbin/init ]; then
            echo '   - BusyBox Binary & /sbin/init   : ✅ ADA & TERHUBUNG'
        else
            echo '   - BusyBox / Init Link           : ❌ ERROR!'
            exit 1
        fi

        # Check newly enabled familiar Linux BusyBox applets and cron spool directory
        BB_NEW_OK=1
        for app in diff patch unzip bzip2 crond crontab time fuser nmeter ipcalc pscan telnet resize reset od dc setsid mountpoint cryptpw bbconfig; do
            found=0
            for d in /tmp/mnt_chk/bin /tmp/mnt_chk/sbin /tmp/mnt_chk/usr/bin /tmp/mnt_chk/usr/sbin; do
                if [ -L \"\$d/\$app\" ]; then
                    found=1
                    break
                fi
            done
            if [ \$found -eq 0 ]; then
                echo \"   ❌ Missing expected BusyBox applet symlink: \$app\"
                BB_NEW_OK=0
            fi
        done
        if [ ! -d /tmp/mnt_chk/var/spool/cron/crontabs ]; then
            echo '   ❌ Missing /var/spool/cron/crontabs directory'
            BB_NEW_OK=0
        fi
        for stale in fdisk hwclock ifup ifdown swapon swapoff mkswap pivot_root switch_root sulogin dhcprelay inetd rdate readprofile uncompress; do
            for d in /tmp/mnt_chk/bin /tmp/mnt_chk/sbin /tmp/mnt_chk/usr/bin /tmp/mnt_chk/usr/sbin; do
                if [ -L \"\$d/\$stale\" ] && readlink \"\$d/\$stale\" 2>/dev/null | grep -q 'busybox'; then
                    echo \"   ❌ Stale disabled BusyBox symlink found: \${d#/tmp/mnt_chk}/\$stale\"
                    BB_NEW_OK=0
                fi
            done
        done
        if [ \$BB_NEW_OK -eq 1 ]; then
            echo '   - BusyBox Extended Applets      : ✅ 20/20 ADA, cron spool OK, 0 stale symlinks'
        else
            exit 1
        fi

        # Check Dropbear and Web Server (ensure freshly compiled webs, not legacy 2011 wlan.tar.gz blob)
        WEBS_BIN=/tmp/mnt_chk/root/mtlk/web/webs
        if [ -x /tmp/mnt_chk/usr/sbin/dropbear ] && [ -x \"\$WEBS_BIN\" ]; then
            if ! grep -qaF 'HTTP listener initialized' \"\$WEBS_BIN\" 2>/dev/null; then
                WEBS_SZ=\$(stat -c %s \"\$WEBS_BIN\" 2>/dev/null || echo 0)
                echo \"   - Dropbear SSH & WebServer      : ❌ STALE WEBS BINARY (\${WEBS_SZ} bytes, missing custom webs build marker)!\"
                exit 1
            fi
            echo '   - Dropbear SSH & WebServer      : ✅ ADA, EXECUTABLE & FRESHLY COMPILED'
        else
            echo '   - Dropbear / WebServer          : ❌ ERROR (Missing daemon)'
            exit 1
        fi

        # Backdoor eradication: shell.cgi, leaking root CGI symlinks, and unconditional BclSockServer RCE
        if [ -e /tmp/mnt_chk/root/mtlk/web/cgi-bin/shell.cgi ] || [ -e /tmp/mnt_chk/root/mtlk/web/shell.cgi ] || \
           [ -e /tmp/mnt_chk/root/mtlk/web/remote_access.cgi ] || [ -e /tmp/mnt_chk/root/mtlk/web/dump_firmware.cgi ]; then
            echo '   - Security CGI check            : ❌ TERDETEKSI (shell.cgi/root symlink)!'
            exit 1
        else
            echo '   - Security CGI check            : ✅ BERSIH (No shell.cgi or root symlinks)'
        fi

        # Verify BclSockServer (unauthenticated TCP:1111/UDP:69 RCE) is NOT unconditionally auto-launched
        if [ -f /tmp/mnt_chk/root/mtlk/etc/mtlk_init_wls_daemons.sh ] && \
           grep -vE '^[[:space:]]*#' /tmp/mnt_chk/root/mtlk/etc/mtlk_init_wls_daemons.sh | grep -q 'BclSockServer' && \
           ! grep -vE '^[[:space:]]*#' /tmp/mnt_chk/root/mtlk/etc/mtlk_init_wls_daemons.sh | grep -qiE 'enable|debug|flag|conf'; then
            echo '   - BclSockServer Auto-Start Check: ❌ UNCONDITIONAL LAUNCH DETECTED!'
            exit 1
        else
            echo '   - BclSockServer Auto-Start Check: ✅ AMAN (Not unconditionally launched)'
        fi

        # Verify Linux 2.6.16 sysctl compatibility (reject vm.panic_on_oom added in 2.6.18)
        if [ -f /tmp/mnt_chk/etc/sysctl.conf ] && grep -qE '^[[:space:]]*vm\.panic_on_oom[[:space:]]*=' /tmp/mnt_chk/etc/sysctl.conf; then
            echo '   - Linux 2.6.16 sysctl.conf Check: ❌ INVALID KEY vm.panic_on_oom!'
            exit 1
        else
            echo '   - Linux 2.6.16 sysctl.conf Check: ✅ VALID (2.6.16-compatible keys)'
        fi

        # Verify custom packages, kernel modules, wpkg/tlsget, /opt symlink, and CGI executable bits
        if [ ! -x /tmp/mnt_chk/sbin/mini-nat ] || [ ! -x /tmp/mnt_chk/usr/bin/tlsget ] || \
           [ ! -x /tmp/mnt_chk/bin/wpkg ] || [ ! -L /tmp/mnt_chk/opt ] || \
           [ ! -f /tmp/mnt_chk/root/mtlk/etc/gpio.ko ] || [ ! -f /tmp/mnt_chk/root/mtlk/driver/mtlk.ko ]; then
            echo '   - Core Modules, mini-nat, wpkg  : ❌ HILANG (mini-nat, tlsget, wpkg, /opt, gpio.ko, atau mtlk.ko)!'
            exit 1
        fi
        CGI_EXEC_OK=1
        for cgi_f in /tmp/mnt_chk/root/mtlk/web/cgi-bin/*.cgi; do
            [ -f \"\$cgi_f\" ] || continue
            if [ ! -x \"\$cgi_f\" ]; then
                echo \"   ❌ Non-executable CGI: \${cgi_f#/tmp/mnt_chk}\"
                CGI_EXEC_OK=0
            fi
        done
        if [ \$CGI_EXEC_OK -eq 1 ]; then
            echo '   - Core Modules, mini-nat & CGIs : ✅ ADA & EXECUTABLE'
        else
            exit 1
        fi

        # Verify no broken symlinks inside ramdisk (excluding expected runtime /tmp and /proc targets)
        BROKEN_LINKS=\$(find /tmp/mnt_chk -type l | while IFS= read -r l; do
            tgt=\$(readlink \"\$l\" 2>/dev/null || true)
            case \"\$tgt\" in
                /tmp/*|../tmp/*|/proc/*|../proc/*) continue ;;
            esac
            if [ ! -e \"\$l\" ]; then
                echo \"\${l#/tmp/mnt_chk} -> \$tgt\"
            fi
        done)
        if [ -n \"\$BROKEN_LINKS\" ]; then
            echo '   - Ramdisk Symlink Integrity     : ❌ BROKEN SYMLINKS DETECTED!'
            printf '     %s\n' \"\$BROKEN_LINKS\"
            exit 1
        else
            echo '   - Ramdisk Symlink Integrity     : ✅ VALID (No broken symlinks)'
        fi

        # Packaging regression: WAP610N customizations must survive overlay and legacy ASP UI stays removed
        PKG_OK=1
        grep -qF '/etc/sysctl.conf' /tmp/mnt_chk/root/mtlk/etc/mtlk_init.sh || PKG_OK=0
        grep -qF 'vm.min_free_kbytes' /tmp/mnt_chk/etc/sysctl.conf || PKG_OK=0
        grep -qF 'echo 1 > /dev/led0' /tmp/mnt_chk/root/mtlk/etc/mtlk_init.sh || PKG_OK=0
        grep -qF 'pWireless' /tmp/mnt_chk/root/mtlk/web/index.html || PKG_OK=0
        grep -qF 'pPackages' /tmp/mnt_chk/root/mtlk/web/index.html || PKG_OK=0
        [ -f /tmp/mnt_chk/root/mtlk/etc/mtlk_init_platform.sh ] || PKG_OK=0
        for legdir in station admin status wireless network; do
            if [ -d \"/tmp/mnt_chk/root/mtlk/web/\$legdir\" ]; then
                echo \"   ❌ Legacy ASP directory still present: /root/mtlk/web/\$legdir\"
                PKG_OK=0
            fi
        done
        if [ \$PKG_OK -eq 1 ]; then
            echo '   - WAP610N Customizations (pkg)  : ✅ UTUH (sysctl, LED, pure SPA, no legacy .asp)'
        else
            echo '   - WAP610N Customizations (pkg)  : ❌ HILANG atau folder .asp lama masih ada!'
            exit 1
        fi

        # Shell syntax check of scripts as actually packaged in the ramdisk
        RD_SH_OK=1
        for s in /tmp/mnt_chk/bin/* /tmp/mnt_chk/sbin/hotplug /tmp/mnt_chk/lib/*.sh /tmp/mnt_chk/etc/*.sh /tmp/mnt_chk/etc/hotplug/* /tmp/mnt_chk/etc/hotplug.d/default/* /tmp/mnt_chk/etc/udhcpc/* /tmp/mnt_chk/root/mtlk/etc/*.sh /tmp/mnt_chk/root/mtlk/web/*.sh /tmp/mnt_chk/root/mtlk/web/cgi-bin/*.cgi /tmp/mnt_chk/root/mtlk/web/cgi-bin/lib/*.sh; do
            [ -f \"\$s\" ] || continue
            case \"\$(head -c 64 \"\$s\" 2>/dev/null | tr -d '\\0' | head -n 1)\" in
                *bin/sh*)
                    if ! sh -n \"\$s\" 2>/dev/null; then
                        echo \"   ❌ Syntax error: \${s#/tmp/mnt_chk}\"
                        RD_SH_OK=0
                    fi
                    ;;
                *bin/bash*)
                    if ! bash -n \"\$s\" 2>/dev/null; then
                        echo \"   ❌ Syntax error: \${s#/tmp/mnt_chk}\"
                        RD_SH_OK=0
                    fi
                    ;;
            esac
        done
        if [ \$RD_SH_OK -eq 1 ]; then
            echo '   - Ramdisk Shell Scripts Syntax  : ✅ VALID'
        else
            exit 1
        fi

        # BusyBox 1.8.1 sed BRE compatibility guard (reject GNU \\? and bracket [ \\t] in sed)
        if grep -rnE 'sed[[:space:]].*(\\\\\\?|\\[\\^?[^]]*\\\\t)' /tmp/mnt_chk/bin /tmp/mnt_chk/lib /tmp/mnt_chk/etc /tmp/mnt_chk/root/mtlk 2>/dev/null | grep -vE '^[^:]+:[0-9]+:[[:space:]]*#'; then
            echo '   - BusyBox 1.8.1 sed guard      : ❌ TERDETEKSI GNU regex \\? atau [ \\t] pada sed!'
            exit 1
        else
            echo '   - BusyBox 1.8.1 sed guard      : ✅ BERSIH (No GNU \\? or [ \\t] in sed)'
        fi

        # BusyBox 1.8.1 tr octal-range guard (\\001-\\010 deletes literal hyphens)
        if grep -rnE 'tr[[:space:]][^|;&]*\\\\0[0-7]{2}-\\\\0[0-7]{2}' /tmp/mnt_chk/bin /tmp/mnt_chk/lib /tmp/mnt_chk/etc /tmp/mnt_chk/root/mtlk 2>/dev/null | grep -vE '^[^:]+:[0-9]+:[[:space:]]*#'; then
            echo '   - BusyBox 1.8.1 tr range guard : ❌ TERDETEKSI octal range di tr (menghapus hyphen)!'
            exit 1
        else
            echo '   - BusyBox 1.8.1 tr range guard : ✅ BERSIH (No octal range in tr)'
        fi

        # Host-path leak check inside ramdisk scripts & configs
        if grep -rnE '/home/sat[s]zz|/workspaces/wap610[n]' /tmp/mnt_chk/etc /tmp/mnt_chk/lib /tmp/mnt_chk/root/mtlk/etc /tmp/mnt_chk/root/mtlk/web /tmp/mnt_chk/bin 2>/dev/null; then
            echo '   - Host Path Leak Check          : ❌ TERDETEKSI hardcoded host path!'
            exit 1
        else
            echo '   - Host Path Leak Check          : ✅ BERSIH'
        fi

        # Top 10 largest files in ramdisk
        echo '   - Top 10 Largest Ramdisk Files  :'
        find /tmp/mnt_chk -type f -printf '     %8s  %p\n' | sed 's|/tmp/mnt_chk||' | sort -nr | head -n 10

        umount /tmp/mnt_chk
        rm -rf /tmp/chk_rd /tmp/mnt_chk
    "
fi

# 5. Check Critical Shell Scripts Syntax & BusyBox 1.8.1 / 2.6.16 Source Guards
echo -n "5. Pengecekan Sintaks Seluruh Skrip Shell Kritis: "
SCRIPTS_OK=1
for s in "$ROOT_DIR"/rootfs-star/bin/* "$ROOT_DIR"/rootfs-star/sbin/hotplug "$ROOT_DIR"/rootfs-star/lib/*.sh "$ROOT_DIR"/rootfs-star/root/mtlk/etc/*.sh "$ROOT_DIR"/rootfs-star/etc/*.sh "$ROOT_DIR"/rootfs-star/etc/hotplug/* "$ROOT_DIR"/rootfs-star/etc/hotplug.d/default/* "$ROOT_DIR"/rootfs-star/etc/udhcpc/* "$ROOT_DIR"/rootfs-star/root/mtlk/web/*.sh "$ROOT_DIR"/rootfs-star/root/mtlk/web/cgi-bin/*.cgi "$ROOT_DIR"/rootfs-star/root/mtlk/web/cgi-bin/lib/*.sh; do
    if [ -f "$s" ]; then
        FIRST_LINE=$(head -c 64 "$s" 2>/dev/null | tr -d '\0' | head -n 1)
        case "$FIRST_LINE" in
            *bin/sh*)
                if ! sh -n "$s" 2>/dev/null; then
                    echo "❌ ERROR: Syntax error in $s"
                    SCRIPTS_OK=0
                fi
                ;;
            *bin/bash*)
                if ! bash -n "$s" 2>/dev/null; then
                    echo "❌ ERROR: Syntax error in $s"
                    SCRIPTS_OK=0
                fi
                ;;
        esac
    fi
done
if grep -rnE 'sed[[:space:]].*(\\\?|\[\^?[^]]*\\t)' "$ROOT_DIR"/rootfs-star/bin "$ROOT_DIR"/rootfs-star/lib "$ROOT_DIR"/rootfs-star/etc "$ROOT_DIR"/rootfs-star/root/mtlk 2>/dev/null | grep -vE '^[^:]+:[0-9]+:[[:space:]]*#'; then
    echo "❌ ERROR: BusyBox 1.8.1 incompatible sed pattern (\\? or [ \\t]) detected in rootfs-star!"
    SCRIPTS_OK=0
fi
if grep -rnE 'tr[[:space:]][^|;&]*\\0[0-7]{2}-\\0[0-7]{2}' "$ROOT_DIR"/rootfs-star/bin "$ROOT_DIR"/rootfs-star/lib "$ROOT_DIR"/rootfs-star/etc "$ROOT_DIR"/rootfs-star/root/mtlk 2>/dev/null | grep -vE '^[^:]+:[0-9]+:[[:space:]]*#'; then
    echo "❌ ERROR: BusyBox 1.8.1 incompatible tr octal range detected in rootfs-star!"
    SCRIPTS_OK=0
fi
if [ -x "$ROOT_DIR/devscripts/build-webui.sh" ]; then
    if ! bash "$ROOT_DIR/devscripts/build-webui.sh" --check >/dev/null 2>&1; then
        echo "❌ ERROR: WebUI bundle drift detected (run ./devscripts/build-webui.sh)"
        SCRIPTS_OK=0
    fi
fi
if [ -f "$ROOT_DIR/rootfs-star/etc/sysctl.conf" ] && grep -qE '^[[:space:]]*vm\.panic_on_oom[[:space:]]*=' "$ROOT_DIR/rootfs-star/etc/sysctl.conf"; then
    echo "❌ ERROR: Invalid Linux 2.6.16 sysctl key vm.panic_on_oom in rootfs-star/etc/sysctl.conf!"
    SCRIPTS_OK=0
fi
if [ -f "$ROOT_DIR/rootfs-star/root/mtlk/etc/mtlk_init_wls_daemons.sh" ] && \
   grep -vE '^[[:space:]]*#' "$ROOT_DIR/rootfs-star/root/mtlk/etc/mtlk_init_wls_daemons.sh" | grep -q 'BclSockServer' && \
   ! grep -vE '^[[:space:]]*#' "$ROOT_DIR/rootfs-star/root/mtlk/etc/mtlk_init_wls_daemons.sh" | grep -qiE 'enable|debug|flag|conf'; then
    echo "❌ ERROR: Unconditional BclSockServer auto-launch detected in rootfs-star/root/mtlk/etc/mtlk_init_wls_daemons.sh!"
    SCRIPTS_OK=0
fi
if command -v tclsh >/dev/null 2>&1; then
    for t in "$ROOT_DIR"/rootfs-star/root/mtlk/etc/*.tcl "$ROOT_DIR"/rootfs-star/root/mtlk/web/*.tcl "$ROOT_DIR"/rootfs-star/etc/udhcpc/*.tcl "$ROOT_DIR"/rootfs-star/etc/udhcpd/*.tcl; do
        [ -f "$t" ] || continue
        if ! printf 'set f [open [lindex $argv 0] r]; set d [read $f]; close $f; if {![info complete $d]} { exit 1 }\n' | tclsh /dev/stdin "$t" 2>/dev/null; then
            echo "❌ ERROR: Incomplete Tcl syntax in $t"
            SCRIPTS_OK=0
        fi
    done
fi
if [ $SCRIPTS_OK -eq 1 ]; then
    echo "✅ VALID (Semua skrip shell/Tcl & guard BusyBox 1.8.1 / 2.6.16 bersih)"
else
    exit 1
fi

# 6. Flash & Ramdisk Budget Telemetry
HEADROOM_BYTES=$((MAX_FLASH_SIZE - FILE_SIZE))
HEADROOM_KB=$((HEADROOM_BYTES / 1024))
RD_SIZE=$(stat -c %s "$RAMDISK_LZMA" 2>/dev/null || echo 0)
echo "6. Flash & Ramdisk Budget Telemetry:"
echo "   - bootpImage      : $FILE_SIZE bytes ($SIZE_MB MB)"
echo "   - Ramdisk (LZMA)  : $RD_SIZE bytes"
echo "   - Flash Headroom  : $HEADROOM_BYTES bytes ($HEADROOM_KB KB free below 3,801,088 B)"

echo "=========================================================="
echo " 🎉 KESIMPULAN: FIRMWARE 100% SIAP DAN AMAN DI-FLASH!"
echo "=========================================================="
