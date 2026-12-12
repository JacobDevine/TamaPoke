#pragma once
#include <stdint.h>

// ANDROID FORK: the accessories' art (fork.h section 14). Original pixel art,
// drawn for this fork -- nothing here is taken from another project.
//
// One character a pixel, '.' transparent. The letters index FORK_ACC_PAL
// below. Each map is drawn at the creature's own pixel scale, so an
// accessory's pixels are the same size as the sprite's.
//
// `sit` is how the map meets the head: HAT maps are centred on the head and
// sink `overlap` rows into it; SIDE maps sit on the head's upper right (a bow,
// a flower); BROW maps sink further, across the forehead (goggles).

enum : uint8_t { FORK_ACC_SIT_HAT = 0, FORK_ACC_SIT_SIDE, FORK_ACC_SIT_BROW };

struct ForkAccArt {
  uint8_t w, h, sit, overlap;
  const char *const *rows;
};

// RGB565, by letter.
struct ForkAccInk { char k; uint16_t c; };
static const ForkAccInk FORK_ACC_PAL[] = {
  { 'K', 0x18C3 },   // outline
  { 'R', 0xE124 },   // red
  { 'D', 0x9800 },   // dark red
  { 'P', 0xFB56 },   // pink
  { 'Y', 0xFE60 },   // yellow
  { 'O', 0xDC40 },   // gold shade
  { 'B', 0x2B7D },   // blue
  { 'L', 0x6D9F },   // light blue
  { 'V', 0x780F },   // purple
  { 'U', 0xA19F },   // light purple
  { 'N', 0x2945 },   // near black
  { 'G', 0x6B4D },   // grey
  { 'W', 0xFFFF },   // white
  { 'C', 0x07FF },   // cyan glass
  { 'E', 0x2589 },   // green gem
  // added with the type charms (fork_ritual.h)
  { 'F', 0xFC60 },   // orange
  { 'M', 0x9A66 },   // brown
  { 'H', 0x9FEA },   // light green
  { 'S', 0xC618 },   // silver
};

static const char *const ACC_BOW[] = {
  "KK.......KK",
  "KRRK...KRRK",
  "KRPRKKKRRRK",
  "KRRRKDKRRRK",
  "KRRRKKKRRDK",
  "KRRK...KDDK",
  "KK.......KK",
};
static const char *const ACC_FLOWER[] = {
  ".KK.KK.",
  "KPPKPPK",
  "KPPYPPK",
  ".KYYYK.",
  "KPPYPPK",
  "KPPKPPK",
  ".KK.KK.",
};
static const char *const ACC_CAP[] = {
  "....KKKKK.....",
  "..KKBBBBBKK...",
  ".KBBLLBBBBBK..",
  ".KBLLBBBBBBK..",
  ".KBBBBBBBBBKK.",
  ".KKKKKKKKKKLLK",
  "..........KKKK",
};
static const char *const ACC_WITCH[] = {
  "..........KK..",
  "........KKVK..",
  ".......KVVK...",
  "......KVVVK...",
  ".....KVVVUK...",
  ".....KVVVUK...",
  "....KVVVVVUK..",
  "....KYYYYYYK..",
  "...KVVVVVVVUK.",
  "KKKKKKKKKKKKKK",
  "KVVVVVVVVVVVUK",
  "KKKKKKKKKKKKKK",
};
static const char *const ACC_TOPHAT[] = {
  "..KKKKKKKK..",
  "..KNNNNNGK..",
  "..KNNNNNGK..",
  "..KNNNNNGK..",
  "..KNNNNNGK..",
  "..KRRRRRRK..",
  "..KNNNNNGK..",
  "KKKKKKKKKKKK",
  "KNNNNNNNNNGK",
  "KKKKKKKKKKKK",
};
static const char *const ACC_CROWN[] = {
  "K....K....K",
  "KK..KYK..KK",
  "KYK.KYK.KYK",
  "KYYKYYYKYYK",
  "KYYYYYYYYYK",
  "KYRYYEYYRYK",
  "KOOOOOOOOOK",
  "KKKKKKKKKKK",
};
static const char *const ACC_GOGGLES[] = {
  "..KKKK....KKKK..",
  ".KGCCCK..KGCCCK.",
  "KKGCWCKKKKGCWCKK",
  "KBKCCCKBBKKCCCKB",
  "..KKKK....KKKK..",
};
static const char *const ACC_SANTA[] = {
  "..........KK.",
  "........KKWWK",
  "......KKRKWWK",
  ".....KRRRKKK.",
  "....KRRRRK...",
  "...KRRRRRDK..",
  "..KRRRRRRDK..",
  ".KKKKKKKKKKK.",
  "KWWWWWWWWWWWK",
  "KWWWWWWWWWWWK",
  "KKKKKKKKKKKKK",
};

