# Cisco Linksys WAP610N — Master Stabilization & Engineering Roadmap

Checklist pengembangan dan stabilisasi firmware yang tersinkronisasi dengan branch `testing` (`origin/testing`) untuk **Cisco Linksys WAP610N** (STR9100 FA526 ARMv4 @ 200 MHz, 32 MB SDRAM, 4 MiB NOR Flash, Linux `2.6.16-star`, GCC 3.4.6 uClibc).

> [!IMPORTANT]
> **Arah Strategis — Jalur Stabilisasi Firmware (Bukan Pangkas Storage Ekstrem)**
> Budget flash sudah sangat lega (`output/bootpImage` ≈ **2.55 MB** dari batas keras `3.625 MB`, tersisa **~1,098 KB headroom**). Oleh karena itu, prioritas utama proyek sekarang adalah **stabilitas operasional jangka panjang** — nol hang/deadlock, nol OOM pada 32 MB SDRAM, nol korupsi ConfigFS/NOR flash, nol race condition DHCP/WPS/Wi-Fi, dan recovery/flashing yang andal. Penghematan storage ekstrem (seperti menghapus aset `.asp` lama atau HNAP/Expat) diturunkan ke status **Opsional / Prioritas Rendah**.

### Dokumen Pendukung
- [`RECOVERY_AND_FLASHING_GUIDE.md`](RECOVERY_AND_FLASHING_GUIDE.md) — Panduan Reset via U-Boot (tanpa UART), pemulihan & flashing via UART `38400 8N1` / TFTP / Kermit, WebUI upgrade, dan checklist uji fisik.
- [`STABILITY_ANALYSIS_NOTES.md`](STABILITY_ANALYSIS_NOTES.md) — Catatan rinci **19 temuan hardware-dependent** (`HW-K1..K7`, `HW-R1..R7`, `HW-W1..W6`) yang belum bisa dipastikan tanpa unit fisik WAP610N, lengkap dengan perintah verifikasi langsung di perangkat.

---

## Progress Summary

| Phase | Scope | Done | Total | Status |
|---|---|---:|---:|---|
| **Phase 0** | Critical Bugfixes, Regressions & Security Hardening | 11 | 12 | Done in Code (Pending HW Gate `P0-12`) |
| **Phase 1** | RAM/Flash Quick Wins & Build Hygiene | 7 | 8 | Done (`P1-07` Dropbear Deferred) |
| **Phase 2** | Runtime Modernization & Baseline Efficiency | 5 | 6 | Done (`P2-05` Done, `P2-06` Dead Repo Backlog) |
| **Phase 3** | Modern SPA WebUI & C89 Blob Replacement | 2 | 2 | Done on `testing` (`index.html` + `wireless.c`/`wps.c`) |
| **Phase 4** | Forensik Tombol Reset & WebUI Flashing (`RF-01..07`) | 7 | 7 | Done in Code (Pending HW Verification) |
| **Phase 5** | Deep Full-Stack Firmware Stabilization (`ST-01..26`) | 26 | 26 | Done & Live-HW Verified |
| **Phase 6** | Live-HW Swarm Bug Hunt (`de432a22`, `a813ee50`, `d619dca9`) | 3 | 3 | Done (47 files, Verifier PASS) |
| **Phase 7** | Code Structure & DX Refactor (`STB-01..04`, `DX-01..02`) | 6 | 6 | Done (29 files, `make dev-check` PASS) |
| **Phase 8** | Full-Stack Low-Level Bug Hunt & Hardening (Kernel/C89/Runtime/QA) | 4 | 4 | Done on `testing` (CI + Live SSH Verify) |
| **Phase 9** | Live-HW Quirk Fixes & BusyBox Familiar Linux Applet Suite | 4 | 4 | Done on `testing` (CI + Live SSH Verify) |
| **Phase 10** | OpenSSL OCSP Fix, Pure Modern SPA, Native TLS 1.2 (`tlsget`) & `wpkg` Package Manager + WebUI | 6 | 6 | Done & Live-HW Verified (`v2.1.00`) |
| **Total** | | **81** | **85** | |

---

## Phase 5 — Stabilisasi Mendalam Full-Stack (Kernel, `mini-nat`, WebServer, Runtime)

Audit menyeluruh terhadap seluruh subsistem kode sumber untuk menuntaskan bug stabilitas yang 100% dapat dibuktikan secara statis tanpa hardware fisik.

