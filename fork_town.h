#pragma once
#include <Arduino.h>
#include "pet.h"
#include "ckpt.h"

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

// THE BERRY CAFE (phase 3). Five treats, one per flavour, bought and eaten
// there. Every creature has a TASTE: a liked and a disliked flavour, or no
// preference at all, laid out as the games' 5 x 5 grid of natures (the row is
// the liked flavour, the column the disliked one, the diagonal neutral).
//
// THE TASTE IS DERIVED, NEVER STORED, from the same 21 hatch bits as the
// nature (fork.h section 3), through a different mixer so the two are
// independent: a GLUTTON is no likelier to love SWEET. This fork's five
// natures are about care, not taste, so they could not carry the games' 25
// (settled with the owner, 2026-12-12). Like the nature, changing
// tasteFromIVs() changes the taste of every creature already raised.
//
// What IS stored is which flavours the live creature has eaten, stamped with
// its forkCreatureKey(): the card shows its favourite once it has eaten it, as
// upstream's berryKnown shows the berry. A new creature starts knowing nothing.
//
// Upstream's three berries and lovesBerry() are a separate, older taste and
// are left untouched.
enum : uint8_t { FLAVOR_SPICY = 0, FLAVOR_DRY, FLAVOR_SWEET, FLAVOR_BITTER, FLAVOR_SOUR, FLAVOR_COUNT,
                 FLAVOR_NONE = 0xFF };
#define TASTE_COUNT (FLAVOR_COUNT * FLAVOR_COUNT)

// Fork balance, in one place. android/README.md quotes these.
#define TOWN_TREAT_PRICE      15   // coins a treat
#define TOWN_TREAT_FOOD       15   // any treat fills this much hunger
#define TOWN_TREAT_JOY_LIKE   20
#define TOWN_TREAT_JOY_MEH    10
#define TOWN_TREAT_JOY_YUCK   4
#define TOWN_TREAT_BOND_LIKE  2
#define TOWN_TREAT_BOND_MEH   1
#define TOWN_TREATS_DAY       3    // treats a day that give joy and bond; later ones only feed

// The taste, 0..TASTE_COUNT-1, from the hatch bits. Pure.
uint8_t tasteFromIVs(uint8_t ivAtk, uint8_t ivDef, uint8_t ivSpe, uint8_t ivHp, bool shiny);
// The taste's liked and disliked flavour; FLAVOR_NONE for a neutral taste.
uint8_t tasteLikes(uint8_t taste);
uint8_t tasteDislikes(uint8_t taste);
// The flavour's name in the current language; "" for FLAVOR_NONE.
const char *flavorName(uint8_t flavor);
// How the live pet feels about `flavor`: TOWN_LIKE, TOWN_MEH or TOWN_DISLIKE
// (the outing's three answers). TOWN_MEH for an egg or a bad flavour.
uint8_t townTasteOf(const Pet &p, uint8_t flavor);
// The flavours the live pet has eaten, a mask of 1 << FLAVOR_*; 0 for any
// other creature than the one that ate them.
uint8_t townTasteTried(const Pet &p);
// What the card may say: the favourite flavour once it has been eaten,
// FLAVOR_COUNT for a neutral taste once all five have been, else FLAVOR_NONE.
uint8_t townTasteKnown(const Pet &p);

// Can the live pet have a treat now? TOWN_OK, or why not: townCanGo()'s
// reasons, or TOWN_NOCOINS. It is AT the cafe already, so being tired is no
// reason; asleep, an egg or a ceremony still are.
enum : uint8_t { TOWN_NOCOINS = 0x40 };
uint8_t townCanTreat(const Pet &p);

