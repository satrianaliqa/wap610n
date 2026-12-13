# WAP610N — Catatan Analisis Stabilitas & Temuan Hardware-Dependent

Dokumen ini merangkum **seluruh temuan audit mendalam yang belum dapat dikonfirmasi 100% tanpa unit fisik Cisco Linksys WAP610N** (STR9100 / FA526 ARMv4 @ 200 MHz, 32 MB SDRAM, 4 MiB NOR Flash, kernel Linux `2.6.16-star`, driver proprietary `vendor/mtlk/driver/mtlk.ko`).

Tujuannya agar siapapun (pemilik perangkat atau kontributor berikutnya) yang memegang hardware nyata + akses SSH/UART (`38400 8N1`) dapat langsung memverifikasi tiap hipotesis, mengambil data diagnostik yang tepat, lalu menerapkan perbaikan final tanpa menebak-nebak.

> [!NOTE]
> Semua bug stabilitas yang **100% pasti secara statis** (SHNAT/FastBridge, spinlock rekursif GPIO, W1C INTC, `star_gsw` ISR/VLAN/MDIO, `mini-nat` DHCP renewal, memory leak `TZ` WebServer, `init_security.sh` path salah, BusyBox `sed [ \t]`, ConfigFS lock/race, WPS AP disconnect storm, `dhcp.tcl` route/config wipe, `pfifo` 4 MB RAM, dll.) **sudah langsung diperbaiki di kode** dan tercatat di [`AUDIT_ROADMAP.md`](AUDIT_ROADMAP.md) (Phase 5: `ST-01..ST-24`).

---

## Log Verifikasi Live Hardware (2026-12-13 — Build `3805d675`)

Pengujian langsung pada unit fisik **Cisco Linksys WAP610N** (STR9100 FA526 @ 200 MHz, 32 MB SDRAM, kernel `2.6.16-star #1 Sun Dec 13 12:27:31 UTC 2026`) via SSH jump `wap610n@ssh-j.com`:

- **Baseline Kesehatan**: `MemTotal: 30,760 kB`, **`MemFree: 12,680–12,852 kB` (~12.8 MB bebas!)**, `load average: 0.00`, `webs` `VmRSS: 1,376 kB` (5 FD terbuka, 0 leak pasca poll), `br0`/`eth0`/`wlan0` 0 error & 0 dropped.
- **Temuan Terverifikasi LULUS di Hardware Nyata**:
  - `HW-K2` (parsial): `panic=10` sudah aktif di `/proc/cmdline`.
  - `HW-K3` (boot PHY): `PHY 1, reg 3, PHY Identifier 2=0x8201` → `init RTL8201CP` mulus, 0 error RX/TX.
  - `HW-R2`: `gunzip -c /dev/mtdblock4` exit `0` dan ukuran identik (`1,048,576 B`) dengan `/tmp/fs.img`.
  - `HW-R3`: `find /mnt/jffs2 -path /mnt/jffs2/lost+found -prune -o \( -type f -o -type l \) -print` berfungsi penuh; `/tmp/.config_saved.hash` valid & `config_save.sh` sukses skip tulis NOR flash saat hash cocok.
  - `HW-R6`: UART0 `/dev/ttyS0` `38400 8N1`, `-crtscts`, `clocal` aktif.
  - `HW-R7`: BusyBox 1.8.1 `head -c` terkonfirmasi jalan (`exit 0`) → `router_ctl.cgi` sudah dialihkan dari `dd bs=1` ke `head -c`.
  - `HW-W1`: Output aktual `mtlk.ko` (`iwconfig`: `Channel=1`; `iwlist scan`: `Channel:11`, `Signal level=-71 dBm`, `Extra:2.4 band`, `Extra:not WPS`/`Extra:WPS`; `iwpriv g_ConInfo`: `Not supported`; `mtdump constatus`: tabel valid) **100% cocok** dengan parser `apps/WebServer/wireless.c`.
  - `HW-W2` & `HW-W3`: `wget /api/status.json` hanya **130 ms** (`0.13s`) dengan `VmRSS` tetap `1,376 kB`.
- **2 Bug Live Hardware Ditemukan & Langsung Diperbaiki**:
  1. **Stall 41x di `/lib/wap610n_conf.sh` (`ST-25`)**: `_lhs=$(wap_trim_ws "$_lhs")` di dalam loop `while read` memicu ~120 `fork()` per lookup di BusyBox 1.8.1 `ash`, memakan **9.94 detik per 1 key** pada CPU 200 MHz ARMv4 (sehingga `router_ctl.cgi?action=state` macet >60 detik). Diubah ke inline `_wap_trim_into` & `_wap_conf_get_file_into` tanpa subshell (**9.94s → 0.24s, 41x lebih cepat!**).
  2. **Retry `remount,ro` di `config_umount.sh` (`ST-26`)**: Pada `20:15:15` terlihat `config_umount: remount ro failed; aborting flash write` saat ada pembaca lambat memegang `/mnt/jffs2`. Retry dinaikkan dari 1x → **5x** (jeda 1s + `sync`).
