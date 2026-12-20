import struct
import tempfile
import unittest
from pathlib import Path
from scripts.inspect_xex_metadata import inspect_xex


class XexMetadataTests(unittest.TestCase):
    def make_xex(self, key=0x40006, offset=64, size=88):
        blob = bytearray(size)
        blob[:4] = b"XEX2"
        struct.pack_into(">I", blob, 20, 1)
        struct.pack_into(">II", blob, 24, key, offset)
        if offset >= 32 and offset + 24 <= size:
            blob[offset:offset + 4] = bytes.fromhex("638BF87A")
            blob[offset + 12:offset + 16] = bytes.fromhex("41560815")
        return blob

    def inspect(self, blob):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "fixture.xex"
            path.write_bytes(blob)
            return inspect_xex(path)

    def test_execution_info(self):
        result = self.inspect(self.make_xex())
        self.assertEqual(result["title_id"], "41560815")
        self.assertEqual(result["media_id"], "638BF87A")
        self.assertEqual(result["optional_header_count"], 1)

    def test_missing_execution_info(self):
        with self.assertRaisesRegex(ValueError, "Missing"):
            self.inspect(self.make_xex(key=0x40310))

    def test_truncated_execution_info(self):
        with self.assertRaisesRegex(ValueError, "Truncated execution"):
            self.inspect(self.make_xex(offset=80))

    def test_execution_info_overlaps_optional_directory(self):
        for offset in (24, 28, 31):
            with self.subTest(offset=offset):
                with self.assertRaisesRegex(ValueError, "overlaps optional header"):
                    self.inspect(self.make_xex(offset=offset))

    def test_truncated_header_table(self):
        blob = self.make_xex()
        struct.pack_into(">I", blob, 20, 1000)
        with self.assertRaisesRegex(ValueError, "Truncated optional"):
            self.inspect(blob)

    def test_wrong_magic(self):
        blob = self.make_xex()
        blob[:4] = b"NOPE"
        with self.assertRaisesRegex(ValueError, "Not an XEX2"):
            self.inspect(blob)


if __name__ == "__main__":
    unittest.main()
