#pragma once
#include <stdint.h>
#include <stddef.h>
#include "fork_trainers.h"

// ANDROID FORK: TRAINER CARDS. The phone's player card becomes something the
// player builds -- one of eight original trainers in their own colours, a
// banner, a card colour and pattern, a title, six favourite species, up to four
// stickers and a free-text motto -- and it travels: the link room shows the
// other player's card, and a creature received in a trade keeps its ORIGINAL
// TRAINER's card for good. The board keeps upstream's player card and avatars.
//
// Logic only: no drawing here (fork_cardui.h draws, inside the sketch), so the
// tests can drive every rule without a screen.
//
// FOUR RULES.
//
// 1. A CARD IS A FIXED, VERSIONED BYTE STRING (CARD_WIRE_LEN), the same on
//    the wire and in the save. It is APPEND-ONLY by byte offset, like every
//    record in this project: a reader takes the prefix it knows. Every index in
//    it (body, colours, pattern, title, stickers, favourites) is a position in
//    an append-only list, so NOTHING IN THOSE LISTS IS EVER REORDERED --
//    a reorder would recolour every saved card and every card on another phone.
//
// 2. NOTHING READ IS TRUSTED. cardDecode() clamps every index into range and
//    cleans both strings to printable ASCII, NUL-terminated -- the font has no
//    other glyphs, and a card arrives from another phone (link.cpp's
//    linkMonTo() rule). A card from a save gets the same treatment.
//
// 3. TWO RECORDS OF THEIR OWN, beside the kept forms' (fork_adv.h) and for the
//    same reasons: `tcdA`/`tcdB` holds the player's choices, `tcbA`/`tcbB` the
//    card book. Neither touches upstream's checkpoints or PartyMon.
//
// 4. WHAT A CARD CLAIMS IS DERIVED AT THE MOMENT IT IS SHOWN OR SENT
//    (forkCardMine()): name, trainer id, frame, Pokedex count and badges come
//    from the save, a favourite's shiny star only shows when that species is
//    registered shiny, and a title, pattern or sticker the save has not earned
//    falls back (a restored older save). The stored record holds choices only.

#define CARD_NAME_LEN 12     // with the NUL; pet.trainerName's size
#define CARD_MOTTO_LEN 25    // 24 characters and the NUL
#define CARD_FAVS 6
#define CARD_STICKERS 4      // on the card at once
#define CARD_SPOTS 8         // where a sticker may sit
#define CARD_WIRE_LEN 80

// Card and banner colours. APPEND-ONLY (rule 1).
#define CARD_COLORS 12
extern const uint16_t CARD_COLOR[CARD_COLORS];   // RGB565
bool cardColorDark(uint8_t c);   // text on it should be white

enum : uint8_t { CARD_BANNER_CLASSIC = 0, CARD_BANNER_RIBBON, CARD_BANNER_SPLIT, CARD_BANNER_STYLES };
enum : uint8_t {
  CARD_PAT_PLAIN = 0, CARD_PAT_DOTS, CARD_PAT_STRIPES, CARD_PAT_CHECKER, CARD_PAT_DIAMOND,
  CARD_PATTERNS
};
// Titles: the line under the name. APPEND-ONLY.
enum : uint8_t {
  CARD_TITLE_ROOKIE = 0, CARD_TITLE_BADGE, CARD_TITLE_GYM, CARD_TITLE_HARD, CARD_TITLE_COLLECTOR,
  CARD_TITLE_RESEARCHER, CARD_TITLE_SHINY, CARD_TITLE_DEN, CARD_TITLE_TRADER, CARD_TITLE_DEVOTED,
  CARD_TITLES
};
// Stickers: 0 is "none". APPEND-ONLY.
enum : uint8_t {
  CARD_STK_NONE = 0, CARD_STK_STAR, CARD_STK_HEART, CARD_STK_NOTE, CARD_STK_BOLT, CARD_STK_CROWN,
  CARD_STK_FLAME, CARD_STK_LEAF, CARD_STK_BOOK, CARD_STK_SPARKLE, CARD_STK_PICK, CARD_STK_SWAP,
  CARD_STK_MEDAL, CARD_STK_COUNT
};

struct TrainerCard {
  uint32_t tid = 0;                // trainer id (forkRaidPlayer()); 0 = no card
  char name[CARD_NAME_LEN] = "";
  uint8_t body = 0;                // TRAINER_BODY index
  uint8_t col[TRAINER_PARTS] = { 0, 0, 0, 0, 0, 0 };   // palette index per part
  uint8_t banner = 0;              // CARD_COLOR index
  uint8_t bannerStyle = CARD_BANNER_CLASSIC;
  uint8_t base = 9;                // CARD_COLOR index of the card body
  uint8_t pattern = CARD_PAT_PLAIN;
  uint8_t frame = 0;               // FORK_FRAME_* shown (snapshot)
  uint8_t title = CARD_TITLE_ROOKIE;
  int16_t fav[CARD_FAVS] = { 0, 0, 0, 0, 0, 0 };   // dex, 0 = empty
  uint8_t favShiny = 0;            // bit i: fav[i] shows its shiny star
  uint8_t sticker[CARD_STICKERS] = { 0, 0, 0, 0 };  // CARD_STK_*
  uint8_t spot[CARD_STICKERS] = { 0, 1, 2, 3 };     // 0..CARD_SPOTS-1, distinct
  char motto[CARD_MOTTO_LEN] = "";
  uint16_t dexCount = 0;           // registered species (snapshot)
  uint8_t badges = 0;              // badges, every region, easy ladder (snapshot)
  // The trainer's live pet when the card was made (snapshot): a friend's pet
  // visits the park as this (fork_friends.h). 0 = an egg, or an older card.
  int16_t lead = 0;
  bool leadShiny = false;

