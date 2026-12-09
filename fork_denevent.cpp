// The Deep Den's events. See fork_denevent.h.
#include "fork_denevent.h"
#include "dex.h"

#define DEN_SNORLAX 143
#define DEN_MEOWTH  52
#define DEN_JIRACHI 385
#define DEN_LEFTOVERS_ID 2   // DEN_CHARMS[2]

const DenStory DEN_STORIES[] = {
  { 0, FS_COUNT, FS_COUNT, 0, 0, {} },   // 0: no story
  // 1: the sleeper (plan section 7, the mockup's event screen)
  { DEN_SNORLAX, FS_EVS_TITLE, FS_EVS_BODY, DEN_LEFTOVERS_ID, 4, {
      { FS_EVS_O1, FS_EVS_D1, DT_FIGHT, EO_FIGHT, 0, 0 },
      { FS_EVS_O2, FS_EVS_D2, DT_TEAM, EO_LIFT, 0, T_DARK },
      { FS_EVS_O3, FS_EVS_D3, DT_RISKY, EO_SNATCH, 0, 0 },
      { FS_EVS_O4, FS_EVS_D4, DT_SAFE, EO_LEAVE, 0, 0 } } },
  // 2: Meowth's coin
  { DEN_MEOWTH, FS_EVM_TITLE, FS_EVM_BODY, 0, 4, {
      { FS_EVM_O1, FS_EVM_D1, DT_RISKY, EO_BET, 50, 0 },
      { FS_EVM_O2, FS_EVM_D2, DT_RISKY, EO_BET, 100, 0 },
      { FS_EVM_O3, FS_EVM_D3, DT_TEAM, EO_BET_SURE, 50, T_PSYCHIC },
      { FS_EVM_O4, FS_EVM_D4, DT_SAFE, EO_LEAVE, 0, 0 } } },
  // 3: the hot spring (no creature: the card draws the water)
  { 0, FS_EVH_TITLE, FS_EVH_BODY, 0, 3, {
      { FS_EVH_O1, FS_EVH_D1, DT_COSTS, EO_BATHE, 0, 0 },
      { FS_EVH_O2, FS_EVH_D2, DT_TEAM, EO_BATHE, 1, T_GRASS },
      { FS_EVH_O3, FS_EVH_D3, DT_SAFE, EO_SOAK, 0, 0 } } },
  // 4: the wishing star
  { DEN_JIRACHI, FS_EVW_TITLE, FS_EVW_BODY, 0, 3, {
      { FS_EVW_O1, FS_EVW_D1, DT_COSTS, EO_WISH, 0, 0 },
      { FS_EVW_O2, FS_EVW_D2, DT_TEAM, EO_GIFT, 0, T_FAIRY },
      { FS_EVW_O3, FS_EVW_D3, DT_SAFE, EO_LEAVE, 0, 0 } } },
  // APPEND-ONLY BELOW HERE: a saved run stores these indices raw.
};
const uint8_t DEN_STORY_COUNT = sizeof(DEN_STORIES) / sizeof(DEN_STORIES[0]);
static_assert(sizeof(DEN_STORIES) / sizeof(DEN_STORIES[0]) <= DEN_STORY_MAX,
              "the seen-mask has a bit per story");

const char *denTagWord(uint8_t tag) {
  static const FStrId W[DT_TAGS] = { FS_DT_FIGHT, FS_DT_RISKY, FS_DT_COSTS, FS_DT_SAFE, FS_DT_TEAM };
  return FT(tag < DT_TAGS ? W[tag] : FS_DT_SAFE);
}