// What a treat did, for the screen to show.
struct TownTreat {
  uint8_t flavor = FLAVOR_NONE;
  uint8_t like = TOWN_MEH;
  uint8_t joy = 0, bond = 0, food = 0;   // what it actually gave, after the caps
  bool sick = false;                     // eaten while sick: half the joy
  bool capped = false;                   // past the day's TOWN_TREATS_DAY
  bool found = false;                    // the favourite became known just now
};
// Buy and eat a treat of `flavor`: pays TOWN_TREAT_PRICE, fills hunger, and
// gives joy and bond by taste up to the day's cap. False, changing nothing,
// if townCanTreat() refuses or the flavour does not exist.
bool townTreat(Pet &p, uint8_t flavor, TownTreat *out);
// A GIFT (phase 9): a friend on a live visit bought a treat of `flavor` for
// the live pet. Eaten exactly as at the cafe -- by its own taste, under the
// same daily cap, and the flavour is tried -- but this phone pays nothing.
// townCanEatGift() is townCanTreat() without the coins. False, changing
// nothing, if it refuses.
uint8_t townCanEatGift(const Pet &p);
bool townTreatGift(Pet &p, uint8_t flavor, TownTreat *out);

// THE PARK (phase 4). Two things only happen here:
//
//  - PLAY: flick a ball and the pet chases it and brings it back. Pure joy, no
//    score and no training, up to TOWN_PLAY_DAY joy a day. townPlay() is one
//    fetch; the screen only animates it.
//  - WANDERERS: one to three wild creatures of the pet's region walk about.
//    WHO depends on the hour and on the weather, never on chance at the time:
//    townWanderers() is a pure function of (region, day, hour, condition), so
//    it needs no saving and two screens can never disagree. LOOK ONLY (settled
//    with the owner): they cannot be fought or caught. Every one comes from a
//    region whose pack is installed and has art, the same two filters as the
//    wild pool, and none is a legendary or a mythical.
//
// Each species seen there joins the player's MET IN TOWN list (the stamp card
// reads it), a bitmap in the town record that carries its own size.
//
// The training minigames are listed at the park too, but they are upstream's
// screens, opened unchanged; nothing about them lives here. The two PARK GAMES
// below are the park's own, listed under them (see "PARK GAMES").

// What decides who is out: the weather when it is wet, snowy or foggy, else
// the sky (a clear day is SUNNY). forkWeather() NONE means the sky alone.
enum : uint8_t {
  TOWN_PARK_SUNNY = 0, TOWN_PARK_DAY, TOWN_PARK_DAWN, TOWN_PARK_DUSK, TOWN_PARK_NIGHT,
  TOWN_PARK_RAIN, TOWN_PARK_STORM, TOWN_PARK_SNOW, TOWN_PARK_FOG, TOWN_PARK_CONDS
};
#define TOWN_WANDER_MAX     3
#define TOWN_WANDER_TYPES   3     // types each condition favours
#define TOWN_WANDER_FAV_PCT 70    // chance a wanderer is of a favoured type
#define TOWN_MET_BYTES      ((DEX_COUNT + 8) / 8)   // bit d = dex d

// Fork balance, in one place. android/README.md quotes these.
#define TOWN_PLAY_JOY       5     // one fetch
#define TOWN_PLAY_DAY       20    // joy play may give in one day
#define TOWN_PLAY_ENERGY    5     // below this it would rather sit

// The condition from forkWeather()'s kind and forkSkyPhase()'s sky. Pure.
uint8_t townParkCondition(uint8_t weather, uint8_t sky);
// The types a condition favours (TOWN_WANDER_TYPES of them). Pure.
const uint8_t *townParkTypes(uint8_t cond);
// Who walks in the park: fills out[] and returns how many (1..TOWN_WANDER_MAX),
// all different; 0 only if the region has nobody who can be drawn. Pure on its
// arguments (and on which packs are installed). `region` is a REGIONS index or
// REGION_ALL.
uint8_t townWanderers(uint8_t region, uint32_t day, uint8_t hour, uint8_t cond, int16_t out[TOWN_WANDER_MAX]);
// ...for the live pet now: its region, its clock, the weather and the sky.
uint8_t townWanderersNow(const Pet &p, int16_t out[TOWN_WANDER_MAX]);
// Put the wanderers out now on the MET list; returns how many were new, and
// saves if any were.
uint8_t townParkSee(Pet &p);
bool townMet(int16_t dex);
uint16_t townMetCount();