### 5A. Kernel `2.6.16-star` & Driver Hardware STR9100
- [x] **ST-01** `boards/star-6.7.2-mtlk-U-Media-vela/kernel/.config`: nonaktifkan `CONFIG_STR9100_SHNAT`, `CONFIG_STAR9100_SHNAT_PCI_FASTPATH`, dan `CONFIG_FAST_BRIDGE` (100% ABI-safe terhadap `vendor/mtlk/driver/mtlk.ko`; mencegah bypass `mini-nat`/Netfilter dan crash fast-path).
- [x] **ST-02** `kernel/linux-2.6.16-star/include/linux/str9100/str9100_gpio.h` & `include/asm-arm/arch-str9100/star_intc.h`: ubah `INTC_CLEAR_EDGE_TRIGGER_INTERRUPT` / `HAL_INTC_CLEAR_EDGE_TRIGGER_INTERRUPT` dari RMW `|=` ke Write-1-to-Clear (`=`) agar clear 1 IRQ tidak menghapus edge-IRQ perangkat lain.
- [x] **ST-03** `kernel/linux-2.6.16-star/drivers/char/str9100_gpio.c` & `apps/gpio_driver/gpioDevice.c`: perbaiki deadlock recursive spinlock pada `set_edgeintr`/`set_levelintr` (`str9100_gpio_write_direction_bit_unlocked`), inisialisasi register IRQ GPIO bersih saat boot, unmask + clear stale edge sebelum enable IRQ, lindungi `sysled_timer` dengan spinlock + `mod_timer` + arah output GPIO 2, tambah `*eof = 1` di `str9100_gpio_proc()`, dan hentikan kedip timer SYS LED saat `gpio_init`/`gpio_write` pada `SYSTEM_LED_GPIO`.
- [x] **ST-04** `kernel/linux-2.6.16-star/drivers/mtd/maps/str9100.c`: jadikan `crc_table[]` & `crc32()` `static` (cegah bentrok simbol) dan tambahkan `del_mtd_device(mymtd)` pada `cleanup_str9100_mtd()`.
- [x] **ST-05** `kernel/linux-2.6.16-star/drivers/net/str9100/star_gsw_phy.c`: inisialisasi `phy_id = 0` dan periksa nilai balik MDIO read di `std_phy_power_down()` agar kegagalan baca MDIO tidak memaksa PHY ke 10M Half-Duplex.
- [x] **ST-06** `kernel/linux-2.6.16-star/drivers/net/str9100/star_gsw.c`: ganti `disable_irq()` → `disable_irq_nosync()` di dalam `star_gsw_receive_isr()`, hapus flag `NETIF_F_HW_VLAN_RX` & dummy callback tak terimplementasi agar `8021q.ko` memakai jalur VLAN software yang valid, dan tambah `*eof = 1` di `star_gsw_read_proc()`.

### 5B. NAT/Firewall (`mini-nat`) & GoAhead WebServer C89
- [x] **ST-07** `packages/mini-nat/mini_nat.c` & `Makefile.pkg`: izinkan `UDP dport 68` pada `cfg->wan_if` sebelum SPI drop & DMZ DNAT (perbaiki WAN DHCP `RENEWING`/`REBINDING` yang sebelumnya terblokir SPI/DMZ), evaluasi `replace_table("nat")` dan `replace_table("filter")` tanpa short-circuit, dan tambah `-D_LINUX_CONFIG_H`.
- [x] **ST-08** `apps/WebServer/LINUX/main.c`: perbaiki heap memory leak permanen `setenv("TZ")` pada `/api/state.json`, perbaiki pencocokan interface `/api/wifi.json` (`strcmp` alih-alih `strstr` yang salah cocok ke `eth0.X`), naikkan batas buffer `/api/clients.json` (`180` → `256`), cegah `safeFormNetworkBasic()` membunuh WAN `udhcpc`/menghapus default route & `/tmp/resolv.conf` pada mode Router/WISP, ganti `popen(iwconfig)` di `safeAspGetBSSID` ke zero-fork `readLiveWlanIoctl()`, alihkan `isWaitOtherProcessBusy`/`setWaitOtherProcess` ke monotonic `/proc/uptime` (aman dari lompatan NTP), dan reset `SIGPIPE=SIG_DFL` pada child proses.
- [x] **ST-09** `apps/WebServer/management.c`: reset `signal(SIGPIPE, SIG_DFL)` pada seluruh 3 jalur `fork()` child.
- [x] **ST-10** `apps/WebServer/wireless.c`: tambah `#include <signal.h>`, reset `SIGCHLD` + `SIGPIPE` di `wlCloseInheritedFds()`, perbaiki `WepEncryption` + `Authentication` pada WEP AP, hapus spawn ganda `hostapd` di `wlApplySecurityCommon` (delegasi ke `init_security.sh`), perbaiki respon kosong 0-byte pada `stationMode`/invalid `nowMode`, NUL-terminate `nextNl` di `formUpdateLinkStatus`, dan cocokkan BSSID `"Auto"` di `aspGetRadioInfo`.
- [x] **ST-11** `apps/WebServer/wps.c`: perbaiki WPS mode AP pada `formStartWPS` (`conf_via_pbc`/`conf_via_pin` untuk AP vs `get_conf_via_*` untuk STA), jalankan `gui_wps_init.sh stop` di background pada `formCleanWPSFailTemp` (hilangkan freeze HTTP 5 detik), clamp `elapsed >= 120L` (cegah integer overflow 32-bit), serta validasi `WPS_BSSID_USAGE` + lock saat menulis `wlan0.conf` & sync `/tmp`.

