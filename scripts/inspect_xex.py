#!/usr/bin/env python3
"""Read-only, header-only Xbox 360 XEX2 metadata inspector.

No decrypting, decompressing, dumping, code extraction or external dependencies.
Commercial XEX files must remain outside the repository.
"""

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path


class XexError(ValueError):
    """The file is not a structurally valid XEX2 header."""


def _at(handle, file_size, offset, length):
    if offset < 0 or length < 0 or offset > file_size or length > file_size - offset:
        raise XexError(f"header range outside file: offset={offset:#x}, length={length:#x}")
    handle.seek(offset)
    chunk = handle.read(length)
    if len(chunk) != length:
        raise XexError("short read")
    return chunk


def _u32(handle, size, offset):
    return struct.unpack(">I", _at(handle, size, offset, 4))[0]


def _decode_name(raw):
    # Library names and tool-generated PE filenames are display metadata only.
    return raw.split(b"\x00", 1)[0].decode("ascii", "replace")


def _parse_imports(handle, size, offset, pe_offset):
    total, string_size, count = struct.unpack(">III", _at(handle, size, offset, 12))
    if total < 12 or string_size > total - 12 or count > 512:
        raise XexError("invalid import header sizes or library count")
    end = offset + total
    if end > pe_offset or end > size:
        raise XexError("import header extends beyond XEX header")
    string_bytes = _at(handle, size, offset + 12, string_size)
    names = [_decode_name(entry) for entry in string_bytes.split(b"\x00") if entry]
    cursor = offset + 12 + string_size
    libraries = []
    for _ in range(count):
        if cursor + 40 > end:
            raise XexError("truncated import library header")
        lib_size = _u32(handle, size, cursor)
        if lib_size < 40 or lib_size > end - cursor:
            raise XexError("invalid import library size")
        name_index, import_count = struct.unpack(">HH", _at(handle, size, cursor + 36, 4))
        if name_index >= len(names):
            raise XexError("import library has invalid name index")
        libraries.append({"name": names[name_index], "import_count": import_count})
        cursor += lib_size
    if cursor != end:
        raise XexError("import table length inconsistent with library records")
    return libraries


def _parse_static_libs(handle, size, offset, pe_offset):
    total = _u32(handle, size, offset)
    if total < 4 or (total - 4) % 16 != 0 or total > 4 + 16 * 512:
        raise XexError("invalid static library table size")
    if offset + total > pe_offset:
        raise XexError("static library table outside header")
    libraries = []
    for pos in range(offset + 4, offset + total, 16):
        raw = _at(handle, size, pos, 16)
        libraries.append(_decode_name(raw[:8]))
    return libraries


