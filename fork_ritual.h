#pragma once
#include <stdint.h>
#include "fork_hint.h"

// --- 19. the type ritual (android/FEATURES_PLAN.md, Phase 13) ------------------
//
// Once a day the creature wants a little ritual that belongs to its TYPE: a
// fire type has its flame stoked, a grass type is watered, a ghost is found
// with a lantern. A type-coloured sparkle beside it says the day's ritual is
// waiting; tapping it starts one. Each of the 18 types has its own mechanic,
// played with a finger on the pet screen, around the creature (the table is in
// android/README.md § "The type ritual").
//
// WHAT IT PAYS, once a day, and only for finishing it:
//  - joy and bond (the bond inside addBond()'s daily cap, so it is not farmable);
//  - a GLOW for the rest of the day: that creature's needs drain a little
//    slower (a point of each back every FORK_RIT_GLOW_EVERY awake minutes).
//    Care only -- like natures, it never touches a battle stat;
//  - the ritual STREAK, days in a row, with gifts on its weekly beats: coins on
//    the third day, a medicine on the fifth, and on the seventh the CHARM of the
//    type that day's ritual was for (coins once that charm is owned).
//
// A dual-typed creature alternates: its first type on even days, its second on
// odd ones, so both of its rituals come round.
//
// Running out of time pays nothing and spends nothing: the sparkle comes back
// and it can be tried again the same day. Leaving the pet screen cancels it.
//
// PURE GAME LOGIC. The sketch places nothing here: it hands over the geometry
// (where the head is, how much sky there is, how wide the scene is) and the
// finger, all as offsets from the creature's feet, and draws what it reads back
// from forkRitual(). Tests drive the same functions with made-up geometry.
//
// The day and streak are the player's (one ritual a day, whoever does it); the
// glow belongs to the creature that did it, stamped by its forkCreatureKey().

class Pet;

#define FORK_RIT_MS          45000u  // the time a ritual has, before it runs out
#define FORK_RIT_JOY            20   // joy for finishing
#define FORK_RIT_BOND            3   // bond for finishing, inside addBond()'s cap
#define FORK_RIT_GLOW_EVERY      3   // glowing: a point of each need back every N awake minutes
#define FORK_RIT_GIFT_COINS_3   25   // the streak's third day of each week
#define FORK_RIT_GIFT_COINS_7   60   // the seventh, once that type's charm is owned
#define FORK_RIT_PROPS           8

// Where the ritual has room, as offsets from the creature's feet (y grows down,
// so head and sky are negative). The sketch measures these from the scene.
struct ForkRitGeom {
  int16_t head;      // the top of the creature
  int16_t sky;       // the top of the usable scene, above the head
  int16_t half;      // usable half-width either side of the creature
  int16_t bodyHalf;  // the creature's own half-width
};

// A thing on screen: a bubble, a stone, an orb, a wisp... What `st` and `v`
// mean depends on the ritual; `x`, `y` is always where it is drawn now.
struct ForkRitProp {
  float x, y;
  float bx, by;      // home, or where it set off from
  float vx, vy;
  float v;           // a per-prop amount (dirt, glow, found time...)
  uint8_t st;        // a per-prop state (0 = idle / not yet)
  uint32_t t;        // when st last changed
};

// What just happened, for the sketch's sound and flash. Changes evT each time.
enum : uint8_t { FORK_RIT_EV_NONE = 0, FORK_RIT_EV_GOOD, FORK_RIT_EV_BAD, FORK_RIT_EV_STEP };

#define FORK_RIT_TRAIL 24

struct ForkRit {
  bool active = false;
  uint8_t type = 0;           // PkType: which ritual
  uint32_t start = 0, until = 0, lastTick = 0;
  ForkRitGeom g = {};
  float prog = 0;             // 0..100: done at 100
  // the finger
  bool down = false;
  int16_t fx = 0, fy = 0;     // where it is
  int16_t x0 = 0, y0 = 0;     // where it went down
  uint32_t downT = 0, moveT = 0;
  uint32_t upT = 0;           // when the finger last lifted (or it began): the ghost finger's idle
  int8_t grab = -1;           // the prop it holds, if any
  // per-ritual scalars
  float a = 0, b = 0, sum = 0, prevAng = 0;
  bool hasPrev = false;
  uint8_t count = 0, round = 0, phase = 0, pos = 0, len = 0;
  int8_t lit = -1;
  uint32_t phaseT = 0, spawnT = 0;
  uint8_t seq[8] = {};
  uint8_t n = 0;
  ForkRitProp p[FORK_RIT_PROPS] = {};
  // the last event
  uint8_t ev = FORK_RIT_EV_NONE;
  uint32_t evT = 0;
  int8_t evProp = -1;
  // a fading trail of the finger (stardust, sparks, polish)
  int16_t trX[FORK_RIT_TRAIL] = {}, trY[FORK_RIT_TRAIL] = {};
  uint32_t trT[FORK_RIT_TRAIL] = {};
  uint8_t trHead = 0;
};