- **Temuan Swarm Live-HW Hunt & Perbaikan (`de432a22`, `a813ee50`, `d619dca9` — 47 file)**:
  1. **P0 RCE + Idle Load `BclSockServer`**: `netstat` + `strings` di hardware nyata membuktikan `BclSockServer` mendengar tanpa autentikasi di `0.0.0.0:1111` (TCP) & `0.0.0.0:69` (UDP TFTP) dengan perintah `SYSTEM`/`SHELL` root RCE + 2 thread `R` pemicu load avg tinggi → kini di-gate di belakang opt-in `BCL_Enabled=1` (default `0`) di `mtlk_init_wls_daemons.sh` + QA check di `verify-firmware.sh`.
  2. **Verdict Definitif `P0-12` (`HW-W5` — `hostapd`)**: **TERBUKTI PASTI** `ap_upper.bin` + `mtlk.ko` **TIDAK** menangani WPA/WPA2-PSK AP secara native (`iwpriv wlan0` & `/proc/sys/dev/mtlk/wlan0/*` tidak punya kontrol WPA/PSK/RSN; `mtlk.ko` hanya mengimplementasikan WEXT `SIOCSIWENCODEEXT`/`SIOCSIWGENIE` + event `NEWSTA` + `EAPoL` ke userspace; `wsccmd` mengeksekusi `./hostapd`). Untuk AP WPA2-PSK, biner `hostapd` (`driver=mtlk`) wajib dikembalikan ke `vendor/mtlk/etc/` atau dibangun dari source.
  3. **Kebocoran `/tmp/web_env.tmp` (`0644`)**: `mt_api.o` menulis plaintext `ASP_AdminPassword` / `PSK` / `WPS_DevicePIN` world-readable → diperbaiki dengan `umask(0077)` + `chmod 0600` di `main.c`, serta `FD_CLOEXEC` di seluruh socket GoAhead (`webs.c`, `cgi.c`, `default.c`, `device_discover.c`).
  4. **Runtime, Sysctl & CLI Live Fixes**: hapus `vm.panic_on_oom` (tidak ada di Linux 2.6.16), perbaiki `/bin/curl -u` (`1.09s` → fast-path `wget` + `uuencode`), `/bin/sysmon` (`tail -n +4`), `/bin/help` (`STR9100 FA526`), `/bin/nettest` (overflow 32-bit), broken symlink `/tmp/config.conf`, `chmod 600` `hostapd0.conf`, fast-path `url_decode()` & zero-fork CGIs, `socketSelect` 25 ms saat CGI aktif, Same-Origin `/goform/*`, monotonic `AuthTimeout`, perbaikan `index.html` (WPS AP/STA, site survey signal, channel cross-band, WMM, dirty poll guard), `mini_nat.c` SPI forward hole, `gpioDevice.c` `mod_timer`, dan `star_gsw.c` NAPI `is_qf`.
- **Masih Menunggu Uji Fungsional Lanjutan di Hardware**:
  - `HW-W5` (`P0-12`): Kembalikan/bangun biner `hostapd` (`driver=mtlk`) agar mode AP **WPA2-PSK (AES)** berfungsi penuh.
  - `HW-K1` (stress `config_save.sh` saat idle), `HW-K3` (`eth0 down/up` berulang via UART), `HW-K4` (`iperf` 100 Mbps).

---

## Ringkasan Indeks Temuan Belum Pasti (Perlu Live Hardware)

| ID | Subsystem | Ringkasan Masalah | Risiko |
|---|---|---|---|
| **HW-K1** | Kernel Idle / NOR Flash | `arch_idle()` membaca mentah NOR `0x10020000` saat CFI NOR erase/write berjalan | Tinggi (korupsi flash / hang) |
| **HW-K2** | Kernel Watchdog & Reboot | Tidak ada hardware WDT (`CONFIG_WATCHDOG` mati) & `emergency_restart()` melewati `star_gsw_notify_reboot()` | Menengah |
| **HW-K3** | Ethernet `star_gsw.c` | `star_gsw_close()`/`open()` tidak me-reset index DMA `FSSD`/`TSSD`; fallback `force_port0_100Mbps()` saat MDIO gagal | Menengah |
| **HW-K4** | Ethernet `star_gsw.c` | TX ring penuh melakukan `NETDEV_TX_BUSY` spin tanpa `netif_stop_queue()` & lazy TX free (40 skb) | Menengah |
| **HW-K5** | Ethernet / Switch Proc | Proc `/proc/str9100/switch_port_*` memanggil MDIO RTL8306 (bukan RTL8201CP single-PHY) | Rendah–Menengah |
| **HW-K6** | Kernel Config / QoS | Efek bit 24 `GSW_SWITCH_CONFIG` pasca-disable SHNAT PCI fastpath; beban CPU `CBQ` + `GETTIMEOFDAY`; `SYN_COOKIES` | Rendah–Menengah |
| **HW-K7** | Kernel Ramdisk | `CONFIG_BLK_DEV_RAM_SIZE=16384` (potensi RAM membengkak jika proses runtime menulis ke `/`) | Rendah |
| **HW-R1** | `WPS_PBC.sh` | Perilaku `/dev/gpio13` saat dibuka/dibaca (`cat`): apakah bisa EOF 0-byte dan memicu tight loop? | Menengah |
| **HW-R2** | `config_mount.sh` | Exit code BusyBox 1.8.1 `gunzip -c /dev/mtdblock4` terhadap trailing byte `0xFF` NOR flash | Tinggi |
| **HW-R3** | `config_umount.sh` | Presedensi `find -path ... -prune -o (...)` pada BusyBox 1.8.1 `find` | Menengah |
| **HW-R4** | `mtlk_restart_wps.sh` | Exit code `drvhlpr` saat menerima `SIGTERM` (bisa memicu `mtlk_drvhlpr.sh` reload/reboot) | Menengah |
| **HW-R5** | `mtlk_wps_event.sh` | Timing pembersihan status WPS pada mode STA + DHCP setelah WPS gagal | Rendah |
| **HW-R6** | Serial UART0 | Perilaku hardware flow-control `/dev/console` di STR9100 jika kabel serial tidak terpasang | Rendah |
| **HW-R7** | `router_ctl.cgi` | Latensi `dd bs=1 count=8192` untuk baca POST body pada ARMv4 200 MHz | Rendah |
| **HW-W1** | `apps/WebServer/wireless.c` | Format output aktual `iwconfig`, `iwlist wlan0 scan` (5 GHz & dBm/%), `iwpriv g_ConInfo`, `mtdump wlan0 constatus` pada `mtlk.ko` | Menengah |
| **HW-W2** | `apps/WebServer/` | Tren RSS & penggunaan stack `webs` setelah 1.000+ poll `/api/*.json` + save Wi-Fi pada 32 MB SDRAM | Menengah |
| **HW-W3** | `apps/WebServer/webs.c` | Latensi CGI hingga 1000 ms akibat `socketSelect(-1, 1000)` di bawah `SIGCHLD=SIG_IGN` | Rendah |
| **HW-W4** | `apps/WebServer/device_discover.c` | Socket UDP HNAP tanpa `FD_CLOEXEC` terwarisi ke child `doSystem("... &")` | Rendah–Menengah |
| **HW-W5** | `vendor/mtlk/` (`P0-12`) | Apakah AP mode WPA2-PSK (AES) & WPS berjalan penuh lewat `ap_upper.bin` tanpa biner `hostapd`? | Tinggi |
| **HW-W6** | `vendor/mtlk/` (`HW-02`) | Daftar 2–4 file `ProgModel_*.bin` yang benar-benar di-load `mtlk.ko` di `HWTYPE=B5` | Rendah (optimasi RAM) |

