"""Pack the read-aloud voice data into an image for the flash `voice` partition.

PlatformIO pre-script for TTS builds. Downloads the pinned Inflect Atom v3
files (Apache-2.0) once, checks their SHA-256, writes $BUILD_DIR/voice.bin in
the layout src/tts/VoiceFs.c reads, and adds it to FLASH_EXTRA_IMAGES, so
`pio run -t upload` and firmware.factory.bin both carry it.

Set CROSSPOINT_VOICE_DATA_DIR to use files already downloaded there.
"""

import csv
import hashlib
import os
import struct
import urllib.request

Import("env")  # noqa: F821 (provided by PlatformIO)

REPO = "remixerdec/Inflect-Atom-v3-GGUF"
REVISION = "5cf3c2807b82f302ea9c7f4dc1501d0410469852"
# (name on the device, file in the repository, size, SHA-256)
FILES = (
    ("atom.gguf", "inflect_atom_v3_q4_0.gguf", 242944,
     "231ed3c681947168ee7d567d5c67cc97499f5bcfc3d14730db18284e40f9c22a"),
    ("lexicon.alx", "lexicon.alx", 8254575,
     "f2cc8df1ef9c3960c8e53d36d6081ded60e331cf851a3d9f2d7a22b52bc75999"),
)

# Must match src/tts/VoiceFs.c.
MAGIC = b"CPVOICE1"
TABLE_BYTES = 4096
MAX_FILES = 8
NAME_BYTES = 24
ALIGN = 4096


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def fetch(cache_dir, repo_name, size, sha):
    path = os.path.join(cache_dir, repo_name)
    if os.path.isfile(path) and os.path.getsize(path) == size and sha256_of(path) == sha:
        return path
    url = "https://huggingface.co/%s/resolve/%s/%s" % (REPO, REVISION, repo_name)
    print("Voice data: downloading %s" % url)
    partial = path + ".part"
    with urllib.request.urlopen(url, timeout=60) as response, open(partial, "wb") as out:
        for block in iter(lambda: response.read(1 << 20), b""):
            out.write(block)
    if os.path.getsize(partial) != size or sha256_of(partial) != sha:
        os.remove(partial)
        raise RuntimeError("Voice data: %s does not match its pinned SHA-256" % repo_name)
    os.replace(partial, path)
    return path


def voice_partition(project_dir):
    table = env.GetProjectOption("board_build.partitions")  # noqa: F821
    with open(os.path.join(project_dir, table), newline="") as f:
        for row in csv.reader(f):
            fields = [field.strip() for field in row]
            if fields and fields[0] == "voice":
                return int(fields[3], 0), int(fields[4], 0)
    raise RuntimeError("Voice data: %s has no 'voice' partition" % table)


def pack(sources, out_path, partition_size):
    entries = []
    offset = TABLE_BYTES
    for name, path in sources:
        size = os.path.getsize(path)
        entries.append((name, offset, size, path))
        offset = (offset + size + ALIGN - 1) // ALIGN * ALIGN
    if offset > partition_size:
        raise RuntimeError("Voice data: %d bytes do not fit the %d-byte partition" % (offset, partition_size))

    table = MAGIC + struct.pack("<II", len(entries), 0)
    for name, at, size, _ in entries:
        table += struct.pack("<%dsII" % NAME_BYTES, name.encode(), at, size)
    with open(out_path + ".part", "wb") as out:
        out.write(table.ljust(TABLE_BYTES, b"\0"))
        for _, at, _, path in entries:
            out.write(b"\xff" * (at - out.tell()))
            with open(path, "rb") as f:
                out.write(f.read())
    os.replace(out_path + ".part", out_path)


def main():
    if set(COMMAND_LINE_TARGETS) & {"clean", "cleanall"}:  # noqa: F821
        return
    assert len(FILES) <= MAX_FILES and all(len(f[0]) < NAME_BYTES for f in FILES)
    project_dir = env.subst("$PROJECT_DIR")  # noqa: F821
    build_dir = env.subst("$BUILD_DIR")  # noqa: F821
    cache_dir = os.environ.get("CROSSPOINT_VOICE_DATA_DIR") or os.path.join(project_dir, ".pio", "voice-data")
    os.makedirs(cache_dir, exist_ok=True)
    os.makedirs(build_dir, exist_ok=True)

    sources = [(name, fetch(cache_dir, repo_name, size, sha)) for name, repo_name, size, sha in FILES]
    partition_offset, partition_size = voice_partition(project_dir)
    out_path = os.path.join(build_dir, "voice.bin")
    script = os.path.join(project_dir, "scripts", "pack_voice_data.py")  # SCons scripts lack __file__
    newest_input = max([os.path.getmtime(script)] + [os.path.getmtime(p) for _, p in sources])
    if not os.path.isfile(out_path) or os.path.getmtime(out_path) < newest_input:
        pack(sources, out_path, partition_size)
        print("Voice data: packed %s (%d bytes)" % (out_path, os.path.getsize(out_path)))
    env.Append(FLASH_EXTRA_IMAGES=[(hex(partition_offset), out_path)])  # noqa: F821


main()
