# Harvest Moon: Back to Nature (Indonesia) — PS1 Port Mapping

## 1. Informasi Disc Image & Ekstraksi
- **Source ISO**: `HMBTN-Indonesia.iso` (213.954.384 byte = 90.967 sektor @ 2352 byte/sektor, Mode 2 XA)
- **Volume ID**: `HARVESTMOON` (Root Directory LBA: `22`)
- **Output Ekstraksi**: `extracted/`
  - File Mode 2 Form 1 diekstrak dengan user data 2048 byte/sektor.
  - File `.XA` diekstrak sebagai sektor mentah 2352 byte/sektor (`RAW_2352_XA_STR`) untuk menjaga header submode & ADPCM XA.

### Peta LBA File Disc
| LBA | Ukuran Asli (Byte) | Sektor | Mode | Path |
|---:|---:|---:|---|---|
| 23 | 69 | 1 | Mode 2 Form 1 (2048B) | `extracted/SYSTEM.CNF` |
| 24 | 323.584 | 158 | Mode 2 Form 1 (2048B) | `extracted/SLUS_011.15` |
| 182 | 133.935.104 | 65.398 | Mode 2 Form 1 (2048B) | `extracted/A_FILE.BIN` |
| 65580 | 132 | 1 | Mode 2 Form 1 (2048B) | `extracted/A_FILE.HDT` |
| 65581 | 0 | 0 | Mode 2 Form 1 (2048B) | `extracted/COPYRIGH.TXT` |
| 65582 | 0 | 0 | Mode 2 Form 1 (2048B) | `extracted/BIBLIOGP.TXT` |
| 65583 | 0 | 0 | Mode 2 Form 1 (2048B) | `extracted/ABSTRACT.TXT` |
| 65585 | 14.794.752 | 7.224 | Raw 2352B XA | `extracted/STR/01.XA` |
| 72809 | 802.816 | 392 | Raw 2352B XA | `extracted/STR/02.XA` |
| 73201 | 622.592 | 304 | Raw 2352B XA | `extracted/STR/03.XA` |
| 73505 | 2.277.376 | 1.112 | Raw 2352B XA | `extracted/STR/04.XA` |
| 74617 | 33.177.600 | 16.200 | Mode 2 Form 1 (2048B) | `extracted/DUMMY.DAT` |

---

## 2. `SYSTEM.CNF` & Executable Utama (`SLUS_011.15`)

### Isi `extracted/SYSTEM.CNF`
```ini
BOOT = cdrom:\SLUS_011.15;1
TCB = 4
EVENT = 10
STACK = 801fff00
```

### Header `PS-X EXE` (`extracted/SLUS_011.15`)
- **Magic**: `PS-X EXE` (`0x00`)
- **Initial `PC`**: `0x80011278` (`0x10`)
- **Initial `GP`**: `0x00000000` (`0x14`)
- **Destination RAM (`t_addr`)**: `0x80010000` (`0x18`)
- **Code/Data Size (`t_size`)**: `0x0004E800` (321.536 byte) (`0x1C`)
- **Initial `SP`**: `0x801FFFF0` (`0x30`)
- **Region Marker**: `Sony Computer Entertainment Inc. for North America area`
- **Referensi Aset di `SLUS_011.15`**:
  - `\A_FILE.HDT;1` (file offset `0x879`, RAM `0x80010079`)
  - `\A_FILE.BIN;1` (file offset `0x889`, RAM `0x80010089`)
  - `\STR\01.XA;1` – `\STR\04.XA;1` (`\STR\01.XA` pada file offset `0xB49`, RAM `0x80010349`)
  - String PSY-Q SDK terdeteksi: `?SPU:T/O [%s]`, `VSync: timeout`, `CdInit: Init failed`, `$Id: intr.c,v 1.75 1997/02/07 09:00:36 makoto Exp $`.

---

## 3. Struktur Arsip Data Game (`A_FILE.HDT` + `A_FILE.BIN`)

`A_FILE.HDT` (132 byte) berisi **33 nilai `uint32` little-endian** yang menjadi tabel offset untuk **32 chunk** di dalam `A_FILE.BIN` (offset ke-33 `0x07FBB000` = 133.935.104 byte, sama persis dengan ukuran `A_FILE.BIN`).