// The type charms (fork_ritual.h): one per type, PkType order.
static const char *const ACC_CHARM_NORMAL[] = {
  ".....KK.....",
  "....KWWK....",
  "....KKKK....",
  "....KRRK....",
  "...KRYYRK...",
  "...KYYRRK...",
  "..KRRRYYRK..",
  "..KYYRRRRK..",
  ".KRRRYYYRRK.",
  "KKKKKKKKKKKK",
};
static const char *const ACC_CHARM_FIRE[] = {
  "..K....K....K..",
  ".KFK..KYK..KFK.",
  ".KFFKKFYFKKFFK.",
  "KFYFFKFYYFKFYFK",
  "KFYYFFYYYFFYYFK",
  "KRRRRRRRRRRRRRK",
  "KDDDDDDDDDDDDDK",
  "KKKKKKKKKKKKKKK",
};
static const char *const ACC_CHARM_WATER[] = {
  "...KK...",
  "..KLLK..",
  "..KLBK..",
  ".KLLBBK.",
  "KLWLBBBK",
  "KLWLBBBK",
  "KLLBBBBK",
  ".KBBBBK.",
  "..KKKK..",
};
static const char *const ACC_CHARM_ELECTRIC[] = {
  "....KKKK",
  "...KYYYK",
  "..KYYYK.",
  ".KYYYK..",
  "KYYYYYKK",
  "KKKYYYYK",
  "..KYYYK.",
  "..KYYK..",
  ".KYYK...",
  ".KYK....",
  ".KK.....",
};
static const char *const ACC_CHARM_GRASS[] = {
  ".KK.KK..KK.KK.",
  "KHEKHEKKHEKHEK",
  "KEEEEEEEEEEEEK",
  "KEMEEMEEMEEMEK",
  ".KKKKKKKKKKKK.",
};
static const char *const ACC_CHARM_ICE[] = {
  "...K.K.K...",
  "....KWK....",
  ".K..KWK..K.",
  "..KKKWKKK..",
  "KWWWWCWWWWK",
  "..KKKWKKK..",
  ".K..KWK..K.",
  "....KWK....",
  "...K.K.K...",
};
static const char *const ACC_CHARM_FIGHTING[] = {
  "KKKKKKKKKKKKKKK...",
  "KRRRRRRWRRRRRRKKK.",
  "KDDDDDDDDDDDDDKRRK",
  "KKKKKKKKKKKKKKKKDK",
  "...............KK.",
};
static const char *const ACC_CHARM_POISON[] = {
  "....KKKKKK....",
  "..KKVVWVVVKK..",
  ".KVVVVVVWWVVK.",
  "KVWWVVVVVVVVVK",
  "KVWWVVVWVVVVUK",
  "KKKKKKKKKKKKKK",
  "....KWWWWK....",
};
static const char *const ACC_CHARM_GROUND[] = {
  "....KKKKK....",
  "..KKMMYMMKK..",
  ".KMMKYYYKMMK.",
  ".KMMKYWYKMMK.",
  ".KMMMKKKMMMK.",
  "KKKKKKKKKKKKK",
};
static const char *const ACC_CHARM_FLYING[] = {
  "......KK",
  ".....KWK",
  "....KWLK",
  "...KWLLK",
  "..KWLLK.",
  ".KWLLK..",
  ".KWLK...",
  "KWLK....",
  "KKK.....",
  "K.......",
};
static const char *const ACC_CHARM_PSYCHIC[] = {
  ".......KKK.......",
  "......KUPUK......",
  "KKKKKKKUPUKKKKKKK",
  "KOOOOOOKUKOOOOOOK",
  "KKKKKKKKKKKKKKKKK",
};
static const char *const ACC_CHARM_BUG[] = {
  "KK........KK",
  "KEK......KEK",
  ".KK......KK.",
  "..K......K..",
  "...K....K...",
  "...K....K...",
  "..KKKKKKKK..",
  "..KNNNNNNK..",
  "..KKKKKKKK..",
};
static const char *const ACC_CHARM_ROCK[] = {
  "...KKKKKKK...",
  ".KKGGGSGGGKK.",
  "KGGSGGGGGSGGK",
  "KGGGGKGGGGGGK",
  "KGSGGGGGSGGGK",
  "KKKKKKKKKKKKK",
};
static const char *const ACC_CHARM_GHOST[] = {
  "..KKK..",
  ".KUUUK.",
  "KUWUWUK",
  "KUNUNUK",
  "KUUUUUK",
  "KUUUUUK",
  "KUKUKUK",
  "KK.K.KK",
};
static const char *const ACC_CHARM_DRAGON[] = {
  "K............K",
  "KK..........KK",
  "KWK........KWK",
  ".KWK......KWK.",
  ".KWWK....KWWK.",
  "..KWWKKKKWWK..",
  "..KVVVVVVVVK..",
  "..KKKKKKKKKK..",
};
static const char *const ACC_CHARM_DARK[] = {
  ".KKKKK....KKKKK.",
  "KNNNNNKKKKNNNNNK",
  "KNWWNNNNNNNNWWNK",
  "KNNNNNKKKKNNNNNK",
  ".KKKKK....KKKKK.",
};
static const char *const ACC_CHARM_STEEL[] = {
  "....KKK....",
  ".KK.KSK.KK.",
  ".KSKKSKKSK.",
  "..KSSSSSK..",
  "KKKSSKSSKKK",
  "KSSSK.KSSSK",
  "KKKSSKSSKKK",
  "..KSSSSSK..",
  ".KSKKSKKSK.",
  ".KK.KSK.KK.",
  "....KKK....",
};
static const char *const ACC_CHARM_FAIRY[] = {
  "......K......",
  ".....KYK.....",
  "..K.KYYYK.K..",
  ".KPKKYWYKKPK.",
  "..KKYYYYYKK..",
  ".KPPKYKYKPPK.",
  "KKKKKKKKKKKKK",
  "KPPPPPPPPPPPK",
  "KKKKKKKKKKKKK",
};

