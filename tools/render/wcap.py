#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Reads WCAP1 frame captures (tools/boot_probe/wcap.h).

  wcap.py info capture.wcap                 draws, shaders, memory, render targets
  wcap.py shaders capture.wcap out_dir      microcode files + shaders.tsv (type, id,
                                            interpolators, position register per use)

A capture holds data from the user's own game: keep captures and anything
exported from them out of Git.
"""
import collections
import os
import struct
import sys

REG_COUNT = 0x10000
SQ_PROGRAM_CNTL = 0x2180
SQ_CONTEXT_MISC = 0x2181
RB_SURFACE_INFO = 0x2000
RB_COLOR_INFO = 0x2001
RB_DEPTH_INFO = 0x2002


def tag(s):
    return struct.unpack('<I', s.encode())[0]


T_REGS, T_SHDR, T_MEM, T_DRAW, T_END = (tag(t) for t in ('REGS', 'SHDR', 'MEM ', 'DRAW', 'END '))


class Capture:
    def __init__(self, path):
        self.regs0 = None
        self.shaders = {}      # id -> (type, address, bytes)
        self.memory = []       # (address, bytes)
        self.draws = []        # dict per draw
        with open(path, 'rb') as f:
            data = f.read()
        if data[:4] != b'WCAP':
            raise ValueError('not a WCAP file')
        self.version, self.frame, self.front = struct.unpack_from('<3I', data, 4)
        at = 16
        while at + 8 <= len(data):
            t, n = struct.unpack_from('<2I', data, at)
            at += 8
            body = data[at:at + n]
            at += n
            if t == T_REGS:
                self.regs0 = list(struct.unpack('<%dI' % REG_COUNT, body))
            elif t == T_SHDR:
                sid, stype, addr, dwords = struct.unpack_from('<4I', body)
                self.shaders[sid] = (stype, addr, body[16:16 + 4 * dwords])
            elif t == T_MEM:
                addr, size = struct.unpack_from('<2I', body)
                self.memory.append((addr, body[8:8 + size]))
            elif t == T_DRAW:
                call = struct.unpack_from('<8I', body)
                (count,) = struct.unpack_from('<I', body, 32)
                changes = [struct.unpack_from('<2I', body, 36 + 8 * i) for i in range(count)]
                self.draws.append({'initiator': call[0], 'index_base': call[1], 'index_size': call[2],
                                   'immediate': call[3], 'vs': call[4], 'ps': call[5],
                                   'vs_start': call[6], 'ps_start': call[7], 'changes': changes})
            elif t == T_END:
                break

    def states(self):
        """Yields (draw, register file) with the registers as they were at that draw."""
        regs = list(self.regs0)
        for d in self.draws:
            for r, v in d['changes']:
                regs[r] = v
            yield d, regs


def info(path):
    cap = Capture(path)
    print('frame %u, front buffer 0x%08X, %d draws, %d shaders, %d memory blocks (%.1f MB)' % (
        cap.frame, cap.front, len(cap.draws), len(cap.shaders), len(cap.memory),
        sum(len(b) for _, b in cap.memory) / 1048576.0))
    prims = collections.Counter()
    targets = collections.Counter()
    for d, regs in cap.states():
        prims[d['initiator'] & 0x3F] += 1
        targets[(regs[RB_SURFACE_INFO], regs[RB_COLOR_INFO], regs[RB_DEPTH_INFO])] += 1
    print('primitive types:', dict(prims))
    print('render targets (surface info, color info, depth info): draws')
    for (s, c, z), n in targets.most_common(12):
        print('  pitch %4u msaa %u  color base 0x%05X fmt %2u  depth base 0x%05X fmt %u: %d' % (
            s & 0x3FFF, (s >> 16) & 3, c & 0xFFF, (c >> 16) & 0xF, z & 0xFFF, (z >> 16) & 1, n))


def shaders(path, out_dir):
    cap = Capture(path)
    os.makedirs(out_dir, exist_ok=True)
    for sid, (stype, addr, code) in cap.shaders.items():
        with open(os.path.join(out_dir, '%s_%03u.bin' % ('ps' if stype else 'vs', sid)), 'wb') as f:
            f.write(code)
    uses = collections.Counter()
    for d, regs in cap.states():
        cntl, misc = regs[SQ_PROGRAM_CNTL], regs[SQ_CONTEXT_MISC]
        interp = ((cntl >> 20) & 0xF) + 1           # vs_export_count + 1
        param_gen = (cntl >> 18) & 1
        pos = (misc >> 8) & 0xFF if param_gen else 0xFF
        uses[(d['vs'], d['ps'], interp, pos)] += 1
    with open(os.path.join(out_dir, 'shaders.tsv'), 'w') as f:
        f.write('vs\tps\tinterpolators\tps_position_reg\tdraws\n')
        for (vs, ps, interp, pos), n in sorted(uses.items()):
            f.write('%u\t%u\t%u\t%u\t%u\n' % (vs, ps, interp, pos, n))
    print('%d shaders, %d vs/ps pairs -> %s' % (len(cap.shaders), len(uses), out_dir))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'info':
        info(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'shaders':
        shaders(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)
        sys.exit(2)
