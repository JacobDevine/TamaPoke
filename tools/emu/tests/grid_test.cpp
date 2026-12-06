// ANDROID FORK (android/REDESIGN_PLAN.md, part 9): the phone draws at its own
// resolution. The canvas keeps 466-wide coordinates and fills a bigger grid.
//
// What this pins:
//  - at scale 1 nothing is different: the grid IS the canvas (the board's
//    466x466 shot compare is the byte-level proof; this checks the plumbing);
//  - at a whole x3 a rectangle -- every sprite pixel is one -- lands on whole
//    grid pixels with no blending, so pixel art stays pixel art;
//  - curves (a rounded corner, a circle, an arc, a slope) DO blend;
//  - text drawn from the big glyphs is smooth AND lands where the canvas's own
//    glyphs would, scaled: layout never moves;
//  - no code in TamaPoke.ino writes the framebuffer without knowing about the
//    grid. A writer that forgets draws a postage stamp in the corner of a
//    phone, which nothing else here would notice.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

uint32_t g_seed = 0x91D;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }

void setup();
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gGfxOriginY;
extern bool gPanelRound;
extern int gGridW, gGridH;
extern int32_t gGridS16;
extern bool (*gHiText)(int, const uint8_t *, size_t, int, int, uint16_t);
bool hiTextDraw(int, const uint8_t *, size_t, int, int, uint16_t);
void uiArc(int cx, int cy, int r, int a0, int a1, int w, uint16_t col);

static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static const uint16_t BG = 0xFFFF, FG = 0x0000;

// Colours in a grid rectangle other than the two given.
static int blended(int x0, int y0, int x1, int y1, uint16_t a, uint16_t b) {
  int n = 0;
  for (int y = y0; y < y1; y++)
    for (int x = x0; x < x1; x++) {
      const uint16_t c = gfx->fb[(size_t)y * gfx->pw + x];
      if (c != a && c != b) n++;
    }
  return n;
}
// The grid box holding every pixel that is not BG; false if none.
static bool inkBox(int *l, int *t, int *r, int *b) {
  *l = gfx->pw; *t = gfx->ph; *r = -1; *b = -1;
  for (int y = 0; y < gfx->ph; y++)
    for (int x = 0; x < gfx->pw; x++)
      if (gfx->fb[(size_t)y * gfx->pw + x] != BG) {
        if (x < *l) *l = x;
        if (x > *r) *r = x;
        if (y < *t) *t = y;
        if (y > *b) *b = y;
      }
  return *r >= 0;
}

static void textAt(int x, int y, int size, const char *s) {
  gfx->setTextColor(FG);
  gfx->setTextSize(size);
  gfx->setCursor(x, y);
  gfx->print(s);
}

// Every getFramebuffer() in the sketch sits in a function that knows the grid.
static void writersKnowTheGrid() {
  std::string path = __FILE__;
  path = path.substr(0, path.rfind("/tools/emu/tests/")) + "/TamaPoke.ino";
  std::ifstream in(path);
  CHECK(in.good(), "read %s", path.c_str());
  std::vector<std::string> L;
  for (std::string s; std::getline(in, s);) L.push_back(s);
  int writers = 0;
  for (size_t i = 0; i < L.size(); i++) {
    const size_t at = L[i].find("getFramebuffer()");
    if (at == std::string::npos) continue;
    if (at > 0 && L[i][at - 1] == '>' && at > 5 && L[i].compare(at - 6, 6, "!gfx->") == 0) continue;  // a null check
    // the enclosing top-level definition: back to the last line starting in
    // column 0 (a function, or the UiCanvas class), on to the next "}" there
    size_t open = i;
    while (open > 0) {
      const std::string &s = L[open];
      if (!s.empty() && s[0] != ' ' && s[0] != '}' && s[0] != '#' && s.compare(0, 2, "//") != 0) break;
      open--;
    }
    std::string body;
    for (size_t j = open; j < L.size(); j++) {
      body += L[j] + "\n";
      if (j > open && !L[j].empty() && L[j][0] == '}') break;
    }
    const bool knows = body.find("toGrid(") != std::string::npos || body.find("gridScaled()") != std::string::npos ||
                       body.find("gGridW") != std::string::npos;
    writers++;
    CHECK(knows, "TamaPoke.ino:%zu writes the framebuffer and maps onto the grid", i + 1);
  }
  CHECK(writers >= 7, "found the sketch's own framebuffer writers (%d)", writers);
}