---

## Bagian 1 — Kernel `2.6.16-star` & Driver SoC STR9100

### HW-K1: `arch_idle()` Membaca Raw NOR Flash (`0x10020000`) Saat CFI Erase/Write
- **Lokasi**:
  - `kernel/linux-2.6.16-star/include/asm-arm/arch-str9100/system.h:34-40`
  - `kernel/linux-2.6.16-star/drivers/mtd/chips/cfi_cmdset_0002.c` (`do_write_oneword`, `do_erase_oneblock`, `UDELAY`, `uWriteTimeout`)
- **Analisis**:
  - Fungsi `arch_idle()` di STR9100 melakukan *raw memory read* pada alamat NOR Flash `0x10020000` sebelum mengeksekusi instruksi idle (kemungkinan besar *silicon erratum workaround* resmi Star Semi agar bus AHB/SMC tidak lockup saat masuk idle).
  - Masalahnya: driver MTD CFI (`cfi_cmdset_0002.c`) melepas `chip->mutex` dan memanggil `schedule()` saat menunggu siklus *erase* / *program* selesai (`UDELAY`). Jika CPU masuk `arch_idle()` tepat ketika chip NOR sedang dalam mode CFI `FL_ERASING` atau `FL_WRITING`, pembacaan alamat `0x10020000` tidak akan mengembalikan data array normal (melainkan *status toggle bits*), atau pada beberapa chip NOR dapat mengganggu state machine CFI.
  - Selain itu, `uWriteTimeout` di `cfi_cmdset_0002.c` pada `HZ=100` (10 ms/jiffy) sangat sempit (~1 jiffy).
- **Mengapa Belum Diubah**:
  - **DILARANG menghapus baris baca `0x10020000` di `arch_idle()` secara buta** tanpa hardware nyata — jika itu adalah *erratum workaround* silikon STR9100, menghapusnya bisa membuat SoC freeze acak saat idle!
- **Cara Verifikasi di Hardware Nyata**:
  1. Uji simpan konfigurasi berulang kali saat CPU dalam keadaan idle:
     ```sh
     for i in 1 2 3 4 5; do
       echo "# test $i" >> /mnt/jffs2/sys.conf
       /bin/config_save.sh
       dmesg | tail -n 20
     done
     ```
  2. Perhatikan apakah muncul pesan MTD CFI timeout/error atau `simpdiff` retry > 0 pada `config_umount.sh`.
  3. Jika terjadi error CFI hanya saat idle: opsi aman adalah menambahkan counter global `atomic_t str9100_nor_busy` yang di-increment/decrement di `cfi_cmdset_0002.c` (saat `FL_ERASING`/`FL_WRITING`), lalu di `arch_idle()` lewati `cpu_do_idle()` / read `0x10020000` ketika `atomic_read(&str9100_nor_busy) > 0`.

---

### HW-K2: Tidak Ada Hardware Watchdog & `emergency_restart()` Melewati Reset GSW
- **Lokasi**:
  - `boards/star-6.7.2-mtlk-U-Media-vela/kernel/.config` (`CONFIG_WATCHDOG` tidak diset; tidak ada `str9100_wdt.c` di tree)
  - `kernel/linux-2.6.16-star/drivers/net/str9100/star_gsw.c` (`star_gsw_notify_reboot`)
- **Analisis**:
  - SoC STR9100 memiliki blok peripheral Hardware Watchdog Timer (register `0x75000000` pada datasheet STR9100), tetapi tidak ada driver WDT di kernel BSP ini. Bila kernel hang/deadlock atau `mtlk.ko` crash, perangkat hanya bisa pulih lewat cabut-colok listrik.
  - Selain itu, `star_gsw_notify_reboot()` hanya terpanggil pada *graceful reboot* (`reboot_notifier`), bukan `emergency_restart()` / kernel panic (`panic=10` jika diset). Jika GSW DMA tidak dihentikan sebelum soft-reset SoC, ada kemungkinan U-Boot menerima state DMA/PHY kotor.
