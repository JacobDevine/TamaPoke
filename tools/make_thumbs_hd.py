#!/usr/bin/env python3
"""HD thumbnails for the Android fork: thumbshd.bin and formthumbshd.bin.

    python3 tools/make_thumbs_hd.py     # also run by pack_forms.py

The PMD sprites are tiny -- BULBASAUR is 17x21 px -- and the phone draws them
at 32 px in the tab bar, 44 in the menu and up to 180 in an adventure. Nearest
neighbour at those uneven ratios doubles some rows and not others, which is
what made the icons look broken rather than retro. These files hold the same
art run through Scale4x (AdvMAME2x applied twice): it invents no colours, only
rounds the stair-steps on diagonal edges, and the phone then resamples it
smoothly to whatever box it needs (drawThumbHd() in TamaPoke.ino).

Each blob is the creature CROPPED to its painted pixels, in the very TPTH format
thumbs.bin uses (u8 w, u8 h, u8 palCount, u16 pal[], u8 idx[], 0xFF clear), so
SdThumbs loads it unchanged. The scale is chosen so a side never passes 255:
4x up to 63 px, 2x up to 127, else 1x. Index matches thumbs.bin (dex) and
formthumbs.bin (form id) one for one; an empty blob where those have none.

Android only: the board never loads these, so its screenshots do not move.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from make_thumbs import DEX_COUNT, DIR as MONS, read_pmd_idle_frame0  # noqa: E402

CLEAR = 0xFF
DEX_FILE = 'thumbshd.bin'
FORM_FILE = 'formthumbshd.bin'


def crop(w, h, data):
    rows = [data[r * w:(r + 1) * w] for r in range(h)]
    ys = [r for r in range(h) if any(v != CLEAR for v in rows[r])]
    xs = [c for c in range(w) if any(rows[r][c] != CLEAR for r in range(h))]
    if not ys:
        return []
    return [list(rows[r][xs[0]:xs[-1] + 1]) for r in range(ys[0], ys[-1] + 1)]


def scale2x(g):
    """AdvMAME2x / EPX. Outside the image counts as clear, so silhouettes round too."""
    h, w = len(g), len(g[0])

    def at(r, c):
        return g[r][c] if 0 <= r < h and 0 <= c < w else CLEAR
    out = [[0] * (2 * w) for _ in range(2 * h)]
    for r in range(h):
        for c in range(w):
            e, b, d, f, hh = g[r][c], at(r - 1, c), at(r, c - 1), at(r, c + 1), at(r + 1, c)
            out[2 * r][2 * c] = d if d == b and b != f and d != hh else e
            out[2 * r][2 * c + 1] = f if b == f and b != d and f != hh else e
            out[2 * r + 1][2 * c] = d if d == hh and d != b and hh != f else e
            out[2 * r + 1][2 * c + 1] = f if hh == f and d != hh and b != f else e
    return out


def hd_blob(path):
    w, h, pal, data = read_pmd_idle_frame0(path)
    g = crop(w, h, data)
    if not g:
        return struct.pack('<3B', 0, 0, 0)
    big = max(len(g), len(g[0]))
    for _ in range(2 if big <= 63 else 1 if big <= 127 else 0):
        g = scale2x(g)
    # Re-index to the colours actually used, as make_thumbs.shrink() does.
    used, npal, idx = {}, [], bytearray()
    for row in g:
        for v in row:
            if v == CLEAR:
                idx.append(CLEAR)
                continue
            if pal[v] not in used:
                used[pal[v]] = len(npal)
                npal.append(pal[v])
            idx.append(used[pal[v]])
    if len(npal) > 255:
        sys.exit(f'{path}: palette of {len(npal)}')
    return (struct.pack('<3B', len(g[0]), len(g), len(npal)) +
            struct.pack(f'<{len(npal)}H', *npal) + bytes(idx))


def write(name, paths):
    """One TPTH file; a None path is an empty blob, keeping the index positional."""
    blobs = [hd_blob(p) if p and os.path.exists(p) else struct.pack('<3B', 0, 0, 0)
             for p in paths]
    pos = 4 + 2 + 4 * len(blobs)
    offsets = []
    for b in blobs:
        offsets.append(pos)
        pos += len(b)
    out = os.path.join(MONS, name)
    with open(out, 'wb') as f:
        f.write(b'TPTH')
        f.write(struct.pack('<H', len(blobs)))
        f.write(struct.pack(f'<{len(blobs)}I', *offsets))
        for b in blobs:
            f.write(b)
    print(f'{os.path.relpath(out)}: {len(blobs)} thumbnails, {pos / 1048576:.1f} MB')
    return out


def write_dex():
    return write(DEX_FILE, [os.path.join(MONS, f'p{d:03d}.bin') for d in range(1, DEX_COUNT + 1)])


def write_forms(rows):
    """`rows` is pack_forms.rows(): (dex, sub, art, shinyArt) per form id from 1."""
    return write(FORM_FILE, [os.path.join(MONS, f'f{dex:04d}_{sub:02d}.bin') if art else None
                             for dex, sub, art, _ in rows])


if __name__ == '__main__':
    from pack_forms import rows
    write_dex()
    write_forms(rows())
