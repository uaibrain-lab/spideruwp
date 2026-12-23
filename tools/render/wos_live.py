#!/usr/bin/env python3
"""Draws the frames the probe records while the game runs.

    WOS_LIVE_DIR=live WOS_LIVE_EVERY=10 ./wos_boot_probe default.xex ...   (probe side)
    python3 tools/render/wos_live.py live cache frames XENOS_HLSL DXC WCAP_REPLAY

For each live/live_<frame>.wcap (oldest first) it exports the frame's shaders,
translates and compiles only those the cache does not hold yet, draws the frame
with wcap_replay into frames/frame_<frame>.png and deletes the recording.

The cache keys each shader by its microcode, stage and interpolator count and
keeps the HLSL, SPIR-V (Vulkan) and DXIL (Direct3D 12) of every shader seen so
far, so a later run, or the UWP build, starts with them translated: this is the
shader pre-cache. Everything in the cache comes from the game: keep it private.

Options: --once (draw what is there and stop), --exposure X (brighten float
targets), --keep (keep the recordings).

    python3 tools/render/wos_live.py --pending cache XENOS_HLSL DXC

translates the shaders a Direct3D 12 host (wcap_replay_d3d12 --cache, the UWP
build) met but did not have, which it leaves in cache/pending, so the next run
draws them. Add --dxil-only when the DXC has no SPIR-V back end (the one in the
Windows SDK): the Direct3D 12 hosts need only the DXIL.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import wcap  # noqa: E402


DXIL = '.4.dxil'  # with the version of the translation (kDxil in wos_d3d12_renderer.cpp)


def shader_key(kind, code, interp):
    h = hashlib.sha1()
    h.update(kind.encode())
    h.update(b'%d' % interp)
    h.update(code)
    return h.hexdigest()[:20]


class ShaderCache:
    def __init__(self, root, xenos_hlsl, dxc, dxil_only=False):
        self.root, self.xenos_hlsl, self.dxc = root, xenos_hlsl, dxc
        self.dxil_only = dxil_only
        os.makedirs(root, exist_ok=True)
        self.include = os.path.join(root, 'include.hlsli')
        with open(self.include, 'w') as f:
            f.write('#include "wos_xenos_common.hlsli"\n')
        self.hits = self.misses = self.failed = 0

    def compile(self, kind, code, interp):
        """Returns the cached SPIR-V path (the DXIL with dxil_only) for one shader, translating it on first sight."""
        key = shader_key(kind, code, interp)
        base = os.path.join(self.root, '%s_%s' % (kind, key))
        out = base + (DXIL if self.dxil_only else '.spv')
        if os.path.exists(out):
            self.hits += 1
            return out
        if os.path.exists(base + '.failed'):
            self.hits += 1
            return None
        self.misses += 1
        with open(base + '.bin', 'wb') as f:
            f.write(code)
        profile = 'vs_6_0' if kind == 'vs' else 'ps_6_0'
        log = open(base + '.log', 'w')
        # Above the count: 1 + the register that receives the pixel position (param gen), or 0.
        # Bit 30: the variant for draws without alpha test. Bit 29: a vertex shader that
        # exports only that many.
        solid, position = (interp >> 30) & 1, (interp >> 8) & 0xFFFF
        args = [str(interp & (0xFF | 1 << 29))] + ([str(position - 1)] if position else [])
        ok = subprocess.run([self.xenos_hlsl, '--ucode', kind, base + '.bin', base + '.hlsl', self.include] + args, stdout=log, stderr=log).returncode == 0
        outputs = [['-Fo', base + DXIL]]
        if not self.dxil_only:
            outputs.insert(0, ['-spirv', '-fspv-target-env=vulkan1.1', '-Fo', base + '.spv'])
        for args in outputs:
            ok = ok and subprocess.run([self.dxc] + (['-D', 'WOS_SOLID=1'] if solid else []) + args[:-2] + ['-T', profile, '-E', 'main', '-HV', '2021',
                                                                 '-I', HERE, base + '.hlsl'] + args[-2:],
                                       stdout=log, stderr=log).returncode == 0
        log.close()
        if not ok:
            self.failed += 1
            open(base + '.failed', 'w').close()
            for ext in ('.spv', DXIL):
                if os.path.exists(base + ext):
                    os.remove(base + ext)
            return None
        return out

    def rectlist(self):
        path = os.path.join(self.root, 'rectlist_gs.spv')
        src = os.path.join(HERE, 'wos_rectlist_gs.hlsl')
        if not self.dxil_only and not os.path.exists(path):
            subprocess.run([self.dxc, '-spirv', '-fspv-target-env=vulkan1.1', '-T', 'gs_6_0', '-E', 'main',
                            src, '-Fo', path], check=True, stdout=subprocess.DEVNULL)
        dxil = os.path.join(self.root, 'rectlist_gs.dxil')
        if not os.path.exists(dxil):
            subprocess.run([self.dxc, '-T', 'gs_6_0', '-E', 'main', src, '-Fo', dxil], check=True,
                           stdout=subprocess.DEVNULL)
        return path

    def translate_pending(self):
        """Translates what a Direct3D 12 host left in pending/ (<kind>_<key>.bin + .interp)."""
        pending = os.path.join(self.root, 'pending')
        done = 0
        for n in sorted(os.listdir(pending)) if os.path.isdir(pending) else []:
            if not n.endswith('.bin'):
                continue
            name = n[:-4]
            kind = name.split('_', 1)[0]
            code = open(os.path.join(pending, n), 'rb').read()
            interp_path = os.path.join(pending, name + '.interp')
            interp = int(open(interp_path).read().strip() or 16) if os.path.exists(interp_path) else 16
            if kind not in ('vs', 'ps') or '%s_%s' % (kind, shader_key(kind, code, interp)) != name:
                print('pending: %s does not match its microcode, skipped' % n)
                continue
            self.compile(kind, code, interp)
            for ext in ('.bin', '.interp'):
                if os.path.exists(os.path.join(pending, name + ext)):
                    os.remove(os.path.join(pending, name + ext))
            done += 1
        self.rectlist()
        return done


def draw_frame(path, cache, out_dir, replay, exposure):
    cap = wcap.Capture(path)
    work = tempfile.mkdtemp(prefix='wos_live_')
    try:
        wcap.shaders(path, work)  # microcode and shaders.tsv (interpolators per pixel shader)
        interp = {}
        with open(os.path.join(work, 'shaders.tsv')) as f:
            next(f)
            for line in f:
                vs, ps, n, _pos, _draws = (int(x) for x in line.split())
                interp.setdefault(ps, n)
        for sid, (stype, _addr, code) in cap.shaders.items():
            kind = 'ps' if stype else 'vs'
            spv = cache.compile(kind, code, interp.get(sid, 16) if stype else 16)
            if spv:
                os.link(spv, os.path.join(work, '%s_%03u.spv' % (kind, sid)))
        os.link(cache.rectlist(), os.path.join(work, 'rectlist_gs.spv'))
        out = os.path.join(out_dir, 'frame_%06u.png' % cap.frame)
        env = dict(os.environ)
        if exposure:
            env['WOS_REPLAY_EXPOSURE'] = str(exposure)
        started = time.time()
        r = subprocess.run([replay, path, work, out], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True)
        summary = [l for l in r.stdout.splitlines() if l.startswith('[replay] frame')]
        print('frame %u: %u draws, %s, %.1f s' % (cap.frame, len(cap.draws),
                                                    summary[0].split(': ', 1)[1] if summary else 'replay failed',
                                                    time.time() - started), flush=True)
        return r.returncode == 0
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    args = sys.argv[1:]
    dxil_only = '--dxil-only' in args
    if dxil_only:
        args.remove('--dxil-only')
    if len(args) == 4 and args[0] == '--pending':
        cache = ShaderCache(args[1], args[2], args[3], dxil_only)
        n = cache.translate_pending()
        print('pending: %d shaders, %d translated, %d failed' % (n, n - cache.failed, cache.failed))
        return 0
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('live_dir')
    ap.add_argument('cache_dir')
    ap.add_argument('out_dir')
    ap.add_argument('xenos_hlsl')
    ap.add_argument('dxc')
    ap.add_argument('replay')
    ap.add_argument('--once', action='store_true')
    ap.add_argument('--keep', action='store_true')
    ap.add_argument('--exposure', type=float, default=0)
    a = ap.parse_args()
    os.makedirs(a.out_dir, exist_ok=True)
    cache = ShaderCache(a.cache_dir, a.xenos_hlsl, a.dxc)
    while True:
        names = sorted(n for n in os.listdir(a.live_dir) if n.startswith('live_') and n.endswith('.wcap'))
        for n in names:
            path = os.path.join(a.live_dir, n)
            draw_frame(path, cache, a.out_dir, a.replay, a.exposure)
            if not a.keep:
                os.remove(path)
            print('shader cache: %d reused, %d translated, %d failed' % (cache.hits, cache.misses, cache.failed),
                  flush=True)
        if a.once:
            return 0
        if not names:
            time.sleep(1)


if __name__ == '__main__':
    sys.exit(main())