- **Cara Verifikasi di Hardware Nyata**:
  - Uji `reboot -f` (tanpa graceful shutdown) dan pastikan U-Boot + Ethernet `eth0` pulih 100% setiap kali.
  - Uji penambahan `panic=10` di kernel command line (atau `/proc/sys/kernel/panic = 10` di `sysctl.conf`) agar kernel panic otomatis reboot setelah 10 detik.
  - Jika suatu saat ingin menambah driver `str9100_wdt`, verifikasi register fisik WDT STR9100 via `devmem` dulu sebelum diaktifkan.

---

### HW-K3: `star_gsw_close()`/`open()` Tidak Me-Reset Index DMA `FSSD`/`TSSD` & Fallback `force_port0_100Mbps()`
- **Lokasi**:
  - `kernel/linux-2.6.16-star/drivers/net/str9100/star_gsw.c` (`star_gsw_open`, `star_gsw_close`)
  - `kernel/linux-2.6.16-star/drivers/net/str9100/star_gsw_phy.c` (`rtl_init`, `force_port0_100Mbps`)
- **Analisis**:
  - Saat `ifconfig eth0 down && ifconfig eth0 up` dijalankan, `star_gsw_open()` tidak selalu menyinkronkan ulang pointer ring DMA `FSSD`/`TSSD` dengan register hardware (`GSW_FS_DMA_CTRL`, `GSW_TS_DMA_CTRL`). Pada beberapa revisi silikon STR9100, men-down/up `eth0` berulang kali dapat menyebabkan RX/TX terhenti (silent stall).
  - Saat boot, jika MDIO read PHY ID (`0x8201` untuk Realtek RTL8201CP) gagal sekali saja, `rtl_init()` dapat jatuh ke jalur fallback `force_port0_100Mbps()` tanpa auto-negotiation, yang bisa menimbulkan *duplex mismatch* dengan switch modern (terlihat sebagai throughput lambat & banyak CRC/collision error).
- **Cara Verifikasi di Hardware Nyata**:
  ```sh
  dmesg | grep -i -E 'gsw|phy|rtl|8201|mac|eth0'
  for i in 1 2 3 4 5; do
    ifconfig eth0 down; sleep 1; ifconfig eth0 up; sleep 2
    ping -c 3 -W 2 <GATEWAY_IP> || echo "FAIL at iter $i"
  done
  cat /proc/str9100/gsw 2>/dev/null || ifconfig eth0
  ```
  - Jika iterasi `down/up` membuat `eth0` mati, perbaiki `star_gsw_close()`/`open()` untuk mematikan DMA (`TS_DMA_STOP`/`FS_DMA_STOP`), menguras descriptor ring, dan me-reset indeks ring ke 0 sebelum menghidupkan DMA kembali.

---

### HW-K4: `star_gsw.c` TX Ring Penuh (`NETDEV_TX_BUSY` Spin & Lazy Free 40 skb)
- **Lokasi**: `kernel/linux-2.6.16-star/drivers/net/str9100/star_gsw.c` (`star_gsw_send_packet`)
- **Analisis**:
  - Ketika ring TX penuh, driver mengembalikan `NETDEV_TX_BUSY` **tanpa** memanggil `netif_stop_queue(dev)` (dan tidak ada mekanisme TX-done interrupt untuk memanggil `netif_wake_queue(dev)`). Akibatnya, saat beban saturasi 100 Mbps, qdisc kernel dapat melakukan *busy-retry* di softirq.
  - Selain itu, driver baru membebaskan skb TX yang sudah terkirim secara malas (*lazy free* per batch ~40 skb), sehingga pada trafik pelan ~40 skb (`~80 KB`) tertahan di ring TX.
- **Mengapa Belum Diubah**:
  - Mengaktifkan TX-done IRQ baru di `star_gsw.c` mengubah profil interrupt dan berisiko memicu *TX hang* jika bit IRQ mask STR9100 tidak persis sesuai perilaku silikon.
- **Cara Verifikasi di Hardware Nyata**:
  - Jalankan stress test `iperf` / `netcat` 100 Mbps dua arah selama 5 menit sambil memantau `top`, `cat /proc/interrupts`, dan `ifconfig eth0` (`TX dropped` / `overruns`).
  - Jika CPU softirq (`si%`) mencapai 100% atau paket drop parah saat saturasi TX, pertimbangkan timer TX-reclaim ringan atau TX-complete IRQ yang teruji di unit fisik.

---

### HW-K5: Proc `/proc/str9100/switch_port_*` Menggunakan Register RTL8306
- **Lokasi**:
  - `kernel/linux-2.6.16-star/drivers/net/str9100/star_gsw.c:3670-3688`
  - `kernel/linux-2.6.16-star/drivers/net/str9100/star_gsw_phy.c:4994-5098`
- **Analisis**:
  - Fungsi `star_switch_set_port_enable`, `star_switch_set_port_disable`, dan `star_switch_get_port_link_status` ditulis oleh OEM untuk board dengan 5-port switch **RTL8306** (PHY 0–4), padahal WAP610N hanya punya 1 port Ethernet PHY **RTL8201CP** (PHY addr 1).
  - Menulis angka port tertentu ke `/proc/str9100/switch_port_disable` berpotensi menyentuh register MDIO PHY 1 (RTL8201CP).
  - Binary `detected_BrLoop` sudah tidak dipasang lagi di build WAP610N, namun proc entry tetap dibiarkan demi kompatibilitas jika ada utilitas OEM yang membacanya.