| Chunk | Offset Mulai | Offset Akhir | Ukuran (Byte) | Header / Catatan Teramati |
|---:|---|---|---:|---|
| 0 | `0x00000000` | `0x03D7D000` | 64.475.136 | Header `0x000A100D`, CLUT 16-warna VRAM `(896, 251)` + data grafis/aset utama |
| 1 | `0x03D7D000` | `0x03F18000` | 1.683.456 | Header `0x0002100D`, CLUT 256-warna VRAM `(0, 490)` |
| 2 | `0x03F18000` | `0x04D8C000` | 15.155.200 | Awal `0xFFFFFFFF` + padding nol > 4 KB |
| 3 | `0x04D8C000` | `0x05DA6000` | 16.883.712 | Awal `0xFFFFFFFF` + padding nol > 4 KB |
| 4 | `0x05DA6000` | `0x062BC000` | 5.332.992 | Awal `0xFFFFFFFF` + padding nol > 4 KB |
| 5 | `0x062BC000` | `0x06D9E000` | 11.411.456 | Awal `0xFFFFFFFF` + padding nol > 4 KB |
| 6 | `0x06D9E000` | `0x06E0E000` | 458.752 | `0x00000068` diikuti header `0x0002100D` |
| 7 | `0x06E0E000` | `0x06E1D800` | 63.488 | Header `0x0003100D`, CLUT VRAM `(1023, 255)` |
| 8 | `0x06E1D800` | `0x06E1E000` | 2.048 | Overlay ID `0x04`, pointer RAM `0x800B...`, string `PADNO=%d` |
| 9 | `0x06E1E000` | `0x073D8800` | 6.006.784 | Sound Bank PS1 `pBAV` (VAB version 7, `fsize=22448`) |
| 10 | `0x073D8800` | `0x073DC800` | 16.384 | Overlay ID `0x05`, string UI/Memory Card debug (`command executing`, `~c585%s`) |
| 11 | `0x073DC800` | `0x07452800` | 483.328 | Overlay ID `0x06`, pointer RAM `0x800BBD...` |
| 12 | `0x07452800` | `0x07EB2800` | 10.878.976 | Tabel sub-offset (`0x0534`, `0x0908`, `0x0D48`, `0x6C70`, `0x7020`), memuat kontainer `0x0E` & 2 kandidat TIM |
| 13 | `0x07EB2800` | `0x07EC3800` | 69.632 | Data biner (`0x2828FD93 ...`) |
| 14 | `0x07EC3800` | `0x07ECC800` | 36.864 | Kontainer tipe `0x0E` (sub-offset awal `0x24`) |
| 15 | `0x07ECC800` | `0x07EE4800` | 98.304 | Overlay/tabel `0x10`, pointer `0x8012EA...`, string ID save (`BASLUS-01115-FARM0`..`2`, `BISLPSP02489-FARMP`) |
| 16 | `0x07EE4800` | `0x07EE5800` | 4.096 | 12 gambar TIM 4bpp (`0x00000010`, flags `0x08`, CLUT `(320,0)` 16x1, sprite `(320,1)` 16x16) |
| 17 | `0x07EE5800` | `0x07EEC000` | 26.624 | Overlay ID `0x07`, pointer RAM `0x800B7E...` |
| 18 | `0x07EEC000` | `0x07F0A800` | 124.928 | Kontainer tipe `0x0E` (sub-offset awal `0x24`) |
| 19 | `0x07F0A800` | `0x07F12800` | 32.768 | Overlay ID `0x08`, pointer RAM `0x800B7F...` |
| 20 | `0x07F12800` | `0x07F2D800` | 110.592 | Kontainer tipe `0x0E` (sub-offset awal `0x24`) |
| 21 | `0x07F2D800` | `0x07F36800` | 36.864 | Overlay ID `0x09`, pointer RAM `0x800B7E...` |
| 22 | `0x07F36800` | `0x07F4D000` | 92.160 | Kontainer tipe `0x0E` (sub-offset awal `0x24`) |
| 23 | `0x07F4D000` | `0x07F55800` | 34.816 | Overlay ID `0x0A`, pointer RAM `0x800B7F...` |
| 24 | `0x07F55800` | `0x07F74800` | 126.976 | Kontainer tipe `0x0E` (sub-offset awal `0x24`) |
| 25 | `0x07F74800` | `0x07F7D000` | 34.816 | Overlay ID `0x0B`, pointer RAM `0x800B7F...` |
| 26 | `0x07F7D000` | `0x07F8F800` | 75.776 | Kontainer tipe `0x0E` (sub-offset awal `0x24`) |
| 27 | `0x07F8F800` | `0x07F9D800` | 57.344 | Overlay ID `0x0C`, pointer RAM `0x800B82...` |
| 28 | `0x07F9D800` | `0x07FA0800` | 12.288 | Overlay ID `0x0D`, kode MIPS (`addiu sp,sp,-0x18`, `sw ra,0x14(sp)`, ...) |
| 29 | `0x07FA0800` | `0x07FB3000` | 75.776 | Data bytecode/event (`2b 23 ff ff ...`) |
| 30 | `0x07FB3000` | `0x07FBA000` | 28.672 | Overlay ID `0x0F`, string menu debug (`PUT TIME`, `XA PLAY TEST`, `BGM TEST`, `MODEL CHANGE`) |
| 31 | `0x07FBA000` | `0x07FBB000` | 4.096 | Kontainer `0x0E`, string utilitas Memory Card (`<<Ez MemoryCard Util.>>`, `BISLPS-00000-FARM0`) |

