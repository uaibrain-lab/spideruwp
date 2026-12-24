#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Refuses a release kit that holds anything made from the game.

  python tools/kit/confere_kit.py <kit folder> [<private work folder>]

By name: only the kinds of file a kit needs, and only the binaries listed below. By
content: no XEX, recompiled functions, frame captures, Xbox 360 shaders or packs.
With the private folder, also that no file of the kit is byte for byte one of its."""
import hashlib
import sys
from pathlib import Path

BINARIES = {"lib/libwos_translator.a", "lib/libwos_xma.a", "lib/rectlist_gs.dxil", "lib/dxcompiler.dll"}
BAD_SUFFIXES = {".xex", ".xexp", ".xepack", ".xzp", ".toc", ".ini", ".bik", ".pck", ".wcap", ".wtp", ".exe", ".msix",
                ".appx", ".profdata", ".profraw", ".dxil", ".dll", ".a", ".lib", ".obj", ".o", ".ucode", ".sav", ".cer",
                ".pfx", ".zip", ".iso", ".spv", ".dds", ".png", ".log"}
MAGIC = {b"XEX2": "an Xbox 360 program", b"WCAP": "a frame capture", b"DXBC": "a compiled shader", b"MZ": "a Windows program",
         b"\x10\x2a\x11": "an Xbox 360 shader", b"BIK": "a video"}


def main() -> int:
    kit = Path(sys.argv[1]).resolve()
    private = set()
    if len(sys.argv) > 2:
        for p in Path(sys.argv[2]).rglob("*"):
            if p.is_file() and p.stat().st_size > 64:
                private.add(hashlib.sha256(p.read_bytes()).digest())
    bad, count, size = [], 0, 0
    for p in sorted(kit.rglob("*")):
        if not p.is_file():
            continue
        name = p.relative_to(kit).as_posix()
        data = p.read_bytes()
        count += 1
        size += len(data)
        if name in BINARIES:
            pass
        elif p.suffix.lower() in BAD_SUFFIXES or name.startswith("trabalho/"):
            bad.append(f"{name}: not a kind of file for a kit")
        else:
            bad += [f"{name}: {what}" for magic, what in MAGIC.items() if data.startswith(magic)]
        if p.name.startswith("ppc_") and "ppc_context" not in p.name and "ppc_config" not in p.name:
            bad.append(f"{name}: generated code")
        if data.count(b"PPC_FUNC_IMPL(__imp__sub_") > 3 or data.count(b"PPC_FUNC_IMPL(__imp__sub_82") > 0:
            bad.append(f"{name}: recompiled functions")
        if hashlib.sha256(data).digest() in private:
            bad.append(f"{name}: a file of the private folder")
    for line in bad:
        print("PROIBIDO", line)
    print(f"{'KIT_RECUSADO' if bad else 'KIT_OK'} {kit.name}: {count} files, {size / 1e6:.1f} MB")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