- **Cara Verifikasi di Hardware Nyata**:
  - Pastikan tidak ada skrip runtime yang menulis ke `/proc/str9100/switch_port_*`: `grep -rn switch_port_ /root /bin /etc`.
  - Jika memang 100% tidak terpakai di WAP610N, guard berbasis PHY ID (`0xC852` untuk RTL8306) aman ditambahkan di `star_gsw_phy.c`.

---

### HW-K6: Efek Bit 24 `GSW_SWITCH_CONFIG` Pasca-Disable SHNAT, Beban CPU CBQ, & `CONFIG_SYN_COOKIES`
- **Lokasi**:
  - `boards/star-6.7.2-mtlk-U-Media-vela/kernel/.config`
  - `kernel/linux-2.6.16-star/drivers/net/str9100/star_gsw.c` (blok `#ifdef CONFIG_STAR9100_SHNAT_PCI_FASTPATH`)
- **Analisis**:
  1. Mematikan `CONFIG_STR9100_SHNAT`, `CONFIG_STAR9100_SHNAT_PCI_FASTPATH`, dan `CONFIG_FAST_BRIDGE` (`ST-01`) membuang jalur *software fast-path* yang melewati Linux Netfilter (`mini-nat`) serta membuang bug crash/korupsi paket. Satu hal yang perlu diamati di hardware: dalam `star_gsw.c`, `CONFIG_STAR9100_SHNAT_PCI_FASTPATH` juga mengatur bit 24 pada register `GSW_SWITCH_CONFIG` (terkait mode forwarding switch internal). Secara kode, bit ini memang hanya untuk fastpath, tetapi wajib dites throughput LAN↔WLAN setelah build baru di-flash.
  2. `CONFIG_NET_SCH_CLK_GETTIMEOFDAY=y` bersama `CBQ` pada CPU 200 MHz memanggil `do_gettimeofday()` per paket saat QoS aktif. Jika bandwidth shaping terasa berat di CPU, uji apakah `CONFIG_NET_SCH_CLK_JIFFIES` atau `tbf` (sudah dipakai di `router_apply.sh`) cukup ringan.
  3. `CONFIG_SYN_COOKIES` saat ini mati (wajar untuk AP rumahan, namun bila mode Router WAN terekspos publik, mengaktifkannya memberi proteksi SYN flood dengan biaya flash sangat kecil).
- **Cara Verifikasi di Hardware Nyata**:
  - Uji throughput LAN ↔ WLAN (Bridge & Router NAT mode) serta ping stabilitas selama 10 menit.
  - Uji mode Router + QoS aktif dan pantau `top` / `sysmon`.

---

### HW-K7: `CONFIG_BLK_DEV_RAM_SIZE=16384` (16 MB Ceiling pada Ramdisk Ext2)
- **Lokasi**: `boards/star-6.7.2-mtlk-U-Media-vela/kernel/.config`
- **Analisis**:
  - Ukuran image ext2 aktual saat ini `8,192 KB` (`8 MB`), namun kernel mengizinkan alokasi halaman ramdisk hingga `16,384 KB`. Karena ext2 berukuran tetap `8 MB`, page cache ramdisk umumnya tidak melebihi ukuran filesystem-nya, tetapi pastikan tidak ada proses yang menulis file besar ke `/` (selalu gunakan `/tmp` yang berbasis `tmpfs`).
- **Cara Verifikasi di Hardware Nyata**:
  - Cek `df -h` dan `cat /proc/meminfo` (`Buffers`, `Cached`, `MemFree`) setelah uptime 24 jam.

---

## Bagian 2 — Runtime Scripts, ConfigFS, WPS & DHCP (`rootfs-star/`)

### HW-R1: `WPS_PBC.sh:80` — Risiko Tight Loop Jika `/dev/gpio13` Mengembalikan EOF
- **Lokasi**: `rootfs-star/root/mtlk/etc/WPS_PBC.sh:80`
- **Analisis**:
  - `WPS_PBC.sh` menunggu tombol fisik WPS dengan `if cat "$WPS_PBC_GPIO" > /dev/null 2>&1; then`.
  - Secara desain, driver `gpio.ko` melakukan blocking read hingga tombol ditekan lalu mengembalikan data & EOF. Namun jika suatu kondisi driver membuat `read()` segera mengembalikan `0` (EOF) tanpa menunggu tombol, `cat` akan exit `0` seketika dan memicu loop tak terbatas yang terus men-trigger WPS & menghabiskan 100% CPU.
- **Cara Verifikasi di Hardware Nyata**:
  - Cek `ps` dan `top` sesaat setelah boot dan setelah menekan tombol WPS 1 kali; pastikan `cat /dev/gpio13` tetap dalam status `S` (sleeping), tidak berkedip-kedip atau memicu `mtlk_wps_cmd.tcl` berulang kali.
  - Jika ternyata pernah EOF seketika, tambahkan throttle minimum (misalnya cek selisih `/proc/uptime` minimal 3 detik antar trigger).

---

### HW-R2: `config_mount.sh:58` — Exit Code BusyBox 1.8.1 `gunzip -c /dev/mtdblock4` pada Trailing `0xFF`
- **Lokasi**: `rootfs-star/bin/config_mount.sh:58-67`
- **Analisis**:
  - Partisi `/dev/mtdblock4` berukuran tetap `128 KB`, sedangkan file `config.img.gz` hanya ~10–30 KB. Sisa byte di akhir sektor NOR Flash berisi `0xFF` (atau sisa data lama).
  - Beberapa versi BusyBox `gunzip` mengeluarkan peringatan `trailing garbage ignored` atau bahkan exit non-zero jika membaca stream langsung dari block device dengan trailing `0xFF` di belakang gzip trailer! Jika `gunzip` mengembalikan `$? != 0`, `config_mount.sh` akan menganggap MTD4 rusak dan **otomatis me-restore factory defaults setiap boot**!
