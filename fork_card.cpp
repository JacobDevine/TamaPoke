#include "fork_card.h"
#include "fork.h"
#include "fork_denmeta.h"
#include "fork_raidnet.h"
#include "pet.h"
#include "dex.h"
#include "trainers.h"
#include "ckpt.h"
#include <Arduino.h>
#include <Preferences.h>
#include <stdio.h>
#include <string.h>

// See fork_card.h for the rules.

// Card colours, APPEND-ONLY. The red is the phone's tab bar; the cream is the
// avatar tile the card used to draw.
const uint16_t CARD_COLOR[CARD_COLORS] = {
  0xC961,   // red      #cc2f0b (UI_PHONE_RED)
  0xF447,   // orange   #f08a3c
  0xF606,   // yellow   #f2c230
  0x3CC9,   // green    #3f9b4f
  0x1C51,   // teal     #1f8a8a
  0x4C9C,   // blue     #4a90e2
  0x1907,   // navy     #1b2238 (UI_PHONE_NAVY)
  0x8B1A,   // purple   #8a63d2
  0xEAF3,   // pink     #e85d9a
  0xFFBA,   // cream    #fdf5d2
  0xFFFF,   // white
  0xE73C,   // grey     #e4e4e4
};
static const bool CARD_DARK[CARD_COLORS] = {
  true, false, false, true, true, true, true, true, true, false, false, false,
};
bool cardColorDark(uint8_t c) { return c < CARD_COLORS && CARD_DARK[c]; }

uint8_t cardPartColors(uint8_t part) {
  return part == TP_HAIR ? TR_HAIR_N : part == TP_SKIN ? TR_SKIN_N : TR_CLOTH_N;
}

void cardDefaultLook(TrainerCard &c, uint8_t body) {
  c.body = body < TRAINER_BODIES ? body : 0;
  for (uint8_t p = 0; p < TRAINER_PARTS; p++) c.col[p] = TRAINER_BODY[c.body].col[p];
}

// --- the byte string ----------------------------------------------------------
// Offsets, APPEND-ONLY.
#define CW_TID 0         // u32
#define CW_NAME 4        // CARD_NAME_LEN
#define CW_BODY 16
#define CW_COL 17        // TRAINER_PARTS
#define CW_BANNER 23
#define CW_STYLE 24
#define CW_BASE 25
#define CW_PATTERN 26
#define CW_FRAME 27
#define CW_TITLE 28
#define CW_FAV 29        // i16 x CARD_FAVS
#define CW_FAVSHINY 41
#define CW_STICKER 42    // CARD_STICKERS
#define CW_SPOT 46       // CARD_STICKERS
#define CW_MOTTO 50      // CARD_MOTTO_LEN
#define CW_DEX 75        // u16
#define CW_BADGES 77
#define CW_LEAD 78       // u16: the live pet's dex, bit 15 its shiny flag
#define CW_KNOWN 78      // the bytes a card must have; CW_LEAD is read when present
static_assert(CW_MOTTO + CARD_MOTTO_LEN == CW_DEX, "the motto ends where the counts start");
static_assert(CW_KNOWN <= CARD_WIRE_LEN, "a card fits its wire length");
static_assert(TRAINER_PARTS == 6, "the colours take bytes 17..22");

void cardCleanText(char *s, size_t cap) {
  if (!cap) return;
  s[cap - 1] = 0;
  size_t i = 0;
  for (; i < cap - 1 && s[i]; i++)
    if ((uint8_t)s[i] < 0x20 || (uint8_t)s[i] > 0x7E) s[i] = ' ';
  for (; i < cap; i++) s[i] = 0;   // nothing stray after the end either
}

