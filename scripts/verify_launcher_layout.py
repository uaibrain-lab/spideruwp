#!/usr/bin/env python3
"""Allowlist and x64 PE verification for the independent Spider UWP launcher layout.

Verification does not establish AppContainer compatibility, signed APPX or gameplay.
"""
from pathlib import Path
import argparse
import struct
import sys
import xml.etree.ElementTree as ET
from generate_launcher_assets import ASSETS

EXE = "wos_uwp_launcher.exe"
REQUIRED = {EXE, "AppxManifest.xml"} | {"Assets/" + name for name in ASSETS}
NS = "{http://schemas.microsoft.com/appx/manifest/foundation/windows10}"
UAP = "{http://schemas.microsoft.com/appx/manifest/uap/windows10}"

def verify(root):
    root = Path(root)
    if not root.is_dir() or root.is_symlink():
        raise ValueError("invalid launcher folder")
    found = set()
    for path in root.rglob("*"):
        if path.is_symlink():
            raise ValueError("symlinks are forbidden")
        if path.is_file():
            found.add(path.relative_to(root).as_posix())
        elif not path.is_dir():
            raise ValueError("nonregular layout entry")
    if found != REQUIRED:
        raise ValueError("missing/unexpected files: " + repr(sorted(found ^ REQUIRED)))
    exe = root / EXE
    length = exe.stat().st_size
    if not 64 <= length <= 512 * 1024 * 1024:
        raise ValueError("invalid PE length")
    with exe.open("rb") as stream:
        dos = stream.read(64)
        if dos[:2] != b"MZ":
            raise ValueError("not PE")
        offset = struct.unpack_from("<I", dos, 0x3c)[0]
        if offset < 64 or offset + 6 > length:
            raise ValueError("invalid header")
        stream.seek(offset)
        if stream.read(4) != b"PE\x00\x00" or stream.read(2) != b"\x64\x86":
            raise ValueError("not PE AMD64")
    tree = ET.parse(root / "AppxManifest.xml").getroot()
    identity = tree.find(NS + "Identity")
    if identity is None or identity.get("Name") != "SpiderUWP.FileLauncher" or (
        identity.get("ProcessorArchitecture") != "x64"
    ):
        raise ValueError("wrong identity")
    app = tree.find(NS + "Applications/" + NS + "Application")
    if app is None or app.get("Executable") != EXE or app.get("EntryPoint") != "WosUwp.LauncherApp":
        raise ValueError("wrong entry point")
    if tree.find(NS + "Capabilities") is not None:
        raise ValueError("unexpected capabilities")
    visual = app.find(UAP + "VisualElements")
    if visual is None or visual.find(UAP + "SplashScreen") is None:
        raise ValueError("missing visuals")
    logo = tree.find(NS + "Properties/" + NS + "Logo")
    if logo is None:
        raise ValueError("missing store logo")
    refs = {visual.get("Square150x150Logo"), visual.get("Square44x44Logo"),
            visual.find(UAP + "SplashScreen").get("Image"), logo.text}
    if refs != {"Assets\\" + name for name in ASSETS}:
        raise ValueError("unrecognized asset")
    for name, (width, height) in ASSETS.items():
        data = (root / "Assets" / name).read_bytes()
        if len(data) < 33 or len(data) > 1024 * 1024 or data[:8] != b"\x89PNG\r\n\x1a\n":
            raise ValueError("invalid asset")
        if struct.unpack_from(">II", data, 16) != (width, height):
            raise ValueError("wrong asset size")
    return True

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    try:
        verify(args.folder)
    except (OSError, ValueError, ET.ParseError, struct.error) as exc:
        print("SPIDERUWP_LAUNCHER_LAYOUT_REJECTED:", exc, file=sys.stderr)
        return 2
    print("SPIDERUWP_LAUNCHER_LAYOUT_OK_NO_GAME_DATA")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
