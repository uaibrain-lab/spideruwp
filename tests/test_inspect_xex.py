"""Fictional, self-contained XEX2 headers only. No copyrighted data."""
import importlib.util
import io
import struct
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path


SPEC = importlib.util.spec_from_file_location(
    "inspect_xex", Path(__file__).resolve().parents[1] / "scripts" / "inspect_xex.py"
)
inspector = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(inspector)


def fake_xex():
    data = bytearray(0x3000)
    def u32(offset, value):
        struct.pack_into(">I", data, offset, value)
    def entry(index, key, value):
        struct.pack_into(">II", data, 24 + index * 8, key, value)
    struct.pack_into(">6I", data, 0, 0x58455832, 1, 0x1000, 0, 0x200, 6)
    entry(0, 0x40006, 0x500)
    entry(1, 0x3FF, 0x550)
    entry(2, 0x10100, 0x82001234)
    entry(3, 0x10201, 0x82000000)
    entry(4, 0x103FF, 0x600)
    entry(5, 0x200FF, 0x900)
    u32(0x200 + 4, 0x1000000)
    u32(0x200 + 0x178, 0xFFFFFFFF)
    struct.pack_into(">4I4BI", data, 0x500, 0x12345678, 1, 1, 0x41560815, 0, 0, 1, 1, 0)
    struct.pack_into(">IHH", data, 0x550, 8, 1, 1)
    names = b"xboxkrnl.exe\x00xam.xex\x00"
    first_offset = 0x600 + 12 + len(names)
    struct.pack_into(">3I", data, 0x600, 12 + len(names) + 80, len(names), 2)
    data[0x600 + 12: first_offset] = names
    for offset, index, count in ((first_offset, 0, 20), (first_offset + 40, 1, 9)):
        u32(offset, 40)
        struct.pack_into(">HH", data, offset + 36, index, count)
    u32(0x900, 20)
    data[0x904:0x90C] = b"D3D9\x00\x00\x00\x00"
    return data


class InspectXexTests(unittest.TestCase):
    def inspect(self, content):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fake.xex"
            path.write_bytes(content)
            return inspector.inspect_xex(path)

    def test_parses_metadata_and_import_totals(self):
        result = self.inspect(fake_xex())
        self.assertEqual("41560815", result["title_id"])
        self.assertEqual("12345678", result["media_id"])
        self.assertEqual(0x82001234, int(result["entry_point_hex"], 16))
        self.assertEqual(29, result["import_count"])
        self.assertEqual(["xboxkrnl.exe", "xam.xex"], [x["name"] for x in result["imports"]])
        self.assertEqual(["D3D9"], result["static_libraries"])
        self.assertEqual(1, result["encryption_type"])
        self.assertEqual(1, result["compression_type"])
        self.assertEqual(0x1000000, result["image_size_bytes"])
        self.assertEqual(64, len(result["sha256"]))

    def test_rejects_bad_magic(self):
        raw = fake_xex()
        raw[0:4] = b"FAKE"
        with self.assertRaisesRegex(inspector.XexError, "not an Xbox"):
            self.inspect(raw)

    def test_rejects_truncated_directory(self):
        raw = fake_xex()
        struct.pack_into(">I", raw, 20, 600)
        with self.assertRaisesRegex(inspector.XexError, "directory"):
            self.inspect(raw)

    def test_rejects_import_library_overrun(self):
        raw = fake_xex()
        # first record tries to extend past declared imports table
        struct.pack_into(">I", raw, 0x600 + 12 + len(b"xboxkrnl.exe\x00xam.xex\x00"), 0xFFFFFFFF)
        with self.assertRaisesRegex(inspector.XexError, "library size"):
            self.inspect(raw)

    def test_rejects_duplicate_optional_header(self):
        raw = fake_xex()
        struct.pack_into(">I", raw, 24 + 5 * 8, 0x40006)
        with self.assertRaisesRegex(inspector.XexError, "duplicate"):
            self.inspect(raw)

    def test_cli_rejects_wrong_title_id(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fake.xex"
            path.write_bytes(fake_xex())
            with redirect_stderr(io.StringIO()) as err:
                result = inspector.main([str(path), "--expect-title-id", "DEADBEEF"])
            self.assertEqual(2, result)
            self.assertIn("unexpected Title ID", err.getvalue())

    def test_cli_rejects_wrong_media_id(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fake.xex"
            path.write_bytes(fake_xex())
            with redirect_stderr(io.StringIO()) as err:
                result = inspector.main([str(path), "--expect-media-id", "FFFFFFFF"])
            self.assertEqual(2, result)
            self.assertIn("unexpected Media ID", err.getvalue())

    def test_cli_json_output_is_metadata_only(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fake.xex"
            path.write_bytes(fake_xex())
            with redirect_stdout(io.StringIO()) as out:
                code = inspector.main([str(path), "--json"])
            self.assertEqual(0, code)
            self.assertIn('"import_count": 29', out.getvalue())
            self.assertNotIn('"raw_bytes"', out.getvalue())


if __name__ == "__main__":
    unittest.main()
