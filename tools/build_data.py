#!/usr/bin/env python3
"""Build the FNaF: Sister Location PS Vita game data from your own Android APK (version 2.0.6).

usage:
    python tools/build_data.py fnafsl.apk [--out fnafsl_data] [--vpk FNaFSL_Vita.vpk]

Writes <out>/game/ with:
    game.ccn      the game's application.ccn without its image bank
    images.pak    all images, pre-scaled to the Vita screen, in GPU texture formats
    snd/sNNNN.ogg all sounds as Ogg Vorbis (needs ffmpeg on PATH)

With --vpk, also writes <out>/FNaFSL_Vita_full.vpk: the given VPK with the data inside
(installed to app0:data/). Keep that file for yourself: it contains the game's files.
"""
import argparse, io, json, os, struct, subprocess, sys, tempfile, zipfile
from multiprocessing import Pool

import numpy as np
from PIL import Image
import lz4.block

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from imgdec import decode, iter_images   # noqa: E402
from ccn import read_ois, read_events, R  # noqa: E402
import collections

SX, SY = 960 / 1280, 544 / 720  # images are stored at exactly the Vita's screen scale (set from the app header)
MAXTEX = 4096                    # largest texture the Vita GPU takes


def chunks(d):
    p = 16
    while p + 8 <= len(d):
        cid, fl, sz = struct.unpack_from('<HHI', d, p)
        yield cid, p, sz
        p += 8 + sz
        if cid == 0x7F7F:
            break


def kyso_images(d, oi_pos):
    hs = set()
    ois = read_ois(d, oi_pos).values()
    ktypes = {o['type'] for o in ois if o['type'] >= 32 and o.get('name', '').upper().endswith('KYSO')}
    for o in ois:
        if o['type'] not in ktypes:
            continue
        ed = o['oc'].get('extdata', b'')
        if len(ed) < 26:
            continue
        p = 24
        n = struct.unpack_from('<h', ed, p)[0]
        p += 2
        for i in range(n):
            hs.add(struct.unpack_from('<h', ed, p + 2 * i)[0])
    return hs


def _setscale(sx, sy):
    global SX, SY
    SX, SY = sx, sy


def find_keys(d, oi_pos):
    """Object handles are XOR-obfuscated with per-build keys. Find them from how the events use objects."""
    raw = {}
    p = oi_pos; n = struct.unpack_from('<i', d, p)[0]; p += 4
    for i in range(n):
        while True:
            cid, fl, sz = struct.unpack_from('<HHI', d, p)
            if cid == 0x4444:
                h, t = struct.unpack_from('<hh', d, p + 8)
                raw[h] = t
            p += 8 + sz
            if cid == 0x7F7F:
                break
    pairs = collections.Counter(); frames = []
    for cid, fp, sz in chunks(d):
        if cid == 0x3333:
            evo = set(); los = []
            q = fp + 8
            while True:
                c2, f2, s2 = struct.unpack_from('<HHI', d, q)
                if c2 == 0x333D:
                    info, groups = read_events(R(d, q + 8), q + 8 + s2)
                    for g in groups:
                        for e in g['conds'] + g['acts']:
                            lo = e['code'] & 0xffff
                            lo = lo - 65536 if lo >= 32768 else lo
                            if lo >= 2 and e['oi'] >= 0:
                                pairs[(e['oi'], lo)] += 1
                                evo.add(e['oi'])
                if c2 == 0x3338:
                    m = struct.unpack_from('<i', d, q + 8)[0]
                    los = [struct.unpack_from('<h', d, q + 12 + 20 * k + 2)[0] for k in range(m)]
                q += 8 + s2
                if c2 == 0x7F7F:
                    break
            frames.append((evo, los))
    hk = max(range(256), key=lambda k: sum(c for (oi, ty), c in pairs.items() if raw.get(oi ^ k) == ty))
    handles = {h ^ hk for h in raw}
    lk = max(range(256), key=lambda k: sum(len(evo & {x ^ k for x in los}) for evo, los in frames))
    return hk, lk


