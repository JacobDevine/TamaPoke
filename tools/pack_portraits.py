#!/usr/bin/env python3
"""The phone's card and list icons: android/packs/portraits.pak.

    python3 tools/pack_portraits.py            # fetch, convert, pack
    python3 tools/pack_portraits.py --unpack   # the reverse, for a fresh checkout

The PMD sprites are tiny full-body figures drawn for a dungeon map (MOTHIM is
about 20x13 px), so as a card's icon there is no detail left to show however
they are scaled. SpriteCollab also draws a 40x40 portrait for every species,
the same community's art under the same licence (CREDITS.md). The phone draws
those in its card and list icons -- party, box, the Pokedex cards, the loans --
and keeps the sprites everywhere else (TamaPoke.ino, drawPortrait()).

Two TPTH files, the format thumbs.bin uses (u8 w, u8 h, u8 palCount, u16 pal[],
u8 idx[], 0xFF clear), so SdThumbs loads them unchanged:
  portraits.bin      slot per dex, like thumbs.bin
  formportraits.bin  slot per form id, like formthumbs.bin (fork_forms.h)
An empty blob where SpriteCollab has no portrait; the phone then draws the
sprite icon as before. A form never borrows its species' portrait: a Mega
showing its base form's face would be a wrong picture, not a missing one.

Android only, like sprites-forms.pak: the board never loads these, so its
screenshots do not move.
"""
import os
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
MONS = os.path.join(HERE, 'sdcard', 'mons')
CACHE = os.path.join(HERE, 'portrait_cache')
OUT = os.path.join(ROOT, 'android', 'packs', 'portraits.pak')
BASE = 'https://raw.githubusercontent.com/PMDCollab/SpriteCollab/master/portrait'
DEX_FILE = 'portraits.bin'
FORM_FILE = 'formportraits.bin'

sys.path.insert(0, HERE)
from make_thumbs import DEX_COUNT  # noqa: E402
from pack_bundle import parse_pak, write_pak  # noqa: E402
from pack_forms import rows  # noqa: E402


def fetch(url, dest):
    """curl, as pack_pmd.py does: urllib has no CA bundle on some machines.
    A 404 is an answer (no portrait), kept as an empty file so a re-run does
    not ask again; any other failure stops the run rather than shipping a gap."""
    if os.path.exists(dest):
        return os.path.getsize(dest) > 0
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    r = subprocess.run(['curl', '-sSL', '--retry', '2', '-A', 'Mozilla/5.0', '-o', dest,
                        '-w', '%{http_code}', url], capture_output=True, text=True)
    code = r.stdout.strip()
    if code == '200':
        return True
    if os.path.exists(dest):
        os.remove(dest)
    if code == '404':
        open(dest, 'wb').close()
        return False
    sys.exit(f'{url}: HTTP {code or "?"} {r.stderr.strip()}')


def rgb565(r, g, b):
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def blob(path):
    if not path:
        return struct.pack('<3B', 0, 0, 0)
    im = Image.open(path).convert('RGBA')
    w, h = im.size
    if w > 255 or h > 255:
        sys.exit(f'{path}: {w}x{h}, a TPTH side is one byte')
    used, pal, idx = {}, [], bytearray()
    for r, g, b, a in im.getdata():
        if a < 128:
            idx.append(0xFF)
            continue
        c = rgb565(r, g, b)
        if c not in used:
            used[c] = len(pal)
            pal.append(c)
        idx.append(used[c])
    if len(pal) > 255:
        sys.exit(f'{path}: palette of {len(pal)}')
    return struct.pack('<3B', w, h, len(pal)) + struct.pack(f'<{len(pal)}H', *pal) + bytes(idx)


def write(name, paths):
    blobs = [blob(p) for p in paths]
    pos = 4 + 2 + 4 * len(blobs)
    offsets = []
    for b in blobs:
        offsets.append(pos)
        pos += len(b)
    out = os.path.join(MONS, name)
    os.makedirs(MONS, exist_ok=True)
    with open(out, 'wb') as f:
        f.write(b'TPTH')
        f.write(struct.pack('<H', len(blobs)))
        f.write(struct.pack(f'<{len(blobs)}I', *offsets))
        for b in blobs:
            f.write(b)
    have = sum(1 for p in paths if p)
    print(f'{os.path.relpath(out, ROOT)}: {have} of {len(paths)} portraits')
    return out


def gather(jobs):
    """jobs: (url, dest) per slot; returns the dest of each that exists."""
    with ThreadPoolExecutor(16) as ex:
        got = list(ex.map(lambda j: fetch(*j), jobs))
    return [d if ok else None for (_, d), ok in zip(jobs, got)]


def unpack():
    files = parse_pak(open(OUT, 'rb').read())
    os.makedirs(MONS, exist_ok=True)
    for name, data in files.items():
        with open(os.path.join(MONS, os.path.basename(name)), 'wb') as f:
            f.write(data)
    print(f'{os.path.relpath(MONS, ROOT)}: {len(files)} portrait files restored')


def main():
    if sys.argv[1:] == ['--unpack']:
        return unpack()
    dex = gather([(f'{BASE}/{d:04d}/Normal.png', os.path.join(CACHE, f'{d:04d}.png'))
                  for d in range(1, DEX_COUNT + 1)])
    # A form with no sprite art never draws, so it is not asked for at all.
    form_rows = rows()
    drawn = [(d, sub) for d, sub, art, _ in form_rows if art]
    got = dict(zip(drawn, gather([(f'{BASE}/{d:04d}/{sub:04d}/Normal.png',
                                   os.path.join(CACHE, f'{d:04d}_{sub:02d}.png'))
                                  for d, sub in drawn])))
    forms = [got.get((d, sub)) for d, sub, _, _ in form_rows]
    if sum(1 for p in dex if p) < DEX_COUNT * 9 // 10:
        sys.exit('under 90% of species have a portrait: a partial fetch, not the collection')
    files = [write(DEX_FILE, dex), write(FORM_FILE, forms)]
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    write_pak(OUT, files)
    print(f'{os.path.relpath(OUT, ROOT)}: {os.path.getsize(OUT) / 1048576:.1f} MB')


if __name__ == '__main__':
    main()
