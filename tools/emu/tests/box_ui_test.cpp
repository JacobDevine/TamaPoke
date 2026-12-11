// box_ui_test: the phone's box (fork_boxui.h) -- forty boxes of thirty, the
// per-box sort, moves, the search, names and wallpapers -- driven through the
// real sketch by TAPS on the rects the screens draw from, so the callers are
// tested and not only the rules (CLAUDE.md trap 1, "test the CALLER").
//
// Every collection change is checked against a fresh Party read back from the
// store, and the names against a fresh read of their record: what matters is
// what the next launch sees.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "save.h"
#include "fork.h"
#include "fork_i18n.h"
#include "i18n.h"
#include <cstdio>
#include <cstring>
#include <set>

uint32_t g_seed = 71;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void FakeESP::restart() { exit(0); }

void setup();
void render();
void onTap(int16_t x, int16_t y);
void onSwipe(int dir);
void uiBackKey();
uint8_t uiRimPages();
void uiKbKeyRect(int i, int *x, int *y, int *w, int *h);
// fork_boxui.h
bool forkBoxOn();
uint8_t forkBoxView();
int forkBoxCurrent();
uint16_t forkBoxSlot(uint8_t b, uint8_t v);
uint16_t forkBoxCount(uint8_t b);
uint16_t forkBoxHits();
bool forkBoxSelected(uint16_t *slot);
void forkBoxReset();
void forkBoxGo(uint8_t view, int box);
void forkBoxSetFilter(const char *q, uint32_t types, bool shiny, bool legend, uint8_t lo, uint8_t hi);
const char *forkBoxName(uint8_t b, char *buf, size_t n);
uint8_t forkBoxWall(uint8_t b);
void forkBoxMetaBegin();
bool forkBoxMetaDecode(const uint8_t *buf, uint16_t n);
uint16_t forkBoxMetaEncode(uint8_t *buf, size_t cap, uint32_t generation);
void uiFbCellRect(int v, int *x, int *y, int *w, int *h);
void uiFbStripBtn(int i, int *x, int *y, int *w, int *h);
void uiFbRowBtn(int i, int *x, int *y, int *w, int *h);
void uiFbArrowRect(int dir, int *x, int *y, int *w, int *h);
bool uiFbMoveRow(int b, int *x, int *y, int *w, int *h);
bool uiFbTileRect(int k, int *x, int *y, int *w, int *h);
void uiFbSwatchRect(int w, int *x, int *y, int *ww, int *h);
bool uiFbHitRow(int k, int *x, int *y, int *w, int *h);
void uiFbChipRect(int t, int *x, int *y, int *w, int *h);
extern Pet pet;
extern Party party;
extern bool partyOpen, boxOpen, kbOpen;
extern uint16_t boxDetail;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound;

enum { V_BOX = 0, V_LIST, V_MOVE, V_EDIT, V_FIND };

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}
static const int H = 1010;
static void tapMid(int x, int y, int w, int h) { onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2)); }
static void tapCell(int v) { int x, y, w, h; uiFbCellRect(v, &x, &y, &w, &h); tapMid(x, y, w, h); }
static void tapStrip(int i) { int x, y, w, h; uiFbStripBtn(i, &x, &y, &w, &h); tapMid(x, y, w, h); }
static void tapRow(int i) { int x, y, w, h; uiFbRowBtn(i, &x, &y, &w, &h); tapMid(x, y, w, h); }
static bool flushes() { gfx->frameReady = false; render(); return gfx->frameReady; }
static PartyMon mon(int16_t dex, uint16_t lv, bool shiny = false, const char *nick = "") {
  PartyMon m;
  m.dex = dex; m.level = lv; m.shiny = shiny;
  m.ivAtk = m.ivDef = m.ivSpe = m.ivHp = 20;
  snprintf(m.nick, sizeof(m.nick), "%s", nick);
  return m;
}
static void openBox(int b) {
  partyOpen = boxOpen = true;
  boxDetail = 0;
  forkBoxReset();
  forkBoxGo(V_BOX, b);
}