### 5C. `init_security.sh`, ConfigFS, QoS, CGIs & DDNS
- [x] **ST-12** `rootfs-star/root/mtlk/web/init_security.sh`: perbaiki path salah fatal `WPA_CONFIG_DIR` (`/mnt/jffs2/etc` → `/mnt/jffs2`), `WPA_APP_DIR` (`/mnt/jffs2/etc` → `/root/mtlk/etc`), dan `SAVED_CONFIGS_DIR` (`/mnt/jffs/saved_configs` → `/root/mtlk/saved_configs`), tambahkan `config_lock.sh` + atomic `.tmp.$$` write, cek kegagalan `write_supplicant_conf`, perbaiki kondisi `NO_SAVE=0` agar `reactivate` tidak balapan flash save, dan hapus dump plaintext PSK (`cat "$WPA_CONF_FILE"`) serta write `/dev/console`.
- [x] **ST-13** `rootfs-star/bin/config_lock.sh`: validasi PID numerik positif, serialisasi reclaim lock basi via `mkdir /tmp/config_lock.reclaim` (cegah hapus lock aktif akibat race), dan increment `WAIT_COUNT` agar tidak spin tak terbatas.
- [x] **ST-14** `rootfs-star/bin/config_umount.sh`, `config_mount.sh`, `config_save.sh`: ganti `grep "^[ \t]*"` (terkena bug BusyBox 1.8.1) dengan `awk`, remount RO + `sync` *sebelum* `calc_config_hash`, validasi numerik `CONFIG_SIZE > 0`, tambah `trap` unlock & abort jika `umount` gagal di `config_mount.sh` (jangan pernah timpa `/tmp/fs.img` yang masih ter-mount!), dan atomic copy `/tmp/{sys,wlan0}.conf`.
- [x] **ST-15** `rootfs-star/bin/wan_udhcpc.sh`, `router_apply.sh`, `root/mtlk/etc/qos_d.sh`: tambah `set -f`, validasi IPv4 & skip churn route/ifconfig saat `renew` tidak berubah; selaraskan `ip_conntrack_max=1536` & `tcp_timeout_established=900` dengan `sysctl.conf`; turunkan limit `pfifo` QoS `100/1100/800/50` (~4.1 MB RAM!) → `32/128/96/32` (~576 KB maks).
- [x] **ST-16** `rootfs-star/root/mtlk/web/cgi-bin/router_ctl.cgi`: perbaiki seluruh 8 titik bug BusyBox 1.8.1 `sed [ \t]` (yang merusak kata berawalan/berakhiran huruf `'t'` seperti `telnet`/`myhost`!) memakai zero-fork `wap_trim_ws` & `tr`; perbaiki `set_conf_kv` agar gagal dengan aman tanpa mengosongkan `sys.conf`/`wlan0.conf`; perbaiki cleanup `atomic_write` & atomic `sync_sys_and_wlan`; ubah `lock_cfg` menjadi fail-closed + `trap 'unlock_cfg' 0`; urutkan `config_save.sh` di `quick_setup` setelah `init_security.sh reactivate`.
- [x] **ST-17** `rootfs-star/root/mtlk/web/cgi-bin/diagnostics.cgi` & `rootfs-star/bin/ddns_updater.sh`: bungkus `ping`/`traceroute` (`-q 1 -m 10 -w 1`) dalam timeout watchdog 15 detik dan bungkus fallback BusyBox `wget` DDNS dalam timeout 8 detik agar server HTTP single-thread GoAhead tidak pernah hang permanen.

### 5D. Runtime Driver Reload, WPS, Linkstat, DHCP & Pembersihan `/dev/console`
- [x] **ST-18** `rootfs-star/root/mtlk/etc/reload_mtlk_driver.sh`: ganti `ps | grep drvhlpr` (yang salah cocok ke `mtlk_drvhlpr.sh`) dengan `pidof drvhlpr`, terapkan ulang `/bin/router_apply.sh router` & `qos` pasca-reload, dan hanya buat `/tmp/init_done` jika tidak ada `/tmp/init_failed`.
- [x] **ST-19** `rootfs-star/root/mtlk/etc/mtlk_wps_event.sh`: batasi `ifconfig wlan0 down/up` saat WPS timeout hanya untuk mode STA (`NETWORK_TYPE=0`) agar tidak memutus semua klien AP, tambah `2>/dev/null` dan guard `cd`.
- [x] **ST-20** `rootfs-star/root/mtlk/etc/WPS_PBC.sh`: ganti lock ke atomic `ln -s "$$"` dengan reclaim ter-serialisasi dan hapus `/dev/gpio0` (Power LED!) dari daftar fallback tombol WPS.
- [x] **ST-21** `rootfs-star/root/mtlk/etc/mtlk_restart_wps.sh`: beri jeda `usleep` sebelum `kill -9 wsccmd`, hentikan `hostapd` secara bersih, tunggu FIFO `[ -p /tmp/WPS_CMD ]` hingga 5 detik sebelum membuka `/tmp/init_done`, dan guard `mtlk_drvhlpr.sh` dengan `pidof drvhlpr`.
- [x] **ST-22** `rootfs-star/root/mtlk/etc/umedia_kill_process.sh` & `mtlk_linkstat_event.sh` & `dhcp_timer.sh`: lewati proses zombie (`Z`) di `umedia_kill_process.sh` (hilangkan hang 10 detik), deduplikasi `dhcp_timer.sh` via `/tmp/dhcp_timer.pid`, pindahkan `sleep 10` + `force_ethpc_renew_ip` ke background subshell dengan cek ulang status link, hapus skrip mati `mtlk_linkstat_event_jacky.sh`.
- [x] **ST-23** `rootfs-star/etc/udhcpc/dhcp.tcl`: perbaiki `route del default gw 0.0.0.0` → `route del default dev $iface`, buat `auto_ap_turn_off` fail-closed + cek ukuran non-zero agar tidak pernah mengosongkan `sys.conf`, validasi integer pada `advance_retry_count`, kill `udhcpc` lama saat `startup`, strip `\r` di `get_parameter`, batasi ukuran `/tmp/dhcp.log` ≤ 32 KB, dan masukkan `ls /dev/pts` ke dalam guard `/tmp/dhcp-dbg-telnet`.
- [x] **ST-24** (`DEV-A1`) Bersihkan seluruh write blocking `> /dev/console` dan kebocoran plaintext PSK pada skrip runtime aktif (`init_security.sh`, `mtlk_linkstat_event.sh`, `umedia_kill_process.sh`, `dhcp.tcl`, `dhcp_timer.sh`, `del_wps_temp.sh`, `mtlk_wps_cmd.tcl`, `update_security.tcl`).
- [x] **ST-25** *(Live HW Fix)* `rootfs-star/lib/wap610n_conf.sh`: hilangkan subshell `$(wap_trim_ws ...)` di dalam loop `while read` (mengubah lookup 1 key di 200 MHz ARMv4 dari **9.94s → 0.24s**, ~41x lebih cepat, menuntaskan stall CGI `router_ctl.cgi?action=state`).
- [x] **ST-26** *(Live HW Fix)* `rootfs-star/bin/config_umount.sh` & `router_ctl.cgi`: naikkan retry `mount -o remount,ro` dari 1x → 5x (jeda 1s + `sync`) dan ganti baca POST `dd bs=1` → `head -c` (terverifikasi pada BusyBox 1.8.1 live).

