#!/usr/bin/env python3
"""Smoke test for a WCAP1 replay with no game data.

Writes a synthetic capture (one triangle covering a 64x64 colour target, then a
resolve), two hand-written shaders that use the binding model of
wos_xenos_common.hlsli, compiles them with dxc, runs the replay and checks the
colour of the resolved picture.

    python3 tools/render/replay_smoke.py --replay wcap_replay_d3d12.exe --dxc dxc.exe --dxil [--warp]
    python3 tools/render/replay_smoke.py --replay wcap_replay --dxc dxc --spirv

--live (Direct3D 12 only) runs the replay as the host draws: shaders looked up
in a shader cache by their microcode, the frame drawn three times with one
renderer, and the picture presented scaled into a 128x96 image. With
--play wos_play_test.exe it then feeds the capture through the game window's
path (frames handed over as the GPU thread does) and checks its picture.
"""
import argparse
import hashlib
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
# Stand-in microcode: the cache names shaders by it, nothing translates it here.
CODE = {'vs': bytes(range(0, 96)), 'ps': bytes(range(96, 160))}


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
    for sid, (stype, kind) in enumerate(((0, 'vs'), (1, 'ps'))):
        code = CODE[kind]
        sh = struct.pack('<4I', sid, stype, 0x1000 * (sid + 1), len(code) // 4) + code
        out += b'SHDR' + struct.pack('<I', len(sh)) + sh

    def draw(initiator, changes):
        # vs 0, ps 1
        d = struct.pack('<8I', initiator, 0, 0, 0, 0, 1, 0, 0) + struct.pack('<I', len(changes))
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
    ap.add_argument('--live', action='store_true')
    ap.add_argument('--play')
    a = ap.parse_args()
    work = tempfile.mkdtemp(prefix='replay_smoke_')
    capture(os.path.join(work, 'smoke.wcap'))
    # The shader cache's names carry the version of the translation (kDxil in the renderer).
    ext = '4.dxil' if a.live else 'dxil' if a.dxil else 'spv'
    target = [] if a.dxil else ['-spirv', '-fspv-target-env=vulkan1.1']
    shader_dir = work
    if a.live:
        if not a.dxil:
            print('REPLAY_SMOKE_FAILED: --live needs --dxil')
            return 1
        shader_dir = os.path.join(work, 'cache')
        os.makedirs(shader_dir)
    for kind, src, profile in (('vs', VS, 'vs_6_0'), ('ps', PS, 'ps_6_0')):
        if a.live:
            # The key of wos_live.py: sha1(kind, interpolators, microcode); SQ_PROGRAM_CNTL is 0, so
            # pixel shaders take 1 interpolator and vertex shaders 16.
            h = hashlib.sha1()
            h.update(kind.encode())
            h.update(b'%d' % (1 if kind == 'ps' else 16))
            h.update(CODE[kind])
            name = '%s_%s' % (kind, h.hexdigest()[:20])
        else:
            name = 'vs_000' if kind == 'vs' else 'ps_001'
        with open(os.path.join(work, name + '.hlsl'), 'w') as f:
            f.write(src)
        subprocess.run([a.dxc] + target + ['-T', profile, '-E', 'main', '-HV', '2021', '-I', HERE,
                                           os.path.join(work, name + '.hlsl'), '-Fo',
                                           os.path.join(shader_dir, '%s.%s' % (name, ext))], check=True)
    out = os.path.join(work, 'out.png')
    cmd = [a.replay, os.path.join(work, 'smoke.wcap'), shader_dir, out] + (['--warp'] if a.warp else [])
    if a.live:
        cmd += ['--cache', '--repeat', '2', '--present', '128x96']
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    print(r.stdout)
    if r.returncode != 0:
        print('REPLAY_SMOKE_FAILED: replay exited with %d' % r.returncode)
        return 1
    if a.live and r.stdout.count('without shaders') != 3 or ' 0 draws drawn' in r.stdout:
        print('REPLAY_SMOKE_FAILED: expected three frames that draw')
        return 1
    want = tuple(round(c * 255) for c in COLOR[:3])
    # Live: the 64x64 picture fills 96x96 in the middle of 128x96, black bars at the sides.
    points = ((64, 48, want), (20, 4, want), (107, 91, want), (4, 48, (0, 0, 0)), (124, 48, (0, 0, 0))) if a.live \
        else ((1, 1, want), (32, 32, want), (62, 62, want))
    for x, y, expect in points:
        got = png_pixel(out, x, y)
        if any(abs(g - w) > 2 for g, w in zip(got, expect)):
            print('REPLAY_SMOKE_FAILED: pixel %d,%d is %s, want %s' % (x, y, got, expect))
            return 1
    if a.play:
        play_png = os.path.join(work, 'play.png')
        cmd = [a.play, os.path.join(work, 'smoke.wcap'), shader_dir, '5', play_png] + (['--warp'] if a.warp else [])
        r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
        print(r.stdout)
        if r.returncode != 0 or 'PLAY_TEST_OK' not in r.stdout:
            print('REPLAY_SMOKE_FAILED: wos_play_test exited with %d' % r.returncode)
            return 1
        # 64x64 picture in 256x144: 144x144 from x 56 to 200, black bars beside it.
        for x, y, expect in ((128, 72, want), (60, 4, want), (196, 140, want), (20, 72, (0, 0, 0)),
                             (236, 72, (0, 0, 0))):
            got = png_pixel(play_png, x, y)
            if any(abs(g - w) > 2 for g, w in zip(got, expect)):
                print('REPLAY_SMOKE_FAILED: play picture pixel %d,%d is %s, want %s' % (x, y, got, expect))
                return 1
    print('REPLAY_SMOKE_OK')
    return 0


if __name__ == '__main__':
    sys.exit(main())
