// ANDROID FORK: held items on screen (fork_held.h). Included at the end of the
// sketch, after fork_cardui.h.
//
// Three places, phone only (forkFeatures() and the tall canvas):
//   - a HELD chip right of a party or box creature's thumbnail on its sheet,
//     mirroring the ORIGIN chip on the left;
//   - a HELD row under the live pet's four moves on its card;
//   - the PICKER both open: what the creature holds, TAKE BACK, and every item
//     in the bag with what it does (the Den's own line for that effect).
// Each draw and its tap read one rect function, which the tests read too.
#pragma once

struct HeldPickState {
  uint32_t key = 0;
  int16_t dex = 0;
  char name[12] = "";
  uint8_t page = 0;
};
static HeldPickState gHeldPick;
bool heldPickOpen = false;

// What an item does, in the current language: the Den's line for its effect,
// except the two that work differently held (or exist only held).
static void heldFxText(uint8_t item, char *b, size_t n) {
  b[0] = 0;
  if (!heldValid(item)) return;
  const HeldItem &h = HELD_TBL[item];
  if (h.fx == FX_QUICK) snprintf(b, n, "%s", FT(FS_HELD_FX_CLAW));
  else if (h.fx == FX_LUM) snprintf(b, n, "%s", FT(FS_HELD_FX_LUM));
  else dnFxText(h.fx, h.param, b, n);
}

void heldPickOpenFor(uint32_t key, int16_t dex, const char *name) {
  if (!forkFeatures() || !key || dex < 1 || dex > DEX_COUNT) return;
  gHeldPick = HeldPickState();
  gHeldPick.key = key;
  gHeldPick.dex = dex;
  snprintf(gHeldPick.name, sizeof(gHeldPick.name), "%s", name && name[0] ? name : DEX_TBL[dex].name);
  heldPickOpen = true;
}
void heldPickClose() { heldPickOpen = false; }

// --- the picker's layout ---------------------------------------------------------

#define HP_ROW_H 96
#define HP_ROW_GAP 12
#define HP_TOP 170
#define HP_FOOT 150   // the page buttons and the margin under them

// Row r of the list: TAKE BACK first while it holds something, then the bag.
static uint8_t heldPickRows() {
  return (uint8_t)(heldKinds() + (heldOf(gHeldPick.key, gHeldPick.dex) ? 1 : 0));
}
static uint8_t heldPickItemAt(uint8_t r) {   // HELD_NONE for TAKE BACK
  if (heldOf(gHeldPick.key, gHeldPick.dex)) {
    if (r == 0) return HELD_NONE;
    r--;
  }
  return heldKindAt(r);
}
uint8_t uiHeldPickPerPage() {
  const int per = (gPanelH - HP_TOP - HP_FOOT) / (HP_ROW_H + HP_ROW_GAP);
  return (uint8_t)(per < 1 ? 1 : per);
}
uint8_t uiHeldPickPages() {
  const uint8_t n = heldPickRows(), per = uiHeldPickPerPage();
  return n ? (uint8_t)((n + per - 1) / per) : 1;
}
// For draw, tap and the tests: row i of the page on screen.
void uiHeldPickRowRect(int i, int *x, int *y, int *w, int *h) {
  *x = 20; *w = 466 - 40; *h = HP_ROW_H;
  *y = HP_TOP + i * (HP_ROW_H + HP_ROW_GAP);
}
// The page buttons, left (-1) and right (+1).
void uiHeldPickPageRect(int dir, int *x, int *y, int *w, int *h) {
  *w = 110; *h = UI_TAP_FINGER;
  *y = gPanelH - HP_FOOT + 20;
  *x = dir < 0 ? 40 : 466 - 40 - *w;
}
// For the tests: the list's row on this page that offers `item` (HELD_NONE:
// TAKE BACK), or -1.
int uiHeldPickRowOf(uint8_t item) {
  const uint8_t per = uiHeldPickPerPage(), n = heldPickRows();
  for (uint8_t i = 0; i < per; i++) {
    const uint8_t r = (uint8_t)(gHeldPick.page * per + i);
    if (r >= n) break;
    if (heldPickItemAt(r) == item) return i;
  }
  return -1;
}
uint8_t uiHeldPickPage() { return gHeldPick.page; }