// Can the live pet play? TOWN_OK, or why not: an egg, asleep, a ceremony, away,
// or TOWN_TIRED below TOWN_PLAY_ENERGY. It is at the park already.
uint8_t townCanPlay(const Pet &p);
// What one fetch did.
struct TownPlay {
  uint8_t joy = 0;       // what it actually gave, after the cap
  bool sick = false;     // half the joy
  bool capped = false;   // the day's TOWN_PLAY_DAY was already given
};
// One fetch: joy up to the day's cap. False, changing nothing, if
// townCanPlay() refuses.
bool townPlay(Pet &p, TownPlay *out);

// PARK GAMES (community plan, phase D): FISHING and RHYTHM, two rows the
// training sheet shows only when the park opens it. Their rules are pure
// headers ported from johanvanhelden's fork (fork_fishing.h, fork_rhythm.h);
// what a round PAYS is here, in one function, so the screen and the tests ask
// the same thing.
//
//  - JOY, from the same TOWN_PLAY_DAY as the fetch: the park's play is one
//    daily allowance whichever way it is spent. A round scoring TOWN_GAME_FULL
//    or more is worth TOWN_GAME_JOY, less pro rata, then scaled by the
//    training tier's pay (forkTrainPay(), x1.25 to x1.75 as the games harden
//    with level) BEFORE the cap.
//  - FISHING: the first round each day that lands a rare fish also finds an
//    item, one weighted draw over the wild drop table (Inventory's).
//  - RHYTHM: bond, 1 + joy/4 (before the cap), under addBond()'s own daily cap.
//  - A round left early is paid what it had scored (every minigame banks on
//    exit). A round scoring 0 pays nothing and costs nothing.
//  - Either costs TOWN_GAME_ENERGY, never below TOWN_PLAY_ENERGY's floor
//    taken by a fetch: like the type quiz, it tires without being physical.
//  - The record of each is the PLAYER's, in the town record.
enum : uint8_t { TOWN_GAME_FISH = 0, TOWN_GAME_RHYTHM, TOWN_GAMES };
#define TOWN_GAME_JOY       10    // a full round, before the tier's pay and the day's cap
#define TOWN_GAME_ENERGY    4
static const uint16_t TOWN_GAME_FULL[TOWN_GAMES] = { 12, 60 };   // score of a "full" round
struct TownGame {
  uint8_t joy = 0;        // what it actually gave, after the cap
  uint8_t bond = 0;       // ...and bond, after addBond()'s cap (rhythm)
  uint8_t item = 0;       // ItemKey found (fishing), 0 = none
  bool capped = false;    // the day's TOWN_PLAY_DAY was already given
  bool sick = false;      // half the joy, as a fetch
  bool record = false;    // a new best
};
// Pays a round of `game` that scored `score` (and landed `rares` rare fish).
// `tier` is the one the round was PLAYED at (forkTrainTier()). False,
// changing nothing, if townCanPlay() refuses at the start -- the screen asks
// that before a round begins, so a round once begun is always paid.
bool townGamePay(Pet &p, uint8_t game, uint16_t score, uint8_t rares, uint8_t tier, TownGame *out);
// The player's best round of `game`.
uint16_t townGameBest(uint8_t game);
// The joy a round is worth before the day's cap. Pure.
uint8_t townGameJoyFor(uint8_t game, uint16_t score, uint8_t tier);