---

## Phase 6 — Live-HW Swarm Bug Hunt (47 File, Terverifikasi Independen)

- [x] **SW-01** *(Apps/Kernel/QA — `de432a22`, 11 file)*: hapus lubang SPI `UDP:68` di `NF_IP_FORWARD` + guard overflow/loop `mini_nat.c`, ganti `init_timer()+add_timer()` → `del_timer()+mod_timer()` di `gpioDevice.c`, `SIGTERM`/`SIGINT` cleanup di `force_ethpc_renew_ip` & `hnap_wps_status_monitor`, `EINTR`-safe `flock()` di `set_env_param`/`get_env_param` + hapus ELF ter-track, perbaiki `star_gsw.c` NAPI `test_bit(0, &is_qf)` + `netif_poll_disable()` sebelum `free_irq()`, serta tambah QA gate di `docker/verify-firmware.sh` (`vm.panic_on_oom`, `BclSockServer`, `sed [ \t]`, broken symlinks, `tclsh`).
- [x] **SW-02** *(Runtime/CGI/CLI — `a813ee50`, 26 file)*: gate P0 RCE `BclSockServer` (`BCL_Enabled=1`, default `0`), hapus `vm.panic_on_oom` dari `sysctl.conf`, enforce `chmod 600` `hostapd0.conf`, guard broken symlink `/tmp/config.conf`, perbaiki `/bin/curl -u` fast-path + `uuencode` + `-m`, `/bin/sysmon` (`tail -n +4`), `/bin/nettest` overflow 32-bit, `/bin/help` (`STR9100 FA526`), `mtlk_init_country.sh` lock PID, `wps_config_flash.sh` lock/atomic, serta hilangkan ~140 fork di `router_ctl.cgi` + fast-path `url_decode()` + lock `backup_cfg.cgi`/`remote_access.cgi`.
- [x] **SW-03** *(WebServer/WebUI — `d619dca9`, 10 file)*: `umask(0077)` + `chmod 0600 /tmp/web_env.tmp`, `socketSelect` 25 ms saat CGI aktif, hormati CGI `Status:` header, `FD_CLOEXEC` di seluruh socket GoAhead (`webs.c`, `cgi.c`, `default.c`, `device_discover.c`), Same-Origin CSRF `/goform/*`, fix stack buffer overflow `webs.c`/`upldform.c`, monotonic `AuthTimeout` di `security.c`, validasi input `wireless.c`, serta fix 10+ bug SPA `index.html` (WPS AP/STA, site survey signal, cross-band channel, WMM, dirty poll guard, upload size cap).
- [ ] **P0-12** *(Verdict Live-HW)*: Terbukti pasti `ap_upper.bin`/`mtlk.ko` membutuhkan biner userspace `hostapd` (`driver=mtlk`) untuk AP WPA2-PSK — perlu mengembalikan/membangun `hostapd` ke `vendor/mtlk/etc/`.

---

## Phase 4 — Analisis Forensik Reset Tombol & WebUI Flashing (Selesai di Kode)

Panduan lengkap recovery tanpa UART (U-Boot power-on reset), via UART `38400 8N1`, dan checklist uji hardware fisik terdokumentasi di [`RECOVERY_AND_FLASHING_GUIDE.md`](RECOVERY_AND_FLASHING_GUIDE.md).

