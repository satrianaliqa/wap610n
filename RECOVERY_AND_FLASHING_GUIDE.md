# 🛠️ WAP610N — Panduan Forensik Reset Tombol, Recovery & Flashing Lengkap

Dokumen operasional super-detail untuk menangani **Cisco Linksys WAP610N** (`STR9100 / FA526 @ 200 MHz`, `32 MB SDRAM`, `4 MiB NOR Flash`) ketika tombol Reset tidak merespons, akses WebUI terkunci/lupa IP, atau flashing WebUI gagal — mencakup metode **tanpa UART** (U-Boot Hard Reset), **via UART `38400 8N1`**, **via WebUI**, serta **checklist diagnostik hardware fisik**.

---

## 1. 🔬 Analisis Forensik: Kenapa Tombol Reset & Flashing WebUI Sebelumnya Gagal?

### A. Akar Masalah Tombol Reset Fisik (`GPIO 3`) Tidak Merespons
Dari audit kode kernel, driver GPIO, dan skrip userspace, ditemukan **4 penyebab nyata**:

| ID | Lokasi Kode | Penyebab Kegagalan di Hardware Nyata | Perbaikan yang Sudah Diterapkan |
|---|---|---|---|
| **RF-01** | `apps/gpio_driver/gpioDevice.c` (`gpio_pbc_start`, `pbc_validate_push`) | Saat tombol ditekan (falling edge `GPIO 3`), ISR langsung memanggil `pbc_validate_push()` pada **T = 0 ms** (tanpa jeda debounce!). Sedikit saja *contact bounce* mikroswitch tua terbaca HIGH (`GPIO_OFF`), deteksi langsung batal. Selain itu, selama tahan 3 detik (36 sampel × 75 ms), **1 sampel glitch** saja langsung membatalkan seluruh proses reset. | Menunda sampel pertama **75 ms** lewat `pbc_timer[gpio]` (tidak sampling di T=0 ms dalam ISR) dan memberi toleransi **3 sampel berturut-turut** (`~225 ms`) sebelum dianggap dilepas untuk `RESET_DFT_GPIO` (`GPIO 3`). |
| **RF-02** | `rootfs-star/root/mtlk/etc/mtlk_restore_defaults.sh` | Restore default lama **hanya** menimpa `sys.conf` & `wlan0.conf`. File konfigurasi lanjutan di `/mnt/jffs2/` (`router.conf`, `vlan.conf`, `routes.conf`, `qos.conf`, `portfwd.conf`, `ddns.conf`, `watchdog.conf`, `led.conf`, `tz.conf`, `rc.local`, `dropbear/authorized_keys`) **tidak pernah dihapus**! Jika Router/WISP/VLAN/Firewall salah setting, tombol Reset tetap tidak mengembalikan akses `192.168.1.1`. | Menambahkan pembersihan penuh semua file custom `/mnt/jffs2/*.conf`, `rc.local`, `dropbear/authorized_keys`, `known_hosts`, dan `/tmp/managed_*` sebelum regenerasi default Bridge AP `192.168.1.1`. |
| **RF-03** | `apps/WebServer/upldform.c` (`BurnImage`) | Saat upload firmware dimulai, `upldform.c` menjalankan `pkill -f ...mtlk_pbc_reboot.sh`. Jika upload gagal/ditolak, daemon tombol Reset (`mtlk_pbc_reboot.sh`) mati permanen sampai perangkat dicabut listrik. | Tidak lagi membunuh `mtlk_pbc_reboot.sh` saat proses upgrade firmware. |
| **RF-04** | Kondisi OS / Firmware Lama di Perangkat | Jika OS Linux yang saat ini terpasang di device sedang hang/OOM, atau `gpio.ko` gagal termuat, atau tombol hanya ditekan saat Linux menyala < 3 detik, daemon Linux tidak akan merespons. | Gunakan **Cara 1 (U-Boot Power-On Hard Reset — tahan tombol SEBELUM colok listrik)** yang bekerja di level bootloader **sebelum Linux berjalan**! |

### B. Akar Masalah Flashing Firmware via WebUI Gagal
Dari audit `apps/WebServer/webs.c`, `apps/WebServer/upldform.c`, dan `rootfs-star/root/mtlk/web/index.html`, ditemukan **4 penyebab nyata**:

