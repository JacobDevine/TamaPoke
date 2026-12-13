// ANDROID FORK: the Town's SCREENS (android/TOWN_PLAN.md, phase 1). Included by
// TamaPoke.ino near its end, so it is part of the sketch: it draws with the
// sketch's helpers (uiChunkyBox, the pet's PMD sprite) and sees its statics.
// A separate file only so upstream's sketch and the fork's screens merge apart.
//
// Phone-only. The Town is reached from the EXPLORE tab's first pill
// (TOWN | WILD | GYMS), which exists only with forkFeatures() on a full-height
// screen, so the board and the board's shots never see any of this.
//
// The rules are all in fork_town.h; this file only shows them and turns taps
// into townGo(). Two rules keep the two from disagreeing, as in the Den:
//
//  - EVERY TAPPABLE THING IS REGISTERED WHILE IT IS DRAWN (twHit()), and a tap
//    is resolved against what the last frame drew. A test aims with
//    uiTownHit(), which reads the same table.
//  - A PLACE IS LIT ONLY IF townCanGo() SAYS SO. The header says why not, and
//    the tap asks the same function before doing anything.
//
// The outing is INSTANT (settled with the owner): townGo() runs on the tap, and
// the walk to the door is only an animation, skippable with a tap. A killed
// app loses nothing but the walk.

#include "fork_townhit.h"

#define TW_WALK_MS   1100   // the walk from the road to the door
#define TW_HITS_MAX  16
#define TW_NONE      0xFF   // townPlace: on the map

static uint8_t townPlace = TW_NONE;   // the place the pet is in, or the map
static uint8_t townWalkTo = TW_NONE;  // walking towards this place
static uint64_t townWalkFrom = 0;
static TownOuting townLast;           // what the last outing did, shown inside

// --- the tap table -----------------------------------------------------------------

struct TwHit { int16_t x, y, w, h; uint8_t id, arg; };
static TwHit twHits[TW_HITS_MAX];
static uint8_t twHitN = 0;
static void twHit(int x, int y, int w, int h, uint8_t id, uint8_t arg = 0) {
  if (twHitN >= TW_HITS_MAX) return;
  twHits[twHitN++] = { (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, id, arg };
}
static const TwHit *twHitAt(int16_t x, int16_t y) {
  for (int i = twHitN - 1; i >= 0; i--) {
    const TwHit &h = twHits[i];
    if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) return &h;
  }
  return nullptr;
}
// For tests: where the last frame drew `id` (with `arg`). False if it did not.
bool uiTownHit(uint8_t id, uint8_t arg, int *x, int *y, int *w, int *h) {
  for (uint8_t i = 0; i < twHitN; i++)
    if (twHits[i].id == id && twHits[i].arg == arg) {
      *x = twHits[i].x; *y = twHits[i].y; *w = twHits[i].w; *h = twHits[i].h;
      return true;
    }
  return false;
}
// For tests: which place the pet is in (TW_NONE on the map), and whether it walks.
uint8_t uiTownPlace() { return townPlace; }
bool uiTownWalking() { return townWalkTo != TW_NONE; }
const TownOuting &uiTownLast() { return townLast; }

// --- opening and leaving ---------------------------------------------------------------

// The TOWN pill. A top-level screen of the Explore tab, like WILD and GYMS, so it
// closes the others rather than stacking on them (uiTileGo() closes it back).
void townOpenMap() {
  uiTileGo(uiTileNamed("explore"));
  exploreOpen = false;
  townOpen = true;
  townPlace = TW_NONE;
  townWalkTo = TW_NONE;
}
// For --shot and tests: straight into `place`, as if walked there.
void townShowPlace(uint8_t place) {
  townOpenMap();
  if (place >= TOWN_PLACES) return;
  TownOuting o;
  if (!townGo(pet, place, &o)) { o = TownOuting(); o.place = place; o.like = townLikeOf(pet, place); }
  townLast = o;
  townPlace = place;
}
// Down / Back: out of a place to the map, and from the map to the pet, as WILD does.
void townBack() {
  if (townWalkTo != TW_NONE) { townWalkTo = TW_NONE; return; }   // the walk is cut short: stay on the map
  if (townPlace != TW_NONE) { townPlace = TW_NONE; sfxPlay(SFX_TAP); return; }
  uiTileGo(TILE_PET);
}
// Is the map showing (the pills are drawn only there; a place is a level deeper).
bool townOnMap() { return townOpen && townPlace == TW_NONE; }

// --- drawing helpers ----------------------------------------------------------------------
//
// The buildings are drawn in a 170 x 180 design space (the approved mockup's)
// and scaled by k/100 onto the canvas, so one function draws a building at any
// size and the map's layout only decides where and how big.

#define TW_INK      UI_INK
#define TW_SKY      C565(143, 203, 238)
#define TW_HILL     C565(159, 213, 138)
#define TW_GRASS    C565(140, 203, 110)
#define TW_GRASS_DK C565(94, 158, 78)
#define TW_ROAD     C565(232, 217, 181)
#define TW_ROAD_DK  C565(205, 185, 142)
#define TW_CREAM    C565(255, 246, 228)
#define TW_GLASS    C565(203, 233, 248)
#define TW_GLASS_DK C565(159, 208, 238)
#define TW_BLUE     C565(62, 123, 214)
#define TW_BLUE_DK  C565(45, 95, 174)
#define TW_PINK     C565(240, 106, 154)
#define TW_PINK_DK  C565(210, 79, 128)
#define TW_RED      C565(224, 64, 42)
#define TW_RED_DK   C565(184, 48, 30)
#define TW_GREEN    C565(62, 154, 74)
#define TW_GREEN_LT C565(79, 174, 90)
#define TW_WOOD     C565(138, 90, 52)
#define TW_WOOD_LT  C565(201, 138, 75)
#define TW_BRICK    C565(217, 199, 164)
#define TW_YELLOW   C565(244, 197, 66)
#define TW_BUTTER   C565(255, 224, 138)
#define TW_STONE    C565(201, 194, 180)
#define TW_WATER    C565(126, 200, 240)
#define TW_PEACH    C565(255, 233, 214)
#define TW_SLATE    C565(107, 122, 153)

static inline int twMin(int a, int b) { return a < b ? a : b; }
static int twX0, twY0, twK;   // the building being drawn: origin and scale (percent)
static inline int twx(int v) { return twX0 + v * twK / 100; }
static inline int twy(int v) { return twY0 + v * twK / 100; }
static inline int tws(int v) { const int s = v * twK / 100; return s < 1 ? 1 : s; }
static inline int twLine() { return tws(3); }

