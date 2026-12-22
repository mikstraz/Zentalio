// Zentalio installer: writes the firmware to a Metalio E-Ink 4 Plus over Web Serial.
//
// firmware/manifest.json (made by scripts/make_flasher_bundle.py) lists, for each
// build, the parts to write as byte ranges of its factory image. NVS is not in the
// list, so the reader keeps what it stored there.

const ESPTOOL_URL = "./vendor/esptool-js-0.7.1.bundle.js";
const MANIFEST_URL = "firmware/manifest.json";
const FIRMWARE_DIR = "firmware/";
const RELEASES_URL = "https://github.com/mikstraz/Zentalio/releases";

const CHIP_NAME = "ESP32-S31";
// The chip's own USB Serial/JTAG port. It resets the chip into download mode
// by itself, so the reader needs no button press.
const USB_SERIAL_JTAG = { usbVendorId: 0x303a, usbProductId: 0x1001 };
// USB Serial/JTAG ignores the speed. Keeping one value avoids the speed change,
// which esptool-js 0.7.1 does by reopening the port (that can reset the chip).
const BAUD = 115200;

// ESP32-S31 registers, as in esptool (targets/esp32s31.py).
const LP_WDT = 0x20801000;
const WDT_CONFIG0 = LP_WDT + 0x0;
const WDT_WRITE_PROTECT = LP_WDT + 0x18;
const SWD_CONFIG = LP_WDT + 0x1c;
const SWD_WRITE_PROTECT = LP_WDT + 0x20;
const WDT_WRITE_KEY = 0x50d83aa1;
const SWD_AUTO_FEED = 1 << 18;
const LP_SYS_CTRL = 0x20700000 + 0x8;
const FORCE_DOWNLOAD_BOOT = 0x4;

const PART_LABELS = {
  bootloader: "the bootloader",
  "partition-table": "the layout",
  otadata: "the start-up record",
  app0: "Zentalio",
  voice: "the voices",
};

const RING_LENGTH = 339.292;
const LOG_LINES = 400;

const $ = (id) => document.getElementById(id);
const el = {
  reader: $("reader"),
  readerState: $("reader-state"),
  connectButton: $("connect-button"),
  changeButton: $("change-button"),
  choices: $("choices"),
  choicesLoading: $("choices-loading"),
  stage: $("stage"),
  installButton: $("install-button"),
  retryButton: $("retry-button"),
  allPortsButton: $("all-ports-button"),
  ring: $("ring"),
  percent: $("percent"),
  status: $("status"),
  unsupported: $("unsupported"),
  log: $("log"),
  manualCommand: $("manual-command"),
  downloads: $("downloads"),
  version: $("version"),
};

const NOT_CONNECTED = "Not connected. Click Connect, then choose the reader in the list that the browser opens.";
const NOT_CHOSEN =
  "No reader was chosen. If the list was empty, check that the reader is on, that the cable carries data, and that the USB Drive screen is closed.";

let manifest = null;
let busy = false;
// The serial port of the reader, or null. A page sees a USB device only after
// the user has chosen it once in the browser's list.
let reader = null;
let esptoolModule = null;
const downloads = new Map(); // firmware file name -> Promise<Uint8Array>

// ---- Small helpers ----------------------------------------------------------

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const nextFrame = () => new Promise((resolve) => requestAnimationFrame(() => setTimeout(resolve, 0)));
const megabytes = (bytes) => `${(bytes / 1048576).toFixed(1)} MB`;
const hex = (bytes) => Array.from(bytes, (byte) => byte.toString(16).padStart(2, "0")).join("");

async function sha256(data) {
  return hex(new Uint8Array(await crypto.subtle.digest("SHA-256", data)));
}

// MD5 as lower-case hex. The flasher stub reports MD5 of what it wrote, and
// Web Crypto has no MD5.
const MD5_SHIFTS = [7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21];
const MD5_SINES = Array.from({ length: 64 }, (_, i) => Math.floor(Math.abs(Math.sin(i + 1)) * 2 ** 32) >>> 0);