| ID | Lokasi Kode | Penyebab Kegagalan di Hardware Nyata | Perbaikan yang Sudah Diterapkan |
|---|---|---|---|
| **RF-05** | `apps/WebServer/webs.c` (`websVerifyUploadAuth`) | Hanya memeriksa `WEBS_AUTH_BASIC` dan `/tmp/sys.conf` (`AdminPassword`). Sesi browser yang memakai **Digest Auth** (`WEBS_AUTH_DIGEST`) atau config yang hanya memiliki `Password` / `/mnt/jffs2/sys.conf` langsung ditolak **`HTTP 401 Unauthorized`**. | Mendukung **Basic Auth & Digest Auth** (`websCalcDigest`), serta fallback membaca `AdminPassword` / `Password` dari `/mnt/jffs2/sys.conf` maupun `/tmp/sys.conf`. |
| **RF-06** | `apps/WebServer/webs.c` (`upldImage` handler) | Mencoba `malloc(3.1 MB)` di RAM **sebelum** mengosongkan page cache atau mematikan daemon latar belakang pada 32 MB SDRAM → sering memicu **`HTTP 400 Insufficient memory for upload`** atau OOM-kill. | Menulis `3` ke `/proc/sys/vm/drop_caches` sebelum `malloc()`; jika tetap gagal, otomatis `killall upnpd udhcpc wpa_supplicant wsccmd` + drop caches + retry `malloc()` sekali lagi. |
| **RF-07** | `apps/WebServer/upldform.c` (`MT_BurnAndVerifyImage` & `BurnImage`) + `index.html` | (1) Menulis seluruh `2.6–3.1 MB` ke `/dev/mtdblock2` tanpa flush berkala menumpuk **+3.1 MB dirty page cache** di RAM bersamaan dengan buffer `malloc` (**~6.2 MB peak RAM**!). (2) Memanggil `./mtlk_wps_cmd.tcl stop` (`tclsh`) saat sedang memegang buffer 3 MB. (3) Jika validasi image gagal, `BurnImage()` tetap membalas `<body>OK</body>` sehingga WebUI hanya menampilkan pesan generik `"Invalid image or flash write failed!"` tanpa alasan sebenarnya. | (1) Flush (`fflush` + `fsync` + `BLKFLSBUF`) tiap **256 KB** sehingga dirty cache mentok di 256 KB (hemat **~2.8 MB peak RAM**). (2) Ganti `tclsh` stop dengan `killall wsccmd`. (3) Kirim pesan error asli (`error=<alasan>`) ke SPA `index.html` agar penyebab kegagalan tampil jelas. |

---

## 2. ⚡ Cara 1 — Hard Reset ConfigFS TANPA UART (Level Bootloader U-Boot)

> [!TIP]
> **Coba cara ini DULU sebelum membongkar casing untuk UART!**
> Berdasarkan kode asli U-Boot WAP610N (`u-boot-1.1.4/include/configs/star_orion_umedia.h` baris 97 & `u-boot-1.1.4/common/cmd_flash.c` baris 287–324), U-Boot mengecek **GPIO 3 (active-low)** saat awal power-on:
> ```c
> #define CONFIG_RESTORE_DEFAULTS_COMMAND "if check_restore_default 3; then erase $config_offset +20000; led 0 2 3; fi;"
> ```

### Langkah-langkah:
1. **Cabut adaptor power 12V** dari WAP610N, tunggu 5 detik.
2. **Tekan dan TAHAN tombol Reset** (lubang kecil di belakang perangkat) menggunakan klip kertas/jarum **SEBELUM** menyolokkan listrik.
3. Sambil **tetap menahan tombol Reset**, **colokkan adaptor 12V**.
4. **TERUS TAHAN tombol Reset selama 7–10 detik penuh** (U-Boot melakukan sampling 5 kali dengan jeda 1 detik penuh; jika lepas sebelum detik ke-5, reset batal!).
5. Jika berhasil, U-Boot otomatis menjalankan `erase 0x103E0000 +20000` (menghapus bersih partisi `mtdblock4` ConfigFS 128 KB di NOR flash!) dan menyalakan/mengedipkan LED, lalu boot ke Linux dengan konfigurasi pabrik baru (**IP default `192.168.1.1`**, user `admin` / pass `admin`).
6. Lepas tombol Reset dan tunggu **45–60 detik** sampai LED Power hijau solid.
7. Set IP statis PC ke `192.168.1.100` (subnet `255.255.255.0`), hubungkan kabel LAN ke WAP610N **melalui switch/router** (Catatan: PHY RTL8201CP tidak punya Auto-MDIX pada U-Boot, walaupun di Linux biasanya tetap lebih stabil via switch), lalu buka `http://192.168.1.1/`.

