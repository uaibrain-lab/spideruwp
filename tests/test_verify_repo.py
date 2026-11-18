"""Testes locais do preflight; executar python -m unittest discover -s tests -v."""
import importlib.util
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "verify_repo.py"
spec = importlib.util.spec_from_file_location("verify_repo", SCRIPT)
assert spec and spec.loader
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class PreflightPathsTests(unittest.TestCase):
    def test_rejeita_midia_e_binarios_comerciais(self):
        for candidate in (
            "game/default.xex", "game.iso", "private/saves.dat",
            "game_data/A.RPF", "tools/untrusted.exe", "signing.pfx",
            "build/host.dll", "cache/123.bin", "generated/game.cpp",
        ):
            with self.subTest(candidate=candidate):
                self.assertIsNotNone(module.prohibited_reason(candidate))

    def test_permite_codigo_e_documentos(self):
        for candidate in (
            "README.md", "docs/STATE.md", "src/uwp_host.cpp",
            "scripts/verify_repo.py", "tests/test_verify_repo.py",
            "source/renderer_dx12.h",
        ):
            with self.subTest(candidate=candidate):
                self.assertIsNone(module.prohibited_reason(candidate))


if __name__ == "__main__":
    unittest.main()
