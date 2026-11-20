#!/usr/bin/env python3
"""Validate a local XEX metadata JSON before comparing it to runtime imports.

Only metadata is read. No executable, game bytes, keys or assets are processed.
"""
import argparse
import json
import sys
from pathlib import Path


def validate(metadata, *, title="41560815", media=None):
    if not isinstance(metadata, dict):
        raise ValueError("metadata must be an object")
    if metadata.get("format") != "XEX2":
        raise ValueError("expected XEX2 metadata")
    if metadata.get("title_id") != title:
        raise ValueError("unexpected title ID")
    if media is not None and metadata.get("media_id") != media:
        raise ValueError("unexpected media ID")
    imports = metadata.get("imports")
    if not isinstance(imports, list) or not imports:
        raise ValueError("import libraries missing")
    seen = set()
    total = 0
    for lib in imports:
        if not isinstance(lib, dict):
            raise ValueError("invalid library record")
        name = lib.get("name")
        count = lib.get("import_count")
        if not isinstance(name, str) or not name.strip() or name != name.strip():
            raise ValueError("invalid library name")
        key = name.casefold()
        if key in seen:
            raise ValueError("duplicate library")
        seen.add(key)
        if type(count) is not int or count < 0 or count > 65535:
            raise ValueError("invalid import count")
        total += count
    if type(metadata.get("import_count")) is not int or metadata["import_count"] != total:
        raise ValueError("aggregate import count mismatch")
    sha = metadata.get("sha256")
    if not isinstance(sha, str) or len(sha) != 64 or any(c not in "0123456789abcdef" for c in sha):
        raise ValueError("missing or invalid SHA-256")
    return {"title_id": title, "media_id": metadata.get("media_id"),
            "sha256": sha, "libraries": len(imports), "imports": total}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata", type=Path)
    parser.add_argument("--expect-media-id", default=None)
    args = parser.parse_args(argv)
    try:
        result = validate(json.loads(args.metadata.read_text(encoding="utf-8")),
                          media=args.expect_media_id)
    except (OSError, ValueError, TypeError) as exc:
        print(f"IMPORT_METADATA_INVALID: {exc}", file=sys.stderr)
        return 2
    print(json.dumps(result, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