int main() {
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = 0;
  forkSetFeatures(true);
  setup();
  if (pet.awaitingStarter()) pet.chooseStarter(0);

  // a box 3 (slots 60..89) with four creatures, and a nearly full box 5
  for (uint16_t i = 0; i < BOX_SLOTS; i++) party.box[i] = PartyMon();
  party.box[61] = mon(6, 40, false, "BLAZE");   // CHARIZARD
  party.box[64] = mon(25, 12);                   // PIKACHU
  party.box[70] = mon(150, 70);                  // MEWTWO, legendary
  party.box[88] = mon(7, 55, true);              // SQUIRTLE, shiny
  for (uint16_t i = 120; i < 150; i++) party.box[i] = mon(16, 5);   // box 5: full
  party.box[149] = PartyMon();                                      // ...but one slot
  party.replaceAt(0, mon(4, 20));                // CHARMANDER in the party
  ck(party.boxSave(), "the fixture is saved");
  openBox(2);
  ck(forkBoxOn() && forkBoxView() == V_BOX && forkBoxCurrent() == 2, "the phone's box is up, on BOX 3");
  ck(flushes(), "it flushes");
  ck(forkBoxCount(2) == 4 && forkBoxCount(4) == 29, "the counts are each box's own thirty slots");

  // ---- the sort: a permutation of the box's own thirty slots -----------------------
  for (int mode = 0; mode < 3; mode++) {
    std::set<uint16_t> seen;
    bool inside = true;
    for (uint8_t v = 0; v < 30; v++) {
      const uint16_t s = forkBoxSlot(2, v);
      seen.insert(s);
      if (s < 60 || s >= 90) inside = false;
    }
    char what[96];
    snprintf(what, sizeof(what), "sort %d shows each of box 3's slots exactly once, and only those", mode);
    ck(seen.size() == 30 && inside, what);
    if (mode == 1) ck(party.box[forkBoxSlot(2, 0)].dex == 6, "by dex, CHARIZARD (6) leads");
    if (mode == 2) ck(party.box[forkBoxSlot(2, 0)].dex == 150, "by level, MEWTWO (70) leads");
    if (mode == 1 || mode == 2) ck(party.box[forkBoxSlot(2, 4)].empty(), "and the empties come last");
    tapRow(1);   // SORT, the caller
  }
  ck(forkBoxSlot(2, 1) == 61, "three taps on SORT come back to slot order");

  // ---- select, then an empty slot: the creature moves there --------------------------
  tapCell(1);
  uint16_t sel = 0;
  ck(forkBoxSelected(&sel) && sel == 61, "tapping BLAZE selects it");
  ck(boxDetail == 0, "and opens nothing yet");
  tapCell(0);
  ck(party.box[60].dex == 6 && party.box[61].empty(), "tapping an empty slot moves it there");
  ck(forkBoxSelected(&sel) && sel == 60, "and the selection follows it");
  { Party re; re.begin(); ck(re.box[60].dex == 6 && re.box[61].empty(), "the move is saved"); }
  tapCell(0);
  ck(boxDetail == 61, "tapping it again opens its sheet");
  boxDetail = 0;

  // ---- MOVE: to another box's first free slot ------------------------------------------
  tapStrip(0);
  ck(forkBoxView() == V_MOVE, "MOVE lists the boxes");
  ck(flushes(), "and flushes");
  { int x, y, w, h;
    ck(uiFbMoveRow(2, &x, &y, &w, &h), "BOX 3 is on the first page");
    tapMid(x, y, w, h); }
  ck(forkBoxView() == V_MOVE && party.box[60].dex == 6, "its own box refuses, and nothing moves");
  { int x, y, w, h; uiFbMoveRow(4, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(party.box[149].dex == 6 && party.box[60].empty(), "BOX 5 takes it in its one free slot");
  ck(forkBoxView() == V_BOX && !forkBoxSelected(nullptr), "back on BOX 3, nothing selected");
  { Party re; re.begin(); ck(re.box[149].dex == 6 && re.box[60].empty(), "and that is saved"); }
  // BOX 5 is full now: PIKACHU, from BOX 3, cannot go in
  ck(forkBoxCount(4) == 30, "BOX 5 is full");
  { int v = 0; while (forkBoxSlot(2, v) != 64) v++; tapCell(v); }
  tapStrip(0);
  { int x, y, w, h; uiFbMoveRow(4, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(party.box[64].dex == 25 && forkBoxCount(4) == 30 && forkBoxView() == V_MOVE,
     "a full box refuses, and PIKACHU stays where it was");
  uiBackKey();
  ck(forkBoxView() == V_BOX, "back from the list to the box");

  // ---- arrows and swipes ---------------------------------------------------------------
  { int x, y, w, h; uiFbArrowRect(1, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(forkBoxCurrent() == 3, "the arrow steps to the next box");
  onSwipe(1);
  ck(forkBoxCurrent() == 2 && boxOpen, "a swipe right goes back one and keeps the box open");
  forkBoxGo(V_BOX, 0);
  { int x, y, w, h; uiFbArrowRect(-1, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(forkBoxCurrent() == 39, "and before BOX 1 is BOX 40");

  // ---- the list ---------------------------------------------------------------------------
  forkBoxGo(V_BOX, 2);
  tapRow(0);
  ck(forkBoxView() == V_LIST && uiRimPages() >= 2, "BOXES opens the list, more than one page of it");
  ck(flushes(), "it flushes");
  { int x, y, w, h;
    ck(uiFbTileRect(4, &x, &y, &w, &h), "BOX 5's tile is on the first page");
    tapMid(x, y, w, h); }
  ck(forkBoxView() == V_BOX && forkBoxCurrent() == 4, "tapping it opens BOX 5");

  // ---- name and wallpaper, through the keyboard ---------------------------------------------
  forkBoxGo(V_EDIT, 2);
  ck(flushes(), "the edit screen flushes");
  { int x, y, w, h; uiFbSwatchRect(5, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(forkBoxWall(2) == 5, "tapping NIGHT sets the wallpaper");
  forkBoxGo(V_EDIT, 2);
  {   // the NAME field: under the preview band
    int x, y, w, h; uiFbSwatchRect(0, &x, &y, &w, &h);
    onTap(233, (int16_t)(y - 26 - 18 - 5 - 40));
  }
  ck(kbOpen, "tapping the name opens the keyboard");
  ck(flushes(), "which draws over the box");
  const char *word = "FIRE";
  for (const char *c = word; *c; c++) { int x, y, w, h; uiKbKeyRect(*c - 'A', &x, &y, &w, &h); tapMid(x, y, w, h); }
  { int x, y, w, h; uiKbKeyRect(29, &x, &y, &w, &h); tapMid(x, y, w, h); }   // OK
  char nm[24];
  ck(!kbOpen && !strcmp(forkBoxName(2, nm, sizeof(nm)), "FIRE"), "OK names the box FIRE");
  ck(boxOpen && forkBoxView() == V_EDIT, "and stays on the edit screen");
  forkBoxMetaBegin();   // what the next launch reads
  ck(!strcmp(forkBoxName(2, nm, sizeof(nm)), "FIRE") && forkBoxWall(2) == 5, "both are read back from the store");
  ck(!strcmp(forkBoxName(3, nm, sizeof(nm)), "BOX 4") && forkBoxWall(3) == 3, "an untouched box keeps its defaults");
  {
    bool a = false, b = false;
    for (uint16_t i = 0; i < SAVE_FIELD_COUNT; i++) {
      if (!strcmp(SAVE_FIELDS[i].key, "bxmA")) a = true;
      if (!strcmp(SAVE_FIELDS[i].key, "bxmB")) b = true;
    }
    ck(a && b, "both record slots are in SAVE_FIELDS, so a backup keeps them");
  }
  {   // nothing off the record is trusted: a character the font has not got
    uint8_t buf[700];
    const uint16_t n = forkBoxMetaEncode(buf, sizeof(buf), 1);
    ck(n > 0, "the record encodes");
    buf[12 + 4 + 2 * 13] = 'a';   // box 3's first letter, lower case
    ck(forkBoxMetaDecode(buf, n) && !strcmp(forkBoxName(2, nm, sizeof(nm)), "BOX 3"),
       "a name with a character the keyboard cannot type is dropped");
    buf[12 + 0] = 200;            // more boxes than the body holds
    ck(!forkBoxMetaDecode(buf, n), "a count past the body is refused");
    forkBoxMetaBegin();
  }

  // ---- the search ---------------------------------------------------------------------------
  forkBoxGo(V_BOX, 2);
  tapRow(0);
  { const FStrId dummy = FS_BX_SEARCH; (void)dummy; }
  forkBoxGo(V_FIND, 2);
  ck(flushes(), "the search flushes");
  forkBoxSetFilter("", 0, false, false, 1, 100);
  const uint16_t all = forkBoxHits();
  ck(all == 34, "with no filter every creature is a hit, the party's too");
  forkBoxSetFilter("CHAR", 0, false, false, 1, 100);
  ck(forkBoxHits() == 2, "CHAR: the party's CHARMANDER and BLAZE the CHARIZARD");
  forkBoxSetFilter("BLAZE", 0, false, false, 1, 100);
  ck(forkBoxHits() == 1, "a nickname matches");
  forkBoxSetFilter("", 0, true, false, 1, 100);
  ck(forkBoxHits() == 1, "SHINY: the one shiny");
  forkBoxSetFilter("", 0, false, true, 1, 100);
  ck(forkBoxHits() == 1, "LEGENDARY: MEWTWO");
  forkBoxSetFilter("", 0, false, false, 50, 100);
  ck(forkBoxHits() == 2, "Lv 50-100: MEWTWO and the SQUIRTLE");
  forkBoxSetFilter("", 0, false, false, 1, 100);
  { int x, y, w, h; uiFbChipRect(T_WATER, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(forkBoxHits() == 1, "tapping WATER leaves the SQUIRTLE");
  { int x, y, w, h; uiFbChipRect(T_PSYCHIC, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(forkBoxHits() == 2, "and PSYCHIC adds MEWTWO: types are either-or");
  { int x, y, w, h;
    ck(uiFbHitRow(0, &x, &y, &w, &h), "the first hit has a row");
    const uint16_t before = forkBoxHits();
    tapMid(x, y, w, h);
    ck(before == 2 && forkBoxView() == V_BOX && forkBoxCurrent() == 2, "tapping a hit opens its box");
    ck(forkBoxSelected(&sel) && (sel == 70 || sel == 88), "with it selected"); }

  // ---- back, one level at a time, then out --------------------------------------------------
  forkBoxGo(V_LIST, 2);
  uiBackKey();
  ck(forkBoxView() == V_BOX && boxOpen, "back from the list is the box");
  uiBackKey();
  ck(!boxOpen && partyOpen, "and back from the box is the party");

  // ---- the board never sees any of it ---------------------------------------------------------
  forkSetFeatures(false);
  ck(!forkBoxOn(), "without the fork's features the box is upstream's");
  forkSetFeatures(true);

  printf(bad ? "box_ui_test FAILED (%d)\n" : "box_ui_test PASS\n", bad);
  return bad ? 1 : 0;
}