void cardSanitize(TrainerCard &c) {
  if (c.body >= TRAINER_BODIES) c.body = 0;
  for (uint8_t p = 0; p < TRAINER_PARTS; p++)
    if (c.col[p] >= cardPartColors(p)) c.col[p] = TRAINER_BODY[c.body].col[p];
  if (c.banner >= CARD_COLORS) c.banner = 0;
  if (c.base >= CARD_COLORS) c.base = 9;
  if (c.bannerStyle >= CARD_BANNER_STYLES) c.bannerStyle = CARD_BANNER_CLASSIC;
  if (c.pattern >= CARD_PATTERNS) c.pattern = CARD_PAT_PLAIN;
  if (c.frame >= FORK_FRAME_COUNT) c.frame = 0;
  if (c.title >= CARD_TITLES) c.title = CARD_TITLE_ROOKIE;
  for (uint8_t i = 0; i < CARD_FAVS; i++) {
    if (c.fav[i] < 1 || c.fav[i] > DEX_COUNT) c.fav[i] = 0;
    if (!c.fav[i]) c.favShiny &= (uint8_t)~(1u << i);
  }
  c.favShiny &= (1u << CARD_FAVS) - 1;
  if (c.lead < 1 || c.lead > DEX_COUNT) c.lead = 0;
  if (!c.lead) c.leadShiny = false;
  // Stickers: known ones, each on its own spot. A clash moves the later one to
  // the first free spot rather than dropping it.
  uint8_t used = 0;
  for (uint8_t i = 0; i < CARD_STICKERS; i++) {
    if (c.sticker[i] >= CARD_STK_COUNT) c.sticker[i] = CARD_STK_NONE;
    if (c.spot[i] >= CARD_SPOTS || (used >> c.spot[i]) & 1) {
      for (uint8_t s = 0; s < CARD_SPOTS; s++)
        if (!((used >> s) & 1)) { c.spot[i] = s; break; }
    }
    used |= (uint8_t)(1u << c.spot[i]);
  }
  cardCleanText(c.name, sizeof(c.name));
  cardCleanText(c.motto, sizeof(c.motto));
}

void cardEncode(const TrainerCard &c, uint8_t *b) {
  memset(b, 0, CARD_WIRE_LEN);
  ckptWr32(b + CW_TID, c.tid);
  memcpy(b + CW_NAME, c.name, CARD_NAME_LEN);
  b[CW_NAME + CARD_NAME_LEN - 1] = 0;
  b[CW_BODY] = c.body;
  memcpy(b + CW_COL, c.col, TRAINER_PARTS);
  b[CW_BANNER] = c.banner;
  b[CW_STYLE] = c.bannerStyle;
  b[CW_BASE] = c.base;
  b[CW_PATTERN] = c.pattern;
  b[CW_FRAME] = c.frame;
  b[CW_TITLE] = c.title;
  for (uint8_t i = 0; i < CARD_FAVS; i++) ckptWr16(b + CW_FAV + 2 * i, (uint16_t)c.fav[i]);
  b[CW_FAVSHINY] = c.favShiny;
  memcpy(b + CW_STICKER, c.sticker, CARD_STICKERS);
  memcpy(b + CW_SPOT, c.spot, CARD_STICKERS);
  memcpy(b + CW_MOTTO, c.motto, CARD_MOTTO_LEN);
  b[CW_MOTTO + CARD_MOTTO_LEN - 1] = 0;
  ckptWr16(b + CW_DEX, c.dexCount);
  b[CW_BADGES] = c.badges;
  ckptWr16(b + CW_LEAD, (uint16_t)((c.lead > 0 ? c.lead : 0) | (c.leadShiny ? 0x8000u : 0)));
}

bool cardDecode(const uint8_t *b, size_t n, TrainerCard &c) {
  c = TrainerCard();
  if (!b || n < CW_KNOWN) return false;
  c.tid = ckptRd32(b + CW_TID);
  memcpy(c.name, b + CW_NAME, CARD_NAME_LEN);
  c.body = b[CW_BODY];
  memcpy(c.col, b + CW_COL, TRAINER_PARTS);
  c.banner = b[CW_BANNER];
  c.bannerStyle = b[CW_STYLE];
  c.base = b[CW_BASE];
  c.pattern = b[CW_PATTERN];
  c.frame = b[CW_FRAME];
  c.title = b[CW_TITLE];
  for (uint8_t i = 0; i < CARD_FAVS; i++) c.fav[i] = (int16_t)ckptRd16(b + CW_FAV + 2 * i);
  c.favShiny = b[CW_FAVSHINY];
  memcpy(c.sticker, b + CW_STICKER, CARD_STICKERS);
  memcpy(c.spot, b + CW_SPOT, CARD_STICKERS);
  memcpy(c.motto, b + CW_MOTTO, CARD_MOTTO_LEN);
  c.dexCount = ckptRd16(b + CW_DEX);
  if (c.dexCount > DEX_COUNT) c.dexCount = DEX_COUNT;
  c.badges = b[CW_BADGES];
  if (n >= CW_LEAD + 2) {
    const uint16_t l = ckptRd16(b + CW_LEAD);
    c.lead = (int16_t)(l & 0x7FFF);
    c.leadShiny = (l & 0x8000u) != 0;
  }
  cardSanitize(c);
  return true;
}

