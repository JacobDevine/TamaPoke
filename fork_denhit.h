// ANDROID FORK: the Deep Den's tap ids (android/ROGUELIKE_PLAN.md, phase 8).
// Their own header so the tests aim with the screen's names (uiDenHit())
// instead of copies of its numbers or its layout.
#pragma once
#include <stdint.h>

enum : uint8_t {
  DNH_NONE, DNH_MODE, DNH_HEAT_DN, DNH_HEAT_UP, DNH_START, DNH_DAILY,
  DNH_PARTNER, DNH_PARTNER_GO, DNH_NODE, DNH_GIVEUP,
  DNH_MOVE, DNH_GUARD, DNH_SWAP, DNH_STATS, DNH_CLOSE, DNH_BENCH, DNH_CANCEL,
  DNH_CARD, DNH_TAKE, DNH_REROLL, DNH_SKIP,
  DNH_CAMP, DNH_WARE, DNH_STEAL, DNH_LEAVE, DNH_OPTION, DNH_NOTE_OK,
  DNH_KEEP_TILE, DNH_KEEP, DNH_KEEP_NONE, DNH_ROW, DNH_PLAY,
  DNH_CHARM_SEL,   // a charm's icon on the STATS sheet: says what it does
  DNH_LEARN_SLOT,  // the level-up prompt: replace this move (arg = slot)
  DNH_LEARN_SKIP,  // ...or let the new one go
};