def normalize_keys(d, oi_pos, hk, lk):
    """Rewrite handles to the keys the runtime expects (29 for objects, 50 for frame instances)."""
    d = bytearray(d)
    p = oi_pos; n = struct.unpack_from('<i', d, p)[0]; p += 4
    for i in range(n):
        while True:
            cid, fl, sz = struct.unpack_from('<HHI', d, p)
            if cid == 0x4444:
                h = struct.unpack_from('<h', d, p + 8)[0]
                struct.pack_into('<h', d, p + 8, (h ^ hk ^ 29))
            p += 8 + sz
            if cid == 0x7F7F:
                break
    for cid, fp, sz in chunks(bytes(d)):
        if cid == 0x3333:
            q = fp + 8
            while True:
                c2, f2, s2 = struct.unpack_from('<HHI', d, q)
                if c2 == 0x3338:
                    m = struct.unpack_from('<i', d, q + 8)[0]
                    for k in range(m):
                        o = q + 12 + 20 * k + 2
                        struct.pack_into('<h', d, o, struct.unpack_from('<h', d, o)[0] ^ lk ^ 50)
                q += 8 + s2
                if c2 == 0x7F7F:
                    break
    return bytes(d)


def align8(x):
    return (x + 7) & ~7


def conv(item):
    h, hdr, data, kyso = item
    fmt, _, w, hh, hx, hy, ax, ay = hdr
    a = decode(fmt, w, hh, data)
    has_alpha = fmt in (0, 1, 2) and bool((a[:, :, 3] < 255).any())
    k = 0.5 if kyso else 1.0
    tw = max(1, round(w * SX * k))
    th = max(1, round(hh * SY * k))
    if tw > MAXTEX or th > MAXTEX:
        f = min(MAXTEX / tw, MAXTEX / th)
        tw, th = max(1, int(tw * f)), max(1, int(th * f))
    if (tw, th) != (w, hh):
        im = Image.fromarray(a, 'RGBA')
        if has_alpha:
            im = im.convert('RGBa').resize((tw, th), Image.LANCZOS).convert('RGBA')
        else:
            im = im.resize((tw, th), Image.LANCZOS)
        a = np.asarray(im)
    stride = align8(tw)
    if not has_alpha:                       # RGB565
        tf = 3
        v = ((a[:, :, 0].astype(np.uint16) >> 3) << 11) | ((a[:, :, 1].astype(np.uint16) >> 2) << 5) | (a[:, :, 2].astype(np.uint16) >> 3)
        buf = np.zeros((th, stride), np.uint16)
        buf[:, :tw] = v
        blob = buf.astype('<u2').tobytes()
    elif fmt == 0:                          # RGBA8888
        tf = 1
        buf = np.zeros((th, stride, 4), np.uint8)
        buf[:, :tw] = a
        blob = buf.tobytes()
    else:                                   # RGBA4444
        tf = 2
        q = (a.astype(np.uint16) * 15 + 127) // 255
        v = (q[:, :, 0] << 12) | (q[:, :, 1] << 8) | (q[:, :, 2] << 4) | q[:, :, 3]
        buf = np.zeros((th, stride), np.uint16)
        buf[:, :tw] = v
        blob = buf.astype('<u2').tobytes()
    blob = lz4.block.compress(blob, mode='high_compression', compression=9, store_size=False)
    return h, (tf, tw, th, w, hh, hx, hy, ax, ay, len(blob)), blob


