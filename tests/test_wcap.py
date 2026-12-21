# SPDX-License-Identifier: MIT
"""tools/render/wcap.py reads the WCAP1 layout that tools/boot_probe/wcap.h writes."""
import importlib.util
import os
import struct
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SPEC = importlib.util.spec_from_file_location('wcap', os.path.join(HERE, '..', 'tools', 'render', 'wcap.py'))
wcap = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(wcap)


def chunk(tag, body):
    return tag.encode() + struct.pack('<I', len(body)) + body


def synthetic_capture():
    regs = [0] * wcap.REG_COUNT
    regs[wcap.SQ_PROGRAM_CNTL] = (2 << 20) | (1 << 18)  # 3 interpolators, param gen
    regs[wcap.SQ_CONTEXT_MISC] = 5 << 8
    data = b'WCAP' + struct.pack('<3I', 1, 42, 0x1000)
    data += chunk('REGS', struct.pack('<%dI' % wcap.REG_COUNT, *regs))
    data += chunk('SHDR', struct.pack('<4I', 0, 0, 0x4000, 2) + b'\x00\x01\x02\x03\x04\x05\x06\x07')
    data += chunk('SHDR', struct.pack('<4I', 1, 1, 0x5000, 1) + b'\x08\x09\x0a\x0b')
    data += chunk('MEM ', struct.pack('<2I', 0x8000, 4) + b'\xaa\xbb\xcc\xdd')
    draw = struct.pack('<8I', (6 << 16) | 4, 0x8000, 6, 0, 0, 1, 0, 0)
    data += chunk('DRAW', draw + struct.pack('<I', 1) + struct.pack('<2I', wcap.RB_SURFACE_INFO, 1280))
    data += chunk('DRAW', draw + struct.pack('<I', 1) + struct.pack('<2I', wcap.SQ_CONTEXT_MISC, 7 << 8))
    data += chunk('END ', b'')
    return data


class WcapTests(unittest.TestCase):
    def setUp(self):
        fd, self.path = tempfile.mkstemp(suffix='.wcap')
        with os.fdopen(fd, 'wb') as f:
            f.write(synthetic_capture())

    def tearDown(self):
        os.remove(self.path)

    def test_parse(self):
        cap = wcap.Capture(self.path)
        self.assertEqual((cap.frame, cap.front), (42, 0x1000))
        self.assertEqual(len(cap.draws), 2)
        self.assertEqual(cap.shaders[1], (1, 0x5000, b'\x08\x09\x0a\x0b'))
        self.assertEqual(cap.memory, [(0x8000, b'\xaa\xbb\xcc\xdd')])

    def test_states_apply_changes_in_order(self):
        seen = [(regs[wcap.RB_SURFACE_INFO], regs[wcap.SQ_CONTEXT_MISC]) for _, regs in wcap.Capture(self.path).states()]
        self.assertEqual(seen, [(1280, 5 << 8), (1280, 7 << 8)])

    def test_shader_export(self):
        with tempfile.TemporaryDirectory() as out:
            wcap.shaders(self.path, out)
            with open(os.path.join(out, 'shaders.tsv')) as f:
                rows = f.read().splitlines()
            self.assertEqual(rows[1:], ['0\t1\t3\t5\t1', '0\t1\t3\t7\t1'])
            self.assertTrue(os.path.exists(os.path.join(out, 'vs_000.bin')))

    def test_rejects_other_files(self):
        with open(self.path, 'wb') as f:
            f.write(b'NOPE' + bytes(12))
        with self.assertRaises(ValueError):
            wcap.Capture(self.path)


if __name__ == '__main__':
    unittest.main()