// --- unlocks ----------------------------------------------------------------

static CardGoal goal(uint8_t kind, uint16_t need) {
  CardGoal g;
  g.kind = kind;
  g.need = need;
  return g;
}

CardGoal cardTitleGoal(uint8_t t) {
  switch (t) {
    case CARD_TITLE_BADGE: return goal(CARD_GOAL_BADGES, 1);
    case CARD_TITLE_GYM: return goal(CARD_GOAL_REGION, 1);
    case CARD_TITLE_HARD: return goal(CARD_GOAL_HARD, 1);
    case CARD_TITLE_COLLECTOR: return goal(CARD_GOAL_DEX, 100);
    case CARD_TITLE_RESEARCHER: return goal(CARD_GOAL_DEX, 500);
    case CARD_TITLE_SHINY: return goal(CARD_GOAL_SHINY, 5);
    case CARD_TITLE_DEN: return goal(CARD_GOAL_DEN, 10);
    case CARD_TITLE_TRADER: return goal(CARD_GOAL_TRADERS, 5);
    case CARD_TITLE_DEVOTED: return goal(CARD_GOAL_STREAK, 30);
    default: return goal(CARD_GOAL_NONE, 0);
  }
}

CardGoal cardStickerGoal(uint8_t s) {
  switch (s) {
    case CARD_STK_BOLT: return goal(CARD_GOAL_BADGES, 1);
    case CARD_STK_CROWN: return goal(CARD_GOAL_REGION, 1);
    case CARD_STK_FLAME: return goal(CARD_GOAL_STREAK, 7);
    case CARD_STK_LEAF: return goal(CARD_GOAL_DEX, 50);
    case CARD_STK_BOOK: return goal(CARD_GOAL_DEX, 250);
    case CARD_STK_SPARKLE: return goal(CARD_GOAL_SHINY, 5);
    case CARD_STK_PICK: return goal(CARD_GOAL_DEN, 10);
    case CARD_STK_SWAP: return goal(CARD_GOAL_TRADERS, 5);
    case CARD_STK_MEDAL: return goal(CARD_GOAL_MEDALS, 10);
    default: return goal(CARD_GOAL_NONE, 0);   // star, heart, note: open
  }
}

CardGoal cardPatternGoal(uint8_t pat) {
  switch (pat) {
    case CARD_PAT_STRIPES: return goal(CARD_GOAL_DEX, 100);
    case CARD_PAT_CHECKER: return goal(CARD_GOAL_DEX, 250);
    case CARD_PAT_DIAMOND: return goal(CARD_GOAL_DEX, 500);
    default: return goal(CARD_GOAL_NONE, 0);
  }
}

uint16_t cardGoalHave(const CardGoal &g, const CardProgress &p) {
  switch (g.kind) {
    case CARD_GOAL_DEX: return p.dex;
    case CARD_GOAL_SHINY: return p.shinies;
    case CARD_GOAL_BADGES: return p.badges;
    case CARD_GOAL_REGION: return p.regionsCleared;
    case CARD_GOAL_HARD: return p.hardBadge ? 1 : 0;
    case CARD_GOAL_MEDALS: return p.medals;
    case CARD_GOAL_STREAK: return p.bestStreak;
    case CARD_GOAL_DEN: return p.denDeepest;
    case CARD_GOAL_TRADERS: return p.traders;
    default: return 0;
  }
}

bool cardGoalMet(const CardGoal &g, const CardProgress &p) {
  return g.kind == CARD_GOAL_NONE || cardGoalHave(g, p) >= g.need;
}

