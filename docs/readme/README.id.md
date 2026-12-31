<p align="center">
  <img src="../../app/res/deskport.svg" alt="DeskPort" width="128" height="128">
</p>

<h1 align="center">DeskPort</h1>

<p align="center">
  <a href="../../README.md">English</a> ·
  <a href="README.zh-CN.md">简体中文</a> ·
  <a href="README.zh-TW.md">繁體中文</a> ·
  <a href="README.ja.md">日本語</a> ·
  <a href="README.ko.md">한국어</a> ·
  <a href="README.de.md">Deutsch</a> ·
  <a href="README.es.md">Español</a> ·
  <a href="README.fr.md">Français</a><br>
  <a href="README.pt-BR.md">Português (Brasil)</a> ·
  <a href="README.ru.md">Русский</a> ·
  <a href="README.it.md">Italiano</a> ·
  <a href="README.nl.md">Nederlands</a> ·
  <a href="README.pl.md">Polski</a> ·
  <a href="README.tr.md">Türkçe</a> ·
  <a href="README.uk.md">Українська</a><br>
  <a href="README.ar.md">العربية</a> ·
  <a href="README.hi.md">हिन्दी</a> ·
  <b>Bahasa Indonesia</b> ·
  <a href="README.ms.md">Bahasa Melayu</a> ·
  <a href="README.th.md">ไทย</a> ·
  <a href="README.vi.md">Tiếng Việt</a> ·
  <a href="README.bo.md">བོད་ཡིག</a>
</p>

