#!/usr/bin/env python3
"""Offline, read-only source readiness audit for Web of Shadows recompilation bases.

This does NOT build or execute an upstream project and never reads game data.
Usage: python scripts/audit_upstream.py --kind oldestben --root PATH [--json]
       python scripts/audit_upstream.py --kind mirror --root PATH [--json]
Exit 0 means *tooling prerequisites present* (OldestBen) or candidate files present (mirror), NOT complete source or game/UWP build proven.
Exit 2 means missing prerequisites; exit 3 means invalid root.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

OLDESTBEN_REQUIRED = (
    "CMakeLists.txt", "WoSRecomp/CMakeLists.txt",
    "WoSRecompLib/CMakeLists.txt", ".gitmodules", "LICENSE.md",
)
MIRROR_REQUIRED = (
    "CMakeLists.txt", "src/main.cpp", "src/wos_recomp_app.h",
)
SUBMODULES = (
    "tools/XenonRecomp", "tools/XenosRecomp", "tools/extract-xiso",
)


def safe_file(root: Path, relative: str) -> bool:
    """Reject symlinked prerequisites, including symlinked parent directories."""
    candidate = root / relative
    try:
        if not candidate.is_file():
            return False
        base = root.resolve(strict=True)
        resolved = candidate.resolve(strict=True)
        if not resolved.is_relative_to(base):
            return False
        current = candidate
        while current != root:
            if current.is_symlink():
                return False
            current = current.parent
        return True
    except (OSError, RuntimeError, ValueError):
        return False


def inspect(root: Path, kind: str) -> dict:
    if kind not in ("oldestben", "mirror"):
        raise ValueError("kind must be oldestben or mirror")
    if not root.is_dir():
        raise ValueError("root is not a directory")
    required = OLDESTBEN_REQUIRED if kind == "oldestben" else MIRROR_REQUIRED
    missing = [p for p in required if not safe_file(root, p)]
    result = {
        "kind": kind,
        "required_missing": missing,
        "source_checkout_complete": False,
        "tooling_checkout_complete": False,
        "license_review_complete": False,
        "game_build_proven": False,
        "uwp_build_proven": False,
    }
    if kind == "oldestben":
        result["submodules_missing"] = [
            p for p in SUBMODULES
            if not safe_file(root, p + "/CMakeLists.txt")
        ]
        # The root CMakeLists only builds recompilation tools.
        result["root_cmake_builds_game"] = False
        result["generated_guest_code_present"] = bool(
            [p for p in (root / "WoSRecompLib" / "ppc").glob("*.cpp") if safe_file(root, str(p.relative_to(root)))]
        )
        result["tooling_checkout_complete"] = not missing and not result["submodules_missing"]
        # A single generated .cpp is not evidence of a complete guest translation.
        # Completeness requires an independently specified manifest and reproducible build.
        result["source_checkout_complete"] = False
        result["guest_source_candidates_detected"] = result["generated_guest_code_present"]
        result["next_action"] = (
            "Build tools only from pinned submodules; standalone game host requires "
            "generated guest code from user's own legally acquired game."
        )
    else:
        result["generated_init_present"] = safe_file(root, "generated/default/wos_recomp_init.h")
        result["mirror_file_candidates_present"] = not missing and result["generated_init_present"]
        # File existence cannot prove a complete generated translation or build.
        result["source_checkout_complete"] = False
        result["next_action"] = (
            "Verify license and independently rebuild all ReXGlue/guest code "
            "before any UWP integration; never substitute the prebuilt Windows EXE."
        )
    result["prerequisites_present"] = (result["tooling_checkout_complete"] if kind == "oldestben" else result["mirror_file_candidates_present"])
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kind", choices=("oldestben", "mirror"), required=True)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)
    try:
        result = inspect(args.root, args.kind)
    except ValueError as exc:
        print(f"UPSTREAM_AUDIT_INVALID: {exc}", file=sys.stderr)
        return 3
    if args.json:
        print(json.dumps(result, indent=2, sort_keys=True))
    else:
        print(f"UPSTREAM_AUDIT_KIND={args.kind}")
        for key, value in result.items():
            print(f"{key}={value}")
    return 0 if result["prerequisites_present"] else 2


if __name__ == "__main__":
    raise SystemExit(main())