void cardApplyUnlocks(TrainerCard &c, const CardProgress &p) {
  if (!cardGoalMet(cardTitleGoal(c.title), p)) c.title = CARD_TITLE_ROOKIE;
  if (!cardGoalMet(cardPatternGoal(c.pattern), p)) c.pattern = CARD_PAT_PLAIN;
  for (uint8_t i = 0; i < CARD_STICKERS; i++)
    if (!cardGoalMet(cardStickerGoal(c.sticker[i]), p)) c.sticker[i] = CARD_STK_NONE;
}

// --- the player's own card ----------------------------------------------------

#define CARD_MINE_MAGIC 0x43435054u   // "TPCC"
#define CARD_MINE_VERSION 1
#define CARD_BOOK_MAGIC 0x42435054u   // "TPCB"
#define CARD_BOOK_VERSION 1
// Large enough for a later build's bigger record (ckptRead() copies nothing
// into a buffer smaller than the blob).
#define CARD_MINE_CAP 256
#define CARD_BOOK_HDR 8               // u8 cards, u8 card size, u16 ots, u8 ot size, 3 reserved
#define CARD_BOOK_CAP 8192
static_assert(CKPT_HDR + CARD_BOOK_HDR + CARD_BOOK_CARDS * CARD_WIRE_LEN +
              CARD_BOOK_OT * CARD_OT_ENTRY + CKPT_CRC <= CARD_BOOK_CAP, "the book fits its buffer");

static Preferences gCardPrefs;
static bool gCardOpen = false;
static TrainerCard gMine;
static uint32_t gMineGen = 0;

static bool cardOpen() {
  if (!forkFeatures()) return false;
  if (!gCardOpen) gCardOpen = gCardPrefs.begin("tamapoke", false);
  if (!gCardOpen) Serial.println("save: NVS would not open for the trainer card");
  return gCardOpen;
}

void forkCardBegin(uint8_t avatar) {
  gMine = TrainerCard();
  cardDefaultLook(gMine, avatar % TRAINER_BODIES);
  gMineGen = 0;
  if (!cardOpen()) return;
  uint8_t buf[CARD_MINE_CAP];
  const uint16_t n = ckptReadNewest(gCardPrefs, "tcdA", "tcdB", CARD_MINE_MAGIC, buf, sizeof(buf));
  TrainerCard c;
  if (n > CKPT_HDR + CKPT_CRC && cardDecode(buf + CKPT_HDR, n - CKPT_HDR - CKPT_CRC, c)) {
    gMine = c;
    gMineGen = ckptRd32(buf + 8);
  }
}

TrainerCard &forkCardEdit() { return gMine; }

bool forkCardSave() {
  if (!cardOpen()) return false;
  cardSanitize(gMine);
  uint8_t buf[CKPT_HDR + CARD_WIRE_LEN + CKPT_CRC];
  TrainerCard c = gMine;
  c.tid = 0;            // rule 4: the derived parts are never stored
  c.name[0] = 0;
  c.dexCount = 0;
  c.badges = 0;
  c.frame = 0;
  c.lead = 0;
  c.leadShiny = false;
  cardEncode(c, buf + CKPT_HDR);
  const uint32_t next = gMineGen + 1;
  const uint16_t n = ckptSeal(buf, CKPT_HDR + CARD_WIRE_LEN, CARD_MINE_MAGIC, CARD_MINE_VERSION, next);
  const char *key = ckptSlot(next, "tcdA", "tcdB");
  if (gCardPrefs.putBytes(key, buf, n) != n) {
    Serial.printf("save: the trainer card (%s) did not write\n", key);
    return false;
  }
  gMineGen = next;
  return true;
}

CardProgress forkCardProgress(const Pet &p) {
  CardProgress g;
  g.dex = p.dexCountIn(DEXV_COMPLETE, false, 1, DEX_COUNT);
  g.shinies = p.dexCountIn(DEXV_COMPLETE, true, 1, DEX_COUNT);
  for (uint8_t r = 0; r < GYM_REGIONS; r++) {
    uint8_t got = 0;
    for (uint8_t i = 0; i < TRAINER_GYMS; i++) {
      if (p.hasBadge(r, i, false)) got++;
      if (p.hasBadge(r, i, true)) g.hardBadge = true;
    }
    g.badges += got;
    if (got == TRAINER_GYMS) g.regionsCleared++;
  }
  g.medals = p.totalMedals;
  g.bestStreak = p.bestStreak > p.streak ? p.bestStreak : p.streak;
  g.denDeepest = gDenMeta.deepest;
  g.traders = forkCardTraders();
  return g;
}