  bool valid() const { return tid != 0; }
};

// The palette size for part p (hair 12, skin 6, clothes 15).
uint8_t cardPartColors(uint8_t part);
// A body's own colours: what a fresh card and RESET use.
void cardDefaultLook(TrainerCard &c, uint8_t body);

// Rule 1 and 2. encode writes exactly CARD_WIRE_LEN bytes. decode reads any
// n >= the bytes it knows (a longer card is a later build's; a shorter one is
// not a card) and cleans the result. False leaves `out` as a fresh card.
void cardEncode(const TrainerCard &c, uint8_t *out);
bool cardDecode(const uint8_t *in, size_t n, TrainerCard &out);
// Clean a card in place: every index in range, strings ASCII and terminated,
// sticker spots distinct. cardDecode() calls it; so does anything that builds
// a card from parts.
void cardSanitize(TrainerCard &c);
// Printable ASCII only, cut to cap-1, NUL-terminated (what the font can draw).
void cardCleanText(char *s, size_t cap);

// --- what has been earned ---------------------------------------------------
//
// Everything a card can unlock, read off the save in one place
// (forkCardProgress()) and passed in, so the rules are pure and testable.
struct CardProgress {
  uint16_t dex = 0;          // species registered
  uint16_t shinies = 0;      // species registered shiny
  uint16_t badges = 0;       // badges, every region, easy ladder
  uint8_t regionsCleared = 0;   // regions with all eight easy badges
  bool hardBadge = false;    // any badge on HARD
  uint16_t medals = 0;       // totalMedals
  uint16_t bestStreak = 0;
  uint8_t denDeepest = 0;    // gDenMeta.deepest
  uint8_t traders = 0;       // trainers traded with (the card book)
};
// Where a locked item says how to open it: the goal and how far along.
struct CardGoal {
  uint8_t kind = 0;          // CARD_GOAL_*; NONE = always open
  uint16_t need = 0;
};
enum : uint8_t {
  CARD_GOAL_NONE = 0, CARD_GOAL_DEX, CARD_GOAL_SHINY, CARD_GOAL_BADGES, CARD_GOAL_REGION,
  CARD_GOAL_HARD, CARD_GOAL_MEDALS, CARD_GOAL_STREAK, CARD_GOAL_DEN, CARD_GOAL_TRADERS
};
CardGoal cardTitleGoal(uint8_t title);
CardGoal cardStickerGoal(uint8_t sticker);
CardGoal cardPatternGoal(uint8_t pattern);
bool cardGoalMet(const CardGoal &g, const CardProgress &p);
// How far along: the count that goal reads (a bool goal reads 0 or 1).
uint16_t cardGoalHave(const CardGoal &g, const CardProgress &p);
// Rule 4: a card as it may be shown with this progress -- any title, pattern
// or sticker not earned falls back to the always-open one / is removed.
void cardApplyUnlocks(TrainerCard &c, const CardProgress &p);

// --- the player's own card ----------------------------------------------------

// Opens the record and loads it. Nothing unless forkFeatures(). A save with no
// record yet starts from the body matching its upstream avatar's slot, in that
// body's own colours.
class Pet;
void forkCardBegin(uint8_t avatar);
// The stored choices (only the looks are meaningful; see rule 4).
TrainerCard &forkCardEdit();
// Writes the choices. False if the write failed.
bool forkCardSave();
// The card as it is shown and sent right now (rule 4).
TrainerCard forkCardMine(const Pet &p);
CardProgress forkCardProgress(const Pet &p);
// Sticker placement: put sticker s on the card (or take it off). False when
// four are already on, or s is locked. Toggle semantics.
bool forkCardToggleSticker(uint8_t s, const CardProgress &p);
// Move the sticker in slot i to the next free spot.
void forkCardMoveSticker(uint8_t i);

// --- the card book: original trainers ------------------------------------------
//
// Cards of other trainers, one copy per trainer id (the newest snapshot), and
// for each creature received in a trade, which card is its ORIGINAL TRAINER.
// A creature is named the way kept forms name it (fork_adv.h): its key
// (forkKeyOf(), IVs and shiny) -- plus its FAMILY's first species, so the entry
// survives evolution and two families sharing IVs cannot share an entry.
//
// Traded back to its original trainer, a creature KEEPS its entry, marked
// "returned" (the owner's decision); the card then is the player's own.

#define CARD_BOOK_CARDS 32
#define CARD_BOOK_OT 160
#define CARD_OT_ENTRY 12