// THE POKEMON CENTER (phase 5). Two things only happen here:
//
//  - THE CURE: a sick pet is treated with no medicine. The first cure each day
//    is FREE; any later one that day costs TOWN_CURE_PRICE, the medicine's
//    price. It never takes a medicine from the bag. That closes the dead end of
//    a sick creature, no medicine and no coins: come to the Center tomorrow at
//    the latest. The free one is per PLAYER, not per creature.
//  - THE CHECK-UP: the nurse reads the pet's state in words, every visit and
//    free: its lowest need, its care mistakes, and how near its next evolution
//    is (the card's own line, cardEvoStatus(), never a copy of the rule).
//    Which need she names first is townClerkLine()'s answer, so the Mart's
//    shopkeeper and the nurse can never notice different things.
#define TOWN_CURE_PRICE FORK_MED_PRICE
enum : uint8_t { TOWN_NOTSICK = 0x41 };
enum : uint8_t { TOWN_NEED_FOOD = 0, TOWN_NEED_JOY, TOWN_NEED_ENERGY, TOWN_NEED_HYGIENE, TOWN_NEEDS };
// The need that is lowest (the first in that order on a tie), and its value.
uint8_t townLowestNeed(const Pet &p, uint8_t *value = nullptr);
// Is today's free cure still unused?
bool townCureFree(const Pet &p);
// What a cure would cost now: 0 when it is free.
uint16_t townCurePrice(const Pet &p);
// Can the Center cure the live pet now? TOWN_OK, or why not: an egg, a
// ceremony, asleep, away, TOWN_NOTSICK, or TOWN_NOCOINS (not free today and
// fewer coins than the price).
uint8_t townCanCure(const Pet &p);
// What a cure did.
struct TownCure {
  bool free = false;     // it was today's free one
  uint16_t paid = 0;     // coins it cost
};
// Cure the live pet: free once a day, then TOWN_CURE_PRICE. False, changing
// nothing, if townCanCure() refuses.
bool townCure(Pet &p, TownCure *out);

// THE STAMP CARD (phase 6). Four rows of four, one row per place. The first
// visit stamps each place, and three milestones of that place stamp the rest.
//
//  - A STAMP IS DERIVED, NEVER STORED: townStampOf() reads the record's own
//    counters, so a save made before the card already holds every stamp it
//    has earned, and the card and the record cannot disagree. Only two things
//    are stored: which stamps were already announced, and which rewards were
//    already given, so neither happens twice.
//  - A FULL ROW GIVES ITS PLACE'S HAT (an accessory, fork.h section 14), and a
//    full card gives one medal: +1 to the player's medal count, once ever.
//  - THE CARD IS THE PLAYER'S, like the badges and the Pokedex: the town
//    record is its own and no ending touches it.
//
// Fork-only. Stamps are counted, given and saved only with forkFeatures().
enum : uint8_t {
  TOWN_STK_VISITS = 0,   // visits to the row's place
  TOWN_STK_BUYS,         // things bought in the Mart
  TOWN_STK_DEALS,        // the day's deal bought in the Mart
  TOWN_STK_TREATS,       // treats eaten
  TOWN_STK_FLAVORS,      // flavours ever tasted
  TOWN_STK_FETCHES,      // fetches in the park
  TOWN_STK_MET,          // species met in the park
  TOWN_STK_CURES,        // cures at the Center
};
#define TOWN_STAMP_ROW 4
#define TOWN_STAMPS    (TOWN_PLACES * TOWN_STAMP_ROW)   // stamp i is in row i / 4: TOWN_* place order
#define TOWN_STAMP_ALL ((uint16_t)((1u << TOWN_STAMPS) - 1))
#define TOWN_PAID_MEDAL 0x10   // TownState::stampPaid: bits 0..3 the rows' hats, this the medal
struct TownState;
struct TownStampDef { uint8_t kind; uint16_t need; };
extern const TownStampDef TOWN_STAMP_DEF[TOWN_STAMPS];
// How far a record is towards stamp i: what it has (capped at the need) and
// the need. False for a stamp that does not exist. Pure.
bool townStampProgress(const TownState &s, uint8_t i, uint32_t *have, uint32_t *need);
// Is stamp i earned in s? Pure.
bool townStampOf(const TownState &s, uint8_t i);
// Every stamp earned in s, bit i = stamp i. Pure.
uint16_t townStampMask(const TownState &s);
// ...and gTown's, and how many.
uint16_t townStamps();
uint8_t townStampCount();
// Row `place` is full in mask m.
inline bool townStampRowFull(uint16_t m, uint8_t place) {
  const uint16_t row = (uint16_t)(((1u << TOWN_STAMP_ROW) - 1) << (place * TOWN_STAMP_ROW));
  return place < TOWN_PLACES && (m & row) == row;
}
// The hat a full row gives (an accessory, FORK_ACC_*). Pure.
uint8_t townStampHat(uint8_t place);
// What the stamp asks for, in the current language: "10 VISITS".
const char *townStampText(uint8_t i, char *buf, size_t n);
// Announces stamps newly earned (a banner, once) and pays what is owed: the
// hat of every full row, and the medal for a full card, each once ever.
// Saves when anything changed. The town's actions call it; so does the 30 s
// clock, which is what pays a save that earned its stamps before the card.
void townStampPoll(Pet &p);
// The Mart's shop counts a purchase made there (and whether it was the deal).
void townMartBought(Pet &p, bool deal);

