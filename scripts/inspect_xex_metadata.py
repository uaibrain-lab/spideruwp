#!/usr/bin/env python3
"""Read non-commercial XEX2 header metadata without decrypting or extracting code."""
import argparse
import hashlib
import json
import struct
from pathlib import Path


def inspect_xex(path):
    path = Path(path)
    data = path.read_bytes()
    if len(data) < 24 or data[:4] != b"XEX2":
        raise ValueError("Not an XEX2 file")
    count = struct.unpack_from(">I", data, 20)[0]
    if count > (len(data) - 24) // 8:
        raise ValueError("Truncated optional header table")
    execution = None
    for index in range(count):
        key, value = struct.unpack_from(">II", data, 24 + index * 8)
        if key == 0x00040006:
            if execution is not None:
                raise ValueError("Duplicate execution info")
            if value < 24 + count * 8:
                raise ValueError("Execution info overlaps optional header table")
            if value > len(data) - 24:
                raise ValueError("Truncated execution info")
            execution = data[value:value + 24]
    if execution is None:
        raise ValueError("Missing XEX execution info")
    return {
        "sha256": hashlib.sha256(data).hexdigest(),
        "size_bytes": len(data),
        "optional_header_count": count,
        "media_id": execution[0:4].hex().upper(),
        "title_id": execution[12:16].hex().upper(),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xex", help="Private local path; never commit the XEX")
    parser.add_argument("--expected-sha256")
    parser.add_argument("--expected-title-id")
    parser.add_argument("--expected-media-id")
    args = parser.parse_args()
    result = inspect_xex(args.xex)
    for field, expected in (
        ("sha256", args.expected_sha256),
        ("title_id", args.expected_title_id),
        ("media_id", args.expected_media_id),
    ):
        if expected and result[field].lower() != expected.lower():
            parser.error(f"{field} mismatch: expected {expected}, got {result[field]}")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