TrainerCard forkCardMine(const Pet &p) {
  TrainerCard c = gMine;
  const CardProgress g = forkCardProgress(p);
  c.tid = forkRaidPlayer();
  snprintf(c.name, sizeof(c.name), "%s", p.trainerName);
  c.dexCount = g.dex;
  c.badges = g.badges > 255 ? 255 : (uint8_t)g.badges;
  c.frame = forkFrameShown(p.registeredCount());
  c.lead = p.isEgg() ? 0 : p.speciesId;
  c.leadShiny = c.lead && p.shiny;
  // a star only for a species actually registered shiny
  for (uint8_t i = 0; i < CARD_FAVS; i++)
    if (!c.fav[i] || !p.isShinyRegistered(c.fav[i])) c.favShiny &= (uint8_t)~(1u << i);
  // a favourite must be registered at all
  for (uint8_t i = 0; i < CARD_FAVS; i++)
    if (c.fav[i] && !p.isRegistered(c.fav[i])) c.fav[i] = 0;
  cardApplyUnlocks(c, g);
  cardSanitize(c);
  return c;
}

bool forkCardToggleSticker(uint8_t s, const CardProgress &p) {
  if (s == CARD_STK_NONE || s >= CARD_STK_COUNT) return false;
  for (uint8_t i = 0; i < CARD_STICKERS; i++)
    if (gMine.sticker[i] == s) { gMine.sticker[i] = CARD_STK_NONE; return true; }
  if (!cardGoalMet(cardStickerGoal(s), p)) return false;
  for (uint8_t i = 0; i < CARD_STICKERS; i++)
    if (gMine.sticker[i] == CARD_STK_NONE) { gMine.sticker[i] = s; return true; }
  return false;
}

void forkCardMoveSticker(uint8_t i) {
  if (i >= CARD_STICKERS) return;
  uint8_t used = 0;
  for (uint8_t k = 0; k < CARD_STICKERS; k++)
    if (k != i) used |= (uint8_t)(1u << gMine.spot[k]);
  for (uint8_t step = 1; step <= CARD_SPOTS; step++) {
    const uint8_t s = (uint8_t)((gMine.spot[i] + step) % CARD_SPOTS);
    if (!((used >> s) & 1)) { gMine.spot[i] = s; return; }
  }
}

// --- the card book -------------------------------------------------------------

static TrainerCard gBook[CARD_BOOK_CARDS];
static uint8_t gBookN = 0;
static CardOt gOt[CARD_BOOK_OT];
static uint8_t gOtN = 0;
static uint32_t gBookGen = 0;

int16_t cardFamilyRoot(int16_t dex) {
  if (dex < 1 || dex > DEX_COUNT) return 0;
  int16_t pre[4];
  const uint8_t n = preEvolutions(dex, pre, 4);
  return n ? pre[n - 1] : dex;
}

void forkCardBookClear() {
  for (auto &c : gBook) c = TrainerCard();
  for (auto &o : gOt) o = CardOt();
  gBookN = 0;
  gOtN = 0;
}
uint8_t forkCardBookCards() { return gBookN; }
uint8_t forkCardBookOts() { return gOtN; }

uint16_t forkCardBookEncode(uint8_t *buf, size_t cap, uint32_t generation) {
  const size_t bodyEnd = CKPT_HDR + CARD_BOOK_HDR + (size_t)gBookN * CARD_WIRE_LEN +
                         (size_t)gOtN * CARD_OT_ENTRY;
  if (cap < bodyEnd + CKPT_CRC) return 0;
  memset(buf, 0, bodyEnd + CKPT_CRC);
  uint8_t *b = buf + CKPT_HDR;
  b[0] = gBookN;
  b[1] = CARD_WIRE_LEN;
  ckptWr16(b + 2, gOtN);
  b[4] = CARD_OT_ENTRY;
  uint8_t *e = b + CARD_BOOK_HDR;
  for (uint8_t i = 0; i < gBookN; i++, e += CARD_WIRE_LEN) cardEncode(gBook[i], e);
  for (uint8_t i = 0; i < gOtN; i++, e += CARD_OT_ENTRY) {
    ckptWr32(e, gOt[i].key);
    ckptWr16(e + 4, (uint16_t)gOt[i].root);
    e[6] = gOt[i].card;
    e[7] = gOt[i].flags;
    ckptWr32(e + 8, gOt[i].day);
  }
  return ckptSeal(buf, bodyEnd, CARD_BOOK_MAGIC, CARD_BOOK_VERSION, generation);
}

