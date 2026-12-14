// ANDROID FORK: the phone's BOX -- forty boxes of thirty, searchable, each with
// a name and a wallpaper -- and the trade room's creature picker, which is the
// same screen in a "pick one" mode.
//
// Included by TamaPoke.ino at its very end, so it is part of the sketch and
// sees every helper and static it draws with. A separate file only so
// upstream's sketch and the fork's box merge apart: the
// board's ring of six and the square layout's grid are untouched, and every
// hook in the sketch asks forkBoxOn() first, false on the board.
//
// Three rules hold it together:
//
//  - BOXES ARE A VIEW, NOT DATA. Box b is party.box[b*30 .. b*30+29]; nothing
//    about the 1,200 slots changed, so no save migrates, and a board page (six
//    slots) is still a board page: box b is board pages 5b..5b+4. Only a move
//    -- a slot swap the player asked for -- rewrites the collection, through
//    the same checkpointed boxSave() every box operation uses.
//  - THE SORT IS A PERMUTATION OF ONE BOX'S THIRTY REAL SLOTS (fbSlot()), never
//    of the array, for the reason boxSlotFor() gives: a sort must not rewrite a
//    CRC'd record, and a pending action names a REAL slot.
//  - NAMES AND WALLPAPERS ARE THEIR OWN RECORD, `bxmA` / `bxmB`, beside the
//    kept forms' `frmA` / `frmB` and for the same reasons (fork_adv.h): append-
//    only dimensions in the body, and nothing that indexes a creature.
//
// Every tappable thing is placed by one layout function per view, which the
// drawing, the tap handler and box_ui_test all read.

#include "ckpt.h"

#define FB_BOXES 40
#define FB_PER (BOX_SLOTS / FB_BOXES)   // 30
#define FB_COLS 6
#define FB_ROWS (FB_PER / FB_COLS)      // 5
#define FB_NAME_LEN 12                  // with the NUL: what the keyboard writes
#define FB_WALLS 8
static_assert(BOX_SLOTS % FB_BOXES == 0, "the boxes tile the box");
static_assert(FB_PER % BOX_PER_PAGE == 0, "a box is whole board pages");
static_assert(FB_PER % FB_COLS == 0, "a box is whole rows");
static_assert(FB_NAME_LEN == KB_NAME_MAX + 1, "a box name is what the keyboard types");

// --- names and wallpapers: the record ----------------------------------------
#define FB_META_MAGIC   0x58425054u   // "TPBX"
#define FB_META_VERSION 1
#define FB_META_HDR     4             // u8 count, u8 name bytes, u8 entry size, u8 reserved
#define FB_META_ENTRY   (FB_NAME_LEN + 1)
#define FB_META_CAP     (CKPT_HDR + FB_META_HDR + FB_BOXES * FB_META_ENTRY + CKPT_CRC + 16)

struct FbMeta {
  char name[FB_NAME_LEN] = "";   // "" = the default, "BOX n"
  uint8_t wall = 0;              // 0 = the default for its number, else wallpaper + 1
};
static FbMeta gFbMeta[FB_BOXES];
static Preferences gFbPrefs;
static bool gFbPrefsOpen = false;
static uint32_t gFbGen = 0;

static void fbMetaClear() { for (FbMeta &m : gFbMeta) m = FbMeta(); }

uint16_t forkBoxMetaEncode(uint8_t *buf, size_t cap, uint32_t generation) {
  const size_t bodyEnd = CKPT_HDR + FB_META_HDR + (size_t)FB_BOXES * FB_META_ENTRY;
  if (cap < bodyEnd + CKPT_CRC) return 0;
  memset(buf, 0, bodyEnd + CKPT_CRC);
  uint8_t *b = buf + CKPT_HDR;
  b[0] = FB_BOXES;
  b[1] = FB_NAME_LEN;
  b[2] = FB_META_ENTRY;
  uint8_t *e = b + FB_META_HDR;
  for (uint8_t i = 0; i < FB_BOXES; i++, e += FB_META_ENTRY) {
    memcpy(e, gFbMeta[i].name, FB_NAME_LEN);
    e[FB_NAME_LEN - 1] = 0;
    e[FB_NAME_LEN] = gFbMeta[i].wall;
  }
  return ckptSeal(buf, bodyEnd, FB_META_MAGIC, FB_META_VERSION, generation);
}

// The prefix rule, as forkKeptDecode(): a later build may hold more boxes,
// longer names or bigger entries, and this one reads what it knows of each.
bool forkBoxMetaDecode(const uint8_t *buf, uint16_t n) {
  fbMetaClear();
  if (n < CKPT_HDR + FB_META_HDR + CKPT_CRC) return false;
  const uint8_t *b = buf + CKPT_HDR;
  const size_t body = n - CKPT_HDR - CKPT_CRC;
  const uint8_t count = b[0], nameLen = b[1], size = b[2];
  if (!nameLen || size < nameLen + 1 || FB_META_HDR + (size_t)count * size > body) return false;
  for (uint8_t i = 0; i < count && i < FB_BOXES; i++) {
    const uint8_t *e = b + FB_META_HDR + (size_t)i * size;
    const uint8_t k = nameLen < FB_NAME_LEN ? nameLen : FB_NAME_LEN;
    // Only what the keyboard could have typed: the font has nothing else, and
    // nothing off a record is trusted (as link.cpp does).
    uint8_t j = 0;
    for (; j < k - 1 && e[j]; j++) {
      const char c = (char)e[j];
      if (!((c >= 'A' && c <= 'Z') || c == '.' || c == '-')) break;
      gFbMeta[i].name[j] = c;
    }
    gFbMeta[i].name[j] = 0;
    gFbMeta[i].wall = e[nameLen] <= FB_WALLS ? e[nameLen] : 0;
  }
  return true;
}

void forkBoxMetaBegin() {
  fbMetaClear();
  gFbGen = 0;
  if (!forkFeatures()) return;
  if (!gFbPrefsOpen) gFbPrefsOpen = gFbPrefs.begin("tamapoke", false);
  if (!gFbPrefsOpen) {
    Serial.println("save: NVS would not open for the box names record");
    return;
  }
  static uint8_t buf[FB_META_CAP];
  const uint16_t n = ckptReadNewest(gFbPrefs, "bxmA", "bxmB", FB_META_MAGIC, buf, sizeof(buf));
  if (n && forkBoxMetaDecode(buf, n)) gFbGen = ckptRd32(buf + 8);
  else fbMetaClear();
}

static bool fbMetaSave() {
  if (!forkFeatures() || !gFbPrefsOpen) return false;
  static uint8_t buf[FB_META_CAP];
  const uint32_t next = gFbGen + 1;
  const uint16_t n = forkBoxMetaEncode(buf, sizeof(buf), next);
  if (!n) return false;
  const char *key = ckptSlot(next, "bxmA", "bxmB");   // never the one loaded from
  if (gFbPrefs.putBytes(key, buf, n) != n) {
    Serial.printf("save: the box names record (%s) did not write\n", key);
    return false;
  }
  gFbGen = next;
  return true;
}

uint8_t forkBoxWall(uint8_t b) {
  if (b >= FB_BOXES) return 0;
  return gFbMeta[b].wall ? gFbMeta[b].wall - 1 : b % FB_WALLS;
}
const char *forkBoxName(uint8_t b, char *buf, size_t n) {
  if (b < FB_BOXES && gFbMeta[b].name[0]) snprintf(buf, n, "%s", gFbMeta[b].name);
  else snprintf(buf, n, "%s %u", T(S_BOX_BTN), (unsigned)b + 1);
  return buf;
}
// Both setters keep RAM as it was when the write fails, so the screen never
// shows a name the next launch would not.
bool forkBoxSetName(uint8_t b, const char *name) {
  if (b >= FB_BOXES) return false;
  const FbMeta was = gFbMeta[b];
  memset(gFbMeta[b].name, 0, FB_NAME_LEN);
  for (uint8_t j = 0; j < FB_NAME_LEN - 1 && name && name[j]; j++) gFbMeta[b].name[j] = name[j];
  if (fbMetaSave()) return true;
  gFbMeta[b] = was;
  return false;
}
bool forkBoxSetWall(uint8_t b, int w) {   // w < 0: back to the default
  if (b >= FB_BOXES || w >= FB_WALLS) return false;
  const FbMeta was = gFbMeta[b];
  gFbMeta[b].wall = w < 0 ? 0 : (uint8_t)(w + 1);
  if (fbMetaSave()) return true;
  gFbMeta[b] = was;
  return false;
}

// --- the box as boxes ---------------------------------------------------------
enum : uint8_t { FBV_BOX = 0, FBV_LIST, FBV_MOVE, FBV_EDIT, FBV_FIND };
enum : uint8_t { FBM_BROWSE = 0, FBM_TRADE };
#define FB_PARTY_BOX (-1)   // the trade picker's extra page: the party

static uint8_t fbView = FBV_BOX;
static uint8_t fbMode = FBM_BROWSE;
static int8_t fbBox = 0;           // FB_PARTY_BOX only in the trade picker
static uint8_t fbSort = BSORT_SLOT;
static uint8_t fbListPage = 0, fbMovePage = 0, fbFindPage = 0;
static uint8_t fbEditBox = 0;
// The selection names a REAL slot, so a sort or a move cannot retarget it.
static bool fbSelOn = false, fbSelBox = true;
static uint16_t fbSelSlot = 0;
static uint8_t fbKbFor = 0;        // 1 a box name, 2 the search text
static char fbToast[44] = "";
static uint32_t fbToastAt = 0;
// The search
static char fbQuery[FB_NAME_LEN] = "";
static uint32_t fbTypes = 0;       // bit t: type t; none = any
static bool fbShiny = false, fbLegend = false;
static uint8_t fbLvLo = 1, fbLvHi = MAX_LEVEL;

bool forkBoxOn() { return forkFeatures() && !gPanelRound && uiTallFor(SCR_BOX); }
uint8_t forkBoxView() { return fbView; }
int forkBoxCurrent() { return fbBox; }
bool forkBoxTrading() { return fbMode == FBM_TRADE; }

