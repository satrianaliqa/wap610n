#!/usr/bin/env bash
# Fast (<5s) local developer verification harness for Cisco Linksys WAP610N.
# Runs GCC 3.4.6 ARM uClibc C89 compile-checks, POSIX/Bash/Tcl/JS syntax checks,
# WebUI bundle drift check, BusyBox 1.8.1 / Linux 2.6.16 / hygiene guards, and
# wap610n_conf.sh unit tests without leaving any build artifacts in the repo.

set -u
shopt -s nullglob

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR" || exit 1

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT INT TERM

if [ -t 1 ]; then
	RED='\033[0;31m'
	GREEN='\033[0;32m'
	YELLOW='\033[1;33m'
	CYAN='\033[0;36m'
	BOLD='\033[1m'
	NC='\033[0m'
else
	RED=''
	GREEN=''
	YELLOW=''
	CYAN=''
	BOLD=''
	NC=''
fi

START_MS=$(date +%s%3N 2>/dev/null || echo 0)
ERRORS=0

pass() { printf "${GREEN}  ✓${NC} %s\n" "$1"; }
warn() { printf "${YELLOW}  ⚠${NC} %s\n" "$1"; }
fail() { printf "${RED}  ✗${NC} %s\n" "$1"; ERRORS=$((ERRORS + 1)); }
section() { printf "\n${BOLD}${CYAN}%s${NC}\n" "$1"; }

printf "${BOLD}==========================================================${NC}\n"
printf "${BOLD} 🚀 WAP610N Fast Local Developer Check (dev-check)${NC}\n"
printf "${BOLD}==========================================================${NC}\n"

# ------------------------------------------------------------------
# 1. GCC 3.4.6 ARM uClibc C89 Compile-Check (-Wall)
# ------------------------------------------------------------------
section "1️⃣  GCC 3.4.6 ARM uClibc C89 Compile-Check (-Wall)"

ARM_CC="tools/arm-uclibc-3.4.6/bin/arm-linux-uclibc-gcc"
if [ ! -x "$ARM_CC" ]; then
	fail "Cross-compiler not found or not executable: $ARM_CC"