// A filled rectangle with the ink outline, in design units.
static void twRect(int x, int y, int w, int h, uint16_t fill, int r = 0) {
  const int X = twx(x), Y = twy(y), W = tws(w), H = tws(h), L = twLine(), R = tws(r);
  gfx->fillRoundRect(X - L / 2, Y - L / 2, W + L, H + L, R + L / 2, TW_INK);
  gfx->fillRoundRect(X + L - L / 2, Y + L - L / 2, W - L, H - L, R > L ? R - L / 2 : 0, fill);
}
static void twFill(int x, int y, int w, int h, uint16_t fill, int r = 0) {
  gfx->fillRoundRect(twx(x), twy(y), tws(w), tws(h), tws(r), fill);
}
static void twDisc(int cx, int cy, int r, uint16_t fill, bool line = true) {
  if (line) gfx->fillCircle(twx(cx), twy(cy), tws(r) + twLine() * 2 / 3, TW_INK);
  gfx->fillCircle(twx(cx), twy(cy), tws(r), fill);
}
// A thick line: the stub draws one pixel, so step it across the width.
static void twThick(int x0, int y0, int x1, int y1, int w, uint16_t c) {
  const int W = tws(w);
  const int dx = abs(x1 - x0), dy = abs(y1 - y0);
  for (int o = -W / 2; o <= W / 2; o++) {
    if (dx >= dy) gfx->drawLine(twx(x0), twy(y0) + o, twx(x1), twy(y1) + o, c);
    else gfx->drawLine(twx(x0) + o, twy(y0), twx(x1) + o, twy(y1), c);
  }
}
// A roof: the triangle filled, its edges inked.
static void twTri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t fill) {
  gfx->fillTriangle(twx(x0), twy(y0), twx(x1), twy(y1), twx(x2), twy(y2), fill);
  twThick(x0, y0, x1, y1, 3, TW_INK);
  twThick(x1, y1, x2, y2, 3, TW_INK);
  twThick(x2, y2, x0, y0, 3, TW_INK);
}
static void twQuad(int x0, int y0, int x1, int y1, int x2, int y2, int x3, int y3, uint16_t fill) {
  gfx->fillTriangle(twx(x0), twy(y0), twx(x1), twy(y1), twx(x2), twy(y2), fill);
  gfx->fillTriangle(twx(x0), twy(y0), twx(x2), twy(y2), twx(x3), twy(y3), fill);
  twThick(x0, y0, x1, y1, 3, TW_INK);
  twThick(x1, y1, x2, y2, 3, TW_INK);
  twThick(x2, y2, x3, y3, 3, TW_INK);
  twThick(x3, y3, x0, y0, 3, TW_INK);
}
// A sign: a white board with the place's name, as wide as the name needs.
static void twSign(int cx, int y, int h, uint16_t board, uint16_t ink, const char *t) {
  const int ts = 2;
  int w = uiTextW(ts, t) + tws(18);
  const int minW = tws(56);
  if (w < minW) w = minW;
  const int X = twx(cx) - w / 2, Y = twy(y), H = tws(h), L = twLine();
  gfx->fillRoundRect(X - L, Y - L, w + 2 * L, H + 2 * L, tws(7) + L, TW_INK);
  gfx->fillRoundRect(X, Y, w, H, tws(7), board);
  gfx->setTextSize(ts);
  gfx->setTextColor(ink);
  gfx->setCursor(twx(cx) - (int)strlen(t) * 3 * ts, Y + (H - 8 * ts) / 2);
  gfx->print(t);
}
// A striped awning with a scalloped edge.
static void twAwning(int x0, int x1, int y, int h, uint16_t a, uint16_t b, int n) {
  const int w = (x1 - x0) / n;
  for (int i = 0; i < n; i++) {
    const int cx = x0 + i * w + w / 2;
    gfx->fillCircle(twx(cx), twy(y + h), tws(w / 2) + twLine() / 2, TW_INK);
  }
  for (int i = 0; i < n; i++) {
    const uint16_t c = (i % 2) ? b : a;
    const int cx = x0 + i * w + w / 2;
    gfx->fillCircle(twx(cx), twy(y + h), tws(w / 2) - 1, c);
    twFill(x0 + i * w, y, i == n - 1 ? x1 - (x0 + i * w) : w + 1, h, c);   // the last reaches x1
  }
  twThick(x0, y, x1, y, 3, TW_INK);
  twThick(x0, y, x0, y + h, 3, TW_INK);
  twThick(x1, y, x1, y + h, 3, TW_INK);
}
// A window with a cross bar.
static void twWindow(int x, int y, int w, int h) {
  twRect(x, y, w, h, TW_GLASS, 3);
  twThick(x + w / 2, y, x + w / 2, y + h, 2, TW_INK);
}
// A ball at (cx, cy), r its inside radius: outlined, `top` coloured above the
// middle and white below, then a band of `band` rows and the button. The top
// is a fan of triangles reaching under the outline, which is drawn again over
// its edge: triangles are drawn at the screen's own resolution where a row by
// row half disc steps at the game's, and a square top would poke past the
// outline at its corners.
static void twBallAt(int cx, int cy, int r, uint16_t top, int band, int button) {
  gfx->fillCircle(cx, cy, r + 2, TW_INK);
  gfx->fillCircle(cx, cy, r, UI_WHITE);
  const int N = 16;
  const float R = (float)(r + 1);
  int px = cx + (int)lroundf(R), py = cy;
  for (int i = 1; i <= N; i++) {
    const float a = 3.14159265f * (float)i / (float)N;
    const int qx = cx + (int)lroundf(R * cosf(a)), qy = cy - (int)lroundf(R * sinf(a));
    gfx->fillTriangle(cx, cy, px, py, qx, qy, top);
    px = qx; py = qy;
  }
  // twice each: the two rings meet half covered, and once lets the top show
  for (int k = 0; k < 2; k++) {
    gfx->drawCircle(cx, cy, r + 1, TW_INK);
    gfx->drawCircle(cx, cy, r + 2, TW_INK);
  }
  if (band > 0) gfx->fillRect(cx - r, cy - band / 2, 2 * r + 1, band, TW_INK);
  gfx->fillCircle(cx, cy, button, TW_INK);
  if (button > 2) gfx->fillCircle(cx, cy, button - 2, UI_WHITE);
}
// A shadow on the grass under a building.
static void twShadow(int cx, int y, int rx, int ry) {
  gfx->fillRoundRect(twx(cx - rx), twy(y - ry), tws(2 * rx), tws(2 * ry), tws(ry), TW_GRASS_DK);
}

// --- the four buildings --------------------------------------------------------------------

