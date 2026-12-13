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

---

## Phase 4 — Analisis Forensik Reset Tombol & WebUI Flashing (Selesai di Kode)

Panduan lengkap recovery tanpa UART (U-Boot power-on reset), via UART `38400 8N1`, dan checklist uji hardware fisik terdokumentasi di [`RECOVERY_AND_FLASHING_GUIDE.md`](RECOVERY_AND_FLASHING_GUIDE.md).

- [x] **RF-01** `apps/gpio_driver/gpioDevice.c`: tunda sampling pertama `gpio_pbc_start()` sebesar 75 ms via `pbc_timer` (bukan T=0 ms dalam ISR) dan tambah toleransi *contact bounce* 3 sampel (`~225 ms`) khusus `RESET_DFT_GPIO` (`GPIO 3`) agar mikroswitch tua tidak batal reset.
- [x] **RF-02** `rootfs-star/root/mtlk/etc/mtlk_restore_defaults.sh`: hapus seluruh config custom `/mnt/jffs2/{router,vlan,routes,qos,portfwd,ddns,watchdog,led,tz}.conf`, `rc.local`, `dropbear/{authorized_keys,known_hosts}`, dan `/tmp/managed_*` agar factory reset benar-benar mengembalikan Bridge AP bersih (`192.168.1.1`).
- [x] **RF-03** `apps/WebServer/upldform.c`: hentikan pembunuhan `mtlk_pbc_reboot.sh` saat upgrade firmware (sehingga tombol Reset tetap hidup bila upgrade gagal).
- [x] **RF-04** Dokumentasikan U-Boot power-on hard reset (`check_restore_default 3` → `erase 0x103E0000 +20000` saat tombol Reset ditahan 6–8 detik dari kondisi mati) & UART recovery di `RECOVERY_AND_FLASHING_GUIDE.md`.
- [x] **RF-05** `apps/WebServer/webs.c`: perbaiki `websVerifyUploadAuth()` agar mendukung **Basic Auth & Digest Auth** (`websCalcDigest`) serta fallback baca `AdminPassword`/`Password` dari `/mnt/jffs2/sys.conf` dan `/tmp/sys.conf`.
- [x] **RF-06** `apps/WebServer/webs.c`: drop kernel page cache (`/proc/sys/vm/drop_caches`) sebelum `malloc()` upload firmware, dengan fallback otomatis `killall upnpd udhcpc wpa_supplicant wsccmd` + retry `malloc()` sekali pada 32 MB SDRAM.
- [x] **RF-07** `apps/WebServer/upldform.c` & `rootfs-star/root/mtlk/web/index.html`: flush `fflush`/`fsync`/`BLKFLSBUF` tiap **256 KB** saat burn `/dev/mtdblock2` (hemat ~2.8 MB peak RAM dirty cache), hapus spawn `tclsh` (`mtlk_wps_cmd.tcl stop`) saat memegang buffer 3 MB, dan kembalikan pesan `error=...` asli ke SPA `index.html`.

---

## Backlog Pengembangan & Refactoring Selanjutnya (Prioritas Stabilitas & 32 MB SDRAM)

Daftar rinci pekerjaan lanjutan yang siap dieksekusi bertahap (dapat dikerjakan tanpa hardware fisik untuk Batch A–C, dan dilanjutkan Hardware Gate begitu unit fisik tersedia):

### Batch A — Responsivitas CPU 200 MHz & Eliminasi Spaghetti Runtime Scripts
- [ ] **DEV-A1** Bersihkan ~100 sisa write blocking `> /dev/console` di `init_security.sh`, `mtlk_linkstat_event.sh`, `mtlk_wps_cmd.tcl`, `mtlk_wps_event.sh`, `dhcp.tcl`, `dhcp_timer.sh`, `del_wps_temp.sh`, `umedia_kill_process.sh`; audit & hapus dead script `mtlk_linkstat_event_jacky.sh`.
- [ ] **DEV-A2** Pecah monolith `rootfs-star/root/mtlk/web/cgi-bin/router_ctl.cgi` (`1,325` baris) menjadi dispatcher ringan (~120 baris) + modul *lazy-load* per domain di `/root/mtlk/web/cgi-bin/lib/*.sh` agar BusyBox `ash` tidak mem-parse 1,300+ baris tiap 1 HTTP request.
- [ ] **DEV-A3** Refactor `rootfs-star/etc/udhcpc/dhcp.tcl` ke `/bin/sh` murni (memanfaatkan `/lib/wap610n_conf.sh`) agar setiap DHCP renew lease tidak lagi memuat interpreter `tclsh` (`104 KB`) ke SDRAM.

### Batch B — Penghematan SDRAM Tambahan (~250–550 KB)
- [ ] **DEV-B1** Tambah opsi compile-time `ENABLE_HNAP=0` di `apps/WebServer/LINUX/Makefile` untuk mematikan HNAP legacy (`hnap_config_metalink.c` 2,887 baris + `device_discover.c` 1,605 baris + `xml_tree.c`), membuang `um.o`/`umui.o`/`emfdb.o` yang tidak dipakai (`UMSW` kosong), dan mengevaluasi pelepasan `libexpat.so.1.5.2` (~175 KB SDRAM) bila tidak ada pemakai lain.
- [ ] **DEV-B2** Evaluasi pemangkasan file `.asp` & aset gambar OEM lama (~320 KB) yang sudah sepenuhnya tergantikan oleh SPA `rootfs-star/root/mtlk/web/index.html`.

### Batch C — Modularisasi C, Kebersihan Repo (`P2-06`) & CSRF `/goform/*` (`P2-05`)
- [ ] **DEV-C1** Pecah monolith `apps/WebServer/LINUX/main.c` (`3,654` baris) menjadi `api_json.c` (endpoint `/api/*.json`) dan `sysconf_util.c` (helper baca/tulis config & validasi).
- [ ] **DEV-C2** (`P2-05`) Tambah cek Same-Origin (`Origin`/`Referer` vs `Host`) ringan pada handler POST `/goform/*` di `webs.c` / `form.c`.
- [ ] **DEV-C3** (`P2-06`) Pangkas dead repo bloat (~75+ MB: `toolchain/` 55 MB, `apps/e2fsprogs-1.40.4/` 14 MB, `apps/wpa_supplicant-0.5/` 3.8 MB, `apps/Intel-WPS/` 2.6 MB, `apps/mtlk_vb_upnpd/`, `apps/detected_BrLoop/`) & selaraskan catatan uClibc `0.9.28`/`0.9.29`.

### Hardware Gate — Menunggu Akses Unit Fisik WAP610N
- [ ] **HW-01** (`P0-12`) Verifikasi mode AP WPA2-PSK (AES) & WPS di hardware fisik (pastikan apakah `ap_upper.bin` cukup tanpa `hostapd`).
- [ ] **HW-02** Ambil output `dmesg` untuk mengidentifikasi 2–4 file `ProgModel_*.bin` yang benar-benar dimuat `mtlk.ko` di `HWTYPE=B5`, lalu pangkas 90+ `ProgModel_*` board lain (**estimasi hemat ~1.0–1.1 MB SDRAM permanen**, menurunkan ramdisk ext2 dari `8,192 KB` → `~6,912–7,168 KB`!).
- [ ] **HW-03** Uji tombol Reset fisik (tahan 4 detik saat Linux menyala & 7 detik saat power-on U-Boot), uji WebUI firmware upgrade end-to-end, dan rekam baseline `free` / `sysmon` di hardware nyata.