- [x] **RF-01** `apps/gpio_driver/gpioDevice.c`: tunda sampling pertama `gpio_pbc_start()` sebesar 75 ms via `pbc_timer` dan tambah toleransi *contact bounce* 3 sampel (`~225 ms`) khusus `RESET_DFT_GPIO` (`GPIO 3`).
- [x] **RF-02** `rootfs-star/root/mtlk/etc/mtlk_restore_defaults.sh`: hapus seluruh config custom `/mnt/jffs2/{router,vlan,routes,qos,portfwd,ddns,watchdog,led,tz}.conf`, `rc.local`, `dropbear/{authorized_keys,known_hosts}`, dan `/tmp/managed_*`.
- [x] **RF-03** `apps/WebServer/upldform.c`: hentikan pembunuhan `mtlk_pbc_reboot.sh` saat upgrade firmware.
- [x] **RF-04** Dokumentasikan U-Boot power-on hard reset (`check_restore_default 3` → `erase 0x103E0000 +20000`) & UART recovery di `RECOVERY_AND_FLASHING_GUIDE.md`.
- [x] **RF-05** `apps/WebServer/webs.c`: `websVerifyUploadAuth()` mendukung **Basic Auth & Digest Auth** (`websCalcDigest`) serta fallback baca `AdminPassword`/`Password` dari `/mnt/jffs2/sys.conf` dan `/tmp/sys.conf`.
- [x] **RF-06** `apps/WebServer/webs.c`: drop kernel page cache sebelum `malloc()` upload firmware, dengan fallback otomatis `killall upnpd udhcpc wpa_supplicant wsccmd` + retry `malloc()` sekali pada 32 MB SDRAM.
- [x] **RF-07** `apps/WebServer/upldform.c` & `rootfs-star/root/mtlk/web/index.html`: flush `fflush`/`fsync`/`BLKFLSBUF` tiap **256 KB** saat burn `/dev/mtdblock2`, hapus spawn `tclsh` saat memegang buffer 3 MB, dan kembalikan `error=...` asli ke SPA `index.html`.

---

## Phase 0–3 — Fondasi Sebelumnya (Ringkasan)

### Phase 0 — Hotfix Kritis & Security
- [x] **P0-01..P0-11** Hardening `remote_access.cgi`, `mtlk_upnpd_monitor.sh`, ConfigFS hash/lock, `sshj_tunnel.sh`, runtime hardening, `verify-firmware.sh` 6-stage QA, `main.c`/`management.c`/`webs.c`/`upldform.c`/`security.c` C89 fixes.
- [ ] **P0-12** Hardware verification: konfirmasi operasi AP WPA2-PSK & WPS AP pada WAP610N fisik (`HW-W5` di `STABILITY_ANALYSIS_NOTES.md`).

### Phase 1 — Quick Wins RAM/Flash & Build Hygiene
- [x] **P1-01..P1-06, P1-08** Shared zero-fork `/lib/wap610n_conf.sh`, fix `RD_BLOCKS`, dedup `ProgModel_*.bin`, hapus file mati, LZMA 4 MiB dict, hapus `MTLK_APPS` mati, fix `get_env_param`/`set_env_param`/`mkuboot.sh`.
- [-] **P1-07** Upgrade Dropbear `2022.83` *(Ditunda sesuai arahan user: fokus stabilitas, bukan churn versi SSH)*.

### Phase 2 & 3 — Modernisasi Runtime & SPA WebUI
- [x] **P2-01..P2-04** Unified `docker/container-build.sh` + `SOURCE_DATE_EPOCH`, `timesync.sh`, BusyBox diet + `PREFER_APPLETS` + `MONOTONIC_SYSCALL`, OpenSSL/Expat/Kernel `-Os` + 32 MB `sysctl.conf`.
- [x] **P3-01..P3-02** C89 `wireless.c` + `wps.c` (`USE_BLOB_WIRELESS=0`, `USE_BLOB_WPS=0`) & SPA `index.html` + `/api/state.json`.

---

## Backlog Lanjutan — Jalur Stabilisasi Firmware & DX

