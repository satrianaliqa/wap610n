# Cisco Linksys WAP610N — Master Audit & Refactoring Roadmap

Comprehensive tracking checklist synchronized with `testing` (`origin/testing`), covering bugs, security hardening, RAM/flash efficiency, and architecture across `rootfs-star/`, `apps/WebServer/`, `apps/`, `kernel/`, `devscripts/`, and `docker/`.

> [!IMPORTANT]
> **Hardware Verification Note (`hostapd` / `hostapd_cli`)**:
> Neither `hostapd` nor `hostapd_cli` currently exists in `vendor/mtlk/etc/`. Before production release, verify on physical WAP610N hardware whether WPA2-PSK AP / WPS AP mode operates via `ap_upper.bin` alone or requires restoring `hostapd` & `hostapd_cli` (`P0-12`).

---

## Progress Summary

| Phase | Scope | Done | Total | Status |
|---|---|---:|---:|---|
| **Phase 0** | Critical Bugfixes, Regressions & Security Hardening | 11 | 12 | Done in Code (Pending HW Gate P0-12) |
| **Phase 1** | RAM/Flash Quick Wins & Build Hygiene | 7 | 8 | Done (P1-07 Deferred) |
| **Phase 2** | Runtime Modernization & Deep Optimization | 4 | 6 | In Progress (P2-01..04 Done, P2-05 Partial) |
| **Phase 3** | Long-Term Post-GoAhead Architecture | 2 | 2 | Done on `testing` (`index.html` SPA + `wireless.c`/`wps.c` C89) |
| **Total** | | **24** | **28** | |

---

## Phase 0 — Hotfix Kritis & Security

- [x] **P0-01** `remote_access.cgi` & `management.asp`: `action=status&_t=...` GET fix, `set -f`, POSIX `sed` Origin check, fail-closed `config_lock.sh`, `telnetd -l /bin/login`, Ed25519 persistence, `updateSshjPreview()` DOM XSS fix.
- [x] **P0-02** `mtlk_upnpd_monitor.sh` / `remote_access.cgi`: `pgrep -f` / PID handling eliminating BusyBox 15-char `comm` `pidof`/`killall` process leaks.
- [x] **P0-03** `config_save.sh`, `config_umount.sh`, `config_mount.sh`, `mtlk_set_config.tcl`, `config/mtdblock4-defaults/sys.conf`: fix `c6b7af1f` pipeline/BRE regressions, add `UPnP_Enabled`/`SSHJ_*` to `mtlk_set_config.tcl`, skip spurious NOR flash writes via `/tmp/.config_saved.hash`, default `Telnet_Enabled = 0`.
- [x] **P0-04** `sshj_tunnel.sh` & `mtlk_init_start.sh`: atomic `/tmp/sshj_tunnel.lock`, watchdog-first `do_stop()`, interruptible `sleep 15`, loop re-validation, pinned `known_hosts` (no `-yy` MITM), `telnetd -l /bin/login`.
- [x] **P0-05** Runtime Hardening: `flashdump` 0 KB OOM guard fix, `gui_wps_init.sh` `awk` backtick fix & `/dev/console` removal, `driver_api.tcl` command injection + `BridgeMode` fallback fix, `mtlk_init_route.sh` validated `/sbin/route`, `monitor_web.sh` LinuxThreads fix.
- [x] **P0-06** `docker/verify-firmware.sh`: real payload `zlib.crc32` verification, fail hard on missing explicit `$1`, strict little-endian `00000012` Device ID, container `EXIT` unmount trap, `*.cgi` & `/bin/*` syntax checks.
- [x] **P0-07** `apps/WebServer/LINUX/main.c`: input validators, DHCP empty `lanIP` fix, `SIGCHLD=SIG_DFL` in forked children, `/virtualtmp` removed, `Telnet_Enabled` fallback `"0"`.
- [x] **P0-08** `apps/WebServer/management.c`: `SIGCHLD=SIG_DFL` in forked children (fixes `resetToDefault` factory reset), `Telnet_Enabled` fallback `"0"`.
- [x] **P0-09** `apps/WebServer/{webs.c,default.c,cgi.c}`: `websDone()` keep-alive UAF/FD leak & per-request state leak fix, remove `WEBS_LOCAL_REQUEST` upload bypass, clear `WEBS_KEEP_ALIVE` on `Connection: close` / CGI.
- [x] **P0-10** `apps/WebServer/{upldform.c,hnap_config_metalink.c}`: `burnState = error_e` on failure, `gBurnLock` mutex + `malloc()` copy for `gBurnThread`, remove `/dev/console` write, fix `MT_WriteRedirectScript` XSS/open-redirect, fix `MT_detect_link_with_ping` under `SIGCHLD=SIG_IGN`.
- [x] **P0-11** `apps/WebServer/security.c` & `site_survey.asp`: username + password verification, fail-closed on empty `AdminPassword`, remove `WEBS_LOCAL_REQUEST` bypass, sysfs `getWLSBridgePort`, `sanitizeSiteSurvey()` XSS hardening.
- [ ] **P0-12** Hardware verification: confirm AP WPA2-PSK & WPS AP operation on physical WAP610N (`hostapd` check).