void renderHeldPick() {
  uiPanelBg();
  if (gHeldPick.page >= uiHeldPickPages()) gHeldPick.page = 0;
  const char *title = FT(FS_HELD_TITLE);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(title) * 9, 60);
  gfx->print(title);
  // whose, and what it holds now
  const uint8_t now = heldOf(gHeldPick.key, gHeldPick.dex);
  char sub[48];
  if (now) snprintf(sub, sizeof(sub), FT(FS_HELD_HOLDS_FMT), gHeldPick.name, heldName(now));
  else snprintf(sub, sizeof(sub), FT(FS_HELD_HOLDS_NONE_FMT), gHeldPick.name);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(sub) * 6, 110);
  gfx->print(sub);

  const uint8_t n = heldPickRows(), per = uiHeldPickPerPage();
  if (!heldKinds()) {   // nothing to give: where items come from
    const char *l1 = FT(FS_HELD_EMPTY_1), *l2 = FT(FS_HELD_EMPTY_2);
    const int y = now ? HP_TOP + HP_ROW_H + HP_ROW_GAP + 30 : gPanelH / 2 - 30;
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(l1) * 6, y);
    gfx->print(l1);
    gfx->setCursor(CX - (int)strlen(l2) * 6, y + 28);
    gfx->print(l2);
  }
  for (uint8_t i = 0; i < per; i++) {
    const uint8_t r = (uint8_t)(gHeldPick.page * per + i);
    if (r >= n) break;
    int x, y, w, h;
    uiHeldPickRowRect(i, &x, &y, &w, &h);
    const uint8_t it = heldPickItemAt(r);
    if (!it) {   // TAKE BACK
      uiChunkyBox(x, y, w, h, 18, UI_TRACK, false);
      const char *t = FT(FS_HELD_TAKE);
      gfx->setTextColor(UI_INK);
      gfx->setTextSize(3);
      gfx->setCursor(x + (w - (int)strlen(t) * 18) / 2, y + (h - 24) / 2);
      gfx->print(t);
      continue;
    }
    uiChunkyBox(x, y, w, h, 18, UI_WHITE, false);
    int tx = x + 18;
    if (forkDrawIcon(HELD_TBL[it].icon, x + 18 + 30, y + h / 2, 60)) tx += 72;
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(3);
    gfx->setCursor(tx, y + 16);
    gfx->print(HELD_TBL[it].name);
    char cnt[8];
    snprintf(cnt, sizeof(cnt), "x%u", (unsigned)heldOwned(it));
    gfx->setTextSize(2);
    gfx->setCursor(x + w - 18 - (int)strlen(cnt) * 12, y + 20);
    gfx->print(cnt);
    char fx[48];
    heldFxText(it, fx, sizeof(fx));
    gfx->setTextColor(UI_INK_SOFT);   // the Den's lines run long: the tiny font
    while (strlen(fx) > 1 && tx + uiTinyW(fx) > x + w - 12) fx[strlen(fx) - 1] = 0;
    uiTinyAt(tx, y + h - 34, fx);
  }
  const uint8_t pages = uiHeldPickPages();
  if (pages > 1) {
    for (int d = -1; d <= 1; d += 2) {
      int x, y, w, h;
      uiHeldPickPageRect(d, &x, &y, &w, &h);
      uiChunkyBox(x, y, w, h, 18, UI_WHITE, false);
      gfx->setTextColor(UI_INK);
      gfx->setTextSize(4);
      gfx->setCursor(x + w / 2 - 12, y + h / 2 - 16);
      gfx->print(d < 0 ? "<" : ">");
    }
    char pg[12];
    snprintf(pg, sizeof(pg), "%u/%u", gHeldPick.page + 1, pages);
    int x, y, w, h;
    uiHeldPickPageRect(-1, &x, &y, &w, &h);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(3);
    gfx->setCursor(CX - (int)strlen(pg) * 9, y + h / 2 - 12);
    gfx->print(pg);
  }
  gfx->flush();
}