### Bonus: U-Boot Auto-Recovery TFTP (Jika Firmware `mtdblock2` Korup)
Jika checksum `bootpImage` di `0x10040000` gagal, U-Boot otomatis masuk mode `safe_recovery_cmd`:
- Router mengambil IP **`2.2.2.1`**, mencari server TFTP di **`2.2.2.2` UDP port `2555`**, dan meminta file **`bootpImage`**.
- Cukup set PC ke `2.2.2.2/24`, jalankan TFTP server di port `2555` berisi file `bootpImage` (rename dari `WAP610N_v*.bin`), lalu nyalakan router.

---

## 3. 🔌 Cara 2 — Manual Reset Config & Flashing via Serial UART (`38400 8N1`)

Jika Cara 1 tidak mempan (misal tombol fisik rusak/aus atau ingin langsung flashing firmware terbaru hasil CI tanpa lewat WebUI):

### A. Wiring USB-TTL (3.3V — CP2102 / CH340 / FT232)
Header 4-pin di PCB dekat SoC/RAM:
```text
[ PIN 1 (Kotak): VCC 3.3V ] -> JANGAN DICOLOK! (BIARKAN KOSONG!)
[ PIN 2 (Bulat): TX Board ] -> Sambung ke RX USB-TTL
[ PIN 3 (Bulat): RX Board ] -> Sambung ke TX USB-TTL
[ PIN 4 (Bulat): GND      ] -> Sambung ke GND USB-TTL
```
**Parameter Serial Wajib**: **`38400` baud, `8N1`, Flow Control `None`** (BUKAN `115200`!).

```bash
# Contoh buka terminal serial di Linux host:
picocom -b 38400 /dev/ttyUSB0
# atau pakai toolkit repo ini:
cd firmware-flasher && ./flasher.sh
```

### B. Opsi 2A — Reset ConfigFS Saja dari Prompt U-Boot (Paling Cepat & Aman)
1. Buka terminal serial `38400 8N1`.
2. Colok adaptor power 12V ke WAP610N, lalu segera tekan **Enter / Space berulang** untuk menghentikan countdown `bootdelay=1` hingga muncul prompt:
   ```text
   MTLK U-MEDIA VB #
   ```
3. Hapus **HANYA** partisi ConfigFS `mtdblock4` (`0x103E0000`, ukuran `128 KB` = `0x20000`):
   ```text
   erase 0x103E0000 +20000
   reset
   ```
   > [!CAUTION]
   > **JANGAN PERNAH** menjalankan `erase` di bawah `0x10040000` (`0x10000000–0x1003FFFF` berisi U-Boot, NVRAM, & Kalibrasi Radio!).

### C. Opsi 2B — Reset ConfigFS dari Linux Serial Console (Jika Router Sudah Boot ke Linux)
Jika prompt sudah masuk ke shell Linux (`# ` pada `ttyS0` `38400 8N1`):
```sh
# Cek kenapa tombol reset / jaringan bermasalah dulu (opsional):
cat /proc/str9100/gpio
lsmod
ps | grep -E 'pbc|webs|udhcp|dropbear'
ifconfig -a
cat /mnt/jffs2/router.conf 2>/dev/null

# Jalankan factory reset penuh & reboot:
/root/mtlk/etc/mtlk_restore_defaults.sh 1 1
```
Jika `mtlk_restore_defaults.sh` error atau `/mnt/jffs2` korup, bisa paksa hapus semua isi config lalu reboot:
```sh
rm -f /mnt/jffs2/router.conf /mnt/jffs2/vlan.conf /mnt/jffs2/routes.conf /mnt/jffs2/qos.conf /mnt/jffs2/portfwd.conf /mnt/jffs2/rc.local
/bin/config_save.sh
reboot
```

### D. Opsi 2C — Flashing Firmware Baru Hasil CI via U-Boot (TFTP LAN atau Auto-Flasher)

#### Metode Otomatis 1-Klik (Disarankan)
1. Unduh artefak `WAP610N_v*.bin` dari GitHub Actions CI (`testing` branch terbaru).
2. Copy ke `firmware-flasher/firmware/bootpImage` (dan/atau `WAP610N_v2.0.00.bin`).
3. Audit biner terlebih dahulu:
   ```bash
   cd firmware-flasher
   python3 tools/verify_firmware.py firmware/bootpImage
   ```
   Pastikan: ukuran $\le$ `3,801,088 B`, Magic `0xEA000006`, Device ID `0x0012`, dan Header CRC32 == Footer CRC32.
