// ANDROID FORK: item icons (android/ROGUELIKE_PLAN.md, section 15).
//
// The one list of which item sprite each icon is. FORK_ICON_SLUG is the
// PokeAPI name of each, in icon-id order, and tools/gen_item_icons.py READS
// it from this file: it fetches each sprite with curl and packs them, in this
// order, into items.bin (the TPTH format of thumbs.bin, so SdThumbs loads it
// and icon id N is get(N)). There is no second copy of the list to drift.
//
// The art is PokeAPI's item sprites: unlicensed Nintendo art, unlike the
// CC BY-NC PMD sprites, so it is FETCHED, never committed (CREDITS.md). Its
// pack, android/packs/items.pak, is gitignored and built by the script; the
// APK ships it when it is there. Without it every icon is absent and each
// screen draws exactly what it drew before -- which is also what the board
// draws, where forkFeatures() is off and the file is never looked for.
//
// APPEND-ONLY, like the tables it mirrors: an icon id is positional in
// items.bin, so inserting a row puts every later item on its neighbour's art.
#pragma once
#include <stdint.h>

#define FORK_ICON_CHARMS 33   // DEN_CHARMS[1..33]; fork_denloot.cpp asserts it
#define FORK_ICON_TMS    18   // one TM per type, in PkType order

enum : uint8_t {
  ICON_NONE = 0,
  // the bag's items, in items.h's IT_ order: an item's icon IS its key
  ICON_POKEBALL, ICON_GREATBALL, ICON_ULTRABALL, ICON_MASTERBALL,
  ICON_POTION, ICON_SUPERPOTION, ICON_HYPERPOTION, ICON_FULLHEAL,
  ICON_PROTEIN, ICON_IRON, ICON_CARBOS,
  ICON_MEDICINE,                               // the fork's sickness cure
  ICON_CHARM1,                                 // DEN_CHARMS[1]; charm c is ICON_CHARM1 + c - 1
  ICON_HERB = ICON_CHARM1 + FORK_ICON_CHARMS,  // the mart's REVIVAL HERB
  ICON_CANDY,                                  // the mart's RARE CANDY
  ICON_TM,                                     // a disc of type t is ICON_TM + t
  // held items that are not charms (fork_held.h); the rest wear their charm's
  ICON_ORAN = ICON_TM + FORK_ICON_TMS, ICON_LUM,
  ICON_COUNT,
};

// Index = icon id. Entry 0 is no icon.
static const char *const FORK_ICON_SLUG[] = {
  "",
  "poke-ball", "great-ball", "ultra-ball", "master-ball",
  "potion", "super-potion", "hyper-potion", "full-heal",
  "protein", "iron", "carbos",
  "heal-powder",
  // the charms
  "shell-bell", "leftovers", "expert-belt", "muscle-band", "wise-glasses",
  "quick-claw", "focus-sash", "amulet-coin", "soothe-bell", "life-orb",
  "rocky-helmet", "eviolite", "assault-vest", "protector", "sitrus-berry",
  "silk-scarf", "charcoal", "mystic-water", "magnet", "miracle-seed",
  "never-melt-ice", "black-belt", "poison-barb", "soft-sand", "sharp-beak",
  "twisted-spoon", "silver-powder", "hard-stone", "spell-tag", "dragon-fang",
  "black-glasses", "metal-coat", "fairy-feather",
  "revival-herb", "rare-candy",
  // the TMs, in PkType order
  "tm-normal", "tm-fire", "tm-water", "tm-electric", "tm-grass", "tm-ice",
  "tm-fighting", "tm-poison", "tm-ground", "tm-flying", "tm-psychic", "tm-bug",
  "tm-rock", "tm-ghost", "tm-dragon", "tm-dark", "tm-steel", "tm-fairy",
  // the held items' own
  "oran-berry", "lum-berry",
};
static_assert(sizeof(FORK_ICON_SLUG) / sizeof(FORK_ICON_SLUG[0]) == ICON_COUNT,
              "FORK_ICON_SLUG must have one name per icon id");
