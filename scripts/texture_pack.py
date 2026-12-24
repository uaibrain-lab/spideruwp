# SPDX-License-Identifier: MIT
"""Makes the file of better textures the renderer reads (WOS_TEXTURES).

    python scripts/texture_pack.py <work folder> --upscaler <realesrgan-ncnn-vulkan.exe>
                                   --texconv <texconv.exe> [--out <file.wtp>] [--only <hash>...]

<work>/jogo      the game's, <hash>.dds: from tools/render/extract_textures.cpp (with their
                 names in names.txt) or met in play (WOS_TEXTURE_DUMP)
<work>/minhas    pictures made by hand: <hash>.png wins over an enlarged one
<work>/novas     what goes into the file (<hash>.dds); done ones are not made again

Colour and alpha are enlarged each by itself (alpha is often a mask, not
transparency), with the picture repeated around its edges so that what tiles
still tiles, and are pulled back to the game's own colours. Normal maps, light
maps and flat pictures are left alone. All of it is made from the user's own
game: private, never in Git.
"""
import argparse, os, shutil, struct, subprocess, sys
import numpy as np
from PIL import Image

PAD = 16
Image.MAX_IMAGE_PIXELS = None


OTHER = {'nor', 'nor1', 'norm', 'nrm', 'n', 'hgt', 'spe', 'spec', 'spx', 'map', 'lod', 'sg', 'b', 'mask', 'msk'}


def kind(a, name=''):
    """What a texture is for, from its name and pixels: 'colour', or why it is left alone."""
    end = name.lower().rsplit('_', 1)[-1]
    if end in OTHER:
        return end
    rgb = a[..., :3].astype(int)
    h, w = rgb.shape[:2]
    if min(w, h) < 32 or max(w, h) > 2048:
        return 'size'
    if rgb.std(axis=(0, 1)).max() < 2.5:
        return 'flat'
    mean = rgb.mean(axis=(0, 1))
    if mean[2] > 170 and abs(mean[0] - 128) < 40 and abs(mean[1] - 128) < 40:
        return 'normal'
    if a[..., 3].std() > 2 and np.abs(rgb[..., 0] - rgb[..., 2]).mean() < 6 and abs(np.median(rgb) - 128) < 12 and rgb.std() < 45:
        return 'normal'  # x in alpha, y in colour
    if (w, h) in ((1024, 512), (2048, 1024), (1024, 2048)) and (rgb.max(2) - rgb.min(2)).mean() > 70:
        return 'light'
    return 'colour'


def enlarge(jobs, folder, tool, model):
    """jobs: name -> RGB array. Returns name -> array four times as large."""
    a, b = os.path.join(folder, 'in'), os.path.join(folder, 'out')
    for d in (a, b):
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
    for n, x in jobs.items():
        Image.fromarray(np.pad(x, ((PAD, PAD), (PAD, PAD), (0, 0)), 'wrap')).save(os.path.join(a, n + '.png'))
    subprocess.run([tool, '-i', a, '-o', b, '-n', model, '-s', '4', '-f', 'png'], check=True, stderr=subprocess.DEVNULL)
    out = {}
    for n in jobs:
        x = np.array(Image.open(os.path.join(b, n + '.png')).convert('RGB'))
        out[n] = x[PAD * 4:-PAD * 4, PAD * 4:-PAD * 4]
    return out


def resize(x, w, h, how):
    return np.stack([np.array(Image.fromarray(x[..., i].astype(np.float32)).resize((w, h), how)) for i in range(x.shape[2])], 2)