function md5(data) {
  const paddedLength = (((data.length + 8) >>> 6) + 1) << 6;
  const padded = new Uint8Array(paddedLength);
  padded.set(data);
  padded[data.length] = 0x80;
  const view = new DataView(padded.buffer);
  view.setUint32(paddedLength - 8, (data.length << 3) >>> 0, true);
  view.setUint32(paddedLength - 4, Math.floor(data.length / 2 ** 29), true);

  let a0 = 0x67452301;
  let b0 = 0xefcdab89;
  let c0 = 0x98badcfe;
  let d0 = 0x10325476;
  const words = new Uint32Array(16);
  for (let offset = 0; offset < paddedLength; offset += 64) {
    for (let i = 0; i < 16; i++) words[i] = view.getUint32(offset + i * 4, true);
    let a = a0;
    let b = b0;
    let c = c0;
    let d = d0;
    for (let i = 0; i < 64; i++) {
      let f;
      let g;
      if (i < 16) {
        f = (b & c) | (~b & d);
        g = i;
      } else if (i < 32) {
        f = (d & b) | (~d & c);
        g = (5 * i + 1) & 15;
      } else if (i < 48) {
        f = b ^ c ^ d;
        g = (3 * i + 5) & 15;
      } else {
        f = c ^ (b | ~d);
        g = (7 * i) & 15;
      }
      const sum = (a + f + MD5_SINES[i] + words[g]) | 0;
      const shift = MD5_SHIFTS[((i >> 4) << 2) | (i & 3)];
      a = d;
      d = c;
      c = b;
      b = (b + ((sum << shift) | (sum >>> (32 - shift)))) | 0;
    }
    a0 = (a0 + a) | 0;
    b0 = (b0 + b) | 0;
    c0 = (c0 + c) | 0;
    d0 = (d0 + d) | 0;
  }
  const digest = new DataView(new ArrayBuffer(16));
  [a0, b0, c0, d0].forEach((word, i) => digest.setUint32(i * 4, word >>> 0, true));
  return hex(new Uint8Array(digest.buffer));
}

// ---- Log --------------------------------------------------------------------

const logLines = [""];
let logPaintQueued = false;

function log(text, newline = true) {
  const pieces = String(text).replace(/\r/g, "").split("\n");
  logLines[logLines.length - 1] += pieces[0];
  for (const piece of pieces.slice(1)) logLines.push(piece);
  if (newline) logLines.push("");
  if (logLines.length > LOG_LINES) logLines.splice(0, logLines.length - LOG_LINES);
  if (logPaintQueued) return;
  logPaintQueued = true;
  requestAnimationFrame(() => {
    logPaintQueued = false;
    el.log.textContent = logLines.join("\n");
    el.log.scrollTop = el.log.scrollHeight;
  });
}

// What esptool-js writes its progress to.
const terminal = {
  clean() {},
  writeLine: (text) => log(text),
  write: (text) => log(text, false),
};

// ---- Stage ------------------------------------------------------------------

function setState(state) {
  el.stage.dataset.state = state;
  el.retryButton.hidden = state !== "error";
  if (state !== "error") el.allPortsButton.hidden = true;
  for (const input of el.choices.querySelectorAll("input")) input.disabled = state === "working";
  el.connectButton.disabled = state === "working";
  el.changeButton.disabled = state === "working";
}

function setStatus(text) {
  el.status.textContent = text;
}

function setProgress(fraction) {
  const clamped = Math.min(1, Math.max(0, fraction));
  el.ring.style.strokeDashoffset = String(RING_LENGTH * (1 - clamped));
  el.percent.textContent = String(Math.floor(clamped * 100));
}

// ---- Firmware list ----------------------------------------------------------

function selectedBuild() {
  const checked = el.choices.querySelector("input:checked");
  return manifest.builds.find((build) => build.id === checked?.value) ?? manifest.builds[0];
}

function span(className, text) {
  const node = document.createElement("span");
  node.className = className;
  node.textContent = text;
  return node;
}

function renderChoices() {
  el.choices.replaceChildren();
  const preferred = manifest.builds.find((build) => build.recommended) ?? manifest.builds[0];
  for (const build of manifest.builds) {
    const label = document.createElement("label");
    label.className = "choice";

    const input = document.createElement("input");
    input.type = "radio";
    input.name = "build";
    input.value = build.id;
    input.checked = build === preferred;
    input.addEventListener("change", renderManual);

    const name = span("choice-name", build.title);
    if (build.recommended) name.append(" ", span("choice-mark", "Recommended"));

    label.append(
      input,
      name,
      span("choice-note", build.description),
      span("choice-meta", `Version ${build.version} · ${megabytes(build.factory.size)}`),
    );
    el.choices.append(label);
  }
}