---

## 4. Aset Audio (`STR/*.XA`) & Teks/Font Bahasa Indonesia

### Audio Streaming XA (`extracted/STR/`)
Keempat file (`01.XA`, `02.XA`, `03.XA`, `04.XA`) memiliki header sektor XA Mode 2 dengan parameter identik:
- `submode = 0x64`, `coding = 0x01` (**37.800 Hz, Stereo, 4-bit ADPCM**).

### Temuan Teks & Font Bahasa Indonesia
- **Pemindaian String**: Pemindaian langsung pada `SLUS_011.15` dan seluruh 133 MB `A_FILE.BIN` tidak menemukan dialog bahasa Indonesia dalam bentuk ASCII polos (`Selamat`, `Kebun`, `Panen`, `Musim`, dll.). Ini menunjukkan bahwa teks/dialog game menggunakan **encoding indeks glyph khusus (custom character table)** dan/atau **kompresi** yang dirender melalui tabel font internal.
- **Tabel Font & Karakter di `SLUS_011.15`**:
  - Offset `0x1300`: tabel hex/angka ASCII (`0123456789ABCDEF`).
  - Offset `0x13A0`: pesan & tabel konversi Shift-JIS (`bad sjis code 0x%x`, diikuti pasangan byte `0x824F..` untuk karakter full-width).
  - Offset `0x39A98`–`0x39ADF`: tabel pemetaan karakter ASCII (`0x03..0x1F`, `' '` `0x20` hingga `'J'` `0x4A`), diikuti tabel metrik/lebar glyph (`0x39AE0`–`0x39B6F`) dan tabel offset (`0x39B70+`).
- **Langkah Lanjutan untuk Dekoding Teks Indonesia**:
  - Melakukan disassembly MIPS R3000A pada `SLUS_011.15` (khususnya fungsi yang mereferensikan `0x80049298` / tabel `0x39A98` dan pembacaan `A_FILE.HDT`/`A_FILE.BIN`) atau memantau buffer teks di RAM (`0x80000000`–`0x801FFFFF`) menggunakan PCSX-Redux untuk mengekstrak tabel `.tbl` / rutinitas dekompresi teks bahasa Indonesia.

---

## 5. Arsitektur Proyek Android (PCSX-ReARMed Wrapper)