uint16_t forkBoxCount(uint8_t b) {
  uint16_t n = 0;
  if (!party.box.data() || b >= FB_BOXES) return 0;
  for (uint16_t i = 0; i < FB_PER; i++) if (!party.box[b * FB_PER + i].empty()) n++;
  return n;
}
int forkBoxFirstFree(uint8_t b) {
  if (!party.box.data() || b >= FB_BOXES) return -1;
  for (uint16_t i = 0; i < FB_PER; i++)
    if (party.box[b * FB_PER + i].empty()) return b * FB_PER + i;
  return -1;
}

// The real slot shown at visual position v (0..29) of box b, under fbSort.
// Cached until the collection or the order changes, like boxSlotFor().
uint16_t forkBoxSlot(uint8_t b, uint8_t v) {
  if (b >= FB_BOXES || v >= FB_PER) return 0;
  const uint16_t base = b * FB_PER;
  if (fbSort == BSORT_SLOT || !party.box.data()) return base + v;
  static uint8_t order[FB_PER];
  static uint32_t rev = 0;
  static uint8_t mode = BSORT_COUNT, box = 0xFF;
  if (mode != fbSort || box != b || rev != party.revision()) {
    for (uint8_t i = 0; i < FB_PER; i++) order[i] = i;
    std::stable_sort(order, order + FB_PER, [base](uint8_t a, uint8_t c) {
      const PartyMon &ma = party.box[base + a], &mc = party.box[base + c];
      if (ma.empty() != mc.empty()) return mc.empty();
      if (ma.empty()) return false;
      if (fbSort == BSORT_DEX) return ma.dex < mc.dex;
      return ma.level > mc.level;   // strongest first
    });
    mode = fbSort; box = b; rev = party.revision();
  }
  return base + order[v];
}

// One box slot swapped with another, saved as the whole collection or not at
// all -- swapPartyBox()'s shape, for two box slots.
bool forkBoxSwap(uint16_t a, uint16_t c) {
  if (!party.writable() || !party.box.data() || a >= BOX_SLOTS || c >= BOX_SLOTS || a == c) return false;
  const PartyMon t = party.box[a];
  party.box[a] = party.box[c];
  party.box[c] = t;
  if (party.boxSave()) return true;
  party.box[c] = party.box[a];
  party.box[a] = t;
  return false;
}
// Moves box slot `from` into box b's first free slot. False if b is full, is
// where it already is, or the write fails.
bool forkBoxMoveTo(uint16_t from, uint8_t b) {
  if (b >= FB_BOXES || from >= BOX_SLOTS || from / FB_PER == b) return false;
  const int to = forkBoxFirstFree(b);
  return to >= 0 && forkBoxSwap(from, (uint16_t)to);
}

// --- the search ----------------------------------------------------------------
static bool fbTypesOf(const PartyMon &m, uint8_t *t1, uint8_t *t2) {
  if (m.dex < 1 || m.dex > DEX_COUNT) return false;
  Combatant fv;                  // a kept form types it, as drawPartyRow() shows
  combatantFromParty(fv, m);
  forkSquadForm(fv, monKey(m));
  *t1 = fv.typed ? fv.type1 : DEX_TBL[m.dex].type1;
  *t2 = fv.typed ? fv.type2 : DEX_TBL[m.dex].type2;
  return true;
}
static bool fbHas(const char *hay, const char *needle) {
  return hay && strstr(hay, needle) != nullptr;
}
bool forkBoxMatches(const PartyMon &m) {
  if (m.empty() || m.dex > DEX_COUNT) return false;
  if (m.level < fbLvLo || m.level > fbLvHi) return false;
  if (fbShiny && !m.shiny) return false;
  if (fbLegend && DEX_TBL[m.dex].rarity != R_LEGENDARIO && !forkIsMythical(m.dex)) return false;
  if (fbQuery[0] && !fbHas(m.nick, fbQuery) && !fbHas(DEX_TBL[m.dex].name, fbQuery)) return false;
  if (fbTypes) {
    uint8_t t1, t2;
    if (!fbTypesOf(m, &t1, &t2)) return false;
    const bool hit = (t1 < 32 && (fbTypes >> t1 & 1)) || (t2 < 32 && (fbTypes >> t2 & 1));
    if (!hit) return false;
  }
  return true;
}
// The hits, the party first and then the box in slot order: bit 15 set means a
// party slot. Kept until the collection or a filter changes -- the type test
// builds a Combatant, which is not something to do 1,206 times a frame.
#define FB_HIT_PARTY 0x8000
static uint16_t fbHits[PARTY_SLOTS + BOX_SLOTS];
static uint16_t fbHitN = 0;
static uint32_t fbHitRev = 0xFFFFFFFF, fbHitKey = 0;
static uint32_t fbFilterKey() {
  uint32_t h = 2166136261u;
  auto mix = [&h](uint32_t v) { h = (h ^ v) * 16777619u; };
  for (const char *c = fbQuery; *c; c++) mix((uint8_t)*c);
  mix(fbTypes); mix(fbShiny); mix(fbLegend << 1); mix(fbLvLo); mix(fbLvHi << 8);
  return h;
}
uint16_t forkBoxHits() {
  const uint32_t key = fbFilterKey();
  if (fbHitRev == party.revision() && fbHitKey == key) return fbHitN;
  fbHitN = 0;
  for (uint8_t i = 0; i < PARTY_SLOTS; i++)
    if (forkBoxMatches(party.slots[i])) fbHits[fbHitN++] = FB_HIT_PARTY | i;
  for (uint16_t i = 0; party.box.data() && i < BOX_SLOTS; i++)
    if (forkBoxMatches(party.box[i])) fbHits[fbHitN++] = i;
  fbHitRev = party.revision();
  fbHitKey = key;
  return fbHitN;
}
static const PartyMon *fbHitMon(uint16_t h) {
  if (h & FB_HIT_PARTY) return (h & 0xFF) < PARTY_SLOTS ? &party.slots[h & 0xFF] : nullptr;
  return party.box.data() && h < BOX_SLOTS ? &party.box[h] : nullptr;
}
void forkBoxSetFilter(const char *q, uint32_t types, bool shiny, bool legend, uint8_t lo, uint8_t hi) {
  snprintf(fbQuery, sizeof(fbQuery), "%s", q ? q : "");
  fbTypes = types; fbShiny = shiny; fbLegend = legend;
  fbLvLo = lo < 1 ? 1 : lo; fbLvHi = hi > MAX_LEVEL ? MAX_LEVEL : hi;
  if (fbLvLo > fbLvHi) fbLvLo = fbLvHi;
  fbFindPage = 0;
}

// --- drawing helpers ------------------------------------------------------------
static const uint16_t FB_WALL_BASE[FB_WALLS] = {
  C565(0xa9, 0xd6, 0x8f), C565(0x8e, 0xc3, 0xe6), C565(0xf4, 0xb3, 0x8a), C565(0xc4, 0xa8, 0x8a),
  C565(0xdc, 0xeb, 0xf2), C565(0x4a, 0x4f, 0x7a), C565(0xec, 0xd4, 0x9a), C565(0xff, 0xff, 0xff),
};
static const FStrId FB_WALL_NAME[FB_WALLS] = {
  FS_BX_W_MEADOW, FS_BX_W_OCEAN, FS_BX_W_FIRE, FS_BX_W_CAVE,
  FS_BX_W_SNOW, FS_BX_W_NIGHT, FS_BX_W_DESERT, FS_BX_W_PLAIN,
};
static bool fbIn(int16_t x, int16_t y, int bx, int by, int bw, int bh) {
  return x >= bx && x < bx + bw && y >= by && y < by + bh;
}
// A line of text at the biggest size <= s that fits w, left at x or centred on
// cx. Never under size 2 unless asked for 1: size 1 is the board's 5x7 font,
// a millimetre tall on a phone. What still does not fit is cut, with "..".
static int fbFit(const char *t, int s, int w) {
  while (s > 2 && uiTextW(s, t) > w) s--;
  return s;
}
static void fbText(const char *t, int x, int y, int s, int w, bool centre, uint16_t c) {
  s = fbFit(t, s, w);
  char cut[48];
  if (uiTextW(s, t) > w) {
    size_t n = strlen(t);
    if (n > sizeof(cut) - 3) n = sizeof(cut) - 3;
    memcpy(cut, t, n);
    do { strcpy(cut + n, ".."); } while (n-- > 1 && uiTextW(s, cut) > w);
    t = cut;
  }
  gfx->setTextColor(c);
  btlTextAt(centre ? x - uiTextW(s, t) / 2 : x, y, s, t);
}
static void fbButton(int x, int y, int w, int h, const char *t, uint16_t fill, uint16_t ink, int s = 3) {
  uiBoxDraw(x, y, w, h, 14, fill);
  const int pad = s <= 2 ? 8 : 16;   // a small label gets the button's width
  s = fbFit(t, s, w - pad);
  fbText(t, x + w / 2, y + (h - 8 * s) / 2, s, w - pad, true, ink);
}