def faithful(big, small):
    """Takes the enlarged picture back to the game's own colours: only its detail is new."""
    h, w = small.shape[:2]
    off = small.astype(np.float32) - resize(big, w, h, Image.BOX)
    return np.clip(big + resize(off, big.shape[1], big.shape[0], Image.BICUBIC) + .5, 0, 255).astype(np.uint8)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('work')
    p.add_argument('--upscaler', required=True)
    p.add_argument('--texconv', required=True)
    p.add_argument('--model', default='realesrgan-x4plus')
    p.add_argument('--largest', type=int, default=2048)
    p.add_argument('--batch', type=int, default=24)
    p.add_argument('--only', nargs='*')
    p.add_argument('--first', help='a folder whose textures are made before the others')
    p.add_argument('--out')
    o = p.parse_args()
    game, mine, new, tmp = (os.path.join(o.work, d) for d in ('jogo', 'minhas', 'novas', 'tmp'))
    for d in (mine, new, tmp):
        os.makedirs(d, exist_ok=True)
    names = o.only or sorted(f[:-4] for f in os.listdir(game) if f.endswith('.dds'))
    known = {}
    if os.path.exists(os.path.join(game, 'names.txt')):
        with open(os.path.join(game, 'names.txt'), encoding='latin-1') as f:
            known = {w[0]: w[4] for w in (x.split() for x in f) if len(w) > 5}
    if o.first:
        soon = {f[:-4] for f in os.listdir(o.first)}
        names.sort(key=lambda n: n not in soon)
    left, todo = {}, []
    for n in names:
        done, own = os.path.join(new, n + '.dds'), os.path.join(mine, n + '.png')
        if os.path.exists(done) and not (os.path.exists(own) and os.path.getmtime(own) > os.path.getmtime(done)):
            continue
        a = np.array(Image.open(os.path.join(game, n + '.dds')).convert('RGBA'))
        k = 'colour' if os.path.exists(own) else kind(a, known.get(n, ''))
        if k == 'colour':
            todo.append((n, a))
        else:
            left[k] = left.get(k, 0) + 1
    print('to make:', len(todo), ' left alone:', left, flush=True)
    for at in range(0, len(todo), o.batch):
        part, jobs = todo[at:at + o.batch], {}
        for n, a in part:
            if os.path.exists(os.path.join(mine, n + '.png')):
                continue
            jobs[n] = a[..., :3]
            if a[..., 3].std() > 1:
                jobs[n + '_a'] = np.repeat(a[..., 3:], 3, 2)
        big = enlarge(jobs, tmp, o.upscaler, o.model) if jobs else {}
        png = os.path.join(tmp, 'png')
        shutil.rmtree(png, ignore_errors=True)
        os.makedirs(png)
        for n, a in part:
            own = os.path.join(mine, n + '.png')
            if os.path.exists(own):
                x = np.array(Image.open(own).convert('RGBA'))
            else:
                x = faithful(big[n], a[..., :3])
                al = faithful(big[n + '_a'], jobs[n + '_a'])[..., :1] if n + '_a' in big else np.full(x.shape[:2] + (1,), a[0, 0, 3], np.uint8)
                x = np.concatenate([x, al], 2)
            m = max(x.shape[:2]) / o.largest
            im = Image.fromarray(x)
            if m > 1:
                im = Image.merge('RGBA', [c.resize((round(x.shape[1] / m), round(x.shape[0] / m)), Image.LANCZOS) for c in im.split()])
            im.save(os.path.join(png, n + '.png'), compress_level=1)
        subprocess.run([o.texconv, '-nologo', '-y', '-m', '0', '-sepalpha', '-if', 'BOX', '-f', 'BC7_UNORM', '-bc', 'q', '-dx10', '-o', new,
                        os.path.join(png, '*.png')], check=True, stdout=subprocess.DEVNULL)
        print(min(at + o.batch, len(todo)), 'of', len(todo), flush=True)
    if not o.out:
        return
    entries = []
    for f in sorted(os.listdir(new)):
        if not f.lower().endswith('.dds'):
            continue
        path = os.path.join(new, f)
        with open(path, 'rb') as s:
            h = s.read(148)
        height, width = struct.unpack('<2I', h[12:20])
        mips, fmt = struct.unpack('<I', h[28:32])[0] or 1, struct.unpack('<I', h[128:132])[0]
        entries.append((int(f[:16], 16), path, os.path.getsize(path) - 148, width, height, fmt, mips))
    entries.sort()
    at = 16 + 40 * len(entries)
    with open(o.out + '.part', 'wb') as s:
        s.write(b'WTEX0001' + struct.pack('<2I', len(entries), 0))
        for e in entries:
            s.write(struct.pack('<2Q6I', e[0], at, *e[2:], 0))
            at += e[2]
        for e in entries:
            with open(e[1], 'rb') as f:
                f.seek(148)
                shutil.copyfileobj(f, s, 1 << 20)
    os.replace(o.out + '.part', o.out)
    print('%d textures, %.0f MB: %s' % (len(entries), at / 1e6, o.out))


if __name__ == '__main__':
    main()