bool forkCardBookDecode(const uint8_t *buf, uint16_t n) {
  forkCardBookClear();
  if (n < CKPT_HDR + CARD_BOOK_HDR + CKPT_CRC) return false;
  const uint8_t *b = buf + CKPT_HDR;
  const size_t body = n - CKPT_HDR - CKPT_CRC;
  const uint8_t cards = b[0], cardSize = b[1], otSize = b[4];
  const uint16_t ots = ckptRd16(b + 2);
  // The prefix rule per entry, as the kept forms read theirs.
  if (cardSize < CW_KNOWN || otSize < CARD_OT_ENTRY) return false;
  if (CARD_BOOK_HDR + (size_t)cards * cardSize + (size_t)ots * otSize > body) return false;
  const uint8_t *e = b + CARD_BOOK_HDR;
  // A later build may hold more cards than this one: keep the first this many
  // and drop any entry naming one past them.
  const uint8_t keepCards = cards > CARD_BOOK_CARDS ? CARD_BOOK_CARDS : cards;
  for (uint8_t i = 0; i < cards; i++, e += cardSize) {
    if (i >= keepCards) continue;
    cardDecode(e, cardSize, gBook[i]);
  }
  gBookN = keepCards;
  const uint16_t skip = ots > CARD_BOOK_OT ? ots - CARD_BOOK_OT : 0;   // keep the newest
  for (uint16_t i = 0; i < ots; i++, e += otSize) {
    if (i < skip) continue;
    CardOt o;
    o.key = ckptRd32(e);
    o.root = (int16_t)ckptRd16(e + 4);
    o.card = e[6];
    o.flags = e[7];
    o.day = ckptRd32(e + 8);
    if (!o.key || o.root < 1 || o.root > DEX_COUNT || o.card >= gBookN) continue;
    gOt[gOtN++] = o;
  }
  return true;
}

static bool bookOpen = false;

void forkCardBookBegin() {
  forkCardBookClear();
  gBookGen = 0;
  bookOpen = false;
  if (!cardOpen()) return;
  bookOpen = true;
  static uint8_t buf[CARD_BOOK_CAP];
  const uint16_t n = ckptReadNewest(gCardPrefs, "tcbA", "tcbB", CARD_BOOK_MAGIC, buf, sizeof(buf));
  if (n && forkCardBookDecode(buf, n)) gBookGen = ckptRd32(buf + 8);
  else forkCardBookClear();
}

static bool bookSave() {
  if (!bookOpen || !forkFeatures()) return false;
  static uint8_t buf[CARD_BOOK_CAP];
  const uint32_t next = gBookGen + 1;
  const uint16_t n = forkCardBookEncode(buf, sizeof(buf), next);
  if (!n) return false;
  const char *key = ckptSlot(next, "tcbA", "tcbB");
  if (gCardPrefs.putBytes(key, buf, n) != n) {
    Serial.printf("save: the card book (%s) did not write\n", key);
    return false;
  }
  gBookGen = next;
  return true;
}

static int16_t otFind(uint32_t key, int16_t root) {
  for (uint8_t i = 0; i < gOtN; i++)
    if (gOt[i].key == key && gOt[i].root == root) return i;
  return -1;
}