// The wallpaper's pattern, kept inside the box's rounded corners by an inset:
// a point inset by r/3 from a corner is inside a radius-r arc.
static void fbPattern(int x, int y, int w, int h, int r, uint8_t wall) {
  const uint16_t base = FB_WALL_BASE[wall % FB_WALLS];
  const int in = r / 3 + UI_CHUNK_LINE + 1;
  const int x0 = x + in, y0 = y + in, x1 = x + w - in, y1 = y + h - in;
  if (x1 <= x0 || y1 <= y0) return;
  const uint16_t light = lerp565(base, UI_WHITE, 1, 4);
  switch (wall % FB_WALLS) {
    case 0:   // MEADOW: soft bands
      for (int yy = y0 + 6; yy < y1; yy += 18) gfx->fillRect(x0, yy, x1 - x0, yy + 6 < y1 ? 6 : y1 - yy, light);
      break;
    case 2:   // FIRE: and DESERT: diagonal stripes, as row spans
    case 6: {
      const int period = wall == 2 ? 24 : 20, band = wall == 2 ? 10 : 7;
      const uint16_t c = wall == 2 ? light : lerp565(base, UI_WHITE, 1, 3);
      for (int yy = y0; yy < y1; yy++)
        for (int k = -((y1 - y0) / period) - 2; ; k++) {
          int sx = x0 + k * period + (wall == 2 ? (yy - y0) : (y1 - yy) / 2);
          if (sx >= x1) break;
          int ex = sx + band;
          if (ex <= x0) continue;
          if (sx < x0) sx = x0;
          if (ex > x1) ex = x1;
          gfx->drawFastHLine(sx, yy, ex - sx, c);
        }
      break;
    }
    case 1:   // OCEAN, CAVE, SNOW: dots
    case 3:
    case 4: {
      const int step = wall == 1 ? 22 : wall == 3 ? 18 : 13, rad = wall == 4 ? 2 : 3;
      const uint16_t c = wall == 3 ? lerp565(base, UI_INK, 1, 7) : wall == 4 ? UI_WHITE : light;
      for (int yy = y0 + rad + 2, row = 0; yy + rad < y1; yy += step, row++)
        for (int xx = x0 + rad + 2 + (row & 1) * step / 2; xx + rad < x1; xx += step)
          gfx->fillCircle(xx, yy, rad, c);
      break;
    }
    case 5: {   // NIGHT: a fixed scatter of stars
      uint32_t s = 0x9E3779B9u;
      const int n = (x1 - x0) * (y1 - y0) / 500;
      for (int i = 0; i < n; i++) {
        s = s * 1664525u + 1013904223u;
        const int xx = x0 + (int)((s >> 8) % (uint32_t)(x1 - x0 - 2));
        s = s * 1664525u + 1013904223u;
        const int yy = y0 + (int)((s >> 8) % (uint32_t)(y1 - y0 - 2));
        gfx->fillRect(xx, yy, (s & 7) == 0 ? 3 : 2, (s & 7) == 0 ? 3 : 2, lerp565(base, UI_WHITE, 3, 4));
      }
      break;
    }
    default: break;   // PLAIN
  }
}
static void fbWallBox(int x, int y, int w, int h, int r, uint8_t wall, bool ring = false) {
  uiChunkyBox(x, y, w, h, r, FB_WALL_BASE[wall % FB_WALLS], false);
  fbPattern(x, y, w, h, r, wall);
  if (ring)
    for (int k = 1; k <= 3; k++)
      gfx->drawRoundRect(x - k - 1, y - k - 1, w + 2 * k + 2, h + UI_CHUNK_SHADOW + 2 * k + 2, r + k + 1, UI_BAR_BAD);
}
// A creature's portrait in the square (x, y, s), its sprite where it has none.
static void fbPortrait(const PartyMon &m, int x, int y, int s) {
  const uint8_t *th = monThumb(m);
  if (!th) return;
  if (!drawPortrait(th, x, y, s)) {
    gfx->fillRect(x, y, s, s, lerp565(UI_WHITE, typeColor(DEX_TBL[m.dex].type1), 1, 5));
    drawThumbFit(th, x + s / 2, y + s / 2, s - 4);
  }
}
static const char *fbMonName(const PartyMon &m) {
  return m.nick[0] ? m.nick : DEX_TBL[m.dex >= 1 && m.dex <= DEX_COUNT ? m.dex : 0].name;
}
static const char *fbSortName() {
  switch (fbSort) {
    case BSORT_DEX:   return T(S_SORT_DEX);
    case BSORT_LEVEL: return T(S_SORT_LVL);
    default:          return T(S_SORT_SLOT);
  }
}
static void fbTitle(const char *t) {
  const int top = gInsetTop;
  fbText(t, CX, top + 24, 3, 466 - 2 * 104, true, UI_INK);
}
static void fbToastSay(const char *t) {
  snprintf(fbToast, sizeof(fbToast), "%s", t);
  fbToastAt = millis();
}
static void fbDrawToast(int y) {
  if (!fbToast[0] || millis() - fbToastAt > 1800) { fbToast[0] = 0; return; }
  const int w = uiTextW(2, fbToast) + 40;
  gfx->fillRoundRect(CX - w / 2, y, w, 44, 22, UI_INK);
  fbText(fbToast, CX, y + 14, 2, w - 20, true, UI_WHITE);
}
// The selection's creature, or null when it is gone (released, moved off).
static const PartyMon *fbSelMon() {
  if (!fbSelOn) return nullptr;
  const PartyMon *m = fbSelBox ? (party.box.data() && fbSelSlot < BOX_SLOTS ? &party.box[fbSelSlot] : nullptr)
                               : (fbSelSlot < PARTY_SLOTS ? &party.slots[fbSelSlot] : nullptr);
  if (!m || m->empty()) { fbSelOn = false; return nullptr; }
  return m;
}
static void fbSelect(bool inBox, uint16_t slot) { fbSelOn = true; fbSelBox = inBox; fbSelSlot = slot; }

// --- the layouts ------------------------------------------------------------------
#define FB_X 22
#define FB_W (466 - 2 * FB_X)
#define FB_BTN_H 80

struct FbBoxLayout {
  int findX, findY, findW, findH;          // the search button, top right
  int hdrY, hdrH, prevX, plateX, plateW, nextX, arrowW;
  int panX, panY, panW, panH, pad, gap, cellW, cellH;
  int stripY, stripH;
  int rowY, btnW;                          // BOXES | SORT | CLOSE
};
static int fbBot() { return gPanelH - gInsetBot; }
FbBoxLayout forkBoxLayout() {
  FbBoxLayout L = {};
  const int top = gInsetTop;
  L.findW = 76; L.findH = 64; L.findX = FB_X + FB_W - L.findW; L.findY = top + 6;
  L.hdrY = top + 86; L.hdrH = 76; L.arrowW = 68;
  L.prevX = FB_X; L.nextX = FB_X + FB_W - L.arrowW;
  L.plateX = L.prevX + L.arrowW + 10; L.plateW = L.nextX - 10 - L.plateX;
  L.rowY = fbBot() - 24 - FB_BTN_H;
  L.btnW = (FB_W - 2 * 12) / 3;
  L.stripH = 176;
  L.pad = 12; L.gap = 8;
  L.panY = L.hdrY + L.hdrH + UI_CHUNK_SHADOW + 16;
  // A square portrait and a level line under it, as big as the width and the
  // height between the header and the strip both allow.
  const int lvH = 20;
  const int availH = L.rowY - 20 - L.stripH - UI_CHUNK_SHADOW - 18 - L.panY - UI_CHUNK_SHADOW;
  int cw = (FB_W - 2 * L.pad - (FB_COLS - 1) * L.gap) / FB_COLS;
  const int byH = (availH - 2 * L.pad - (FB_ROWS - 1) * L.gap) / FB_ROWS - lvH;
  if (byH < cw) cw = byH;
  if (cw < 36) cw = 36;
  L.cellW = cw; L.cellH = cw + lvH;
  L.panW = 2 * L.pad + FB_COLS * cw + (FB_COLS - 1) * L.gap;
  L.panH = 2 * L.pad + FB_ROWS * L.cellH + (FB_ROWS - 1) * L.gap;
  L.panX = CX - L.panW / 2;
  L.stripY = L.panY + L.panH + UI_CHUNK_SHADOW + 18;
  return L;
}
void uiFbCellRect(int v, int *x, int *y, int *w, int *h) {
  const FbBoxLayout L = forkBoxLayout();
  *x = L.panX + L.pad + (v % FB_COLS) * (L.cellW + L.gap);
  *y = L.panY + L.pad + (v / FB_COLS) * (L.cellH + L.gap);
  *w = L.cellW; *h = L.cellH;
}
// The strip's buttons: i 0..2 left to right (browse), or the one OFFER (trade).
void uiFbStripBtn(int i, int *x, int *y, int *w, int *h) {
  const FbBoxLayout L = forkBoxLayout();
  const int lx = FB_X + 148, rw = FB_X + FB_W - 14 - lx;
  *y = L.stripY + L.stripH - 14 - 56; *h = 56;
  if (fbMode == FBM_TRADE) { *x = lx; *w = rw; return; }
  *w = (rw - 2 * 6) / 3;
  *x = lx + i * (*w + 6);
}
void uiFbRowBtn(int i, int *x, int *y, int *w, int *h) {
  const FbBoxLayout L = forkBoxLayout();
  *x = FB_X + i * (L.btnW + 12); *y = L.rowY; *w = L.btnW; *h = FB_BTN_H;
}

// The box list: tiles, a whole number of rows a view.
struct FbListLayout { int hintY, bandTop, rows, cols, tileW, tileH, pitch, rowY, btnW; };
static uint8_t fbListTotal() { return FB_BOXES + (fbMode == FBM_TRADE ? 1 : 0); }
FbListLayout forkBoxListLayout() {
  FbListLayout L = {};
  const int top = gInsetTop;
  L.hintY = top + 76;
  L.bandTop = top + 112;
  L.cols = 3;   // a name of 11 letters fits a tile at size 2
  L.tileW = (FB_W - (L.cols - 1) * 12) / L.cols;
  L.tileH = 104;
  L.pitch = L.tileH + UI_CHUNK_SHADOW + 10;
  L.rowY = fbBot() - 24 - FB_BTN_H;
  L.rows = (L.rowY - 16 - L.bandTop) / L.pitch;
  if (L.rows < 1) L.rows = 1;
  L.btnW = (FB_W - 12) / 2;
  return L;
}
static uint8_t fbListPages() {
  const FbListLayout L = forkBoxListLayout();
  const int per = L.rows * L.cols;
  return (uint8_t)((fbListTotal() + per - 1) / per);
}
// The box at list position k: in the trade picker the party comes first.
static int fbListBox(int k) { return fbMode == FBM_TRADE ? k - 1 : k; }
bool uiFbTileRect(int k, int *x, int *y, int *w, int *h) {
  const FbListLayout L = forkBoxListLayout();
  const int per = L.rows * L.cols, first = fbListPage * per;
  if (k < first || k >= first + per || k >= fbListTotal()) return false;
  const int i = k - first;
  *x = FB_X + (i % L.cols) * (L.tileW + 12);
  *y = L.bandTop + (i / L.cols) * L.pitch;
  *w = L.tileW; *h = L.tileH;
  return true;
}