enum : uint8_t { CARD_OT_RETURNED = 0x01 };

struct CardOt {
  uint32_t key = 0;     // forkKeyOf(); 0 = empty
  int16_t root = 0;     // the family's first species
  uint8_t card = 0;     // index into the book's cards
  uint8_t flags = 0;    // CARD_OT_*
  uint32_t day = 0;     // the local day (epoch / 86400) it arrived
};

// The family's first species (bulbasaur for venusaur); dex itself if none.
int16_t cardFamilyRoot(int16_t dex);

void forkCardBookBegin();
// A creature arrived in a trade carrying `ot` as its original trainer.
// Stores the card (replacing that trainer's older snapshot) and the entry.
// False if nothing could be written.
bool forkCardReceived(uint32_t key, int16_t dex, const TrainerCard &ot, uint32_t day);
// The original trainer's card for this creature, if it has one: false for a
// creature never traded to this player. `flags`/`day` may be null.
bool forkCardOtOf(uint32_t key, int16_t dex, TrainerCard &out, uint8_t *flags, uint32_t *day);
// The card that goes WITH a creature this player trades away: its original
// trainer's when it has one (and that is not this player), else the player's.
TrainerCard forkCardOutgoing(const Pet &p, uint32_t key, int16_t dex);
// Distinct trainers in the book (CARD_TITLE_TRADER, CARD_STK_SWAP).
uint8_t forkCardTraders();

// For tests: the records' codecs without the store, and a reset.
uint16_t forkCardBookEncode(uint8_t *buf, size_t cap, uint32_t generation);
bool forkCardBookDecode(const uint8_t *buf, uint16_t n);
void forkCardBookClear();
uint8_t forkCardBookCards();
uint8_t forkCardBookOts();

// --- where things sit on a card (the phone draws it; layout is pure) -------------
//
// One function places everything, and the drawing (fork_cardui.h), the PLAYER
// tab's taps and the tests all read it.
#define CARD_W 434
#define CARD_STK_SCALE 3   // a sticker on the card: 36 px
#define CARD_STK_SIZE (CARD_STK_PX * CARD_STK_SCALE)
#define CARD_LINE 3        // the chunky outline (UI_CHUNK_LINE)

// What the three lines beside the trainer say (drawTrainerCard()).
enum : uint8_t { CARD_VIEW_OWN = 0, CARD_VIEW_OTHER };

struct CardLayout {
  int x, y, w, h, bandH;
  int nameX, nameY, titleY;
  int tileX, tileY, tileW, tileH;   // the trainer's tile
  int trX, trY, trS;                // the trainer on it
  int statsX, statsY;               // three lines beside the tile
  int mottoY;
  int favX, favY, favW, favH, favGap;
};

inline CardLayout cardLayout(int x, int y, int w) {
  CardLayout L;
  L.x = x; L.y = y; L.w = w;
  L.bandH = 76;
  L.nameX = x + 20; L.nameY = y + 14; L.titleY = y + 50;
  L.tileX = x + 16; L.tileY = y + L.bandH + 14; L.tileW = 104; L.tileH = 128;
  L.trS = 4;
  L.trX = L.tileX + (L.tileW - TRAINER_W * L.trS) / 2;
  L.trY = L.tileY + (L.tileH - TRAINER_H * L.trS) / 2;
  L.statsX = L.tileX + L.tileW + 18; L.statsY = L.y + L.bandH + 22;
  L.mottoY = L.tileY + L.tileH + 14;
  L.favGap = 8; L.favX = x + 16;
  L.favW = (w - 32 - 5 * L.favGap) / 6; L.favH = 64;
  L.favY = L.mottoY + 30;
  L.h = L.favY + L.favH + 16 - y;
  return L;
}
inline int trainerCardH(int w) { return cardLayout(0, 0, w).h; }
// A card in one row (drawMiniCard()): the link room, the Den.
#define MINI_CARD_H 92

// Where sticker spot i sits (its top-left), round the edges of the card's
// content so a sticker decorates rather than covers.
inline void cardSpotXY(const CardLayout &L, uint8_t spot, int *sx, int *sy) {
  const int S = CARD_STK_SIZE;
  switch (spot % CARD_SPOTS) {
    case 0: *sx = L.x + L.w - S - 14; *sy = L.y + 10; break;                     // band, right
    case 1: *sx = L.x + L.w - 2 * S - 26; *sy = L.y + 30; break;                 // band, beside it
    case 2: *sx = L.tileX + L.tileW - S + 10; *sy = L.tileY - 10; break;         // the tile's corner
    case 3: *sx = L.tileX - 8; *sy = L.tileY + L.tileH - S + 8; break;           // the tile's foot
    case 4: *sx = L.x + L.w - S - 14; *sy = L.statsY - 4; break;                 // beside the lines
    case 5: *sx = L.x + L.w - S - 14; *sy = L.mottoY - S + 6; break;             // over the motto's end
    case 6: *sx = L.statsX + 8; *sy = L.statsY + 76; break;                      // under the lines
    default: *sx = L.x + L.w - S - 10; *sy = L.favY - S + 10; break;             // the favourites' corner
  }
}