int main() {
  setup();
  CHECK(gGridS16 == 65536 && gGridW == 466 && gGridH == gPanelH && gfx->pw == 466,
        "at boot the grid is the canvas (%d x %d, s16 %d)", gGridW, gGridH, (int)gGridS16);

  // A phone's canvas, as android_main.cpp makes it.
  gfx->resize(466, 1010);
  gPanelH = 1010;
  gPanelRound = false;
  gGfxOriginY = 0;
  CHECK(gGridW == 466 && gGridH == 1010, "a taller canvas at scale 1 is still its own grid");

  gfx->setScale(1398);   // exactly x3
  gHiText = hiTextDraw;
  CHECK(gfx->pw == 1398 && gfx->ph == 3030 && gGridW == 1398 && gGridH == 3030 && gGridS16 == 3 * 65536,
        "setScale(1398) gives a 1398 x 3030 grid at x3 (s16 %d)", (int)gGridS16);

  // pixel art: a sprite is runs of fillRect
  gfx->fillScreen(BG);
  gfx->fillRect(10, 10, 4, 4, FG);
  gfx->fillRect(14, 10, 2, 4, 0xF800);
  int l, t, r, b;
  inkBox(&l, &t, &r, &b);
  CHECK(l == 30 && t == 30 && r == 47 && b == 41, "fillRect lands on whole grid pixels (%d,%d)-(%d,%d)", l, t, r, b);
  CHECK(blended(0, 0, 60, 60, BG, FG) == 6 * 12, "and blends nothing: only its two colours there");

  // a rounded corner and a circle blend; their straight runs do not
  gfx->fillScreen(BG);
  gfx->fillRoundRect(20, 20, 100, 60, 12, FG);
  CHECK(blended(60, 60, 100, 100, BG, FG) > 10, "a rounded box's corner has blended pixels (%d)",
        blended(60, 60, 100, 100, BG, FG));
  CHECK(blended(150, 58, 300, 64, BG, FG) == 0, "its top edge has none: straight edges are whole pixels");
  gfx->fillScreen(BG);
  gfx->fillCircle(100, 100, 20, FG);
  CHECK(blended(0, 0, 600, 600, BG, FG) > 40, "a circle's rim blends (%d)", blended(0, 0, 600, 600, BG, FG));
  inkBox(&l, &t, &r, &b);
  CHECK(abs(l - 240) <= 1 && abs(r - 362) <= 1, "and it spans the canvas circle's own pixels, x3 (%d..%d)", l, r);
  gfx->fillScreen(BG);
  gfx->drawLine(10, 10, 60, 40, FG);
  CHECK(blended(0, 0, 600, 600, BG, FG) > 40, "a sloping line is antialiased");
  gfx->fillScreen(BG);
  uiArc(200, 200, 60, 30, 120, 8, FG);
  CHECK(blended(0, 0, gfx->pw, 1200, BG, FG) > 100, "uiArc() is drawn at the grid's size, antialiased");
  inkBox(&l, &t, &r, &b);
  CHECK(l > 600 && r < 3 * 270 && t > 3 * 120, "and where the canvas would draw it, x3 (%d,%d)-(%d,%d)", l, t, r, b);

  // text: the big glyphs, where the canvas's own would land
  gfx->fillScreen(BG);
  textAt(40, 300, 3, "POKEMON");
  int hl, ht, hr, hb;
  inkBox(&hl, &ht, &hr, &hb);
  const int smooth = blended(0, 0, gfx->pw, gfx->ph, BG, FG);
  gHiText = nullptr;   // the fallback: the canvas's glyphs, each a block of grid pixels
  gfx->fillScreen(BG);
  textAt(40, 300, 3, "POKEMON");
  inkBox(&l, &t, &r, &b);
  CHECK(abs(hl - l) <= 4 && abs(hr - r) <= 6 && abs(ht - t) <= 4 && abs(hb - b) <= 4,
        "big-glyph text covers the same box as the canvas's glyphs scaled (%d..%d vs %d..%d)", hl, hr, l, r);
  // the scaled 4-bit glyphs blend too, but in 3x3 blocks; the big ones in single pixels
  int lone = 0;
  gHiText = hiTextDraw;
  gfx->fillScreen(BG);
  textAt(40, 300, 3, "POKEMON");
  for (int y = ht; y <= hb; y++)
    for (int x = hl; x + 1 <= hr; x += 3) {
      const uint16_t c = gfx->fb[(size_t)y * gfx->pw + x];
      if (c != BG && c != FG && gfx->fb[(size_t)y * gfx->pw + x + 1] != c) lone++;
    }
  CHECK(smooth > 200 && lone > 50, "and it is finer than a stretched glyph (%d blended, %d not in blocks)", smooth, lone);

  // size 1: the 5x7 font's smooth stand-in, inside its 6 px cells
  gfx->fillScreen(BG);
  textAt(100, 400, 1, "LEVEL 10");
  inkBox(&l, &t, &r, &b);
  CHECK(l >= 300 && r < 3 * (100 + 48) && t >= 3 * 400 - 3 && b < 3 * 408 + 3,
        "size-1 text stays inside the 5x7 font's box, x3 (%d,%d)-(%d,%d)", l, t, r, b);
  CHECK(blended(l, t, r + 1, b + 1, BG, FG) > 20, "and is smooth rather than a 5x7 block font");

  writersKnowTheGrid();

  printf("%s: %d failure(s)\n", fails ? "FAIL" : "PASS", fails);
  return fails ? 1 : 0;
}
