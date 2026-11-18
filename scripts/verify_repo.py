#!/usr/bin/env python3
"""Verificação local sem dependências de terceiros.

Não compila o jogo. Confirma documentação e evita versionar arquivos comerciais
ou artefatos sensíveis antes de começar a adaptar runtimes externos.
"""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path, PurePosixPath

REQUIRED = (
    "README.md",
    ".gitignore",
    "docs/ROADMAP.md",
    "docs/STATE.md",
    "docs/SOURCES.md",
    "docs/CHANGELOG.md",
)

BLOCKED_SUFFIXES = frozenset(
    {".iso", ".xex", ".xexp", ".rpf", ".pak", ".bik", ".wbd",
     ".sav", ".pfx", ".p12", ".pem", ".key", ".dll", ".exe",
     ".appx", ".msix", ".msixbundle", ".appxbundle",
     ".zip", ".7z", ".rar", ".dmp"}
)
BLOCKED_DIRS = (
    "game/", "game_data/", "games/", "private/", "roms/", "dumps/", "generated/",
    "saves/", "shader_cache/", "cache/", "dist/", "out/", "build/",
)


def prohibited_reason(path: str) -> str | None:
    """Return a reason if a Git-tracked relative path is not permitted."""
    normalized = path.replace("\\", "/").removeprefix("./").lower()
    parts = PurePosixPath(normalized).parts
    if any(part in {prefix.rstrip("/") for prefix in BLOCKED_DIRS} for part in parts[:-1]):
        return "pasta de artefatos/dados não versionável"
    if PurePosixPath(normalized).suffix in BLOCKED_SUFFIXES:
        return "extensão de jogo, segredo ou binário não versionável"
    return None


def parse_index_entry(entry: str) -> tuple[str, str]:
    """Parse one git ls-files --stage -z entry, preserving spaces in filenames."""
    metadata, path = entry.split("\\t", 1)
    mode, object_id, stage = metadata.split(" ", 2)
    if not path or not mode.isdigit() or len(object_id) != 40 or not stage.isdigit():
        raise ValueError("invalid index entry")
    return mode, path


def main() -> int:
    root = Path(__file__).resolve().parents[1]
    errors: list[str] = []
    for relative_path in REQUIRED:
        if not (root / relative_path).is_file():
            errors.append(f"Documento obrigatório ausente: {relative_path}")

    try:
        result = subprocess.run(
            ["git", "-C", str(root), "ls-files", "--stage", "-z"],
            check=True,
            capture_output=True,
        )
    except (OSError, subprocess.CalledProcessError) as exc:
        errors.append(f"Não foi possível listar arquivos versionados: {exc}")
    else:
        for raw in result.stdout.split(b"\0"):
            if not raw:
                continue
            entry = raw.decode("utf-8", errors="replace")
            try:
                metadata, path = entry.split("\\t", 1)
                mode, _object_id, _stage = metadata.split(" ", 2)
            except ValueError:
                errors.append(f"Entrada git ls-files inválida: {entry!r}")
                continue
            if mode == "120000":
                errors.append(f"Link simbólico versionado não permitido: {path}")
            reason = prohibited_reason(path)
            if reason:
                errors.append(f"{reason}: {path}")

    for message in errors:
        print(f"REPOSITORY_CHECK_ERROR: {message}", file=sys.stderr)

    if errors:
        print(f"REPOSITORY_CHECK_FAILED={len(errors)}", file=sys.stderr)
        return 1
    print("REPOSITORY_BASELINE_OK")
    print("Provas de build UWP e gameplay: NÃO EXECUTADAS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