// The player's town record. The day's counters reset when the day changes.
struct TownState {
  uint32_t day = 0;                     // Pet::today() the counters below are for
  uint8_t joyToday = 0;                 // joy outings gave that day
  uint8_t bondToday = 0;                // bond outings gave that day
  uint16_t visits[TOWN_PLACES] = {};    // outings ever, per place (the stamp card reads these)
  uint32_t outings = 0;                 // outings ever
  // phase 3, the cafe
  uint32_t tasteKey = 0;                // forkCreatureKey() of the creature tasteTried belongs to
  uint8_t tasteTried = 0;               // flavours it has eaten, 1 << FLAVOR_*
  uint8_t treatsToday = 0;              // treats eaten on `day` (counts past the cap)
  uint8_t flavorsEver = 0;              // flavours any creature has eaten (the stamp card)
  uint32_t treats = 0;                  // treats ever
  // phase 4, the park
  uint8_t playToday = 0;                // joy play gave on `day`
  uint32_t fetches = 0;                 // fetches ever
  uint8_t met[TOWN_MET_BYTES] = {};     // species met in the park, bit d = dex d
  // phase 5, the Center
  uint32_t cureDay = 0;                 // townDayOf() + 1 of the last free cure; 0 = never
  uint32_t cures = 0;                   // cures ever, free or paid
  // phase 6, the stamp card
  uint32_t martBuys = 0;                // things bought in the Mart
  uint32_t dealBuys = 0;                // ...of them, the day's deal
  uint16_t stampSeen = 0;               // stamps already announced, bit i = stamp i
  uint8_t stampPaid = 0;                // rewards given: bit p row p's hat, TOWN_PAID_MEDAL the medal
  // community plan phase D, the park games
  uint16_t gameBest[TOWN_GAMES] = {};   // the best round of each
  uint32_t fishItemDay = 0;             // townDayOf() + 1 of the last fishing find; 0 = never
  uint32_t gamesPlayed = 0;             // rounds ever, either game
};
extern TownState gTown;
// How many species a record has met in the park (townMetCount() is gTown's).
uint16_t townMetCountOf(const TownState &s);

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
#define TOWN_VERSION 5
// The largest record this build writes, worked out from its parts (see the
// layout in fork_town.cpp), with room for what a later phase appends.
#define TOWN_CAFE_BLOCK 12                        // phase 3's block, after the outings
#define TOWN_PARK_BLOCK (8 + TOWN_MET_BYTES)      // phase 4's, after the cafe's
#define TOWN_CENTER_BLOCK 8                       // phase 5's, after the park's
#define TOWN_STAMP_BLOCK 12                       // phase 6's, after the Center's
#define TOWN_GAMES_BLOCK 12                       // the park games', after the stamp card's
#define TOWN_CAP     (CKPT_HDR + 8 + 2 * TOWN_PLACES + 4 + TOWN_CAFE_BLOCK + TOWN_PARK_BLOCK + \
                      TOWN_CENTER_BLOCK + TOWN_STAMP_BLOCK + TOWN_GAMES_BLOCK + CKPT_CRC + 64)
void townBegin();
bool townSave();
uint16_t townEncode(const TownState &s, uint8_t *buf, size_t cap, uint32_t generation);
bool townDecode(const uint8_t *buf, uint16_t n, TownState &out);

// The serial console's TOWN: the record and the live pet's feelings.
void townPrint(const Pet &p);