4. Jalankan auto-flasher (otomatis pilih TFTP LAN 2 detik, atau fallback UART Kermit bila LAN tidak terpasang):
   ```bash
   ./flasher.sh
   # pilih menu Flash Auto, lalu cabut-colok power router saat diminta
   ```

#### Metode Manual di Prompt U-Boot (`MTLK U-MEDIA VB #`)
1. Siapkan server TFTP di PC ber-IP `192.168.1.100` dengan file `bootpImage` (bisa pakai `sudo python3 firmware-flasher/tools/tftp_server.py`).
2. Hubungkan LAN PC & WAP610N (via switch/router agar link PHY RTL8201CP naik).
3. Di prompt `MTLK U-MEDIA VB #`, jalankan berurutan **satu per satu**:
   ```text
   setenv ipaddr 192.168.1.1
   setenv serverip 192.168.1.100
   tftp 0x100000 bootpImage
   cksum 0x100000
   ```
   > **STOP & CEK**: Pastikan `tftp` selesai tanpa error dan `cksum 0x100000` mencetak **OK / valid**, serta `$filesize` $\le$ **`0x3a0000`** (`3,801,088` bytes)!
4. Jika `cksum 0x100000` VALID, burn ke NOR flash `mtdblock2` (`0x10040000`) dan bersihkan ConfigFS lama (opsional tapi sangat disarankan saat lompat versi besar):
   ```text
   erase 0x10040000 +0x3a0000
   cp.b 0x100000 0x10040000 $filesize
   cksum 0x10040000
   erase 0x103E0000 +20000
   reset
   ```
   *(Jangan matikan listrik sampai `cp.b` dan `cksum 0x10040000` selesai!)*

---

## 4. 🌐 Cara 3 — Flashing via WebUI (Setelah Akses `192.168.1.1` Kembali)

1. Login ke `http://192.168.1.1/` (`admin` / `admin` atau password tersimpan).
2. Pastikan kabel LAN terhubung (jangan upgrade lewat Wi-Fi bila memungkinkan).
3. Buka menu **System → Firmware Upgrade**, pilih file `WAP610N_v*.bin` (atau `bootpImage`) hasil CI.
4. Dengan perbaikan `RF-05..RF-07` pada build terbaru:
   - Basic Auth & Digest Auth keduanya diterima,
   - Cache kernel otomatis di-drop sebelum alokasi buffer upload,
   - Penulisan `mtdblock2` di-flush tiap 256 KB (bebas OOM 2x RAM spike),
   - Pesan error asli akan tampil bila file ditolak (tidak lagi pesan generik).
5. Tunggu hingga progress bar mencapai 100% dan perangkat reboot otomatis (~45–60 detik).

---

## 5. 📋 Checklist Diagnostik Saat Hardware Fisik Sudah di Tangan

Saat nanti perangkat fisik WAP610N sudah bisa diakses (via UART/SSH/Telnet), jalankan perintah-perintah ini dan simpan output-nya untuk tahap optimasi final (termasuk memangkas **~1.1 MB `ProgModel_*.bin`** tak terpakai dan menutup `P0-12`):

```sh
# 1. Cek RAM aktual & beban proses setelah optimasi (target Free RAM jauh lebih lega)
free
sysmon

# 2. Cek driver & file ProgModel_*.bin apa yang benar-benar dimuat mtlk.ko!
dmesg | grep -iE 'mtlk|progmodel|eeprom|upper|gpio|wlan|oom|error|fail'

# 3. Cek modul kernel, GPIO, dan tombol Reset (GPIO 3)
lsmod
cat /proc/str9100/gpio
ps | grep -E 'mtlk_pbc_reboot|webs|dropbear|wsccmd|wpa|drvhlpr'

# 4. Uji tombol Reset fisik (tahan 4 detik saat Linux menyala, pantau log dmesg)
# Harus muncul: "trigger RESET_DFT_GPIO" lalu reboot ke 192.168.1.1!

# 5. Uji P0-12: Mode AP dengan WPA2-PSK (AES) & WPS
# Pastikan client HP/laptop bisa connect ke SSID WAP610N dengan WPA2-PSK tanpa hostapd,
# dan cek hasil:
iwconfig wlan0
cat /tmp/wlan0.conf | grep -iE 'network_type|ESSID|Security|WPS'
```