static void twMart() {
  twShadow(85, 173, 82, 7);
  twRect(14, 62, 142, 110, TW_CREAM);
  twRect(14, 154, 142, 18, TW_BRICK);
  twQuad(4, 66, 24, 24, 146, 24, 166, 66, TW_BLUE);
  twThick(21, 38, 149, 38, 3, TW_BLUE_DK);   // inside the slopes (x = 17 and 11 there)
  twThick(14, 52, 156, 52, 3, TW_BLUE_DK);
  twSign(85, 8, 26, UI_WHITE, TW_BLUE, FT(FS_TOWN_MART));
  twAwning(14, 156, 66, 12, TW_BLUE, UI_WHITE, 10);
  // the shop windows, with stock on their shelves
  for (int s = 0; s < 2; s++) {
    const int wx = s ? 110 : 22;
    twRect(wx, 94, 38, 44, TW_GLASS, 3);
    twThick(wx, 109, wx + 38, 109, 2, TW_INK);
    twThick(wx, 124, wx + 38, 124, 2, TW_INK);
    const uint16_t c[3] = { TW_RED, TW_YELLOW, TW_GREEN };
    for (int i = 0; i < 3; i++) twFill(wx + 5 + i * 11, 100, 8, 9, c[(i + s) % 3]);
    for (int i = 0; i < 2; i++) twFill(wx + 6 + i * 13, 115, 8, 9, c[(i + 2 * s + 1) % 3]);
  }
  twRect(66, 98, 38, 56, TW_GLASS_DK);
  twThick(85, 98, 85, 154, 3, TW_INK);
  twRect(158, 152, 11, 12, TW_WOOD_LT, 2);   // the plant stands beside the wall
  twDisc(163, 146, 7, TW_GREEN);
}

static void twCafe() {
  twShadow(85, 173, 82, 7);
  twRect(118, 20, 16, 34, C565(181, 103, 74));   // the chimney
  twRect(22, 70, 126, 102, TW_PEACH);
  twTri(8, 76, 85, 16, 162, 76, TW_PINK);
  twThick(27, 64, 143, 64, 3, TW_PINK_DK);   // inside the slopes (x = 24 there)
  twSign(85, 34, 22, UI_WHITE, TW_PINK_DK, FT(FS_TOWN_CAFE));
  twAwning(22, 148, 76, 12, TW_PINK, UI_WHITE, 9);
  // the window, a cake and a pie in it, a box of flowers under it
  twRect(30, 104, 58, 40, TW_GLASS, 4);
  twThick(59, 104, 59, 144, 2, TW_INK);
  twRect(38, 124, 14, 10, C565(247, 211, 224), 4);
  twDisc(45, 120, 3, TW_RED, false);
  twRect(66, 128, 14, 6, TW_WOOD_LT);
  twRect(28, 144, 62, 9, TW_WOOD);
  const uint16_t fl[5] = { C565(232, 96, 76), TW_YELLOW, TW_PINK, C565(232, 96, 76), TW_YELLOW };
  for (int i = 0; i < 5; i++) twDisc(36 + i * 12, 141, 4, fl[i], false);
  // the door with its round window
  twRect(102, 104, 34, 68, C565(201, 76, 124), 3);
  twDisc(119, 122, 8, TW_GLASS);
  twDisc(129, 142, 2, TW_BUTTER, false);
}

static void twPark() {
  twShadow(85, 168, 83, 10);
  // the path in through the arch
  gfx->fillTriangle(twx(72), twy(172), twx(98), twy(172), twx(94), twy(126), TW_ROAD);
  gfx->fillTriangle(twx(72), twy(172), twx(94), twy(126), twx(76), twy(126), TW_ROAD);
  // the fence either side
  for (int s = 0; s < 2; s++) {
    const int fx = s ? 114 : 4;
    twThick(fx, 120, fx + 52, 120, 4, TW_WOOD_LT);
    twThick(fx, 132, fx + 52, 132, 4, TW_WOOD_LT);
    for (int i = 0; i < 3; i++) twThick(fx + 4 + i * 22, 114, fx + 4 + i * 22, 138, 5, TW_WOOD);
  }
  // two trees, kept inside the plot
  twRect(25, 88, 10, 34, TW_WOOD);
  twDisc(18, 78, 13, TW_GREEN);
  twDisc(44, 78, 13, TW_GREEN);
  twDisc(30, 60, 21, TW_GREEN_LT);
  twDisc(24, 56, 3, C565(232, 96, 76), false);
  twDisc(37, 66, 3, C565(232, 96, 76), false);
  twRect(136, 90, 10, 32, TW_WOOD);
  twDisc(129, 80, 12, TW_GREEN);
  twDisc(153, 80, 12, TW_GREEN);
  twDisc(141, 63, 20, TW_GREEN_LT);
  twDisc(136, 58, 3, TW_YELLOW, false);
  twDisc(148, 70, 3, TW_YELLOW, false);
  // the arch: two stone pillars, a wooden beam laid across their caps with a
  // vine along it, and the sign hung above the beam on two posts
  for (int s = 0; s < 2; s++) {
    const int px = s ? 98 : 58;
    twRect(px, 62, 14, 66, TW_STONE, 2);
    twThick(px, 80, px + 14, 80, 2, C565(163, 155, 139));
    twThick(px, 98, px + 14, 98, 2, C565(163, 155, 139));
    twRect(px - 3, 55, 20, 8, C565(226, 220, 207), 2);
  }
  twThick(70, 34, 70, 46, 3, TW_INK);
  twThick(100, 34, 100, 46, 3, TW_INK);
  twRect(50, 45, 70, 10, C565(181, 132, 79), 3);
  const int leaf[5][2] = { {52, 46}, {62, 43}, {85, 42}, {108, 43}, {118, 46} };
  for (int i = 0; i < 5; i++) twDisc(leaf[i][0], leaf[i][1], 4, TW_GREEN_LT);
  twDisc(57, 48, 3, TW_PINK, false);
  twDisc(74, 46, 3, UI_WHITE, false);
  twDisc(96, 46, 3, TW_PINK, false);
  twDisc(113, 48, 3, UI_WHITE, false);
  twSign(85, 14, 22, TW_GREEN, UI_WHITE, FT(FS_TOWN_PARK));
  // the pond, the bench, a creature passing by
  gfx->fillRoundRect(twx(106) - twLine(), twy(148) - twLine(), tws(60) + 2 * twLine(), tws(20) + 2 * twLine(), tws(10) + twLine(), TW_INK);
  gfx->fillRoundRect(twx(106), twy(148), tws(60), tws(20), tws(10), TW_WATER);
  twFill(121, 155, 14, 6, TW_GREEN_LT, 3);
  twRect(8, 146, 34, 7, TW_WOOD_LT, 2);
  twThick(12, 153, 12, 162, 3, TW_INK);
  twThick(38, 153, 38, 162, 3, TW_INK);
  twDisc(56, 156, 8, C565(232, 96, 76));
  twDisc(53, 154, 2, TW_INK, false);
  twDisc(59, 154, 2, TW_INK, false);
}

