<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/zentalio/zentalio-logo-dark.svg">
    <img src="docs/images/zentalio/zentalio-logo.svg" alt="Zentalio" width="420">
  </picture>
</p>

# Zentalio

Zentalio is a fork of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader)
for the **Metalio E-Ink 4 Plus**: a quiet, minimal reading firmware. It adds:

- **Read aloud**: offline text to speech on the device, with six voices
  (Cassidy, Mark, Hope, Sophia, James and Jasper). The voices are stored in the
  device's internal flash, so they stay when you change the SD card. The speech
  engine is very small: the voices do not sound human.
- **Zentalio home screen**: six pages that you swipe between. **Today** shows
  your book's cover and progress, **Highlights** a random saved clipping (long
  ones scroll) and a list of all the clippings of your recent books, **Goals**
  your yearly book goal and this month's and week's reading time, **Reading
  time** a chart of this week or this month, **Meditate** a meditation timer,
  and **Chess** a game against the computer. The reading numbers come from
  your own reading sessions.
- **Cover library**: the Library opens on your books' covers. One cover is large
  in the middle, with the next and the previous book at its sides, and under it
  are the title, the author and how far you have read. Swipe from book to book
  and tap the large cover to read. The button at the top right changes the
  covers to a list with small covers, and back. A book with no cover inside
  takes an image from its own folder (`cover.jpg`, or an image named like the
  book), so a Calibre library shows its covers. The
  [user guide](USER_GUIDE.md#34-library-screen) has the exact rules.
- **Dark Mode with a matching sleep screen**: CrossPoint's night mode, named
  Dark Mode here, in **Settings → Display**. A "Dark" or "Light" sleep screen
  follows it: "Dark" when Dark Mode is on, "Light" when it is off.
- **One bar for everything**: the bar at the bottom of Home stays on the
  Library, Files, File Transfer, Plugins and Settings screens and marks the one
  that is open.
- **Meditation timer**: 5 to 30 minutes, shown as a ring with one part for each
  minute. In the read-aloud build it plays a calm background tone and bells
  through the speaker.
- **Chess**: play White against the computer at three levels, by touch. The
  game is saved on the SD card, so you can leave it and come back.
- **Sleep screen**: the book you are reading, your progress, today's reading
  time, your streak and your yearly goal, with the Zentalio mark.
- **Poppins** as the interface font in the Zentalio theme.

> **Status:** new. Version 2.1.2 was installed on a real reader with the web
> installer. Test builds of version 2.1.3 then ran on that reader over USB: the
> Home pages, the Library, Settings, the goal dialog and read aloud through the
> speaker were used there. The release notes of 2.1.3 say which of its changes
> have been tested on the reader. Highlights, chess, the sleep screen and the
> controls of the meditation timer have been checked in the desktop simulator
> only, and the meditation sounds have not been heard on a reader yet, so some
> things may not work well yet. To go back, the
> [CrossPoint installer](https://crosspointreader.com/install) has a Metalio
> entry; going back has not been tried from Zentalio yet.

| Today | Library | Highlights |
| --- | --- | --- |
| ![Today page](docs/images/zentalio/home-today.png) | ![Library](docs/images/zentalio/library.png) | ![Highlights page](docs/images/zentalio/home-highlights.png) |

| Library as a list | Dark Mode | Larger text |
| --- | --- | --- |
| ![The Library as a list with small covers](docs/images/zentalio/library-list.png) | ![The Today page in Dark Mode](docs/images/zentalio/home-dark.png) | ![A book page at 26 pt](docs/images/zentalio/reading-large.png) |

| Goals | Reading time | Meditate |
| --- | --- | --- |
| ![Goals page](docs/images/zentalio/home-goals.png) | ![Reading time page](docs/images/zentalio/home-week.png) | ![Meditate page](docs/images/zentalio/home-meditate.png) |

| Meditation timer | Chess | A game |
| --- | --- | --- |
| ![Meditation timer](docs/images/zentalio/meditate-timer.png) | ![Chess page](docs/images/zentalio/home-chess.png) | ![A chess game](docs/images/zentalio/chess-game.png) |

| Highlights list | Sleep screen | Settings |
| --- | --- | --- |
| ![The list of highlights](docs/images/zentalio/highlights-list.png) | ![Sleep screen](docs/images/zentalio/sleep.png) | ![Settings](docs/images/zentalio/settings.png) |

The screenshots come from the desktop simulator, with public-domain books from
Project Gutenberg. The simulator draws in black and white; the device shows the
same layout with gray tones.

## Install

The easiest way is the web installer: **<https://mikstraz.github.io/Zentalio/>**.
Open it in Chrome or Edge on a computer, connect the reader with a USB-C data
cable and press **Connect**. When the page says **Reader connected**, choose a
build and press **Install**. The page has the details, and a way to install by
hand.

Before you start: turn the reader on (the cable alone does not wake it), close
the USB Drive screen if it is open, and charge the battery. Your books and
settings on the SD card are not touched.

On Linux the browser may not be allowed to open the serial port. Add a udev
rule once, then plug the reader in again:

```sh
echo 'SUBSYSTEM=="tty", ATTRS{idVendor}=="303a", MODE="0666"' | sudo tee /etc/udev/rules.d/99-esp.rules
sudo udevadm control --reload
```

There are two builds:

| Build | Notes |
| --- | --- |
| With read aloud | One app slot, so the voice fits in flash. It cannot update itself: install new versions from the web installer, over USB. The installer writes only what changed, so an update is shorter than a first install and leaves the voices in place. |
| Without read aloud | Normal flash layout. **Settings → System → Check for Updates** installs new Zentalio releases from this repository. The meditation timer is silent in this build. |

If the Zentalio home does not appear after installing, choose **Settings →
Display → UI Theme → Zentalio**.

## Build from source

Clone with `git clone --recursive`: the FreeInk SDK is a submodule, and this
fork's SDK branch carries the speaker driver. Then follow the
[build setup](docs/contributing/getting-started.md).

| Build | Command |
| --- | --- |
| With read aloud | `pio run -e metalio_eink4_plus_tts` |
| Without read aloud | `pio run -e metalio_eink4_plus` |

The first read-aloud build downloads the voice model and the pronunciation
lexicon (about 8.5 MB) from Hugging Face and checks their SHA-256. To build
offline, put `inflect_atom_v3_q4_0.gguf` and `lexicon.alx` in a folder and set
`CROSSPOINT_VOICE_DATA_DIR` to that folder.

Flash your own build over USB in either of two ways. Both write the partition
table and, for read aloud, the voice data:

- `pio run -e metalio_eink4_plus_tts -t upload`
- write `.pio/build/metalio_eink4_plus_tts/firmware.factory.bin` at address
  `0x0` with esptool 5.5 or newer:
  `esptool --chip esp32s31 --port PORT write-flash 0x0 firmware.factory.bin`

The esptool that PlatformIO installs for this board is older than 5.5. It does
not turn off the chip's watchdog timers over USB, which can restart the reader
in the middle of a write (esptool 5.5.0 fixed this for the ESP32-S31). If
`upload` stops, use the web installer or a newer esptool.

### Publishing an update

Releases are made by hand. CrossPoint's **Compile Release** workflow would
build all eleven CrossPoint devices and attach its own
`crosspoint-<version>-metalio_eink4_plus.bin`. Keep that workflow disabled in
this repository (**Actions → Compile Release → Disable workflow**).

1. Raise `version` under `[crosspoint]` in `platformio.ini`, for example to
   `2.1.3`, and push the change.
2. Build both: `pio run -e metalio_eink4_plus-gh_release` and
   `pio run -e metalio_eink4_plus_tts`, one after the other. Then run
   `python3 scripts/make_flasher_bundle.py`, which writes the installer's files
   to `flasher/firmware/`.
3. Publish a GitHub release whose tag is that same version, without a `v`
   (`2.1.3`), and attach three files:
   - `.pio/build/metalio_eink4_plus-gh_release/firmware.bin` (not
     `firmware.factory.bin`), renamed to
     `crosspoint-2.1.3-metalio_eink4_plus.bin`. Devices running the build
     without read aloud find it under **Check for Updates**.
   - the two `flasher/firmware/zentalio-2.1.3-*-factory.bin` files, for people
     who install by hand at address `0x0`.
4. Publish the `flasher/` folder, with `flasher/firmware/`, to the `gh-pages`
   branch, so the web installer offers the new version. `.gitignore` leaves
   `flasher/firmware/` out, so add it with `git add -f`.

Never attach the read-aloud firmware to a release under the
`crosspoint-<version>-metalio_eink4_plus.bin` name. It uses another partition
table, and devices without read aloud would install it as an update.

## Read aloud

- While reading, tap the middle of the page and then the headphones button of
  the toolbar. (With keys: press **Confirm** and choose **Read Aloud**.) It
  starts on the current page and turns the pages as it reads.
- On the Today page, the headphones button opens your book and starts reading
  aloud (EPUB books only).
- **Preparing Voice...** shows until the voice starts, a few seconds later: the
  reader prepares each sentence before it speaks it. Footnote numbers and
  symbols it cannot pronounce are left out.
- The sentence being read is underlined.
- Tap the middle of the page or press **Confirm** to pause. A panel offers
  **Continue** and **Stop**. **Back** stops the reading at once. Turning the
  page yourself or jumping to another place also stops it.
- Choose the voice, the volume and the speed in **Settings → Reader → Read
  Aloud Voice**, **Read Aloud Volume** and **Read Aloud Speed**.
- While it reads, text is drawn without gray smoothing, and a page that
  contains a picture shows no underline.

## Licenses

Zentalio keeps CrossPoint's licenses. Poppins is under the SIL Open Font License
(`lib/EpdFont/builtinFonts/source/Poppins/OFL.txt`). The chess pieces are drawn
from Noto Sans Symbols 2, under the same license
([licenses/fonts.txt](licenses/fonts.txt)). The read-aloud engine,
voice model and lexicon are under Apache-2.0 and MIT; see
[licenses/read-aloud.txt](licenses/read-aloud.txt).

The rest of this file is CrossPoint's own README.

---

# CrossPoint Reader

[![Fund contributors](https://img.shields.io/badge/%F0%9F%91%91_Fund_contributors-royalty.dev-BB953A?style=for-the-badge&labelColor=1a1a1a)](https://app.royalty.dev/crosspoint-reader/crosspoint-reader)

CrossPoint is open-source e-reader firmware - community-built, fully hackable, free forever. It's maintained by a growing community of developers and readers who believe your device should do what you want - not what a manufacturer decided for you.

### Now running on:

- **ESP32C3-based** Xteink X4 and X3.
- **ESP32S3-based** Xteink X4Pro and X4Classic, Seeed reTerminal Sticky, M5PaperMono, Metalio E-Ink 4, EEGOREAD A4, Boox Picco and the Waveshare ESP32-S3-ePaper-3.97 dev board.
- **ESP32C61-based** OnePage Reader

Check [our Devices page](https://crosspointreader.com/devices) for the full list.

![CrossPoint Reader running on Xteink device](./docs/images/cover.jpg)

> If you're planning to buy an Xteink device, consider purchasing an **X3/X4 Developer Edition** through https://crosspointreader.com. CrossPoint receives a small share of each sale, helping fund development costs.

## What can CrossPoint do?

- **Reader engine**: EPUB 2/3 rendering with embedded-style option, image handling, hyphenation, kerning, adaptive table layouts, native CJK ruby annotations, chapter navigation, footnotes, bookmarks, dictionary lookups ([StarDict](docs/dictionary.md)), go-to-percent, auto page turn, orientation control, focus reading, KOReader progress sync and more.

- **Various formats**: native handling for `.epub`, `.xtc/.xtch`, `.txt`, and `.bmp`.

- **Touch reading**: follow EPUB links and look up words in the dictionary on touch-enabled devices.

- **Highlights and clippings**: highlight text in EPUBs and save excerpts as clippings. Use the reader menu on button devices, or hold a word and drag the selection handles on touch devices. Look up selected words or phrases in the dictionary. Enable Sync Clippings to sync saved excerpts through a compatible CrossPoint Sync server. See [Clippings and Highlights](USER_GUIDE.md#53-clippings-and-highlights).

- **Screenshots.**

- **Custom fonts**: install your favorite fonts on the SD card.

- **Tilt page turn (X3 and Sticky)**.

- **Bluetooth page turners**: pair a remote under Settings → Connectivity → Bluetooth Page Turner. Map short and long presses to page turns, chapter navigation, the reader menu, or clipping selection.

- **Display calibration (EEGO A4)**. Open Settings → Display → Calibrate Display. Keep the reader on while it takes three readings. The screen can fade for about 35 seconds. If calibration fails, the reader keeps the previous setting.

- **USB Drive mode (X4Pro)**: access the SD card as USB mass storage.

- **Library workflow**: indexed title/author search, recently-added and alphabetical views, multilingual grouping, folder browser, recent books, and SD-cache management.

- **Wireless workflows**:
  
  - File transfer web UI
  - EPUB Optimizer
  - Web settings UI/API (edit many device settings from browser)
  - WebSocket fast uploads
  - WebDAV handler
  - AP mode (hotspot) and STA mode (join existing Wi-Fi), both with QR helpers
  - Calibre wireless connect flow
  - OPDS browser with saved servers (up to 8), search, pagination, and direct download; hold Back for one second and release in a catalog to return to the main menu
  - OTA update checks and installs from GitHub releases

- **Customization**: dark mode, multiple themes (Classic, Lyra, Lyra Extended, RoundedRaff, and Zentalio on the Metalio E-Ink 4 Plus), sleep screen modes including transparent overlays, front/side button remapping, status bar controls, power-button behavior, refresh cadence, and more.

- **Localization**: 34 UI languages and counting, including CJK font fallback and RTL support.

- **SD card plugins**: install plugins for book catalogs, downloads, and tools in the device's web interface. Enable Plugins under Settings → Connectivity to show them on Home. On-device plugins use existing firmware screens and operations. JavaScript runs in a browser on your phone or computer, and its page must stay open while it works. Plugins follow [CrossPoint's reading-focused scope](SCOPE.md#out-of-scope). See the [plugin guide](docs/sd-plugins.md).

### Coming soon:

- More themes.

- Much more! stay tuned.

---

## USB-locked devices (Xteink Unlocker)

Some Xteink units purchased from third-party stores (e.g. AliExpress) ship with USB flashing locked from the factory.
If your device is locked, you will need to use the **Xteink Unlocker** tool available at
https://crosspointreader.com/#unlock-tool before you can flash CrossPoint.

**You do not need this tool if you bought your device directly from xteink.com.** Those units are not locked.

**Not sure if your device is locked?** Power it on, connect the USB-C cable, and try flashing via the web flasher first (see
[Install firmware](#install-firmware) below). If the browser's serial device picker does not show your device, try a different
USB port or browser before assuming the device is locked. Only reach for the unlocker if the device still doesn't appear.

> ### ⚠️ WARNING: READ THIS BEFORE USING THE UNLOCKER ⚠️
> 
> **The only officially supported firmwares in the unlock tool are CrossPoint and CrossInk.**
> 
> Flashing any other firmware on a USB-locked device may **permanently brick the device** or leave it **permanently
> stuck on that firmware with no recovery path**. Once USB flashing is re-locked, your only way back is via OTA, and if
> the firmware you flashed doesn't support OTA, **there is no way out**.

## Install firmware

### Web installer (recommended)

1. Connect your device to your computer via USB-C and wake/unlock the device
2. Go to https://crosspointreader.com/#flash-tools, select your device (X3, X4, Xteink X4Pro, Seeed reTerminal Sticky, or M5PaperMono), and choose an official CrossPoint release.

### Web installer (specific version)

1. Connect your device to your computer via USB-C and wake/unlock the device
2. Download the firmware file for your device from [Releases](https://github.com/crosspoint-reader/crosspoint-reader/releases), or compile yourself.
3. Go to https://crosspointreader.com/#flash-tools, select your device, click "Custom .bin" and upload the firmware file.

### Revert to Official Firmware

To revert to the official firmware, you can also flash the latest official firmware using https://crosspointreader.com/#flash-tools.

### Command line

1. Install [`esptool`](https://github.com/espressif/esptool):

```bash
pip install esptool
```

2. Download the firmware file for your device from the [releases page](https://github.com/crosspoint-reader/crosspoint-reader/releases).
3. Connect your device via USB-C.
4. Find the device port. On Linux, run `dmesg` after connecting. On macOS:

```bash
log stream --predicate 'subsystem == "com.apple.iokit"' --info
```

5. Flash an X3 or X4:

```bash
esptool.py --chip esp32c3 --port /dev/ttyACM0 --baud 921600 write_flash 0x10000 /path/to/firmware.bin
```

   Flash an Xteink X4Pro, Seeed reTerminal Sticky, or M5PaperMono:

```bash
esptool.py --chip esp32s3 --port /dev/ttyACM0 --baud 921600 write_flash 0x10000 /path/to/firmware.bin
```

### Manual

See [Development quick start](#development-quick-start) below.

---

## Custom SD-card fonts

On devices with external RAM enabled in CrossPoint, copy `.ttf`, `.otf`, or `.ttc` files to the SD card and select them as reader fonts. Put one file in `/fonts/` or `/.fonts/`, or put one family's files in a subfolder. See the [SD card font guide](./docs/sd-card-fonts.md) for the folder layout and styles.

On other devices, convert the font to `.cpfont` first. `.cpfont` files also work on devices with external RAM enabled and have better performance. No firmware reflash is needed to add fonts.

To make `.cpfont` files:

1. Go to https://crosspointreader.com/fonts and open the "SD-card font builder" form.
2. Upload up to four styles (regular, bold, italic, bold-italic), set the family name, point sizes, and Unicode range.
3. Download the generated `.cpfont` files.
4. Copy them to your SD card under `/fonts/YourFont/` (or `/.fonts/YourFont/` to hide the folder).
5. Select the font on the device from the font settings.

Conversion runs the firmware repo's `lib/EpdFont/scripts/fontconvert_sdcard.py` script unmodified, so output matches a local host build.

---

## Documentation

- [User Guide](./USER_GUIDE.md)
- [Web server usage](./docs/webserver.md)
- [Web server endpoints](./docs/webserver-endpoints.md)
- [Project scope](./SCOPE.md)
- [Contributing docs](./docs/contributing/README.md)
- [Touch and UI development](./docs/contributing/touch-and-ui.md) - how to build new screens on the FreeInkUI activity bases (UiListActivity and friends), plus build envs for the non-Xteink touch devices

---

## Development quick start

### Prerequisites

- [pioarduino PlatformIO Core](https://github.com/pioarduino/platformio-core) or [VS Code + pioarduino IDE](https://github.com/pioarduino/pioarduino-vscode-ide)
- Python 3.8+
- `clang-format` 21
- USB-C cable supporting data transfer

### Setup

```bash
git clone --recursive https://github.com/crosspoint-reader/crosspoint-reader
cd crosspoint-reader

# if cloned without --recursive:
git submodule update --init --recursive
```

### Nix/NixOS

Nix/NixOS users can enter the development shell with either `nix develop` (flakes) or `nix-shell`:

```bash
nix develop -f nix
# or
nix-shell nix
```

To flash a connected ESP32-C3 device, enable PlatformIO's udev rules in your NixOS configuration:

```nix
services.udev.packages = with pkgs; [ platformio-core.udev ];
```

After rebuilding the system configuration, reconnect the device or reload udev rules.

### Build / flash / monitor

```bash
pio run --target upload
```

### Contributor pre-PR checks

```bash
./bin/clang-format-fix
pio check -e default
pio run -e default
```

### Debugging

After flashing the new features, it’s recommended to capture detailed logs from the serial port.

First, make sure all required Python packages are installed:

```python
python3 -m pip install pyserial colorama matplotlib
```

After that run the script:

```sh
# For Linux
# This was tested on Debian and should work on most Linux systems.
python3 scripts/debugging_monitor.py

# For macOS
python3 scripts/debugging_monitor.py /dev/cu.usbmodem2101
```

Minor adjustments may be required for Windows.

---

## Internals

CrossPoint Reader is pretty aggressive about caching data down to the SD card to minimise RAM usage. The ESP32-C3 only has ~380KB of usable RAM, so we have to be careful. A lot of the decisions made in the design of the firmware were based on this constraint.

### Data caching

The first time chapters of a book are loaded, they are cached to the SD card. Subsequent loads are served from the
cache. This cache directory exists at `.crosspoint` on the SD card. The structure is as follows:

```text
.crosspoint/
├── epub_<hash>_<size>_<mtime>/ # one directory per book path and source identity
│   ├── progress.bin     # reading position (chapter, page, etc.)
│   ├── cover.bmp        # generated cover image
│   ├── book.bin         # metadata: title, author, spine, TOC
│   ├── css_rules.cache  # parsed CSS rule cache
│   ├── img_*            # rendered image cache files
│   └── sections/        # per-chapter layout cache
│       ├── 0.bin
│       ├── 1.bin
│       └── ...
├── settings.json        # device settings
├── state.json           # resume/runtime state
└── recent.json          # recent books list
```

CrossPoint 2.0.0 stores bookmarks and clippings outside the book cache, so they stay available after an upgrade. The first time CrossPoint uses a book after upgrading, it moves its older `epub_<hash>` cache to the new size-and-date key and keeps the reading position. Chapter layout is rebuilt once. Replacing a book outside CrossPoint selects a new cache when the file size or modification time changes.

To remove old caches, use **Clear Reading Cache** in reader settings. This clears all saved reading positions, but keeps bookmarks and clippings. Do not delete `/.crosspoint` to clear the cache. That folder also holds bookmarks, clippings, and device settings.

For more details on the internal file structures, see the [file formats document](./docs/file-formats.md).

---

## Contributing

Contributions are welcome. If you're new to the codebase, start with the [contributing docs](./docs/contributing/README.md). For things to work on, check the [ideas discussion board](https://github.com/crosspoint-reader/crosspoint-reader/discussions/categories/ideas) — leave a comment before starting so we don't duplicate effort.

Everyone here is a volunteer, so please be respectful and patient. For governance and community expectations, see [GOVERNANCE.md](./GOVERNANCE.md).

---

## Community forks

One of the best things about open source is that anyone can take the code in a different direction. If you need something outside CrossPoint's [scope](./SCOPE.md), check out the community forks:

- [CrossInk](https://github.com/uxjulia/CrossInk) — UX focused with minimal reading stats and broader customizations for the reading experience.

- [papyrix-reader](https://github.com/bigbag/papyrix-reader) — Adds FB2 and MD format support. Actively maintained with Arabic script support. Custom themes.

- [inx](https://github.com/obijuankenobiii/inx) — Completely reimagines the user interface with tabbed navigation.

- [Witch(hunt) Reader](https://github.com/jpirnay/witchhunt-reader) — More faithful CSS styling and background work for slightly snappier interaction. Weather information panel. Markdown support.

**Note:** Many of these features will make their way into CrossPoint over time. Each project chooses its own priorities and tradeoffs.

Want to build your own device? Be sure to check out the [Silkscreen](https://silkscreenreader.com) project or [OnePage Reader](https://github.com/MoveCall/onepage-reader).

---

CrossPoint Reader is **not affiliated with Xteink or any device manufacturer**.
