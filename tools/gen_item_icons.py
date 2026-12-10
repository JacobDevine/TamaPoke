#!/usr/bin/env python3
"""Fetch the item icons and pack them for the Android app.

    python3 tools/gen_item_icons.py           # fetch what is missing, then pack
    python3 tools/gen_item_icons.py --refetch # fetch everything again

The Android fork only (android/ROGUELIKE_PLAN.md, section 15). The list of
icons is FORK_ICON_SLUG in fork_items.h, read from there in order: icon id N
is entry N, so this script never keeps a list of its own.

The art is PokeAPI's item sprites (github.com/PokeAPI/sprites), which are
Nintendo's, with no licence. As with the trainer avatars (CREDITS.md), it is
FETCHED, not committed: the PNGs land in tools/sdcard/items/ and the two
outputs below are gitignored.

  tools/sdcard/items/items.bin   what the emulator and the tests read
                                 (<sprite dir>/../items/items.bin)
  android/packs/items.pak        what the APK ships; the app indexes it like
                                 the forms pack, entry "items/items.bin"

items.bin is the TPTH format of thumbs.bin (make_thumbs.py): "TPTH", u16
count, count x u32 offset, then per icon u8 w, u8 h, u8 palette size,
palette as RGB565, and one palette index per pixel, 0xFF for transparent. The
sketch's SdThumbs loads it as it is.

It must NOT go in tools/sdcard/mons/: pack_bundle.py puts every file there
without a dex number into sprites-kanto.pak, which is committed.

Only curl and the standard library: no image library to install.
"""
import os
import re
import struct
import subprocess
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
HEADER = os.path.join(ROOT, 'fork_items.h')
CACHE = os.path.join(HERE, 'sdcard', 'items')
BIN = os.path.join(CACHE, 'items.bin')
PAK = os.path.join(ROOT, 'android', 'packs', 'items.pak')
URL = 'https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/items/{}.png'


def slugs():
    """FORK_ICON_SLUG in order, entry 0 ("") included."""
    txt = open(HEADER).read()
    body = re.search(r'FORK_ICON_SLUG\[\] = \{(.*?)\};', txt, re.S)
    if not body:
        sys.exit('fork_items.h: FORK_ICON_SLUG not found')
    names = re.findall(r'"([^"]*)"', re.sub(r'//[^\n]*', '', body.group(1)))
    if not names or names[0] != '':
        sys.exit('fork_items.h: entry 0 of FORK_ICON_SLUG must be ""')
    return names


def fetch(slug, refetch):
    path = os.path.join(CACHE, slug + '.png')
    if os.path.exists(path) and not refetch:
        return path
    tmp = path + '.part'
    r = subprocess.run(['curl', '-sfL', '--retry', '3', '-o', tmp, URL.format(slug)])
    if r.returncode != 0 or not os.path.exists(tmp):
        sys.exit(f'could not fetch {slug} ({URL.format(slug)})')
    os.replace(tmp, path)
    return path