- **Cara Verifikasi di Hardware Nyata**:
  - Setelah menyimpan config (`config_save.sh`), jalankan manual di shell (tanpa merusak mount):
    ```sh
    gunzip -c /dev/mtdblock4 > /tmp/test_mtd4.img; echo "EXIT=$?"
    ls -la /tmp/test_mtd4.img
    rm -f /tmp/test_mtd4.img
    ```
  - Pastikan `EXIT=0` dan ukuran `/tmp/test_mtd4.img` cocok dengan `/tmp/fs.img`.
  - Jika `EXIT!=0` meskipun `/tmp/test_mtd4.img` valid (ext2 magic `0xEF53` di offset `1080`), ubah `config_mount.sh` untuk memverifikasi keberhasilan via ukuran non-zero + `mount -o loop,rw` alih-alih semata-mata exit code `gunzip`.

---

### HW-R3: `config_umount.sh:18` & `config_mount.sh:13` — Presedensi `find -prune` BusyBox 1.8.1
- **Lokasi**: `rootfs-star/bin/config_umount.sh:18`, `rootfs-star/bin/config_mount.sh:13`
- **Analisis**:
  - `calc_config_hash()` menjalankan:
    ```sh
    find "$CONFIG_MNT" -path "$CONFIG_MNT/lost+found" -prune -o \( -type f -o -type l \) -print
    ```
  - BusyBox 1.8.1 memiliki dukungan `-path`, `-prune`, dan `\(` tergantung opsi `CONFIG_FEATURE_FIND_*` di `.config` BusyBox. (Kita sudah cek `.config` BusyBox, namun tetap wajib dipastikan hasil output-nya tidak kosong di perangkat nyata karena `CUR_HASH` kosong akan memaksa tulis NOR flash setiap save.)
- **Cara Verifikasi di Hardware Nyata**:
  ```sh
  find /mnt/jffs2 -path /mnt/jffs2/lost+found -prune -o \( -type f -o -type l \) -print
  cat /tmp/.config_saved.hash
  ```
  - Pastikan output mencantumkan `/mnt/jffs2/sys.conf`, `/mnt/jffs2/wlan0.conf`, dll., dan `/tmp/.config_saved.hash` berisi 32 karakter hex MD5.

---

### HW-R4: `mtlk_restart_wps.sh` — Exit Code `drvhlpr` Saat `SIGTERM`
- **Lokasi**: `rootfs-star/root/mtlk/etc/mtlk_restart_wps.sh:7-9`, `rootfs-star/root/mtlk/etc/mtlk_drvhlpr.sh`
- **Analisis**:
  - `mtlk_drvhlpr.sh` adalah wrapper loop yang memeriksa exit code biner `drvhlpr` (misal exit `1` = reload driver, exit `2` = reboot!).
  - Saat `mtlk_restart_wps.sh` mengirim `killall drvhlpr` lalu `kill -9`, belum pasti apakah `drvhlpr` menangkap `SIGTERM` dan keluar dengan kode `1` atau `2`, yang bisa membuat wrapper `mtlk_drvhlpr.sh` yang masih hidup memicu reload/reboot tak terduga.
- **Cara Verifikasi di Hardware Nyata**:
  - Uji restart WPS dari WebUI atau jalankan `/root/mtlk/etc/mtlk_restart_wps.sh` lewat SSH dan periksa `ps | grep drvhlpr` serta `dmesg`/`logread` — pastikan hanya 1 instance `drvhlpr` berjalan dan perangkat tidak reboot sendiri.

---

### HW-R5: `mtlk_wps_event.sh:145-153` — Cleanup State WPS di Mode STA + DHCP
- **Lokasi**: `rootfs-star/root/mtlk/etc/mtlk_wps_event.sh:145-153`
- **Analisis**:
  - Saat WPS gagal (timeout/overlap/PIN error) pada mode STA dengan IP dinamis (`ip_config_method = 0`), `gui_wps_init.sh stop` sengaja dilewati di `mtlk_wps_event.sh` dengan asumsi `dhcp.tcl` atau `dhcp_timer.sh` akan membersihkannya. Jika DHCP tidak pernah terpicu ulang (misal STA gagal reconnect ke AP lama), flag `/var/gui_wps_waiting` bisa tertinggal sampai `wpsCleanTempClock.sh` selesai.
- **Cara Verifikasi di Hardware Nyata**:
  - Uji WPS timeout di mode STA + DHCP, lalu periksa apakah halaman WPS di WebUI kembali normal dalam ≤120 detik dan `/var/gui_wps_waiting` terhapus.

---

### HW-R6: Perilaku Hardware Flow-Control UART0 `/dev/console` di STR9100
- **Lokasi**: Semua skrip yang sebelumnya menulis ke `/dev/console` (sudah dibersihkan pada Phase 5; tersisa hanya pesan kernel/boot)
- **Analisis**:
  - Pada beberapa board berbasis STR9100, penulisan besar-besaran ke `/dev/console` saat tidak ada kabel serial terhubung dapat melambatkan proses (atau block jika RTS/CTS aktif di UART). Seluruh skrip runtime panas (`init_security.sh`, `mtlk_linkstat_event.sh`, `umedia_kill_process.sh`, `dhcp.tcl`, `mtlk_wps_cmd.tcl`, `dhcp_timer.sh`, `del_wps_temp.sh`) sudah dibersihkan dari `> /dev/console`.