// The "move to" list.
struct FbMoveLayout { int headY, bandTop, rows, rowH, pitch, rowY; };
FbMoveLayout forkBoxMoveLayout() {
  FbMoveLayout L = {};
  const int top = gInsetTop;
  L.headY = top + 84;
  L.bandTop = top + 196;
  L.rowH = 72;
  L.pitch = L.rowH + UI_CHUNK_SHADOW + 9;
  L.rowY = fbBot() - 24 - FB_BTN_H;
  L.rows = (L.rowY - 16 - L.bandTop) / L.pitch;
  if (L.rows < 1) L.rows = 1;
  return L;
}
static uint8_t fbMovePages() {
  const FbMoveLayout L = forkBoxMoveLayout();
  return (uint8_t)((FB_BOXES + L.rows - 1) / L.rows);
}
bool uiFbMoveRow(int b, int *x, int *y, int *w, int *h) {
  const FbMoveLayout L = forkBoxMoveLayout();
  const int first = fbMovePage * L.rows;
  if (b < first || b >= first + L.rows || b >= FB_BOXES) return false;
  *x = FB_X; *w = FB_W; *h = L.rowH;
  *y = L.bandTop + (b - first) * L.pitch;
  return true;
}

// Name and wallpaper.
struct FbEditLayout { int prevY, prevH, nameLblY, nameY, nameH, wallLblY, swY, swW, swH, swPitchY, rowY, btnW; };
FbEditLayout forkBoxEditLayout() {
  FbEditLayout L = {};
  const int top = gInsetTop;
  L.prevY = top + 86; L.prevH = 150;
  L.nameLblY = L.prevY + L.prevH + UI_CHUNK_SHADOW + 18;
  L.nameY = L.nameLblY + 26; L.nameH = 80;
  L.wallLblY = L.nameY + L.nameH + UI_CHUNK_SHADOW + 18;
  L.swY = L.wallLblY + 26;
  L.swW = (FB_W - 3 * 12) / 4; L.swH = 84;
  L.swPitchY = L.swH + UI_CHUNK_SHADOW + 34;   // the swatch, then its name under it
  L.rowY = fbBot() - 24 - FB_BTN_H;
  L.btnW = (FB_W - 12) / 3;
  return L;
}
void uiFbSwatchRect(int w, int *x, int *y, int *ww, int *h) {
  const FbEditLayout L = forkBoxEditLayout();
  *x = FB_X + (w % 4) * (L.swW + 12); *y = L.swY + (w / 4) * L.swPitchY;
  *ww = L.swW; *h = L.swH;
}

// The search: a field, the 18 types, two switches, the level range, results.
struct FbFindLayout {
  int clrX, clrY, clrW, clrH;
  int fieldY, fieldH, typeLblY, chipY, chipW, chipH, chipPitchY, togY, togH, togW;
  int lvLblY, lvY, trackX, trackW, foundY, bandTop, rows, rowH, pitch;
};
#define FB_CHIP_COLS 4
FbFindLayout forkBoxFindLayout() {
  FbFindLayout L = {};
  const int top = gInsetTop;
  L.clrW = 120; L.clrH = 60; L.clrX = FB_X + FB_W - L.clrW; L.clrY = top + 8;
  L.fieldY = top + 84; L.fieldH = 72;
  L.typeLblY = L.fieldY + L.fieldH + UI_CHUNK_SHADOW + 14;
  L.chipY = L.typeLblY + 24;
  L.chipW = (FB_W - (FB_CHIP_COLS - 1) * 6) / FB_CHIP_COLS; L.chipH = 44;
  L.chipPitchY = L.chipH + 8;
  const int chipRows = (TYPE_COUNT + FB_CHIP_COLS - 1) / FB_CHIP_COLS;
  L.togY = L.chipY + chipRows * L.chipPitchY + 6; L.togH = 60; L.togW = (FB_W - 12) / 2;
  L.lvLblY = L.togY + L.togH + UI_CHUNK_SHADOW + 14;
  L.lvY = L.lvLblY + 26;   // the track's centre line is lvY + 20
  L.trackX = FB_X + 22; L.trackW = FB_W - 44;
  L.foundY = L.lvY + 52;
  L.bandTop = L.foundY + 32;
  L.rowH = 84;
  L.pitch = L.rowH + UI_CHUNK_SHADOW + 7;
  L.rows = (fbBot() - 16 - L.bandTop) / L.pitch;
  if (L.rows < 1) L.rows = 1;
  return L;
}
void uiFbChipRect(int t, int *x, int *y, int *w, int *h) {
  const FbFindLayout L = forkBoxFindLayout();
  *x = FB_X + (t % FB_CHIP_COLS) * (L.chipW + 6); *y = L.chipY + (t / FB_CHIP_COLS) * L.chipPitchY;
  *w = L.chipW; *h = L.chipH;
}
static uint8_t fbFindPages() {
  const uint16_t n = forkBoxHits(), per = forkBoxFindLayout().rows;
  return n ? (uint8_t)((n + per - 1) / per > 255 ? 255 : (n + per - 1) / per) : 1;
}
bool uiFbHitRow(int k, int *x, int *y, int *w, int *h) {
  const FbFindLayout L = forkBoxFindLayout();
  const int first = fbFindPage * L.rows;
  if (k < first || k >= first + L.rows || k >= forkBoxHits()) return false;
  *x = FB_X; *w = FB_W; *h = L.rowH;
  *y = L.bandTop + (k - first) * L.pitch;
  return true;
}
static int fbLvX(uint8_t lv) {
  const FbFindLayout L = forkBoxFindLayout();
  return L.trackX + (int)((lv - 1) * (long)L.trackW / (MAX_LEVEL - 1));
}

// The rim's pages and the band that scrolls, for the view that is up.
uint8_t *forkBoxRimTarget(uint8_t *n) {
  if (kbOpen) return nullptr;
  switch (fbView) {
    case FBV_LIST: *n = fbListPages(); return &fbListPage;
    case FBV_MOVE: *n = fbMovePages(); return &fbMovePage;
    case FBV_FIND: *n = fbFindPages(); return &fbFindPage;
    default: return nullptr;
  }
}
bool forkBoxBand(int *top, int *h) {
  if (kbOpen) return false;
  switch (fbView) {
    case FBV_LIST: { const FbListLayout L = forkBoxListLayout(); *top = L.bandTop; *h = L.rows * L.pitch; return true; }
    case FBV_MOVE: { const FbMoveLayout L = forkBoxMoveLayout(); *top = L.bandTop; *h = L.rows * L.pitch; return true; }
    case FBV_FIND: { const FbFindLayout L = forkBoxFindLayout(); *top = L.bandTop; *h = L.rows * L.pitch; return true; }
    default: return false;
  }
}

// --- drawing ------------------------------------------------------------------------
static void fbDrawCell(int x, int y, int w, int h, const PartyMon *m, uint16_t wallBase, bool sel) {
  if (!m || m->empty()) {
    gfx->fillRoundRect(x, y, w, h, 12, lerp565(wallBase, UI_WHITE, 1, 2));
    const uint16_t soft = lerp565(wallBase, UI_INK, 2, 5);
    gfx->drawRoundRect(x, y, w, h, 12, soft);
    gfx->drawRoundRect(x + 1, y + 1, w - 2, h - 2, 11, soft);
    return;
  }
  uiChunkyBox(x, y, w, h, 12, UI_WHITE, false);
  const int s = w - 10;
  fbPortrait(*m, x + 5, y + 5, s);
  char lv[8];
  snprintf(lv, sizeof(lv), "%u", (unsigned)m->level);
  fbText(lv, x + w / 2, y + s + 7, 2, w - 6, true, UI_INK);
  if (m->shiny) drawPartySparkle(x + w - 12, y + 12, 8, UI_BAR_WARN);
  if (sel)
    for (int k = 1; k <= 3; k++)
      gfx->drawRoundRect(x - k - 1, y - k - 1, w + 2 * k + 2, h + UI_CHUNK_SHADOW + 2 * k + 2, 12 + k + 1, UI_BAR_BAD);
}

static void fbDrawStrip(const FbBoxLayout &L) {
  const int x = FB_X, y = L.stripY, w = FB_W, h = L.stripH;
  uiBoxDraw(x, y, w, h, 18, UI_WHITE);
  if (boxSwapFrom && fbMode == FBM_BROWSE) {   // a party slot waits for a box slot
    const PartyMon &p = party.slots[boxSwapFrom - 1];
    char sub[48];
    snprintf(sub, sizeof(sub), T(S_BOX_SWAP), p.empty() ? "-" : fbMonName(p));
    fbText(sub, CX, y + h / 2 - 8, 2, w - 32, true, UI_INK);
    return;
  }
  const PartyMon *m = fbSelMon();
  if (!m) {
    fbText(FT(FS_BX_TAP_HINT), CX, y + h / 2 - 34, 3, w - 32, true, UI_INK);
    if (fbMode == FBM_BROWSE)
      fbText(FT(FS_BX_EMPTY_HINT), CX, y + h / 2 + 8, 2, w - 32, true, UI_INK_SOFT);
    return;
  }
  const int ps = 116;
  gfx->fillRoundRect(x + 14, y + (h - ps) / 2 - 2, ps + 4, ps + 4, 12, UI_INK);
  fbPortrait(*m, x + 16, y + (h - ps) / 2, ps);
  const int lx = x + 148, maxW = x + w - 14 - lx;
  fbText(fbMonName(*m), lx, y + 16, 3, maxW, false, UI_INK);
  char sub[40];
  snprintf(sub, sizeof(sub), m->nick[0] ? "%s  " : "%.0s", DEX_TBL[m->dex].name);
  char lv[12];
  snprintf(lv, sizeof(lv), T(S_LVL_FMT), (unsigned)m->level);
  strncat(sub, lv, sizeof(sub) - strlen(sub) - 1);
  fbText(sub, lx, y + 46, 2, maxW, false, UI_INK_SOFT);
  uint8_t t1, t2;
  if (fbTypesOf(*m, &t1, &t2)) {
    int cx = lx;
    btlTypePill(cx, y + 70, t1);
    if (t2 != T_NONE && cx + uiTextW(2, typeName(t2)) + 16 <= lx + maxW) btlTypePill(cx, y + 70, t2);
  }
  int bx, by, bw, bh;
  if (fbMode == FBM_TRADE) {
    uiFbStripBtn(0, &bx, &by, &bw, &bh);
    fbButton(bx, by, bw, bh, FT(FS_BX_OFFER), UI_BAR_OK, UI_WHITE);
    return;
  }
  const char *lab[3] = { FT(FS_BX_MOVE), T(S_PARTY), FT(FS_BX_INFO) };
  for (int i = 0; i < 3; i++) {
    uiFbStripBtn(i, &bx, &by, &bw, &bh);
    const bool canMove = i != 0 || fbSelBox;
    fbButton(bx, by, bw, bh, lab[i], i == 1 ? UI_BAR_WARN : (canMove ? UI_BG_DAY : UI_TRACK),
             canMove ? UI_INK : UI_INK_SOFT, 2);
  }
}