### Pendekatan
Aplikasi bukan lagi reimplementasi HLE dari game. `android_app/` sekarang
merupakan **wrapper libretro mandiri** yang menautkan core open-source
[PCSX-ReARMed](https://github.com/libretro/pcsx_rearmed) (`arm64-v8a`) dan
langsung mem-boot `HMBTN-Indonesia.iso` tanpa menu emulator, pemilih BIOS,
atau penjelajah file.

- **Core**: PCSX-ReARMed, commit `739260736b4d6ab22921ffd2391762476199c434`.
- **BIOS**: HLE (`pcsx_rearmed_bios=HLE`) sehingga tidak memerlukan file BIOS.
- **ISO**: disalin sekali dari APK `assets/HMBTN-Indonesia.iso` ke penyimpanan
  internal aplikasi (`files/rom/`), karena core membutuhkan path filesystem
  nyata (`need_fullpath = true`).
- **Memory card**: `pcsx_rearmed_memcard1=serial` (file `.mcd` di folder
  `files/saves/`), slot 2 nonaktif.
- **Video**: frame RGB565 dari core diunggah ke tekstur GLES3 dan ditampilkan
  letterbox sesuai aspect ratio yang dilaporkan core.
- **Audio**: batch int16 stereo 44.1 kHz dari core, diresample linear ke laju
  output AAudio dan dimainkan lewat ring buffer low-latency.
- **Input**: tombol sentuh PS1 digambar sebagai vektor (D-Pad, segitiga,
  lingkaran, silang, kotak, L1/L2/R1/R2, Start, Select) dan dipetakan ke
  Retropad/libretro. Gamepad fisik juga didukung.

### Struktur Build
- **`android_app/app/build.gradle`**: AGP 8.3.2, `compileSdk 34`, `minSdk 26`,
  `abiFilters 'arm64-v8a'`, `noCompress 'iso'`, dan `jniLibs.useLegacyPackaging`.
- **`android_app/app/src/main/cpp/CMakeLists.txt`**: mengompilasi
  `libhmbtn_port.so` dan menautkan `libretro.so` sebagai imported library dari
  `src/main/jniLibs/arm64-v8a/`.
- **`android_app/app/src/main/jniLibs/arm64-v8a/libretro.so`**: dihasilkan CI
  dengan `ndk-build ... APP_ABI=arm64-v8a`, tidak disimpan di git.
- **`android_app/app/src/main/AndroidManifest.xml`**: `NativeActivity`
  landscape, `extractNativeLibs="true"`.

### Aset
- **`assets/ui/credit_splash.rgba`**: splash "Ported by ∅neShøt port".
- **`assets/ui/credit_watermark.rgba`**: watermark "∅neShøt port" di overlay GL.
- **`assets/HMBTN-Indonesia.iso`**: hasil reassemble dari bagian <100 MB di
  `android_app/iso_parts/` (diabaikan git), dibuat otomatis oleh CI.
- Aset HLE lama (`disc/`, `audio/`, `textures/`) sudah dihapus.

### Modul C++20 (`android_app/app/src/main/cpp/`)
- **`main.cpp`**: siklus `NativeActivity` + EGL/GLES3, splash/loading bar,
  pacing frame, render video + watermark + kontrol sentuh.
- **`hmbtn_game.hpp/.cpp`**: `GameRuntime`; menyalin ISO di worker thread,
  memuat core di GL thread, menjalankan satu frame per `tick()`.
- **`hmbtn_asset_installer.hpp/.cpp`**: provisioning ISO dari `AAssetManager`
  ke `files/rom/` dengan progres.
- **`retro_core.hpp/.cpp`**: frontend libretro minimal (environment callback,
  video/audio/input trampolines, core options tetap).
- **`retro_video.hpp/.cpp`**: upload framebuffer RGB565 ke tekstur GLES3 dan
  gambar letterbox.
- **`retro_audio.hpp/.cpp`**: sink AAudio + ring buffer + resampler.
- **`ps1_touch_overlay.hpp/.cpp`**: tombol PS1 vektor multi-touch.
- **`ps1_credit_overlay.hpp/.cpp`**: splash, loading bar, dan watermark.
- **`ps1_pad.hpp/.cpp`**: bitmask controller PS1 active-low.
- **`ps1_crash_logger.hpp/.cpp`**: log file + signal handler untuk diagnosis.

### CI (`.github/workflows/build-apk.yml`)
1. Checkout repo dan setup JDK 17 + Android SDK/NDK/CMake.
2. Clone PCSX-ReARMed pada commit yang di-pin dan build `libretro.so`
   (`APP_ABI=arm64-v8a`, `APP_PLATFORM=android-26`).
3. Reassemble ISO dari `android_app/iso_parts/` dan verifikasi ukurannya.
4. Build + sign APK (release bila secret keystore tersedia, jika tidak debug).
5. Verifikasi simbol native dan isi APK, lalu unggah artifact.