// Drops card `i`, renumbering the entries that point past it.
static void bookDropCard(uint8_t i) {
  for (uint8_t k = i; k + 1 < gBookN; k++) gBook[k] = gBook[k + 1];
  gBook[--gBookN] = TrainerCard();
  uint8_t w = 0;
  for (uint8_t k = 0; k < gOtN; k++) {
    if (gOt[k].card == i) continue;   // its card is gone (never happens: only unreferenced cards drop)
    if (gOt[k].card > i) gOt[k].card--;
    gOt[w++] = gOt[k];
  }
  for (uint8_t k = w; k < gOtN; k++) gOt[k] = CardOt();
  gOtN = w;
}

static void otDropOldest() {
  for (uint8_t k = 0; k + 1 < gOtN; k++) gOt[k] = gOt[k + 1];
  gOt[--gOtN] = CardOt();
}

static bool cardReferenced(uint8_t i) {
  for (uint8_t k = 0; k < gOtN; k++)
    if (gOt[k].card == i) return true;
  return false;
}

bool forkCardReceived(uint32_t key, int16_t dex, const TrainerCard &otIn, uint32_t day) {
  const int16_t root = cardFamilyRoot(dex);
  if (!key || !root || !otIn.valid()) return false;
  TrainerCard ot = otIn;
  cardSanitize(ot);
  // Snapshot of what is changing, so a failed write leaves the book as it was.
  static TrainerCard wasBook[CARD_BOOK_CARDS];
  static CardOt wasOt[CARD_BOOK_OT];
  memcpy(wasBook, gBook, sizeof(gBook));
  memcpy(wasOt, gOt, sizeof(gOt));
  const uint8_t wasBookN = gBookN, wasOtN = gOtN;

  // The card: that trainer's newest snapshot replaces the older one.
  int16_t ci = -1;
  for (uint8_t i = 0; i < gBookN; i++)
    if (gBook[i].tid == ot.tid) { ci = i; break; }
  if (ci < 0) {
    if (gBookN == CARD_BOOK_CARDS) {
      // full: an unreferenced card goes first; failing that the oldest entry
      // goes until one is unreferenced
      int16_t drop = -1;
      while (drop < 0) {
        for (uint8_t i = 0; i < gBookN; i++)
          if (!cardReferenced(i)) { drop = i; break; }
        if (drop < 0) otDropOldest();
      }
      bookDropCard((uint8_t)drop);
    }
    ci = gBookN++;
  }
  gBook[ci] = ot;

  // The entry: this creature's original trainer. Received again, it moves to
  // the end (the newest), so the oldest is what a full book forgets.
  const int16_t at = otFind(key, root);
  CardOt o;
  if (at >= 0) {
    o = gOt[at];
    for (uint8_t k = (uint8_t)at; k + 1 < gOtN; k++) gOt[k] = gOt[k + 1];
    gOt[--gOtN] = CardOt();
  }
  o.key = key;
  o.root = root;
  o.card = (uint8_t)ci;
  o.day = day;
  // Back with its original trainer: it keeps the history (fork_card.h).
  if (ot.tid == forkRaidPlayer()) o.flags |= CARD_OT_RETURNED;
  if (gOtN == CARD_BOOK_OT) otDropOldest();
  gOt[gOtN++] = o;

  if (!bookSave()) {
    memcpy(gBook, wasBook, sizeof(gBook));
    memcpy(gOt, wasOt, sizeof(gOt));
    gBookN = wasBookN;
    gOtN = wasOtN;
    return false;
  }
  return true;
}

bool forkCardOtOf(uint32_t key, int16_t dex, TrainerCard &out, uint8_t *flags, uint32_t *day) {
  const int16_t at = otFind(key, cardFamilyRoot(dex));
  if (at < 0) return false;
  out = gBook[gOt[at].card];
  if (flags) *flags = gOt[at].flags;
  if (day) *day = gOt[at].day;
  return true;
}

TrainerCard forkCardOutgoing(const Pet &p, uint32_t key, int16_t dex) {
  TrainerCard ot;
  uint8_t flags = 0;
  if (forkCardOtOf(key, dex, ot, &flags, nullptr) && ot.tid != forkRaidPlayer()) return ot;
  return forkCardMine(p);
}

uint8_t forkCardTraders() {
  const uint32_t me = forkRaidPlayer();
  uint8_t n = 0;
  for (uint8_t i = 0; i < gBookN; i++)
    if (gBook[i].tid && gBook[i].tid != me) n++;
  return n;
}