### Prioritas 1 — Stabilitas Runtime, Modularitas & DX (Selesai di `testing` Kecuali `STB-05`)
- [x] **STB-01** (`DEV-A3` — `b4bb2a93`) Refactor `rootfs-star/etc/udhcpc/dhcp.tcl` ke `/bin/sh` murni (`dhcp.sh` 558 baris berbasis `/lib/wap610n_conf.sh` + shim 2 baris `dhcp.tcl` yang kompatibel semua caller & `tclsh info complete`) tanpa memuat `tclsh` (`104 KB`) ke SDRAM tiap DHCP renew.
- [x] **STB-02** (`DEV-A2` — `b4bb2a93`) Pecah monolith `rootfs-star/root/mtlk/web/cgi-bin/router_ctl.cgi` (`~1,360` baris) menjadi dispatcher tipis (`207` baris) + modul *lazy-load* per domain di `/root/mtlk/web/cgi-bin/lib/{common,state,network,wireless,services,system}.sh` untuk memangkas waktu parsing `ash` di CPU 200 MHz.
- [x] **STB-03** (`DEV-C1` — `6c04dacd`) Pecah monolith `apps/WebServer/LINUX/main.c` (`3,685` baris → `639` baris) menjadi `wap610n_internal.h`, `sysconf_util.c`, `api_json.c`, dan `net_forms.c` dengan linking C89/GCC 3.4.6 bersih.
- [x] **STB-04** (`P2-05` — `d619dca9`) Tambah proteksi Same-Origin (`Origin`/`Referer` vs `Host`, normalisasi `:80`, tolak `Origin: null`) pada `/goform/*` POST handlers di `webs.c` / `form.c`.
- [x] **DX-01** (`06d9e993`) Modularisasi source SPA `rootfs-star/root/mtlk/web/index.html` (~98 KB) ke `webui/` (`template.html`, `style.css`, 7 modul `webui/js/*.js`) + zero-dependency bundler & verifier `devscripts/build-webui.sh` (`--check`) dengan output byte-for-byte identik.
- [x] **DX-02** (`02a1919f`) Tambah harness verifikasi lokal cepat `make dev-check` (`devscripts/dev-check.sh`) + 53 unit test POSIX `tests/test_wap610n_conf.sh` (<4s untuk compile-check 19 unit C89, 86 POSIX/CGI + 13 bash, 26 Tcl, JS/bundle drift, BusyBox 1.8.1 & hygiene guards).
- [ ] **STB-05** (`P2-06`) Audit & bersihkan dead repo bloat di source tree (bukan runtime flash) serta selaraskan catatan uClibc `0.9.28`/`0.9.29` *(belum disentuh sesuai arahan user)*.

### Prioritas 2 — Hardware Gate (Begitu Unit Fisik WAP610N Tersedia)
- [ ] **HW-01** Jalankan paket diagnostik di [`STABILITY_ANALYSIS_NOTES.md`](STABILITY_ANALYSIS_NOTES.md) dan verifikasi `HW-W5` (`P0-12` AP WPA2-PSK/WPS), `HW-R2` (`gunzip /dev/mtdblock4`), `HW-K1` (`arch_idle` vs CFI NOR save), `HW-K3` (`eth0 down/up` + MDIO), dan `HW-W1` (`iwconfig`/`iwlist`/`mtdump` parsing).
- [ ] **HW-02** Uji tombol Reset fisik (4 detik Linux runtime & 7 detik U-Boot power-on), uji WebUI firmware upgrade end-to-end, dan uji soak stability 24 jam (pantau `VmRSS` `webs`, `free`, `dmesg`, `config_save.sh`).

### Prioritas Rendah / Opsional (Hemat Storage Ekstrem — Tidak Mendesak)
- [ ] **OPT-01** (`DEV-B1`) Opsi compile-time `ENABLE_HNAP=0` di `apps/WebServer/LINUX/Makefile` & evaluasi pelepasan `libexpat.so.1.5.2` (~175 KB SDRAM) bila HNAP tidak dipakai.
- [ ] **OPT-02** (`DEV-B2`) Pangkas file `.asp` & gambar OEM lama (~320 KB) setelah 100% fitur diverifikasi di SPA `index.html`.
- [ ] **OPT-03** (`HW-W6`) Pangkas `ProgModel_*.bin` board lain setelah nama file aktual `HWTYPE=B5` terkonfirmasi dari `dmesg` fisik (~1.0 MB SDRAM tambahan).

---

## Phase 8 — Full-Stack Low-Level Bug Hunt, Security & Engineering Hardening

Empat audit paralel menyeluruh terhadap seluruh subsistem kode sumber (`kernel/drivers/native C`, `WebServer C89`, `runtime/shell/CGI/Tcl`, `build/WebUI/QA/CI`), diselesaikan dalam 4 commit terstruktur pada branch `testing`:

