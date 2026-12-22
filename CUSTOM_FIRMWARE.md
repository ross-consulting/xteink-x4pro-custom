# XTEink X4 Pro Custom Firmware (Unofficial CrossPoint Reader Fork)

An unofficial community fork of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader) targeting the **XTEink X4 Pro** (`x4pro`, `esp32-s3-devkitc1-n16r8`, 16 MB flash, 8 MB PSRAM, FreeInk UI).

## Sources, Attribution & Licensing

This repository is built directly on top of the following open-source projects, all original copyrights and licenses preserved intact:

- **Upstream Firmware:** [crosspoint-reader/crosspoint-reader](https://github.com/crosspoint-reader/crosspoint-reader) (`develop` @ `36db317`) — MIT License for original CrossPoint code; combined firmware binaries are distributed under **GPLv3** due to wolfSSL. See [LICENSE](LICENSE) and [licenses/README.md](licenses/README.md).
- **Display & UI SDK:** [Free-Ink/freeink-sdk](https://github.com/Free-Ink/freeink-sdk) (submodule @ `564922d`), including [lucide-icons/lucide](https://github.com/lucide-icons/lucide) (`c81680e`) and [Free-Ink/epdiy](https://github.com/Free-Ink/epdiy) (`76d3793`).
- **Libraries & Test Tooling:** [ArduinoJson](https://github.com/bblanchon/ArduinoJson), [GoogleTest](https://github.com/google/googletest), [PlatformIO](https://platformio.org/), and [esptool](https://github.com/espressif/esptool).
- **Feature Inspiration:** Licorice-style on-device reading statistics and Calibre / EPUB 3 series metadata browsing.

## Custom Features Added (Branch `x4pro-custom`)

### 1. On-Device Reading Stats (`Settings > Reader > Reading Stats`)
- Persistent per-book and overall store (`/.crosspoint/book_stats.json`, up to 500 live records + persisted `retired` eviction totals so overall totals never shrink).
- Tracks **completed books** (deduplicated per path, even if you reach end-of-book and page back), **forward page turns** (normal taps, queued multi-turns, and Bluetooth remote page turns), and **active reading time** (tracked even when RTC/wall clock is unset, while leaving CrossPoint's `reading_sessions.jsonl` and KOReader sync unchanged).
- Automatically updates/merges book stats on file and directory moves/renames (`/Read` auto-move, File Browser, Web Server, and WebDAV).
- Automatically migrates legacy root-array JSON stats.

### 2. Integrated Library Series Browsing (`Library > Series` & `Settings > Library > Browse Series`)
- Bumps the on-device library index to `CLIX` v3 (`CLIX_FORMAT_VERSION = 3`) so Calibre and EPUB 3 series names + numeric ranks are parsed once and reused across rebuilds.
- Adds a **Series** tab directly inside the Library screen (with `Settings > Library > Browse Series` routing straight to it).
- Case-insensitive series grouping (`SeriesCatalog`), ascending numeric/decimal ordering (`0, 1, 1.5, 2, 10`), missing ranks sorted last, and title-order tie-breaking.

### 3. Library & Series All-Books Cover View (Toggleable List / Cover Grid)
- Header toggle button (grid/list icon) in Library AND persistent setting at `Settings > Library > Library Cover View` (`libraryCoverView`).
- Fixed **3×2 portrait / 5×1 landscape** cover grid backed by `HomeCoverCache` (PSRAM).
- Works across **Recent**, **Title**, **Author**, **Series groups** (displays first book's cover + `"Series Name (N)"`), and **inside a Series** (displays cover + `"#rank Title"`).
- **No need to open books first:** `bookthumb` generates and caches missing thumbnails on-demand progressively for visible cards (one per render pass so Back, page turns, and opening books stay responsive), with versioned `.ncv2` no-cover sentinels so coverless books aren't re-parsed on every visit while legacy 0-byte markers are retried once.
- Expanded EPUB cover discovery (`meta name="cover"` id or href, guide cover page, meta cover XHTML page, heuristic cover image skipping `"back"`, and first non-nav XHTML page `<img>`/`<image>` scan) plus high-res JPEG (1/2 and 1/4 hardware-scaled decode up to 8192×12288) and PNG (up to 4096×6144) decoding.

## Building & Testing Locally

Run from PowerShell on Windows (requires Python 3, WSL with `cmake`, `ninja`, `g++`, `pio`, and `esptool`):
```powershell
.\scripts\build-and-test.ps1
```
This regenerates i18n, runs the full GoogleTest/CTest host suite (`1,357` tests), compiles the `x4pro` ESP32-S3 firmware with PlatformIO, validates the image with `esptool --chip esp32s3 image-info`, and writes `artifacts/XTEink-X4-Pro-FreeInk-Custom.bin`, `artifacts/SHA256SUMS`, and `artifacts/image-info.txt`.

## Verification Summary

- **Host test suite:** `1,357 / 1,357` passed (all 1,333 upstream tests + 24 new tests across `BookStatsStoreTest`, `ReaderSessionTest`, `SeriesCatalogTest`, `LibraryBuilderTest`, `LibraryIndexFileTest`, `ContentOpfParserTest`, and `BookThumbTest`).
- **Firmware build:** `pio run -e x4pro` succeeded (`RAM 34.7%`, `Flash 82.9%`, `5,439,184` bytes).
- **Image validation:** `esptool --chip esp32s3 image-info` confirmed valid ESP32-S3 16 MB DIO image, valid checksum, and valid embedded validation hash (see [artifacts/image-info.txt](artifacts/image-info.txt) and [artifacts/SHA256SUMS](artifacts/SHA256SUMS)).
- **Hardware flashing:** Back up your SD card and device flash before flashing `artifacts/XTEink-X4-Pro-FreeInk-Custom.bin`.