static void twCenter() {
  twShadow(85, 173, 82, 7);
  twRect(10, 72, 150, 100, UI_WHITE);
  // the domed roof: rounded on top, square at the eaves, outlined all round
  {
    // The rounded box runs the roof's whole height, so its corner radius is
    // never clamped to half a short box (that pinched the eaves), and the
    // square eaves start where the top corners' curve ends.
    const int L = twLine(), X = twx(2), W = tws(166), T = twy(28), R = tws(22), M = T + R, B = twy(78);
    gfx->fillRoundRect(X - L, T - L, W + 2 * L, B - T + 2 * L, R + L, TW_INK);
    gfx->fillRect(X - L, M, W + 2 * L, B - M + L, TW_INK);
    gfx->fillRoundRect(X, T, W, B - T, R, TW_RED);
    gfx->fillRect(X, M, W, B - M, TW_RED);
  }
  twThick(14, 66, 156, 66, 3, TW_RED_DK);
  // the emblem: a white disc with a cross
  twDisc(85, 42, 17, UI_WHITE);
  twFill(81, 31, 8, 22, TW_RED);
  twFill(74, 38, 22, 8, TW_RED);
  twSign(85, 84, 20, TW_RED, UI_WHITE, FT(FS_TOWN_CENTER));
  twWindow(18, 112, 34, 30);
  twWindow(118, 112, 34, 30);
  twRect(10, 158, 52, 14, TW_RED);
  twRect(108, 158, 52, 14, TW_RED);
  twRect(62, 110, 46, 62, TW_GLASS_DK);   // the door over the skirt, not under it
  twThick(85, 110, 85, 172, 3, TW_INK);
}

// Draw `place` with its 170 x 180 box at (x, y), scaled k percent.
static void twBuilding(uint8_t place, int x, int y, int k) {
  twX0 = x; twY0 = y; twK = k;
  switch (place) {
    case TOWN_MART:   twMart(); break;
    case TOWN_CAFE:   twCafe(); break;
    case TOWN_PARK:   twPark(); break;
    default:          twCenter(); break;
  }
}

// The pet: its PMD sprite when it has one (the home screen's), else its icon.
static void twPet(int cx, int groundY, int fitH, uint8_t act, bool sil = false) {
  if (pmd.loaded && pmd.has(act)) {
    // Sized by what it paints, as the home screen sizes it (pmdLineScale()),
    // so a creature with a padded canvas is not drawn small.
    const bool was = gFitLine;
    gFitLine = true;
    const uint8_t s = pmdFitScale(pmd, 8, fitH);
    drawPmdActFit(pmd, act, cx, groundY, millis(), true, sil, s, fitH, 2 * fitH);
    gFitLine = was;
    return;
  }
  if (const uint8_t *th = thumbs.get(pet.speciesId)) drawThumbCentred(th, cx, groundY - fitH / 2, fitH >= 96 ? 3 : 2);
}

// A speech bubble whose tail points down-left, at most two lines.
static void twBubble(int x, int y, int w, const char *t) {
  const int ts = 2, per = (w - 20) / (6 * ts);
  char l1[40] = "", l2[40] = "";
  const int n = (int)strlen(t);
  if (n <= per) snprintf(l1, sizeof(l1), "%s", t);
  else {
    int cut = per;
    while (cut > 0 && t[cut] != ' ') cut--;
    if (cut <= 0) cut = per;
    snprintf(l1, sizeof(l1), "%.*s", cut, t);
    snprintf(l2, sizeof(l2), "%s", t + cut + (t[cut] == ' '));
  }
  const int h = (l2[0] ? 2 : 1) * 8 * ts + (l2[0] ? 6 : 0) + 20;
  uiChunkyBox(x, y, w, h, 14, UI_WHITE, true);
  gfx->fillTriangle(x + 14, y + h - 2, x + 34, y + h - 2, x + 10, y + h + 14, TW_INK);
  gfx->fillTriangle(x + 18, y + h - 4, x + 30, y + h - 4, x + 14, y + h + 8, UI_WHITE);
  gfx->setTextSize(ts);
  gfx->setTextColor(UI_INK);
  btlTextAt(x + 14, y + 12, ts, l1);
  if (l2[0]) btlTextAt(x + 14, y + 12 + 8 * ts + 6, ts, l2);
}

// A small chip: a coloured pill with white or ink text.
static int twChip(int x, int y, uint16_t fill, uint16_t ink, const char *t) {
  const int w = uiTextW(2, t) + 24, h = 30;
  gfx->fillRoundRect(x - 2, y - 2, w + 4, h + 4, h / 2 + 2, TW_INK);
  gfx->fillRoundRect(x, y, w, h, h / 2, fill);
  gfx->setTextSize(2);
  gfx->setTextColor(ink);
  gfx->setCursor(x + (w - (int)strlen(t) * 12) / 2, y + (h - 16) / 2);
  gfx->print(t);
  return w;
}

static const char *twWhyNot(uint8_t why) {
  switch (why) {
    case TOWN_EGG:    return FT(FS_TOWN_WHY_EGG);
    case TOWN_ASLEEP: return FT(FS_TOWN_WHY_ASLEEP);
    case TOWN_AWAY:   return FT(FS_TOWN_WHY_AWAY);
    case TOWN_TIRED:  return FT(FS_TOWN_WHY_TIRED);
    case TOWN_BUSY:   return FT(FS_TOWN_WHY_BUSY);
    default:          return nullptr;
  }
}

// --- the map ---------------------------------------------------------------------------------

struct TownLayout {
  int headY, headH;          // the plate under the pills
  int sceneTop, sceneBot;    // the map
  int horizon, roadY, roadH;
  int k, bw, bh;             // building scale and size on the canvas
  int bx[TOWN_PLACES], by[TOWN_PLACES];
};
static TownLayout townLayout() {
  TownLayout L;
  L.headY = uiSubTabsBot() + 2;
  L.headH = 70;
  L.sceneTop = L.headY + L.headH + 14;
  L.sceneBot = uiTabBarTop() - 8;
  const int span = L.sceneBot - L.sceneTop;
  L.roadH = 58;
  // Two rows of buildings, a footpath each side of the road. 120% at most, the
  // mockup's size on a 466 canvas; smaller on a short phone.
  L.k = (span - L.roadH - 2 * 22) * 100 / (2 * 180);
  if (L.k > 128) L.k = 128;
  if (L.k < 60) L.k = 60;
  L.bw = 170 * L.k / 100;
  L.bh = 180 * L.k / 100;
  // the two rows and the road as one block, a little above the middle: the
  // sky over it is the part a tall phone has to spare
  const int block = 2 * (180 * L.k / 100) + L.roadH + 36;
  const int top = L.sceneTop + (span - block) * 2 / 5;
  L.roadY = top + 180 * L.k / 100 + 18;
  L.horizon = L.roadY - 22 - L.bh + 60 * L.k / 100;   // the back row's walls stand on grass
  const int gap = 466 - 2 * L.bw;
  const int lx = gap / 3, rx = 466 - gap / 3 - L.bw;
  // the back row stands on the road's top edge, the front row below it
  const int backY = L.roadY - 18 - L.bh, frontY = L.roadY + L.roadH + 18;
  L.bx[TOWN_MART] = lx;   L.by[TOWN_MART] = backY;
  L.bx[TOWN_CAFE] = rx;   L.by[TOWN_CAFE] = backY;
  L.bx[TOWN_PARK] = lx;   L.by[TOWN_PARK] = frontY;
  L.bx[TOWN_CENTER] = rx; L.by[TOWN_CENTER] = frontY;
  return L;
}
// Where the pet stands on the road, and the door it walks to.
static int townPetX() { return CX; }
static void townDoor(const TownLayout &L, uint8_t place, int *x, int *y) {
  *x = L.bx[place] + L.bw / 2;
  *y = place < TOWN_PARK ? L.roadY + 10 : L.roadY + L.roadH - 4;
}

