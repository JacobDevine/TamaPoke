#!/usr/bin/env python3
"""ANDROID FORK: the trainer-card bodies -> fork_trainers.h

    python3 tools/gen_trainers.py

Eight ORIGINAL 16x24 trainers, drawn for this fork (no game's art). Each pixel
names a body PART, not a colour, so a player recolours a trainer with six picks
and every shade follows:

    K outline  E eye  W white  R blush  m mouth  . transparent
    H hair  S skin  T top  B bottom  A accent  F shoes
    (lower case: the same part's shade, the colour darkened by SHADE)

The phone's trainer card (fork_card.h) stores a body number and one palette
index per part; fork_cardui.h draws from the tables below. The board keeps
upstream's avatars.h and never sees any of this.

The bodies are never labelled by gender: they are eight looks, numbered.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'fork_trainers.h')

# --- the bodies ---------------------------------------------------------------
EYE  = "..KSSESSSSESSK.."
FACE = [EYE, EYE, "..KSRSSmmSSRSK..", "...KsSSSSSSsK...", "....KKKSSKKK...."]
HAIRFACE = ["..KHSESSSSESHK..", "..KHSESSSSESHK..", "..KHRSSmmSSRHK..",
            "..KhHsSSSSsHhK.."]
SHOES = ["...KFFFKKFFFK...", "...KfffKKfffK...", "...KKKKKKKKKK..."]
ARMS = ["..KTtTTTTTTtTK..", "..KTtTTTTTTtTK..", "..KStTTTTTTtSK..", "..KKKttttttKKK.."]
LEGS = ["....KBBBBBBK....", "....KBBbbBBK....", "....KSSKKSSK...."]
BODIES = []   # (name, rows, default colours by part letter)

BODIES.append(("PONYTAIL", ["........KKKK....", ".....KKKAHHHK...", "...KKHHHAAKHHK..",
  "..KHHHHHHHHKKHK.", "..KHhHHHHHhHKhHK", "..KHShHhhHhSKhHK", "..KSSSSSSSSSKKK."]
  + FACE + ["....KTTTTTTK....", "...KTTTTTTTTK..."] + ARMS[:3]
  + ["..KKKBBBBBBKKK..", "...KBBBBBBBBK...", "...KbbbbbbbbK...", "....KSSKKSSK...."] + SHOES,
  {"H":"#c4552a","S":"#f4c39b","T":"#ffffff","B":"#e85d9a","A":"#f2c230","F":"#d8322a"}))
BODIES.append(("BERET", [".......KKK......", "....KKKAAAKK....", "..KKAAAAAAAAK...",
  ".KAAAAAAAAAAAK..", "..KaaaaaaaaaaK..", "..KHHHHHHHHHHK..", "..KhSSSSSSSShK.."]
  + HAIRFACE + ["..KKKKKSSKKKKK..", "....KWWTTWWK....", "...KTTTAATTTK..."] + ARMS[:3]
  + ["..KKKTTTTTTKKK..", "...KTTTTTTTTK...", "..KttttttttttK..", "....KSSKKSSK...."] + SHOES,
  {"H":"#2b2033","S":"#f1c6a2","T":"#4a90e2","B":"#4a90e2","A":"#d8322a","F":"#2a2a33"}))
BODIES.append(("BUNS", [".KKK........KKK.", "KHHHK.KKKK.KHHHK", "KHhHKKHHHHKKHhHK",
  ".KKAHHHHHHHHAKK.", "..KHHHHHHHHHHK..", "..KHShhHHhhSHK..", "..KSSSSSSSSSSK.."]
  + FACE + ["....KTTTTTTK....", "...KTWWWWWWTK..."] + ARMS[:3]
  + ["..KKKBBBBBBKKK..", "...KBBbKKbBBK...", "...KSK....KSK...", "...KAK....KAK...",
     "..KFFK....KFFK..", "..KffK....KffK..", "..KKKK....KKKK.."],
  {"H":"#f2a7c8","S":"#a86e4a","T":"#f2c230","B":"#2a2f45","A":"#ffffff","F":"#ffffff"}))
BODIES.append(("LONG", [".....KKKKKK.....", "...KKHHHHHHKK...", "..KHHHHHHHHHHK..",
  "..KAAAAAAAAAAK..", "..KHHHHHHHHHHK..", "..KHhSSSSSShHK..", "..KHSSSSSSSSHK.."]
  + HAIRFACE + ["..KHHKKSSKKHHK..", "..KHhKTTTTKhHK..", "..KhKTTAATTKhK.."] + ARMS[1:3]
  + ["..KKKTTTTTTKKK..", "....KTTTTTTK....", "....KTTttTTK....", "....KttKKttK....",
     "....KBBKKBBK...."] + SHOES,
  {"H":"#3a7fd5","S":"#f4c39b","T":"#1f8a8a","B":"#2a2f45","A":"#ffffff","F":"#6b4a2e"}))
BODIES.append(("CAP", [".....KKKKKK.....", "...KKAAAAAAKK...", "..KAAAAWWAAAAK..",
  "..KAAAAAAAAAAK..", ".KaaaaaaaaaaaK..", "..KHhhhhhhhhHK..", "..KHSSSSSSSSHK.."]
  + FACE + ["....KTTWWTTK....", "...KTTTWWTTTK...", "..KTtTTWWTTtTK..",
     "..KTtTTWWTTtTK..", "..KStTTWWTTtSK..", "..KKKttttttKKK.."] + LEGS[:1]
  + ["....KBBbbBBK....", "....KSSKKSSK...."] + SHOES,
  {"H":"#3b2a20","S":"#f4c39b","T":"#d8322a","B":"#2c3e6b","A":"#d8322a","F":"#2a2a33"}))
BODIES.append(("BEANIE", [".....KKKKKK.....", "....KAAAAAAK....", "...KAAAAAAAAK...",
  "..KAAAAAAAAAAK..", "..KWaWaWaWaWaK..", "..KHHHHHHHHHHK..", "..KHhSSSSSShHK.."]
  + FACE + ["...KTTTTTTTTK...", "..KTTTTTTTTTTK..", "..KTtTWTTWTtTK..",
     "..KTtTWTTWTtTK..", "..KStTTTTTTtSK..", "..KKKttttttKKK..",
     "...KBBBBBBBBK...", "...KBBBbbBBBK...", "...KbBBKKBBbK..."] + SHOES,
  {"H":"#e6b84a","S":"#e9b48a","T":"#3f9b4f","B":"#4a4f63","A":"#f08a3c","F":"#6b4a2e"}))
BODIES.append(("SPIKY", ["..K..K.KK.K..K..", "..KHKHKHHKHKHK..", "..KHHHHHHHHHHK..",
  "..KHHHHHHHHHHK..", "..KHhHHHHHHhHK..", "..KhShHHHHhShK..", "..KSSSSSSSSSSK.."]
  + FACE + ["....KATTTTAK....", "...KAATTTTAAK...", "..KTAAWTTWAATK..",
     "..KTAATTTTAATK..", "..KSAaTTTTaASK..", "..KKKttttttKKK.."] + LEGS[:1]
  + ["....KBBbbBBK....", "....KbBKKBbK...."] + SHOES,
  {"H":"#2b2033","S":"#c98b62","T":"#ffffff","B":"#4a90e2","A":"#f2c230","F":"#d8322a"}))
BODIES.append(("ACE", ["....KKKKKKK.....", "...KHHHHHHHKK...", "..KHHHHHHHHHHK..",
  "..KHHHHHHHHHHK..", "..KHhhHHHHHHHK..", "..KHSShhHHHHhK..", "..KHSSSSShHhHK.."]
  + FACE + ["....KTAAAATK....", "...KTtWAAWtTK...", "..KTttWAWWttTK..",
     "..KTtTtWWtTtTK..", "..KStTTttTTtSK..", "..KTTTTTTTTTTK..",
     "..KTTTTttTTTTK..", "..KttttKKttttK..", "....KBBKKBBK...."] + SHOES,
  {"H":"#8a63d2","S":"#f4c39b","T":"#5a6a8c","B":"#2a2f45","A":"#d8322a","F":"#141420"}))

# Shown in this order: the looks mixed, not grouped.
ORDER = ['PONYTAIL', 'CAP', 'BERET', 'BEANIE', 'BUNS', 'SPIKY', 'LONG', 'ACE']

# --- the stickers --------------------------------------------------------------
# 12x12, in CARD_STK_* order (fork_card.h), which is APPEND-ONLY.
# K ink, 1 main, 2 its shade, 3 white shine, 4 a second colour.
STICKER_ORDER = ['STAR', 'HEART', 'NOTE', 'BOLT', 'CROWN', 'FLAME', 'LEAF', 'BOOK',
                 'SPARKLE', 'PICK', 'SWAP', 'MEDAL']
STICKERS = {
'STAR': (['.....KK.....','....K11K....','....K13K....','KKKKK11KKKKK','K1131111112K','.K11111112K.',
          '..K111112K..','..K111112K..','.K11122112K.','.K112KK212K.','K122K..K22K.','KKKK....KKK.'], '#f2c230','#c99a10',None),
'HEART': (['............','.KKK....KKK.','K311K..K111K','K3111KK1111K','K1111111112K','K1111111112K',
           '.K11111112K.','..K111112K..','...K1112K...','....K12K....','.....KK.....','............'], '#e8485e','#a8283e',None),
'NOTE': (['......KKKKK.','......K1111K','......K1KKKK','......K1K...','......K1K...','......K1K...',
          '...KKKK1K...','..K31111K...','.K311111K...','.K11111K....','..K112K.....','...KKK......'], '#4a90e2','#2c6ab0',None),
'BOLT': (['......KKKK..','.....K113K..','....K113K...','...K113K....','..K1111KKK..','.K11111112K.',
          '..KKK1112K..','....K112K...','...K112K....','..K112K.....','..K12K......','..KKK.......'], '#f2c230','#c99a10',None),
'CROWN': (['............','K....KK....K','K1K.K11K.K1K','K11K1111K11K','K1111111111K','K1311111111K',
           'K1114114111K','K1111111111K','K2222222222K','KKKKKKKKKKKK','............','............'], '#f2c230','#c99a10','#e8485e'),
'FLAME': (['.....K......','....K1K.....','....K11K....','...K111K.K..','..K1111KK1K.','.K1114111K..',
           '.K11444111K.','K1144444111K','K1144334411K','K1114444112K','.K22111122K.','..KKKKKKKK..'], '#e8582a','#b03818','#f2c230'),
'LEAF': (['........KKKK','......KK111K','....KK11113K','...K111113K.','..K11114111K','.K11114111K.',
          '.K1114111K..','.K114111K...','.K14112K....','..K422KK....','.K4KKK......','K4K.........'], '#4caa58','#2e7a3a','#2e7a3a'),
'BOOK': (['............','.KKKKK.KKKKK','K33333K4444K','K33KK3K4KK4K','K33333K4444K','K33KK3K4KK4K',
          'K33333K4444K','K33333K4444K','K11111K1111K','K11111K1111K','.KKKKKKKKKKK','............'], '#8a5a3a','#6b4a2e','#f2e4c4'),
'SPARKLE': (['.....KK.....','....K31K....','....K31K....','...K3112K...','.KK311112KK.','K33111111 2K'.replace(' ','1'),
             'K11111111 2K'.replace(' ','2'),'.KK211112KK.','...K2112K...','....K12K....','....K12K....','.....KK.....'], '#58c8e8','#2a90b8',None),
'PICK': (['...KKKKKK...','.KK111111KK.','K1113KK2111K','K11KK44KK11K','KKK.K44K.KKK','....K44K....',
          '....K44K....','....K44K....','....K44K....','....K44K....','....K44K....','....KKKK....'], '#9aa3b5','#6a7385','#8a5a3a'),
'SWAP': (['.....K......','.....KK.....','KKKKKK1K....','K3111111K...','KKKKKK1K....','.....KK.....',
          '......KK....','.....K4KKKKK','....K444444K','.....K4KKKKK','......KK....','............'], '#4caa58','#2e7a3a','#4a90e2'),
'MEDAL': (['.KKK....KKK.','.K44K..K44K.','..K44KK44K..','...K4444K...','...KKKKKK...','..K311112K..',
           '.K31111112K.','.K11122112K.','.K11122112K.','.K11111112K.','..K122222K..','...KKKKKK...'], '#f2c230','#c99a10','#e8485e'),
}

# --- the palettes ---------------------------------------------------------------
# What a player picks from, per part. Clothes (top, bottom, accent, shoes) share
# one list. APPEND-ONLY: a card stores the INDEX, so reordering recolours every
# saved card and every card that arrives from another phone.
HAIR = ['#2b2033', '#3b2a20', '#6b4226', '#c4552a', '#e6b84a', '#f2e4c4',
        '#9aa3b5', '#3a7fd5', '#8a63d2', '#f2a7c8', '#3f9b4f', '#d8322a']
SKIN = ['#f6d5bc', '#f4c39b', '#e9b48a', '#c98b62', '#a86e4a', '#7a4b30']
CLOTH = ['#d8322a', '#f08a3c', '#f2c230', '#3f9b4f', '#1f8a8a', '#4a90e2',
         '#2c3e6b', '#8a63d2', '#e85d9a', '#ffffff', '#9aa3b5', '#2a2f45',
         '#6b4a2e', '#5a6a8c', '#141420']
INK = '#1b2140'
SHADE = 0.28          # a part's shade: its colour this far towards black
BLUSH = ('#ff5a6e', 0.35)
MOUTH = 0.40

PARTS = 'HSTBAF'      # the order a card stores its six colours in


def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (1, 3, 5))


def mix(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def c565(c):
    r, g, b = c
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def nearest(hexcol, pal):
    c = rgb(hexcol)
    return min(range(len(pal)), key=lambda i: sum((x - y) ** 2 for x, y in zip(c, rgb(pal[i]))))


def main():
    byname = {n: (rows, pal) for n, rows, pal in BODIES}
    assert sorted(byname) == sorted(ORDER), 'ORDER must name every body once'
    for n, (rows, _) in byname.items():
        assert len(rows) == 24 and all(len(r) == 16 for r in rows), n
        bad = set(''.join(rows)) - set('.KEWRmHhSsTtBbAaFf')
        assert not bad, (n, bad)
    lists = {'H': HAIR, 'S': SKIN, 'T': CLOTH, 'B': CLOTH, 'A': CLOTH, 'F': CLOTH}
    o = []
    o.append('// GENERATED by tools/gen_trainers.py -- edit that, not this.')
    o.append('// ANDROID FORK: the trainer-card bodies, original art. See the script.')
    o.append('#pragma once')
    o.append('#include <stdint.h>')
    o.append('')
    o.append('#define TRAINER_BODIES %d' % len(ORDER))
    o.append('#define TRAINER_W 16')
    o.append('#define TRAINER_H 24')
    o.append('#define TRAINER_PARTS 6   // hair, skin, top, bottom, accent, shoes')
    o.append('enum : uint8_t { TP_HAIR = 0, TP_SKIN, TP_TOP, TP_BOTTOM, TP_ACCENT, TP_SHOES };')
    o.append('#define TR_HAIR_N %d' % len(HAIR))
    o.append('#define TR_SKIN_N %d' % len(SKIN))
    o.append('#define TR_CLOTH_N %d' % len(CLOTH))
    o.append('#define TR_INK 0x%04X' % c565(rgb(INK)))
    o.append('#define TR_WHITE 0xFFFF')
    o.append('')
    o.append('// Each colour as {base, shade}; a skin also has {blush, mouth}.')
    o.append('static const uint16_t TR_HAIR[TR_HAIR_N][2] = {')
    for h in HAIR:
        o.append('  {0x%04X, 0x%04X},' % (c565(rgb(h)), c565(mix(rgb(h), (0, 0, 0), SHADE))))
    o.append('};')
    o.append('static const uint16_t TR_SKIN[TR_SKIN_N][4] = {')
    for h in SKIN:
        c = rgb(h)
        o.append('  {0x%04X, 0x%04X, 0x%04X, 0x%04X},' % (
            c565(c), c565(mix(c, (0, 0, 0), SHADE)), c565(mix(c, rgb(BLUSH[0]), BLUSH[1])),
            c565(mix(c, (0, 0, 0), MOUTH))))
    o.append('};')
    o.append('static const uint16_t TR_CLOTH[TR_CLOTH_N][2] = {')
    for h in CLOTH:
        o.append('  {0x%04X, 0x%04X},' % (c565(rgb(h)), c565(mix(rgb(h), (0, 0, 0), SHADE))))
    o.append('};')
    o.append('')
    o.append('struct TrainerBody {')
    o.append('  const char *name;')
    o.append('  const char *rows[TRAINER_H];')
    o.append('  uint8_t col[TRAINER_PARTS];   // its own colours, as palette indices')
    o.append('};')
    o.append('static const TrainerBody TRAINER_BODY[TRAINER_BODIES] = {')
    for n in ORDER:
        rows, pal = byname[n]
        cols = ', '.join(str(nearest(pal[p], lists[p])) for p in PARTS)
        o.append('  {"%s", {' % n)
        for r in rows:
            o.append('    "%s",' % r)
        o.append('  }, {%s}},' % cols)
    o.append('};')
    o.append('')
    o.append('// Stickers, CARD_STK_* - 1 (fork_card.h). K ink, 1 main, 2 shade, 3 white, 4 second.')
    o.append('#define CARD_STK_PX 12')
    o.append('struct CardStickerArt {')
    o.append('  const char *rows[CARD_STK_PX];')
    o.append('  uint16_t c1, c2, c4;')
    o.append('};')
    o.append('static const CardStickerArt CARD_STICKER_ART[%d] = {' % len(STICKER_ORDER))
    assert sorted(STICKERS) == sorted(STICKER_ORDER)
    for n in STICKER_ORDER:
        rows, c1, c2, c4 = STICKERS[n]
        assert len(rows) == 12 and all(len(r) == 12 for r in rows), n
        assert not set(''.join(rows)) - set('.K1234'), n
        o.append('  {{ // %s' % n)
        for r in rows:
            o.append('    "%s",' % r)
        o.append('  }, 0x%04X, 0x%04X, 0x%04X},' % (c565(rgb(c1)), c565(rgb(c2)), c565(rgb(c4 or c1))))
    o.append('};')
    open(OUT, 'w').write('\n'.join(o) + '\n')
    print('wrote', os.path.relpath(OUT))


if __name__ == '__main__':
    main()