function renderManual() {
  const chosen = selectedBuild();
  el.manualCommand.textContent = `esptool --chip esp32s31 --port PORT write-flash 0x0 ${chosen.factory.file}`;

  el.downloads.replaceChildren();
  for (const build of manifest.builds) {
    const item = document.createElement("li");
    const link = document.createElement("a");
    link.href = FIRMWARE_DIR + build.factory.file;
    link.download = build.factory.file;
    link.textContent = build.factory.file;
    const checksum = document.createElement("small");
    checksum.textContent = `SHA-256 ${build.factory.sha256}`;
    item.append(link, ` · ${build.title} · ${megabytes(build.factory.size)}`, checksum);
    el.downloads.append(item);
  }
}

function validManifest(data) {
  return (
    Array.isArray(data?.builds) &&
    data.builds.length > 0 &&
    data.builds.every(
      (build) =>
        build.id &&
        build.title &&
        build.factory?.file &&
        Array.isArray(build.parts) &&
        build.parts.length > 0 &&
        build.parts.every(
          (part) => part.file && Number.isInteger(part.offset) && Number.isInteger(part.size) && part.sha256,
        ),
    )
  );
}

async function loadManifest() {
  try {
    const response = await fetch(MANIFEST_URL, { cache: "no-cache" });
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    const data = await response.json();
    if (!validManifest(data)) throw new Error("unexpected content");
    manifest = data;
  } catch (error) {
    log(`Firmware list: ${error.message}`);
    const releases = document.createElement("a");
    releases.href = RELEASES_URL;
    releases.textContent = "releases page";
    el.choicesLoading.replaceChildren(
      "The firmware list could not be loaded. Reload this page, or get the zentalio factory.bin files from the ",
      releases,
      ".",
    );
    return;
  }
  renderChoices();
  renderManual();
  el.version.textContent = `${manifest.name} ${manifest.version}`;
  el.installButton.disabled = !("serial" in navigator);
}

// ---- Download ---------------------------------------------------------------

async function fetchFile(name, expectedSize, onProgress) {
  const response = await fetch(FIRMWARE_DIR + name);
  if (!response.ok) throw new InstallError("download", `HTTP ${response.status} for ${name}`);
  if (!response.body) return new Uint8Array(await response.arrayBuffer());
  const reader = response.body.getReader();
  const chunks = [];
  let received = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    chunks.push(value);
    received += value.length;
    onProgress(Math.min(1, received / expectedSize));
  }
  const data = new Uint8Array(received);
  let position = 0;
  for (const chunk of chunks) {
    data.set(chunk, position);
    position += chunk.length;
  }
  return data;
}

// The build's parts as { name, offset, data }, checked against the manifest.
async function loadParts(build, onProgress) {
  const name = build.factory.file;
  if (!downloads.has(name)) {
    const download = (async () => {
      const data = await fetchFile(name, build.factory.size, onProgress);
      if (data.length !== build.factory.size || (await sha256(data)) !== build.factory.sha256) {
        throw new InstallError("download", `${name} does not match its checksum`);
      }
      return data;
    })();
    downloads.set(name, download);
    download.catch(() => downloads.delete(name)); // fetch again on the next try
  }
  const image = await downloads.get(name);

  const parts = [];
  for (const part of build.parts) {
    if (part.file !== name) throw new InstallError("download", `${part.name} is not in ${name}`);
    const data = image.subarray(part.offset, part.offset + part.size);
    if (data.length !== part.size || (await sha256(data)) !== part.sha256) {
      throw new InstallError("download", `${part.name} does not match its checksum`);
    }
    parts.push({ name: part.name, offset: part.offset, data });
  }
  return parts;
}

// ---- Reader -----------------------------------------------------------------

function isUsbSerialJtag(port) {
  const info = port.getInfo?.() ?? {};
  return info.usbVendorId === USB_SERIAL_JTAG.usbVendorId && info.usbProductId === USB_SERIAL_JTAG.usbProductId;
}

