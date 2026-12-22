#!/usr/bin/env python3
"""Prepare the firmware files and manifest for the web installer (flasher/).

For each Metalio E-Ink4-Plus build, the merged ``firmware.factory.bin`` is copied
into the output folder, and ``manifest.json`` lists the parts of it that the
installer writes: bootloader, partition table, otadata, application and voice
data. The parts are byte ranges of the factory image, because the image is made
to be written at address 0, so a part's flash address is also its position in
the file. NVS and blank partitions are left out, so the reader keeps what it
stored there.

Run it after the firmware builds:

    python3 scripts/make_flasher_bundle.py
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import sys


PROJECT_DIR = Path(__file__).resolve().parent.parent

CHIP_NAME = "ESP32-S31"
CHIP_ID = 32  # image header chip id of the ESP32-S31
BOOTLOADER_OFFSET = 0x2000
PARTITION_TABLE_OFFSET = 0x8000
PARTITION_TABLE_SIZE = 0x1000  # one flash sector; the table itself is 0xC00
FLASH_SIZE = 16 * 1024 * 1024

BUILDS = (
    {
        "id": "read-aloud",
        "env": "metalio_eink4_plus_tts",
        "title": "With read aloud",
        "description": "Two natural voices that read your book aloud, with no connection. "
        "Later updates are installed from this page.",
        "recommended": True,
    },
    {
        "id": "standard",
        "env": "metalio_eink4_plus-gh_release",
        "title": "Without read aloud",
        "description": "Everything except the voices and the meditation timer's sound. "
        "It can update itself over Wi-Fi.",
        "recommended": False,
    },
)

IMAGE_MAGIC = 0xE9
IMAGE_HEADER_SIZE = 24
PARTITION_MAGIC = b"\xaa\x50"
PARTITION_MD5_MAGIC = b"\xeb\xeb"
TYPE_APP = 0x00
TYPE_DATA = 0x01
SUBTYPE_DATA_OTA = 0x00
SUBTYPE_DATA_NVS = 0x02
SUBTYPE_DATA_NVS_KEYS = 0x04


class BundleError(Exception):
    pass


def firmware_version() -> str:
    """The ``version`` value of the ``[crosspoint]`` section in platformio.ini."""
    section = None
    for line in (PROJECT_DIR / "platformio.ini").read_text(encoding="utf-8").splitlines():
        header = re.match(r"\s*\[([^\]]+)\]", line)
        if header:
            section = header.group(1).strip()
            continue
        value = re.match(r"\s*version\s*=\s*(\S+)", line)
        if section == "crosspoint" and value:
            return value.group(1)
    raise BundleError("platformio.ini has no [crosspoint] version")


def image_length(blob: bytes, start: int) -> int:
    """Length of the ESP application or bootloader image that starts at ``start``."""
    if start + IMAGE_HEADER_SIZE > len(blob) or blob[start] != IMAGE_MAGIC:
        raise BundleError(f"no firmware image at {start:#x}")
    segments = blob[start + 1]
    position = start + IMAGE_HEADER_SIZE
    for _ in range(segments):
        if position + 8 > len(blob):
            raise BundleError(f"image at {start:#x} is cut short")
        position += 8 + struct.unpack_from("<I", blob, position + 4)[0]
    # Zero padding, then one checksum byte, end on a 16-byte boundary.
    length = (position - start + 16) & ~15
    hash_appended = blob[start + 23] == 1
    if hash_appended:
        length += 32
    if start + length > len(blob):
        raise BundleError(f"image at {start:#x} is cut short")
    if hash_appended:
        body = blob[start : start + length - 32]
        if hashlib.sha256(body).digest() != blob[start + length - 32 : start + length]:
            raise BundleError(f"image at {start:#x} fails its own SHA-256 check")
    return length


def image_chip_id(blob: bytes, start: int) -> int:
    return struct.unpack_from("<H", blob, start + 12)[0]


def read_partitions(blob: bytes) -> list[dict]:
    """The entries of the partition table inside a merged image."""
    table = blob[PARTITION_TABLE_OFFSET : PARTITION_TABLE_OFFSET + PARTITION_TABLE_SIZE]
    partitions = []
    for position in range(0, len(table) - 31, 32):
        entry = table[position : position + 32]
        if entry[:2] == PARTITION_MD5_MAGIC:
            if hashlib.md5(table[:position]).digest() != entry[16:32]:
                raise BundleError("the partition table fails its MD5 check")
            break
        if entry[:2] != PARTITION_MAGIC:
            break
        kind, subtype, offset, size = struct.unpack_from("<BBII", entry, 2)
        name = entry[12:28].split(b"\0", 1)[0].decode("ascii")
        partitions.append({"name": name, "type": kind, "subtype": subtype, "offset": offset, "size": size})
    if not partitions:
        raise BundleError("no partition table at 0x8000")
    return partitions


def is_blank(data: bytes) -> bool:
    return not data.strip(b"\xff")


def choose_parts(blob: bytes) -> list[dict]:
    """The byte ranges of a merged image that the installer writes."""
    if image_chip_id(blob, BOOTLOADER_OFFSET) != CHIP_ID:
        raise BundleError(
            f"the bootloader is for chip id {image_chip_id(blob, BOOTLOADER_OFFSET)}, "
            f"not {CHIP_ID} ({CHIP_NAME})"
        )
    if not is_blank(blob[:BOOTLOADER_OFFSET]):
        raise BundleError("data before the bootloader: not a merged image for this chip")

    bootloader_size = image_length(blob, BOOTLOADER_OFFSET)
    if BOOTLOADER_OFFSET + bootloader_size > PARTITION_TABLE_OFFSET:
        raise BundleError("the bootloader runs into the partition table")
    parts = [
        {"name": "bootloader", "offset": BOOTLOADER_OFFSET, "size": bootloader_size},
        {"name": "partition-table", "offset": PARTITION_TABLE_OFFSET, "size": PARTITION_TABLE_SIZE},
    ]

    for partition in read_partitions(blob):
        offset, size = partition["offset"], partition["size"]
        if offset + size > FLASH_SIZE:
            raise BundleError(f"partition {partition['name']} does not fit in the flash")
        present = blob[offset : offset + size]
        kind, subtype = partition["type"], partition["subtype"]
        if kind == TYPE_DATA and subtype in (SUBTYPE_DATA_NVS, SUBTYPE_DATA_NVS_KEYS):
            continue  # the reader's own storage
        if kind == TYPE_DATA and subtype == SUBTYPE_DATA_OTA:
            # Written even when blank: otadata from an earlier firmware could
            # select a slot that this image does not fill.
            if len(present) != size:
                raise BundleError("the image ends inside otadata")
            parts.append({"name": partition["name"], "offset": offset, "size": size})
            continue
        if is_blank(present):
            continue
        if kind == TYPE_APP:
            if image_chip_id(blob, offset) != CHIP_ID:
                raise BundleError(f"the application in {partition['name']} is for another chip")
            used = image_length(blob, offset)
            if not is_blank(present[used:]):
                raise BundleError(f"unexpected data after the application in {partition['name']}")
        else:
            # Trailing 0xFF is what erased flash holds, so it need not be sent.
            # The installer pads the last word with 0xFF when it writes.
            used = len(present.rstrip(b"\xff"))
        if used > size:
            raise BundleError(f"the content of {partition['name']} is larger than the partition")
        if offset + used > len(blob):
            raise BundleError(f"the image ends inside {partition['name']}")
        parts.append({"name": partition["name"], "offset": offset, "size": used})

    parts.sort(key=lambda part: part["offset"])
    for before, after in zip(parts, parts[1:]):
        if before["offset"] + before["size"] > after["offset"]:
            raise BundleError(f"{before['name']} overlaps {after['name']}")
    return parts


def bundle_build(build: dict, build_dir: Path, out_dir: Path, version: str) -> dict:
    source = build_dir / build["env"] / "firmware.factory.bin"
    if not source.is_file():
        raise BundleError(f"{source} is missing: build {build['env']} first")
    blob = source.read_bytes()
    parts = choose_parts(blob)

    # Not "crosspoint-<tag>-<device>.bin": the reader's own updater looks for
    # that name among the release files, and a factory image is not an update.
    file_name = f"zentalio-{version}-{build['id']}-factory.bin"
    shutil.copyfile(source, out_dir / file_name)

    for part in parts:
        data = blob[part["offset"] : part["offset"] + part["size"]]
        part["file"] = file_name
        part["sha256"] = hashlib.sha256(data).hexdigest()

    built = datetime.fromtimestamp(source.stat().st_mtime, tz=timezone.utc)
    return {
        "id": build["id"],
        "title": build["title"],
        "description": build["description"],
        "recommended": build["recommended"],
        "version": version,
        "built": built.strftime("%Y-%m-%dT%H:%M:%SZ"),
        "parts": parts,
        "totalBytes": sum(part["size"] for part in parts),
        "factory": {
            "file": file_name,
            "size": len(blob),
            "sha256": hashlib.sha256(blob).hexdigest(),
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n", 1)[0])
    parser.add_argument("--build-dir", type=Path, default=PROJECT_DIR / ".pio" / "build")
    parser.add_argument("--out", type=Path, default=PROJECT_DIR / "flasher" / "firmware")
    args = parser.parse_args()

    try:
        version = firmware_version()
        args.out.mkdir(parents=True, exist_ok=True)
        # Files from an earlier run, for example of another version. The manifest goes
        # too: after an error the folder must not list images that are not there.
        for old in args.out.glob("zentalio-*-factory.bin"):
            old.unlink()
        (args.out / "manifest.json").unlink(missing_ok=True)
        builds = [bundle_build(build, args.build_dir, args.out, version) for build in BUILDS]
    except BundleError as error:
        print(f"make_flasher_bundle: {error}", file=sys.stderr)
        return 1

    manifest = {
        "name": "Zentalio",
        "version": version,
        "device": "Metalio E-Ink 4 Plus",
        "chip": CHIP_NAME,
        "builds": builds,
    }
    (args.out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    for build in builds:
        print(f"{build['title']}: {build['factory']['file']} ({build['factory']['size']:,} bytes)")
        for part in build["parts"]:
            print(f"  {part['offset']:#010x}  {part['size']:>10,}  {part['name']}")
        print(f"  written by the installer: {build['totalBytes']:,} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