- **Cara Verifikasi di Hardware Nyata**:
  - Verifikasi dengan `stty -F /dev/ttyS0 -a` apakah `-crtscts` aktif, dan pastikan boot serial log (`38400 8N1`) tetap bersih dan informatif.

---

### HW-R7: `router_ctl.cgi:469` — Latensi `dd bs=1 count=8192` pada ARMv4 200 MHz
- **Lokasi**: `rootfs-star/root/mtlk/web/cgi-bin/router_ctl.cgi` (bagian pembacaan `POST` body)
- **Analisis**:
  - `dd bs=1 count=$CONTENT_LENGTH` melakukan 1 syscall `read()` + 1 syscall `write()` per byte. Untuk payload besar (misalnya `ssh_keys` atau `rc_local` 4 KB), itu berarti 8.192 syscall pada CPU 200 MHz (~20–80 ms, masih aman tetapi bisa dipercepat dengan `dd bs=256` atau `head -c "$CONTENT_LENGTH"` jika didukung BusyBox 1.8.1).
- **Cara Verifikasi di Hardware Nyata**:
  - Cek apakah `head -c 4` didukung BusyBox di target, dan ukur waktu simpan `rc_local` 4 KB lewat tab Network di browser.

---

## Bagian 3 — C89 WebServer, `mini-nat` & Proprietary Metalink Blobs

### HW-W1: Parsing Output `iwconfig`, `iwlist wlan0 scan`, `iwpriv g_ConInfo`, & `mtdump` pada `mtlk.ko`
- **Lokasi**: `apps/WebServer/wireless.c`
- **Analisis**:
  - Implementasi C89 `wireless.c` (pengganti blob `wireless.o`) mengurai output teks dari utilitas wireless Metalink:
    1. `iwconfig wlan0`: apakah `mtlk.ko` menampilkan `Channel=` atau `Frequency:5.xxx GHz`?
    2. `iwlist wlan0 scan`: heuristik deteksi 5 GHz (`"5.2"`, `"5.1"`, `"5.8"`, dll.) serta format kualitas sinyal (apakah `Signal level=-65 dBm` atau persentase `Signal level=70/100`?).
    3. `iwpriv wlan0 g_ConInfo` dan `mtdump wlan0 constatus`: format kolom aktual untuk daftar client terhubung / status koneksi STA.
- **Cara Verifikasi di Hardware Nyata**:
  - Jalankan keempat perintah berikut via SSH saat Wi-Fi aktif (baik di mode AP maupun STA, 2.4 GHz & 5 GHz) dan simpan output mentahnya:
    ```sh
    iwconfig wlan0
    iwlist wlan0 scan | head -n 60
    iwpriv wlan0 g_ConInfo
    /root/mtlk/etc/mtdump wlan0 constatus
    ```
  - Bandingkan dengan parser di `apps/WebServer/wireless.c` dan sesuaikan bila ada format string yang meleset.

---

### HW-W2: Stabilitas Memori (RSS & Stack) `webs` pada 32 MB SDRAM Jangka Panjang
- **Lokasi**: `apps/WebServer/LINUX/main.c`, `apps/WebServer/webs.c`
- **Analisis**:
  - Leak `setenv("TZ")` di `/api/state.json` sudah diperbaiki (`ST-08`), namun GoAhead 2.1.x memiliki alokator internal `balloc` (`bopen`/`balloc`/`bfree`). Pada perangkat 32 MB RAM tanpa swap, perlu dipastikan RSS `webs` stabil (tidak merangkak naik terus) setelah ribuan request `/api/status.json`, `/api/wifi.json`, `/api/state.json`, dan operasi simpan konfigurasi.
- **Cara Verifikasi di Hardware Nyata**:
  ```sh
  # Catat RSS awal
  grep -E 'VmRSS|VmSize|VmData' /proc/$(pidof webs)/status
  # Jalankan 500 poll dari PC LAN ke /api/status.json & /api/wifi.json, lalu cek lagi:
  grep -E 'VmRSS|VmSize|VmData' /proc/$(pidof webs)/status
  free
  ```
  - Target sehat: kenaikan `VmRSS` ≈ `0 KB` setelah warm-up awal.

---

### HW-W3: Latensi CGI Hingga 1000 ms (`socketSelect(-1, 1000)` + `SIGCHLD=SIG_IGN`)
- **Lokasi**: `apps/WebServer/webs.c`, `apps/WebServer/cgi.c`
- **Analisis**:
  - GoAhead `webs` menjalankan `socketSelect(-1, 1000)` dan polling status proses CGI di loop utama dengan `SIGCHLD=SIG_IGN`. Pada kondisi tertentu saat proses CGI cepat selesai, respon bisa tertahan sampai tick `select()` berikutnya (hingga ~1 detik).
- **Cara Verifikasi di Hardware Nyata**:
  - Ukur waktu respon `curl -w "%{time_total}\n" -o /dev/null -s -u admin:admin http://192.168.1.1/cgi-bin/router_ctl.cgi?action=state`. Jika konsisten ~1.0s padahal CGI selesai <100 ms, kurangi timeout `socketSelect` ketika `cgiList` tidak kosong (misal 50–100 ms).

---