static void fbDrawBox() {
  const FbBoxLayout L = forkBoxLayout();
  char t[32];
  snprintf(t, sizeof(t), T(S_BOX_FMT), party.boxCount(), BOX_SLOTS);
  fbTitle(fbMode == FBM_TRADE ? FT(FS_PVP_PICK_TITLE) : t);
  // search, top right: a lens
  uiBoxDraw(L.findX, L.findY, L.findW, L.findH, 16, UI_WHITE);
  {
    const int cx = L.findX + L.findW / 2 - 4, cy = L.findY + L.findH / 2 - 4;
    for (int k = 0; k < 4; k++) gfx->drawCircle(cx, cy, 12 - k, UI_INK);
    for (int k = -1; k <= 1; k++)
      for (int j = -1; j <= 1; j++) gfx->drawLine(cx + 9 + k, cy + 9 + j, cx + 19 + k, cy + 19 + j, UI_INK);
  }
  // the header: < plate >
  uiBoxDraw(L.prevX, L.hdrY, L.arrowW, L.hdrH, 16, UI_WHITE);
  uiBoxDraw(L.nextX, L.hdrY, L.arrowW, L.hdrH, 16, UI_WHITE);
  const int ay = L.hdrY + L.hdrH / 2;
  gfx->fillTriangle(L.prevX + 24, ay, L.prevX + 42, ay - 14, L.prevX + 42, ay + 14, UI_INK);
  gfx->fillTriangle(L.nextX + L.arrowW - 24, ay, L.nextX + L.arrowW - 42, ay - 14, L.nextX + L.arrowW - 42, ay + 14, UI_INK);
  const bool partyPage = fbBox == FB_PARTY_BOX;
  const uint8_t b = partyPage ? 0 : (uint8_t)fbBox;
  const uint8_t wall = partyPage ? 7 : forkBoxWall(b);
  fbWallBox(L.plateX, L.hdrY, L.plateW, L.hdrH, 16, wall);
  {
    char name[FB_NAME_LEN + 8], num[16], cnt[12];
    if (partyPage) {
      snprintf(name, sizeof(name), "%s", T(S_PARTY));
      num[0] = 0;
      snprintf(cnt, sizeof(cnt), "%u/%u", (unsigned)party.count(), (unsigned)PARTY_SLOTS);
    } else {
      forkBoxName(b, name, sizeof(name));
      snprintf(num, sizeof(num), "%s %u", T(S_BOX_BTN), (unsigned)b + 1);
      snprintf(cnt, sizeof(cnt), "%u/%u", (unsigned)forkBoxCount(b), (unsigned)FB_PER);
    }
    const int cw = uiTextW(2, cnt) + 18;
    const int px = L.plateX + 14, pw = L.plateW - 28 - cw - 10;
    // the name sits on a white tab, so it reads on every wallpaper
    const int ns = fbFit(name, 3, pw - 16);
    const int tw = uiTextW(ns, name) + 16;
    const bool two = num[0] && gFbMeta[b].name[0];
    const int tabH = two ? 54 : 8 * ns + 16;
    const int tabY = L.hdrY + (L.hdrH - tabH) / 2 - 1;
    gfx->fillRoundRect(px - 6, tabY, (two && uiTextW(1, num) + 16 > tw ? uiTextW(1, num) + 16 : tw), tabH, 10, UI_WHITE);
    if (two) {
      fbText(num, px + 2, tabY + 6, 1, pw, false, UI_INK_SOFT);
      fbText(name, px + 2, tabY + 20, ns, pw - 16, false, UI_INK);
    } else {
      fbText(name, px + 2, tabY + 8, ns, pw - 16, false, UI_INK);
    }
    const int cx = L.plateX + L.plateW - 14 - cw;
    gfx->fillRoundRect(cx, ay - 16, cw, 32, 10, UI_WHITE);
    gfx->drawRoundRect(cx, ay - 16, cw, 32, 10, UI_INK);
    fbText(cnt, cx + cw / 2, ay - 8, 2, cw - 6, true, UI_INK);
  }
  // the grid on the wallpaper
  fbWallBox(L.panX, L.panY, L.panW, L.panH, 20, wall);
  {
    PortraitScope portraitIcons;   // a card icon (PR #79)
    const uint16_t base = FB_WALL_BASE[wall % FB_WALLS];
    for (int v = 0; v < FB_PER; v++) {
      int x, y, w, h;
      uiFbCellRect(v, &x, &y, &w, &h);
      if (partyPage) {
        if (v >= PARTY_SLOTS) continue;
        const PartyMon &m = party.slots[v];
        fbDrawCell(x, y, w, h, &m, base, fbSelOn && !fbSelBox && fbSelSlot == v);
      } else {
        const uint16_t s = forkBoxSlot(b, (uint8_t)v);
        const PartyMon *m = party.box.data() ? &party.box[s] : nullptr;
        fbDrawCell(x, y, w, h, m, base, fbSelOn && fbSelBox && fbSelSlot == s);
      }
    }
    fbDrawStrip(L);
  }
  // BOXES | SORT | CLOSE
  int x, y, w, h;
  uiFbRowBtn(0, &x, &y, &w, &h);
  fbButton(x, y, w, h, FT(FS_BX_BOXES), UI_WHITE, UI_INK);
  uiFbRowBtn(1, &x, &y, &w, &h);
  uiBoxDraw(x, y, w, h, 14, UI_WHITE);
  fbText(FT(FS_BX_SORT), x + w / 2, y + 14, 2, w - 16, true, UI_INK_SOFT);
  fbText(fbSortName(), x + w / 2, y + 38, 3, w - 16, true, UI_INK);
  uiFbRowBtn(2, &x, &y, &w, &h);
  fbButton(x, y, w, h, T(S_CLOSE), UI_BAR_BAD, UI_WHITE);
  fbDrawToast(L.stripY - 52);
}

static void fbDrawList() {
  const FbListLayout L = forkBoxListLayout();
  fbTitle(FT(FS_BX_ALL));
  fbText(FT(FS_BX_LIST_HINT), CX, L.hintY, 2, FB_W, true, UI_INK_SOFT);
  for (int k = 0; k < fbListTotal(); k++) {
    int x, y, w, h;
    if (!uiFbTileRect(k, &x, &y, &w, &h)) continue;
    const int b = fbListBox(k);
    const bool cur = b == fbBox;
    char name[FB_NAME_LEN + 8], cnt[12];
    uint16_t n;
    uint8_t wall;
    if (b == FB_PARTY_BOX) {
      snprintf(name, sizeof(name), "%s", T(S_PARTY));
      n = party.count(); wall = 7;
      snprintf(cnt, sizeof(cnt), "%u/%u", (unsigned)n, (unsigned)PARTY_SLOTS);
    } else {
      forkBoxName((uint8_t)b, name, sizeof(name));
      n = forkBoxCount((uint8_t)b); wall = forkBoxWall((uint8_t)b);
      snprintf(cnt, sizeof(cnt), "%u/%u", (unsigned)n, (unsigned)FB_PER);
    }
    fbWallBox(x, y, w, h, 14, wall, cur);
    // the name on a white tab, the slots as a map of dots, the count
    gfx->fillRoundRect(x + 6, y + 6, w - 12, 28, 8, UI_WHITE);
    fbText(name, x + 11, y + 12, 2, w - 20, false, UI_INK);
    const int dw = (w - 28) / FB_COLS, dy0 = y + 44;
    for (int i = 0; i < (b == FB_PARTY_BOX ? PARTY_SLOTS : FB_PER); i++) {
      const bool full = b == FB_PARTY_BOX ? !party.slots[i].empty()
                                          : (party.box.data() && !party.box[b * FB_PER + i].empty());
      gfx->fillRoundRect(x + 14 + (i % FB_COLS) * dw, dy0 + (i / FB_COLS) * 8, dw - 4, 6, 3,
                         full ? UI_INK : lerp565(FB_WALL_BASE[wall], UI_INK, 1, 6));
    }
    const int cw = uiTextW(2, cnt) + 12;
    gfx->fillRoundRect(x + w - 7 - cw, y + h - 30, cw, 24, 8, UI_WHITE);
    fbText(cnt, x + w - 7 - cw / 2, y + h - 26, 2, cw - 4, true, UI_INK);
  }
  int x = FB_X, y = L.rowY;
  fbButton(x, y, L.btnW, FB_BTN_H, FT(FS_BX_FIRST_FREE), UI_WHITE, UI_INK);
  fbButton(x + L.btnW + 12, y, L.btnW, FB_BTN_H, FT(FS_BX_SEARCH), UI_BAR_WARN, UI_INK);
}