// Which ritual `p` wants today: its first type, or on odd days its second.
// 0xFF for an egg or with the switch off.
uint8_t forkRitualType(const Pet &p);
// Done today already (by any creature)?
bool forkRitualDoneToday(const Pet &p);
// Should the sparkle show: the switch, a creature that can be touched, not done
// today and not already running.
bool forkRitualAvailable(const Pet &p);
// Starts today's. False, and nothing started, unless available.
bool forkRitualBegin(const Pet &p, const ForkRitGeom &g, uint32_t ms);
bool forkRitualActive();
const ForkRit &forkRitual();

// The finger, as offsets from the creature's feet.
void forkRitualDown(int16_t x, int16_t y, uint32_t ms);
void forkRitualMove(int16_t x, int16_t y, uint32_t ms);
void forkRitualUp(int16_t x, int16_t y, uint32_t ms);

enum : uint8_t { FORK_RIT_GOING = 0, FORK_RIT_DONE, FORK_RIT_FAILED, FORK_RIT_STOPPED };
// Once a frame while active: moves things on, and decides. DONE pays (see
// above), FAILED is the time running out (nothing paid), STOPPED is the
// creature no longer touchable or `onMain` false (nothing paid).
uint8_t forkRitualPoll(Pet &p, bool onMain, uint32_t ms);
// Stops it now, paying nothing (Back, or a tap below the scene).
void forkRitualCancel();
uint32_t forkRitualMsLeft(uint32_t ms);

// The ghost finger (fork_hint.h): after FORK_HINT_IDLE_MS with no finger, a hand
// performs this ritual's gesture on its real props -- flicks the fire, taps the
// lit pad, joins the fireflies in order. The header's one line says WHAT; this
// shows HOW, which is what playtesters could not work out from a line. The two
// memory games (PSYCHIC, DARK) are never answered: the hand only points from one
// orb or shadow to the next without pressing, and is off while they are shown.
// Off while a finger is down. Offsets from the creature's feet, as the props.
bool forkRitualHint(uint32_t ms, ForkHint *h);

// The glow: did this creature do today's ritual?
bool forkRitualGlowing(const Pet &p);
// One awake minute of the glow's drain relief. Called from forkNatureTick().
void forkRitualGlowTick(Pet &p);

// Streak, and the best one.
uint16_t forkRitualStreak(const Pet &p);   // 0 once a day has been missed
uint16_t forkRitualBest();
// Days in a row, ending today or yesterday, the ritual was done by a creature
// of `type` (either of its types). 0 once a day has been missed. Section 21's
// ritual mythicals latch at FORK_MYTH_RIT_DAYS, so a run broken later keeps them.
uint8_t forkRitualRun(const Pet &p, uint8_t type);

// Names and the line the pet screen shows while it runs.
const char *forkRitualName(uint8_t type);
const char *forkRitualSay(uint8_t type);

// Fire's band, Dragon's band, for drawing and tests.
#define FORK_RIT_FIRE_LO   55.0f
#define FORK_RIT_FIRE_HI   90.0f
#define FORK_RIT_ROAR_LO   72.0f
#define FORK_RIT_ROAR_HI   92.0f
// Dragon's charge while the finger is down at `ms` (0..100).
float forkRitualRoarLevel(uint32_t ms);
// Psychic's and Dark's phases.
enum : uint8_t { FORK_RIT_PH_SHOW = 0, FORK_RIT_PH_INPUT, FORK_RIT_PH_SHUFFLE, FORK_RIT_PH_REVEAL };

// Tests only: forget a running ritual, and pretend `type` is today's.
void forkRitualTestReset();
void forkRitualTestType(int16_t type);   // -1: back to the creature's own
