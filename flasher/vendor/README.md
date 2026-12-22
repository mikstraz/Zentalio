# Third-party code

| File | What it is | Licence |
| --- | --- | --- |
| `esptool-js-0.7.1.bundle.js` | [esptool-js](https://github.com/espressif/esptool-js) 0.7.1, the `bundle.js` file of the npm package, unchanged. It includes [pako](https://github.com/nodeca/pako) 2.1.0. | esptool-js: Apache-2.0 (`esptool-js-LICENSE.txt`). pako: MIT and Zlib (notice inside the bundle). |

SHA-256 of the bundle: `d6a4b0b7c9b747a7370cfa976164a962f56332d5faa7c3b45cdb95a2a8b1d456`

Version 0.7.0 is the first with the ESP32-S31. To update, replace the bundle with
`bundle.js` from a newer package, change `ESPTOOL_URL` in `../app.js`, and check
whether the workarounds described in `../README.md` are still needed.