void heldPickTap(int16_t px, int16_t py) {
  const uint8_t n = heldPickRows(), per = uiHeldPickPerPage(), pages = uiHeldPickPages();
  if (pages > 1) {
    for (int d = -1; d <= 1; d += 2) {
      int x, y, w, h;
      uiHeldPickPageRect(d, &x, &y, &w, &h);
      if (px < x || px > x + w || py < y || py > y + h) continue;
      sfxPlay(SFX_TAP);
      gHeldPick.page = (uint8_t)((gHeldPick.page + pages + d) % pages);
      return;
    }
  }
  for (uint8_t i = 0; i < per; i++) {
    const uint8_t r = (uint8_t)(gHeldPick.page * per + i);
    if (r >= n) break;
    int x, y, w, h;
    uiHeldPickRowRect(i, &x, &y, &w, &h);
    if (px < x || px > x + w || py < y || py > y + h + HP_ROW_GAP) continue;
    if (heldGive(gHeldPick.key, gHeldPick.dex, heldPickItemAt(r))) {
      sfxPlay(SFX_TAP);
      heldPickClose();
    } else {
      sfxPlay(SFX_DENY);
    }
    return;
  }
}

// --- the HELD chip on a party or box creature's sheet ----------------------------

static bool sheetHeld(const PartyMon &m, int *x, int *y, int *w, int *h) {
  const MonSheetLayout L = monSheetLayout();
  if (!forkFeatures() || !L.tall || L.thumbScale < 3 || m.empty()) return false;
  *w = 112; *h = 120; *x = 466 - 20 - *w; *y = L.thumbCy - *h / 2;
  return true;
}
bool uiSheetHeldRect(const PartyMon &m, int *x, int *y, int *w, int *h) { return sheetHeld(m, x, y, w, h); }

// The chip's face: HELD over the item's icon and name, or over a plus.
static void drawHeldChip(int x, int y, int w, int h, uint8_t item) {
  uiChunkyBox(x, y, w, h, 14, item ? UI_WHITE : UI_TRACK, false);
  gfx->setTextColor(UI_INK);
  const char *lab = FT(FS_HELD);
  uiTinyAt(x + (w - uiTinyW(lab)) / 2, y + 10, lab);
  if (!item) {
    gfx->fillRect(x + w / 2 - 14, y + h / 2 - 2, 28, 5, UI_INK);
    gfx->fillRect(x + w / 2 - 2, y + h / 2 - 14, 5, 28, UI_INK);
    return;
  }
  if (!forkDrawIcon(HELD_TBL[item].icon, x + w / 2, y + h / 2, 48)) {
    // no icon pack: the item's initial, large
    char c[2] = { HELD_TBL[item].name[0], 0 };
    gfx->setTextSize(4);
    gfx->setCursor(x + w / 2 - 12, y + h / 2 - 16);
    gfx->print(c);
  }
  char nm[16];
  snprintf(nm, sizeof(nm), "%s", HELD_TBL[item].name);
  while (uiTinyW(nm) > w - 12 && strlen(nm) > 1) nm[strlen(nm) - 1] = 0;
  uiTinyAt(x + (w - uiTinyW(nm)) / 2, y + h - 22, nm);
}

void drawSheetHeld(const PartyMon &m) {
  int x, y, w, h;
  if (!sheetHeld(m, &x, &y, &w, &h)) return;
  drawHeldChip(x, y, w, h, heldOfMon(m));
}
bool monSheetHeldTap(const PartyMon &m, int16_t px, int16_t py) {
  int x, y, w, h;
  if (!sheetHeld(m, &x, &y, &w, &h)) return false;
  if (px < x || px > x + w || py < y || py > y + h) return false;
  sfxPlay(SFX_TAP);
  heldPickOpenFor(monKey(m), m.dex, m.nick[0] ? m.nick : DEX_TBL[m.dex].name);
  return true;
}

// --- the HELD row under the live pet's moves on its card ---------------------------

void uiCardHeldRect(int *x, int *y, int *w, int *h) { uiCardMoveRowRect(MOVE_SLOTS, x, y, w, h); }
bool cardHeldShown() { return forkFeatures() && !pet.isEgg(); }

