// ANDROID FORK: the Town's SCREENS (android/TOWN_PLAN.md, phases 1 to 4). Included by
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
#include "fork_visit.h"     // phase 9: live visits

#define TW_WALK_MS   1100   // the walk from the road to the door
#define TW_HITS_MAX  24   // the stamp card registers the most: 16 stamps and 4 hats
#define TW_NONE      0xFF   // townPlace: on the map
#define TW_FRIENDS   0xFE   // townPlace: the friend list (fork_friends.h), a level under the map
#define TW_VISIT     0xFD   // townPlace: a live visit's lobby (fork_visit.h), a level under the list

static uint8_t townPlace = TW_NONE;   // the place the pet is in, or the map
static uint8_t townWalkTo = TW_NONE;  // walking towards this place
static uint64_t townWalkFrom = 0;
static TownOuting townLast;           // what the last outing did, shown inside
// The cafe (phase 3): the menu over the scene, and the last treat eaten on
// this visit (flavor FLAVOR_NONE until one is). A new outing clears both.
static bool cafeMenu = false;
static TownTreat cafeLast;
static uint64_t cafeAt = 0;           // when cafeLast was eaten: the reaction plays for a moment
static bool cafeBroke = false;        // the last tap on the menu could not pay
#define TW_REACT_MS 2400
static void parkReset();              // the park's state (phase 4), cleared by every new outing
// A LIVE VISIT (phase 9, fork_visit.h): the friend in the park with us, by
// friend-list index, while gVisit is ON; and the last thing the visit said.
static int16_t visitFriend = -1;
static bool visitLive() { return gVisit.state == VISIT_ON && visitFriend >= 0; }
static char visitLine[48] = "";       // the pet's bubble for a visit's latest event
static uint64_t visitLineAt = 0;
static char visitWho[CARD_NAME_LEN] = "";   // the friend's name, kept after they leave
static uint8_t visitFail = NETFAIL_NONE;   // the lobby could not open: why
static bool giftMenu = false;         // the gift menu is over the park
static bool giftBroke = false;        // the last gift tap could not pay
static TownTreat visitAte;            // the friend's last gift, as this pet ate it
static uint64_t visitAteAt = 0;
#define TW_VISIT_SAY_MS 4000
// The Center (phase 5): what the last tap on CURE did on this visit. A new
// outing clears both.
static bool centerCured = false;      // cured on this visit: the nurse says so
static bool centerBroke = false;      // CURE could not pay
static void centerReset() { centerCured = centerBroke = false; }
// The first text the last frame inside a place could not fit (a bubble's
// second line, a label wider than its button), or null. Set while drawing,
// so townscreen_test checks what was really drawn in every language.
static const char *twOverflow = nullptr;
static char twOverflowText[64];
static void twOver(const char *t) {   // the first one of a frame is kept, copied
  if (twOverflow) return;
  snprintf(twOverflowText, sizeof(twOverflowText), "%s", t);
  twOverflow = twOverflowText;
}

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
// For tests: the text the last frame inside a place could not fit, or null.
const char *uiTownOverflow() { return twOverflow; }
// For tests: which place the pet is in (TW_NONE on the map), and whether it walks.
uint8_t uiTownPlace() { return townPlace; }
bool uiCafeMenu() { return cafeMenu; }
const TownTreat &uiCafeLast() { return cafeLast; }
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
  cafeMenu = false;
  cafeLast = TownTreat();
  cafeBroke = false;
  parkReset();
  centerReset();
}
// Down / Back: out of a place to the map, and from the map to the pet, as WILD does.
void townBack() {
  if (townWalkTo != TW_NONE) { townWalkTo = TW_NONE; return; }   // the walk is cut short: stay on the map
  if (cafeMenu) { cafeMenu = false; sfxPlay(SFX_TAP); return; }   // the menu first, then the cafe
  if (giftMenu) { giftMenu = false; sfxPlay(SFX_TAP); return; }   // ...and the gift menu, then the park
  // A visit ends by leaving: the lobby backs out to the friend list, the park
  // (with a friend in it or not) to the map, and either says goodbye.
  if (townPlace == TW_VISIT || (townPlace == TOWN_PARK && forkVisitIsOpen())) {
    const bool lobby = townPlace == TW_VISIT;
    forkVisitStop();
    visitFriend = -1;
    townPlace = lobby ? TW_FRIENDS : TW_NONE;
    sfxPlay(SFX_TAP);
    return;
  }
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
// The last sign drawn, outline included, in canvas pixels: the map keeps
// its LIKES tag off it.
static int twSignR[4];
// A sign: a white board with the place's name, as wide as the name needs.
static void twSign(int cx, int y, int h, uint16_t board, uint16_t ink, const char *t) {
  const int ts = 2;
  int w = uiTextW(ts, t) + tws(18);
  const int minW = tws(56);
  if (w < minW) w = minW;
  const int X = twx(cx) - w / 2, Y = twy(y), H = tws(h), L = twLine();
  twSignR[0] = X - L; twSignR[1] = Y - L; twSignR[2] = w + 2 * L; twSignR[3] = H + 2 * L;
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
// A small heart, centred on (cx, cy), about 2r across.
static void twHeart(int cx, int cy, int r, uint16_t c) {
  gfx->fillCircle(cx - r / 2, cy - r / 4, r / 2 + 1, c);
  gfx->fillCircle(cx + r / 2, cy - r / 4, r / 2 + 1, c);
  gfx->fillTriangle(cx - r - 1, cy - r / 8, cx + r + 1, cy - r / 8, cx, cy + r, c);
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

// The help's TOWN page icon, inside the help's circle (radius 50): two
// little houses on a strip of grass, in the map's colours. The buildings
// themselves do not shrink that far, their signs' text keeps its size.
void townHelpIcon(int cx, int cy) {
  auto house = [](int x, int base, int w, int h, uint16_t roof) {
    const int top = base - h;
    gfx->fillRect(x, top, w, h, TW_CREAM);
    gfx->drawRect(x, top, w, h, TW_INK);
    // the roof: an ink triangle, the colour inset in it (the canvas has no outline triangle)
    gfx->fillTriangle(x - 6, top + 2, x + w + 5, top + 2, x + w / 2, top - w / 2 - 3, TW_INK);
    gfx->fillTriangle(x - 2, top, x + w + 1, top, x + w / 2, top - w / 2, roof);
    const int dw = w / 3, dh = h * 11 / 20;
    gfx->fillRect(x + (w - dw) / 2, base - dh, dw, dh, TW_GLASS_DK);
    gfx->drawRect(x + (w - dw) / 2, base - dh, dw, dh, TW_INK);
  };
  const int base = cy + 22;
  gfx->fillRoundRect(cx - 40, base - 1, 80, 9, 4, TW_GRASS);
  house(cx - 34, base, 28, 26, TW_RED);
  house(cx - 2, base, 36, 34, TW_BLUE);
}

// The pet: its PMD sprite when it has one (the home screen's), else its icon.
static void twPet(int cx, int groundY, int fitH, uint8_t act, bool sil = false) {
  if (pmd.loaded && !pmd.has(act)) act = PMD_IDLE;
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

// A speech bubble at most two lines, its tail pointing down from `tail`
// pixels in from its left (-1: the left corner, pointing down-left).
static int twBubbleLines(int w, const char *t) { return (int)strlen(t) <= (w - 20) / 12 ? 1 : 2; }
static int twBubbleH(int w, const char *t) { return twBubbleLines(w, t) == 2 ? 58 : 36; }
static void twBubble(int x, int y, int w, const char *t, int tail = -1) {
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
    if ((int)strlen(t + cut + (t[cut] == ' ')) >= (int)sizeof(l2)) twOver(t);
  }
  gUiTextMaxW = w - 24;   // a long name steps a line down a size rather than past the bubble
  if (uiTextW(ts, l1) > w - 24 || uiTextW(ts, l2) > w - 24) twOver(t);
  const int h = (l2[0] ? 2 : 1) * 8 * ts + (l2[0] ? 6 : 0) + 20;   // twBubbleH()
  uiChunkyBox(x, y, w, h, 14, UI_WHITE, true);
  if (tail >= 0) {   // straight down, at `tail`
    const int tx = x + tail;
    gfx->fillTriangle(tx - 11, y + h - 2, tx + 11, y + h - 2, tx, y + h + 16, TW_INK);
    gfx->fillTriangle(tx - 7, y + h - 4, tx + 7, y + h - 4, tx, y + h + 9, UI_WHITE);
  } else {
    gfx->fillTriangle(x + 14, y + h - 2, x + 34, y + h - 2, x + 10, y + h + 14, TW_INK);
    gfx->fillTriangle(x + 18, y + h - 4, x + 30, y + h - 4, x + 14, y + h + 8, UI_WHITE);
  }
  gfx->setTextSize(ts);
  gfx->setTextColor(UI_INK);
  btlTextAt(x + 14, y + 12, ts, l1);
  if (l2[0]) btlTextAt(x + 14, y + 12 + 8 * ts + 6, ts, l2);
  gUiTextMaxW = 0;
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

// A tag at a building's top right, `rx` its right edge. One that would land
// on the building's sign (MART's sits at the top, where the tag went over
// its name) drops to just below the sign instead.
static void townDrawTag(int rx, int y, uint16_t fill, const char *t) {
  const int w = uiTextW(2, t) + 24, h = 30 + 4;   // twChip's outline included
  const int *S = twSignR;
  if (rx - w - 2 < S[0] + S[2] && S[0] < rx + 2 && y - 2 < S[1] + S[3] && S[1] < y - 2 + h)
    y = S[1] + S[3] + 6;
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
  // the stamp count, beside the purse: the stamp card (phase 6)
  char st[12];
  snprintf(st, sizeof(st), "%u/%u", (unsigned)townStampCount(), (unsigned)TOWN_STAMPS);
  const int sw = uiTextW(2, st) + 46, sx = 454 - 14 - cw - 10 - sw;
  gfx->fillRoundRect(sx, L.headY + 12, sw, 30, 15, TW_PEACH);
  gfx->fillCircle(sx + 16, L.headY + 27, 9, TW_RED);
  gfx->drawCircle(sx + 16, L.headY + 27, 6, UI_WHITE);
  gfx->setTextColor(UI_INK);
  btlTextAt(sx + 32, L.headY + 20, 2, st);
  twHit(sx - 6, L.headY + 4, sw + 12, 46, TWH_STAMPS);
  // the friend count, beside the stamps: the friend list (phase 8)
  char fr[8];
  snprintf(fr, sizeof(fr), "%u", (unsigned)friendsCount());
  const int fw = uiTextW(2, fr) + 46, fx = sx - 10 - fw;
  gfx->fillRoundRect(fx, L.headY + 12, fw, 30, 15, C565(255, 222, 234));
  twHeart(fx + 16, L.headY + 26, 9, TW_PINK_DK);
  gfx->setTextColor(UI_INK);
  btlTextAt(fx + 32, L.headY + 20, 2, fr);
  twHit(fx - 6, L.headY + 4, fw + 12, 46, TWH_FRIENDS);
  if (28 + uiTextW(3, FT(FS_TOWN)) + 10 > fx) twOver(FT(FS_TOWN));

  // the buildings, back row first, each tappable over its whole box
  for (uint8_t p = 0; p < TOWN_PLACES; p++) {
    twSignR[0] = twSignR[1] = twSignR[2] = twSignR[3] = 0;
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

static void insidePark(int x, int y, int w, int h, uint16_t sky = TW_SKY) {
  const int fl = placeFloorY(y, h);
  gfx->fillRect(x, y, w, fl - y, sky);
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

#define CENTER_NURSE_DX 70   // the nurse's head, right of the scene's middle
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
  // the counter across the back, between the machine and the plant
  const int cy = fl - 58, cl = mx + 103 + 16, cr = x + w - 70 - 16;
  // the nurse behind it, her head NURSE_DX right of the middle (nurseSay() aims there)
  const int nx = x + w / 2 + CENTER_NURSE_DX, ny = cy - 30;
  gfx->fillRoundRect(nx - 30, cy - 14, 60, 18, 9, TW_INK);
  gfx->fillRoundRect(nx - 27, cy - 11, 54, 15, 7, TW_PINK);
  gfx->fillCircle(nx, ny, 22, TW_INK);
  gfx->fillCircle(nx - 18, ny + 6, 11, TW_INK);   // the hair, looped at both sides
  gfx->fillCircle(nx + 18, ny + 6, 11, TW_INK);
  gfx->fillCircle(nx - 18, ny + 6, 8, TW_PINK);
  gfx->fillCircle(nx + 18, ny + 6, 8, TW_PINK);
  gfx->fillCircle(nx, ny, 19, C565(246, 212, 182));
  gfx->fillRoundRect(nx - 19, ny - 20, 38, 12, 6, TW_PINK);
  gfx->fillRoundRect(nx - 14, ny - 30, 28, 14, 4, TW_INK);   // the cap, with its cross
  gfx->fillRoundRect(nx - 12, ny - 28, 24, 10, 3, UI_WHITE);
  gfx->fillRect(nx - 2, ny - 27, 4, 8, TW_RED);
  gfx->fillRect(nx - 5, ny - 25, 10, 4, TW_RED);
  gfx->fillCircle(nx - 7, ny + 2, 3, TW_INK);
  gfx->fillCircle(nx + 7, ny + 2, 3, TW_INK);
  gfx->drawLine(nx - 4, ny + 10, nx, ny + 12, TW_INK);
  gfx->drawLine(nx, ny + 12, nx + 4, ny + 10, TW_INK);
  // the counter in front of her: an outlined body under a top that
  // overhangs it a little, both outlined
  gfx->fillRect(cl + 4, cy + 10, cr - cl - 8, fl - cy - 10, TW_INK);
  gfx->fillRect(cl + 7, cy + 12, cr - cl - 14, fl - cy - 12, C565(250, 214, 222));
  gfx->fillRoundRect(cl, cy, cr - cl, 14, 4, TW_INK);
  gfx->fillRoundRect(cl + 3, cy + 3, cr - cl - 6, 8, 3, UI_WHITE);
}

// --- the Mart (phase 2) ----------------------------------------------------------------------
//
// The shop moved in: SHOP opens the same shop screen the bag and the menu do,
// in its Mart mode (bagShop 3), where today's deal is charged. Back from it is
// the Mart again, because the bag screen sits over the town and closing it
// uncovers what was there. The deal card on the floor opens it too.

// The shop, from the Mart.
void townOpenShop() {
  bagOpen = true;
  bagShop = 3;
  bagPage = 0;
}

// The shopkeeper's bubble, over the counter with its tail down to the
// shopkeeper, its bottom at `bottom` (above the pet's own bubble).
static void martClerkSay(int x, int w, int bottom) {
  static const FStrId LINE[] = { FS_TOWN_CLERK_SICK, FS_TOWN_CLERK_HUNGRY, FS_TOWN_CLERK_DIRTY,
                                 FS_TOWN_CLERK_SLEEPY, FS_TOWN_CLERK_SAD, FS_TOWN_CLERK_FINE };
  const uint8_t l = townClerkLine(pet);
  const char *name = pet.nick[0] ? pet.nick : DEX_TBL[pet.speciesId >= 1 && pet.speciesId <= DEX_COUNT ? pet.speciesId : 0].name;
  char b[64];
  snprintf(b, sizeof(b), FT(LINE[l < 6 ? l : 5]), name);
  const int bw = w * 66 / 100, bx = x + w - bw - 14;
  // the shopkeeper's head is 92 in from the scene's right (insideMart())
  twBubble(bx, bottom - twBubbleH(bw, b), bw, b, (x + w - 92) - bx);
}

// Today's deal, on a card on the floor: its icon, its name, the list price
// struck out and the Mart's. Skipped when the floor is too short to hold it
// (the shop's own row still shows the deal).
static void martDealCard(int x, int y, int w, int h) {
  if (h < 84) return;
  const uint32_t day = townDayOf(pet);
  if (!day) return;
  const uint8_t row = forkShopDealRow(day);
  const ItemKey k = (ItemKey)forkShopItem(row);
  uiChunkyBox(x, y, w, h, 14, UI_WHITE, false);
  // the red band with the title
  gfx->fillRoundRect(x + UI_CHUNK_LINE, y + UI_CHUNK_LINE, w - 2 * UI_CHUNK_LINE, 32, 10, UI_BAR_BAD);
  gfx->fillRect(x + UI_CHUNK_LINE, y + UI_CHUNK_LINE + 20, w - 2 * UI_CHUNK_LINE, 12, UI_BAR_BAD);
  gfx->setTextColor(UI_WHITE);
  btlTextAt(x + 16, y + UI_CHUNK_LINE + 8, 2, FT(FS_TOWN_DEAL));
  char off[8];
  snprintf(off, sizeof(off), "-%u%%", (unsigned)FORK_DEAL_PCT);
  btlTextAt(x + w - 16 - (int)strlen(off) * 12, y + UI_CHUNK_LINE + 8, 2, off);
  if (16 + uiTextW(2, FT(FS_TOWN_DEAL)) + 16 > w - 16 - (int)strlen(off) * 12) twOver(FT(FS_TOWN_DEAL));
  // the item
  const int top = y + UI_CHUNK_LINE + 32, bh = y + h - top - UI_CHUNK_LINE;
  const int mid = top + bh / 2;
  const int box = bh - 12 > 52 ? 52 : bh - 12;
  int nx = x + 16;
  if (box >= 24 && forkDrawIcon(k == ITEM_NONE ? ICON_MEDICINE : k, nx + box / 2, mid, box)) nx += box + 10;
  const char *nm = k == ITEM_NONE ? FT(FS_MEDICINE) : itemEntry(k).name;
  gfx->setTextColor(UI_INK);
  btlTextAt(nx, mid - 8, 2, nm);
  // the prices, at the right: the list price struck out, then the Mart's
  char was[8], now[8];
  snprintf(was, sizeof(was), "%u", (unsigned)forkShopPrice(row));
  snprintf(now, sizeof(now), "%u", (unsigned)forkShopPrice(row, day));
  const int nw = (int)strlen(now) * 18, ww = (int)strlen(was) * 12;
  const int px = x + w - 18 - nw;
  gfx->setTextColor(UI_INK);
  btlTextAt(px, mid - 12, 3, now);
  gfx->fillCircle(px - 18, mid - 1, 10, UI_BAR_WARN);
  gfx->drawCircle(px - 18, mid - 1, 10, UI_INK);
  const int wx = px - 40 - ww;
  gfx->setTextColor(UI_INK_SOFT);
  btlTextAt(wx, mid - 8, 2, was);
  gfx->fillRect(wx - 2, mid - 2, ww + 2, 3, UI_BAR_BAD);
  if (nx + uiTextW(2, nm) + 12 > wx) twOver(nm);
  twHit(x, y, w, h + UI_CHUNK_SHADOW, TWH_SHOP, 1);
}


// --- the Pokemon Center (phase 5) --------------------------------------------------------------
//
// The nurse reads the pet out loud (her bubble) and on a card on the floor
// (CHECK-UP: its lowest need, its care mistakes, its evolution, the card's own
// line). CURE shows beside LEAVE only while the pet is sick, with its price
// on it: FREE once a day, then the medicine's price. All the rules are
// fork_town.h's; nothing here decides anything.

// What the nurse says, written into b.
static const char *nurseLine(char *b, size_t n) {
  const char *name = pet.nick[0] ? pet.nick : DEX_TBL[pet.speciesId >= 1 && pet.speciesId <= DEX_COUNT ? pet.speciesId : 0].name;
  if (centerBroke) snprintf(b, n, "%s", FT(FS_NURSE_NOCOINS));
  else if (centerCured) snprintf(b, n, FT(FS_NURSE_CURED), name);
  else if (forkSick(pet)) {
    if (townCureFree(pet)) snprintf(b, n, FT(FS_NURSE_SICK_FREE), name);
    else snprintf(b, n, FT(FS_NURSE_SICK_PAY), name, (unsigned)TOWN_CURE_PRICE);
  } else {
    static const FStrId LINE[] = { FS_NURSE_FINE /* sick: not here */, FS_NURSE_HUNGRY, FS_NURSE_DIRTY,
                                   FS_NURSE_SLEEPY, FS_NURSE_SAD, FS_NURSE_FINE };
    const uint8_t l = townClerkLine(pet);
    snprintf(b, n, FT(LINE[l < 6 ? l : 5]), name);
  }
  return b;
}
// For tests: the nurse's line, as the last frame drew it.
const char *uiNurseLine() { static char b[96]; return nurseLine(b, sizeof(b)); }

// Her bubble, across the scene with its tail down to her, its bottom at `bottom`.
static void nurseSay(int x, int w, int bottom) {
  char b[96];
  nurseLine(b, sizeof(b));
  const int bw = w - 28, bx = x + 14;
  twBubble(bx, bottom - twBubbleH(bw, b), bw, b, (x + w / 2 + CENTER_NURSE_DX) - bx);
}

// The check-up card: three lines, under a title band when there is room. Skipped
// when the floor cannot hold the three lines.
static void centerCheckup(int x, int y, int w, int h) {
  const int line = 25, rows = 3;
  if (h < rows * line + 16) return;
  uiChunkyBox(x, y, w, h, 14, UI_WHITE, false);
  int ty = y + UI_CHUNK_LINE + 10;
  if (h >= 32 + 10 + rows * line + 4) {
    gfx->fillRoundRect(x + UI_CHUNK_LINE, y + UI_CHUNK_LINE, w - 2 * UI_CHUNK_LINE, 32, 10, TW_RED);
    gfx->fillRect(x + UI_CHUNK_LINE, y + UI_CHUNK_LINE + 20, w - 2 * UI_CHUNK_LINE, 12, TW_RED);
    gfx->setTextColor(UI_WHITE);
    btlTextAt(x + 16, y + UI_CHUNK_LINE + 8, 2, FT(FS_CENTER_CHECKUP));
    ty = y + UI_CHUNK_LINE + 32 + 10;
  }
  static const FStrId NEED[TOWN_NEEDS] = { FS_CENTER_NEED_FOOD, FS_CENTER_NEED_JOY, FS_CENTER_NEED_ENERGY,
                                           FS_CENTER_NEED_CLEAN };
  uint8_t v = 0;
  const uint8_t lo = townLowestNeed(pet, &v);
  char b[48];
  snprintf(b, sizeof(b), FT(FS_CENTER_LOW_FMT), FT(NEED[lo]), (unsigned)v);
  gfx->setTextColor(v < FORK_SAY_LOW ? UI_BAR_BAD : UI_INK);
  btlTextAt(x + 16, ty, 2, b);
  if (uiTextW(2, b) > w - 32) twOver(b);
  snprintf(b, sizeof(b), T(S_MISTAKES_FMT), pet.careMistakes);
  gfx->setTextColor(pet.careMistakes ? UI_BAR_WARN : UI_INK);
  btlTextAt(x + 16, ty + line, 2, b);
  if (uiTextW(2, b) > w - 32) twOver(b);
  uint16_t col = UI_INK;
  const char *evo = cardEvoStatus(b, sizeof(b), &col);
  gfx->setTextColor(col);
  btlTextAt(x + 16, ty + 2 * line, 2, evo);
  if (uiTextW(2, evo) > w - 32) twOver(evo);
}

// CURE: free once a day, then paid; refused without the coins.
static void centerTapCure() {
  TownCure c;
  if (townCure(pet, &c)) {
    centerCured = true;
    centerBroke = false;
    sfxPlay(SFX_MEDAL);
    uiHaptic(HAPTIC_TICK);
    return;
  }
  centerBroke = townCanCure(pet) == TOWN_NOCOINS;
  sfxPlay(SFX_DENY);
  uiHaptic(HAPTIC_DENY);
}

// --- the cafe (phase 3) ----------------------------------------------------------------------
//
// ORDER opens the menu over the scene: five rows, one per flavour, each a
// finger-sized target that buys and eats that treat (townTreat()). The rows
// mark what the creature has shown about its taste -- a heart for the
// favourite, a cross for the one it pulled a face at, a tick for the rest it
// has eaten, a ? for what it has not tried -- so the menu is where the taste
// is found out. Eating closes the menu so the reaction can be seen.

// The flavours' colours: the games' berry colours, as on the chalkboard.
static uint16_t flavorColor(uint8_t f) {
  static const uint16_t C[FLAVOR_COUNT] = { C565(232, 96, 76), C565(91, 143, 224), TW_PINK,
                                            C565(78, 154, 90), TW_YELLOW };
  return f < FLAVOR_COUNT ? C[f] : UI_INK_SOFT;
}

// A treat: a little cake in the flavour's colour, with a cherry.
static void twCake(int cx, int cy, int r, uint16_t c) {
  gfx->fillRoundRect(cx - r - 2, cy - r / 2 - 2, 2 * r + 4, r + r / 2 + 4, r / 2, TW_INK);
  gfx->fillRoundRect(cx - r, cy - r / 2, 2 * r, r + r / 2, r / 2 - 1, TW_CREAM);
  gfx->fillRoundRect(cx - r, cy - r / 2, 2 * r, r / 2 + 2, r / 3, c);
  gfx->fillCircle(cx, cy - r / 2 - r / 4, r / 4 + 2, TW_INK);
  gfx->fillCircle(cx, cy - r / 2 - r / 4, r / 4, TW_RED);
}

// The menu's rows: where they go, so the frame and tests agree.
struct CafeMenuLayout { int x, y, w, h, rowY0, rowH, rowGap; };
static CafeMenuLayout cafeMenuLayout(const PlaceLayout &P) {
  CafeMenuLayout M;
  M.x = 12; M.w = 442;
  M.y = P.sceneY;
  M.h = P.leaveY - 16 - M.y - UI_CHUNK_SHADOW;
  M.rowGap = 10;
  M.rowY0 = M.y + 92;
  const int room = M.y + M.h - 16 - M.rowY0;
  M.rowH = (room - (FLAVOR_COUNT - 1) * M.rowGap) / FLAVOR_COUNT;
  if (M.rowH > UI_TAP_FINGER + 10) M.rowH = UI_TAP_FINGER + 10;
  return M;
}

// `gift`: the same menu in the park on a live visit (phase 9), a treat for the
// friend's pet. Their taste is unknown here, so it shows no marks; the hint
// names whom it is for; and a row is a TWH_GIFTROW.
static void renderCafeMenu(const PlaceLayout &P, bool gift = false) {
  const CafeMenuLayout M = cafeMenuLayout(P);
  uiChunkyBox(M.x, M.y, M.w, M.h, 18, C565(47, 59, 53), false);   // the chalkboard
  gfx->setTextColor(UI_WHITE);
  const char *title = gift ? FT(FS_VISIT_GIFT) : FT(FS_CAFE_MENU);
  btlTextAt(M.x + 22, M.y + 18, 3, title);
  // the purse, at the right of the title
  char coins[16];
  snprintf(coins, sizeof(coins), "%lu", (unsigned long)forkData.st.coins);
  const int cw = uiTextW(2, coins) + 46, cx = M.x + M.w - 20 - cw;
  gfx->fillRoundRect(cx, M.y + 16, cw, 30, 15, TW_BUTTER);
  gfx->fillCircle(cx + 16, M.y + 31, 8, TW_YELLOW);
  gfx->drawCircle(cx + 16, M.y + 31, 8, TW_INK);
  gfx->setTextColor(UI_INK);
  btlTextAt(cx + 32, M.y + 24, 2, coins);
  if (M.x + 22 + uiTextW(3, title) + 12 > cx) twOver(title);
  // the hint, or why the last tap could not pay
  const bool broke = gift ? giftBroke : cafeBroke;
  char gh[48];
  if (gift) {
    const Friend *fr = visitFriend >= 0 ? friendAt((uint8_t)visitFriend) : nullptr;
    const int16_t fd = fr ? friendPet(*fr) : 0;
    snprintf(gh, sizeof(gh), FT(FS_VISIT_GIFT_HINT_FMT), fd ? DEX_TBL[fd].name : visitWho);
  }
  const char *hint = broke ? FT(FS_CAFE_NOCOINS) : gift ? gh : FT(FS_CAFE_HINT);
  gfx->setTextColor(broke ? C565(255, 150, 130) : C565(190, 206, 198));
  btlTextAt(M.x + 22, M.y + 58, 2, hint);
  if (uiTextW(2, hint) > M.w - 44) twOver(hint);

  const bool afford = forkData.st.coins >= TOWN_TREAT_PRICE;
  const uint8_t tried = townTasteTried(pet);
  for (uint8_t f = 0; f < FLAVOR_COUNT; f++) {
    const int ry = M.rowY0 + f * (M.rowH + M.rowGap), rx = M.x + 16, rw = M.w - 32;
    uiChunkyBox(rx, ry, rw, M.rowH - UI_CHUNK_SHADOW, 14, afford ? UI_WHITE : C565(222, 222, 216), false);
    const int mid = ry + (M.rowH - UI_CHUNK_SHADOW) / 2;
    twCake(rx + 36, mid + 4, 18, flavorColor(f));
    const char *nm = flavorName(f);
    gfx->setTextColor(afford ? UI_INK : UI_INK_SOFT);
    btlTextAt(rx + 72, mid - 12, 3, nm);
    // the price, at the right
    char pr[8];
    snprintf(pr, sizeof(pr), "%u", (unsigned)TOWN_TREAT_PRICE);
    const int pw = (int)strlen(pr) * 12, px = rx + rw - 18 - pw;
    gfx->fillCircle(px - 16, mid, 9, TW_YELLOW);
    gfx->drawCircle(px - 16, mid, 9, TW_INK);
    gfx->setTextColor(afford ? UI_INK : UI_BAR_BAD);
    btlTextAt(px, mid - 8, 2, pr);
    // what it has shown about this flavour, left of the price
    const int mx = px - 56;
    if (gift) {
      // a gift: their taste is theirs to show
    } else if (!((tried >> f) & 1)) {
      gfx->setTextColor(UI_INK_SOFT);
      btlTextAt(mx - 9, mid - 12, 3, "?");
    } else {
      const uint8_t like = townTasteOf(pet, f);
      if (like == TOWN_LIKE) twHeart(mx, mid, 12, TW_PINK);
      else if (like == TOWN_DISLIKE) {
        for (int o = -2; o <= 2; o++) {
          gfx->drawLine(mx - 9 + o, mid - 9, mx + 9 + o, mid + 9, TW_SLATE);
          gfx->drawLine(mx + 9 + o, mid - 9, mx - 9 + o, mid + 9, TW_SLATE);
        }
      } else {
        for (int o = -2; o <= 2; o++) {
          gfx->drawLine(mx - 10, mid + o, mx - 3, mid + 7 + o, UI_BAR_OK);
          gfx->drawLine(mx - 3, mid + 7 + o, mx + 10, mid - 8 + o, UI_BAR_OK);
        }
      }
    }
    if (rx + 72 + uiTextW(3, nm) + 12 > mx - 14) twOver(nm);
    twHit(rx, ry, rw, M.rowH, gift ? TWH_GIFTROW : TWH_TREAT, f);
  }
}

// The pet's line after a treat.
static const char *cafeSay(const TownTreat &t) {
  if (t.sick) return FT(FS_TOWN_SAY_SICK);
  if (t.capped) return FT(FS_CAFE_SAY_FULL);
  switch (t.like) {
    case TOWN_LIKE:    return FT(FS_CAFE_SAY_LOVE);
    case TOWN_DISLIKE: return FT(FS_CAFE_SAY_YUCK);
    default:           return FT(FS_CAFE_SAY_MEH);
  }
}
// How it moves for a moment after a treat: a hop, a wince, or eating.
static uint8_t cafeAct() {
  if (cafeLast.flavor == FLAVOR_NONE || (uint32_t)(millis() - cafeAt) >= TW_REACT_MS) return PMD_IDLE;
  return cafeLast.like == TOWN_LIKE ? PMD_HOP : cafeLast.like == TOWN_DISLIKE ? PMD_HURT : PMD_EAT;
}

// ORDER, or a row of the menu.
static void cafeTapTreat(uint8_t flavor) {
  TownTreat t;
  if (!townTreat(pet, flavor, &t)) {
    cafeBroke = townCanTreat(pet) == TOWN_NOCOINS;
    sfxPlay(SFX_DENY);
    uiHaptic(HAPTIC_DENY);
    return;
  }
  cafeLast = t;
  cafeAt = millis();
  cafeBroke = false;
  cafeMenu = false;
  sfxPlay(SFX_TAP);
  uiHaptic(HAPTIC_TICK);
}

// --- the park (phase 4) ----------------------------------------------------------------------
//
// PLAY: a finger that goes down in the park's scene is the park's until it
// lifts (the sketch's touch loop asks townParkFingerAt()), so a flick throws
// the ball instead of turning into a swipe along the tabs. A flick throws it
// the way the finger went; a tap throws it to where the finger was, or greets
// the wanderer under it. The pet runs to the ball and brings it back, and only
// then is the fetch counted (townPlay()). The whole run is worked out from the
// time of the throw, so a frame dropped or skipped changes nothing.
//
// WANDERERS: townWanderersNow(), asked again only when the hour, the day, the
// weather or the region changes, and put on the MET list as they are seen.

#define PK_FLY_MS     600    // the ball in the air
#define PK_RUN_PXMS   45     // the pet's run, px per 100 ms
#define PK_FLICK_PX   30     // a finger that moved less than this is a tap
static bool parkBusy = false;            // a ball is out: thrown, chased or carried
static int parkFromX = 0, parkFromY = 0, parkToX = 0, parkToY = 0, parkArc = 80;
static uint64_t parkThrowAt = 0;
static TownPlay parkLast;
static bool parkPlayed = false;          // a fetch has finished on this visit
static bool parkTired = false;           // the last throw was refused: too tired
static uint64_t parkAt = 0;              // when the last fetch finished, or was refused
static int8_t parkGreet = -1;            // the wanderer greeted, or -1
static uint64_t parkGreetAt = 0;
static int16_t parkWho[TOWN_WANDER_MAX];
static uint8_t parkWhoN = 0;
static uint32_t parkWhoKey = 0xFFFFFFFFu;
static uint8_t parkCond = TOWN_PARK_DAY;
// A friend's pet on a visit (fork_friends.h, phase 8): who, and the last tap on it.
static int16_t parkFriend = -1;          // friendAt() index, or -1
static uint64_t parkFriendAt = 0;        // when it was last tapped; 0 = not this visit
static bool parkFriendFun = false;       // that tap raised the friendship
// A live visit (phase 9): whose pet runs for the ball out now, where it runs
// from, the friend's throw waiting for the ball to come home, and whether the
// friend has gone (their pet leaves the park with them).
static uint8_t parkRunner = 0;           // 0 this phone's pet, 1 the friend's
static int parkRunHome = 0;
static bool parkPendOk = false;
static VisitThrow parkPend;
static bool parkVisitOver = false;
static bool parkNextFriend = true;       // whose turn my next throw is, when both can play

// For tests.
bool uiParkBusy() { return parkBusy; }
const TownPlay &uiParkLast() { return parkLast; }
bool uiParkPlayed() { return parkPlayed; }
int8_t uiParkGreeted() { return parkGreet; }
uint8_t uiParkWho(int16_t *out) { for (uint8_t i = 0; i < parkWhoN; i++) out[i] = parkWho[i]; return parkWhoN; }

static void parkReset() {
  parkBusy = parkPlayed = parkTired = false;
  parkGreet = -1;
  parkLast = TownPlay();
  parkWhoKey = 0xFFFFFFFFu;
  parkFriend = -1;
  parkFriendAt = 0;
  parkFriendFun = false;
  parkRunner = 0;
  parkPendOk = false;
  parkVisitOver = false;
  giftMenu = giftBroke = false;
}

// Who is out, asked again only when what decides it has changed.
static void parkRefreshWho() {
  const uint32_t e = pet.lastSeenEpoch;
  parkCond = townParkCondition(forkWeather(), forkSkyPhase(e));
  const uint32_t key = (e / 3600u) * 0x9E3779B1u ^ (uint32_t)parkCond << 24 ^ (uint32_t)pet.region << 16;
  if (key == parkWhoKey) return;
  parkWhoKey = key;
  parkWhoN = townWanderersNow(pet, parkWho);
  townParkSee(pet);
  if (parkGreet >= parkWhoN) parkGreet = -1;
  const int16_t was = parkFriend;
  parkFriend = friendVisitor(townDayOf(pet));
  if (parkFriend != was) parkFriendAt = 0;
}
// The friend in the park: the live one during a visit, nobody once they have
// gone home, else the day's snapshot visitor (parkRefreshWho()).
static void parkWhoFriend() {
  if (visitLive()) {
    if (parkFriend != visitFriend) { parkFriend = visitFriend; parkFriendAt = 0; }
  } else if (parkVisitOver) parkFriend = -1;
}

// The scene's box and the places in it, the same for the frame and the finger.
struct ParkGeom { int x, y, w, h, floorY, homeX, petH, ballY; };
static ParkGeom parkGeom() {
  const PlaceLayout P = placeLayout();
  ParkGeom G;
  G.x = 12 + UI_CHUNK_LINE; G.y = P.sceneY + UI_CHUNK_LINE;
  G.w = 442 - 2 * UI_CHUNK_LINE; G.h = P.sceneH - 2 * UI_CHUNK_LINE;
  G.floorY = placeFloorY(G.y, G.h);
  G.homeX = G.x + G.w * 26 / 100;
  G.petH = G.h * 24 / 100;
  G.ballY = G.floorY + 26;
  return G;
}
// For tests: the park's scene, where a finger is the ball's.
void uiParkScene(int *x, int *y, int *w, int *h) {
  const ParkGeom G = parkGeom();
  *x = G.x; *y = G.y; *w = G.w; *h = G.h;
}
static int parkWanderX(const ParkGeom &G, uint8_t i, uint32_t now) {
  // with a friend's pet at 44%, the wanderers keep to the right of it
  const int base = G.x + G.w * (parkFriend >= 0 ? 62 + 13 * i : 56 + 16 * i) / 100;
  return base + (int)(22 * sin(now / 1700.0 + i * 2.1));
}
static int parkWanderFeet(const ParkGeom &G, uint8_t i) { return G.floorY + 8 - 14 * (i % 2); }
static int parkFriendX(const ParkGeom &G) { return G.x + G.w * 44 / 100; }
static int parkFriendFeet(const ParkGeom &G) { return G.floorY + 20; }

// Where the pet is and where the ball is at `now`, from the time of the throw.
// The pet runs out once the ball is thrown, picks it up when both have
// arrived, and walks it home. Returns true once it is home with it.
static bool parkRun(const ParkGeom &G, uint32_t now, int *petX, int *ballX, int *ballY, bool *carried, bool *left) {
  const uint32_t t = (uint32_t)(now - parkThrowAt);
  const int homeX = parkRunHome;   // this phone's pet's, or a visiting friend's (phase 9)
  const int dist = abs(parkToX - homeX);
  const uint32_t runMs = (uint32_t)dist * 100 / PK_RUN_PXMS;
  const uint32_t pick = runMs > PK_FLY_MS ? runMs : PK_FLY_MS, home = pick + runMs;
  const int dir = parkToX >= homeX ? 1 : -1;
  *carried = false;
  if (t < pick) {   // out
    const int run = (int)((uint64_t)t * PK_RUN_PXMS / 100);
    *petX = homeX + dir * (run < dist ? run : dist);
    *left = dir < 0;
  } else {          // back
    const int run = (int)((uint64_t)(t - pick) * PK_RUN_PXMS / 100);
    *petX = parkToX - dir * (run < dist ? run : dist);
    *left = dir > 0;
    *carried = true;
  }
  if (t < PK_FLY_MS) {
    const int f = (int)(t * 100 / PK_FLY_MS);
    *ballX = parkFromX + (parkToX - parkFromX) * f / 100;
    *ballY = parkFromY + (parkToY - parkFromY) * f / 100 - parkArc * 4 * f * (100 - f) / 10000;
  } else if (!*carried) {
    *ballX = parkToX; *ballY = parkToY;
  } else {
    *ballX = *petX + (*left ? -26 : 26); *ballY = G.ballY - 10;
  }
  return t >= home;
}

// The fetch ends when the pet is home with the ball: it counts then.
static void visitSay(const char *t);
static void parkLaunch(int fromX, int x, int y, int arc, uint8_t runner);

// Played together on a live visit: the friendship's day, once (friendPlayLive()).
static void visitPlayed() {
  if (!visitLive()) return;
  if (friendPlayLive((uint8_t)visitFriend, townDayOf(pet))) {
    parkFriendFun = true;
    parkFriendAt = millis();
    if (!parkFriendAt) parkFriendAt = 1;
    sfxPlay(SFX_MEDAL);
  }
}

// The friend's throw (phase 9): in park units, from where their pet stands.
static void parkPeerLaunch(const VisitThrow &t) {
  const ParkGeom G = parkGeom();
  // t.fetch is the THROWER's word: their own pet, or the other one -- mine
  const uint8_t runner = t.fetch == VISIT_FETCH_OTHER ? 0 : 1;
  parkLaunch(parkFriendX(G) - 44, G.x + (int)t.x * G.w / VISIT_X_MAX, G.floorY + 8 + t.y, t.arc, runner);
}
// A throw of the friend's arrived: now, or when the ball is home.
static void parkPeerThrow(const VisitThrow &t) {
  if (parkBusy) { parkPend = t; parkPendOk = true; return; }   // only the newest waits
  parkPeerLaunch(t);
}

static void parkTick() {
  if (!parkBusy) {
    if (parkPendOk && visitLive()) { parkPendOk = false; parkPeerLaunch(parkPend); }
    return;
  }
  const ParkGeom G = parkGeom();
  int px, bx, by; bool c, l;
  if (!parkRun(G, millis(), &px, &bx, &by, &c, &l)) return;
  parkBusy = false;
  if (parkRunner == 0) {   // this phone's pet brought it: the fetch is its own
    TownPlay t;
    if (townPlay(pet, &t)) { parkLast = t; parkPlayed = true; parkTired = false; }
    else parkTired = true;
    parkAt = millis();
  }
  visitPlayed();   // either pet: played together
}

// The ball goes from fromX to (x, y), canvas pixels kept on the grass, and
// `runner` (0 this phone's pet, 1 a visiting friend's) runs for it.
static void parkLaunch(int fromX, int x, int y, int arc, uint8_t runner) {
  const ParkGeom G = parkGeom();
  const int lo = G.x + 34, hi = G.x + G.w - 34;
  parkFromX = fromX; parkFromY = G.ballY;
  parkToX = x < lo ? lo : x > hi ? hi : x;
  const int ylo = G.floorY + 8, yhi = G.floorY + 44;
  parkToY = y < ylo ? ylo : y > yhi ? yhi : y;
  parkArc = arc;
  parkRunner = runner;
  parkRunHome = runner ? parkFriendX(G) : G.homeX;
  parkThrowAt = millis();
  parkBusy = true;
  parkGreet = -1;
  parkTired = false;
  sfxPlay(SFX_TAP);
}

// Throw the ball to (x, y) in canvas pixels. On a live visit either pet may
// run for it: they take turns while both can play, and the friend's pet goes
// alone when this one is too tired. The friend's phone is told whose turn it
// was, so both screens show the same pet running.
static void parkThrow(int x, int y, int arc) {
  if (parkBusy) return;
  const ParkGeom G = parkGeom();
  const bool mine = townCanPlay(pet) == TOWN_OK;
  const bool theirs = visitLive() && gVisit.peerCanPlay;
  if (!mine && !theirs) {
    parkTired = true;
    parkAt = millis();
    sfxPlay(SFX_DENY);
    uiHaptic(HAPTIC_DENY);
    return;
  }
  const uint8_t runner = mine && theirs ? (parkNextFriend ? 1 : 0) : mine ? 0 : 1;
  if (mine && theirs) parkNextFriend = !parkNextFriend;
  parkLaunch(G.homeX + 44, x, y, arc, runner);
  uiHaptic(HAPTIC_TICK);
  if (visitLive()) {
    const int px = (parkToX - G.x) * VISIT_X_MAX / G.w, py = parkToY - (G.floorY + 8);
    gVisit.throwBall((uint16_t)(px < 0 ? 0 : px), (uint8_t)(py < 0 ? 0 : py), (uint8_t)(arc > 255 ? 255 : arc),
                     runner ? VISIT_FETCH_OTHER : VISIT_FETCH_THROWER);
  }
}

// For the sketch's touch loop: does a finger going down here belong to the park?
bool townParkFingerAt(int16_t x, int16_t y) {
  if (!townOpen || townPlace != TOWN_PARK || townWalkTo != TW_NONE || giftMenu) return false;
  const ParkGeom G = parkGeom();
  return x >= G.x && x < G.x + G.w && y >= G.y && y < G.y + G.h;
}
// ...and what it did when it lifted: a tap, or a flick from (x0, y0) to (x1, y1).
void townParkRelease(int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
  const int dx = x1 - x0, dy = y1 - y0;
  if (abs(dx) < PK_FLICK_PX && abs(dy) < PK_FLICK_PX) { townTap(x0, y0); return; }
  // The way the finger went, further for a longer flick; an upward flick
  // throws it higher.
  const ParkGeom G = parkGeom();
  const int arc = 60 + (dy < 0 ? (-dy > 300 ? 150 : -dy / 2) : 0);
  parkThrow(G.homeX + 44 + dx * 3 / 2, G.floorY + 26 + dy / 8, arc);
}

static void parkGreetTap(uint8_t i) {
  if (i >= parkWhoN) return;
  parkGreet = (int8_t)i;
  parkGreetAt = millis();
  sfxPlay(SFX_TAP);
  uiHaptic(HAPTIC_TICK);
}

// For tests: the visitor this frame, and what the last tap on it did.
int16_t uiParkFriend() { return parkFriend; }
bool uiParkFriendFun() { return parkFriendFun; }

// Playing with a friend's pet: the friendship rises once a day (friendPlay()).
static void parkFriendTap() {
  if (parkFriend < 0) return;
  parkFriendFun = visitLive() ? friendPlayLive((uint8_t)parkFriend, townDayOf(pet)) > 0
                              : friendPlay((uint8_t)parkFriend, townDayOf(pet));
  parkFriendAt = millis();
  if (!parkFriendAt) parkFriendAt = 1;
  sfxPlay(parkFriendFun ? SFX_MEDAL : SFX_TAP);
  uiHaptic(HAPTIC_TICK);
}
static bool parkSharesType(int16_t a, int16_t b) {
  const DexEntry &x = DEX_TBL[a], &y = DEX_TBL[b];
  return x.type1 == y.type1 || (y.type2 != T_NONE && x.type1 == y.type2) ||
         (x.type2 != T_NONE && (x.type2 == y.type1 || x.type2 == y.type2));
}

// The park's weather and light, over the sky drawn by insidePark().
static uint16_t parkSkyColor(uint8_t cond) {
  switch (cond) {
    case TOWN_PARK_NIGHT: return C565(44, 56, 104);
    case TOWN_PARK_DUSK:  return C565(246, 170, 140);
    case TOWN_PARK_DAWN:  return C565(255, 212, 176);
    case TOWN_PARK_RAIN:
    case TOWN_PARK_STORM: return C565(150, 164, 186);
    case TOWN_PARK_SNOW:  return C565(206, 218, 232);
    case TOWN_PARK_FOG:   return C565(204, 208, 212);
    default:              return TW_SKY;
  }
}
static void parkWeather(const ParkGeom &G, uint32_t now) {
  if (parkCond == TOWN_PARK_RAIN || parkCond == TOWN_PARK_STORM) {
    for (int i = 0; i < 26; i++) {
      const int rx = G.x + (i * 97 + (int)(now / 9)) % G.w;
      const int ry = G.y + (i * 53 + (int)(now / 4)) % (G.h - 20);
      gfx->drawLine(rx, ry, rx - 4, ry + 12, C565(220, 232, 250));
      gfx->drawLine(rx + 1, ry, rx - 3, ry + 12, C565(220, 232, 250));
    }
  } else if (parkCond == TOWN_PARK_SNOW) {
    for (int i = 0; i < 30; i++) {
      const int sx = G.x + (i * 89 + (int)(18 * sin(now / 900.0 + i))) % G.w;
      const int sy = G.y + (i * 61 + (int)(now / 30)) % (G.h - 10);
      if (sx > G.x && sx < G.x + G.w) gfx->fillCircle(sx, sy, 3, UI_WHITE);
    }
  } else if (parkCond == TOWN_PARK_FOG) {
    for (int b = 0; b < 3; b++)
      for (int x = G.x + (b * 37) % 60; x < G.x + G.w - 50; x += 120)
        gfx->fillRoundRect(x, G.floorY - 70 + b * 22, 90, 14, 7, C565(232, 234, 236));
  }
}

// A ball: red top, white bottom, the band and the button.
static void parkBall(int cx, int cy) {
  twBallAt(cx, cy, 10, TW_RED, 3, 4);
}

// The scene's live part: the wanderers, the pet, the ball. Returns where the
// pet is, for its bubble.
static void parkDraw(const ParkGeom &G) {
  const uint32_t now = millis();
  parkWeather(G, now);
  // the ball's run, whoever is running it
  int runX = parkRunHome, bx = G.homeX + 44, by = G.ballY;
  bool carried = false, left = false;
  if (parkBusy) parkRun(G, now, &runX, &bx, &by, &carried, &left);
  // the wanderers, behind the pet
  for (uint8_t i = 0; i < parkWhoN; i++) {
    const int wx = parkWanderX(G, i, now);
    int feet = parkWanderFeet(G, i);
    const bool greeted = parkGreet == (int8_t)i && (uint32_t)(now - parkGreetAt) < TW_REACT_MS;
    if (greeted) feet -= (int)(18 * fabs(sin((now - parkGreetAt) / 160.0)));
    const bool right = cos(now / 1700.0 + i * 2.1) > 0;
    gfx->fillRoundRect(wx - 22, parkWanderFeet(G, i) - 5, 44, 10, 5, TW_GRASS_DK);
    if (const uint8_t *th = thumbs.get(parkWho[i])) {
      const int S = 3;
      drawForkThumbFacing(th, wx, feet - (forkThumbFeet(th) - th[1] / 2) * S, S, right);
    } else {
      gfx->fillCircle(wx, feet - 22, 20, TW_INK);
      gfx->fillCircle(wx, feet - 22, 17, TW_STONE);
    }
    if (greeted) {
      if (!pet.isEgg() && parkSharesType(pet.speciesId, parkWho[i])) twHeart(wx, feet - 110, 12, TW_PINK);
      else {
        gfx->fillRoundRect(wx - 9, feet - 130, 18, 34, 8, TW_INK);
        gfx->fillRoundRect(wx - 5, feet - 126, 10, 20, 4, TW_YELLOW);
        gfx->fillCircle(wx, feet - 100, 5, TW_YELLOW);
      }
    }
    twHit(wx - UI_TAP_FINGER / 2, feet - UI_TAP_FINGER + 10, UI_TAP_FINGER, UI_TAP_FINGER, TWH_WANDER, i);
  }
  // a friend's pet on a visit, with its trainer's name over it
  if (const Friend *fr = parkFriend >= 0 ? friendAt((uint8_t)parkFriend) : nullptr) {
    const bool running = parkBusy && parkRunner == 1;   // a live visit's fetch
    const int fx = running ? runX : parkFriendX(G);
    int feet = parkFriendFeet(G);
    const bool hop = !running && parkFriendAt && (uint32_t)(now - parkFriendAt) < TW_REACT_MS;
    if (hop) feet -= (int)(18 * fabs(sin((now - parkFriendAt) / 160.0)));
    bool shiny = false;
    const int16_t d = friendPet(*fr, &shiny);
    gfx->fillRoundRect(fx - 24, parkFriendFeet(G) - 5, 48, 10, 5, TW_GRASS_DK);
    int top = feet - 60;
    if (const uint8_t *th = thumbs.get(d)) {
      const int S = 3;
      const int y0 = feet - (forkThumbFeet(th) - th[1] / 2) * S;
      drawForkThumbFacing(th, fx, y0, S, running && !left);
      top = y0 - th[1] * S / 2;
    } else {
      gfx->fillCircle(fx, feet - 22, 20, TW_INK);
      gfx->fillCircle(fx, feet - 22, 17, TW_PEACH);
    }
    const char *nm = fr->card.name[0] ? fr->card.name : T(S_TRAINER);
    const int nw = uiTextW(2, nm) + 24;
    twChip(fx - nw / 2, top - 36, C565(255, 222, 234), TW_PINK_DK, nm);
    if (hop && parkFriendFun) twHeart(fx + nw / 2 + 6, top - 30, 10, TW_PINK);
    twHit(fx - UI_TAP_FINGER / 2, feet - UI_TAP_FINGER + 10, UI_TAP_FINGER, UI_TAP_FINGER, TWH_VISITOR);
    (void)shiny;
  }
  // the pet and the ball
  int px = G.homeX;
  uint8_t act = PMD_IDLE;
  if (parkBusy && parkRunner == 0) {
    px = runX;
    act = left ? PMD_WALKL : PMD_WALKR;
  } else if (parkBusy) {
    act = PMD_HOP;   // the friend's pet is running: this one cheers it on
  } else if (visitAteAt && (uint32_t)(now - visitAteAt) < TW_REACT_MS) {
    act = visitAte.like == TOWN_LIKE ? PMD_HOP : visitAte.like == TOWN_DISLIKE ? PMD_HURT : PMD_EAT;
  } else if ((parkPlayed && parkLast.joy && (uint32_t)(now - parkAt) < TW_REACT_MS) ||
             (parkGreet >= 0 && (uint32_t)(now - parkGreetAt) < TW_REACT_MS) ||
             (parkFriendAt && (uint32_t)(now - parkFriendAt) < TW_REACT_MS)) {
    act = PMD_HOP;
  }
  if (!pet.isEgg()) twPet(px, G.floorY + 34, G.petH, act);
  if (visitAteAt && (uint32_t)(now - visitAteAt) < TW_REACT_MS) twCake(px + 38, G.floorY + 18, 14, flavorColor(visitAte.flavor));
  if (!(parkBusy && (uint32_t)(now - parkThrowAt) < PK_FLY_MS)) gfx->fillRoundRect(bx - 12, by + 8, 24, 6, 3, TW_GRASS_DK);
  parkBall(bx, by);
  (void)carried;
  // the hint, in the sky, while the ball waits
  if (!parkBusy && !parkPlayed) {
    const char *h = FT(FS_PARK_HINT);
    const int w = uiTextW(2, h) + 24;
    twChip(G.x + G.w - 14 - w, G.y + 12, UI_WHITE, UI_INK, h);
    if (w > G.w - 28) twOver(h);
  }
}

// The pet's line in the park: the latest of a fetch, a refusal or a greeting,
// else what it thought of coming.
static const char *parkSay(char *buf, size_t n) {
  // a live visit's news (a gift, its answer, the friend going home) for a moment
  if (visitLineAt && (uint32_t)(millis() - visitLineAt) < TW_VISIT_SAY_MS) return visitLine;
  // a friend's pet: the latest tap on it wins over everything before it
  const Friend *fr = parkFriend >= 0 ? friendAt((uint8_t)parkFriend) : nullptr;
  if (fr && parkFriendAt && parkFriendAt >= parkAt && parkFriendAt >= parkGreetAt) {
    if (!parkFriendFun) return FT(FS_FRIEND_DONE);
    snprintf(buf, n, FT(FS_FRIEND_FUN_FMT), DEX_TBL[friendPet(*fr)].name);
    return buf;
  }
  const bool greet = parkGreet >= 0 && parkGreet < parkWhoN && ((!parkPlayed && !parkTired) || parkGreetAt > parkAt);
  if (greet) {
    const int16_t d = parkWho[parkGreet];
    snprintf(buf, n, FT(!pet.isEgg() && parkSharesType(pet.speciesId, d) ? FS_PARK_SAY_PAL_FMT : FS_PARK_SAY_HI_FMT),
             DEX_TBL[d].name);
    return buf;
  }
  if (parkTired) return FT(FS_PARK_SAY_TIRED);
  if (parkPlayed) {
    if (parkLast.sick) return FT(FS_TOWN_SAY_SICK);
    return parkLast.capped ? FT(FS_TOWN_SAY_DONE) : FT(FS_PARK_SAY_AGAIN);
  }
  // nothing done yet: a visiting friend's pet is news. It remembers one it has
  // played with before.
  if (fr) {
    snprintf(buf, n, FT(fr->points ? FS_FRIEND_AGAIN_FMT : FS_FRIEND_VISIT_FMT), DEX_TBL[friendPet(*fr)].name);
    return buf;
  }
  return nullptr;
}

// TRAIN: upstream's training menu, over the park. Leaving it, or the game
// it opens, uncovers the park.
static void parkTrain() {
  if (pet.isEgg() || pet.sleeping || pet.ceremony) { sfxPlay(SFX_DENY); uiHaptic(HAPTIC_DENY); return; }
  sfxPlay(SFX_TAP);
  trainOpen = true;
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
  twOverflow = nullptr;
  gfx->fillScreen(UI_BG_DAY);
  const uint8_t p = townPlace;
  if (p == TOWN_PARK) { parkRefreshWho(); parkWhoFriend(); }   // before the plate, which counts them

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
  if (p == TOWN_PARK) {   // how many species the park has shown, ever
    char m[24];
    snprintf(m, sizeof(m), FT(FS_PARK_MET_FMT), (unsigned)townMetCount());
    const int mw = uiTextW(2, m) + 24;
    twChip(px + pw - 16 - mw, P.headY + (P.headH - 3 - 30) / 2, UI_WHITE, TW_GREEN, m);
    if (px + 18 + uiTextW(3, placeName(p)) + 12 > px + pw - 16 - mw) twOver(m);
  }

  // the inside, with the pet in it
  const int sx = 12, sw = 442;
  gfx->fillRoundRect(sx, P.sceneY + UI_CHUNK_SHADOW, sw, P.sceneH, 18, UI_INK);
  gfx->fillRoundRect(sx, P.sceneY, sw, P.sceneH, 18, UI_INK);
  const int ix = sx + UI_CHUNK_LINE, iy = P.sceneY + UI_CHUNK_LINE, iw = sw - 2 * UI_CHUNK_LINE, ih = P.sceneH - 2 * UI_CHUNK_LINE;
  switch (p) {
    case TOWN_MART: insideMart(ix, iy, iw, ih); break;
    case TOWN_CAFE: insideCafe(ix, iy, iw, ih); break;
    case TOWN_PARK: insidePark(ix, iy, iw, ih, parkSkyColor(parkCond)); break;
    default:        insideCenter(ix, iy, iw, ih); break;
  }
  const int floorY = placeFloorY(iy, ih);
  const int petX = ix + iw * 26 / 100;
  const int petH = ih * 24 / 100;
  const bool ate = p == TOWN_CAFE && cafeLast.flavor != FLAVOR_NONE;
  const bool park = p == TOWN_PARK;
  if (park) parkDraw(parkGeom());
  else if (!pet.isEgg()) twPet(petX, floorY + 34, petH, ate ? cafeAct() : PMD_IDLE);
  const int sayY = floorY + 34 - petH - 76;
  char parkLine[64];
  const char *pl = park ? parkSay(parkLine, sizeof(parkLine)) : nullptr;
  twBubble(petX + 40, sayY, 230, pl ? pl : ate ? cafeSay(cafeLast) : twSay(townLast));
  if (ate) twCake(petX + 64, floorY + 18, 14, flavorColor(cafeLast.flavor));
  // the favourite found just now, on the floor in its flavour's colour
  if (ate && cafeLast.found) {
    const uint8_t k = townTasteKnown(pet);
    char f[40];
    if (k < FLAVOR_COUNT) snprintf(f, sizeof(f), FT(FS_TASTE_LOVES_FMT), flavorName(k));
    else snprintf(f, sizeof(f), "%s", FT(FS_TASTE_ANY));
    const int fw = uiTextW(2, f) + 24;
    twChip(ix + (iw - fw) / 2, floorY + 70, k < FLAVOR_COUNT ? flavorColor(k) : TW_SLATE, UI_WHITE, f);
    if (fw > iw - 16) twOver(f);
  }
  if (p == TOWN_CENTER) {
    nurseSay(ix, iw, sayY - 34);
    centerCheckup(ix + 14, floorY + 52, iw - 28, iy + ih - 14 - (floorY + 52));
  }
  if (p == TOWN_MART) {
    martClerkSay(ix, iw, sayY - 34);
    martDealCard(ix + 14, floorY + 52, iw - 28, iy + ih - 14 - (floorY + 52));
  }

  // what the outing gave, under the scene
  int cx = 24;
  const int cy = P.leaveY - 50;
  char b[32];
  // after a treat, what the treat did; the favourite found shows as a chip of its own
  // a gift from a visiting friend counts as a treat eaten, and shows as one
  const bool gifted = park && visitAteAt && (!parkPlayed || visitAteAt > parkAt);
  const bool fetched = park && parkPlayed && !gifted;
  const uint8_t gJoy = gifted ? visitAte.joy : fetched ? parkLast.joy : ate ? cafeLast.joy : townLast.joy;
  const uint8_t gBond = gifted ? visitAte.bond : fetched ? 0 : ate ? cafeLast.bond : townLast.bond;
  if (gifted && visitAte.food) { snprintf(b, sizeof(b), FT(FS_CAFE_FOOD_FMT), visitAte.food); cx += twChip(cx, cy, UI_BAR_WARN, UI_WHITE, b) + 12; }
  if (ate && cafeLast.food) { snprintf(b, sizeof(b), FT(FS_CAFE_FOOD_FMT), cafeLast.food); cx += twChip(cx, cy, UI_BAR_WARN, UI_WHITE, b) + 12; }
  if (gJoy) { snprintf(b, sizeof(b), FT(FS_TOWN_JOY_FMT), gJoy); cx += twChip(cx, cy, C565(224, 86, 154), UI_WHITE, b) + 12; }
  if (gBond) { snprintf(b, sizeof(b), FT(FS_TOWN_BOND_FMT), gBond); cx += twChip(cx, cy, UI_PHONE_NAVY, UI_WHITE, b) + 12; }
  if (park && (visitLive() || parkVisitOver) && !gJoy && !gBond && !(gifted && visitAte.food)) {
    // on a visit, with whom -- and nothing about outings, which a visit is not
    snprintf(b, sizeof(b), FT(FS_VISIT_WITH_FMT), visitWho);
    const int w = twChip(cx, cy, visitLive() ? C565(255, 222, 234) : C565(222, 222, 216), TW_PINK_DK, b);
    if (cx + w > 442) twOver(b);
  } else if (gifted ? !visitAte.joy && !visitAte.bond && !visitAte.food
                    : fetched ? !parkLast.joy : !ate && !townLast.joy && !townLast.bond) {
    gfx->setTextSize(2);
    gfx->setTextColor(UI_INK_SOFT);
    btlTextAt(24, cy + 8, 2, FT(FS_TOWN_CAPPED));
  }

  // the cafe's menu, over the scene and the chips
  if (p == TOWN_CAFE && cafeMenu) {
    gfx->fillRect(0, P.sceneY - 4, 466, P.leaveY - P.sceneY, UI_BG_DAY);   // the scene's corners too
    renderCafeMenu(P);
  }
  // ...and the park's gift menu on a live visit, the same chalkboard
  const bool live = park && visitLive();
  if (!live) giftMenu = false;
  if (live && giftMenu) {
    gfx->fillRect(0, P.sceneY - 4, 466, P.leaveY - P.sceneY, UI_BG_DAY);
    renderCafeMenu(P, true);
  }

  // LEAVE, the whole width -- or at the Mart and the cafe, the right half,
  // with SHOP or ORDER beside it
  const bool cure = p == TOWN_CENTER && forkSick(pet);
  const bool shop = p == TOWN_MART || p == TOWN_CAFE || p == TOWN_PARK || cure;
  const int lx = shop ? 12 + 221 + 8 : 12, lw = shop ? 442 - 221 - 8 : 442;
  uiChunkyBox(lx, P.leaveY, lw, P.leaveH, 18, UI_BAR_OK, false);
  gfx->setTextColor(UI_WHITE);
  gfx->setTextSize(3);
  const char *lv = FT(FS_TOWN_LEAVE);
  gfx->setCursor(lx + lw / 2 - (int)strlen(lv) * 9, P.leaveY + (P.leaveH - 3 - 24) / 2);
  gfx->print(lv);
  if (uiTextW(3, lv) > lw - 32) twOver(lv);
  twHit(lx, P.leaveY, lw, P.leaveH + UI_CHUNK_SHADOW, TWH_LEAVE);
  if (shop) {
    const bool cafe = p == TOWN_CAFE;
    // on a live visit the park's button is GIFT, greyed while one is on its way
    const bool sending = live && gVisit.giftPending();
    uiChunkyBox(12, P.leaveY, 221, P.leaveH, 18,
                sending ? C565(200, 196, 204) : cure ? TW_RED : cafe || live ? TW_PINK : park ? TW_GREEN : TW_BLUE,
                (cafe && cafeMenu) || (live && giftMenu));
    const char *sh = cure ? FT(FS_CENTER_CURE) : cafe ? FT(FS_CAFE_ORDER) : live ? FT(FS_VISIT_GIFT)
                   : park ? FT(FS_PARK_TRAIN) : FT(FS_SHOP);
    gfx->setTextColor(UI_WHITE);
    gfx->setCursor(12 + 221 / 2 - (int)strlen(sh) * 9, P.leaveY + (P.leaveH - 3 - 24) / 2);
    gfx->print(sh);
    if (uiTextW(3, sh) > 221 - 32) twOver(sh);
    twHit(12, P.leaveY, 221, P.leaveH + UI_CHUNK_SHADOW,
          cure ? TWH_CURE : cafe ? TWH_ORDER : live ? TWH_GIFT : park ? TWH_TRAIN : TWH_SHOP);
    if (cure) {   // its price, as a tag on the button's top edge
      char pr[12];
      if (townCureFree(pet)) snprintf(pr, sizeof(pr), "%s", FT(FS_CENTER_FREE));
      else snprintf(pr, sizeof(pr), "%u", (unsigned)TOWN_CURE_PRICE);
      const int tw = uiTextW(2, pr) + 24;
      twChip(12 + 221 - tw - 10, P.leaveY - 18, townCureFree(pet) ? UI_BAR_OK : UI_BAR_WARN, UI_WHITE, pr);
    }
  }
  uiChrome();
  gfx->flush();
}

// --- the friend list (fork_friends.h, phase 8) -------------------------------------------------
//
// Everyone met in the link room or a Den raid, most recently met first: their
// card in a row, their pet under the name, the friendship as hearts. A row
// opens the whole card. Paged on the rim, as every list on the phone is.

static uint8_t friendsPage = 0;

struct FriendsLayout { int listY, rowH, rowGap, perPage; };
static FriendsLayout friendsLayout() {
  const PlaceLayout P = placeLayout();
  FriendsLayout L;
  L.listY = P.sceneY;
  L.rowGap = 12;
  L.rowH = MINI_CARD_H;
  // VISIT (phase 9) sits where a place's LEAVE does, when the phone can visit
  const int room = (forkVisitOn() ? P.leaveY - 16 : uiTabBarTop() - 20) - L.listY;
  L.perPage = (room + L.rowGap) / (L.rowH + UI_CHUNK_SHADOW + L.rowGap);
  if (L.perPage < 1) L.perPage = 1;
  return L;
}
static uint8_t friendsPages() {
  const int per = friendsLayout().perPage;
  const int n = friendsCount();
  return (uint8_t)(n ? (n + per - 1) / per : 1);
}
// uiRimTarget()'s answer for the Town: the list's page while it shows, else none.
uint8_t *townFriendsRim(uint8_t *pages) {
  if (!townOpen || townPlace != TW_FRIENDS) return nullptr;
  *pages = friendsPages();
  if (friendsPage >= *pages) friendsPage = *pages - 1;
  return &friendsPage;
}
// For tests.
bool uiTownFriends() { return townOpen && townPlace == TW_FRIENDS; }
uint8_t uiFriendsPage() { return friendsPage; }
uint8_t uiFriendsPerPage() { return (uint8_t)friendsLayout().perPage; }

static void friendOpenCard(uint8_t i) {
  const Friend *f = friendAt(i);
  if (!f) return;
  sfxPlay(SFX_TAP);
  openCardSheet(f->card, FT(FS_FRIENDS), FT(FS_FRIEND_FOOT));
}

static void renderFriends() {
  const PlaceLayout P = placeLayout();
  const FriendsLayout L = friendsLayout();
  twHitN = 0;
  twOverflow = nullptr;
  gfx->fillScreen(UI_BG_DAY);
  // the back arrow and the plate, as a place has them
  const int bs = P.headH;
  uiChunkyBox(12, P.headY, bs, bs, 16, UI_WHITE, false);
  for (int o = -2; o <= 2; o++) {
    gfx->drawLine(12 + bs / 2 + 6, P.headY + bs / 2 - 14 + o, 12 + bs / 2 - 8, P.headY + bs / 2 + o, UI_INK);
    gfx->drawLine(12 + bs / 2 - 8, P.headY + bs / 2 + o, 12 + bs / 2 + 6, P.headY + bs / 2 + 14 + o, UI_INK);
  }
  twHit(0, P.headY - 8, 12 + bs + 8, bs + 16, TWH_BACK);
  const int px = 12 + bs + 10, pw = 454 - px;
  uiChunkyBox(px, P.headY, pw, P.headH, 16, TW_PINK, false);
  gfx->setTextColor(UI_WHITE);
  btlTextAt(px + 18, P.headY + (P.headH - 3 - 24) / 2, 3, FT(FS_FRIENDS));
  char cnt[12];
  snprintf(cnt, sizeof(cnt), "%u/%u", (unsigned)friendsCount(), (unsigned)FRIENDS_MAX);
  const int cw = uiTextW(2, cnt) + 24;
  twChip(px + pw - 16 - cw, P.headY + (P.headH - 3 - 30) / 2, UI_WHITE, TW_PINK_DK, cnt);
  if (px + 18 + uiTextW(3, FT(FS_FRIENDS)) + 12 > px + pw - 16 - cw) twOver(FT(FS_FRIENDS));

  if (!friendsCount()) {
    // nobody yet: where friends come from
    const int y = L.listY + 60;
    twHeart(CX, y, 30, C565(255, 222, 234));
    gfx->setTextColor(UI_INK_SOFT);
    for (uint8_t k = 0; k < 2; k++) {
      const char *t = FT(k ? FS_FRIENDS_EMPTY2 : FS_FRIENDS_EMPTY1);
      const int w = uiTextW(2, t);
      btlTextAt(CX - w / 2, y + 60 + 30 * k, 2, t);
      if (w > 430) twOver(t);
    }
  } else {
    uint8_t order[FRIENDS_MAX];
    const uint8_t n = friendsOrder(order);
    uint8_t pages = 1;
    townFriendsRim(&pages);
    const int first = friendsPage * L.perPage;
    for (int k = 0; k < L.perPage && first + k < n; k++) {
      const uint8_t i = order[first + k];
      const Friend &f = *friendAt(i);
      const int y = L.listY + k * (L.rowH + UI_CHUNK_SHADOW + L.rowGap);
      const int16_t d = friendPet(f);
      drawMiniCard(f.card, 12, y, 442, d ? DEX_TBL[d].name : "");
      // the friendship: five hearts at the row's right, filled as earned
      const uint8_t h = friendHearts(f.points);
      for (uint8_t j = 0; j < FRIEND_HEARTS; j++) {
        const int hx = 12 + 442 - 24 - (FRIEND_HEARTS - 1 - j) * 22, hy = y + MINI_CARD_H - 22;
        twHeart(hx, hy, 9, UI_INK);
        twHeart(hx, hy, 7, j < h ? TW_PINK : UI_WHITE);
      }
      twHit(12, y, 442, L.rowH + UI_CHUNK_SHADOW, TWH_FRIEND, i);
    }
  }
  // VISIT: meet a friend in the park, live, on this Wi-Fi (phase 9). Only
  // where there is a network to visit over; greyed, saying why, when the pet
  // cannot go; and with nobody on the list there is nobody to visit.
  if (forkVisitOn()) {
    const uint8_t why = friendsCount() ? townCanEatGift(pet) : TOWN_BUSY;
    const bool ok = why == TOWN_OK;
    uiChunkyBox(12, P.leaveY, 442, P.leaveH, 18, ok ? TW_PINK : C565(200, 196, 204), false);
    const char *v = FT(FS_VISIT);
    gfx->setTextColor(UI_WHITE);
    btlTextAt(12 + 221 - uiTextW(3, v) / 2, P.leaveY + (P.leaveH - 3 - 24) / 2, 3, v);
    if (uiTextW(3, v) > 442 - 32) twOver(v);
    if (!ok && friendsCount()) {
      const char *w = twWhyNot(why);
      if (w) {
        const int ww = uiTextW(2, w) + 24;
        twChip(12 + 442 - ww - 10, P.leaveY - 18, TW_RED, UI_WHITE, w);
      }
    }
    twHit(12, P.leaveY, 442, P.leaveH + UI_CHUNK_SHADOW, TWH_VISIT);
  }
  uiChrome();
  gfx->flush();
}

// --- a live visit (fork_visit.h, phase 9) ----------------------------------------------------
//
// VISIT on the friend list opens the LOBBY: the socket is open, this phone is
// advertised, and the friends found on the same Wi-Fi are listed -- tap one to
// call them, or be called. Either way both phones land in the PARK together:
// the friend's pet stands where a snapshot visitor would, a ball either player
// throws goes to one pet or the other, and GIFT buys a treat for theirs.
//
// The visit lives while the Town shows the lobby or the park; anywhere else
// ends it (townVisitPoll()), so a pet is never "in the park" on the friend's
// phone while its player is elsewhere.

static void visitSay(const char *t) {
  snprintf(visitLine, sizeof(visitLine), "%s", t);
  visitLineAt = millis();
  if (!visitLineAt) visitLineAt = 1;
}

// The game's hooks for gVisit. known(): only a friend may come in.
static bool visitKnownHook(void *, uint32_t tid) { return friendFind(tid) >= 0; }
// eat(): the friend's gift, for this pet, by its own taste; nothing paid here.
static uint8_t visitEatHook(void *, uint8_t flavor, const TrainerCard &from) {
  TownTreat t;
  if (!townTreatGift(pet, flavor, &t)) return VISIT_GIFT_REFUSED;
  visitAte = t;
  visitAteAt = millis();
  if (!visitAteAt) visitAteAt = 1;
  char b[48];
  snprintf(b, sizeof(b), FT(FS_VISIT_FROM_FMT), from.name[0] ? from.name : visitWho);
  visitSay(b);
  sfxPlay(t.like == TOWN_LIKE ? SFX_MEDAL : SFX_TAP);
  visitPlayed();
  return t.like;
}
// paid(): my gift was eaten -- its price now, once (fork_visit.h, rule 2).
static void visitPaidHook(void *, uint8_t, uint8_t) {
  forkData.st.coins = forkData.st.coins >= TOWN_TREAT_PRICE ? forkData.st.coins - TOWN_TREAT_PRICE : 0;
  forkData.markDirty();
  forkFlush();
}

// VISIT: open the lobby.
static void visitOpenLobby() {
  gVisit.known = visitKnownHook;
  gVisit.eat = visitEatHook;
  gVisit.paid = visitPaidHook;
  gVisit.gameCtx = nullptr;
  gVisit.setCard(forkCardMine(pet));
  visitFail = forkVisitOpen() ? NETFAIL_NONE : gForkNetFail;
  visitFriend = -1;
  visitWho[0] = 0;
  townPlace = TW_VISIT;
  sfxPlay(visitFail == NETFAIL_NONE ? SFX_TAP : SFX_DENY);
}

// Both pets in the park: the friend met today (their card refreshed, as phase
// 8 does for the link room), and the lobby turns into the park.
static void visitArrive() {
  const uint32_t e = pet.lastSeenEpoch;
  visitFriend = friendMeet(gVisit.peerCard, forkRaidPlayer(), townDayOf(pet) ? townDayOf(pet) : e / 86400);
  snprintf(visitWho, sizeof(visitWho), "%s", gVisit.peerCard.name[0] ? gVisit.peerCard.name : T(S_TRAINER));
  if (visitFriend < 0) { forkVisitStop(); return; }
  if (townPlace == TW_VISIT) {
    TownOuting o;
    o.place = TOWN_PARK;
    o.like = townLikeOf(pet, TOWN_PARK);
    townLast = o;
    cafeMenu = false;
    cafeLast = TownTreat();
    parkReset();
    visitAteAt = visitLineAt = 0;
    townPlace = TOWN_PARK;
  }
  sfxPlay(SFX_MEDAL);
  uiHaptic(HAPTIC_TICK);
}
// The friend went home (or went quiet): their pet leaves the park with them.
static void visitDepart() {
  char b[48];
  snprintf(b, sizeof(b), FT(FS_VISIT_GONE_FMT), visitWho);
  visitSay(b);
  parkVisitOver = true;
  parkPendOk = false;
  if (parkBusy && parkRunner == 1) parkBusy = false;   // the ball goes home with them
  giftMenu = false;
  forkVisitStop();
  visitFriend = -1;
}
// My gift's answer: how their pet took it.
static void visitGiftAnswered(uint8_t, uint8_t reaction) {
  const Friend *fr = visitFriend >= 0 ? friendAt((uint8_t)visitFriend) : nullptr;
  const int16_t d = fr ? friendPet(*fr) : 0;
  const char *who = d ? DEX_TBL[d].name : visitWho;
  const FStrId id = reaction == TOWN_LIKE ? FS_VISIT_LOVED_FMT : reaction == TOWN_DISLIKE ? FS_VISIT_YUCK_FMT
                  : reaction == VISIT_GIFT_REFUSED ? FS_VISIT_CANT_FMT : FS_VISIT_ATE_FMT;
  char b[48];
  snprintf(b, sizeof(b), FT(id), who);
  visitSay(b);
  if (reaction != VISIT_GIFT_REFUSED) {
    parkFriendAt = millis();   // their pet hops
    if (!parkFriendAt) parkFriendAt = 1;
    visitPlayed();
  }
  sfxPlay(reaction == TOWN_LIKE ? SFX_MEDAL : SFX_TAP);
}

// Once a frame, on every screen (the sketch's loop).
void townVisitPoll(uint32_t now) {
  if (!forkFeatures() || !forkVisitIsOpen()) return;
  const bool here = townOpen && (townPlace == TW_VISIT || townPlace == TOWN_PARK);
  if (!here) { forkVisitStop(); visitFriend = -1; return; }
  gVisit.setCanPlay(townCanPlay(pet) == TOWN_OK);
  const uint8_t was = gVisit.state;
  forkVisitPoll(now);
  if (gVisit.state == VISIT_ON && (was != VISIT_ON || visitFriend < 0)) visitArrive();
  if (!forkVisitIsOpen()) return;
  if (was == VISIT_ON && gVisit.state != VISIT_ON) { visitDepart(); return; }
  if (gVisit.state == VISIT_ON) {
    VisitThrow t;
    if (gVisit.takeThrow(&t) && townPlace == TOWN_PARK) parkPeerThrow(t);
    uint8_t f, r;
    if (gVisit.takeGiftDone(&f, &r)) visitGiftAnswered(f, r);
  }
}

// GIFT, and a row of its menu.
static void giftTapRow(uint8_t flavor) {
  if (forkData.st.coins < TOWN_TREAT_PRICE) {
    giftBroke = true;
    sfxPlay(SFX_DENY);
    uiHaptic(HAPTIC_DENY);
    return;
  }
  if (!gVisit.gift(flavor)) { sfxPlay(SFX_DENY); return; }
  giftBroke = false;
  giftMenu = false;
  sfxPlay(SFX_TAP);
  uiHaptic(HAPTIC_TICK);
}

// For tests.
bool uiTownVisit() { return townOpen && townPlace == TW_VISIT; }
bool uiGiftMenu() { return giftMenu; }
int16_t uiVisitFriend() { return visitFriend; }
const char *uiVisitLine() { return visitLineAt ? visitLine : ""; }
const TownTreat &uiVisitAte() { return visitAte; }
uint8_t uiParkRunner() { return parkRunner; }

static const char *visitFailText() {
  switch (visitFail) {
    case NETFAIL_ADVENTURE: return FT(FS_NET_ADV_OPEN);
    case NETFAIL_PVP:       return FT(FS_NET_PVP_OPEN);
    default:                return FT(FS_NET_NO_START);
  }
}

static void renderVisitLobby() {
  const PlaceLayout P = placeLayout();
  const FriendsLayout L = friendsLayout();
  twHitN = 0;
  twOverflow = nullptr;
  gfx->fillScreen(UI_BG_DAY);
  const int bs = P.headH;
  uiChunkyBox(12, P.headY, bs, bs, 16, UI_WHITE, false);
  for (int o = -2; o <= 2; o++) {
    gfx->drawLine(12 + bs / 2 + 6, P.headY + bs / 2 - 14 + o, 12 + bs / 2 - 8, P.headY + bs / 2 + o, UI_INK);
    gfx->drawLine(12 + bs / 2 - 8, P.headY + bs / 2 + o, 12 + bs / 2 + 6, P.headY + bs / 2 + 14 + o, UI_INK);
  }
  twHit(0, P.headY - 8, 12 + bs + 8, bs + 16, TWH_BACK);
  const int px = 12 + bs + 10, pw = 454 - px;
  uiChunkyBox(px, P.headY, pw, P.headH, 16, TW_PINK, false);
  gfx->setTextColor(UI_WHITE);
  btlTextAt(px + 18, P.headY + (P.headH - 3 - 24) / 2, 3, FT(FS_VISIT));

  const uint8_t st = forkVisitIsOpen() ? gVisit.state : VISIT_OFF;
  // the line under the plate: what is happening
  char line[64] = "";
  const int16_t ci = gVisit.target ? friendFind(gVisit.target) : -1;
  const Friend *callee = ci >= 0 ? friendAt((uint8_t)ci) : nullptr;
  const char *calleeName = callee ? callee->card.name : visitWho[0] ? visitWho : T(S_TRAINER);
  if (visitFail != NETFAIL_NONE || st == VISIT_OFF) snprintf(line, sizeof(line), "%s", visitFailText());
  else if (st == VISIT_CALLING) snprintf(line, sizeof(line), FT(FS_VISIT_CALLING_FMT), calleeName);
  else if (st == VISIT_REFUSED) snprintf(line, sizeof(line), "%s", FT(FS_VISIT_REFUSED));
  else if (st == VISIT_LOST) snprintf(line, sizeof(line), FT(gVisit.peerLeft ? FS_VISIT_GONE_FMT : FS_VISIT_NOANSWER_FMT), calleeName);
  else snprintf(line, sizeof(line), "%s", FT(FS_VISIT_LOOKING));
  const bool trouble = visitFail != NETFAIL_NONE || st == VISIT_OFF || st == VISIT_REFUSED || st == VISIT_LOST;
  gfx->setTextColor(trouble ? TW_RED_DK : UI_INK_SOFT);
  btlTextAt(CX - uiTextW(2, line) / 2, L.listY, 2, line);
  if (uiTextW(2, line) > 430) twOver(line);
  // this phone's address, for a friend whose list does not find it
  char me[24], mine[48];
  if (!trouble && forkNetMyAddress(me, sizeof(me))) {
    snprintf(mine, sizeof(mine), FT(FS_VISIT_ME_FMT), me);
    const int w = uiTextW(2, mine) + 24;
    twChip(CX - w / 2, L.listY + 30, UI_WHITE, UI_INK_SOFT, mine);
    if (w > 442) twOver(mine);
  }

  const int y0 = L.listY + 80;
  if (st == VISIT_LOOKING) {
    uint8_t near[FRIENDS_MAX];
    const uint8_t n = forkVisitNearby(near, (uint8_t)L.perPage);
    if (!n) {
      twHeart(CX, y0 + 50, 30, C565(255, 222, 234));
      const char *t = FT(FS_VISIT_ASK);
      gfx->setTextColor(UI_INK_SOFT);
      btlTextAt(CX - uiTextW(2, t) / 2, y0 + 110, 2, t);
      if (uiTextW(2, t) > 430) twOver(t);
    } else {
      const char *t = FT(FS_VISIT_PICK);
      gfx->setTextColor(UI_INK);
      btlTextAt(24, y0 - 8, 2, t);
      if (uiTextW(2, t) > 430) twOver(t);
      for (uint8_t k = 0; k < n; k++) {
        const Friend &f = *friendAt(near[k]);
        const int y = y0 + 22 + k * (L.rowH + UI_CHUNK_SHADOW + L.rowGap);
        if (y + L.rowH > P.leaveY - 16) break;
        const int16_t d = friendPet(f);
        drawMiniCard(f.card, 12, y, 442, d ? DEX_TBL[d].name : "");
        twHit(12, y, 442, L.rowH + UI_CHUNK_SHADOW, TWH_VCALL, near[k]);
      }
    }
  } else if (callee && st == VISIT_CALLING) {
    const int16_t d = friendPet(*callee);
    drawMiniCard(callee->card, 12, y0 + 22, 442, d ? DEX_TBL[d].name : "");
  }

  // ADDRESS while looking (the friend is not listed: type theirs), else TRY AGAIN
  if (st == VISIT_LOOKING || trouble) {
    const char *b = trouble ? FT(FS_VISIT_RETRY) : FT(FS_VISIT_ADDR);
    uiChunkyBox(12, P.leaveY, 442, P.leaveH, 18, trouble ? TW_PINK : TW_SLATE, false);
    gfx->setTextColor(UI_WHITE);
    btlTextAt(12 + 221 - uiTextW(3, b) / 2, P.leaveY + (P.leaveH - 3 - 24) / 2, 3, b);
    if (uiTextW(3, b) > 442 - 32) twOver(b);
    twHit(12, P.leaveY, 442, P.leaveH + UI_CHUNK_SHADOW, TWH_VADDR);
  }
  uiChrome();
  gfx->flush();
}

void renderTown() {
  // The walk ends in the place it was going to.
  if (townWalkTo != TW_NONE && (uint32_t)(millis() - townWalkFrom) >= TW_WALK_MS) {
    townPlace = townWalkTo;
    townWalkTo = TW_NONE;
  }
  if (townPlace == TOWN_PARK) parkTick();
  if (townPlace == TW_FRIENDS) renderFriends();
  else if (townPlace == TW_VISIT) renderVisitLobby();
  else if (townPlace != TW_NONE) renderTownPlace();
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
  // In the park, a tap on the grass that is nothing else throws the ball there.
  if (townPlace == TOWN_PARK && (!h || h->id == TWH_WANDER || h->id == TWH_VISITOR) && townParkFingerAt(x, y)) {
    if (h && h->id == TWH_VISITOR) { if (!parkBusy) parkFriendTap(); return; }
    if (h && !parkBusy) { parkGreetTap(h->arg); return; }
    if (!h) { parkThrow(x, y, 80); return; }
    return;
  }
  if (!h) return;
  switch (h->id) {
    case TWH_STAMPS:
      if (townPlace != TW_NONE) return;
      stampsShow();
      return;
    case TWH_FRIENDS:
      if (townPlace != TW_NONE) return;
      townPlace = TW_FRIENDS;
      friendsPage = 0;
      sfxPlay(SFX_TAP);
      return;
    case TWH_FRIEND:
      if (townPlace != TW_FRIENDS) return;
      friendOpenCard(h->arg);
      return;
    case TWH_VISIT:
      if (townPlace != TW_FRIENDS || !forkVisitOn()) return;
      if (!friendsCount() || townCanEatGift(pet) != TOWN_OK) { sfxPlay(SFX_DENY); uiHaptic(HAPTIC_DENY); return; }
      visitOpenLobby();
      return;
    case TWH_VCALL:
      if (townPlace != TW_VISIT) return;
      sfxPlay(forkVisitCall(h->arg) ? SFX_TAP : SFX_DENY);
      return;
    case TWH_VADDR: {
      if (townPlace != TW_VISIT) return;
      const uint8_t st = forkVisitIsOpen() ? gVisit.state : VISIT_OFF;
      if (st == VISIT_LOOKING && visitFail == NETFAIL_NONE) { sfxPlay(SFX_TAP); forkVisitAskAddress(); return; }
      visitOpenLobby();   // TRY AGAIN: a fresh start
      return;
    }
    case TWH_GIFT:
      if (townPlace != TOWN_PARK || !visitLive()) return;
      if (gVisit.giftPending()) { sfxPlay(SFX_DENY); return; }
      giftMenu = !giftMenu;
      giftBroke = false;
      sfxPlay(SFX_TAP);
      return;
    case TWH_GIFTROW:
      if (townPlace != TOWN_PARK || !giftMenu) return;
      giftTapRow(h->arg);
      return;
    case TWH_TRAIN:
      if (townPlace != TOWN_PARK) return;
      parkTrain();
      return;
    case TWH_PLACE: {
      TownOuting o;
      if (!townGo(pet, h->arg, &o)) { sfxPlay(SFX_DENY); uiHaptic(HAPTIC_DENY); return; }
      townLast = o;
      cafeMenu = false;
      cafeLast = TownTreat();
      cafeBroke = false;
      parkReset();
      centerReset();
      townWalkTo = h->arg;
      townWalkFrom = millis();
      sfxPlay(SFX_TAP);
      uiHaptic(HAPTIC_TICK);
      return;
    }
    case TWH_SHOP:
      if (townPlace != TOWN_MART) return;
      sfxPlay(SFX_TAP);
      townOpenShop();
      return;
    case TWH_ORDER:
      if (townPlace != TOWN_CAFE) return;
      cafeMenu = !cafeMenu;
      cafeBroke = false;
      sfxPlay(SFX_TAP);
      return;
    case TWH_CURE:
      if (townPlace != TOWN_CENTER) return;
      centerTapCure();
      return;
    case TWH_TREAT:
      if (townPlace != TOWN_CAFE || !cafeMenu) return;
      cafeTapTreat(h->arg);
      return;
    case TWH_BACK:
      townBack();
      return;
    case TWH_LEAVE:
      cafeMenu = false;
      giftMenu = false;
      if (forkVisitIsOpen()) forkVisitStop();   // goodbye: the friend's park empties too
      townPlace = TW_NONE;
      sfxPlay(SFX_TAP);
      return;
    default: return;
  }
}
