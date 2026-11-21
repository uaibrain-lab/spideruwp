"""Synthetic x64 launcher package allowlist regression. No commercial files."""
import pathlib
import shutil
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from generate_launcher_assets import ASSETS, image  # noqa: E402

def _generate(destination):
    destination.mkdir(exist_ok=True)
    for name, dims in ASSETS.items():
        (destination / name).write_bytes(image(*dims))
from verify_launcher_layout import verify  # noqa: E402

class LauncherLayoutTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = pathlib.Path(self.temp.name)
        shutil.copy(ROOT / "uwp/LauncherAppxManifest.xml", self.root / "AppxManifest.xml")
        _generate(self.root / "Assets")
        pe = bytearray(0x100)
        pe[:2] = b"MZ"
        pe[0x3c:0x40] = (0x80).to_bytes(4, "little")
        pe[0x80:0x86] = b"PE\\x00\\x00\\x64\\x86"
        (self.root / "wos_uwp_launcher.exe").write_bytes(pe)

    def test_valid_synthetic_amd64(self):
        self.assertTrue(verify(self.root))

    def test_rejects_game_or_surplus_file(self):
        (self.root / "default.xex").write_bytes(b"not commercial game content")
        with self.assertRaises(ValueError):
            verify(self.root)

    def test_rejects_non_amd64(self):
        path = self.root / "wos_uwp_launcher.exe"
        pe = bytearray(path.read_bytes())
        pe[0x84:0x86] = b"\\x4c\\x01"
        path.write_bytes(pe)
        with self.assertRaises(ValueError):
            verify(self.root)

    def test_rejects_wrong_executable_or_manifest(self):
        text = (self.root / "AppxManifest.xml").read_text(encoding="utf-8")
        (self.root / "AppxManifest.xml").write_text(
            text.replace("SpiderUWP.FileLauncher", "Wrong.Identity"), encoding="utf-8")
        with self.assertRaises(ValueError):
            verify(self.root)

    def test_rejects_symlink(self):
        link = self.root / "extra.link"
        try:
            link.symlink_to(self.root / "wos_uwp_launcher.exe")
        except (NotImplementedError, OSError):
            self.skipTest("symlink creation unavailable")
        with self.assertRaises(ValueError):
            verify(self.root)

if __name__ == "__main__":
    unittest.main()
