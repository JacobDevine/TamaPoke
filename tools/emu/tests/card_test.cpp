// ANDROID FORK: trainer cards (fork_card.h, fork_cardui.h).
//
// The card is a byte string that arrives from other phones, so the codec is
// driven with hostile bytes, not only with cards this build wrote. The save
// records are reloaded from the store, not compared against what was just put
// in memory. The studio is driven by taps at the rectangles its own layout
// reports, through the real sketch -- the CALLERS, which is where trap 1 lives.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "dex.h"
#include "fork.h"
#include "fork_card.h"
#include "fork_raidnet.h"
#include <string.h>

uint32_t g_seed = 0xCA2D;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }

void setup();
void loop();
void render();
extern Pet pet;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound;
extern bool playerOpen, kbOpen, studioOpen, tcardOpen;
extern char nameBuf[];
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
void uiTileGo(int t);
int uiTileNamed(const char *name);
void uiPlayerTallAvatar(int *x, int *y);
void uiKbKeyRect(int i, int *x, int *y, int *w, int *h);
void openKeyboardFor(uint8_t target);
void onSwipe(int dir);
void onSwipeV(int dir);
extern const char *const SCREEN_NAME[];
static bool onScreen(const char *n) { return !strcmp(SCREEN_NAME[uiCurrentScreen()], n); }
void uiStudioTabRect(int i, int *x, int *y, int *w, int *h);
void uiStudioBodyRect(int i, int *x, int *y, int *w, int *h);
void uiStudioPartRect(int i, int *x, int *y, int *w, int *h);
void uiStudioSwatchRect(int i, int *x, int *y, int *w, int *h);
void uiStudioStickerRect(int i, int *x, int *y, int *w, int *h);
void uiStudioMottoRect(int *x, int *y, int *w, int *h);
void uiStudioDoneRect(int *x, int *y, int *w, int *h);
void uiStudioAskButton(int i, int *x, int *y, int *w, int *h);
bool cardStudioAsking();
uint8_t uiStudioTab();
void openCardSheet(const TrainerCard &c, const char *caption, const char *foot);
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void step(int n) { for (int i = 0; i < n; i++) { emuAdvanceMs(20); loop(); } }
static void tap(int x, int y) {
  g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); step(3);
  g_touchDown = false; emuFireInterrupt(); step(3);
}
static void tapMid(int x, int y, int w, int h) { tap(x + w / 2, y + h / 2); }
static void fakeBackup() {}

static bool sameCard(const TrainerCard &a, const TrainerCard &b) {
  uint8_t x[CARD_WIRE_LEN], y[CARD_WIRE_LEN];
  cardEncode(a, x);
  cardEncode(b, y);
  return !memcmp(x, y, CARD_WIRE_LEN);
}

// Every rule cardSanitize() promises, checked from the outside.
static bool cardClean(const TrainerCard &c) {
  if (c.body >= TRAINER_BODIES) return false;
  for (uint8_t p = 0; p < TRAINER_PARTS; p++) if (c.col[p] >= cardPartColors(p)) return false;
  if (c.banner >= CARD_COLORS || c.base >= CARD_COLORS) return false;
  if (c.bannerStyle >= CARD_BANNER_STYLES || c.pattern >= CARD_PATTERNS) return false;
  if (c.frame >= FORK_FRAME_COUNT || c.title >= CARD_TITLES) return false;
  for (uint8_t i = 0; i < CARD_FAVS; i++) if (c.fav[i] < 0 || c.fav[i] > DEX_COUNT) return false;
  uint8_t used = 0;
  for (uint8_t i = 0; i < CARD_STICKERS; i++) {
    if (c.sticker[i] >= CARD_STK_COUNT || c.spot[i] >= CARD_SPOTS) return false;
    if ((used >> c.spot[i]) & 1) return false;
    used |= (uint8_t)(1u << c.spot[i]);
  }
  for (const char *s : { c.name, c.motto }) {
    const size_t cap = s == c.name ? sizeof(c.name) : sizeof(c.motto);
    if (strnlen(s, cap) >= cap) return false;
    for (size_t i = 0; s[i]; i++) if ((uint8_t)s[i] < 0x20 || (uint8_t)s[i] > 0x7E) return false;
  }
  return true;
}