static void fbDrawMove() {
  const FbMoveLayout L = forkBoxMoveLayout();
  const PartyMon *m = fbSelMon();
  if (!m || !fbSelBox) { fbView = FBV_BOX; return; }
  const int top = gInsetTop;
  {
    PortraitScope portraitIcons;
    gfx->fillRoundRect(FB_X, top + 84 - 2, 88, 88, 14, UI_INK);
    fbPortrait(*m, FB_X + 2, top + 84, 84);
  }
  char t[48];
  snprintf(t, sizeof(t), FT(FS_BX_MOVE_TO_FMT), fbMonName(*m));
  fbText(t, FB_X + 104, top + 96, 3, FB_W - 104, false, UI_INK);
  char from[FB_NAME_LEN + 8];
  forkBoxName((uint8_t)(fbSelSlot / FB_PER), from, sizeof(from));
  fbText(FT(FS_BX_MOVE_SUB), FB_X + 104, top + 132, 2, FB_W - 104, false, UI_INK_SOFT);
  const uint8_t here = (uint8_t)(fbSelSlot / FB_PER);
  for (int b = 0; b < FB_BOXES; b++) {
    int x, y, w, h;
    if (!uiFbMoveRow(b, &x, &y, &w, &h)) continue;
    const uint16_t n = forkBoxCount((uint8_t)b);
    const bool off = b == here || n >= FB_PER;
    if (off) {
      gfx->fillRoundRect(x, y, w, h, 16, UI_TRACK);
      gfx->drawRoundRect(x, y, w, h, 16, lerp565(UI_TRACK, UI_INK, 1, 3));
    } else {
      uiBoxDraw(x, y, w, h, 16, UI_WHITE);
    }
    fbWallBox(x + 12, y + 12, 48, 48, 10, forkBoxWall((uint8_t)b));
    char name[FB_NAME_LEN + 8], num[20], cnt[12];
    forkBoxName((uint8_t)b, name, sizeof(name));
    snprintf(num, sizeof(num), "%s %u%s%s", T(S_BOX_BTN), (unsigned)b + 1, b == here ? "  " : "",
             b == here ? FT(FS_BX_HERE) : "");
    if (n >= FB_PER) snprintf(cnt, sizeof(cnt), "%s", FT(FS_BX_FULL));
    else snprintf(cnt, sizeof(cnt), "%u/%u", (unsigned)n, (unsigned)FB_PER);
    const uint16_t ink = off ? UI_INK_SOFT : UI_INK;
    fbText(num, x + 76, y + 12, 1, w - 200, false, UI_INK_SOFT);
    fbText(name, x + 76, y + 28, 3, w - 200, false, ink);
    fbText(cnt, x + w - 18 - uiTextW(fbFit(cnt, 3, 110), cnt), y + (h - 24) / 2, 3, 110, false, ink);
  }
  fbButton(FB_X, L.rowY, FB_W, FB_BTN_H, FT(FS_DN_CANCEL), UI_WHITE, UI_INK);
}

static void fbDrawEdit() {
  const FbEditLayout L = forkBoxEditLayout();
  const uint8_t b = fbEditBox;
  char num[16], name[FB_NAME_LEN + 8];
  snprintf(num, sizeof(num), "%s %u", T(S_BOX_BTN), (unsigned)b + 1);
  forkBoxName(b, name, sizeof(name));
  fbTitle(num);
  fbWallBox(FB_X, L.prevY, FB_W, L.prevH, 20, forkBoxWall(b));
  {
    const int s = fbFit(name, 4, FB_W - 80), tw = uiTextW(s, name) + 36;
    const int th = 8 * s + 24, ty = L.prevY + (L.prevH - th) / 2;
    uiBoxDraw(CX - tw / 2, ty, tw, th, 14, UI_WHITE);
    fbText(name, CX, ty + 12, s, tw - 20, true, UI_INK);
  }
  fbText(T(S_NAME), FB_X, L.nameLblY, 2, FB_W, false, UI_INK_SOFT);
  uiBoxDraw(FB_X, L.nameY, FB_W, L.nameH, 16, UI_WHITE);
  fbText(name, FB_X + 18, L.nameY + (L.nameH - 24) / 2, 3, FB_W / 2, false, UI_INK);
  fbText(FT(FS_BX_WALL), FB_X, L.wallLblY, 2, FB_W, false, UI_INK_SOFT);
  for (int w = 0; w < FB_WALLS; w++) {
    int x, y, ww, h;
    uiFbSwatchRect(w, &x, &y, &ww, &h);
    fbWallBox(x, y, ww, h, 14, (uint8_t)w, w == forkBoxWall(b));
    fbText(FT(FB_WALL_NAME[w]), x + ww / 2, y + h + UI_CHUNK_SHADOW + 6, 2, ww + 10, true, UI_INK);
  }
  fbButton(FB_X, L.rowY, L.btnW, FB_BTN_H, FT(FS_BX_RESET), UI_WHITE, UI_INK);
  fbButton(FB_X + L.btnW + 12, L.rowY, FB_W - L.btnW - 12, FB_BTN_H, FT(FS_BX_DONE), UI_BAR_OK, UI_WHITE);
}

static void fbDrawFind() {
  const FbFindLayout L = forkBoxFindLayout();
  fbTitle(FT(FS_BX_SEARCH));
  fbButton(L.clrX, L.clrY, L.clrW, L.clrH, FT(FS_BX_CLEAR), UI_WHITE, UI_INK, 2);
  // the field
  uiBoxDraw(FB_X, L.fieldY, FB_W, L.fieldH, 16, UI_WHITE);
  {
    const int cx = FB_X + 34, cy = L.fieldY + L.fieldH / 2 - 3;
    for (int k = 0; k < 3; k++) gfx->drawCircle(cx, cy, 11 - k, UI_INK);
    for (int k = 0; k < 3; k++) gfx->drawLine(cx + 7 + k, cy + 8, cx + 15 + k, cy + 16, UI_INK);
  }
  if (fbQuery[0]) fbText(fbQuery, FB_X + 64, L.fieldY + (L.fieldH - 24) / 2, 3, FB_W - 80, false, UI_INK);
  else fbText(FT(FS_BX_FIND_ANY), FB_X + 64, L.fieldY + (L.fieldH - 16) / 2, 2, FB_W - 80, false, UI_INK_SOFT);
  // the types
  fbText(FT(FS_BX_TYPE), FB_X, L.typeLblY, 2, FB_W, false, UI_INK_SOFT);
  for (int t = 0; t < TYPE_COUNT; t++) {
    int x, y, w, h;
    uiFbChipRect(t, &x, &y, &w, &h);
    const bool on = fbTypes >> t & 1;
    const uint16_t c = typeColor((uint8_t)t);
    const uint16_t fill = on || !fbTypes ? c : lerp565(c, UI_BG_DAY, 3, 5);
    gfx->fillRoundRect(x, y, w, h, 12, fill);
    if (on) for (int k = 0; k < 3; k++) gfx->drawRoundRect(x + k, y + k, w - 2 * k, h - 2 * k, 12 - k, UI_INK);
    const uint16_t ink = typeColorIsLight((uint8_t)t) ? UI_INK : UI_WHITE;
    const char *tn = t == T_ELECTRIC ? "ELEC" : t == T_FIGHTING ? "FIGHT" : typeName((uint8_t)t);
    fbText(tn, x + w / 2, y + (h - 16) / 2, 2, w - 4, true, ink);
  }
  // shiny, legendary
  fbButton(FB_X, L.togY, L.togW, L.togH, T(S_FILT_SHINY), fbShiny ? UI_BAR_WARN : UI_WHITE, UI_INK, 2);
  fbButton(FB_X + L.togW + 12, L.togY, L.togW, L.togH, FT(FS_BX_LEGEND), fbLegend ? UI_BAR_WARN : UI_WHITE, UI_INK, 2);
  // the level range
  fbText(FT(FS_BX_LEVEL), FB_X, L.lvLblY, 2, FB_W / 2, false, UI_INK_SOFT);
  char rng[24];
  snprintf(rng, sizeof(rng), FT(FS_BX_LVRANGE_FMT), (unsigned)fbLvLo, (unsigned)fbLvHi);
  fbText(rng, FB_X + FB_W - uiTextW(2, rng), L.lvLblY, 2, FB_W / 2, false, UI_INK);
  {
    const int ty = L.lvY + 20;
    gfx->fillRoundRect(L.trackX, ty - 7, L.trackW, 14, 7, UI_INK);
    gfx->fillRoundRect(L.trackX + 2, ty - 5, L.trackW - 4, 10, 5, UI_TRACK);
    const int a = fbLvX(fbLvLo), c = fbLvX(fbLvHi);
    gfx->fillRect(a, ty - 5, c - a, 10, UI_BAR_OK);
    for (int k = 0; k < 2; k++) {
      const int tx = k ? c : a;
      gfx->fillCircle(tx, ty, 17, UI_INK);
      gfx->fillCircle(tx, ty, 13, UI_WHITE);
    }
  }
  // the hits
  const uint16_t n = forkBoxHits();
  char f[24];
  snprintf(f, sizeof(f), FT(FS_BX_FOUND_FMT), (unsigned)n);
  fbText(n ? f : FT(FS_BX_NONE), FB_X, L.foundY, 3, FB_W, false, UI_INK);
  PortraitScope portraitIcons;
  for (uint16_t k = 0; k < n; k++) {
    int x, y, w, h;
    if (!uiFbHitRow(k, &x, &y, &w, &h)) continue;
    const PartyMon *m = fbHitMon(fbHits[k]);
    if (!m) continue;
    uiBoxDraw(x, y, w, h, 16, UI_WHITE);
    const int ps = h - 20;
    gfx->fillRoundRect(x + 8, y + 8, ps + 4, ps + 4, 10, UI_INK);
    fbPortrait(*m, x + 10, y + 10, ps);
    char where[FB_NAME_LEN + 8];
    if (fbHits[k] & FB_HIT_PARTY) snprintf(where, sizeof(where), "%s", T(S_PARTY));
    else forkBoxName((uint8_t)(fbHits[k] / FB_PER), where, sizeof(where));
    const int ww = uiTextW(fbFit(where, 2, 130), where) + 18;
    const int wx = x + w - 14 - ww;
    gfx->fillRoundRect(wx, y + (h - 34) / 2, ww, 34, 10, UI_BG_DAY);
    gfx->drawRoundRect(wx, y + (h - 34) / 2, ww, 34, 10, UI_INK);
    fbText(where, wx + ww / 2, y + (h - 16) / 2, 2, ww - 8, true, UI_INK);
    const int lx = x + ps + 24, lw = wx - 10 - lx;
    fbText(fbMonName(*m), lx, y + 14, 3, lw, false, UI_INK);
    char sub[40], lv[12];
    snprintf(lv, sizeof(lv), T(S_LVL_FMT), (unsigned)m->level);
    snprintf(sub, sizeof(sub), "%s %s%s", DEX_TBL[m->dex].name, lv, m->shiny ? " *" : "");
    fbText(sub, lx, y + 48, 2, lw, false, UI_INK_SOFT);
  }
}

