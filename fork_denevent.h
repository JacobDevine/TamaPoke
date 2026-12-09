#pragma once
#include <stdint.h>
#include "fork_i18n.h"

// The Deep Den's EVENTS (android/ROGUELIKE_PLAN.md section 7, build-order
// phase 5): short story cards on the map, each with 2-4 OPTIONS that carry a
// visible tag (FIGHT, RISKY, SAFE, TEAM ONLY; RISKY covers a sure price
// too, the bath's charm or the wish's heart, as well as a coin flip). Data only: the run
// (fork_denrun.h) rolls the story, says which options are open and applies
// the one taken.
//
// The text is FStrId rows in fork_i18n, so a story is translated like every
// other string: seven languages, ASCII only. Two format rules, checked by
// denevent_test in every language:
//  - an option's LABEL is a format taking one %s: the team member a TEAM ONLY
//    option names (the others ignore it);
//  - an option's DESCRIPTION is a format taking one %s: the story's prize
//    charm (the ones without a prize ignore it).
// So neither may hold a bare '%'. Write "a quarter", not "25%".
//
// The OUTCOMES are a small fixed set, so a new story is usually a table row
// and its strings, not code. Every story ends in an option that is always
// open (a SAFE one), so an event can never leave the run with nothing to do.

#define DEN_OPTIONS     4
#define DEN_EVENT_PCT   18   // a floor (2-7) node is an EVENT this often
#define DEN_SNATCH_OF   2     // a RISKY snatch works 1 time in this many...
#define DEN_SNATCH_HURT 25    // ...else everyone standing loses this much of their max HP, then the fight
#define DEN_SOAK_PCT    25    // a SAFE soak heals the standing this much
#define DEN_BET_OF      2     // a bet wins 1 time in this many

// Tags: what an option risks, shown on its button. Stored nowhere.
enum : uint8_t { DT_FIGHT, DT_RISKY, DT_SAFE, DT_TEAM, DT_TAGS };

// What taking an option does. A story stores only its row; these may be
// reordered.
enum : uint8_t {
  EO_LEAVE,      // nothing
  EO_FIGHT,      // fight the story's creature as an ALPHA; winning also gives the prize charm
  EO_SNATCH,     // 1 in DEN_SNATCH_OF: the prize; else everyone -DEN_SNATCH_HURT% and EO_FIGHT
  EO_LIFT,       // the prize, free (a TEAM ONLY option's usual reward)
  EO_BET,        // stake `param`% of the dust: 1 in DEN_BET_OF doubles it, else it is lost
  EO_BET_SURE,   // ...and win it
  EO_BATHE,      // the whole team to full HP, the downed too; `param` 0: one charm washes away (you pick)
  EO_SOAK,       // the standing +DEN_SOAK_PCT%
  EO_WISH,       // a heart for the prize charm (needs two hearts: a wish never ends a run)
  EO_GIFT,       // the gift charm (a common one), free
  EO_OUTCOMES
};

struct DenOption {
  FStrId label;      // a format: %s = the member a TEAM ONLY option names
  FStrId desc;       // a format: %s = the prize charm
  uint8_t tag;
  uint8_t outcome;
  uint8_t param;
  uint8_t needType;  // TEAM ONLY: a standing member of this type takes it
};

struct DenStory {
  int16_t dex;       // who the card shows, and whom EO_FIGHT fights
  FStrId title, body;
  uint8_t prize;     // the charm it holds, if the team has none yet (else a rare one is rolled)
  uint8_t options;
  DenOption opt[DEN_OPTIONS];
};

// APPEND-ONLY: a saved run stores a story's index raw (and a bit per story
// it has seen). Entry 0 is "no story".
extern const DenStory DEN_STORIES[];
extern const uint8_t DEN_STORY_COUNT;   // including entry 0
#define DEN_STORY_MAX 32                 // the seen-mask's bits

// The tag's word, in the current language.
const char *denTagWord(uint8_t tag);
