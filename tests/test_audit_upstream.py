"""Synthetic fixture tests: no game data, network, binaries or SDK needed."""
import importlib.util
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "audit_upstream.py"
spec = importlib.util.spec_from_file_location("audit_upstream", SCRIPT)
assert spec and spec.loader
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)


def touch(root, path):
    target = root / path
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text("fixture", encoding="utf-8")


class AuditUpstreamTests(unittest.TestCase):
    def test_mirror_is_not_buildable_with_only_desktop_sources(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            touch(root, "src/main.cpp")
            touch(root, "src/wos_recomp_app.h")
            result = audit.inspect(root, "mirror")
            self.assertIn("CMakeLists.txt", result["required_missing"])
            self.assertFalse(result["generated_init_present"])
            self.assertFalse(result["prerequisites_present"])
            self.assertFalse(result["uwp_build_proven"])

    def test_mirror_metadata_complete_is_not_build_proof(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name in audit.MIRROR_REQUIRED:
                touch(root, name)
            touch(root, "generated/default/wos_recomp_init.h")
            result = audit.inspect(root, "mirror")
            self.assertTrue(result["prerequisites_present"])
            self.assertTrue(result["mirror_file_candidates_present"])
            self.assertFalse(result["source_checkout_complete"])
            self.assertFalse(result["license_review_complete"])
            self.assertFalse(result["game_build_proven"])

    def test_oldestben_requires_submodules_and_guest_code_is_separate(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name in audit.OLDESTBEN_REQUIRED:
                touch(root, name)
            result = audit.inspect(root, "oldestben")
            self.assertEqual(set(result["submodules_missing"]), set(audit.SUBMODULES))
            self.assertFalse(result["root_cmake_builds_game"])
            self.assertFalse(result["generated_guest_code_present"])
            for name in audit.SUBMODULES:
                touch(root, name + "/CMakeLists.txt")
            result = audit.inspect(root, "oldestben")
            self.assertTrue(result["prerequisites_present"])
            self.assertTrue(result["tooling_checkout_complete"])
            self.assertFalse(result["source_checkout_complete"])
            self.assertFalse(result["license_review_complete"])
            self.assertFalse(result["game_build_proven"])
            self.assertFalse(result["generated_guest_code_present"])
            touch(root, "WoSRecompLib/ppc/guest.cpp")
            result = audit.inspect(root, "oldestben")
            self.assertFalse(result["source_checkout_complete"])
            self.assertTrue(result["guest_source_candidates_detected"])
            self.assertFalse(result["game_build_proven"])

    def test_symlinked_prerequisites_are_not_accepted(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "checkout"
            root.mkdir()
            outside = Path(directory) / "outside"
            outside.mkdir()
            touch(outside, "CMakeLists.txt")
            try:
                (root / "CMakeLists.txt").symlink_to(outside / "CMakeLists.txt")
                (root / "src").symlink_to(outside, target_is_directory=True)
            except (OSError, NotImplementedError):
                self.skipTest("symlinks unavailable on this platform")
            self.assertFalse(audit.safe_file(root, "CMakeLists.txt"))
            self.assertFalse(audit.safe_file(root, "src/CMakeLists.txt"))
            self.assertIn("CMakeLists.txt", audit.inspect(root, "oldestben")["required_missing"])

    def test_symlinked_guest_code_is_not_source_evidence(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "checkout"
            root.mkdir()
            outside = Path(directory) / "guest.cpp"
            outside.write_text("fixture", encoding="utf-8")
            guest = root / "WoSRecompLib" / "ppc" / "guest.cpp"
            guest.parent.mkdir(parents=True)
            try:
                guest.symlink_to(outside)
            except (OSError, NotImplementedError):
                self.skipTest("symlinks unavailable on this platform")
            self.assertFalse(audit.inspect(root, "oldestben")["guest_source_candidates_detected"])

    def test_missing_root_is_invalid(self):
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises(ValueError):
                audit.inspect(Path(directory) / "missing", "oldestben")


if __name__ == "__main__":
    unittest.main()