void drawCardHeldRow() {
  if (!cardHeldShown()) return;
  int x, y, w, h;
  uiCardHeldRect(&x, &y, &w, &h);
  const uint8_t it = heldOfPet(pet);
  uiChunkyBox(x, y, w, h, 18, it ? UI_WHITE : UI_TRACK, false);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  const char *lab = FT(FS_HELD);
  gfx->setCursor(x + 18, y + (h - 16) / 2);
  gfx->print(lab);
  int tx = x + 18 + (int)strlen(lab) * 12 + 16;
  if (it && forkDrawIcon(HELD_TBL[it].icon, tx + 24, y + h / 2, 48)) tx += 60;
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  const char *nm = it ? HELD_TBL[it].name : FT(FS_HELD_GIVE);
  gfx->setCursor(tx, y + (h - 24) / 2);
  gfx->print(nm);
}
// A tap at the card page's own (x, ly): true when it was the row.
bool cardHeldTap(int x, int ly) {
  if (!cardHeldShown()) return false;
  int rx, ry, rw, rh;
  uiCardHeldRect(&rx, &ry, &rw, &rh);
  if (x < rx || x > rx + rw || ly < ry || ly > ry + rh) return false;
  sfxPlay(SFX_TAP);
  heldPickOpenFor(forkCreatureKey(pet), pet.speciesId, pet.nick[0] ? pet.nick : DEX_TBL[pet.speciesId].name);
  return true;
}

// --- the Mart's counter: today's held item, its last shop row --------------------

bool shopHeldRow(uint8_t row) { return forkFeatures() && bagShop == 3 && row == FORK_SHOP_ROWS; }
uint8_t shopHeldItem() { return heldOfDay(townDayOf(pet)); }

void drawShopHeldRow(int rx, int y, int rw, int rh, bool tall) {
  const uint8_t it = shopHeldItem();
  const uint16_t price = HELD_TBL[it].price;
  const bool can = forkData.st.coins >= price;
  uiBoxDraw(rx, y, rw, rh, 10, can ? C565(0xe6, 0xf2, 0xff) : UI_TRACK);
  const int ts = tall ? 3 : 2;
  const int ix = forkBagIcon(HELD_TBL[it].icon, rx, y, rh, tall);
  gfx->setTextColor(can ? UI_INK : 0x8410);
  gfx->setTextSize(ts);
  gfx->setCursor(rx + 16 + ix, y + (rh - 8 * ts) / 2 - (tall ? 10 : 0));
  gfx->print(HELD_TBL[it].name);
  if (tall) {   // a held item, and how many are carried
    char sub[32];
    snprintf(sub, sizeof(sub), FT(FS_HELD_SHOP_FMT), (unsigned)heldOwned(it));
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(2);
    gfx->setCursor(rx + 16 + ix, y + rh / 2 + 10);
    gfx->print(sub);
  }
  char r[8];
  snprintf(r, sizeof(r), "%u", (unsigned)price);
  const int rw2 = (int)strlen(r) * 6 * ts;
  gfx->setTextColor(can ? UI_INK : 0x8410);
  gfx->setTextSize(ts);
  gfx->setCursor(rx + rw - 16 - rw2, y + (rh - 8 * ts) / 2);
  gfx->print(r);
  const int cr = 4 * ts;
  gfx->fillCircle(rx + rw - 16 - rw2 - cr - 6, y + rh / 2, cr, UI_BAR_WARN);
  gfx->drawCircle(rx + rw - 16 - rw2 - cr - 6, y + rh / 2, cr, UI_INK);
}

void shopHeldTap() {
  const uint8_t it = shopHeldItem();
  const uint8_t r = heldBuy(it);
  if (r == FORK_BUY_OK) {
    sfxPlay(SFX_TAP);
    townMartBought(pet, false);
    char b[32];
    snprintf(b, sizeof(b), "%s x%u", HELD_TBL[it].name, (unsigned)heldOwned(it));
    bagSay("%s", b);
    return;
  }
  sfxPlay(SFX_DENY);
  bagSay("%s", FT(r == FORK_BUY_FULL ? FS_SHOP_FULL : FS_NO_COINS));
}
