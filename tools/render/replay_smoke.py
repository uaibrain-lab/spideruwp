#!/usr/bin/env python3
"""Smoke test for a WCAP1 replay with no game data.

Writes a synthetic capture (one triangle covering a 64x64 colour target, then a
resolve), two hand-written shaders that use the binding model of
wos_xenos_common.hlsli, compiles them with dxc, runs the replay and checks the
colour of the resolved picture.

    python3 tools/render/replay_smoke.py --replay wcap_replay_d3d12.exe --dxc dxc.exe --dxil [--warp]
    python3 tools/render/replay_smoke.py --replay wcap_replay --dxc dxc --spirv
"""
import argparse
import os
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REG_COUNT = 0x10000

VS = r'''
#include "wos_xenos_common.hlsli"
struct O { float4 pos : SV_Position; float4 t0 : TEXCOORD0; };
O main(uint id : SV_VertexID)
{
    O o;
    // A triangle in screen pixels (viewport transform off) that covers 0..64 x 0..64.
    float2 p = float2(id == 1 ? 130.0 : -1.0, id == 2 ? 130.0 : -1.0);
    o.pos = wos_position(float4(p, 0.5, 1.0));
    o.t0 = float4(p, 0, 1);
    return o;
}
'''

PS = r'''
#define WOS_PIXEL_SHADER
#include "wos_xenos_common.hlsli"
float4 main(float4 pos : SV_Position, float4 t0 : TEXCOORD0) : SV_Target0
{
    return C(0);
}
'''

COLOR = (0.25, 0.5, 0.75, 1.0)


def capture(path):
    regs = [0] * REG_COUNT
    regs[0x2000] = 64                 # RB_SURFACE_INFO: pitch 64
    regs[0x2001] = 0                  # RB_COLOR_INFO: EDRAM base 0, 8_8_8_8
    regs[0x2002] = 0x400              # RB_DEPTH_INFO: elsewhere in EDRAM
    regs[0x2081] = 0                  # window scissor 0,0 .. 64,64
    regs[0x2082] = 64 | (64 << 16)
    regs[0x200F] = 64 | (64 << 16)    # screen scissor
    regs[0x2104] = 0xF                # colour mask
    regs[0x2201] = 0x00010001         # blend: one, zero (off)
    regs[0x2206] = 0                  # viewport transform off: positions are pixels
    regs[0x2208] = 4                  # RB_MODECONTROL: colour + depth
    for i, v in enumerate(COLOR):     # pixel shader constant 0
        regs[0x4400 + i] = struct.unpack('<I', struct.pack('<f', v))[0]
    out = bytearray(b'WCAP' + struct.pack('<III', 1, 1, 0))
    body = struct.pack('<%dI' % REG_COUNT, *regs)
    out += b'REGS' + struct.pack('<I', len(body)) + body

    def draw(initiator, changes):
        d = struct.pack('<8I', initiator, 0, 0, 0, 0, 0, 0, 0) + struct.pack('<I', len(changes))
        for r, v in changes:
            d += struct.pack('<II', r, v)
        return b'DRAW' + struct.pack('<I', len(d)) + d

    # Triangle list (4), indices auto-generated (source 2 << 6), 3 vertices.
    out += draw(4 | (2 << 6) | (3 << 16), [])
    # Resolve: RB_MODECONTROL copy, colour 0 to 0x100000 as 64x64 8_8_8_8.
    out += draw(4 | (2 << 6) | (3 << 16), [(0x2208, 6), (0x2318, 0), (0x2319, 0x100000),
                                           (0x231A, 64 | (64 << 16)), (0x231B, 6 << 7)])
    out += b'END ' + struct.pack('<I', 0)
    with open(path, 'wb') as f:
        f.write(out)


def png_pixel(path, x, y):
    data = open(path, 'rb').read()
    assert data[:8] == b'\x89PNG\r\n\x1a\n', 'not a PNG'
    at, idat, w = 8, b'', 0
    while at < len(data):
        n, kind = struct.unpack('>I4s', data[at:at + 8])
        chunk = data[at + 8:at + 8 + n]
        if kind == b'IHDR':
            w, _h, depth, ctype = struct.unpack('>IIBB', chunk[:10])
            assert depth == 8 and ctype in (2, 6), 'unexpected PNG format'
            bpp = 3 if ctype == 2 else 4
        elif kind == b'IDAT':
            idat += chunk
        at += 12 + n
    raw = zlib.decompress(idat)
    stride = w * bpp
    prev = bytearray(stride)
    rows = []
    for r in range(y + 1):
        line = raw[r * (stride + 1):(r + 1) * (stride + 1)]
        ftype, cur = line[0], bytearray(line[1:])
        for i in range(stride):
            a = cur[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if ftype == 1:
                cur[i] = (cur[i] + a) & 255
            elif ftype == 2:
                cur[i] = (cur[i] + b) & 255
            elif ftype == 3:
                cur[i] = (cur[i] + (a + b) // 2) & 255
            elif ftype == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                cur[i] = (cur[i] + (a if pa <= pb and pa <= pc else (b if pb <= pc else c))) & 255
        rows.append(cur)
        prev = cur
    return tuple(rows[y][x * bpp:x * bpp + 3])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--replay', required=True)
    ap.add_argument('--dxc', required=True)
    kind = ap.add_mutually_exclusive_group(required=True)
    kind.add_argument('--dxil', action='store_true')
    kind.add_argument('--spirv', action='store_true')
    ap.add_argument('--warp', action='store_true')
    a = ap.parse_args()
    work = tempfile.mkdtemp(prefix='replay_smoke_')
    capture(os.path.join(work, 'smoke.wcap'))
    ext = 'dxil' if a.dxil else 'spv'
    target = [] if a.dxil else ['-spirv', '-fspv-target-env=vulkan1.1']
    for name, src, profile in (('vs_000', VS, 'vs_6_0'), ('ps_000', PS, 'ps_6_0')):
        with open(os.path.join(work, name + '.hlsl'), 'w') as f:
            f.write(src)
        subprocess.run([a.dxc] + target + ['-T', profile, '-E', 'main', '-HV', '2021', '-I', HERE,
                                           os.path.join(work, name + '.hlsl'), '-Fo',
                                           os.path.join(work, '%s.%s' % (name, ext))], check=True)
    out = os.path.join(work, 'out.png')
    cmd = [a.replay, os.path.join(work, 'smoke.wcap'), work, out] + (['--warp'] if a.warp else [])
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    print(r.stdout)
    if r.returncode != 0:
        print('REPLAY_SMOKE_FAILED: replay exited with %d' % r.returncode)
        return 1
    want = tuple(round(c * 255) for c in COLOR[:3])
    for x, y in ((1, 1), (32, 32), (62, 62)):
        got = png_pixel(out, x, y)
        if any(abs(g - w) > 2 for g, w in zip(got, want)):
            print('REPLAY_SMOKE_FAILED: pixel %d,%d is %s, want %s' % (x, y, got, want))
            return 1
    print('REPLAY_SMOKE_OK')
    return 0


if __name__ == '__main__':
    sys.exit(main())