### HW-W4: `device_discover.c` Socket UDP Tanpa `FD_CLOEXEC`
- **Lokasi**: `apps/WebServer/device_discover.c`
- **Analisis**:
  - Socket UDP discovery (untuk HNAP/Linksys discovery) dibuka tanpa `fcntl(fd, F_SETFD, FD_CLOEXEC)`. Saat `webs` menjalankan background job lewat `doSystem("... &")`, child daemon yang panjang umurnya dapat mewarisi FD socket UDP tersebut; jika `webs` di-restart oleh `monitor_web.sh`, port UDP bisa gagal `bind()` (`EADDRINUSE`) selama child masih hidup.
- **Cara Verifikasi di Hardware Nyata**:
  - Cek `ls -l /proc/*/fd` setelah menyimpan setting lewat WebUI dan periksa apakah daemon background (`udhcpc`, `hostapd`, `config_save.sh`) mewarisi socket dari `webs`. (Catatan: `wlCloseInheritedFds()` di `wireless.c` sudah menutup FD ≥ 3, namun `doSystem()` di file lain masih memakai `system()`.)

---

### HW-W5 (`P0-12`): Operasi AP Mode WPA2-PSK (AES) & WPS Tanpa `hostapd`
- **Lokasi**: `vendor/mtlk/etc/`, `rootfs-star/root/mtlk/web/init_security.sh`, `rootfs-star/root/mtlk/etc/mtlk_init_wls_apps.sh`
- **Analisis**:
  - Pada tree repository ini (`vendor/mtlk/etc/`), biner `wpa_supplicant` dan `wsccmd` tersedia, **tetapi biner `hostapd` dan `hostapd_cli` tidak ada**.
  - Pada chipset Metalink Wave 200 / MT2000 dengan firmware `ap_upper.bin`, autentikasi WPA2-PSK AP bisa saja ditangani di level firmware/driver atau memang membutuhkan `hostapd` eksternal (tergantung versi driver r3868 + `ap_upper.bin`).
  - Catatan: Bug path salah di `init_security.sh` (`WPA_APP_DIR="/mnt/jffs2/etc"` → `"/root/mtlk/etc"`) sudah diperbaiki pada Phase 5 sehingga `mtpriv` dan penulisan `/mnt/jffs2/hostapd0.conf` / `wpa_supplicant0.conf` kini bekerja di lokasi yang benar.
- **Cara Verifikasi di Hardware Nyata**:
  1. Setel perangkat ke **AP Mode** dengan **WPA2-Personal (AES)** dan passphrase 12 karakter.
  2. Cek `ps`, `ls -la /mnt/jffs2/hostapd0.conf`, dan coba sambungkan smartphone/laptop ke SSID WAP610N.
  3. Jika klien bisa terhubung & mendapat IP + internet lancar tanpa `hostapd`, maka `ap_upper.bin` menanganinya secara native (tandai `P0-12` selesai!).
  4. Jika klien gagal handshake 4-way WPA2, maka biner `hostapd` yang dikompilasi dengan driver backend `driver=mtlk` wajib ditambahkan ke `vendor/mtlk/etc/` atau dibangun dari `apps/`.

---

### HW-W6 (`HW-02`): Identifikasi `ProgModel_*.bin` Aktual untuk `HWTYPE=B5`
- **Lokasi**: `vendor/mtlk/images/`
- **Analisis**:
  - Saat ini semua 90+ file `ProgModel_*.bin` tetap dibundel (sudah dideduplikasi via symlink di `P1-03`), namun di hardware WAP610N (`HWTYPE=B5`) driver `mtlk.ko` hanya memuat 2–4 file spesifik (umumnya untuk 2.4 GHz & 5 GHz).
- **Cara Verifikasi di Hardware Nyata**:
  ```sh
  dmesg | grep -i -E 'ProgModel|cal_|contr_|ap_upper|sta_upper|HWTYPE|firmware'
  ```
  - Catat nama file pasti yang dimuat `mtlk.ko` pada kedua pita (2.4 GHz & 5 GHz, AP & STA) sebelum pernah memangkas file lainnya. (Catatan: karena fokus sekarang adalah **stabilitas**, pemangkasan ini opsional kecuali memang butuh tambahan ~1 MB SDRAM.)

---

## Paket Diagnostik Cepat (Copy-Paste Saat Unit Fisik Sudah Terhubung)

Begitu WAP610N fisik sudah ter-flash firmware terbaru dari branch `testing` dan bisa diakses lewat SSH/UART, jalankan 1 blok ini untuk mengumpulkan hampir seluruh data verifikasi di atas sekaligus:

```sh
{
  echo "=== SYSTEM ==="
  uname -a; uptime; free; df -h
  echo "=== DMESG (MTL/GSW/MTD/GPIO) ==="
  dmesg | grep -i -E 'mtlk|gsw|phy|rtl|mtd|cfi|gpio|oom|bug|oops|warn|progmodel'
  echo "=== NETWORK & WLAN ==="
  ifconfig -a; route -n; brctl show
  iwconfig wlan0
  /root/mtlk/etc/mtdump wlan0 constatus 2>/dev/null || true
  echo "=== CONFIGFS & HASH ==="
  mount | grep jffs2
  find /mnt/jffs2 -path /mnt/jffs2/lost+found -prune -o \( -type f -o -type l \) -print
  cat /tmp/.config_saved.hash 2>/dev/null || true
  echo "=== PROCESSES & WEBS RSS ==="
  ps
  grep -E 'VmRSS|VmSize' /proc/$(pidof webs)/status 2>/dev/null || true
} > /tmp/wap610n_hw_audit.txt
cat /tmp/wap610n_hw_audit.txt
```
