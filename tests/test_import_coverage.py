"""Synthetic tests: no commercial game code or assets."""
import importlib.util
import json
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "check_import_coverage.py"
spec = importlib.util.spec_from_file_location("check_import_coverage", SCRIPT)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class ImportCoverageTests(unittest.TestCase):
    def setUp(self):
        self.metadata = {"imports": [{"name": "xboxkrnl.exe", "import_count": 3, "ordinals": [1, 2, 3]}]}
        self.manifest = {"libraries": {"XBOXKRNL.EXE": {"ordinals": [1, 3, 99]}}}

    def test_partial_ordinal_coverage(self):
        result = module.evaluate(self.metadata, self.manifest)
        self.assertEqual((2, 1, False), (result["verified_imports"], result["unverified_imports"], result["complete"]))

    def test_complete_coverage(self):
        self.manifest["libraries"]["XBOXKRNL.EXE"]["ordinals"].append(2)
        self.assertTrue(module.evaluate(self.metadata, self.manifest)["complete"])

    def test_header_only_cannot_claim_coverage(self):
        self.metadata["imports"][0].pop("ordinals")
        self.assertEqual(0, module.evaluate(self.metadata, self.manifest)["verified_imports"])

    def test_duplicate_imported_ordinals_rejected(self):
        self.metadata["imports"][0]["ordinals"] = [1, 1, 2]
        with self.assertRaises(ValueError):
            module.evaluate(self.metadata, self.manifest)

    def test_mismatched_count_rejected(self):
        self.metadata["imports"][0]["import_count"] = 4
        with self.assertRaises(ValueError):
            module.evaluate(self.metadata, self.manifest)

    def test_negative_or_boolean_count_rejected(self):
        for value in (-1, True):
            self.metadata["imports"][0]["import_count"] = value
            with self.assertRaises(ValueError):
                module.evaluate(self.metadata, self.manifest)

    def test_duplicate_library_rejected(self):
        self.metadata["imports"].append({"name": "XBOXKRNL.EXE", "import_count": 0})
        with self.assertRaises(ValueError):
            module.evaluate(self.metadata, self.manifest)


    def test_case_colliding_manifest_libraries_rejected(self):
        self.manifest["libraries"]["xboxkrnl.exe"] = {"ordinals": [2]}
        with self.assertRaisesRegex(ValueError, "duplicate manifest library"):
            module.evaluate(self.metadata, self.manifest)

    def test_duplicate_supported_ordinals_rejected(self):
        self.manifest["libraries"]["XBOXKRNL.EXE"]["ordinals"] = [1, 1, 2]
        with self.assertRaisesRegex(ValueError, "duplicate supported ordinal"):
            module.evaluate(self.metadata, self.manifest)

    def test_invalid_unused_manifest_library_rejected(self):
        self.manifest["libraries"]["unused.xex"] = {"ordinals": [True]}
        with self.assertRaisesRegex(ValueError, "invalid supported ordinals"):
            module.evaluate(self.metadata, self.manifest)

    def test_ordinals_outside_u16_rejected(self):
        self.metadata["imports"][0]["ordinals"] = [1, 2, 65536]
        with self.assertRaisesRegex(ValueError, "invalid imported ordinals"):
            module.evaluate(self.metadata, self.manifest)
        self.metadata["imports"][0]["ordinals"] = [1, 2, 3]
        self.manifest["libraries"]["XBOXKRNL.EXE"]["ordinals"] = [1, 65536]
        with self.assertRaisesRegex(ValueError, "invalid supported ordinals"):
            module.evaluate(self.metadata, self.manifest)

    def test_cli_exit_status(self):
        with tempfile.TemporaryDirectory() as d:
            metadata = Path(d) / "metadata.json"
            manifest = Path(d) / "manifest.json"
            metadata.write_text(json.dumps(self.metadata))
            manifest.write_text(json.dumps(self.manifest))
            with redirect_stdout(StringIO()):
                self.assertEqual(1, module.main([str(metadata), str(manifest)]))
            self.manifest["libraries"]["XBOXKRNL.EXE"]["ordinals"].append(2)
            manifest.write_text(json.dumps(self.manifest))
            with redirect_stdout(StringIO()):
                self.assertEqual(0, module.main([str(metadata), str(manifest)]))
            metadata.write_text("{broken")
            with redirect_stderr(StringIO()):
                self.assertEqual(2, module.main([str(metadata), str(manifest)]))


if __name__ == "__main__":
    unittest.main()
