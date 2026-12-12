#pragma once
#include <Arduino.h>
#include "pet.h"

// ANDROID FORK: the Town (android/TOWN_PLAN.md). Places the pet goes.
//
// An OUTING is the core: tap a place on the town map, the pet walks there,
// and it comes back changed -- happier, a little bonded, a little tired --
// with an opinion about where it went. This file is the rules and the record;
// fork_townui.h only draws them and turns taps into townGo().
//
// Four things keep it honest:
//
//  - ONE ANSWER TO "CAN IT GO?": townCanGo(). The map greys a place, the tap
//    refuses, and a test checks it, all through this one function. It names
//    what is ALLOWED (an awake, hatched, live pet that is home and not worn
//    out), never a list of screens or states to exclude.
//  - SICK IS NOT A REASON TO STAY IN. The Pokemon Center is where a sick pet
//    should go, so sickness halves the joy instead of blocking the outing.
//  - LIKES AND DISLIKES ARE DERIVED, NEVER STORED, from the creature's typing
//    and its nature (fork.h section 3), so every species has an opinion of
//    every place for free and it can never disagree between two screens.
//  - A DAILY CAP on the joy and bond outings give, so the town cannot be
//    farmed. After it the pet still goes and still enjoys it; it just stops
//    adding up. The bond also passes through Pet's own daily cap.
//
// Fork-only: every entry point asks forkFeatures(), the board never sees it,
// and its record is its own (`twnA` / `twnB`, "TPTW"), never appended to the
// fork's or upstream's.

enum : uint8_t { TOWN_MART = 0, TOWN_CAFE, TOWN_PARK, TOWN_CENTER, TOWN_PLACES };

// How the pet feels about a place.
enum : uint8_t { TOWN_MEH = 0, TOWN_LIKE, TOWN_DISLIKE };

// townCanGo()'s answer: OK, or why not.
enum : uint8_t {
  TOWN_OK = 0,
  TOWN_EGG,      // still an egg
  TOWN_ASLEEP,   // asleep
  TOWN_AWAY,     // away on an expedition
  TOWN_TIRED,    // too tired: it would rather nap
  TOWN_BUSY,     // a ceremony (evolution, farewell, hatching) is on screen
};

// Fork balance, in one place. android/README.md quotes these.
#define TOWN_ENERGY_COST   5    // an outing tires it this much
#define TOWN_ENERGY_MIN    10   // below this it stays home
#define TOWN_JOY_LIKE      15
#define TOWN_JOY_MEH       8
#define TOWN_JOY_DISLIKE   3
#define TOWN_BOND_LIKE     2
#define TOWN_BOND_MEH      1
#define TOWN_BOND_DISLIKE  0
#define TOWN_JOY_DAY       40   // joy outings may give in one day
#define TOWN_BOND_DAY      4    // bond outings may give in one day

// The type a place stands for. A creature of that type likes it; one the
// type is super effective against does not.
uint8_t townPlaceType(uint8_t place);
// The place a nature likes whatever the creature's typing.
uint8_t townNaturePlace(uint8_t nature);
// How a creature of species `dex` and nature `nature` feels about `place`.
// Pure; TOWN_MEH for anything out of range.
uint8_t townLikeFor(int16_t dex, uint8_t nature, uint8_t place);
// ...and the live pet.
uint8_t townLikeOf(const Pet &p, uint8_t place);

// Can the live pet go out? TOWN_OK, or the reason it cannot.
uint8_t townCanGo(const Pet &p);

// Pet::today()'s day for `p`, from its own clock reading (0 with no clock).
// The Mart's deal is keyed to it (forkShopPrice(row, martDay), fork.h 22).
uint32_t townDayOf(const Pet &p);

// THE MART'S SHOPKEEPER notices your pet (phase 2). One line, chosen by the
// first of these that is true -- sick, hungry, dirty, sleepy, sad -- and a
// compliment when none is. "Low" is FORK_SAY_LOW, the same line the pet's
// own bubbles use, so the shopkeeper never notices what the pet would not.
enum : uint8_t { TOWN_CLERK_SICK = 0, TOWN_CLERK_HUNGRY, TOWN_CLERK_DIRTY, TOWN_CLERK_SLEEPY,
                 TOWN_CLERK_SAD, TOWN_CLERK_FINE };
uint8_t townClerkLine(const Pet &p);

// The player's town record. The day's counters reset when the day changes.
struct TownState {
  uint32_t day = 0;                     // Pet::today() the counters below are for
  uint8_t joyToday = 0;                 // joy outings gave that day
  uint8_t bondToday = 0;                // bond outings gave that day
  uint16_t visits[TOWN_PLACES] = {};    // outings ever, per place (the stamp card reads these)
  uint32_t outings = 0;                 // outings ever
};
extern TownState gTown;

// What an outing did, for the screen to show.
struct TownOuting {
  uint8_t place = 0;
  uint8_t like = TOWN_MEH;
  uint8_t joy = 0, bond = 0;   // what it actually gave, after the caps
  bool sick = false;           // it went while sick: half the joy
  bool capped = false;         // the day's cap was already reached
};

// Go to `place`: costs energy, gives joy and bond by how it feels about the
// place, counts the visit and saves. False, changing nothing, if townCanGo()
// refuses or the place does not exist.
bool townGo(Pet &p, uint8_t place, TownOuting *out);

// The record: its own keys on the "tamapoke" namespace, loaded at boot.
#define TOWN_MAGIC   0x57545054u   // "TPTW", little-endian
#define TOWN_VERSION 1
#define TOWN_CAP     96
void townBegin();
bool townSave();
uint16_t townEncode(const TownState &s, uint8_t *buf, size_t cap, uint32_t generation);
bool townDecode(const uint8_t *buf, uint16_t n, TownState &out);

// The serial console's TOWN: the record and the live pet's feelings.
void townPrint(const Pet &p);