void forkBoxRender() {
  if (kbOpen && kbTarget == KB_BOX) { renderKeyboard(); return; }
  uiPanelBg();
  if (fbMode == FBM_BROWSE && fbBox < 0) fbBox = 0;
  switch (fbView) {
    case FBV_LIST: fbDrawList(); break;
    case FBV_MOVE: fbDrawMove(); if (fbView != FBV_MOVE) { fbDrawBox(); } break;
    case FBV_EDIT: fbDrawEdit(); break;
    case FBV_FIND: fbDrawFind(); break;
    default:       fbDrawBox(); break;
  }
  drawSaveWarning();
  uiChrome();
  gfx->flush();
}

// --- input -----------------------------------------------------------------------------
static void fbClose() {
  boxOpen = false;
  boxSwapFrom = 0;
  boxDetail = 0;
  releaseConfirm = false;
  fbView = FBV_BOX;
  fbSelOn = false;
  if (fbMode == FBM_TRADE) {   // the picker was opened over the trade room
    partyOpen = false;
    lanOpen = true;            // back to it (forkBoxOpenForTrade() set it aside)
    fbMode = FBM_BROWSE;
    if (fbBox < 0) fbBox = 0;
  }
}
static void fbGoBox(int b) {
  const int lo = fbMode == FBM_TRADE ? FB_PARTY_BOX : 0;
  if (b < lo) b = FB_BOXES - 1;
  if (b >= FB_BOXES) b = lo;
  fbBox = (int8_t)b;
  if (b >= 0) boxPage = (uint8_t)(b * (FB_PER / BOX_PER_PAGE));   // keeps its board meaning
}
static void fbOpenKb(uint8_t forWhat, const char *cur) {
  fbKbFor = forWhat;
  openKeyboardFor(KB_BOX);
  snprintf(nameBuf, KB_NAME_MAX + 1, "%s", cur ? cur : "");
  nameLen = strlen(nameBuf);
}
void forkBoxKbDone(const char *text) {
  if (fbKbFor == 1) {
    sfxPlay(forkBoxSetName(fbEditBox, text) ? SFX_TAP : SFX_DENY);
  } else if (fbKbFor == 2) {
    snprintf(fbQuery, sizeof(fbQuery), "%s", text);
    fbFindPage = 0;
  }
  fbKbFor = 0;
}

// The selected box creature into the party: the sheet's TO PARTY.
static void fbToParty() {
  if (!fbSelOn || !fbSelBox) return;
  const int free = party.firstFree();
  if (free < 0) {   // full: the party screen asks who it swaps with
    boxSel = fbSelSlot + 1;
    fbClose();
    sfxPlay(SFX_TAP);
    return;
  }
  if (!party.swapPartyBox((uint8_t)free, fbSelSlot)) { sfxPlay(SFX_DENY); return; }
  fbSelOn = false;
  boxSel = 0;
  sfxPlay(SFX_MEDAL);
}
static void fbOffer() {
  const PartyMon *m = fbSelMon();
  if (!m) { sfxPlay(SFX_DENY); return; }
  PvpSlot at;
  at.inBox = fbSelBox;
  at.slot = fbSelSlot;
  const bool ok = gPvp.offer(at, *m, forkKeptForm(monKey(*m), m->dex),
                             forkCardOutgoing(pet, monKey(*m), m->dex), heldOfMon(*m));
  sfxPlay(ok ? SFX_TAP : SFX_DENY);
  fbClose();
}

static void fbTapBox(int16_t x, int16_t y) {
  const FbBoxLayout L = forkBoxLayout();
  int bx, by, bw, bh;
  if (fbIn(x, y, L.findX, L.findY, L.findW, L.findH)) {
    fbView = FBV_FIND; fbFindPage = 0; sfxPlay(SFX_TAP); return;
  }
  if (fbIn(x, y, L.prevX, L.hdrY, L.arrowW, L.hdrH + UI_CHUNK_SHADOW)) {
    fbGoBox(fbBox - 1); sfxPlay(SFX_TAP); uiHaptic(HAPTIC_TICK); return;
  }
  if (fbIn(x, y, L.nextX, L.hdrY, L.arrowW, L.hdrH + UI_CHUNK_SHADOW)) {
    fbGoBox(fbBox + 1); sfxPlay(SFX_TAP); uiHaptic(HAPTIC_TICK); return;
  }
  if (fbIn(x, y, L.plateX, L.hdrY, L.plateW, L.hdrH + UI_CHUNK_SHADOW)) {
    if (fbBox < 0 || fbMode == FBM_TRADE) { fbView = FBV_LIST; fbListPage = 0; }
    else { fbEditBox = (uint8_t)fbBox; fbView = FBV_EDIT; }
    sfxPlay(SFX_TAP);
    return;
  }
  for (int v = 0; v < FB_PER; v++) {
    uiFbCellRect(v, &bx, &by, &bw, &bh);
    // the hit is the cell and half the gap round it: no dead pixels between
    if (!fbIn(x, y, bx - L.gap / 2, by - L.gap / 2, bw + L.gap, bh + L.gap)) continue;
    if (fbBox == FB_PARTY_BOX) {
      if (v >= PARTY_SLOTS || party.slots[v].empty()) { sfxPlay(SFX_DENY); return; }
      fbSelect(false, (uint16_t)v);
      sfxPlay(SFX_TAP);
      return;
    }
    const uint16_t s = forkBoxSlot((uint8_t)fbBox, (uint8_t)v);
    const bool empty = party.box[s].empty();
    if (boxSwapFrom && fbMode == FBM_BROWSE) {   // a party slot is waiting: trade them
      if (party.slots[boxSwapFrom - 1].empty() && empty) { sfxPlay(SFX_DENY); return; }
      if (!party.swapPartyBox(boxSwapFrom - 1, s)) { sfxPlay(SFX_DENY); return; }
      boxSwapFrom = 0;
      boxSel = 0;
      sfxPlay(SFX_MEDAL);
      return;
    }
    if (empty) {
      // with a box creature picked, an empty slot is where it goes
      if (fbMode == FBM_BROWSE && fbSelMon() && fbSelBox) {
        if (!forkBoxSwap(fbSelSlot, s)) { sfxPlay(SFX_DENY); return; }
        fbSelSlot = s;
        sfxPlay(SFX_TAP);
        return;
      }
      sfxPlay(SFX_DENY);
      return;
    }
    if (fbMode == FBM_BROWSE && fbSelOn && fbSelBox && fbSelSlot == s) {   // again: its sheet
      boxDetail = s + 1;
      releaseConfirm = false;
      sfxPlay(SFX_TAP);
      return;
    }
    fbSelect(true, s);
    sfxPlay(SFX_TAP);
    return;
  }
  if (fbSelMon() && !(boxSwapFrom && fbMode == FBM_BROWSE)) {
    if (fbMode == FBM_TRADE) {
      uiFbStripBtn(0, &bx, &by, &bw, &bh);
      if (fbIn(x, y, bx, by, bw, bh + UI_CHUNK_SHADOW)) { fbOffer(); return; }
    } else {
      for (int i = 0; i < 3; i++) {
        uiFbStripBtn(i, &bx, &by, &bw, &bh);
        if (!fbIn(x, y, bx, by, bw, bh + UI_CHUNK_SHADOW)) continue;
        if (i == 0) {
          if (!fbSelBox) { sfxPlay(SFX_DENY); return; }
          fbView = FBV_MOVE;
          fbMovePage = (uint8_t)((fbSelSlot / FB_PER) / forkBoxMoveLayout().rows);
          sfxPlay(SFX_TAP);
        } else if (i == 1) {
          fbToParty();
        } else {
          boxDetail = fbSelSlot + 1;
          releaseConfirm = false;
          sfxPlay(SFX_TAP);
        }
        return;
      }
    }
  }
  for (int i = 0; i < 3; i++) {
    uiFbRowBtn(i, &bx, &by, &bw, &bh);
    if (!fbIn(x, y, bx, by, bw, bh + UI_CHUNK_SHADOW)) continue;
    sfxPlay(SFX_TAP);
    if (i == 0) {
      fbView = FBV_LIST;
      const FbListLayout LL = forkBoxListLayout();
      const int k = fbBox + (fbMode == FBM_TRADE ? 1 : 0);
      fbListPage = (uint8_t)(k / (LL.rows * LL.cols));
    } else if (i == 1) {
      fbSort = (uint8_t)((fbSort + 1) % BSORT_COUNT);
    } else {
      fbClose();
    }
    return;
  }
}

static void fbTapList(int16_t x, int16_t y) {
  const FbListLayout L = forkBoxListLayout();
  for (int k = 0; k < fbListTotal(); k++) {
    int bx, by, bw, bh;
    if (!uiFbTileRect(k, &bx, &by, &bw, &bh)) continue;
    if (!fbIn(x, y, bx - 6, by - 6, bw + 12, bh + UI_CHUNK_SHADOW + 10)) continue;
    fbGoBox(fbListBox(k));
    fbView = FBV_BOX;
    sfxPlay(SFX_TAP);
    return;
  }
  if (fbIn(x, y, FB_X, L.rowY, L.btnW, FB_BTN_H + UI_CHUNK_SHADOW)) {   // FIRST FREE
    for (uint8_t b = 0; b < FB_BOXES; b++)
      if (forkBoxCount(b) < FB_PER) { fbGoBox(b); fbView = FBV_BOX; sfxPlay(SFX_TAP); return; }
    sfxPlay(SFX_DENY);
    return;
  }
  if (fbIn(x, y, FB_X + L.btnW + 12, L.rowY, L.btnW, FB_BTN_H + UI_CHUNK_SHADOW)) {
    fbView = FBV_FIND; fbFindPage = 0; sfxPlay(SFX_TAP);
  }
}