def inspect_xex(path):
    """Inspect structural metadata; never returns or writes executable code/keys."""
    path = Path(path)
    size = path.stat().st_size
    if size < 24:
        raise XexError("file too small to contain XEX2 header")
    with path.open("rb") as handle:
        magic, module_flags, pe_offset, _reserved, security, count = struct.unpack(
            ">6I", _at(handle, size, 0, 24)
        )
        if magic != 0x58455832:
            raise XexError("not an Xbox 360 XEX2 executable")
        if count > 512 or 24 + 8 * count > pe_offset or pe_offset > size:
            raise XexError("invalid XEX2 optional header directory")
        if security < 24 + 8 * count or security + 0x184 > pe_offset:
            raise XexError("invalid XEX2 security header offset")
        entries = {}
        for i in range(count):
            key, value = struct.unpack(">II", _at(handle, size, 24 + i * 8, 8))
            if key in entries:
                raise XexError(f"duplicate optional header {key:#010x}")
            # Other low-byte values denote fixed-size structures, 0xFF variable size.
            if (key & 0xFF) not in (0, 1):
                minimum = 4 if (key & 0xFF) == 0xFF else 4 * (key & 0xFF)
                if value < 24 + 8 * count or value + minimum > pe_offset:
                    raise XexError(f"optional header {key:#010x} outside header")
            entries[key] = value

        execution = entries.get(0x00040006)
        fmt = entries.get(0x000003FF)
        if execution is None or fmt is None:
            raise XexError("missing required execution info / file format header")
        media, version, base_version, title = struct.unpack(
            ">4I", _at(handle, size, execution, 16)
        )
        platform, executable_type, disc, disc_count = _at(handle, size, execution + 16, 4)
        savegame = _u32(handle, size, execution + 20)
        format_size, encryption, compression = struct.unpack(
            ">IHH", _at(handle, size, fmt, 8)
        )
        if format_size < 8 or fmt + format_size > pe_offset:
            raise XexError("file-format optional header has invalid length")
        if disc_count and (disc < 1 or disc > disc_count):
            raise XexError("disc number outside declared disc count")
        entry_point = entries.get(0x00010100)
        image_base = entries.get(0x00010201)
        if entry_point is None or image_base is None:
            raise XexError("missing entry point / image base")
        imports = (_parse_imports(handle, size, entries[0x000103FF], pe_offset)
                   if 0x000103FF in entries else [])
        static_libraries = (_parse_static_libs(handle, size, entries[0x000200FF], pe_offset)
                            if 0x000200FF in entries else [])
        result = {
            "format": "XEX2", "file_size_bytes": size,
            "module_flags_hex": f"{module_flags:08X}",
            "pe_data_offset_hex": f"{pe_offset:08X}",
            "media_id": f"{media:08X}", "title_id": f"{title:08X}",
            "version_hex": f"{version:08X}", "base_version_hex": f"{base_version:08X}",
            "platform": platform, "executable_type": executable_type,
            "disc_number": disc, "disc_count": disc_count,
            "savegame_id_hex": f"{savegame:08X}",
            "entry_point_hex": f"{entry_point:08X}",
            "image_base_hex": f"{image_base:08X}",
            "stack_size_bytes": entries.get(0x00020200),
            "image_size_bytes": _u32(handle, size, security + 4),
            "region_hex": f"{_u32(handle, size, security + 0x178):08X}",
            "encryption_type": encryption, "compression_type": compression,
            "imports": imports, "import_count": sum(x["import_count"] for x in imports),
            "static_libraries": static_libraries,
        }
        if 0x000183FF in entries:
            original = entries[0x000183FF]
            orig_len = _u32(handle, size, original)
            if orig_len < 5 or orig_len > 4096 or original + orig_len > pe_offset:
                raise XexError("invalid original PE name length")
            result["original_pe_name"] = _decode_name(
                _at(handle, size, original + 4, orig_len - 4)
            )
        # Digest only the original file, without embedding any part of it in the output.
        handle.seek(0)
        digest = hashlib.sha256()
        for block in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(block)
        result["sha256"] = digest.hexdigest()
        return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xex", help="path to a locally held default.xex (not added to Git)")
    parser.add_argument("--expect-title-id", default="41560815", metavar="8_HEX_DIGITS",
                        help="expected Spider-Man: Web of Shadows Title ID (default: 41560815)")
    parser.add_argument("--expect-media-id", metavar="8_HEX_DIGITS",
                        help="optional expected media ID for reproducibility")
    parser.add_argument("--json", action="store_true", help="machine-readable metadata")
    args = parser.parse_args(argv)
    try:
        for name, expected in (("Title ID", args.expect_title_id),
                               ("Media ID", args.expect_media_id)):
            if expected is not None and (len(expected) != 8 or
                                         any(c not in "0123456789abcdefABCDEF" for c in expected)):
                raise XexError(f"{name} must be exactly 8 hexadecimal digits")
        result = inspect_xex(args.xex)
        if result["title_id"] != args.expect_title_id.upper():
            raise XexError(f"unexpected Title ID {result['title_id']} (expected {args.expect_title_id.upper()})")
        if args.expect_media_id and result["media_id"] != args.expect_media_id.upper():
            raise XexError(f"unexpected Media ID {result['media_id']} (expected {args.expect_media_id.upper()})")
    except (OSError, XexError) as exc:
        print(f"XEX_INSPECTION_FAILED: {exc}", file=sys.stderr)
        return 2
    if args.json:
        print(json.dumps(result, indent=2, sort_keys=True))
    else:
        print(f"XEX_HEADER_OK title={result['title_id']} media={result['media_id']} "
              f"imports={result['import_count']} encrypted={result['encryption_type']} "
              f"compressed={result['compression_type']} sha256={result['sha256']}")
        for lib in result["imports"]:
            print(f"  {lib['name']}: {lib['import_count']} imports")
    return 0


if __name__ == "__main__":
    sys.exit(main())
