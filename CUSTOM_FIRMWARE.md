# XTEink X4 Pro Custom Firmware (Unofficial CrossPoint Reader Fork)

An unofficial community fork of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader) targeting the **XTEink X4 Pro** (`x4pro`, `esp32-s3-devkitc1-n16r8`, 16 MB flash, 8 MB PSRAM, FreeInk UI).

## Sources, Attribution & Licensing

This repository is built directly on top of the following open-source projects, all original copyrights and licenses preserved intact:

- **Upstream Firmware:** [crosspoint-reader/crosspoint-reader](https://github.com/crosspoint-reader/crosspoint-reader) (`develop` @ `5902dbc`) — MIT License for original CrossPoint code; combined firmware binaries are distributed under **GPLv3** due to wolfSSL. See [LICENSE](LICENSE) and [licenses/README.md](licenses/README.md).
- **Library Tab Visibility Picker:** Ported from [crosspoint-reader/crosspoint-reader#4772](https://github.com/crosspoint-reader/crosspoint-reader/pull/4772) (`kydorn/crosspoint-reader`, `libraryVisibleTabs` + tab-bar gear icon + `TabVisibilityPopup`), adapted to include the Series tab (`DEFAULT_MASK = 0x0F`).
- **Display & UI SDK:** [Free-Ink/freeink-sdk](https://github.com/Free-Ink/freeink-sdk) (submodule @ `564922d`), including [lucide-icons/lucide](https://github.com/lucide-icons/lucide) (`c81680e`) and [Free-Ink/epdiy](https://github.com/Free-Ink/epdiy) (`76d3793`).
- **Libraries & Test Tooling:** [ArduinoJson](https://github.com/bblanchon/ArduinoJson), [GoogleTest](https://github.com/google/googletest), [PlatformIO](https://platformio.org/), and [esptool](https://github.com/espressif/esptool).
- **Feature Inspiration:** Licorice-style on-device reading statistics dashboard and Calibre / EPUB 3 series metadata browsing.

## Custom Features Added (Branch `x4pro-custom`)

### 1. Homepage Reading Stats Dashboard (`Home > Reading Stats`)
- Promoted from Settings directly to a first-class **Homepage button** across all 5 home themes (**Classic**, **Lyra**, **Lyra 3 Covers**, **RoundedRaff**, and **Cover Grid**), with a custom upright bar-chart icon (`StatsIcon`), shared `menuRowLayout()` fitting so touch hit targets match rendered rows across every theme, and Back-to-Home focus restoration.
- **Visual e-ink Dashboard (`ReadingStatsActivity`):**
  - Top **2×2 KPI metric card grid**: **Reading Time**, **Last 7 Days**, **Books Finished**, and **Pages Read**.
  - Summary strip showing total sessions and tracked books.
  - Scrollable **Top Books** breakdown ranked by reading time, with proportional horizontal share bars (`fui::progressBar`), **Finished** / `%` / **Not on card** status badges, and tap-to-open directly into the reader.
- **Historical Session Backfill & Persistence (`BookStatsStore`):**
  - Automatically performs a one-time backfill from existing `/.crosspoint/reading_sessions.jsonl` history on first boot (reconciling moved/renamed books, avoiding double-counting, rolling back atomically on I/O or OOM failure, and never overwriting an unreadable `book_stats.json`: saving pauses until it loads again, and a corrupt file is kept as `book_stats.unreadable<N>.json` while stats are rebuilt from the session log).
  - `Settings > Library > Rebuild Reading Stats` restores reading time and, for sessions logged from this version on, page counts from the session log. It never lowers stored time or page counts. Sessions under 10 seconds are not in the log.
  - Persistent per-book and overall store (`/.crosspoint/book_stats.json`, up to 500 live records + persisted `retired` eviction totals + rolling 7-day daily totals).
  - Tracks **completed books** (deduplicated per path), **forward page turns** (taps, queued multi-turns, and Bluetooth remote page turns), **active reading time** (offline-clock safe), and **book progress**, automatically updating/merging stats on file and directory moves/renames (`/Read` auto-move, File Browser, Web Server, and WebDAV).

### 2. Integrated Library Series Browsing & Tab Visibility Picker (`Library`)
- Bumps the on-device library index to `CLIX` v3 (`CLIX_FORMAT_VERSION = 3`) so Calibre and EPUB 3 series names + numeric ranks are parsed once and reused across rebuilds.
- Adds a **Series** tab directly inside the Library screen (with `Settings > Library > Browse Series` routing straight to it).
- Case-insensitive series grouping (`SeriesCatalog`), ascending numeric/decimal ordering (`0, 1, 1.5, 2, 10`), missing ranks sorted last, and title-order tie-breaking.
- Restores the **Library tab-bar gear icon** (`TabVisibilityPopup` + `libraryVisibleTabs` setting from PR #4772) so you can choose which of **Recent**, **Title**, **Author**, and **Series** tabs appear in the tab bar.

### 3. Library & Series All-Books Cover View (Toggleable List / Cover Grid)
- Header toggle button (grid/list icon) in Library AND persistent setting at `Settings > Library > Library Cover View` (`libraryCoverView`).
- Fixed **3×2 portrait / 5×1 landscape** cover grid backed by a **48-slot cross-page PSRAM LRU cover cache** (`HomeCoverCache::beginLru(48)`, ~220 KB PSRAM) so paging across up to 8 pages or switching tabs blits directly from PSRAM with zero SD reads.
- Works across **Recent**, **Title**, **Author**, **Series groups** (displays first book's cover + `"Series Name (N)"`), and **inside a Series** (displays cover + `"#rank Title"`).
- **Fast zero-open browsing & batched generation:** `bookthumb::pathPatternFast()` derives thumbnail cache paths directly from CLIX index metadata (`fileSize`, `modificationTime`) without opening `.epub` files, `bookthumb::probe()` uses a single SD open and recognizes `.ncv2` no-cover sentinels immediately, and `CoverWorker` makes uncached covers one at a time on a background task, so scrolling and taps go on, with one repaint per page.
- Expanded EPUB cover discovery (`meta name="cover"` id or href, guide cover page, meta cover XHTML page, heuristic cover image skipping `"back"`, and first non-nav XHTML page `<img>`/`<image>` scan) plus high-res JPEG (1/2 and 1/4 hardware-scaled decode up to 8192×12288) and PNG (up to 4096×6144) decoding.

### 4. Reading Features
- **Next in series:** the end-of-book list starts with the next numbered book of the series (from the Library index), marked with its number, then the following files in the folder.
- **Time left in book:** the EPUB reader menu shows an estimate from your own pace in that book. It needs at least 5 minutes and 0.5% of measured page turns; jumps do not count.
- **Reading calendar:** the first row of Reading Stats shows the streak and today's time, and opens a month calendar. `Settings > Library > Daily Goal` sets the minutes a day needs (0 = any reading counts).
- **One rule for finished:** a book counts as finished when the end screen is reached by turning the last page, after at least a minute of reading in that book. Jumping to the end no longer counts, also for Recents removal and the move to `/Read`. Hold a book in Reading Stats to mark it finished or unfinished. Rebuilding from the session log counts books that reached the last page.
- **Night schedule:** `Settings > Display > Night Schedule` switches Night Mode, the light warmth, or both at set hours. A manual change holds until the next scheduled switch. Needs the clock to be set.

### 5. Fixes on Top of Upstream
- **Library index:** authors who share only their first 12 letters ("Christopher ...") keep their own names; Indic, Thai, Lao, Khmer and Myanmar titles sort, group and search properly; a damaged entry is repaired instead of blocking every refresh. The first refresh after an update reads every book again.
- **Moves:** Recents follows books moved over the web page or WebDAV, and a WebDAV overwrite keeps the old book until the move succeeded.
- **Power:** an idle Wi-Fi network list no longer blocks auto-sleep, and update result screens no longer keep the CPU busy.
- **XTC covers:** written to a temporary file first, so a power cut leaves no half cover.

### 6. Speed
- **Next chapter ready in advance:** while the last five pages of a chapter are read, the next chapter is unpacked and laid out in idle time. Any touch or key interrupts it. Chapters over 1 MB, and every chapter while the Bluetooth page turner is enabled, are laid out at the page turn as before.
- **Wake:** no 250 ms wait for a USB log, and the sync, catalog and plugin settings load while the first page is drawn.
- **Menus:** on readers with a UC8179 or UC8279 panel, menu screens no longer hold up input while the panel refreshes. Presses made meanwhile are drawn together in the next refresh. The refresh itself takes as long as before. The SSD1677 panel, inverted output and the first menu after a book page still wait. Settings > About shows the panel.
- **Input:** keys and touch are read every 6 ms instead of 10 ms while the reader is in use.
- **Home:** the cover loading bar redraws at most every 1.5 s, because each step is a panel refresh.
- **Library:** leaving the cover view stops a cover that is still being made; search reads the index in card order; covers stay in memory for each position they were shown in.
- **Cover making:** a book's cover is unpacked in memory instead of through a file on the card when it fits, and large JPEG covers are decoded at a half or a quarter of their size for thumbnails.
- **File browser:** a folder is read once instead of twice.
- **Compiler:** drawing, fonts, layout and unpacking are built for speed (`scripts/speed_optimize_hot_code.py`); the whole firmware built that way does not fit.

## Download & Install

Download `XTEink-X4-Pro-Release-5.bin` from the [Release 5 page](https://github.com/ross-consulting/xteink-x4pro-custom/releases/tag/x4pro-release-5). It is for the X4 Pro only. The file in `artifacts/` is the previous build.

1. Back up the SD card and the full device flash.
2. If the reader already runs CrossPoint, copy the file to the SD card and choose `Settings > General > SD Card Firmware Update`. The reader checks the file and installs it next to the running firmware.
3. Over USB, write the file to the app partition only. Partition layouts differ between devices, so read yours first.

`Check for updates` installs official CrossPoint releases, which replace this firmware.

## Building & Testing Locally

Run from PowerShell on Windows (requires Python 3, WSL with `cmake`, `ninja`, `g++`, `pio`, and `esptool`):
```powershell
.\scripts\build-and-test.ps1
```
This regenerates i18n, runs the full GoogleTest/CTest host suite, compiles the `x4pro` ESP32-S3 firmware with PlatformIO, validates the image with `esptool --chip esp32s3 image-info`, and writes `artifacts/XTEink-X4-Pro-FreeInk-Custom.bin`, `artifacts/SHA256SUMS`, and `artifacts/image-info.txt`.

## Verification Summary

- **Host test suite:** `1,538 / 1,538` passed (upstream tests plus custom tests in `BookStatsFileTest`, `BookStatsStoreTest`, `ReaderSessionTest`, `SeriesCatalogTest`, `LibraryBuilderTest`, `LibraryIndexFileTest`, `ContentOpfParserTest`, `BookThumbTest`, `LibraryTabMaskTest`, `ReadingDaysTest`, `BlockLineReaderTest`, `RecentBooksStoreTest`, `XtcCoverTest`, and `HalDisplayTest`).
- **Firmware build:** `pio run -e x4pro` succeeded (`ESP32-S3`, 16 MB flash, 8 MB PSRAM).
- **Image validation:** `esptool --chip esp32s3 image-info` confirmed valid ESP32-S3 16 MB DIO image, valid checksum, and valid embedded validation hash (previous build: [artifacts/image-info.txt](artifacts/image-info.txt) and [artifacts/SHA256SUMS](artifacts/SHA256SUMS)).
- **On a device:** Release 5 was flashed over USB and timed on one X4 Pro. The SD card update was not tested with this release.
