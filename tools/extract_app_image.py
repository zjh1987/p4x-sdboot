#!/usr/bin/env python3
"""Extract a bootable ESP32-P4 application image from an M5Burner merged .bin.

P4X SD Boot Manager's SD library (/sdcard/firmware/*.bin) and its active slot
ota_0 expect a standalone ESP-IDF application image, not a merged flash dump
starting at 0x0.  M5Burner downloads are usually merged images: a bootloader
near the start, a partition table at 0x8000 or 0x9000, and an app image at the
offset listed for a factory or OTA app partition in that table.

Usage:
    python extract_app_image.py TiltBox-0.9.0.bin
    python extract_app_image.py TiltBox-0.9.0.bin -o TiltBox-0.9.0-app.bin

The script reads the 0x8000 and 0x9000 partition tables (ESP-IDF AA 50 entries),
picks the first app partition, parses its ESP image header, and copies only
that application image.  It checks the ESP32-P4 chip id, appended SHA-256, the
ESP-IDF image checksum, and the ota_0 capacity (0x9F0000 bytes by default).
It does not patch the image and needs only the Python standard library.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

OTA0_SIZE = 0x9F0000
MAX_IMAGE_READ = 0x1000000
PART_SEARCH_OFFSETS = (0x8000, 0x9000)


def parse_partition_table(data: bytes, table_offset: int) -> list[dict]:
    entries = []
    pos = table_offset
    while pos + 32 <= len(data):
        raw = data[pos:pos + 32]
        if raw[:2] != b"\xaa\x50":
            break
        ftype, subtype, offset, size = struct.unpack_from("<BBII", raw, 2)
        label = raw[12:28].split(b"\0", 1)[0].decode("utf-8", "replace")
        flags = struct.unpack_from("<I", raw, 28)[0]
        entries.append({
            "label": label,
            "type": ftype,
            "subtype": subtype,
            "offset": offset,
            "size": size,
            "flags": flags,
            "table_offset": table_offset,
        })
        pos += 32
    return entries


def parse_image(data: bytes, offset: int) -> dict:
    hdr = data[offset:]
    if len(hdr) < 24 or hdr[0] != 0xE9:
        raise ValueError(f"no ESP image magic 0xE9 at 0x{offset:x}")
    chip_id = struct.unpack_from("<H", hdr, 12)[0]
    if chip_id != 0x12:
        raise ValueError(f"not an ESP32-P4 application (chip id {chip_id:#x})")
    # esp_image_header_t.hash_appended is a byte field at offset 23.
    hash_appended = hdr[23] == 1
    if not hash_appended:
        raise ValueError("application image has no appended SHA-256; Boot Manager will reject it")
    segments = hdr[1]
    pos = 24
    xor = 0xEF
    for index in range(segments):
        if pos + 8 > len(hdr):
            raise ValueError("truncated segment table")
        _, seg_len = struct.unpack_from("<II", hdr, pos)
        pos += 8
        if pos + seg_len > len(hdr):
            raise ValueError(f"truncated segment {index}")
        seg = hdr[pos:pos + seg_len]
        for b in seg:
            xor ^= b
        pos += seg_len
    # ESP-IDF puts zero padding after the last segment, then places the XOR
    # checksum byte at the last byte of a 16-byte line and the SHA-256 digest
    # directly after it.  esptool's read_checksum skips to the end of that
    # line; for example a segment end of 0x72af18 has its checksum at 0x72af1f
    # and the digest at 0x72af20.  A 4-byte tail therefore can end at ...24
    # with its checksum at ...2f and digest at ...30.
    aligned = pos + ((16 - (pos % 16)) % 16 or 16)
    checksum_pos = aligned - 1
    if checksum_pos + 33 > len(hdr):
        raise ValueError("image is shorter than its checksum/hash trailer")
    checksum = hdr[checksum_pos]
    if xor != checksum:
        raise ValueError(f"image checksum mismatch (expected {xor:02x}, found {checksum:02x})")
    if any(b != 0 for b in hdr[pos:checksum_pos]):
        raise ValueError("unexpected non-zero padding before checksum")
    stored_hash = hdr[checksum_pos + 1:checksum_pos + 33]
    computed_hash = hashlib.sha256(hdr[:checksum_pos + 1]).digest()
    if computed_hash != stored_hash:
        raise ValueError("appended SHA-256 does not match image contents")
    image_len = checksum_pos + 33
    # ESP-IDF pads the image to 16 bytes with 0xFF after the digest.
    end = (image_len + 15) & ~15
    if len(hdr) >= end and any(b != 0xFF for b in hdr[image_len:end]):
        raise ValueError("unexpected non-0xFF bytes inside image padding")
    return {
        "offset": offset,
        "length": image_len,
        "aligned_length": end,
        "hash": computed_hash.hex(),
        "entry": struct.unpack_from("<I", hdr, 4)[0],
        "segments": segments,
    }


def extract(source: Path, output: Path | None, cap: int) -> dict:
    data = source.read_bytes()
    if len(data) > MAX_IMAGE_READ:
        raise ValueError("input is larger than 16 MB")
    # Standalone app image (e.g. already extracted): keep it as-is.
    if data[:1] == b"\xE9":
        image = parse_image(data, 0)
        if image["length"] > cap:
            raise ValueError(f"application is larger than ota_0 ({image['length']} > {cap})")
    else:
        tables = []
        for table_off in PART_SEARCH_OFFSETS:
            if table_off + 32 > len(data):
                continue
            entries = parse_partition_table(data, table_off)
            if entries and any(e["type"] == 0 for e in entries):
                tables.append(entries)
        if not tables:
            raise ValueError("no ESP-IDF partition table (AA 50 app entry) at 0x8000 or 0x9000")
        source_table = next((t for t in tables if any(e["type"] == 0 and e["label"] == "factory" for e in t)), None)
        if source_table is None:
            source_table = next(t for t in tables if any(e["type"] == 0 for e in t))
        app = next(e for e in source_table if e["type"] == 0)
        image = parse_image(data, app["offset"])
        if image["aligned_length"] > app["size"]:
            raise ValueError("application overflows its source partition")
        if image["length"] > cap:
            raise ValueError(f"application is larger than ota_0 ({image['length']} > {cap})")
    output = output or source.with_name(source.stem + "-app.bin")
    extracted = data[image["offset"]:image["offset"] + image["length"]]
    image.update({
        "source": str(source),
        "output": str(output),
        "output_bytes": len(extracted),
        "ota0_bytes": cap,
        "free_bytes": cap - len(extracted),
        "extracted_sha256": hashlib.sha256(extracted).hexdigest(),
    })
    output.write_bytes(extracted)
    return image


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input", type=Path, help="M5Burner merged .bin or standalone app .bin")
    parser.add_argument("-o", "--output", type=Path, help="output app .bin (default: <input>-app.bin)")
    parser.add_argument("--capacity", type=lambda v: int(v, 0), default=OTA0_SIZE,
                        help="ota_0 partition size; default 0x9F0000")
    args = parser.parse_args()
    try:
        result = extract(args.input, args.output, args.capacity)
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    print(json.dumps(result, indent=2, ensure_ascii=False))
    print(f"OK: {result['output']} ({result['output_bytes']} bytes, file SHA-256 {result['extracted_sha256']})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