// By FORK_ACC_* number; [0] is NONE.
// The town's hats (fork_town.h): a full row of a place's stamps.
static const char *const ACC_VISOR[] = {
  "..KKKKKKKKK...",
  ".KHHHHHHHHHK..",
  ".KEEEEEEEEEKK.",
  ".KKKKKKKKKKEEK",
  "..........KKKK",
};
static const char *const ACC_CHEF[] = {
  "...KKK.KKK...",
  "..KWWWKWWWK..",
  ".KWWWWWWWWWK.",
  ".KWWWWWWWWGK.",
  "..KWWWWWWGK..",
  "..KKKKKKKKK..",
  "..KWWWWWWGK..",
  "..KWWWWWWGK..",
  "..KKKKKKKKK..",
};
static const char *const ACC_SUNHAT[] = {
  ".....KKKKKK.....",
  "....KYYYYYOK....",
  "....KYYYYYOK....",
  "....KRRRRRDK....",
  "KKKKYYYYYYYOKKKK",
  "KYYYYYYYYYYYYYOK",
  "KKKKKKKKKKKKKKKK",
};
static const char *const ACC_NURSE[] = {
  "....KKKKKK....",
  "..KKWWWWWWKK..",
  ".KWWWWPWWWWWK.",
  ".KWWWPPPWWWWK.",
  ".KWWWWPWWWWGK.",
  "KKKKKKKKKKKKKK",
};