function showReader() {
  const connected = reader !== null;
  el.reader.dataset.state = connected ? "connected" : "none";
  el.readerState.textContent = connected ? "Reader connected." : NOT_CONNECTED;
  el.connectButton.hidden = connected;
  el.changeButton.hidden = !connected;
  el.installButton.textContent = connected ? "Install" : "Connect and install";
}

// Looks among the ports this page may use. `gone` is a port that has just been
// unplugged: the browser's list may still hold it.
async function findReader(gone = null) {
  let ports = [];
  try {
    ports = (await navigator.serial.getPorts()).filter((port) => port !== gone);
  } catch (error) {
    log(`Ports not listed: ${error.message}`);
  }
  if (!ports.includes(reader)) reader = ports.find(isUsbSerialJtag) ?? null;
  showReader();
}

// Opens the browser's list. False when nothing was chosen; the reader chosen
// before then stays.
async function chooseReader({ allPorts = false } = {}) {
  try {
    reader = await navigator.serial.requestPort(allPorts ? {} : { filters: [USB_SERIAL_JTAG] });
  } catch (error) {
    log(`No port: ${error.message}`);
    return false;
  }
  showReader();
  return true;
}

async function connectReader() {
  if (busy) return;
  if (!(await chooseReader()) && !reader) el.readerState.textContent = NOT_CHOSEN;
}

// ---- Install ----------------------------------------------------------------

class InstallError extends Error {
  constructor(kind, detail) {
    super(detail);
    this.kind = kind;
  }
}

function isWrongChip(error) {
  return (
    (error instanceof InstallError && error.kind === "wrong-chip") ||
    /Unexpected chip/i.test(String(error?.message ?? error))
  );
}

function requireChip(loader) {
  const found = loader.chip?.CHIP_NAME ?? "unknown";
  if (found !== CHIP_NAME) throw new InstallError("wrong-chip", found);
}

// Over USB Serial/JTAG the boot ROM leaves the RTC watchdog and the super
// watchdog running, and either can reset the chip in the middle of a write.
// esptool does this in its S31 target; esptool-js 0.7.1 does not yet.
async function quietWatchdogs(loader, port) {
  if (!isUsbSerialJtag(port) || loader.IS_STUB || loader.syncStubDetected || loader.secureDownloadMode) return;
  try {
    await loader.writeReg(WDT_WRITE_PROTECT, WDT_WRITE_KEY);
    await loader.writeReg(WDT_CONFIG0, 0);
    await loader.writeReg(WDT_WRITE_PROTECT, 0);

    await loader.writeReg(SWD_WRITE_PROTECT, WDT_WRITE_KEY);
    const config = await loader.readReg(SWD_CONFIG);
    await loader.writeReg(SWD_CONFIG, (config | SWD_AUTO_FEED) >>> 0);
    await loader.writeReg(SWD_WRITE_PROTECT, 0);
    log("Watchdogs quieted.");
  } catch (error) {
    log(`Could not quiet the watchdogs (${error.message}); going on.`);
  }
}

// Reset into download mode, identify the chip, and start the flasher stub.
async function connect(loader, port) {
  if (typeof loader.detectChip === "function" && typeof loader.runStub === "function") {
    await loader.detectChip();
    requireChip(loader);
    if (typeof loader.chip.postConnect === "function") await loader.chip.postConnect(loader);
    await quietWatchdogs(loader, port);
    await loader.runStub();
  } else {
    await loader.main();
    requireChip(loader);
    await quietWatchdogs(loader, port);
  }
  try {
    const flashId = await loader.readFlashId();
    log(`Flash ID: ${flashId.toString(16)}`);
  } catch (error) {
    log(`Flash ID not read: ${error.message}`);
  }
}

async function restart(loader, transport) {
  try {
    // A USB Serial/JTAG reset is a core reset only: without this the chip
    // would come back in download mode.
    await loader.writeReg(LP_SYS_CTRL, 0, FORCE_DOWNLOAD_BOOT);
  } catch (error) {
    log(`Download-mode flag not cleared: ${error.message}`);
  }
  log("Resetting the reader.");
  await transport.setDTR(false);
  await transport.setRTS(true);
  await sleep(100);
  await transport.setRTS(false);
}

