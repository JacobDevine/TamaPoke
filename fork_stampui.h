// ANDROID FORK: the Town's STAMP CARD (android/TOWN_PLAN.md, phase 6). Included
// by TamaPoke.ino after fork_townui.h, whose drawing helpers and tap table it
// shares: a frame here registers its stamps with twHit(), and a test aims with
// uiTownHit(TWH_STAMP, i, ...), the same table the frame drew.
//
// Phone-only: the PLAYER tab's third pill (PLAYER | MEDALS | STAMPS), and the
// stamp count on the town map's plate. The rules are fork_town.h's; this only
// shows townStampOf() and townStampProgress(), never a copy of either.

#define STAMP_SEL_NONE 0xFF
static_assert(TOWN_STAMPS + TOWN_PLACES <= TW_HITS_MAX, "every stamp and hat needs a row in the tap table");
static uint8_t stampSel = STAMP_SEL_NONE;   // a stamp (0..15) or a row's hat (16 + place), for the line

void stampsShow() {
  uiTileGo(tileOfScr(SCR_MEDALS));   // shuts every other stop, as a tab does
  medalsOpen = false;
  stampsOpen = true;
  stampSel = STAMP_SEL_NONE;
}

// Where the card's rows go, so the frame and the tests agree.
struct StampLayout { int titleY, hintY, rowY0, rowH, rowGap, disc, discGap, discX0, hatX, hatW, lineY; };
static StampLayout stampLayout() {
  StampLayout L;
  L.titleY = uiSubTabsBot() + 4;
  L.hintY = L.titleY + 36;
  L.rowY0 = L.hintY + 30;
  L.rowGap = 10;
  // A row: the place's name over four stamps and the hat. As tall as fits
  // above the line and the medal, at most 126.
  L.rowH = (uiTabBarTop() - 108 - L.rowY0 - 3 * L.rowGap) / TOWN_PLACES;
  if (L.rowH > 126) L.rowH = 126;
  L.lineY = L.rowY0 + TOWN_PLACES * L.rowH + 3 * L.rowGap + 28;   // the stamp's line, then the medal
  L.disc = L.rowH - 50;
  if (L.disc > 76) L.disc = 76;
  if (L.disc < 44) L.disc = 44;
  L.discGap = 10;
  L.discX0 = 28;
  L.hatX = L.discX0 + 4 * L.disc + 3 * L.discGap + 14;
  L.hatW = 454 - 14 - L.hatX;
  return L;
}

// A stamp's emblem in colour c, centred on (cx, cy), about r across.
static void stampEmblem(uint8_t i, int cx, int cy, int r, uint16_t c, bool earned) {
  switch (TOWN_STAMP_DEF[i].kind) {
    case TOWN_STK_VISITS:   // a little house
      gfx->fillTriangle(cx - r, cy - r / 6, cx + r, cy - r / 6, cx, cy - r, c);
      gfx->fillRect(cx - r * 3 / 4, cy - r / 6, r * 3 / 2, r, c);
      break;
    case TOWN_STK_BUYS:     // a coin
      gfx->fillCircle(cx, cy - r / 4, r * 3 / 4, c);
      gfx->drawCircle(cx, cy - r / 4, r / 2, earned ? TW_YELLOW : UI_TRACK);
      break;
    case TOWN_STK_DEALS: {  // a price tag with %
      gfx->fillRoundRect(cx - r, cy - r, 2 * r, r + r / 2, 6, c);
      gfx->setTextSize(2);
      gfx->setTextColor(earned ? placeColor(TOWN_MART) : UI_WHITE);
      gfx->setCursor(cx - 6, cy - r / 2 - 6);
      gfx->print("%");
      break;
    }
    case TOWN_STK_TREATS:
      twCake(cx, cy - r / 4, r * 3 / 4, earned ? TW_PINK_DK : c);
      break;
    case TOWN_STK_FLAVORS:  // five dots, one a flavour
      for (uint8_t f = 0; f < FLAVOR_COUNT; f++) {
        const int a = f * 72 - 90;
        const int dx = (int)(cosf(a * 3.14159f / 180) * r * 2 / 3), dy = (int)(sinf(a * 3.14159f / 180) * r * 2 / 3);
        gfx->fillCircle(cx + dx, cy - r / 4 + dy, r / 4 + 1, earned ? flavorColor(f) : c);
        if (earned) gfx->drawCircle(cx + dx, cy - r / 4 + dy, r / 4 + 1, TW_INK);
      }
      break;
    case TOWN_STK_FETCHES:  // a ball
      gfx->fillCircle(cx, cy - r / 4, r * 2 / 3, c);
      gfx->fillRect(cx - r * 2 / 3, cy - r / 4 - 1, r * 4 / 3, 3, earned ? placeColor(TOWN_PARK) : UI_TRACK);
      break;
    case TOWN_STK_MET: {    // a paw
      gfx->fillCircle(cx, cy, r / 2, c);
      for (int k = -1; k <= 1; k++) gfx->fillCircle(cx + k * r / 2, cy - r * 2 / 3 + (k ? r / 6 : 0), r / 4, c);
      break;
    }
    case TOWN_STK_CURES:
      twHeart(cx, cy - r / 4, r * 2 / 3, c);
      break;
  }
}