---

## Phase 1 — Quick Wins RAM/Flash & Build Hygiene

- [x] **P1-01** Consolidate shell `sys.conf` / config parsers and CGI Same-Origin check into shared zero-fork `/lib/wap610n_conf.sh` (eliminates BusyBox 1.8.1 `sed` `https\?://` 403 POST bug and 60+ `awk`/`sed` forks per request; C side `websPreserveCustomSysConf` already unified on `testing`).
- [x] **P1-02** Fix `RD_BLOCKS` calculation in `devscripts/net-ver-mkrootfs.sh` from 4 KB `du -sk` to 1 KB block sum (~750 KB–1 MB SDRAM saved).
- [x] **P1-03** Deduplicate 63 identical `ProgModel_*.bin` files during staging via relative symlinks (585 KB SDRAM saved).
- [x] **P1-04** Remove verified dead files from `rootfs-star/` & webroot (`lsof`, `libz.so*`, `libproc`+`vmstat`, `libnsl`, `librt`, `mtlkutils.js`, `mtlkcommon.js`, `mtlk_wps_cmd_umedia.tcl`, leaked `LICENSE`/`README.md`; **keeping `bin/tc` and `8021q.ko` + `vconfig`** for QoS/VLAN).
- [x] **P1-05** Pin safe 4 MB LZMA dictionary (`--lzma1=dict=4MiB` / `-5` fallback) in `devscripts/net-ver-mkrootfs.sh`.
- [x] **P1-06** Remove dead `MTLK_APPS` (`e2fsprogs-1.40.4`, `detected_BrLoop`, `mtlk_vb_upnpd`), untrack prebuilt/cross-arch binaries (`mkcsum`, `libexpat.so`, `webs`, busybox host tools), fix `mkbootp.sh` double `zImage` rebuild, fix `make_nv.sh clean` symlink & `ENVIRON` in `net-ver-mkrootfs.sh`.
- [-] **P1-07** Upgrade Dropbear `2022.83` → `2024.86`+ / `2025.87` *(Ditunda sesuai arahan user: fokus stabilitas & RAM dulu; sudah diterapkan `-ffunction-sections -fdata-sections -Wl,--gc-sections` & hapus `dropbearconvert` pada `2022.83`)*.
- [x] **P1-08** Fix `get_env_param.c` & `set_env_param.c` CRC32 ordering, `hnap_wps_status_monitor.c` `retry` reset & atomic write, `u-boot-1.1.4/mkuboot.sh` `umedia` target, and `AGENTS.md`/`boards/.../README.md` `STR9100 (FA526)` docs.

---

## Phase 2 — Modernisasi Runtime & Optimasi Mendalam

- [x] **P2-01** Unify `.github/workflows/compile.yml` and `docker/compile.sh` via shared `docker/container-build.sh`, support `SOURCE_DATE_EPOCH` reproducible ramdisk timestamps, and eliminate 156+ boot/runtime forks in `mtlk_init_wls.sh`/`mtlk_carrier_detect.sh` + `--gc-sections` on `webs`.
- [x] **P2-02** Extended `timesync.sh` retry schedule + `--once` lockdir and `dhcp.tcl` `bound`/`renew` trigger.
- [x] **P2-03** Trim unused BusyBox 1.8.1 applets, remove dead `swapoff` in `inittab`, and enable `CONFIG_FEATURE_PREFER_APPLETS` + `CONFIG_MONOTONIC_SYSCALL` + `CONFIG_NSLOOKUP`.
- [x] **P2-04** Rebuild OpenSSL 0.9.8a (`-Os -march=armv4 -msoft-float`, verified `no-*` algos), Expat (`-Os`), and ABI-safe `kernel/.config` (`CONFIG_CC_OPTIMIZE_FOR_SIZE=y`, `noop` scheduler, prune unused net/fs bloat) + 32 MB `sysctl.conf` & runtime fork/poll relief (`mtlk_init_start.sh`, `wpsCleanTempClock.sh`, `mtlk_stp.sh`, `sysmon`).
- [ ] **P2-05** Stop ASP-parsing static `.js` files (restrict `.js` ASP parsing to `func.js` in `webs.c`/`default.c`), add CSRF protection on `/goform/*` *(pending)*.
- [ ] **P2-06** Reconcile uClibc `0.9.28` vs `0.9.29` skew and prune dead repo bloat (`toolchain/`, `stdc++.h.gch`, dead OEM app trees).

---

## Phase 3 — Visi Jangka Panjang (Pasca-GoAhead Legacy)

- [x] **P3-01** Replace `wireless.o` and `wps.o` proprietary blobs with C89 (`USE_BLOB_WIRELESS=0`, `USE_BLOB_WPS=0` on `testing`; remaining 5 blobs optional).
- [x] **P3-02** Compact SPA WebUI (`rootfs-star/root/mtlk/web/index.html`) + zero-fork `/api/state.json` & diagnostics CGI implemented on `testing`.
