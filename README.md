
# Harvest Moon: Back to Nature (Bahasa Indonesia) — Android Port

**Ported by ØneShøt port**

Porting mandiri (*standalone*) game PlayStation 1 **Harvest Moon: Back to Nature (Bahasa Indonesia)** ke Android (`arm64-v8a`) tanpa memerlukan aplikasi emulator tambahan maupun pengaturan BIOS manual. Dibangun menggunakan *wrapper* native **C++ / OpenGL ES 3.0 (`NativeActivity`)** di atas core **PCSX-ReARMed (libretro)**.

---

## Unduh APK

Unduh versi terbaru langsung dari halaman **GitHub Releases**:

👉 **[Download HMBTN-Indonesia.apk (Latest Release)](https://github.com/Shereneeeee/hmbtn-android-port/releases/latest)**

### Cara Instalasi di Android
1. Buka tautan **Releases** di atas dan unduh file **`HMBTN-Indonesia.apk`** pada bagian **Assets**.
2. Instal file APK tersebut (izinkan opsi **Instal dari sumber tidak dikenal / Unknown Sources** jika diminta).
3. Saat pertama kali dibuka, tunggu proses penyiapan ISO (`0% - 100%`) selesai otomatis di layar pembuka, lalu game akan langsung berjalan.

---

## Fitur Utama

* **Standalone Tanpa Setup:** Sudah terintegrasi dengan *core* PCSX-ReARMed dan HLE BIOS, sehingga langsung siap dimainkan setelah instalasi.
* **Controller Bertema *Harvest Moon*:** Tombol virtual vektor OpenGL ES 3.0 bernuansa papan kayu oak dan bingkai emas panen.
* **Analog Kiri + D-Pad Presisi:** Dilengkapi stik analog kiri virtual (*floating anchor*) yang mendukung input analog DualShock sekaligus 8 arah D-Pad untuk pergerakan karakter yang mulus, ditambah D-Pad ringkas untuk navigasi menu dan tas.
* **Anti-Restart Saat Minimize:** Siklus layar OpenGL dipisahkan dari *core* emulator—saat menekan tombol Home atau berpindah aplikasi sebentar, game hanya dijeda dan langsung berlanjut di titik terakhir ketika dibuka kembali.
* **Memory Card Otomatis:** Progres penyimpanan (*save game* di buku harian) tersimpan otomatis di penyimpanan internal aplikasi.
* **Render OpenGL ES 3.0 & AAudio:** Tampilan tajam dengan rasio aspek PS1 asli serta audio latensi rendah.

---

## Struktur Proyek

```text
├── .github/workflows/
│   └── build-apk.yml              # Otomatisasi kompilasi NDK, penggabungan ISO, & build APK
├── android_app/
│   ├── iso_parts/                 # Pecahan file ISO (<100 MB) untuk repositori Git
│   └── app/src/main/
│       ├── cpp/
│       │   ├── main.cpp           # Siklus NativeActivity, EGL, & manajemen pause/resume
│       │   ├── hmbtn_game.cpp     # Runtime libretro, input trampoline, & worker ISO
│       │   ├── ps1_touch_overlay.cpp # Renderer controller kayu/emas & analog kiri
│       │   ├── ps1_credit_overlay.cpp # Splash screen & watermark ØneShøt port
│       │   └── retro_core.cpp     # Bridge PCSX-ReARMed & konfigurasi HLE
│       └── java/id/ps1port/hmbtn/
│           └── MainActivity.java  # Inisialisasi direktori Android & pelacak log
├── LICENSE                        # Lisensi MIT untuk kode sumber wrapper & build script
└── README.md