function explain(error, phase, lost) {
  const kind = error instanceof InstallError ? error.kind : null;
  const message = String(error?.message ?? error);

  if (kind === "download") {
    return "The firmware could not be downloaded completely. Nothing was written to the reader. Check your connection and try again.";
  }
  if (isWrongChip(error)) {
    const found = kind === "wrong-chip" ? ` (it answered as ${message})` : "";
    return `This device is not a Metalio E-Ink 4 Plus${found}. Nothing was written to it.`;
  }
  if (phase === "write" || phase === "check") {
    if (lost) {
      return "The connection was lost while writing. It is safe to try again: the part of the reader that receives firmware cannot be damaged by this. Check the cable, then try again.";
    }
    if (/MD5/i.test(message)) {
      return "The reader's memory does not match what was sent. It is safe to try again.";
    }
    return "Writing stopped before the end. It is safe to try again: the part of the reader that receives firmware cannot be damaged by this.";
  }
  if (phase === "open" && /Failed to open|already open|Access denied|permission/i.test(message)) {
    return "The port could not be opened. Close any other program that uses it. On Linux, the browser may not be allowed to open it: see \"If the reader is not found\" below.";
  }
  if (phase === "open") {
    return "The reader did not answer. Check that it is on (the cable alone does not turn it on) and that the USB Drive screen is closed, then try again.";
  }
  if (phase === "restart") {
    return "The firmware is written, but the reader did not restart. Press its power button.";
  }
  return "Something went wrong before writing started. Nothing was written to the reader. Try again.";
}

async function install({ allPorts = false } = {}) {
  if (busy || !manifest) return;
  busy = true;
  const build = selectedBuild();
  setState("working");
  setProgress(0);
  setStatus("");
  log(`\nInstalling ${build.title}, version ${build.version}.`);

  // Start the download while the list is open; a cancelled list keeps it.
  let downloaded = 0;
  const partsPromise = loadParts(build, (fraction) => {
    downloaded = fraction;
  });
  partsPromise.catch(() => {});

  // A reader connected before is used as it is.
  if (allPorts || !reader) {
    setStatus("Choose your reader in the list that opens.");
    if (!(await chooseReader({ allPorts }))) {
      busy = false;
      setState("error");
      el.allPortsButton.hidden = allPorts;
      setStatus(NOT_CHOSEN);
      return;
    }
  }
  const port = reader;

  let phase = "download";
  let lost = false;
  let transport = null;
  let wakeLock = null;
  const onDisconnect = () => {
    lost = true;
  };
  port.addEventListener("disconnect", onDisconnect);

  try {
    wakeLock = await navigator.wakeLock?.request("screen").catch(() => null);

    const showDownload = setInterval(() => {
      if (phase === "download") setStatus(`Fetching the firmware… ${Math.floor(downloaded * 100)}%`);
    }, 250);
    let parts;
    try {
      parts = await partsPromise;
    } finally {
      clearInterval(showDownload);
    }

    phase = "load";
    setStatus("Connecting to the reader…");
    esptoolModule ??= await import(ESPTOOL_URL);
    const { ESPLoader, Transport } = esptoolModule;
    phase = "open";
    transport = new Transport(port, false);
    transport.setDeviceLostCallback?.(() => {
      lost = true;
    });
    const loader = new ESPLoader({
      transport,
      baudrate: BAUD,
      romBaudrate: BAUD,
      terminal,
      serialOptions: { bufferSize: 65536 },
    });
    // esptool-js opens the port inside its first call, so "open" covers both
    // until the chip has answered.
    await connect(loader, port);

    // A part the reader already holds is not written again. An update then
    // takes as long as the changed part alone, and the voices stay in place.
    phase = "compare";
    setStatus("Looking at what is on the reader…");
    const needed = [];
    for (const part of parts) {
      const label = PART_LABELS[part.name] ?? part.name;
      let same = false;
      try {
        const onReader = await loader.flashMd5sum(part.offset, part.data.length);
        same = String(onReader).toLowerCase() === md5(part.data).toLowerCase();
      } catch (error) {
        // No answer to the comparison: write the part, which is always right.
        log(`${label}: could not be compared (${error?.message ?? error})`);
      }
      log(`${label}: ${same ? "already on the reader" : "to write"}`);
      if (!same) needed.push(part);
    }
    const totalBytes = needed.reduce((sum, part) => sum + part.data.length, 0);

    let writtenBefore = 0;
    for (const part of needed) {
      const label = PART_LABELS[part.name] ?? part.name;
      phase = "write";
      setStatus(`Writing ${label}…`);
      // Compressing a large part blocks this thread: paint the status first.
      await nextFrame();
      await loader.writeFlash({
        fileArray: [{ data: part.data, address: part.offset }],
        flashMode: "keep",
        flashFreq: "keep",
        flashSize: "keep",
        eraseAll: false,
        compress: true,
        reportProgress: (_index, written, total) => {
          setProgress((writtenBefore + part.data.length * (total ? written / total : 1)) / totalBytes);
          if (written >= total && phase === "write") {
            phase = "check";
            setStatus(`Checking ${label}…`);
          }
        },
        // With this, writeFlash compares the MD5 of the flash with the part.
        calculateMD5Hash: (image) => md5(image),
      });
      writtenBefore += part.data.length;
      setProgress(writtenBefore / totalBytes);
    }

    phase = "restart";
    setStatus("Restarting the reader…");
    await restart(loader, transport);

    setProgress(1);
    setState("done");
    const restartNote = "The reader restarts by itself. If its screen stays still, press the power button.";
    if (needed.length === 0) {
      setStatus(`This version is already on the reader, so nothing was written. ${restartNote}`);
    } else if (needed.length < parts.length) {
      setStatus(`Done. Only what changed was written. ${restartNote}`);
    } else {
      setStatus(`Done. ${restartNote}`);
    }
    log("Finished.");
  } catch (error) {
    log(`Stopped (${phase}): ${error?.name ?? "Error"}: ${error?.message ?? error}`);
    // A port whose device has gone has no readable stream any more.
    lost ||= transport !== null && phase !== "open" && !port.readable;
    setState("error");
    setStatus(explain(error, phase, lost));
    if (isWrongChip(error)) {
      // Another device was chosen: the next try asks again.
      reader = null;
      showReader();
    }
  } finally {
    port.removeEventListener("disconnect", onDisconnect);
    if (transport) {
      try {
        await transport.disconnect();
      } catch (error) {
        log(`Port not closed cleanly: ${error.message}`);
      }
    }
    await wakeLock?.release().catch(() => {});
    busy = false;
  }
}

