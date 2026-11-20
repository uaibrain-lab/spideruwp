"""Synthetic tests for metadata provenance; never include commercial files."""
import copy
import unittest

from scripts.verify_import_metadata import validate


class ImportMetadataTests(unittest.TestCase):
    def setUp(self):
        self.valid = {"format": "XEX2", "title_id": "41560815",
                      "media_id": "638BF87A", "sha256": "a" * 64,
                      "imports": [{"name": "xboxkrnl.exe", "import_count": 319},
                                  {"name": "xam.xex", "import_count": 120}],
                      "import_count": 439}

    def test_valid_metadata(self):
        result = validate(self.valid, media="638BF87A")
        self.assertEqual(result["imports"], 439)

    def test_wrong_title(self):
        self.valid["title_id"] = "00000000"
        with self.assertRaises(ValueError):
            validate(self.valid)

    def test_wrong_media(self):
        with self.assertRaises(ValueError):
            validate(self.valid, media="00000000")

    def test_count_mismatch(self):
        self.valid["import_count"] = 440
        with self.assertRaises(ValueError):
            validate(self.valid)

    def test_duplicate_library_casefold(self):
        self.valid["imports"].append({"name": "XAM.XEX", "import_count": 0})
        with self.assertRaises(ValueError):
            validate(self.valid)

    def test_boolean_count(self):
        self.valid["imports"][0]["import_count"] = True
        with self.assertRaises(ValueError):
            validate(self.valid)

    def test_invalid_sha(self):
        self.valid["sha256"] = "x" * 64
        with self.assertRaises(ValueError):
            validate(self.valid)

    def test_missing_imports(self):
        self.valid["imports"] = []
        self.valid["import_count"] = 0
        with self.assertRaises(ValueError):
            validate(self.valid)


if __name__ == "__main__":
    unittest.main()