static TrainerCard someone(uint32_t tid, const char *name) {
  TrainerCard c;
  c.tid = tid;
  snprintf(c.name, sizeof(c.name), "%s", name);
  cardDefaultLook(c, (uint8_t)(tid % TRAINER_BODIES));
  c.banner = (uint8_t)(tid % CARD_COLORS);
  snprintf(c.motto, sizeof(c.motto), "HELLO FROM %lu", (unsigned long)tid);
  return c;
}

int main() {
  // ---- the byte string --------------------------------------------------------
  {
    TrainerCard a = someone(123456, "MAYA");
    a.title = CARD_TITLE_SHINY; a.pattern = CARD_PAT_CHECKER; a.bannerStyle = CARD_BANNER_SPLIT;
    a.fav[0] = 6; a.fav[5] = 1025; a.favShiny = 0x21;
    a.sticker[1] = CARD_STK_CROWN; a.spot[1] = 7;
    a.dexCount = 600; a.badges = 40; a.frame = 3;
    uint8_t b[CARD_WIRE_LEN + 20];
    cardEncode(a, b);
    TrainerCard r;
    CHECK(cardDecode(b, CARD_WIRE_LEN, r) && sameCard(a, r), "a card survives its own byte string");
    memset(b + CARD_WIRE_LEN, 0xEE, 20);
    CHECK(cardDecode(b, sizeof(b), r) && sameCard(a, r), "a LONGER card (a later build's) reads by its prefix");
    CHECK(!cardDecode(b, 40, r) && !r.valid(), "a short one is not a card, and leaves a fresh card");
  }
  {
    // hostile bytes: whatever arrives, what comes out is drawable
    uint32_t s = 0x9E3779B9u;
    int dirty = 0, decoded = 0;
    for (int n = 0; n < 4000; n++) {
      uint8_t b[CARD_WIRE_LEN];
      for (uint8_t &v : b) { s = s * 1664525u + 1013904223u; v = (uint8_t)(s >> 24); }
      TrainerCard c;
      if (cardDecode(b, sizeof(b), c)) decoded++;
      if (!cardClean(c)) dirty++;
    }
    CHECK(decoded == 4000 && dirty == 0, "4000 random cards all decode clean (%d dirty)", dirty);
    // ...and the check above can fail: an unsanitised card is not clean
    TrainerCard bad;
    bad.body = 200; bad.motto[3] = (char)0xE9;
    CHECK(!cardClean(bad), "the cleanliness check catches a dirty card (it can fail)");
    // a motto with no NUL, full of control bytes
    uint8_t b[CARD_WIRE_LEN];
    TrainerCard c = someone(7, "X");
    cardEncode(c, b);
    memset(b + 50, 0x07, CARD_MOTTO_LEN);
    memset(b + 4, 0xFF, CARD_NAME_LEN);
    CHECK(cardDecode(b, sizeof(b), c) && cardClean(c) && strlen(c.motto) == CARD_MOTTO_LEN - 1,
          "an unterminated motto of control bytes comes out terminated, printable");
    // two stickers on one spot: both stay, on different spots
    c = someone(8, "Y");
    c.sticker[0] = CARD_STK_STAR; c.spot[0] = 3;
    c.sticker[1] = CARD_STK_HEART; c.spot[1] = 3;
    cardSanitize(c);
    CHECK(c.sticker[0] && c.sticker[1] && c.spot[0] != c.spot[1], "a sticker clash moves one, drops neither");
  }

  // ---- what has been earned ---------------------------------------------------------
  {
    CardProgress none, lots;
    lots.dex = 600; lots.shinies = 9; lots.badges = 20; lots.regionsCleared = 2; lots.hardBadge = true;
    lots.medals = 30; lots.bestStreak = 40; lots.denDeepest = 12; lots.traders = 6;
    int openNone = 0, openLots = 0;
    for (uint8_t t = 0; t < CARD_TITLES; t++) {
      openNone += cardGoalMet(cardTitleGoal(t), none);
      openLots += cardGoalMet(cardTitleGoal(t), lots);
    }
    CHECK(openNone == 1 && openLots == CARD_TITLES, "titles: only ROOKIE to start, all of them earned (%d, %d)",
          openNone, openLots);
    int stkNone = 0;
    for (uint8_t i = 1; i < CARD_STK_COUNT; i++) stkNone += cardGoalMet(cardStickerGoal(i), none);
    CHECK(stkNone == 3, "three stickers are open from the start (%d)", stkNone);
    TrainerCard c = someone(9, "Z");
    c.title = CARD_TITLE_DEN; c.pattern = CARD_PAT_DIAMOND;
    c.sticker[0] = CARD_STK_STAR; c.sticker[1] = CARD_STK_PICK;
    TrainerCard d = c;
    cardApplyUnlocks(d, none);
    CHECK(d.title == CARD_TITLE_ROOKIE && d.pattern == CARD_PAT_PLAIN && d.sticker[0] == CARD_STK_STAR &&
          d.sticker[1] == CARD_STK_NONE, "unearned title, pattern and sticker fall back; an open one stays");
    d = c;
    cardApplyUnlocks(d, lots);
    CHECK(sameCard(c, d), "with everything earned nothing changes");
    CardProgress edge;
    edge.dex = 99;
    CHECK(!cardGoalMet(cardPatternGoal(CARD_PAT_STRIPES), edge), "STRIPES at 99 registered: still locked");
    edge.dex = 100;
    CHECK(cardGoalMet(cardPatternGoal(CARD_PAT_STRIPES), edge), "...and open at 100");
  }
  CHECK(cardFamilyRoot(6) == 4 && cardFamilyRoot(4) == 4 && cardFamilyRoot(3) == 1 && cardFamilyRoot(1) == 1,
        "a family's first species: Charmander for Charizard, Bulbasaur for Venusaur");
  CHECK(cardFamilyRoot(136) == 133 && cardFamilyRoot(0) == 0 && cardFamilyRoot(DEX_COUNT + 1) == 0,
        "Eevee for Flareon (a branch), nothing for an out-of-range dex");

  // ---- the sketch, on a phone ---------------------------------------------------------
  gRegionArt = 0xFFFF;
  gHostSaveBackup = fakeBackup;
  gHostSaveRestore = fakeBackup;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  forkSetFeatures(true);
  setup();
  emuSetClockPaused(true);
  step(3);
  if (pet.awaitingStarter()) pet.chooseStarter(0);
  pet.renameTrainer("DYLAN");

  // ---- the player's card, saved and loaded ------------------------------------------
  {
    forkCardBegin(pet.avatar);
    TrainerCard &e = forkCardEdit();
    cardDefaultLook(e, 5);
    e.col[TP_HAIR] = 11; e.banner = 7; e.base = 4; e.pattern = CARD_PAT_DOTS;
    e.fav[0] = 25; e.fav[1] = 6; e.favShiny = 0x03;
    snprintf(e.motto, sizeof(e.motto), "GOTTA HATCH EM ALL");
    const TrainerCard saved = e;
    CHECK(forkCardSave(), "the card writes");
    e = TrainerCard();
    forkCardBegin(0);
    const TrainerCard &l = forkCardEdit();
    CHECK(l.body == 5 && l.col[TP_HAIR] == 11 && l.banner == 7 && l.base == 4 && l.pattern == CARD_PAT_DOTS &&
          l.fav[1] == 6 && !strcmp(l.motto, saved.motto),
          "...and reads back from the store, not from memory");
    CHECK(l.tid == 0 && !l.name[0], "the stored record holds no name or id: those are derived (rule 4)");
    // a second save, then the newer slot corrupted: the older copy still loads
    forkCardEdit().banner = 2;
    forkCardSave();
    Preferences p;
    p.begin("tamapoke", false);
    uint8_t blob[256];
    size_t na = p.getBytes("tcdA", blob, sizeof(blob));
    uint8_t bb[256];
    size_t nb = p.getBytes("tcdB", bb, sizeof(bb));
    CHECK(na && nb, "two slots in use after two saves");
    // flip a body byte in whichever slot holds banner 2
    TrainerCard ta, tb;
    cardDecode(blob + 12, na - 14, ta);
    cardDecode(bb + 12, nb - 14, tb);
    if (ta.banner == 2) { blob[30] ^= 0x5A; p.putBytes("tcdA", blob, na); }
    else { bb[30] ^= 0x5A; p.putBytes("tcdB", bb, nb); }
    forkCardBegin(0);
    CHECK(forkCardEdit().banner == 7, "a torn newer copy falls back to the older one (banner %u)",
          forkCardEdit().banner);
    forkCardEdit().banner = 7;
    forkCardSave();
  }

  // ---- what the card shows --------------------------------------------------------------
  {
    pet.dexReg[(25 - 1) >> 3] |= (uint8_t)(1u << ((25 - 1) & 7));
    pet.dexShinyReg[(25 - 1) >> 3] |= (uint8_t)(1u << ((25 - 1) & 7));
    // 6 (Charizard) is NOT registered here
    pet.dexReg[(6 - 1) >> 3] &= (uint8_t)~(1u << ((6 - 1) & 7));
    TrainerCard &e = forkCardEdit();
    e.title = CARD_TITLE_RESEARCHER;
    const TrainerCard m = forkCardMine(pet);
    CHECK(!strcmp(m.name, "DYLAN") && m.tid == forkRaidPlayer() && m.tid != 0, "name and id come from the save");
    CHECK(m.fav[0] == 25 && (m.favShiny & 1), "a favourite registered shiny shows its star");
    CHECK(m.fav[1] == 0, "a favourite never registered is not claimed");
    CHECK(m.title == CARD_TITLE_ROOKIE, "an unearned title shows as ROOKIE");
    pet.dexShinyReg[(25 - 1) >> 3] &= (uint8_t)~(1u << ((25 - 1) & 7));
    CHECK(!(forkCardMine(pet).favShiny & 1), "...and no star once it is not registered shiny");
    e.title = CARD_TITLE_ROOKIE;
  }

  // ---- the card book -------------------------------------------------------------------
  {
    forkCardBookClear();
    const uint32_t me = forkRaidPlayer();
    const TrainerCard maya = someone(1111, "MAYA");
    CHECK(forkCardReceived(0xABCDE, 4, maya, 20000), "a Charmander arrives from MAYA");
    TrainerCard ot;
    uint8_t fl = 0xFF;
    uint32_t day = 0;
    CHECK(forkCardOtOf(0xABCDE, 6, ot, &fl, &day) && ot.tid == 1111 && fl == 0 && day == 20000,
          "it evolves into Charizard and still has MAYA's card");
    CHECK(!forkCardOtOf(0xABCDE, 25, ot, nullptr, nullptr), "the same IVs on another family are not it");
    CHECK(!forkCardOtOf(0xABCDF, 6, ot, nullptr, nullptr), "another Charizard is not it");
    TrainerCard maya2 = maya;
    snprintf(maya2.motto, sizeof(maya2.motto), "NEW MOTTO");
    CHECK(forkCardReceived(0x11111, 25, maya2, 20001), "a second creature from MAYA");
    CHECK(forkCardBookCards() == 1 && forkCardBookOts() == 2, "one card per trainer, two creatures");
    forkCardOtOf(0xABCDE, 6, ot, nullptr, nullptr);
    CHECK(!strcmp(ot.motto, "NEW MOTTO"), "the trainer's newest snapshot is the one kept");
    CHECK(forkCardTraders() == 1, "one trainer traded with");

    // trading it on: its OT goes with it, not this player's card
    TrainerCard out = forkCardOutgoing(pet, 0xABCDE, 6);
    CHECK(out.tid == 1111, "a creature traded on carries its ORIGINAL trainer's card");
    out = forkCardOutgoing(pet, 0x22222, 7);
    CHECK(out.tid == me, "one with no original trainer carries this player's");

    // traded back to its first owner: it keeps its history, marked returned
    TrainerCard mine = forkCardMine(pet);
    CHECK(forkCardReceived(0x33333, 1, mine, 20002), "a creature comes home carrying this player's own card");
    CHECK(forkCardOtOf(0x33333, 2, ot, &fl, nullptr) && (fl & CARD_OT_RETURNED) && ot.tid == me,
          "it is marked TRADED AND RETURNED");
    CHECK(forkCardTraders() == 1, "this player is not counted as a trader");
    out = forkCardOutgoing(pet, 0x33333, 2);
    CHECK(out.tid == me, "sent out again it carries this player's card");

    // reloaded from the store
    forkCardBookBegin();
    CHECK(forkCardBookCards() == 2 && forkCardBookOts() == 3 && forkCardOtOf(0x11111, 26, ot, nullptr, nullptr) &&
          ot.tid == 1111, "the book reads back from the store");

    // full: 40 more trainers, a creature each
    for (uint32_t t = 0; t < 40; t++)
      forkCardReceived(0x50000 + t, 1, someone(5000 + t, "T"), 21000 + t);
    CHECK(forkCardBookCards() == CARD_BOOK_CARDS, "the book holds at most %u cards (%u)", CARD_BOOK_CARDS,
          forkCardBookCards());
    CHECK(forkCardOtOf(0x50000 + 39, 1, ot, nullptr, nullptr) && ot.tid == 5039, "the newest arrival is there");
    CHECK(!forkCardOtOf(0xABCDE, 6, ot, nullptr, nullptr), "the oldest arrival was forgotten to make room");
    bool allPoint = true;
    for (uint32_t t = 0; t < 40; t++)
      if (forkCardOtOf(0x50000 + t, 1, ot, nullptr, nullptr) && ot.tid != 5000 + t) allPoint = false;
    CHECK(allPoint, "every entry still names its own trainer's card after cards were dropped");
    for (int n = 0; n < 200; n++) forkCardReceived(0x90000 + n, 7, someone(5039, "T"), 22000);
    CHECK(forkCardBookOts() == CARD_BOOK_OT, "at most %u creatures (%u)", CARD_BOOK_OT, forkCardBookOts());
    forkCardBookBegin();
    CHECK(forkCardBookOts() == CARD_BOOK_OT && forkCardBookCards() <= CARD_BOOK_CARDS,
          "a full book reads back whole");
    forkCardBookClear();
  }

  // ---- the studio, by taps ------------------------------------------------------------
  {
    int x, y, w, h;
    uiTileGo(uiTileNamed("player"));
    step(4);
    CHECK(playerOpen && onScreen("player"), "the PLAYER tab is open");
    int ax, ay;
    uiPlayerTallAvatar(&ax, &ay);
    tap(ax, ay);
    CHECK(studioOpen && onScreen("studio"), "tapping the trainer opens the studio");
    gfx->frameReady = false;
    step(2);
    CHECK(gfx->frameReady, "the studio flushes a frame");

    uiStudioBodyRect(3, &x, &y, &w, &h);
    tapMid(x, y, w, h);
    CHECK(forkCardEdit().body == 3, "a body tile picks that body");
    uiStudioPartRect(TP_SKIN, &x, &y, &w, &h);
    tapMid(x, y, w, h);
    uiStudioSwatchRect(4, &x, &y, &w, &h);
    tapMid(x, y, w, h);
    CHECK(forkCardEdit().col[TP_SKIN] == 4, "SKIN, then a swatch, recolours the skin");
    uiStudioBodyRect(6, &x, &y, &w, &h);
    tapMid(x, y, w, h);
    CHECK(forkCardEdit().body == 6 && forkCardEdit().col[TP_SKIN] == 4, "a new body keeps the skin chosen");

    uiStudioTabRect(3, &x, &y, &w, &h);
    tapMid(x, y, w, h);
    for (int k = 0; k < CARD_STICKERS; k++) forkCardEdit().sticker[k] = 0;
    uiStudioStickerRect(CARD_STK_PICK - 1, &x, &y, &w, &h);   // locked: the Den
    tapMid(x, y, w, h);
    bool any = false;
    for (int k = 0; k < CARD_STICKERS; k++) any |= forkCardEdit().sticker[k] != 0;
    CHECK(!any, "a locked sticker does not go on");
    uiStudioStickerRect(CARD_STK_STAR - 1, &x, &y, &w, &h);
    tapMid(x, y, w, h);
    CHECK(forkCardEdit().sticker[0] == CARD_STK_STAR, "an open one does");
    tapMid(x, y, w, h);
    CHECK(forkCardEdit().sticker[0] == 0, "and a second tap takes it off");

    // the motto: 24 characters, with spaces
    uiStudioMottoRect(&x, &y, &w, &h);
    tapMid(x, y, w, h);
    CHECK(kbOpen && studioOpen && onScreen("keyboard"), "MOTTO opens the keyboard over the studio");
    int kx, ky, kw, kh;
    CHECK(!strcmp(nameBuf, "GOTTA HATCH EM ALL"), "it opens on the motto already written (\"%s\")", nameBuf);
    uiKbKeyRect(28, &kx, &ky, &kw, &kh);   // DEL, until it is empty
    for (int k = 0; k < 30; k++) tapMid(kx, ky, kw, kh);
    for (int k = 0; k < 30; k++) {   // B, the space key, then more than fits
      const int key = (k % 3 == 1) ? 27 : 1;
      uiKbKeyRect(key, &kx, &ky, &kw, &kh);
      tapMid(kx, ky, kw, kh);
    }
    CHECK(strlen(nameBuf) == 24 && nameBuf[1] == ' ', "the motto takes 24 characters, '-' typing a space (\"%s\")",
          nameBuf);
    uiKbKeyRect(29, &kx, &ky, &kw, &kh);   // OK
    tapMid(kx, ky, kw, kh);
    CHECK(!kbOpen && studioOpen && strlen(forkCardEdit().motto) <= 24 && forkCardEdit().motto[0] == 'B',
          "OK writes the motto and lands back in the studio (\"%s\")", forkCardEdit().motto);
    forkCardBegin(0);
    CHECK(forkCardEdit().motto[0] == 'B' && forkCardEdit().body == 6, "...saved, as is the body");

    uiStudioDoneRect(&x, &y, &w, &h);
    tapMid(x, y, w, h);
    CHECK(!studioOpen && playerOpen, "DONE goes back to the card");

    // a name is still 11, whatever the buffer can hold
    openKeyboardFor(0 /* KB_PET */);
    step(2);
    for (int k = 0; k < 20; k++) { uiKbKeyRect(2, &kx, &ky, &kw, &kh); tapMid(kx, ky, kw, kh); }
    CHECK(strlen(nameBuf) == 11, "a name still stops at 11 (%u)", (unsigned)strlen(nameBuf));
    uiKbKeyRect(27, &kx, &ky, &kw, &kh);
    for (int k = 0; k < 11; k++) { uiKbKeyRect(28, &kx, &ky, &kw, &kh); tapMid(kx, ky, kw, kh); }
    uiKbKeyRect(27, &kx, &ky, &kw, &kh);
    tapMid(kx, ky, kw, kh);
    CHECK(nameBuf[0] == '-', "and '-' types a hyphen in a name, not a space");
    kbOpen = false;

    // back closes the studio too
    uiTileGo(uiTileNamed("player"));
    step(4);
    uiPlayerTallAvatar(&ax, &ay);
    tap(ax, ay);
    CHECK(studioOpen, "reopened");
    onSwipeV(1);
    step(2);
    CHECK(!studioOpen && playerOpen, "a back swipe closes it, onto the card");

    // Leaving with a title the save has not earned asks, by DONE and by Back alike.
    const uint8_t keepTitle = forkCardEdit().title;
    CHECK(cardGoalMet(cardTitleGoal(keepTitle), forkCardProgress(pet)), "the title so far is earned");
    tap(ax, ay);
    CHECK(studioOpen, "reopened for the title");
    forkCardEdit().title = CARD_TITLE_DEVOTED;
    CHECK(!cardGoalMet(cardTitleGoal(CARD_TITLE_DEVOTED), forkCardProgress(pet)), "DEVOTED is not earned here");
    uiStudioDoneRect(&x, &y, &w, &h);
    tapMid(x, y, w, h);
    step(1);
    CHECK(studioOpen && cardStudioAsking(), "DONE with an unearned title asks instead of closing");
    if (const char *dir = getenv("TAMA_CARD_SHOTS")) {   // to look at
      render();
      char path[512];
      snprintf(path, sizeof(path), "%s/studio_title_ask.ppm", dir);
      if (FILE *f = fopen(path, "wb")) {
        fprintf(f, "P6\n466 %d\n255\n", (int)gPanelH);
        const uint16_t *b = gfx->getFramebuffer();
        for (int i = 0; i < 466 * gPanelH; i++) {
          const uint16_t c = b[i];
          const uint8_t px[3] = { (uint8_t)((c >> 11) << 3), (uint8_t)(((c >> 5) & 63) << 2), (uint8_t)((c & 31) << 3) };
          fwrite(px, 1, 3, f);
        }
        fclose(f);
      }
    }
    tapMid(x, y, w, h);
    CHECK(studioOpen && cardStudioAsking(), "...and DONE under the question does nothing");
    onSwipeV(1);
    step(1);
    CHECK(studioOpen && !cardStudioAsking(), "Back puts the question away and stays");
    onSwipeV(1);
    step(1);
    CHECK(studioOpen && cardStudioAsking(), "Back asks as well");
    uiStudioAskButton(0, &x, &y, &w, &h);
    tapMid(x, y, w, h);
    CHECK(studioOpen && !cardStudioAsking() && uiStudioTab() == 3, "CHANGE IT goes to the title's tab");
    CHECK(forkCardEdit().title == CARD_TITLE_DEVOTED, "...without changing it");
    uiStudioDoneRect(&x, &y, &w, &h);
    tapMid(x, y, w, h);
    uiStudioAskButton(1, &x, &y, &w, &h);
    tapMid(x, y, w, h);
    CHECK(!studioOpen && playerOpen && forkCardEdit().title == CARD_TITLE_DEVOTED,
          "KEEP IT leaves, keeping the stored title");
    CHECK(forkCardMine(pet).title == CARD_TITLE_ROOKIE, "...which the card shows as ROOKIE");
    forkCardEdit().title = keepTitle;
    forkCardSave();
  }

  // ---- the sheet ---------------------------------------------------------------------
  {
    openCardSheet(someone(77, "KOFI"), "THEIR CARD", "");
    step(2);
    CHECK(tcardOpen && onScreen("tcard"), "a card sheet opens over everything");
    tap(233, 500);
    CHECK(!tcardOpen, "and a tap anywhere closes it");
    TrainerCard none;
    openCardSheet(none, "X", "");
    CHECK(!tcardOpen, "a card that is not a card does not open");
  }

  printf("%s\n", fails ? "FAILURES" : "ALL PASS");
  return fails ? 1 : 0;
}