// ---- Page -------------------------------------------------------------------

// A screenshot that is not there yet leaves no gap and no broken-image icon.
function showLoadedFigures() {
  const gallery = document.querySelector(".gallery");
  if (!gallery) return;
  const update = () => {
    gallery.hidden = !gallery.querySelector("figure:not([hidden])");
  };
  for (const figure of gallery.querySelectorAll("figure")) {
    const image = figure.querySelector("img");
    const settle = () => {
      figure.hidden = image.naturalWidth === 0;
      update();
    };
    if (image.complete) {
      settle();
    } else {
      figure.hidden = true;
      image.addEventListener("load", settle, { once: true });
      image.addEventListener("error", settle, { once: true });
    }
  }
  update();
}

// A link to a folded note opens it.
function openLinkedNote() {
  const target = location.hash ? document.getElementById(location.hash.slice(1)) : null;
  if (target instanceof HTMLDetailsElement) target.open = true;
}

el.connectButton.addEventListener("click", connectReader);
el.changeButton.addEventListener("click", connectReader);
el.installButton.addEventListener("click", () => install());
el.retryButton.addEventListener("click", () => install());
el.allPortsButton.addEventListener("click", () => install({ allPorts: true }));
window.addEventListener("beforeunload", (event) => {
  if (!busy) return;
  event.preventDefault();
  event.returnValue = "";
});

for (const link of document.querySelectorAll('a[href^="#"]')) {
  link.addEventListener("click", () => setTimeout(openLinkedNote, 0));
}
window.addEventListener("hashchange", openLinkedNote);
openLinkedNote();

showLoadedFigures();
if ("serial" in navigator) {
  el.reader.hidden = false;
  // These fire for a reader that this page may use, when it is plugged in or out.
  navigator.serial.addEventListener("connect", () => findReader());
  navigator.serial.addEventListener("disconnect", (event) => findReader(event.target));
  findReader();
} else {
  el.unsupported.hidden = false;
  el.stage.hidden = true;
}
loadManifest();