static void townDrawMapScene(const TownLayout &L) {
  gfx->fillRect(0, 0, 466, L.horizon, TW_SKY);
  // two clouds and a line of hills
  gfx->fillRoundRect(40, L.sceneTop + 6, 84, 24, 12, UI_WHITE);
  gfx->fillRoundRect(330, L.sceneTop + 30, 64, 20, 10, UI_WHITE);
  for (int x = 0; x < 466; x += 2) {
    const int h = 18 + (int)(12 * sin(x * 0.018) + 8 * sin(x * 0.041 + 1.3));
    gfx->drawFastVLine(x, L.horizon - h, h, TW_HILL);
    gfx->drawFastVLine(x + 1, L.horizon - h, h, TW_HILL);
  }
  gfx->fillRect(0, L.horizon, 466, gPanelH - L.horizon, TW_GRASS);
  // the road, with its stones, and a footpath to each back-row door
  gfx->fillRect(0, L.roadY - 3, 466, L.roadH + 6, TW_ROAD_DK);
  gfx->fillRect(0, L.roadY, 466, L.roadH, TW_ROAD);
  for (int x = 10, i = 0; x < 466; x += 26, i++)
    gfx->fillRoundRect(x, L.roadY + (i % 2 ? 32 : 10), 14, 10, 5, TW_ROAD_DK);
  for (uint8_t p = TOWN_MART; p <= TOWN_CAFE; p++) {
    const int dx = L.bx[p] + L.bw / 2 - 18 * L.k / 100;
    gfx->fillRect(dx - 3, L.by[p] + L.bh - 6, 36 * L.k / 100 + 6, L.roadY - (L.by[p] + L.bh - 6), TW_ROAD_DK);
    gfx->fillRect(dx, L.by[p] + L.bh - 6, 36 * L.k / 100, L.roadY - (L.by[p] + L.bh - 6) + 2, TW_ROAD);
  }
  // a street lamp between the two back buildings, flowers along the bottom
  const int lx = CX - 4, ly = L.roadY - 76;
  gfx->fillRect(lx + 2, ly + 16, 5, 60, TW_INK);
  gfx->fillRoundRect(lx - 6, ly, 21, 18, 6, TW_INK);
  gfx->fillRoundRect(lx - 3, ly + 3, 15, 12, 4, TW_BUTTER);
  const uint16_t fl[3] = { TW_PINK, UI_WHITE, TW_YELLOW };
  for (int i = 0; i < 9; i++)
    gfx->fillCircle(24 + i * 52, L.sceneBot - 10 - (i % 2) * 8, 5, fl[i % 3]);
}

static void townDrawTag(int rx, int y, uint16_t fill, const char *t) {
  const int w = uiTextW(2, t) + 24;
  twChip(rx - w, y, fill, UI_WHITE, t);
}

static void renderTownMap() {
  const TownLayout L = townLayout();
  twHitN = 0;
  townDrawMapScene(L);

  // the plate: TOWN, the hint (or why it cannot go), the purse
  const uint8_t why = townCanGo(pet);
  uiChunkyBox(12, L.headY, 442, L.headH, 16, UI_WHITE, false);
  gfx->setTextColor(UI_INK);
  btlTextAt(28, L.headY + 12, 3, FT(FS_TOWN));
  const char *hint = why == TOWN_OK ? FT(FS_TOWN_HINT) : twWhyNot(why);
  gfx->setTextSize(2);
  gfx->setTextColor(why == TOWN_OK ? UI_INK_SOFT : TW_RED_DK);
  btlTextAt(28, L.headY + 44, 2, hint);
  char coins[16];
  snprintf(coins, sizeof(coins), "%lu", (unsigned long)forkData.st.coins);
  const int cw = uiTextW(2, coins) + 46;
  gfx->fillRoundRect(454 - 14 - cw, L.headY + 12, cw, 30, 15, TW_BUTTER);
  gfx->fillCircle(454 - 14 - cw + 16, L.headY + 27, 8, TW_YELLOW);
  gfx->drawCircle(454 - 14 - cw + 16, L.headY + 27, 8, TW_INK);
  gfx->setTextColor(UI_INK);
  btlTextAt(454 - 14 - cw + 32, L.headY + 20, 2, coins);

  // the buildings, back row first, each tappable over its whole box
  for (uint8_t p = 0; p < TOWN_PLACES; p++) {
    twBuilding(p, L.bx[p], L.by[p], L.k);
    twHit(L.bx[p], L.by[p], L.bw, L.bh, TWH_PLACE, p);
    const uint8_t like = townLikeOf(pet, p);
    if (like == TOWN_LIKE) townDrawTag(L.bx[p] + L.bw, L.by[p] - 8, TW_PINK, FT(FS_TOWN_LIKES));
    else if (like == TOWN_DISLIKE) townDrawTag(L.bx[p] + L.bw, L.by[p] - 8, TW_SLATE, FT(FS_TOWN_NOTFAN));
  }

  // the pet on the road, or walking to a door
  int px = townPetX(), py = L.roadY + L.roadH - 6;
  uint8_t act = PMD_IDLE;
  bool flip = false;
  if (townWalkTo != TW_NONE) {
    int dx, dy;
    townDoor(L, townWalkTo, &dx, &dy);
    const uint32_t t = (uint32_t)(millis() - townWalkFrom);
    const int f = t >= TW_WALK_MS ? 100 : (int)(t * 100 / TW_WALK_MS);
    px += (dx - px) * f / 100;
    py += (dy - py) * f / 100;
    act = dx < townPetX() ? PMD_WALKL : PMD_WALKR;
    if (!pmd.has(act)) act = PMD_IDLE;
    (void)flip;
  }
  gfx->fillRoundRect(px - 26, py - 6, 52, 12, 6, TW_ROAD_DK);
  if (!pet.isEgg()) twPet(px, py, 90 * L.k / 100, act);
  uiChrome();
  gfx->flush();
}

// --- inside a place ---------------------------------------------------------------------------

struct PlaceLayout { int headY, headH, sceneY, sceneH, leaveY, leaveH; };
static PlaceLayout placeLayout() {
  PlaceLayout P;
  P.headY = gInsetTop + 12;
  P.headH = 64;
  P.sceneY = P.headY + P.headH + 18;
  P.leaveH = UI_TAP_FINGER;
  P.leaveY = uiTabBarTop() - 20 - P.leaveH;
  P.sceneH = P.leaveY - 64 - UI_CHUNK_SHADOW - P.sceneY;
  return P;
}

