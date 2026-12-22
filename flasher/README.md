# Zentalio web installer

A static page that writes Zentalio to a Metalio E-Ink 4 Plus from Chrome or Edge,
over Web Serial. There is no build step and no server code.

| Path | Purpose |
| --- | --- |
| `index.html`, `style.css`, `app.js` | The page. |
| `assets/`, `fonts/` | Logo, screenshots from the desktop simulator and the Poppins font (SIL Open Font License, `fonts/OFL.txt`). |
| `vendor/` | esptool-js, which speaks the chip's flashing protocol. See `vendor/README.md`. |
| `firmware/` | The firmware images and `manifest.json`. Made by a script, see below. |

## Add the firmware

Build the two firmware variants, then run the bundle script from the repository root:

```sh
pio run -e metalio_eink4_plus_tts
pio run -e metalio_eink4_plus-gh_release
python3 scripts/make_flasher_bundle.py
```

The script copies each `firmware.factory.bin` into `firmware/` and writes
`manifest.json`. The manifest lists the parts the page writes (bootloader,
partition table, otadata, application, voice data) as byte ranges of the factory
image, each with a SHA-256. NVS and empty partitions are not listed, so the
reader keeps what it stored there. Run the script again after every build.

## Try it

Web Serial works only on `https://` pages and on `localhost`:

```sh
python3 -m http.server 8000 --bind 127.0.0.1 --directory flasher
```

Then open <http://localhost:8000/> in Chrome or Edge. On Linux, the browser may
not be allowed to open the serial port: the page's "If the reader is not found"
note gives the udev rule that allows it.

## Publish it

Copy this folder, with `firmware/` filled, to any static host. The page fetches the
firmware from its own folder: release downloads on GitHub do not allow that from
a browser.

## How it writes

1. The browser lists USB device `303A:1001`, the chip's own USB Serial/JTAG port.
   That port resets the chip into download mode by itself. A page sees the port
   only after the user has chosen it once. From then on the page shows the
   reader as connected, and follows it when it is unplugged or plugged in.
2. esptool-js identifies the chip. Anything but an ESP32-S31 is refused before a
   single byte is written.
3. The page asks the chip for the MD5 of each part's range of flash and
   compares it with the part. A part that is already there is not written, so
   an update usually writes the application only and leaves the voice data. A
   part that cannot be compared is written.
4. Each remaining part is written compressed, and the flash is then checked
   against the part with MD5.
5. The reader is reset, also when nothing had to be written.

esptool-js 0.7.1 does not yet do three things that esptool does for this chip, so
`app.js` does them itself, with the register values of esptool's
`targets/esp32s31.py`:

- It turns off the RTC watchdog and sets the super watchdog to feed itself before
  the flasher stub is loaded. Over USB Serial/JTAG these keep running and can
  reset the chip in the middle of a write.
- It clears the "force download boot" flag before the reset, so that the chip
  starts the firmware and not download mode again.
- It resets by raising and releasing RTS itself.

It also keeps the serial speed at 115200, because 0.7.1 changes speed by
reopening the port, which can reset the chip. USB Serial/JTAG ignores the speed.

This flow is checked against a simulated boot loader in a headless browser.
Version 2.1.2 was installed with it on a real reader once. The compare step of
point 3 is newer than that install and has run against the simulated boot loader
only. The "Install by
hand" note on the page gives the esptool command that does the same job.