def decode_png(path):
    """(w, h, rows of RGBA tuples). 8-bit RGBA, RGB, grey or palette PNGs."""
    d = open(path, 'rb').read()
    if d[:8] != b'\x89PNG\r\n\x1a\n':
        sys.exit(f'{path} is not a PNG')
    pos, idat, plte, trns = 8, b'', b'', b''
    w = h = bd = ct = 0
    while pos < len(d):
        ln = struct.unpack('>I', d[pos:pos + 4])[0]
        typ, data = d[pos + 4:pos + 8], d[pos + 8:pos + 8 + ln]
        if typ == b'IHDR':
            w, h, bd, ct = struct.unpack('>IIBB', data[:10])
            if data[12] != 0:
                sys.exit(f'{path}: interlaced PNGs are not handled')
        elif typ == b'IDAT':
            idat += data
        elif typ == b'PLTE':
            plte = data
        elif typ == b'tRNS':
            trns = data
        pos += 12 + ln
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ct]
    bits = bd * ch
    stride = (w * bits + 7) // 8
    bpp = max(1, bits // 8)
    raw = zlib.decompress(idat)
    rows, prev, i = [], bytearray(stride), 0
    for _ in range(h):
        f = raw[i]
        i += 1
        line = bytearray(raw[i:i + stride])
        i += stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if f == 1:
                line[x] = (line[x] + a) & 255
            elif f == 2:
                line[x] = (line[x] + b) & 255
            elif f == 3:
                line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        px = []
        for x in range(w):
            if ct == 3:   # palette, any bit depth
                per = 8 // bd
                byte = line[x // per]
                idx = (byte >> (8 - bd * (x % per + 1))) & ((1 << bd) - 1)
                r, g, bl = plte[3 * idx:3 * idx + 3]
                al = trns[idx] if idx < len(trns) else 255
            elif bd != 8:
                sys.exit(f'{path}: {bd}-bit colour type {ct} is not handled')
            elif ct == 6:
                r, g, bl, al = line[4 * x:4 * x + 4]
            elif ct == 2:
                r, g, bl, al = line[3 * x], line[3 * x + 1], line[3 * x + 2], 255
            elif ct == 4:
                r = g = bl = line[2 * x]
                al = line[2 * x + 1]
            else:
                r = g = bl = line[x]
                al = 255
            px.append((r, g, bl, al))
        rows.append(px)
    return w, h, rows


def blob(path):
    """One TPTH entry, cropped to the painted pixels."""
    w, h, rows = decode_png(path)
    painted = [(x, y) for y in range(h) for x in range(w) if rows[y][x][3] >= 128]
    if not painted:
        sys.exit(f'{path}: no painted pixels')
    x0 = min(x for x, _ in painted)
    x1 = max(x for x, _ in painted)
    y0 = min(y for _, y in painted)
    y1 = max(y for _, y in painted)
    nw, nh = x1 - x0 + 1, y1 - y0 + 1
    # A palette index is a byte and 0xFF means transparent, so 255 colours at
    # most. A few newer icons are smooth-shaded past that; their colours are
    # coarsened a bit at a time until they fit, rather than refused.
    for drop in range(0, 7):
        pal, used, data = [], {}, bytearray()
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                r, g, b, a = rows[y][x]
                if a < 128:
                    data.append(0xFF)
                    continue
                r, g, b = (v >> drop << drop for v in (r, g, b))
                c = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
                if c not in used:
                    used[c] = len(pal)
                    pal.append(c)
                data.append(min(used[c], 0xFE))
        if len(pal) <= 255:
            break
    if len(pal) > 255:
        sys.exit(f'{path}: {len(pal)} colours, over 255 even coarsened')
    return struct.pack('<3B', nw, nh, len(pal)) + struct.pack(f'<{len(pal)}H', *pal) + bytes(data)


def write_tpth(blobs):
    pos = 4 + 2 + 4 * len(blobs)
    offsets = []
    for b in blobs:
        offsets.append(pos)
        pos += len(b)
    out = b'TPTH' + struct.pack('<H', len(blobs)) + struct.pack(f'<{len(blobs)}I', *offsets)
    return out + b''.join(blobs)


def write_pak(path, name, data):
    """A one-entry TPAK (pack_bundle.py's format), named as the app asks."""
    nb = name.encode()
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as o:
        o.write(b'TPAK' + struct.pack('<H', 1) + struct.pack('<B', len(nb)) + nb
                + struct.pack('<I', len(data)) + data)


def main():
    refetch = '--refetch' in sys.argv[1:]
    names = slugs()
    os.makedirs(CACHE, exist_ok=True)
    # entry 0 is "no icon" and is not stored: SdThumbs::get(N) is offset N - 1
    blobs = [blob(fetch(s, refetch)) for s in names[1:]]
    data = write_tpth(blobs)
    with open(BIN, 'wb') as f:
        f.write(data)
    write_pak(PAK, 'items/items.bin', data)
    print(f'{len(blobs)} icons: {os.path.relpath(BIN, ROOT)} and '
          f'{os.path.relpath(PAK, ROOT)} ({len(data) / 1024:.1f} KB)')


if __name__ == '__main__':
    main()