static uint16_t placeColor(uint8_t p) {
  switch (p) {
    case TOWN_MART: return TW_BLUE;
    case TOWN_CAFE: return TW_PINK;
    case TOWN_PARK: return TW_GREEN;
    default:        return TW_RED;
  }
}
static const char *placeName(uint8_t p) {
  switch (p) {
    case TOWN_MART: return FT(FS_TOWN_MART);
    case TOWN_CAFE: return FT(FS_TOWN_CAFE);
    case TOWN_PARK: return FT(FS_TOWN_PARK);
    default:        return FT(FS_TOWN_CENTER);
  }
}

// The insides, drawn into the scene box (x, y, w, h) in canvas pixels. The
// floor line is where the pet stands.
static int placeFloorY(int y, int h) { return y + h * 68 / 100; }

static void insideMart(int x, int y, int w, int h) {
  const int fl = placeFloorY(y, h);
  gfx->fillRect(x, y, w, fl - y, C565(234, 242, 251));
  for (int i = 0; x + i * 28 < x + w; i++) gfx->fillRect(x + i * 28, y, twMin(14, w - i * 28), 24, i % 2 ? UI_WHITE : TW_BLUE);
  gfx->fillRect(x, y + 24, w, 3, TW_INK);
  // the floor tiles, the last row and column cut at the scene's edge
  gfx->fillRect(x, fl, w, y + h - fl, C565(243, 247, 251));
  for (int r = 0; fl + r * 18 < y + h; r++)
    for (int c = (r % 2); x + c * 30 < x + w; c += 2)
      gfx->fillRect(x + c * 30, fl + r * 18, twMin(30, w - c * 30), twMin(18, y + h - fl - r * 18), C565(220, 230, 242));
  gfx->fillRect(x, fl, w, 3, TW_INK);
  // the shelf wall with stock: balls, tonics, berries
  const int sx = x + 14, sy = y + 40, sw = w * 56 / 100, sh = fl - sy - 14;
  gfx->fillRoundRect(sx - 3, sy - 3, sw + 6, sh + 6, 6, TW_INK);
  gfx->fillRoundRect(sx, sy, sw, sh, 4, C565(247, 242, 230));
  const int rows = 3, rh = sh / rows;
  for (int r = 0; r < rows; r++) {
    const int ry = sy + (r + 1) * rh - 8;
    gfx->fillRect(sx, ry, sw, 7, TW_WOOD_LT);
    gfx->drawFastHLine(sx, ry, sw, TW_INK);
    for (int i = 0; sx + 16 + i * 26 < sx + sw - 10; i++) {
      const int ix = sx + 16 + i * 26, iy = ry - 11;
      if (r == 0) {   // balls: red, blue, yellow
        const uint16_t top = i % 3 == 0 ? TW_RED : i % 3 == 1 ? TW_BLUE : TW_YELLOW;
        twBallAt(ix, iy, 8, top, 0, 3);
      } else if (r == 1) {   // tonics
        gfx->fillRoundRect(ix - 6, iy - 10, 13, 20, 3, TW_INK);
        gfx->fillRoundRect(ix - 4, iy - 8, 9, 16, 2, C565(176, 138, 216));
      } else {   // the five berry colours
        const uint16_t c[5] = { C565(232, 96, 76), C565(91, 143, 224), TW_PINK, C565(78, 154, 90), TW_YELLOW };
        gfx->fillCircle(ix, iy + 2, 9, TW_INK);
        gfx->fillCircle(ix, iy + 2, 7, c[i % 5]);
      }
    }
  }
  // the counter and the shopkeeper behind it
  const int cx = x + w - 92, cy = fl - 70;
  gfx->fillCircle(cx, cy - 34, 22, TW_INK);
  gfx->fillCircle(cx, cy - 34, 19, C565(241, 201, 165));
  gfx->fillRoundRect(cx - 22, cy - 60, 44, 20, 10, TW_BLUE);
  gfx->fillRect(cx + 10, cy - 46, 22, 6, TW_INK);
  gfx->fillCircle(cx - 7, cy - 32, 3, TW_INK);
  gfx->fillCircle(cx + 7, cy - 32, 3, TW_INK);
  gfx->fillRoundRect(cx - 34, cy - 10, 68, 30, 14, TW_BLUE);
  gfx->fillRect(x + w - 170, cy + 10, 170, 12, TW_INK);
  gfx->fillRect(x + w - 168, cy + 12, 168, 8, TW_WOOD_LT);
  gfx->fillRect(x + w - 166, cy + 22, 166, fl - cy - 22, TW_BLUE);
  gfx->drawFastHLine(x + w - 166, cy + 22, 166, TW_INK);
  gfx->fillRoundRect(x + w - 140, cy + 34, 110, 26, 6, UI_WHITE);
  gfx->setTextSize(2);
  gfx->setTextColor(TW_BLUE);
  const char *n = FT(FS_TOWN_MART);
  gfx->setCursor(x + w - 85 - (int)strlen(n) * 6, cy + 39);
  gfx->print(n);
}