> **[2.9.8 stabil](https://github.com/keithxc/deskport/releases/tag/v2.9.8)** · [2.9.8](../releases/RELEASE_2.9.8.md)
>
> Pasangkan klien DeskPort dengan host DeskPort. Pengikatan perangkat DeskPort tidak kompatibel dengan Sunshine asli di sisi host maupun Moonlight asli di sisi klien. Paket host lengkap menyertakan host Sunshine yang telah disesuaikan untuk DeskPort.

<p align="center">
  Ruang kerja desktop jarak jauh independen dengan klien dan host sendiri.<br>
  Biarkan desktop jarak jauh siap di latar belakang, bawa ke ruang kerja saat ini dengan satu
  tindakan, lalu sembunyikan tanpa menyambung ulang.
</p>

<p align="center">
  <a href="https://github.com/keithxc/deskport/releases/tag/v2.9.8"><img alt="Desktop release" src="https://img.shields.io/badge/desktop-2.9.8-71e0c3"></a>
  <a href="https://apps.apple.com/us/app/deskport/id6812389978"><img alt="App Store" src="https://img.shields.io/badge/App%20Store-iPhone%20%26%20iPad%20%C2%B7%20%244.99-0a84ff?logo=apple&logoColor=white"></a>
  <a href="https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk"><img alt="Android 2.9.8 APK" src="https://img.shields.io/badge/Android-2.9.8%20APK-206d3a?logo=android&amp;logoColor=white"></a> <del>$4.99</del>
  <a href="../../LICENSE"><img alt="License" src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue"></a>
</p>

<!-- deskport-seo-links-start -->
<p align="center">
  <strong>Situs web & panduan:</strong>
  <a href="https://keithxc.github.io/deskport/id/">Situs resmi</a> ·
  <a href="https://keithxc.github.io/deskport/id/vs-moonlight-sunshine.html">vs Moonlight + Sunshine / Apollo / Parsec / RustDesk</a> ·
  <a href="https://keithxc.github.io/deskport/id/virtual-display.html">Panduan layar virtual (macOS 5K / Linux Wayland / Windows)</a> ·
  <a href="https://keithxc.github.io/deskport/id/terminal-browser.html">Terminal TUI tanpa instalasi & akses browser</a>
</p>
<!-- deskport-seo-links-end -->

---

## Fitur utama

- **Satu aplikasi desktop untuk melihat dan berbagi.** Sunshine bawaan, persetujuan perangkat, kredensial
  dan pengaturan mandiri; paket host macOS, Windows, dan Linux tidak memerlukan instalasi Sunshine terpisah
  (kecuali Flatpak yang hanya untuk melihat).
- **Ruang kerja yang mengikuti klien Anda.** Ukuran adaptif pada host macOS dan KDE yang kompatibel, HiDPI,
  tata letak seluler potret/lanskap, dan penyesuaian ukuran per perangkat.
  Perubahan ukuran menyambung ulang video sesaat; ini bukan pergantian encoder yang mulus.
- **Pilih kebijakan layar host.** Layar utama virtual dengan layar lain dicerminkan, layar utama virtual
  dengan layar lain dimatikan, atau ruang kerja diperluas pada host yang mendukung. DeskPort memulihkan tata
  letak tersimpan saat sesi berakhir.
- **Berpindah antar perangkat yang diizinkan.** Konfirmasi sebelum mengambil alih sesi aktif; klien yang
  tergeser menerima penjelasan pengambilalihan yang diautentikasi.
- **Pekerjaan desktop tetap terjangkau.** Sembunyikan dan panggil kembali penampil yang tersambung, lepaskan
  input jarak jauh saat disembunyikan, dan putuskan tampilan terpisah dari berbagi lokal.
- **Pengaturan disimpan per komputer.** Gambar, audio, input, penyesuaian desktop, dan pengeditan alamat
  tetap melekat pada perangkat; kartu, sematan, tema, dan antarmuka yang dilokalkan.
- **Bagikan papan klip desktop sesuai permintaan.** Teks diperbarui seketika; gambar dan file yang didukung
  diambil saat diminta di antara rekan desktop terikat yang ikut serta.
  Lihat [cakupan dan batasan papan klip](../CLIPBOARD.md).
- **Kontrol seluler native.** iPhone/iPad dan klien Android menyediakan input
  sentuh/trackpad, kontrol keyboard, dan masuk langsung ke desktop jarak jauh.
- **Mulai saat login dan pemulihan macOS opsional.** Memerlukan login grafis aktif dan persetujuan sistem;
  fitur ini tidak membuka FileVault atau login atas nama Anda.

## Pratinjau antarmuka

Tangkapan layar antarmuka saat ini dengan perangkat demo sintetis. Klik panel untuk gambar ukuran penuh;
pratinjau ini tidak menandakan ketersediaan di toko atau rilis.

| Perangkat dan grup | Pengaturan layar per perangkat | Panduan bawaan |
| --- | --- | --- |
| [![Perangkat dan grup](../media/devices.png)](../media/devices.png) | [![Pengaturan layar per perangkat](../media/device-settings.png)](../media/device-settings.png) | [![Panduan bawaan](../media/manual.png)](../media/manual.png) |

## Platform yang didukung

Paket macOS 2.9.0 yang tepat telah lulus pemeriksaan Developer ID, notarisasi Apple, dan Gatekeeper setelah ekstraksi ZIP. Di Windows, peningkatan Setup, startup, layanan/serverinfo, dan pemindaian Defender telah diperiksa. Pemeriksaan Linux mencakup paket, VM, kontainer, dan startup. Ini bukan validasi menyeluruh atas streaming pada perangkat keras fisik, input, transisi tampilan, HDR, atau papan klip.

[VERIFICATION.txt](https://github.com/keithxc/deskport/releases/download/v2.9.0/VERIFICATION.txt) · [VERIFICATION-linux.txt](https://github.com/keithxc/deskport/releases/download/v2.9.0/VERIFICATION-linux.txt) · [PC_SUPPORT_MATRIX](../PC_SUPPORT_MATRIX.md)

| Platform | Peran | Status rilis | Unduh |
| --- | --- | --- | --- |
| macOS Apple Silicon, macOS 26+ | Penampil + host + layar virtual native | **2.9.8 stabil**; memerlukan tanda tangan Developer ID dan notarisasi Apple | [DMG](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-macos-arm64.dmg) · Homebrew: `brew install --cask keithxc/tap/deskport` |
| Linux x86_64 | Penampil + host; ruang kerja adaptif pada host KWin, Mutter, dan Hyprland yang mendukung | **2.9.8 stabil**: DEB, RPM, Arch, AppImage, arsip portabel, dan Nix | [Rilis](https://github.com/keithxc/deskport/releases/tag/v2.9.8) · [panduan instalasi](../LINUX_PACKAGES.md) |
| Linux x86_64 Flatpak | Hanya penampil | **2.9.8 stabil**, Freedesktop Platform 25.08 | [Rilis](https://github.com/keithxc/deskport/releases/tag/v2.9.8) |
| iPhone / iPad, iOS/iPadOS 15+ | Hanya klien | App Store; build lebih baru diuji terpisah di TestFlight | [App Store](https://apps.apple.com/us/app/deskport/id6812389978) |
| Android 8.0+ | Hanya klien | **2.9.8 (76)** · Pengujian tertutup Google Play masih berlangsung | [Unduh APK](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk) |
| Windows x64 | Penampil + host + layar virtual | **2.9.8 stabil**; Setup menyertakan host, ZIP portabel hanya untuk penampil; aplikasi dan pemasang tidak ditandatangani | [Installer](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-windows-x64-setup-full.exe) · [ZIP](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-windows-x64-portable-full.zip) |
| Linux ARM64 / Intel Mac | Belum memenuhi syarat | Tidak ada paket rilis terverifikasi | — |

> **Pemberitahuan antivirus Windows:** perangkat lunak antivirus mungkin keliru menandai komponen pembantu Windows DeskPort.
> Kami belum mengalaminya dalam pengujian sendiri. Biarkan Defender aktif; jika muncul peringatan,
> lihat laporan verifikasi rilis dan [riwayat sampel](../WINDOWS_DEVELOPMENT.md#windows-antivirus-notice).

Paket Linux native memerlukan glibc 2.39+: Ubuntu 24.04+/Debian 13+, Fedora 44, Arch terbaru. AppImage
menyertakan runtime privat untuk desktop dengan glibc lebih lama; kemampuan host tetap bergantung pada driver
perangkat keras dan dukungan compositor. Hosting layar virtual di KDE memerlukan entri izin compositor. Paket
native/Nix menyediakan entri tetap; AppImage dan build portabel mendaftarkan jalur pembantu layar saat ini secara
otomatis ketika berbagi dimulai. Input host tetap memerlukan izin perangkat. Aplikasi seluler tidak menjadi host
desktop.
Definisi kode sumber atau kompilasi yang berhasil saja tidak menjadikan sebuah platform didukung.

## Instalasi

**macOS:** Pasang via Homebrew Cask (`brew install --cask keithxc/tap/deskport`, termasuk CLI `deskport`) atau buka [DMG](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-macos-arm64.dmg),
seret DeskPort ke Applications lalu buka. Berikan izin Perekaman Layar dan Aksesibilitas untuk fitur host.
Nix dan Homebrew tidak diperlukan.

**Linux:** pilih [paket 2.9.8](https://github.com/keithxc/deskport/releases/tag/v2.9.8)
untuk sistem Anda dan ikuti [langkah per distribusi di bawah](#instalasi-linux-per-distribusi),
termasuk [persyaratan input host](../LINUX_PACKAGES.md#first-connection-and-hosting).
Dengan Nix: `nix run --refresh github:keithxc/deskport/v2.9.8`.
Flatpak hanya untuk melihat. Rilis menyertakan [checksum SHA-256](https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt) dan [laporan verifikasi](https://github.com/keithxc/deskport/releases/download/v2.9.8/VERIFICATION.txt).

**Android 2.9.8 (76)** · ~~$4.99~~ · Selama pengujian tertutup Google Play berlangsung, [APK](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk) tersedia sementara di GitHub. Kode sumber klien seluler bersifat tertutup. Di sini hanya tersedia berkas instalasi.

Build 63 menggunakan kunci penandatanganan yang sama dengan Google Play. Pembaruan ke versi Play yang lebih baru akan mempertahankan pasangan komputer dan pengaturan. Jika Anda memasang build 62 dari GitHub, hapus instalasinya sebelum memasang build 63. Pengaturan lokal akan terhapus dan komputer perlu dipasangkan kembali.

**iPhone / iPad:** pasang [DeskPort dari App Store](https://apps.apple.com/us/app/deskport/id6812389978).
Aplikasi seluler adalah pembelian berbayar sekali; lihat toko Anda untuk harga lokal terkini. Rilis desktop
tetap gratis dan sumber terbuka. Pembelian mendukung penandatanganan, perangkat uji, dan pengembangan berkelanjutan.

Mulai Berbagi di host DeskPort, pilih di klien DeskPort, lalu setujui perangkat di host. Gunakan LAN atau VPN sendiri seperti Tailscale; DeskPort tidak menyediakan layanan akun, desktop yang dihosting, relai, atau terowongan jaringan. Alamat manual baru memakai port `48989`; jika berbeda, masukkan port pada halaman Berbagi host.

Riwayat: perubahan dan batas verifikasi [0.7.3](../releases/RELEASE_0.7.3.md) serta penggantian paket [0.7.4](../releases/RELEASE_0.7.4.md) tetap tercatat dalam catatan aslinya; bukan hasil validasi 2.9.8.

<details>
<summary>0.7.3 / 0.7.2</summary>

**0.7.3 stabil:** pembaruan desktop ini menghadirkan katalog UI bersama dalam 22 bahasa beserta terjemahan
desktop lama tambahan, pergantian bahasa di browser, berbagi di sesi Windows yang sudah masuk tanpa UAC
berulang, penskalaan sistem layar virtual, perbaikan runtime Linux, ruang kerja Hyprland/X11 yang terlindungi,
cadangan papan klip Wayland, IME lokal opsional, dan kartu perangkat persegi. Lihat
[catatan rilis 0.7.3](../releases/RELEASE_0.7.3.md) untuk cakupan tepat dan pemeriksaan yang tersisa. Pemeriksaan
paket yang tepat mencakup kepercayaan distribusi macOS, muatan Windows, CLI native dan pemindaian antivirus
terlindungi, serta skenario runtime/paket Linux. Hasil native dan integrasi sebelumnya mempertahankan identitas
sumber aslinya.

**0.7.2 stabil (verifikasi historis):** [rilis desktop](https://github.com/keithxc/deskport/releases/tag/v0.7.2)
menggabungkan peningkatan pengubahan ukuran, streaming jarak jauh, penghemat data, dan runtime Linux.
21 aset di dalamnya mencakup paket, sumber terkait, materi penautan ulang, dan catatan verifikasi.
Lihat [catatan rilis 0.7.2](../releases/RELEASE_0.7.2.md). AppImage final lulus pemeriksaan di VM Bazzite KDE
Wayland baru dengan startup FUSE normal, runtime penampil/pembantu/pemulihan yang cocok, dan pembersihan
terverifikasi; penerimaan GPU fisik dan streaming nyata tetap terpisah.

Windows Setup lulus peningkatan dari 0.7.1 dengan pemeriksaan pelestarian konfigurasi dan pemasangan.
Pemeriksaan GUI lokal tanpa jaringan mencakup peluncuran dari pintasan, Pengaturan/Tentang, tutup ke baki,
panggil kembali, dan Keluar. Penghapusan instalasi dan penerimaan streaming/input nyata yang direncanakan
belum diuji. Perlombaan fokus pada otomatisasi menyebabkan koneksi tak disengaja ke host yang sudah dipasangkan;
pemeriksaan berikutnya mengonfirmasi nol sesi aktif, tidak ada lease yang dipesan, dan tata letak layar asli
dipulihkan. Insiden ini bukan penerimaan streaming, dan diagnostik tidak dapat memastikan bahwa tidak ada input
jarak jauh yang terkirim. Lihat catatan rilis untuk cakupan tepatnya.

</details>

**Kandidat sebelumnya:** [0.7.2-rc.1](https://github.com/keithxc/deskport/releases/tag/v0.7.2-rc.1)
menghadirkan penyambungan ulang yang lebih cepat saat mengubah ukuran, transisi buram, dan seret yang lebih
mulus di macOS; [0.7.2-rc.2](https://github.com/keithxc/deskport/releases/tag/v0.7.2-rc.2)
menambahkan perbaikan AppImage untuk Bazzite. [Catatan rc.1](../releases/RELEASE_0.7.2-rc.1.md)
dan [catatan rc.2](../releases/RELEASE_0.7.2-rc.2.md) mempertahankan cakupan validasi sebelumnya.

**Akses browser:** host desktop menyajikan desktop jarak jauh HTTPS dengan kode masuk 30 detik, pemasangan
browser opsional selama tujuh hari, ukuran adaptif, dan layar penuh. Lihat [catatan rilis 0.7.1](../releases/RELEASE_0.7.1.md)
dan [panduan browser](../BROWSER_ACCESS.md). AppImage menyertakan runtime glibc privat; paket native tetap
memerlukan glibc 2.39.

### Instalasi Linux per distribusi

Petunjuk ini ditujukan untuk sistem desktop **x86_64** dan unduhan rilis **2.9.8**. Paket native memerlukan
glibc 2.39 atau lebih baru. Ini adalah unduhan upstream, bukan paket dari repositori distribusi DeskPort;
pasang rilis berikutnya dengan mengunduh dan memverifikasi paket baru lagi.

AppImage 0.7.3 mempertahankan perbaikan runtime portabel, pemulihan layar, penghentian proses, izin, dan
mulai saat login untuk Bazzite/KDE Wayland [issue #5](https://github.com/keithxc/deskport/issues/5),
termasuk backport kecil Qt Wayland 6.4.2. Backport itu khusus AppImage; paket native dan Flatpak
mempertahankan runtime Qt dasar. AppImage final **0.7.3** lulus startup FUSE normal dan pemeriksaan
pembantu/runtime di VM Bazzite KDE Wayland baru dengan SELinux Enforcing dan grafis perangkat lunak. Ini tidak
memverifikasi GPU fisik atau streaming nyata; lihat [cakupan verifikasi 0.7.3](../releases/RELEASE_0.7.3.md#validation-boundary).

Hasil instalasi, peningkatan, rollback, penghapusan, dan pelestarian konfigurasi pada VM lengkap dicatat
dalam [matriks siklus hidup desktop](../LINUX_DESKTOP_ACCEPTANCE.md). Uji asap GUI AppImage tidak
memverifikasi operasi paket native. Instalasi paket dan peluncuran GUI saja tidak memverifikasi tangkapan
langsung, dekode video perangkat keras, input jarak jauh, kualitas visual, atau latensi.

VM Ubuntu 26.04 GNOME yang disimpan mereproduksi crash saat startup pada pustaka VA-API Wayland privat yang
lebih lama di DEB 0.7.2 yang diterbitkan. DEB 0.7.3 final memakai libva 2.23.0 yang dipatok di kedua pohon
runtime privat dan mengisolasi utilitas sistem dari penimpaan pustaka host. Paket ini lulus pemeriksaan
GUI/API dan peningkatan pada overlay baru VM tersebut. Konfigurasi sintetis tetap utuh selama rollback dan
penghapusan; crash versi lama direproduksi sebelum peningkatan dan setelah rollback. Aset rilis yang ada
mempertahankan hash aslinya. Startup tangkapan GNOME dan pembuatan output virtual berulang tetap menjadi celah
penerimaan terpisah. KWin 6.3 di Debian 13 juga masih di bawah minimum 6.6 untuk pembantu layar host.

| Distribusi / desktop | Jalur unduhan |
| --- | --- |
| Ubuntu 26.04 GNOME | DEB atau AppImage 2.9.8 |
| Debian 13 KDE | DEB, dipasang dengan APT |
| Fedora 44 KDE | RPM, dipasang dengan DNF |
| Arch Linux KDE | Paket Arch lokal, dipasang dengan `pacman -U` |
| Bazzite KDE | AppImage 2.9.8 |
| Omarchy / Hyprland | Paket Arch lokal, dipasang dengan `pacman -U` |

Buka terminal di sesi desktop biasa Anda. Setiap rangkaian perintah memeriksa nama file unduhan yang tepat
terhadap `SHA256SUMS.txt` rilis tersebut sebelum memasang; checksum harus melaporkan file itu sebagai `OK`.
Entri yang tidak ada atau tidak cocok menghentikan rangkaian.
Jalankan DeskPort sebagai pengguna biasa setelah instalasi.
Sebelum peningkatan, hentikan berbagi dan tutup sepenuhnya instance DeskPort lama dengan tindakan **Keluar**,
misalnya dari menu baki. Menutup jendela mungkin hanya menyembunyikannya. Setelah itu jalankan versi yang baru
dipasang agar biner baru yang berjalan.

<details>
<summary><strong>Ubuntu 26.04 GNOME</strong> — unduh, pasang, perbarui, dan hapus</summary>

Unduh [deskport_2.9.8_amd64.deb](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport_2.9.8_amd64.deb),
lalu buka terminal di direktori yang berisi file itu:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport_2.9.8_amd64.deb" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo apt update &&
sudo apt install --reinstall ./deskport_2.9.8_amd64.deb &&
deskport
```

APT memasang dependensi dari repositori Ubuntu yang dikonfigurasi. Awalan `./` memilih file yang diunduh.
Untuk peluncuran berikutnya, buka DeskPort dari menu aplikasi. Untuk peningkatan, unduh DEB kompatibel
berikutnya, verifikasi checksum-nya, dan ulangi `sudo apt install ./NEW_FILENAME.deb` dengan nama file
sebenarnya. Hapus paket dengan `sudo apt remove deskport`.

Ubuntu 24.04 juga memenuhi minimum glibc paket native. Ubuntu 22.04 memerlukan AppImage, Flatpak khusus
penampil, atau build Nix/sumber yang didukung terpisah. Hosting di GNOME bergantung pada kemampuan
Mutter/tangkapan yang terpasang; lihat [persyaratan layar adaptif](../LINUX_ADAPTIVE_DISPLAY.md).

</details>

<details>
<summary><strong>Debian 13 KDE</strong> — unduh, pasang, perbarui, dan hapus</summary>

Unduh [deskport_2.9.8_amd64.deb](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport_2.9.8_amd64.deb),
lalu buka terminal di direktori unduhan:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport_2.9.8_amd64.deb" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo apt update &&
sudo apt install --reinstall ./deskport_2.9.8_amd64.deb &&
deskport
```

APT menyelesaikan dependensi paket. Buka DeskPort dari menu aplikasi pada peluncuran berikutnya. Tingkatkan
dengan mengunduh dan memverifikasi DEB kompatibel berikutnya, lalu memasangnya dengan
`sudo apt install ./NEW_FILENAME.deb`. Hapus dengan `sudo apt remove deskport`. Debian 12 tidak memenuhi minimum
glibc paket native; gunakan AppImage, Flatpak khusus penampil, atau build Nix/sumber yang didukung.

Untuk hosting di KDE, periksa [persyaratan compositor dan input](../LINUX_PACKAGES.md#first-connection-and-hosting)
sebelum mulai berbagi.

</details>

<details>
<summary><strong>Fedora 44 KDE</strong> — unduh, pasang, perbarui, dan hapus</summary>

Unduh [deskport-2.9.8.x86_64.rpm](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport-2.9.8.x86_64.rpm),
lalu buka terminal di direktori unduhan:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport-2.9.8.x86_64.rpm" { print }' SHA256SUMS.txt | sha256sum --check - &&
if [ "$(rpm -q --queryformat '%{VERSION}' deskport 2>/dev/null)" = 2.9.8 ]; then
  sudo dnf reinstall ./deskport-2.9.8.x86_64.rpm
else
  sudo dnf install ./deskport-2.9.8.x86_64.rpm
fi &&
deskport
```

DNF menyelesaikan dependensi dari repositori Fedora yang aktif. Buka DeskPort dari menu aplikasi pada
peluncuran berikutnya. Tingkatkan dengan mengunduh dan memverifikasi RPM kompatibel berikutnya, lalu memasangnya
dengan `sudo dnf install ./NEW_FILENAME.rpm`. Hapus dengan `sudo dnf remove deskport`. Jalur ini untuk Fedora
biasa; gunakan petunjuk AppImage untuk Bazzite.
Untuk hosting di KDE, periksa juga [persyaratan compositor dan input](../LINUX_PACKAGES.md#first-connection-and-hosting).

</details>

<details>
<summary><strong>Arch Linux KDE</strong> — unduh, pasang, perbarui, dan hapus</summary>

Lakukan pembaruan penuh sistem Arch seperti biasa, lalu unduh
[deskport-2.9.8-x86_64.pkg.tar.zst](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport-2.9.8-x86_64.pkg.tar.zst).
Buka terminal di direktori unduhan:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport-2.9.8-x86_64.pkg.tar.zst" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo pacman -U ./deskport-2.9.8-x86_64.pkg.tar.zst &&
deskport
```

`pacman -U` memasang paket lokal dan menyelesaikan dependensi dari repositori yang dikonfigurasi. Buka DeskPort
dari menu aplikasi pada peluncuran berikutnya. Pasang paket yang diunduh kemudian dengan
`sudo pacman -U ./NEW_FILENAME.pkg.tar.zst` setelah memverifikasi checksum-nya. Hapus dengan
`sudo pacman -R deskport`. Unduhan ini tidak menambahkan DeskPort ke repositori resmi atau AUR.
Untuk hosting di KDE, periksa juga [persyaratan compositor dan input](../LINUX_PACKAGES.md#first-connection-and-hosting).

</details>

<details>
<summary><strong>Bazzite KDE</strong> — AppImage, startup, dan penghapusan</summary>

Unduh
[DeskPort-2.9.8-x86_64.AppImage](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-x86_64.AppImage).
Hentikan berbagi dan gunakan **Keluar** untuk menutup sepenuhnya instance DeskPort yang lebih lama; menutup
jendela mungkin membuatnya tetap berjalan. Simpan AppImage baru di lokasi permanen sebelum mengaktifkan mulai
saat login:

```sh
mkdir -p "$HOME/Applications/DeskPort" &&
cd "$HOME/Applications/DeskPort" &&
curl --fail --location --output DeskPort-2.9.8-x86_64.AppImage https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-x86_64.AppImage &&
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "DeskPort-2.9.8-x86_64.AppImage" { print }' SHA256SUMS.txt | sha256sum --check - &&
chmod +x DeskPort-2.9.8-x86_64.AppImage &&
./DeskPort-2.9.8-x86_64.AppImage
```

Jalankan seperti biasa; pustaka bawaan tidak perlu dihapus atau dipindahkan. Jika mulai saat login merujuk ke
AppImage lama, buka file baru di jalur akhirnya dan segarkan mulai saat login. Untuk memakai AppImage di
distribusi x86_64 lain yang tercantum, ikuti langkah ini alih-alih memasang paket native-nya.

[Panduan AppImage](https://docs.bazzite.gg/Installing_and_Managing_Software/AppImage/) Bazzite menjelaskan
Gear Lever untuk integrasi menu aplikasi. Jika alat integrasi memindahkan file, segarkan startup DeskPort dari
lokasi akhirnya setelah itu. Peningkatan memerlukan pengunduhan dan verifikasi AppImage baru. Untuk menghapus,
nonaktifkan mulai saat login DeskPort, keluar dari DeskPort, hapus file, dan hapus entri menu melalui alat
integrasi yang membuatnya. Jalankan AppImage di host Bazzite untuk berbagi desktop; instalasi Distrobox tidak
membentuk integrasi dengan desktop host. Flatpak di bawah hanya untuk melihat.

</details>

<details>
<summary><strong>Omarchy / Hyprland</strong> — paket Arch lokal dan persyaratan hosting</summary>

Lakukan pembaruan sistem Omarchy seperti biasa, lalu unduh
[deskport-2.9.8-x86_64.pkg.tar.zst](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport-2.9.8-x86_64.pkg.tar.zst).
Buka terminal di direktori unduhan:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport-2.9.8-x86_64.pkg.tar.zst" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo pacman -U ./deskport-2.9.8-x86_64.pkg.tar.zst &&
deskport
```

Gunakan peluncur aplikasi untuk peluncuran berikutnya. Tingkatkan dengan mengunduh dan memverifikasi paket Arch
lokal berikutnya, lalu memasangnya dengan `sudo pacman -U ./NEW_FILENAME.pkg.tar.zst`. Hapus dengan
`sudo pacman -R deskport`. Menu paket repositori/AUR Omarchy tidak menjadikan unduhan GitHub ini paket repositori.

Hosting Hyprland menggunakan output headless khusus. Kode sumber 0.7.3 mendukung kebijakan cermin, matikan yang
lain, dan perluasan ketika identitas monitor dan status runtime dapat dipulihkan dengan aman; lihat
[lease layar Hyprland](../HYPRLAND_DISPLAY.md). Ikuti [panduan host Omarchy/Hyprland](../CLI.md#omarchy-and-hyprland)
untuk persyaratan compositor aktif, izin tangkapan, dan layanan SSH. Periksa versi Hyprland yang terpasang sebelum
menerapkan sintaks izin. Instalasi paket saja tidak mengonfigurasi login desktop tanpa pengawasan atau
memverifikasi stream yang berfungsi.

</details>

<details>
<summary><strong>Alternatif Flatpak</strong> — hanya melihat, pada sistem dengan Flatpak terkonfigurasi</summary>

Unduh [DeskPort-2.9.8-client-x86_64.flatpak](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-client-x86_64.flatpak),
lalu buka terminal di direktori unduhan:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "DeskPort-2.9.8-client-x86_64.flatpak" { print }' SHA256SUMS.txt | sha256sum --check - &&
flatpak install --user --reinstall ./DeskPort-2.9.8-client-x86_64.flatpak &&
flatpak run io.github.keithxc.DeskPort
```

Bundel lokal mungkin mengunduh runtime Freedesktop Platform 25.08. Bundel ini hanya untuk melihat, tanpa
hosting DeskPort atau integrasi layanan login desktop. Pasang bundel yang diunduh kemudian dengan
`flatpak install --user --or-update ./NEW_FILENAME.flatpak` setelah memverifikasi checksum-nya. Hapus dengan
`flatpak uninstall --user io.github.keithxc.DeskPort`. Ini adalah bundel rilis GitHub; instalasi tidak memerlukan
listing DeskPort di Flathub.

</details>

Untuk hosting, gunakan sesi grafis biasa yang sudah login dan konfigurasikan
[prasyarat tangkapan dan input](../LINUX_PACKAGES.md#first-connection-and-hosting). Uji berbagi dengan klien
di LAN atau VPN yang dituju sebelum mengaktifkan mulai saat login opsional. Instalasi paket tidak mengonfigurasi
keterjangkauan jaringan atau memberi akses input host. Hentikan berbagi dan keluar dari DeskPort sebelum menghapus
paket; nonaktifkan mulai saat login jika pernah diaktifkan. Penghapusan paket mempertahankan pengaturan DeskPort
di direktori home Anda.

### Ketersediaan repositori Linux

| Kanal | Status | Instalasi |
| --- | --- | --- |
| Paket rilis GitHub | 2.9.8 stabil | Unduh paket untuk distribusi Anda di atas |
| Nix flake upstream | 2.9.8 stabil | `nix run --refresh github:keithxc/deskport/v2.9.8` |
| AUR `deskport-bin` | Resep diuji; penerbitan terhambat jeda pendaftaran akun baru | [Bangun resep secara lokal](../LINUX_PACKAGES.md#arch-linux-and-aur) |
| Nixpkgs `deskport` | [PR #572043](https://github.com/NixOS/nixpkgs/pull/572043) diajukan untuk ditinjau; belum digabung | Gunakan flake upstream hingga disertakan |
| Repositori resmi Arch / Flathub | Tidak tercantum | Gunakan unduhan rilis; Flatpak hanya penampil |

Paket Arch yang dapat diunduh dipasang dengan `pacman -U`; paket ini tidak membuat `pacman -S deskport` tersedia.
Demikian pula, flake upstream tidak membuat `pkgs.deskport` tersedia di Nixpkgs. Input host, izin tangkapan, dan
pengaturan firewall terpisah dari pemasangan aplikasi; lihat [panduan instalasi Linux](../LINUX_PACKAGES.md#nixos-and-nix).

## Perbandingan dengan produk serupa

Ini adalah perbandingan alur kerja dan platform yang diperiksa berdasarkan dokumentasi resmi tertaut pada **2026-12-31**, bukan tolok ukur latensi atau kualitas gambar. Fitur dan batas dapat berubah.

| Aspek | DeskPort | Moonlight + Sunshine | Apollo (fork Sunshine) | Parsec | RustDesk |
| --- | --- | --- | --- | --- | --- |
| Alur kerja utama | Ruang kerja jarak jauh persisten, sembunyikan/panggil satu tombol, ukuran adaptif, alih perangkat aman | Streaming game/desktop latensi rendah via aplikasi klien dan host terpisah | Streaming Windows dengan layar virtual per klien (klien Moonlight/Artemis) | Remote desktop interaktif dan kolaborasi tim | Kendali jarak jauh umum dan dukungan TI |
| Host desktop | macOS Apple Silicon, Linux x86_64, Windows x64 & ARM64 (satu aplikasi; Flatpak hanya viewer) | Windows, macOS, Linux, dan FreeBSD sesuai batas OS | Khusus Windows (host) | Windows dan macOS; Linux tidak bisa jadi host | Windows, macOS, dan Linux |
| Layar virtual & skala | Bawaan di macOS (5K Quartz), Linux Wayland (KWin/Mutter/Hyprland) & Windows VDD; pulihkan tata letak | Perlu driver pihak ketiga, skrip, atau dummy plug tergantung OS | Driver layar virtual Windows bawaan per klien | Layar virtual Windows/macOS (multi-monitor di paket berbayar) | Opsi layar fisik/privasi dasar tanpa alur layar virtual terpadu |
| Browser / terminal tanpa instalasi | Browser HTTPS WebRTC bawaan (:48992) + Terminal TUI (Kitty/Sixel/24-bit via connect.sh / connect.ps1) | Perlu memasang aplikasi Moonlight | Perlu klien Moonlight atau Artemis | Klien web Chromium yang didukung (perlu akun) | Klien web opsional self-hosted atau Pro |
| Klien mobile | iPhone/iPad native (App Store) & APK Android dengan sentuh/trackpad + keyboard PC | iOS/iPadOS dan Android (Moonlight) | Android (Artemis) & klien Moonlight | Android saja; tidak ada klien iOS/iPadOS | iOS/iPadOS dan Android (iOS hanya viewer) |
| Setup & pemasangan | Satu instalasi desktop (viewer + host); persetujuan perangkat lokal & konfirmasi ambil alih | Pasang Sunshine terpisah lalu pasangkan Moonlight lewat PIN | Pasang Apollo di Windows lalu pasangkan Artemis/Moonlight | Akun cloud Parsec dan aplikasi | Server ID/relay publik atau server hbbs/hbbr sendiri |
| Jaringan & privasi | LAN langsung atau VPN sendiri (Tailscale/WireGuard); tanpa akun cloud atau relay | Streaming self-hosted; gunakan LAN/VPN sendiri | Streaming self-hosted; gunakan LAN/VPN sendiri | Akun Parsec dan infrastruktur sinyal cloud | Relay publik atau server OSS/Pro sendiri |
| Sumber & lisensi | Desktop/TUI/Web gratis GPL-3.0 (+ No Claude pada kode asli); aplikasi mobile berbayar terpisah | Klien dan host open-source | Host open-source (GPL-3.0) | Aplikasi berpemilik dan layanan komersial | Klien & server OSS terbuka; paket Pro komersial |

<!-- deskport-seo-cmp-link -->
Perbandingan lengkap & FAQ di situs web: [DeskPort vs Moonlight + Sunshine, Apollo, Parsec & RustDesk](https://keithxc.github.io/deskport/id/vs-moonlight-sunshine.html).

Sumber: [Moonlight](https://moonlight-stream.org/),
[instalasi dan dukungan platform Sunshine](https://docs.lizardbyte.dev/projects/sunshine/latest/md_docs_2getting__started.html), [Apollo](https://github.com/ClassicOldSong/Apollo),
[klien RustDesk](https://rustdesk.com/docs/en/client/),
[self-hosting RustDesk](https://rustdesk.com/docs/en/self-host/),
[kompatibilitas platform Parsec](https://support.parsec.app/hc/en-us/articles/32381568346644-Hardware-and-Software-Compatibility),
[penyiapan Parsec di Linux](https://support.parsec.app/hc/en-us/articles/32381552552340-Install-Parsec-App-on-Linux).
Batasan platform DeskPort saat ini tercantum di atas; tabel ini tidak menyiratkan kesetaraan fitur di setiap OS
atau keunggulan kinerja yang terukur.

Lihat [catatan rilis 2.9.8](../releases/RELEASE_2.9.8.md), [arsitektur](../ARCHITECTURE.md), dan [peta jalan](../ROADMAP.md).

## Membangun dan menjalankan di Linux

Dengan Nix dan flakes diaktifkan:

```sh
git clone https://github.com/keithxc/deskport.git
cd deskport
nix build
./result/bin/deskport
```

Dependensi sumber pihak ketiga untuk penampil disertakan dalam repositori; inti bersama dan input build Nix tetap
menjadi dependensi eksternal yang dipatok. Build native harus menginisialisasi `shared/deskport-core`. Lihat
[docs/VENDORED.md](../VENDORED.md). Untuk penyiapan SSH, pengelolaan host lokal, prasyarat VPS, dan
Omarchy/Hyprland, lihat [panduan CLI](../CLI.md). `deskport doctor` memeriksa prasyarat hosting;
`deskport status --json` memeriksa instance yang berjalan tanpa membuka jendela. `nix run . -- --help`

Untuk build native yang dapat diedit:

```sh
git submodule update --init shared/deskport-core
nix develop
mkdir -p build
cd build
qmake ../moonlight-qt.pro CONFIG+=disable-prebuilts
make -j4
./app/deskport
```

Nama file proyek upstream tetap tidak diubah agar fork mudah ditinjau.

## Apa bedanya dengan Moonlight?

- Host Sunshine bawaan dengan persetujuan perangkat, pengambilalihan, dan pengaturan per perangkat.
- Sesi tetap tersambung saat penampil disembunyikan; panggil kembali dari baki/bilah menu.
- Akses browser HTTPS yang disajikan host desktop.
- Executable `deskport` terpisah, namespace pengaturan Qt `DeskPort`, dan ID aplikasi Linux
  `io.github.keithxc.DeskPort`.
- Streaming berjendela dan kontrol penunjuk absolut secara bawaan.
- Bisukan saat kehilangan fokus; optimisasi game, mouse gamepad, mode multi-kontroler, input gamepad latar
  belakang, dan kehadiran Discord dinonaktifkan secara bawaan.
- Tidak ada permintaan pembaruan Moonlight upstream untuk aplikasi independen ini.
- Lingkungan Nix terkunci dan alur kerja build Linux.

Antarmuka desktop menyediakan halaman perangkat, berbagi, dan pengaturan, dengan pemilihan bahasa dan izin host
terpisah. Menutup penampil membuat sesinya tetap tersedia dan membuka daftar perangkat. Perangkat aktif menawarkan
Kembali ke desktop; perangkat lain menampilkan detail hingga sesi saat ini diputus. Sematkan perangkat yang sering
dipakai dan pilih daftar ringkas atau kartu. Tampilan mengikuti sistem, dengan opsi paksa terang dan gelap.

## Cakupan platform

Lihat [tabel platform](#platform-yang-didukung) di atas untuk status rilis per platform. Rilis desktop mencakup macOS
Apple Silicon, Linux x86_64, dan Windows x64 sebagai penampil sekaligus host; aplikasi seluler hanya klien.

Dukungan klien dan host terpisah: host Mac tidak memerlukan klien DeskPort untuk Mac. Dekode perangkat keras,
input langsung, kualitas gambar, dan latensi pemanggilan kembali memerlukan pengujian sesi nyata; build yang
berhasil tidak membuktikannya.

## Tonggak berikutnya

Menjaga satu sesi tetap tersambung selama **50 siklus sembunyikan/tampilkan**, menampilkan jendela di ruang
kerja saat ini, dan mengembalikan input lokal secara andal. Mengukur latensi frame baru dan penggunaan sumber
daya latar belakang secara terpisah dari kemunculan jendela.

Lihat [peta jalan](../ROADMAP.md) untuk kriteria penerimaan dan fitur yang ditunda, serta
[catatan upstream](../UPSTREAM.md) untuk asal-usul dan batas pemeliharaan.

## Validasi

```sh
nix build
python3 scripts/deskport-smoke.py ./result
```

Uji asap memakai direktori konfigurasi/cache XDG sementara dan platform Qt offscreen. Uji ini tidak memasangkan
dengan host, tidak memulai stream, dan tidak menyuntikkan input.

## Kontrol desktop sehari-hari

Menutup jendela membuat DeskPort tetap berjalan di baki/bilah menu. Gunakan **Buka DeskPort** untuk memanggilnya
kembali, **Putuskan penampil** untuk mengakhiri koneksi saat ini saja, atau **Keluar dari DeskPort** untuk
menghentikan layanan. Berbagi lokal berlanjut saat penampil ditutup.

Berbagi papan klip teks biasa dan penangkapan pintasan sistem aktif secara bawaan di kedua perangkat terikat.
Perubahan pengaturan berlaku setelah menyambung ulang. Hanya salinan baru yang dibagikan, hingga 1 MiB. Gambar dan
file yang didukung diambil saat diminta di antara rekan desktop kompatibel yang ikut serta; lihat
[batasan](../CLIPBOARD.md). Dalam mode penunjuk desktop, perutean keyboard mengikuti penunjuk di dalam video yang
difokuskan.
**Ctrl+Alt+Shift+Z** melepaskan input;
**Ctrl+Alt+Shift+Q** memutus penampil. Klik di dalam untuk mendapatkan kembali input setelah pelepasan eksplisit.
Pintasan yang dicadangkan OS bergantung pada compositor desktop.

Mulai saat login dan pemulihan memerlukan sesi login grafis aktif. Lihat
[pemeriksaan penerimaan dan batasan](../INPUT_SERVICE_ACCEPTANCE.md) sebelum mengandalkan komputer untuk akses
tanpa pengawasan.

## Lisensi dan atribusi

DeskPort adalah turunan independen dari [Moonlight Qt](https://github.com/moonlight-stream/moonlight-qt), awalnya
berbasis v6.1.0. Ini bukan rilis resmi Moonlight atau Sunshine. Moonlight menyediakan fondasi streaming;
[Sunshine](https://github.com/LizardByte/Sunshine) disertakan dalam paket host macOS, Windows, dan Linux (kecuali
Flatpak khusus penampil) dan disediakan oleh paket Nix Linux. Layanan Sunshine yang dipasang terpisah tetap
independen.

GPL-3.0-or-later; lihat [LICENSE](../../LICENSE), pemberitahuan sumber yang dipertahankan, dan lisensi setiap dependensi
yang disertakan dalam [docs/VENDORED.md](../VENDORED.md). Dokumentasi asli disimpan di
[README.upstream.md](README.upstream.md).

### Diagnostik dan masukan

Log diagnostik aktif secara bawaan. Reproduksi masalahnya, lalu buat ZIP log dan buka draf issue GitHub. Tinjau
ZIP sebelum melampirkannya: issue GitHub bersifat publik, dan DeskPort tidak mengunggah atau mengirim apa pun atas
nama Anda. Lihat [data diagnostik dan batasan](../DIAGNOSTICS.md).