static void drawStamp(uint8_t i, int x, int y, int d) {
  const bool earned = townStampOf(gTown, i);
  const uint8_t place = i / TOWN_STAMP_ROW;
  const int r = d / 2, cx = x + r, cy = y + r;
  if (earned) {
    gfx->fillCircle(cx, cy, r, placeColor(place));
    gfx->drawCircle(cx, cy, r - 5, UI_WHITE);
    gfx->drawCircle(cx, cy, r - 6, UI_WHITE);
  } else {
    gfx->fillCircle(cx, cy, r, UI_WHITE);
    for (int a = 0; a < 360; a += 20) {   // a dashed ring: the stamp's empty place
      const float t = a * 3.14159f / 180;
      gfx->fillCircle(cx + (int)(cosf(t) * (r - 2)), cy + (int)(sinf(t) * (r - 2)), 2, UI_TRACK);
    }
  }
  const uint16_t c = earned ? UI_WHITE : UI_TRACK;
  const uint16_t need = TOWN_STAMP_DEF[i].need;
  const int er = need > 1 ? d / 5 : d / 4;   // smaller over a count, inside the ring
  stampEmblem(i, cx, need > 1 ? cy - er / 2 : cy + er / 3, er, c, earned);
  if (need > 1) {   // the count it asks for, under the emblem
    char n[8];
    snprintf(n, sizeof(n), "%u", (unsigned)need);
    gfx->setTextSize(2);
    gfx->setTextColor(earned ? UI_WHITE : UI_INK_SOFT);
    gfx->setCursor(cx - (int)strlen(n) * 6, cy + er / 2 + 4);
    gfx->print(n);
  }
  if (stampSel == i) gfx->drawCircle(cx, cy, r + 3, UI_INK), gfx->drawCircle(cx, cy, r + 4, UI_INK);
  twHit(x, y, d, d, TWH_STAMP, i);
}