static void insideCafe(int x, int y, int w, int h) {
  const int fl = placeFloorY(y, h);
  for (int i = 0; x + i * 24 < x + w; i++) gfx->fillRect(x + i * 24, y, twMin(24, w - i * 24), fl - y, i % 2 ? C565(255, 231, 210) : C565(255, 241, 224));
  gfx->fillRect(x, fl - 64, w, 64, C565(247, 211, 224));
  gfx->fillRect(x, fl - 64, w, 3, TW_INK);
  // the plank floor
  gfx->fillRect(x, fl, w, y + h - fl, TW_WOOD_LT);
  for (int r = 1; fl + r * 22 < y + h; r++) gfx->drawFastHLine(x, fl + r * 22, w, C565(168, 111, 60));
  gfx->fillRect(x, fl, w, 3, TW_INK);
  // bunting: only whole pennants, the row centred so none hangs off an edge
  const int nb = (w - 8 + 4) / 26, b0 = x + (w - (nb * 26 - 4)) / 2;
  for (int i = 0; i < nb; i++) {
    const int bx = b0 + i * 26;
    gfx->fillTriangle(bx, y, bx + 22, y, bx + 11, y + 18, TW_INK);
    gfx->fillTriangle(bx + 3, y, bx + 19, y, bx + 11, y + 14, i % 2 ? UI_WHITE : TW_PINK);
  }
  // the window with curtains, and the chalkboard menu
  const int wx = x + 22, wy = y + 40, ww = w * 28 / 100, wh = (fl - 64 - wy) - 14;
  gfx->fillRoundRect(wx - 3, wy - 3, ww + 6, wh + 6, 6, TW_INK);
  gfx->fillRoundRect(wx, wy, ww, wh, 4, TW_GLASS);
  gfx->fillRoundRect(wx + 6, wy + wh * 2 / 3, ww - 12, wh / 3 - 4, 10, TW_GREEN_LT);
  gfx->fillRect(wx, wy + wh / 2 - 2, ww, 5, UI_WHITE);
  gfx->fillRect(wx + ww / 2 - 2, wy, 5, wh, UI_WHITE);
  gfx->fillTriangle(wx - 8, wy - 6, wx + 20, wy - 6, wx - 4, wy + wh + 6, TW_PINK);
  gfx->fillTriangle(wx + ww + 8, wy - 6, wx + ww - 20, wy - 6, wx + ww + 4, wy + wh + 6, TW_PINK);
  const int mx = x + w - 150, my = y + 40, mw = 130, mh = 100;
  gfx->fillRoundRect(mx - 5, my - 5, mw + 10, mh + 10, 6, TW_WOOD);
  gfx->fillRect(mx, my, mw, mh, C565(47, 59, 53));
  const uint16_t fl5[5] = { C565(232, 96, 76), C565(91, 143, 224), TW_PINK, C565(78, 154, 90), TW_YELLOW };
  for (int i = 0; i < 5; i++) {
    gfx->fillCircle(mx + 18, my + 16 + i * 17, 5, fl5[i]);
    for (int d = 0; d < 4; d++) gfx->fillRect(mx + 32 + d * 22, my + 15 + i * 17, 14, 3, C565(159, 178, 168));
  }
  // the counter with a cake case, and a table with a tablecloth
  const int cy = fl - 60;
  gfx->fillRect(x + w - 160, cy, 160, 12, TW_INK);
  gfx->fillRect(x + w - 158, cy + 2, 158, 8, C565(210, 154, 98));
  gfx->fillRect(x + w - 156, cy + 12, 156, 48, C565(181, 115, 74));
  gfx->drawFastHLine(x + w - 156, cy + 12, 156, TW_INK);
  gfx->fillRoundRect(x + w - 146, cy - 32, 104, 32, 4, TW_INK);
  gfx->fillRoundRect(x + w - 143, cy - 29, 98, 29, 3, C565(221, 241, 250));
  gfx->fillRoundRect(x + w - 134, cy - 22, 22, 18, 8, C565(247, 211, 224));
  gfx->fillRect(x + w - 100, cy - 18, 24, 14, TW_WOOD);
  const int tx = x + w * 48 / 100, ty = fl - 26;
  gfx->fillRoundRect(tx - 76, ty - 8, 152, 18, 9, TW_INK);
  gfx->fillRoundRect(tx - 74, ty - 6, 148, 14, 7, UI_WHITE);
  gfx->fillRect(tx - 70, ty + 6, 140, 24, UI_WHITE);
  for (int i = 0; i < 7; i++) gfx->fillCircle(tx - 60 + i * 20, ty + 30, 10, UI_WHITE);
  gfx->drawFastVLine(tx - 70, ty + 6, 26, TW_INK);
  gfx->drawFastVLine(tx + 70, ty + 6, 26, TW_INK);
  gfx->fillRoundRect(tx + 6, ty - 26, 30, 20, 8, TW_INK);
  gfx->fillRoundRect(tx + 8, ty - 24, 26, 18, 7, TW_PINK);
  gfx->fillCircle(tx + 21, ty - 28, 4, TW_RED);
}

static void insidePark(int x, int y, int w, int h) {
  const int fl = placeFloorY(y, h);
  gfx->fillRect(x, y, w, fl - y, TW_SKY);
  gfx->fillRoundRect(x + 30, y + 24, 90, 26, 13, UI_WHITE);
  gfx->fillRoundRect(x + w - 140, y + 50, 70, 22, 11, UI_WHITE);
  gfx->fillRect(x, fl - 40, w, y + h - fl + 40, TW_GRASS);
  // trees at the back
  twX0 = x; twY0 = fl - 200; twK = 120;
  twRect(25, 88, 10, 60, TW_WOOD);
  twDisc(18, 78, 13, TW_GREEN);
  twDisc(44, 78, 13, TW_GREEN);
  twDisc(30, 60, 21, TW_GREEN_LT);
  twX0 = x + w - 200; twY0 = fl - 200;
  twRect(136, 90, 10, 58, TW_WOOD);
  twDisc(129, 80, 12, TW_GREEN);
  twDisc(153, 80, 12, TW_GREEN);
  twDisc(141, 63, 20, TW_GREEN_LT);
  // the fence, the pond, a bench
  for (int fx = x; fx < x + w; fx += 40) gfx->fillRect(fx + 6, fl - 58, 8, 34, TW_WOOD);
  gfx->fillRect(x, fl - 52, w, 6, TW_WOOD_LT);
  gfx->fillRect(x, fl - 38, w, 6, TW_WOOD_LT);
  gfx->fillRoundRect(x + w - 190, fl + 10, 160, 44, 22, TW_INK);
  gfx->fillRoundRect(x + w - 187, fl + 13, 154, 38, 19, TW_WATER);
  gfx->fillRoundRect(x + w - 150, fl + 26, 30, 12, 6, TW_GREEN_LT);
  gfx->fillRoundRect(x + 24, fl - 18, 100, 14, 5, TW_INK);
  gfx->fillRoundRect(x + 26, fl - 16, 96, 10, 4, TW_WOOD_LT);
  gfx->fillRect(x + 34, fl - 4, 6, 18, TW_INK);
  gfx->fillRect(x + 108, fl - 4, 6, 18, TW_INK);
  const uint16_t fl3[3] = { TW_PINK, UI_WHITE, TW_YELLOW };
  for (int i = 0; i < 8; i++) gfx->fillCircle(x + 30 + i * 54, y + h - 18 - (i % 2) * 10, 6, fl3[i % 3]);
}

static void insideCenter(int x, int y, int w, int h) {
  const int fl = placeFloorY(y, h);
  gfx->fillRect(x, y, w, fl - y, C565(255, 240, 243));
  gfx->fillRect(x, y, w, 26, TW_RED);
  gfx->fillRect(x, y + 26, w, 3, TW_INK);
  gfx->fillRect(x, fl, w, y + h - fl, C565(236, 226, 226));
  for (int c = 0; x + c * 40 < x + w; c++) gfx->drawFastVLine(x + c * 40, fl, y + h - fl, C565(214, 200, 200));
  gfx->fillRect(x, fl, w, 3, TW_INK);
  // the big cross on the wall
  const int ex = x + w / 2, ey = y + 76;
  gfx->fillCircle(ex, ey, 34, TW_INK);
  gfx->fillCircle(ex, ey, 31, UI_WHITE);
  gfx->fillRect(ex - 8, ey - 22, 16, 44, TW_RED);
  gfx->fillRect(ex - 22, ey - 8, 44, 16, TW_RED);
  // the healing machine on the left, a plant on the right
  const int mx = x + 26, my = fl - 110;
  gfx->fillRoundRect(mx - 3, my - 3, 106, 116, 10, TW_INK);
  gfx->fillRoundRect(mx, my, 100, 110, 8, C565(220, 226, 236));
  for (int i = 0; i < 3; i++) {
    gfx->fillCircle(mx + 22 + i * 28, my + 34, 11, TW_INK);
    gfx->fillCircle(mx + 22 + i * 28, my + 34, 8, i == 1 ? TW_GREEN_LT : C565(170, 220, 240));
  }
  gfx->fillRoundRect(mx + 18, my + 66, 64, 24, 6, TW_INK);
  gfx->fillRoundRect(mx + 21, my + 69, 58, 18, 4, TW_PINK);
  gfx->fillRoundRect(x + w - 70, fl - 40, 44, 40, 6, TW_INK);
  gfx->fillRoundRect(x + w - 67, fl - 37, 38, 37, 5, TW_WOOD_LT);
  gfx->fillCircle(x + w - 48, fl - 62, 26, TW_INK);
  gfx->fillCircle(x + w - 48, fl - 62, 23, TW_GREEN_LT);
  // the counter across the back, between the machine and the plant: an
  // outlined body under a top that overhangs it a little, both outlined
  const int cy = fl - 58, cl = mx + 103 + 16, cr = x + w - 70 - 16;
  gfx->fillRect(cl + 4, cy + 10, cr - cl - 8, fl - cy - 10, TW_INK);
  gfx->fillRect(cl + 7, cy + 12, cr - cl - 14, fl - cy - 12, C565(250, 214, 222));
  gfx->fillRoundRect(cl, cy, cr - cl, 14, 4, TW_INK);
  gfx->fillRoundRect(cl + 3, cy + 3, cr - cl - 6, 8, 3, UI_WHITE);
}