def build_pak(d, img_pos, kyso, out):
    global SX, SY
    nslots = struct.unpack_from('<H', d, img_pos)[0]
    items = [(h, hdr, data, h in kyso) for h, hdr, data in iter_images(d, img_pos)]
    with Pool(initializer=_setscale, initargs=(SX, SY)) as p:
        res = p.map(conv, items, chunksize=8)
    entries = {h: e for h, e, b in res}
    n = max(nslots, max(entries) + 1)
    with open(out, 'wb') as f:
        f.write(b'F3PZ' + struct.pack('<I', n))   # F3PZ: entries are LZ4 blocks
        off = 8 + n * 28
        offs = {}
        for h, e, b in res:
            offs[h] = off
            off += len(b)
        for i in range(n):
            if i in entries:
                tf, tw, th, w, hh, hx, hy, ax, ay, sz = entries[i]
                f.write(struct.pack('<IIHHHHHhhhhH', offs[i], sz, tf, tw, th, w, hh, hx, hy, ax, ay, 0))
            else:
                f.write(bytes(28))
        for h, e, b in res:
            f.write(b)
    return len(entries), off


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('apk')
    ap.add_argument('--out', default='fnafsl_data')
    ap.add_argument('--vpk', help='engine VPK to combine with the data into an all-in-one VPK')
    args = ap.parse_args()

    z = zipfile.ZipFile(args.apk)
    names = z.namelist()
    root = 'assets/' if 'assets/application.ccn' in names else 'res/raw/'
    d = z.read(root + 'application.ccn')
    game = os.path.join(args.out, 'game')
    os.makedirs(os.path.join(game, 'snd'), exist_ok=True)

    oi_pos = img_pos = None
    for cid, p, sz in chunks(d):
        if cid == 0x2229:
            oi_pos = p + 8
        if cid == 0x6666:
            img_pos = p + 8
    if oi_pos is None or img_pos is None:
        sys.exit('application.ccn has an unexpected layout: is this the FNaF Sister Location Android APK 2.0.6?')
    for cid, p, sz in chunks(d):
        if cid == 0x2223:
            aw, ah = struct.unpack_from('<hh', d, p + 8 + 12)
            global SX, SY
            SX, SY = 960 / aw, 544 / ah
            print('app %dx%d, image scale %.3f x %.3f' % (aw, ah, SX, SY))

    hk, lk = find_keys(d, oi_pos)
    print('handle keys: objects %d, frame instances %d' % (hk, lk))
    if (hk, lk) != (29, 50):
        d = normalize_keys(d, oi_pos, hk, lk)

    print('images...')
    kyso = kyso_images(d, oi_pos)
    n, size = build_pak(d, img_pos, kyso, os.path.join(game, 'images.pak'))
    print('  %d images, %.0f MB' % (n, size / 1e6))

    print('embedded files...')       # subtitles and blueprint texts, read by the Ini objects
    os.makedirs(os.path.join(game, 'files'), exist_ok=True)
    nfiles = 0
    for cid, p, sz in chunks(d):
        if cid == 0x2238:
            q = p + 8; n = struct.unpack_from('<i', d, q)[0]; q += 4
            for i in range(n):
                ln = struct.unpack_from('<h', d, q)[0]; q += 2
                name = d[q:q + ln * 2].decode('utf-16-le'); q += ln * 2
                size = struct.unpack_from('<i', d, q)[0]; q += 4
                base = name.replace('\\', '/').split('/')[-1]
                with open(os.path.join(game, 'files', base), 'wb') as f:
                    f.write(d[q:q + size])
                q += size; nfiles += 1
    print('  %d files' % nfiles)

    print('game.ccn...')
    out = bytearray(d[:16])
    for cid, p, sz in chunks(d):
        if cid != 0x6666:
            out += d[p:p + 8 + sz]
    with open(os.path.join(game, 'game.ccn'), 'wb') as f:
        f.write(out)

    print('sounds...')
    import re
    names = sorted(x for x in z.namelist() if re.fullmatch(re.escape(root) + r's\d{4}\.(wav|ogg)', x))
    with tempfile.TemporaryDirectory() as tmp:
        jobs = []
        for nm in names:
            base = os.path.basename(nm)[:-4]
            dst = os.path.join(game, 'snd', base + '.ogg')
            if nm.endswith('.ogg'):                 # already Ogg Vorbis: copy as is
                with open(dst, 'wb') as f:
                    f.write(z.read(nm))
                continue
            src = os.path.join(tmp, os.path.basename(nm))
            with open(src, 'wb') as f:
                f.write(z.read(nm))
            jobs.append(['ffmpeg', '-v', 'error', '-y', '-i', src, '-c:a', 'libvorbis', '-q:a', '4', dst])
        with Pool() as p:
            p.map(subprocess.check_call, jobs)
    print('  %d sounds' % len(names))

    if args.vpk:
        full = os.path.join(args.out, 'FNaFSL_Vita_full.vpk')
        print('all-in-one VPK...')
        with zipfile.ZipFile(args.vpk) as src, zipfile.ZipFile(full, 'w', zipfile.ZIP_DEFLATED) as dst:
            ours = set()
            for root, _, files in os.walk(game):
                for fn in files:
                    ours.add('data/' + os.path.relpath(os.path.join(root, fn), game).replace(os.sep, '/'))
            for it in src.infolist():
                if it.filename not in ours:
                    dst.writestr(it, src.read(it.filename))
            for root, _, files in os.walk(game):
                for fn in files:
                    p = os.path.join(root, fn)
                    dst.write(p, 'data/' + os.path.relpath(p, game).replace(os.sep, '/'))
        print('  ' + full)
    print('done: copy %s to ux0:data/fnafsl/game/' % game)


if __name__ == '__main__':
    main()