- [x] **P8-01** *(Kernel, Drivers & Native C — `4b0a03d1`, 17 file)*: hapus raw unlocked NOR flash read di `arch_idle()`; buat `str9100_read_counter()` IRQ/rollover-safe & clamp flash map `SZ_8M` → `SZ_4M`; perbaiki timeout/write-buffer abort-reset AMD CFI (`cfi_cmdset_0002.c`); fix W1C `=` di `star_gpio.h`/`star_intc.h`/`star_gsw.h`; fix `str9100_gpio.c` IRQ handler & dead `ret < 0`; tambah `star_gsw_mdio_lock` + filter PHY `0xFFFF` di `star_gsw_phy.c`; fix TX skb free/bounds/ARL polling/non-destructive `/proc/str9100/gsw` di `star_gsw.c`; fix `gpioDevice.c` `gpio_init()`, LED guard, & debouncing 70ms; fix `mini_nat.c` filter-before-nat + flock; skip identical NOR writes di `set_env_param.c`; fix `crc.c`, `force_ethpc_renew_ip.c`, & `hnap_wps_status_monitor.c`.
- [x] **P8-02** *(GoAhead WebServer C89 — `57eb254c`, 23 file)*: enforce `POST`-only CSRF (405) pada seluruh `/goform/*` mutatif (kecuali allowlist read-only); perbaiki `websVerifyUploadAuth()`, monotonic clock di `webs.c`/`websuemf.c`/`cgi.c`; `O_NOFOLLOW` + `mkstemp` + `fstat` `S_ISREG` + `websCloseInheritedFds()`; hapus buffer overflow 2-byte di `upldform.c` & 256 KB flush di `hnap_config_metalink.c`; validasi ketat di `wireless.c`, `wps.c`, `net_forms.c`; escaping UTF-8 + single static buffer 8 KB (hemat 32 KB BSS) di `api_json.c`; drop unused `um.o`/`umui.o`/`mt_task.o` di `LINUX/Makefile`.
- [x] **P8-03** *(Runtime, Shell, CGI & Tcl — `91728b85`, 34 file)*: perbaiki bug P0 BusyBox 1.8.1 `tr` octal-range (yang menghapus seluruh karakter `-` dari SSH keys, `rc.local`, dan JSON!); perbaiki crash top-level Tcl `mtlk_wps_cmd.tcl:144` & `config_lock` + direct `wlan0.conf` read; perbaiki `dhcp.sh` empty `auto_network_type` wipe & `handle_quick_setup` validation order; tambah `wap_admin_user()` + lazy `wap_admin_pass()` + 401 di semua CGI; hapus `dump_firmware.cgi`; default `Telnet_Enabled=0`; atomic `ln -s` locks di `config_lock.sh`/`WPS_PBC.sh`/`timesync.sh`/`sshj_tunnel.sh`; harden `init_security.sh`, `config_{mount,umount}.sh`, `router_apply.sh`, `wan_udhcpc.sh`, `ddns_updater.sh`, `net_watchdog.sh`, `mtlk_init_*.sh`, `nettest`, `curl` (cross-host auth strip), & `flashdump`.
- [x] **P8-04** *(Build, WebUI, QA, Tests & CI)*: sync `lib/` (exclude compiled libs) di `net-ver-mkrootfs.sh` & single version source `output/.config_WAP610N` + `SOURCE_DATE_EPOCH`; fix `make_nv.sh`/`dolink.sh`/`Makefile.MTLK`/`.gitignore`; untrack `apps/busybox-1.8.1/.config`; fix `02-status-quick.js` `.catch` & `04-wireless.js` 4 WEP keys; non-sudo container auto-detect + `tr` octal-range guard + `build-webui.sh --check` di `verify-firmware.sh` & `dev-check.sh`; tambah `tests/test_cgi_common.sh`, `tests/test_versioning.sh`, & `tests/test_webui_routes.mjs`; harden `.github/workflows/compile.yml` (`permissions`, `concurrency`, `tcl` + `dev-check`, `make-3.81.tar.bz2` cache key, `if-no-files-found: error`).

---

## Phase 9 — Live-HW Quirk Fixes & BusyBox Familiar Linux Applet Suite

Audit hardware fisik `192.168.0.1` dan perluasan utilitas Linux familiar pada BusyBox `1.8.1` (tetap menjaga `# CONFIG_DESKTOP is not set` agar format `ps` skrip runtime tidak rusak):

- [x] **P9-01** *(BusyBox 1.8.1 Extended Applets)*: aktifkan 88 opsi utilitas familiar (`diff`, `patch`, `ed`, `ar`, `bzip2`, `bunzip2`, `cpio`, `unzip`, `cal`, `catv`, `cksum`, `comm`, `expand`, `fold`, `hostid`, `install`, `logname`, `od`, `sum`, `unexpand`, `yes`, `reset`, `resize`, `ttysize`, `crond`, `crontab`, `time`, `fuser`, `nmeter`, `setsid`, `start-stop-daemon`, `run-parts`, `pipe_progress`, `mountpoint`, `dc`, `ipcs`, `ipcrm`, `microcom`, `watchdog`, `chrt`, `cryptpw`, `bbconfig`, `telnet`, `ipcalc`, `pscan`, `ftpget`, `ftpput`, `iprule`, `iptunnel`, `nameif`, `zcip`, `tcpsvd`, `udpsvd`, `ASH_RANDOM_SUPPORT`, `MD5_SHA1_SUM_CHECK`, `DATE_ISOFMT`, `FIND_DELETE`, `TOP_DECIMALS`, `TOPMEM`, `WGET_LONG_OPTIONS`, `TAR_BZIP2`, `TAR_LONG_OPTIONS`, `EDITING_HISTORY=128`, dll.) di `boards/star-6.7.2-mtlk-U-Media-vela/busybox/.config`.
- [x] **P9-02** *(Symlink Hygiene & Ramdisk Free Blocks)*: hapus 19 symlink BusyBox mati dari `rootfs-star/`, bersihkan symlink `*busybox` lama otomatis di `apps/busybox-1.8.1/Makefile.MTLK`, cegah overwrite symlink di `devscripts/net-ver-mkrootfs.sh`, tambah `/var/spool/cron/crontabs` (`net-ver-mkrootfs.sh` & `etc/inittab`), dan gunakan `genext2fs -m 0 -N 1792` agar `df -h` menampilkan free space `/` yang nyata (bukan `0 / 100%`).
- [x] **P9-03** *(Live-HW WPS, Init & Logging Fixes)*: cegah `WPS_PBC.sh` berjalan/trigger saat `NonProc_WPS_ActivateWPS=0` + debounce 3s (`HW-R1`); tambah guard FIFO `write_wps_fifo` di `mtlk_wps_cmd.tcl` (stop pembuatan file reguler korup `/tmp/WPS_CMD`); exit otomatis `mtlk_wps_msgloop.tcl` jika FIFO hilang 15s (stop orphan spin loop); `umask 077` & cleanup non-FIFO di `mtlk_init_wps.sh`; ganti `ps | grep` → `pidof` di `mtlk_init.sh` & `mtlk_init_wls_apps.sh` + guard `-x hostapd`; hilangkan duplikasi log `logread` di `diag_log.sh`.
- [x] **P9-04** *(Shell UX, CLI Polish & QA Guards)*: rapikan `rootfs-star/etc/profile` (`PATH`, dynamic `PS1`, `PAGER=/usr/bin/less`, `HISTFILE=/tmp/.ash_history`, aliases `la`/`l`); perbaiki exit code `0` `--help` pada `flashdump`/`curl`/`nettest`; tambah section `help tools`; tambah BusyBox symlink consistency & `--help` checks di `devscripts/dev-check.sh` serta verifikasi 20 applet + 0 stale symlink di `docker/verify-firmware.sh`.