static const char *twSay(const TownOuting &o) {
  if (o.sick && o.place != TOWN_CENTER) return FT(FS_TOWN_SAY_SICK);
  if (o.capped) return FT(FS_TOWN_SAY_DONE);
  switch (o.like) {
    case TOWN_LIKE:    return FT(FS_TOWN_SAY_LIKE);
    case TOWN_DISLIKE: return FT(FS_TOWN_SAY_DISLIKE);
    default:           return FT(FS_TOWN_SAY_MEH);
  }
}

static void renderTownPlace() {
  const PlaceLayout P = placeLayout();
  twHitN = 0;
  gfx->fillScreen(UI_BG_DAY);
  const uint8_t p = townPlace;

  // the back arrow and the place's plate
  const int bs = P.headH;
  uiChunkyBox(12, P.headY, bs, bs, 16, UI_WHITE, false);
  for (int o = -2; o <= 2; o++) {
    gfx->drawLine(12 + bs / 2 + 6, P.headY + bs / 2 - 14 + o, 12 + bs / 2 - 8, P.headY + bs / 2 + o, UI_INK);
    gfx->drawLine(12 + bs / 2 - 8, P.headY + bs / 2 + o, 12 + bs / 2 + 6, P.headY + bs / 2 + 14 + o, UI_INK);
  }
  twHit(0, P.headY - 8, 12 + bs + 8, bs + 16, TWH_BACK);
  const int px = 12 + bs + 10, pw = 454 - px;
  uiChunkyBox(px, P.headY, pw, P.headH, 16, placeColor(p), false);
  gfx->setTextColor(UI_WHITE);
  btlTextAt(px + 18, P.headY + (P.headH - 3 - 24) / 2, 3, placeName(p));

  // the inside, with the pet in it
  const int sx = 12, sw = 442;
  gfx->fillRoundRect(sx, P.sceneY + UI_CHUNK_SHADOW, sw, P.sceneH, 18, UI_INK);
  gfx->fillRoundRect(sx, P.sceneY, sw, P.sceneH, 18, UI_INK);
  const int ix = sx + UI_CHUNK_LINE, iy = P.sceneY + UI_CHUNK_LINE, iw = sw - 2 * UI_CHUNK_LINE, ih = P.sceneH - 2 * UI_CHUNK_LINE;
  switch (p) {
    case TOWN_MART: insideMart(ix, iy, iw, ih); break;
    case TOWN_CAFE: insideCafe(ix, iy, iw, ih); break;
    case TOWN_PARK: insidePark(ix, iy, iw, ih); break;
    default:        insideCenter(ix, iy, iw, ih); break;
  }
  const int floorY = placeFloorY(iy, ih);
  const int petX = ix + iw * 26 / 100;
  const int petH = ih * 24 / 100;
  if (!pet.isEgg()) twPet(petX, floorY + 34, petH, PMD_IDLE);
  twBubble(petX + 40, floorY + 34 - petH - 76, 230, twSay(townLast));

  // what the outing gave, under the scene
  int cx = 24;
  const int cy = P.leaveY - 50;
  char b[32];
  if (townLast.joy) { snprintf(b, sizeof(b), FT(FS_TOWN_JOY_FMT), townLast.joy); cx += twChip(cx, cy, C565(224, 86, 154), UI_WHITE, b) + 12; }
  if (townLast.bond) { snprintf(b, sizeof(b), FT(FS_TOWN_BOND_FMT), townLast.bond); cx += twChip(cx, cy, UI_PHONE_NAVY, UI_WHITE, b) + 12; }
  if (!townLast.joy && !townLast.bond) {
    gfx->setTextSize(2);
    gfx->setTextColor(UI_INK_SOFT);
    btlTextAt(24, cy + 8, 2, FT(FS_TOWN_CAPPED));
  }

  // LEAVE
  uiChunkyBox(12, P.leaveY, 442, P.leaveH, 18, UI_BAR_OK, false);
  gfx->setTextColor(UI_WHITE);
  gfx->setTextSize(3);
  const char *lv = FT(FS_TOWN_LEAVE);
  gfx->setCursor(CX - (int)strlen(lv) * 9, P.leaveY + (P.leaveH - 3 - 24) / 2);
  gfx->print(lv);
  twHit(12, P.leaveY, 442, P.leaveH + UI_CHUNK_SHADOW, TWH_LEAVE);
  uiChrome();
  gfx->flush();
}

void renderTown() {
  // The walk ends in the place it was going to.
  if (townWalkTo != TW_NONE && (uint32_t)(millis() - townWalkFrom) >= TW_WALK_MS) {
    townPlace = townWalkTo;
    townWalkTo = TW_NONE;
  }
  if (townPlace != TW_NONE) renderTownPlace();
  else renderTownMap();
}

// --- taps -------------------------------------------------------------------------------------

void townTap(int16_t x, int16_t y) {
  // A tap during the walk skips it: the outing has already happened.
  if (townWalkTo != TW_NONE) {
    townPlace = townWalkTo;
    townWalkTo = TW_NONE;
    sfxPlay(SFX_TAP);
    return;
  }
  const TwHit *h = twHitAt(x, y);
  if (!h) return;
  switch (h->id) {
    case TWH_PLACE: {
      TownOuting o;
      if (!townGo(pet, h->arg, &o)) { sfxPlay(SFX_DENY); uiHaptic(HAPTIC_DENY); return; }
      townLast = o;
      townWalkTo = h->arg;
      townWalkFrom = millis();
      sfxPlay(SFX_TAP);
      uiHaptic(HAPTIC_TICK);
      return;
    }
    case TWH_BACK:
    case TWH_LEAVE:
      townPlace = TW_NONE;
      sfxPlay(SFX_TAP);
      return;
    default: return;
  }
}