void renderStamps() {
  const StampLayout L = stampLayout();
  twHitN = 0;
  twOverflow = nullptr;
  uiPanelBg();
  const uint16_t m = townStamps();

  // the title and the count
  gfx->setTextColor(UI_INK);
  btlTextAt(24, L.titleY, 3, FT(FS_STAMPS_TITLE));
  char cnt[12];
  snprintf(cnt, sizeof(cnt), "%u/%u", (unsigned)__builtin_popcount(m), (unsigned)TOWN_STAMPS);
  btlTextAt(442 - uiTextW(3, cnt), L.titleY, 3, cnt);
  gfx->setTextColor(UI_INK_SOFT);
  const char *hint = FT(FS_STAMPS_HINT);
  if (uiTextW(2, hint) > 442) twOver(hint);
  btlTextAt(CX - uiTextW(2, hint) / 2, L.hintY, 2, hint);

  // the rows: a place's name, its four stamps, its hat
  for (uint8_t place = 0; place < TOWN_PLACES; place++) {
    const int y = L.rowY0 + place * (L.rowH + L.rowGap);
    const bool full = townStampRowFull(m, place);
    uiChunkyBox(12, y, 442, L.rowH, 16, full ? TW_PEACH : UI_WHITE, false);
    gfx->setTextColor(placeColor(place));
    btlTextAt(L.discX0, y + 10, 2, placeName(place));
    const int dy = y + 36 + (L.rowH - 36 - 8 - L.disc) / 2;
    for (uint8_t k = 0; k < TOWN_STAMP_ROW; k++)
      drawStamp(place * TOWN_STAMP_ROW + k, L.discX0 + k * (L.disc + L.discGap), dy, L.disc);
    // the hat this row gives: in colour once it is given, a shadow until then
    const uint8_t hat = townStampHat(place);
    const ForkAccArt &art = FORK_ACC_ART[hat];
    int s = 6;
    while (s > 1 && (art.w * s > L.hatW - 8 || art.h * s > L.disc - 8)) s--;
    const bool got = forkAccOwned(hat);
    const int hx = L.hatX + (L.hatW - art.w * s) / 2, hy = dy + (L.disc - art.h * s) / 2;
    if (stampSel == TOWN_STAMPS + place)
      gfx->drawRoundRect(L.hatX - 2, dy - 4, L.hatW + 4, L.disc + 8, 12, UI_INK);
    drawForkAccMap(hat, hx, hy, s, !got, UI_INK_SOFT);
    twHit(L.hatX - 2, dy - 4, L.hatW + 4, L.disc + 8, TWH_STAMPHAT, place);
  }

  // the line: the chosen stamp and how far along it is, the chosen hat, or
  // the medal once the card is full
  char line[64];
  if (stampSel < TOWN_STAMPS) {
    char what[40];
    uint32_t have = 0, need = 0;
    townStampProgress(gTown, stampSel, &have, &need);
    snprintf(line, sizeof(line), "%s  %lu/%lu", townStampText(stampSel, what, sizeof(what)),
             (unsigned long)have, (unsigned long)need);
  } else if (stampSel >= TOWN_STAMPS && stampSel < TOWN_STAMPS + TOWN_PLACES) {
    const uint8_t hat = townStampHat(stampSel - TOWN_STAMPS);
    snprintf(line, sizeof(line), "%s", forkAccOwned(hat) ? forkAccName(hat) : forkAccHint(hat));
  } else {
    snprintf(line, sizeof(line), "%s", FT(m == TOWN_STAMP_ALL ? FS_STAMP_FULL : FS_STAMPS_TAP));
  }
  if (uiTextW(2, line) > 442) twOver(line);
  gfx->setTextColor(UI_INK);
  btlTextAt(CX - uiTextW(2, line) / 2, L.lineY, 2, line);
  if (gTown.stampPaid & TOWN_PAID_MEDAL) {   // the medal it gave
    const int mx = CX, my = L.lineY + 52;
    gfx->fillTriangle(mx - 16, my - 30, mx - 4, my - 30, mx - 10, my - 6, TW_RED);
    gfx->fillTriangle(mx + 4, my - 30, mx + 16, my - 30, mx + 10, my - 6, TW_BLUE);
    gfx->fillCircle(mx, my, 18, TW_INK);
    gfx->fillCircle(mx, my, 16, TW_YELLOW);
    gfx->fillCircle(mx, my, 9, TW_BUTTER);
  }
  uiChrome();
  gfx->flush();
}

void stampsTap(int16_t x, int16_t y) {
  const TwHit *h = twHitAt(x, y);
  if (!h) return;
  if (h->id == TWH_STAMP) stampSel = h->arg;
  else if (h->id == TWH_STAMPHAT) stampSel = TOWN_STAMPS + h->arg;
  else return;
  sfxPlay(SFX_TAP);
}

// For tests: the line's selection, and setting it.
uint8_t uiStampSel() { return stampSel; }