else
	C_COUNT=0
	C_FAIL=0
	C_WARN=0
	C_SRCS=()
	MAX_JOBS=$(nproc 2>/dev/null || echo 4)
	[ "$MAX_JOBS" -gt 8 ] && MAX_JOBS=8
	RUNNING=0

	queue_c() {
		local src="$1"
		shift
		local idx="$C_COUNT"
		local out="$TMP_DIR/c_${idx}_$(basename "$src" .c).o"
		local log="$TMP_DIR/c_${idx}.log"
		local rcf="$TMP_DIR/c_${idx}.rc"
		C_SRCS[$idx]="$src"
		C_COUNT=$((C_COUNT + 1))
		(
			"$ARM_CC" -c -o "$out" "$@" "$src" >"$log" 2>&1
			printf '%d\n' "$?" >"$rcf"
		) &
		RUNNING=$((RUNNING + 1))
		if [ "$RUNNING" -ge "$MAX_JOBS" ]; then
			wait
			RUNNING=0
		fi
	}

	WEBS_CFLAGS=(
		-Os -march=armv4 -msoft-float -fno-strict-aliasing -fomit-frame-pointer -Wall
		-DWEBS -DUEMF -DOS=LINUX -DLINUX
		-DDIGEST_ACCESS_SUPPORT -DWITH_METALINK -DDUAL_BAND -DWIFI_SUPPORT
		-Iapps/WebServer -Iapps/WebServer/LINUX
		-Iapps/expat/lib -Iapps/expat -Iapps/expat-1.95.8/lib
	)

	WEBS_SRCS=(apps/WebServer/LINUX/*.c)
	for base in webs default cgi form security upldform wireless wps management device_discover; do
		[ -f "apps/WebServer/${base}.c" ] && WEBS_SRCS+=("apps/WebServer/${base}.c")
	done

	for src in "${WEBS_SRCS[@]}"; do
		queue_c "$src" "${WEBS_CFLAGS[@]}"
	done

	if [ -f "packages/mini-nat/mini_nat.c" ]; then
		queue_c "packages/mini-nat/mini_nat.c" \
			-Os -std=gnu89 -Wall -mlittle-endian -march=armv4 -msoft-float \
			-Ikernel/linux-2.6.16-star/include -D_LINUX_CONFIG_H
	else
		fail "Missing packages/mini-nat/mini_nat.c"
	fi

	if [ -f "packages/repo/10-http-serve/http_serve.c" ]; then
		queue_c "packages/repo/10-http-serve/http_serve.c" \
			-Os -std=gnu89 -Wall -mlittle-endian -march=armv4 -msoft-float
	fi

	NATIVE_CFLAGS=(-Os -march=armv4 -msoft-float -Wall)
	for app in \
		"apps/force_ethpc_renew_ip/force_ethpc_renew_ip.c" \
		"apps/hnap_wps_status_monitor/hnap_wps_status_monitor.c"; do
		if [ -f "$app" ]; then
			queue_c "$app" "${NATIVE_CFLAGS[@]}"
		else
			fail "Missing $app"
		fi
	done

	if [ -f "apps/set_env_param/set_env_param.c" ]; then
		queue_c "apps/set_env_param/set_env_param.c" "${NATIVE_CFLAGS[@]}" -DSTANDALONE -Iapps/set_env_param
	else
		fail "Missing apps/set_env_param/set_env_param.c"
	fi

	if [ -f "apps/get_env_param/get_env_param.c" ]; then
		queue_c "apps/get_env_param/get_env_param.c" "${NATIVE_CFLAGS[@]}" -DSTANDALONE -Iapps/get_env_param
	else
		fail "Missing apps/get_env_param/get_env_param.c"
	fi

	wait

	for ((idx = 0; idx < C_COUNT; idx++)); do
		src="${C_SRCS[$idx]}"
		log="$TMP_DIR/c_${idx}.log"
		rc="$(cat "$TMP_DIR/c_${idx}.rc" 2>/dev/null || echo 1)"
		if [ "$rc" -ne 0 ]; then
			fail "Compile error: $src"
			sed 's/^/      /' "$log"
			C_FAIL=$((C_FAIL + 1))
		elif [ -s "$log" ]; then
			warn "Compile warning(s): $src"
			sed 's/^/      /' "$log"
			C_WARN=$((C_WARN + 1))
		fi
	done

	if [ "$C_FAIL" -eq 0 ]; then
		if [ "$C_WARN" -eq 0 ]; then
			pass "Compiled $C_COUNT C translation units cleanly (0 errors, 0 warnings)"
		else
			pass "Compiled $C_COUNT C translation units (0 errors, $C_WARN with warnings)"
		fi
	fi
fi

# ------------------------------------------------------------------
# 2. Shell & CGI Syntax (sh -n / bash -n)
# ------------------------------------------------------------------
section "2️⃣  Shell & CGI Syntax (sh -n / bash -n)"

SH_COUNT=0
SH_FAIL=0

ROOTFS_SCRIPTS=(
	rootfs-star/bin/*
	rootfs-star/sbin/*
	rootfs-star/lib/*.sh
	rootfs-star/etc/*.sh
	rootfs-star/etc/init.d/*
	rootfs-star/etc/hotplug/*
	rootfs-star/etc/hotplug.d/default/*
	rootfs-star/etc/udhcpc/*.sh
	rootfs-star/root/mtlk/etc/*.sh
	rootfs-star/root/mtlk/web/*.sh
	rootfs-star/root/mtlk/web/cgi-bin/*.cgi
	rootfs-star/root/mtlk/web/cgi-bin/lib/*.sh
)

for f in "${ROOTFS_SCRIPTS[@]}"; do
	[ -f "$f" ] && [ ! -L "$f" ] || continue
	magic="$(head -c 2 "$f" 2>/dev/null | tr -d '\0')"
	if [ "$magic" = "#!" ]; then
		shebang="$(head -n 1 "$f" 2>/dev/null)"
		case "$shebang" in
			*tclsh*) continue ;;
			*bash*)
				SH_COUNT=$((SH_COUNT + 1))
				if ! out="$(bash -n "$f" 2>&1)"; then
					fail "bash -n failed: $f"
					printf '%s\n' "$out" | sed 's/^/      /'
					SH_FAIL=$((SH_FAIL + 1))
				fi
				;;
			*)
				SH_COUNT=$((SH_COUNT + 1))
				if ! out="$(sh -n "$f" 2>&1)"; then
					fail "sh -n failed: $f"
					printf '%s\n' "$out" | sed 's/^/      /'
					SH_FAIL=$((SH_FAIL + 1))
				fi
				;;
		esac
	else
		case "$f" in
			*.sh|*.cgi)
				SH_COUNT=$((SH_COUNT + 1))
				if ! out="$(sh -n "$f" 2>&1)"; then
					fail "sh -n failed: $f"
					printf '%s\n' "$out" | sed 's/^/      /'
					SH_FAIL=$((SH_FAIL + 1))
				fi
				;;
		esac
	fi
done

BASH_COUNT=0
BASH_FAIL=0
for f in make_nv.sh devscripts/*.sh docker/*.sh firmware-flasher/*.sh; do
	[ -f "$f" ] || continue
	BASH_COUNT=$((BASH_COUNT + 1))
	if ! out="$(bash -n "$f" 2>&1)"; then
		fail "bash -n failed: $f"
		printf '%s\n' "$out" | sed 's/^/      /'
		BASH_FAIL=$((BASH_FAIL + 1))
	fi
done

if [ "$SH_FAIL" -eq 0 ] && [ "$BASH_FAIL" -eq 0 ]; then
	pass "POSIX/CGI scripts ($SH_COUNT files) and host bash scripts ($BASH_COUNT files) valid"
fi

# ------------------------------------------------------------------
# 3. Tcl Syntax (tclsh info complete)
# ------------------------------------------------------------------
section "3️⃣  Tcl Syntax (tclsh info complete)"

if command -v tclsh >/dev/null 2>&1; then
	TCL_FILES=()
	while IFS= read -r f; do
		[ -n "$f" ] && TCL_FILES+=("$f")
	done < <(find rootfs-star -type f -name '*.tcl' | sort)

	if [ "${#TCL_FILES[@]}" -eq 0 ]; then
		warn "No .tcl files found under rootfs-star/"
	else
		TCL_SCRIPT="$TMP_DIR/check_tcl.tcl"
		TCL_LOG="$TMP_DIR/tcl.log"
		cat >"$TCL_SCRIPT" <<'EOF'
set errs 0
foreach path $argv {
    if {[catch {
        set fh [open $path r]
        set data [read $fh]
        close $fh
    } msg]} {
        puts stderr "Read error ($path): $msg"
        incr errs
        continue
    }
    if {![info complete $data]} {
        puts stderr "Incomplete Tcl syntax: $path"
        incr errs
    }
}
exit [expr {$errs > 0 ? 1 : 0}]
EOF
		if tclsh "$TCL_SCRIPT" "${TCL_FILES[@]}" >"$TCL_LOG" 2>&1; then
			pass "Validated ${#TCL_FILES[@]} Tcl scripts under rootfs-star/"
		else
			fail "Tcl syntax check failed"
			sed 's/^/      /' "$TCL_LOG"
		fi
	fi
else
	warn "tclsh not installed — skipping Tcl syntax check"
fi

# ------------------------------------------------------------------
# 4. WebUI JS Syntax & Bundle Drift Check
# ------------------------------------------------------------------
section "4️⃣  WebUI JS Syntax & Bundle Drift Check"

INDEX_HTML="rootfs-star/root/mtlk/web/index.html"
if [ ! -f "$INDEX_HTML" ]; then
	fail "Missing $INDEX_HTML"
elif command -v node >/dev/null 2>&1; then
	JS_OUT="$TMP_DIR/index_inline.js"
	JS_LOG="$TMP_DIR/node.log"
	if node -e '
const fs = require("fs");
const html = fs.readFileSync(process.argv[1], "utf8");
const blocks = [];
const re = /<script\b[^>]*>([\s\S]*?)<\/script>/gi;
let m;
while ((m = re.exec(html)) !== null) blocks.push(m[1]);
if (blocks.length === 0) {
  console.error("No <script> block found in " + process.argv[1]);
  process.exit(1);
}
fs.writeFileSync(process.argv[2], blocks.join("\n;\n"), "utf8");
' "$INDEX_HTML" "$JS_OUT" >"$JS_LOG" 2>&1 && node --check "$JS_OUT" >>"$JS_LOG" 2>&1; then
		pass "Inline <script> in $INDEX_HTML passes node --check"
	else
		fail "WebUI JS syntax check failed for $INDEX_HTML"
		sed 's/^/      /' "$JS_LOG"
	fi
else
	warn "node not installed — skipping WebUI JS syntax check"
fi

if [ -f "devscripts/build-webui.sh" ]; then
	WEBUI_LOG="$TMP_DIR/webui.log"
	if bash devscripts/build-webui.sh --check >"$WEBUI_LOG" 2>&1; then
		pass "WebUI bundle check passed (./devscripts/build-webui.sh --check)"
	else
		fail "WebUI bundle drift detected (./devscripts/build-webui.sh --check)"
		sed 's/^/      /' "$WEBUI_LOG"
	fi
else
	pass "WebUI bundle script not present yet (devscripts/build-webui.sh — skipped)"
fi

# ------------------------------------------------------------------
# 5. BusyBox 1.8.1, Linux 2.6.16 & Hygiene Guards
# ------------------------------------------------------------------
section "5️⃣  BusyBox 1.8.1, Linux 2.6.16 & Hygiene Guards"

# 5a. BusyBox 1.8.1 sed BRE guard: reject GNU \? or [ \t] inside sed expressions
SED_HITS="$TMP_DIR/sed_hits.log"
grep -rnEI 'sed[[:space:]].*(\\\?|\[\^?[^]]*\\t)' \
	rootfs-star/bin rootfs-star/lib rootfs-star/etc rootfs-star/root/mtlk 2>/dev/null \
	| grep -vE '^[^:]+:[0-9]+:[[:space:]]*#' \
	>"$SED_HITS" || true
if [ -s "$SED_HITS" ]; then
	fail "BusyBox 1.8.1 incompatible sed pattern (\\? or [ \\t]) in rootfs-star/"
	sed 's/^/      /' "$SED_HITS"
else
	pass "BusyBox 1.8.1 sed BRE guard clean (no \\? or [ \\t] in sed)"
fi

# 5a-2. BusyBox 1.8.1 tr octal-range guard: \001-\010 deletes literal '-' hyphens
TR_HITS="$TMP_DIR/tr_hits.log"
grep -rnEI 'tr[[:space:]][^|;&]*\\0[0-7]{2}-\\0[0-7]{2}' \
	rootfs-star/bin rootfs-star/lib rootfs-star/etc rootfs-star/root/mtlk 2>/dev/null \
	| grep -vE '^[^:]+:[0-9]+:[[:space:]]*#' \
	>"$TR_HITS" || true
if [ -s "$TR_HITS" ]; then
	fail "BusyBox 1.8.1 incompatible tr octal range (deletes literal '-') in rootfs-star/"
	sed 's/^/      /' "$TR_HITS"
else
	pass "BusyBox 1.8.1 tr octal-range guard clean (no \\0XX-\\0YY in tr)"
fi

# 5b. Linux 2.6.16 sysctl.conf guard: reject vm.panic_on_oom
SYSCTL_CONF="rootfs-star/etc/sysctl.conf"
if [ -f "$SYSCTL_CONF" ] && grep -nE '^[[:space:]]*vm\.panic_on_oom\b' "$SYSCTL_CONF" >"$TMP_DIR/sysctl.log" 2>/dev/null; then
	fail "Unsupported Linux 2.6.16 sysctl key vm.panic_on_oom in $SYSCTL_CONF"
	sed 's/^/      /' "$TMP_DIR/sysctl.log"
else
	pass "Linux 2.6.16 sysctl.conf guard clean (no vm.panic_on_oom)"
fi

# 5c. Unconditional BclSockServer launch guard
WLS_DAEMONS="rootfs-star/root/mtlk/etc/mtlk_init_wls_daemons.sh"
if [ -f "$WLS_DAEMONS" ] && \
   grep -vE '^[[:space:]]*#' "$WLS_DAEMONS" | grep -q 'BclSockServer' && \
   ! grep -vE '^[[:space:]]*#' "$WLS_DAEMONS" | grep -qiE 'enable|debug|flag|conf'; then
	fail "Unconditional BclSockServer auto-launch detected in $WLS_DAEMONS"
else
	pass "BclSockServer guard clean (opt-in gated in $WLS_DAEMONS)"
fi

# 5d. Host path leak guard (pattern avoids literal forbidden strings)
HOST_LEAK_RE='/home/sat[s]zz|/workspaces/wap610[n]'
LEAK_LOG="$TMP_DIR/leaks.log"
LEAK_TARGETS=(rootfs-star devscripts docker config packages firmware-flasher apps/WebServer/LINUX/Makefile* Makefile make_nv.sh .github)
grep -rnEI --exclude='*.md' "$HOST_LEAK_RE" "${LEAK_TARGETS[@]}" 2>/dev/null \
	| grep -vE '^(docker/verify-firmware\.sh|devscripts/dev-check\.sh):[0-9]+:' \
	>"$LEAK_LOG" || true
if [ -s "$LEAK_LOG" ]; then
	fail "Hardcoded host path leak detected!"
	sed 's/^/      /' "$LEAK_LOG"
else
	pass "Host path leak guard clean (zero hardcoded host paths)"
fi

# 5e. BusyBox symlink consistency guard (no symlink for disabled applet in .config)
BB_CFG="boards/star-6.7.2-mtlk-U-Media-vela/busybox/.config"
BB_SYMLINK_ERRS="$TMP_DIR/bb_symlinks.log"
if [ -f "$BB_CFG" ]; then
	python3 - "$BB_CFG" >"$BB_SYMLINK_ERRS" 2>&1 <<'PY'
import os, sys

cfg_path = sys.argv[1]
enabled = set()
with open(cfg_path, "r") as f:
    for line in f:
        s = line.strip()
        if s.startswith("CONFIG_") and s.endswith("=y"):
            enabled.add(s[7:-2])

# Special applet-to-CONFIG mappings in BusyBox 1.8.1
mapping = {
    "[": "TEST", "[[": "TEST", "ash": "ASH", "sh": "FEATURE_SH_IS_ASH",
    "bzcat": "BUNZIP2", "egrep": "FEATURE_GREP_EGREP_ALIAS",
    "fgrep": "FEATURE_GREP_FGREP_ALIAS", "lzmacat": "UNLZMA",
    "pkill": "PGREP", "poweroff": "HALT", "reboot": "HALT",
    "killall": "KILL", "killall5": "KILL", "zcat": "GUNZIP",
    "unix2dos": "DOS2UNIX", "linuxrc": "FEATURE_INITRD",
    "udhcpc": "APP_UDHCPC", "udhcpd": "APP_UDHCPD",
    "dumpleases": "APP_DUMPLEASES", "dhcprelay": "APP_DHCPRELAY",
    "sysctl": "BB_SYSCTL", "ether-wake": "ETHER_WAKE",
    "start-stop-daemon": "START_STOP_DAEMON", "run-parts": "RUN_PARTS",
    "swapoff": "SWAPONOFF", "swapon": "SWAPONOFF",
    "fsck.minix": "FSCK_MINIX", "mkfs.minix": "MKFS_MINIX",
    "ifup": "IFUPDOWN", "ifdown": "IFUPDOWN",
    "ftpget": "FTPGET", "ftpput": "FTPPUT",
}

errs = []
for d in ("rootfs-star/bin", "rootfs-star/sbin", "rootfs-star/usr/bin", "rootfs-star/usr/sbin"):
    if not os.path.isdir(d):
        continue
    for name in sorted(os.listdir(d)):
        p = os.path.join(d, name)
        if not os.path.islink(p):
            continue
        tgt = os.readlink(p)
        if "busybox" not in tgt:
            continue
        key = mapping.get(name, name.upper().replace("-", "_").replace(".", "_"))
        if key not in enabled:
            errs.append(f"{p} -> {tgt} (CONFIG_{key} not enabled)")

if errs:
    print("\n".join(errs))
    sys.exit(1)
PY
	if [ -s "$BB_SYMLINK_ERRS" ]; then
		fail "Stale BusyBox symlink(s) found for disabled applets:"
		sed 's/^/      /' "$BB_SYMLINK_ERRS"
	else
		pass "BusyBox symlink consistency guard clean (0 stale symlinks vs .config)"
	fi
fi

# 5f. Custom CLI --help exit-0 checks
CLI_HELP_OK=1
for cli in flashdump curl nettest wpkg; do
	if ! /bin/sh "rootfs-star/bin/$cli" --help >/dev/null 2>&1; then
		fail "rootfs-star/bin/$cli --help did not exit 0"
		CLI_HELP_OK=0
	fi
done
if [ "$CLI_HELP_OK" -eq 1 ]; then
	pass "Custom CLI --help checks passed (flashdump, curl, nettest, wpkg exit 0)"
fi

# ------------------------------------------------------------------
# 6. Unit & Route Tests (tests/)
# ------------------------------------------------------------------
section "6️⃣  Unit & Route Tests (tests/)"

for sh_test in tests/test_wap610n_conf.sh tests/test_cgi_common.sh tests/test_versioning.sh tests/test_wpkg.sh; do
	if [ ! -f "$sh_test" ]; then
		fail "Missing unit test suite: $sh_test"
	else
		UNIT_LOG="$TMP_DIR/unit_$(basename "$sh_test").log"
		if /bin/sh "$sh_test" >"$UNIT_LOG" 2>&1; then
			pass "$(cat "$UNIT_LOG")"
		else
			fail "Unit test suite failed: $sh_test"
			sed 's/^/      /' "$UNIT_LOG"
		fi
	fi
done

if [ -f "tests/test_webui_routes.mjs" ]; then
	if command -v node >/dev/null 2>&1; then
		ROUTE_LOG="$TMP_DIR/unit_routes.log"
		if node tests/test_webui_routes.mjs >"$ROUTE_LOG" 2>&1; then
			pass "$(cat "$ROUTE_LOG")"
		else
			fail "WebUI route contract test failed: tests/test_webui_routes.mjs"
			sed 's/^/      /' "$ROUTE_LOG"
		fi
	else
		warn "node not installed — skipping tests/test_webui_routes.mjs"
	fi
fi

# ------------------------------------------------------------------
# Final Summary & Timing
# ------------------------------------------------------------------
END_MS=$(date +%s%3N 2>/dev/null || echo 0)
ELAPSED=""
if [ "$START_MS" != "0" ] && [ "$END_MS" != "0" ] && [ "$END_MS" -ge "$START_MS" ]; then
	DIFF_MS=$((END_MS - START_MS))
	ELAPSED=$(printf ' (%d.%02ds)' $((DIFF_MS / 1000)) $(((DIFF_MS % 1000) / 10)))
fi

printf "\n${BOLD}==========================================================${NC}\n"
if [ "$ERRORS" -eq 0 ]; then
	printf "${GREEN}${BOLD}✅ dev-check PASSED with 0 errors%s${NC}\n" "$ELAPSED"
	printf "${BOLD}==========================================================${NC}\n"
	exit 0
else
	printf "${RED}${BOLD}❌ dev-check FAILED with %d error(s)%s${NC}\n" "$ERRORS" "$ELAPSED"
	printf "${BOLD}==========================================================${NC}\n"
	exit 1
fi