static const ForkAccArt FORK_ACC_ART[] = {
  { 0, 0, FORK_ACC_SIT_HAT, 0, nullptr },
  { 11, 7, FORK_ACC_SIT_SIDE, 4, ACC_BOW },
  { 7, 7, FORK_ACC_SIT_SIDE, 4, ACC_FLOWER },
  { 14, 7, FORK_ACC_SIT_HAT, 2, ACC_CAP },
  { 14, 12, FORK_ACC_SIT_HAT, 2, ACC_WITCH },
  { 12, 10, FORK_ACC_SIT_HAT, 2, ACC_TOPHAT },
  { 11, 8, FORK_ACC_SIT_HAT, 1, ACC_CROWN },
  { 16, 5, FORK_ACC_SIT_BROW, 4, ACC_GOGGLES },
  { 13, 11, FORK_ACC_SIT_HAT, 2, ACC_SANTA },
  { 12, 10, FORK_ACC_SIT_HAT, 2, ACC_CHARM_NORMAL },
  { 15, 8, FORK_ACC_SIT_HAT, 2, ACC_CHARM_FIRE },
  { 8, 9, FORK_ACC_SIT_SIDE, 4, ACC_CHARM_WATER },
  { 8, 11, FORK_ACC_SIT_SIDE, 5, ACC_CHARM_ELECTRIC },
  { 14, 5, FORK_ACC_SIT_HAT, 1, ACC_CHARM_GRASS },
  { 11, 9, FORK_ACC_SIT_SIDE, 5, ACC_CHARM_ICE },
  { 18, 5, FORK_ACC_SIT_BROW, 3, ACC_CHARM_FIGHTING },
  { 14, 7, FORK_ACC_SIT_HAT, 2, ACC_CHARM_POISON },
  { 13, 6, FORK_ACC_SIT_HAT, 1, ACC_CHARM_GROUND },
  { 8, 10, FORK_ACC_SIT_SIDE, 5, ACC_CHARM_FLYING },
  { 17, 5, FORK_ACC_SIT_BROW, 3, ACC_CHARM_PSYCHIC },
  { 12, 9, FORK_ACC_SIT_HAT, 2, ACC_CHARM_BUG },
  { 13, 6, FORK_ACC_SIT_HAT, 2, ACC_CHARM_ROCK },
  { 7, 8, FORK_ACC_SIT_SIDE, 4, ACC_CHARM_GHOST },
  { 14, 8, FORK_ACC_SIT_HAT, 2, ACC_CHARM_DRAGON },
  { 16, 5, FORK_ACC_SIT_BROW, 4, ACC_CHARM_DARK },
  { 11, 11, FORK_ACC_SIT_SIDE, 5, ACC_CHARM_STEEL },
  { 13, 9, FORK_ACC_SIT_HAT, 2, ACC_CHARM_FAIRY },
  { 14, 5, FORK_ACC_SIT_HAT, 2, ACC_VISOR },
  { 13, 9, FORK_ACC_SIT_HAT, 2, ACC_CHEF },
  { 16, 7, FORK_ACC_SIT_HAT, 2, ACC_SUNHAT },
  { 14, 6, FORK_ACC_SIT_HAT, 2, ACC_NURSE },
};