static void fbTapMove(int16_t x, int16_t y) {
  const FbMoveLayout L = forkBoxMoveLayout();
  for (int b = 0; b < FB_BOXES; b++) {
    int bx, by, bw, bh;
    if (!uiFbMoveRow(b, &bx, &by, &bw, &bh)) continue;
    if (!fbIn(x, y, bx, by - 4, bw, bh + UI_CHUNK_SHADOW + 8)) continue;
    if (!fbSelMon() || !fbSelBox || !forkBoxMoveTo(fbSelSlot, (uint8_t)b)) {
      sfxPlay(SFX_DENY);
      uiHaptic(HAPTIC_DENY);
      return;
    }
    char name[FB_NAME_LEN + 8], t[48];
    forkBoxName((uint8_t)b, name, sizeof(name));
    snprintf(t, sizeof(t), FT(FS_BX_MOVED_FMT), name);
    fbToastSay(t);
    fbSelOn = false;
    fbView = FBV_BOX;
    sfxPlay(SFX_MEDAL);
    return;
  }
  if (fbIn(x, y, FB_X, L.rowY, FB_W, FB_BTN_H + UI_CHUNK_SHADOW)) { fbView = FBV_BOX; sfxPlay(SFX_TAP); }
}

static void fbTapEdit(int16_t x, int16_t y) {
  const FbEditLayout L = forkBoxEditLayout();
  if (fbIn(x, y, FB_X, L.nameY, FB_W, L.nameH + UI_CHUNK_SHADOW) ||
      fbIn(x, y, FB_X, L.prevY, FB_W, L.prevH)) {
    fbOpenKb(1, gFbMeta[fbEditBox].name);
    sfxPlay(SFX_TAP);
    return;
  }
  for (int w = 0; w < FB_WALLS; w++) {
    int bx, by, bw, bh;
    uiFbSwatchRect(w, &bx, &by, &bw, &bh);
    if (!fbIn(x, y, bx - 6, by - 6, bw + 12, bh + UI_CHUNK_SHADOW + 30)) continue;
    sfxPlay(forkBoxSetWall(fbEditBox, w) ? SFX_TAP : SFX_DENY);
    return;
  }
  if (fbIn(x, y, FB_X, L.rowY, L.btnW, FB_BTN_H + UI_CHUNK_SHADOW)) {   // RESET
    const bool ok = forkBoxSetName(fbEditBox, "") && forkBoxSetWall(fbEditBox, -1);
    sfxPlay(ok ? SFX_TAP : SFX_DENY);
    return;
  }
  if (fbIn(x, y, FB_X + L.btnW + 12, L.rowY, FB_W - L.btnW - 12, FB_BTN_H + UI_CHUNK_SHADOW)) {
    fbView = FBV_BOX;
    sfxPlay(SFX_TAP);
  }
}

static void fbTapFind(int16_t x, int16_t y) {
  const FbFindLayout L = forkBoxFindLayout();
  if (fbIn(x, y, L.clrX, L.clrY, L.clrW, L.clrH + UI_CHUNK_SHADOW)) {
    forkBoxSetFilter("", 0, false, false, 1, MAX_LEVEL);
    sfxPlay(SFX_TAP);
    return;
  }
  if (fbIn(x, y, FB_X, L.fieldY, FB_W, L.fieldH + UI_CHUNK_SHADOW)) {
    fbOpenKb(2, fbQuery);
    sfxPlay(SFX_TAP);
    return;
  }
  for (int t = 0; t < TYPE_COUNT; t++) {
    int bx, by, bw, bh;
    uiFbChipRect(t, &bx, &by, &bw, &bh);
    if (!fbIn(x, y, bx - 4, by - 4, bw + 8, bh + 8)) continue;
    fbTypes ^= 1u << t;
    fbFindPage = 0;
    sfxPlay(SFX_TAP);
    return;
  }
  if (fbIn(x, y, FB_X, L.togY, L.togW, L.togH + UI_CHUNK_SHADOW)) {
    fbShiny = !fbShiny; fbFindPage = 0; sfxPlay(SFX_TAP); return;
  }
  if (fbIn(x, y, FB_X + L.togW + 12, L.togY, L.togW, L.togH + UI_CHUNK_SHADOW)) {
    fbLegend = !fbLegend; fbFindPage = 0; sfxPlay(SFX_TAP); return;
  }
  if (fbIn(x, y, FB_X, L.lvY - 8, FB_W, 56)) {
    // the nearer thumb moves to the finger
    int lv = 1 + (int)((long)(x - L.trackX) * (MAX_LEVEL - 1) / L.trackW + 0);
    if (lv < 1) lv = 1;
    if (lv > MAX_LEVEL) lv = MAX_LEVEL;
    if (abs(lv - fbLvLo) <= abs(lv - fbLvHi) && !(lv > fbLvHi)) fbLvLo = (uint8_t)lv;
    else if (lv < fbLvLo) fbLvLo = (uint8_t)lv;
    else fbLvHi = (uint8_t)lv;
    fbFindPage = 0;
    sfxPlay(SFX_TAP);
    return;
  }
  const uint16_t n = forkBoxHits();
  for (uint16_t k = 0; k < n; k++) {
    int bx, by, bw, bh;
    if (!uiFbHitRow(k, &bx, &by, &bw, &bh)) continue;
    if (!fbIn(x, y, bx, by - 3, bw, bh + UI_CHUNK_SHADOW + 6)) continue;
    const uint16_t h = fbHits[k];
    sfxPlay(SFX_TAP);
    if (h & FB_HIT_PARTY) {
      if (fbMode == FBM_TRADE) { fbGoBox(FB_PARTY_BOX); fbSelect(false, h & 0xFF); fbView = FBV_BOX; }
      else { fbClose(); partyDetail = (uint8_t)((h & 0xFF) + 1); }   // its sheet on the party
      return;
    }
    fbGoBox(h / FB_PER);
    fbSelect(true, h);
    fbView = FBV_BOX;
    return;
  }
}

void forkBoxTap(int16_t x, int16_t y) {
  if (kbOpen) { keyboardTap(x, y); return; }
  switch (fbView) {
    case FBV_LIST: fbTapList(x, y); break;
    case FBV_MOVE: fbTapMove(x, y); break;
    case FBV_EDIT: fbTapEdit(x, y); break;
    case FBV_FIND: fbTapFind(x, y); break;
    default:       fbTapBox(x, y); break;
  }
}

// Back, one level: the keyboard, a view, then out of the box.
void forkBoxBack() {
  if (kbOpen) { kbOpen = false; fbKbFor = 0; return; }
  if (fbView == FBV_EDIT && fbEditBox != (uint8_t)fbBox) { fbView = FBV_LIST; return; }
  if (fbView != FBV_BOX) { fbView = FBV_BOX; return; }
  fbClose();
}
// A horizontal swipe on a box is the next or the previous box.
void forkBoxSwipe(int dir) {
  if (kbOpen || fbView != FBV_BOX) return;
  fbGoBox(fbBox - dir);   // the content follows the finger
  sfxPlay(SFX_TAP);
  uiHaptic(HAPTIC_TICK);
}
// A hold on a box's tile, or on the box's own name, edits it.
bool forkBoxHold(int16_t x, int16_t y) {
  if (kbOpen || fbMode == FBM_TRADE) return false;
  if (fbView == FBV_LIST) {
    for (int k = 0; k < fbListTotal(); k++) {
      int bx, by, bw, bh;
      if (!uiFbTileRect(k, &bx, &by, &bw, &bh) || !fbIn(x, y, bx, by, bw, bh)) continue;
      const int b = fbListBox(k);
      if (b < 0) return false;
      fbEditBox = (uint8_t)b;
      fbView = FBV_EDIT;
      sfxPlay(SFX_TAP);
      uiHaptic(HAPTIC_CONFIRM);
      return true;
    }
  }
  return false;
}
// The trade room's "choose what to offer": this screen, picking.
void forkBoxOpenForTrade() {
  fbMode = FBM_TRADE;
  fbView = FBV_BOX;
  fbSelOn = false;
  boxSwapFrom = 0;
  boxSel = 0;
  boxDetail = 0;
  fbBox = party.count() ? FB_PARTY_BOX : 0;
  // The room's screen steps aside while the box is up -- every input path asks
  // lanOpen before the party -- and comes back on close. The room itself is
  // polled every loop whatever is on screen (loop(), forkPvpPoll()).
  lanOpen = false;
  partyOpen = true;
  boxOpen = true;
}
// For the tests: where things are, and a clean start.
void forkBoxReset() {
  fbView = FBV_BOX; fbMode = FBM_BROWSE; fbBox = 0; fbSort = BSORT_SLOT;
  fbListPage = fbMovePage = fbFindPage = 0; fbSelOn = false; fbKbFor = 0; fbToast[0] = 0;
  forkBoxSetFilter("", 0, false, false, 1, MAX_LEVEL);
}
void forkBoxSelectForTest(uint16_t slot) { fbSelect(true, slot); }
bool forkBoxSelected(uint16_t *slot) {
  if (!fbSelMon()) return false;
  if (slot) *slot = fbSelSlot;
  return true;
}
void forkBoxGo(uint8_t view, int box) {
  fbView = view;
  fbGoBox(box);
  if (view == FBV_EDIT && box >= 0) fbEditBox = (uint8_t)box;
}
// The trade picker as the shot shows it: picking, and FB_PARTY_BOX reachable.
void forkBoxTradeForTest() { fbMode = FBM_TRADE; }
// The header's arrows: dir -1 the previous box, 1 the next.
void uiFbArrowRect(int dir, int *x, int *y, int *w, int *h) {
  const FbBoxLayout L = forkBoxLayout();
  *x = dir < 0 ? L.prevX : L.nextX; *y = L.hdrY; *w = L.arrowW; *h = L.hdrH;
}
// The trade picker is up: the room shows this phone as busy, as the team picker does.
bool forkBoxPicking() { return fbMode == FBM_TRADE && partyOpen && boxOpen; }