---

## Phase 10 — OpenSSL OCSP Fix, Pure Modern SPA, Native TLS 1.2 (`tlsget`) & `wpkg` Package Manager

- [x] **P10-01** *(OpenSSL 0.9.8a `OCSP_SERVICELOC_it` Fix)*: hapus flag `no-ocsp` dari `apps/openssl-0.9.8a/Makefile.MTLK` (sebelumnya merusak `wpa_supplicant`, `wpa_passphrase`, dan `wsccmd`) dan perluas audit simbol di `docker/verify-firmware.sh` agar ikut memverifikasi simbol unresolved di `libcrypto.so.0.9.8` & `libssl.so.0.9.8`.
- [x] **P10-02** *(Pure Modern SPA — Legacy GoAhead UI Removed)*: hapus aset WebUI klasik OEM (`station/`, `admin/`, `status/`, `wireless/`, `network/`, `image/`, `lang/`, `*.asp`, `linksys*.css`, `func.js`, `u-media.js`, `goahead_logo.gif` ≈ ~540 KB RAM hemat); sederhanakan `websHomePageHandler()` di `apps/WebServer/LINUX/main.c` untuk redirect `/` & semua `*.asp` ke `/index.html`; hapus link Classic UI di `webui/js/06-system.js` serta perbarui guard `net-ver-mkrootfs.sh` & `verify-firmware.sh`.
- [x] **P10-03** *(Native TLS 1.2 `packages/tlsget` — BearSSL 0.6)*: bundle `bearssl-0.6.tar.gz` + 12 modern root CA (`ca_anchors.h`), buat `packages/tlsget/tlsget.c` C89 (`135 KB` stripped) dengan dukungan TLS 1.2, redirect `-L`, timeout `-m`, chunked decoding, clock fallback, dan `--sha256`; hubungkan `/bin/curl` `https://` ke `/usr/bin/tlsget`.
- [x] **P10-04** *(`wpkg` Package Manager & `/opt -> /tmp/opt`)*: buat `rootfs-star/bin/wpkg` (POSIX `ash`, atomic lock, resolusi `Depends`, verifikasi SHA256/MD5, guard path aman, reverse-dep check, `auto.list` persistensi + boot restore hook di `mtlk_init_start.sh`, `status --json`), pindahkan `upnpd` dari base rootfs ke paket opsional `packages/repo/09-upnpd/`, dan tambah unit test `tests/test_wpkg.sh`.
- [x] **P10-05** *(CI Package Repo & WebUI Packages Tab)*: buat 10 resep cross-compile di `packages/repo/` (`ncurses`, `htop`, `nano`, `libpcap`, `tcpdump`, `socat`, `strace`, `iperf`, `upnpd`, `http-serve`), workflow `.github/workflows/packages.yml` (publish ke GitHub Release `packages-v1`), backend CGI `wpkg.cgi`, dan tab WebUI `webui/js/06b-packages.js` (`#packages`).
- [x] **P10-06** *(Live-HW Fixes & Full Internet Verification — `Arrasta_LT2`)*: hapus flag OpenSSL `no-ssl2` (`SSLv2_method`), hapus deadlock BusyBox 1.8.1 `tar -xzf`/`-tzf` & unsupported `gzip -t` di `wpkg` (`gzip -dc | tar`), tambah symlink `/usr/lib -> /tmp/opt/lib` untuk `ld-uClibc.so.0` (tanpa butuh `LD_LIBRARY_PATH`), hapus ketergantungan `librt.so.0` di `socat`, tambah shared PIC `atexit_compat.o` (`on_exit`) + `verify_stage_abi()` di `packages/repo/common.sh` untuk `libpcap`/`tcpdump`/`socat`/`iperf`, bersihkan `lang/` mati & export env di `run_webs.sh`. Terverifikasi live di `192.168.0.1`: `curl -sI https://github.com` (`HTTP/1.1 200 OK` via BearSSL TLS 1.2), `wpkg update/install/remove`, seluruh 10 paket jalan bersih tanpa `LD_LIBRARY_PATH`, reverse-dep guards aktif, dan `/cgi-bin/wpkg.cgi` teruji.
