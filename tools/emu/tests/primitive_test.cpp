// The phone's canvas primitives at full resolution (REDESIGN_PLAN part 10f).
// A filled rounded box and a triangle each ask the per-pixel coverage only
// where a row can be partial, and fill or skip the rest. That has to be
// EXACTLY the picture the definition gives -- every pixel of the shape's box,
// blended by its coverage -- or the phone draws something other than what it
// drew before, a pixel at a time. So the reference below is that definition,
// brute force, and the two are compared pixel for pixel over random shapes on
// random backgrounds (the blend depends on what is underneath) at several
// phone widths. Standalone: the canvas header, no sketch.
#include <cstring>
#include "Arduino_GFX_Library.h"
#include <chrono>
#include <cstdio>
#include <random>

int16_t gGfxOriginY = 0;
int gGridW = 0, gGridH = 0;
int32_t gGridS16 = 65536;
const uint8_t GLCD_FONT[256 * 5] = {};   // the virtual write() names it; no text here

static int bad = 0;
static void ck(bool ok, const char *w) { printf("%s  %s\n", ok ? "PASS" : "FAIL", w); if (!ok) bad++; }

// The definition, pixel by pixel: the same box, corner radius and edge set-up
// as the canvas, then coverage asked of every pixel inside the box.
struct Ref : Arduino_Canvas {
  using Arduino_Canvas::Arduino_Canvas;
  void roundBox(int x, int y, int w, int h, int r, uint16_t c) {
    if (w <= 0 || h <= 0) return;
    r = std::min(r, std::min(w / 2, h / 2));
    const float s = S();
    const int yo = y + gGfxOriginY;
    const float L = (float)X(x), R = (float)X(x + w), T = (float)X(yo), B = (float)X(yo + h);
    float rad = r > 0 ? (r + 0.5f) * s : 0.0f;
    if (rad > 0.5f * std::min(R - L, B - T)) rad = 0.5f * std::min(R - L, B - T);
    for (int Y_ = std::max((int)T, 0); Y_ < (int)B && Y_ < ph; Y_++)
      for (int X_ = std::max((int)L, 0); X_ < (int)R && X_ < pw; X_++)
        gpx(X_, Y_, c, rrCov(X_, Y_, L, T, R, B, rad));
  }
  // A ring (drawRoundRect): the outer box's coverage minus the box inset by
  // one canvas pixel, of every pixel inside; too small to be hollow, filled.
  void ringBox(int x, int y, int w, int h, int r, uint16_t c) {
    if (w <= 0 || h <= 0) return;
    r = std::min(r, std::min(w / 2, h / 2));
    if (!(w > 2 && h > 2)) { roundBox(x, y, w, h, r, c); return; }
    const float s = S();
    const int yo = y + gGfxOriginY;
    const float L = (float)X(x), R = (float)X(x + w), T = (float)X(yo), B = (float)X(yo + h);
    float rad = r > 0 ? (r + 0.5f) * s : 0.0f;
    if (rad > 0.5f * std::min(R - L, B - T)) rad = 0.5f * std::min(R - L, B - T);
    const float Li = (float)X(x + 1), Ri = (float)X(x + w - 1), Ti = (float)X(yo + 1), Bi = (float)X(yo + h - 1);
    float radi = rad;
    if (radi > 0.5f * std::min(Ri - Li, Bi - Ti)) radi = std::max(0.0f, 0.5f * std::min(Ri - Li, Bi - Ti));
    for (int Y_ = std::max((int)T, 0); Y_ < (int)B && Y_ < ph; Y_++)
      for (int X_ = std::max((int)L, 0); X_ < (int)R && X_ < pw; X_++)
        gpx(X_, Y_, c, rrCov(X_, Y_, L, T, R, B, rad) - rrCov(X_, Y_, Li, Ti, Ri, Bi, radi));
  }
  void triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
    const int minx = std::min({ x0, x1, x2 }), maxx = std::max({ x0, x1, x2 });
    const int miny = std::min({ y0, y1, y2 }), maxy = std::max({ y0, y1, y2 });
    const float s = S(), oy = (float)gGfxOriginY;
    float vx[3] = { (x0 + 0.5f) * s, (x1 + 0.5f) * s, (x2 + 0.5f) * s };
    float vy[3] = { (y0 + oy + 0.5f) * s, (y1 + oy + 0.5f) * s, (y2 + oy + 0.5f) * s };
    const float area = (vx[1] - vx[0]) * (vy[2] - vy[0]) - (vx[2] - vx[0]) * (vy[1] - vy[0]);
    if (fabsf(area) < 1e-3f) { fillTriangle(x0, y0, x1, y1, x2, y2, c); return; }   // a line: not this path
    const float sg = area < 0 ? -1.0f : 1.0f;
    float nx[3], ny[3], nc[3];
    for (int i = 0; i < 3; i++) {
      const int j = (i + 1) % 3;
      float ex = vx[j] - vx[i], ey = vy[j] - vy[i];
      float len = sqrtf(ex * ex + ey * ey);
      if (len < 1e-4f) { nx[i] = ny[i] = 0; nc[i] = 1e9f; continue; }
      nx[i] = -ey / len * sg; ny[i] = ex / len * sg;
      nc[i] = -(nx[i] * vx[i] + ny[i] * vy[i]);
    }
    const float grow = 0.5f * s;
    const int GX0 = X(minx), GX1 = X(maxx + 1), GY0 = X(miny + gGfxOriginY), GY1 = X(maxy + 1 + gGfxOriginY);
    for (int Y_ = std::max(GY0, 0); Y_ < GY1 && Y_ < ph; Y_++)
      for (int X_ = std::max(GX0, 0); X_ < GX1 && X_ < pw; X_++) {
        const float px_ = X_ + 0.5f, py_ = Y_ + 0.5f;
        float d = 1e9f;
        for (int i = 0; i < 3; i++) d = std::min(d, nx[i] * px_ + ny[i] * py_ + nc[i]);
        gpx(X_, Y_, c, clamp01(d + grow + 0.5f));
      }
  }
};

static std::mt19937 rng(20261206);
static int rnd(int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); }

// Both canvases get the same noise, so a blend over the wrong background
// shows; returns the first differing pixel's index, or -1.
static long firstDiff(const Arduino_Canvas &a, const Arduino_Canvas &b) {
  // Whole frames, after every shape: memcmp answers "same" at memory speed, and
  // only a real difference pays for the loop that finds where it is.
  if (!memcmp(a.fb.data(), b.fb.data(), a.fb.size() * sizeof(a.fb[0]))) return -1;
  for (size_t i = 0; i < a.fb.size(); i++) if (a.fb[i] != b.fb[i]) return (long)i;
  return -1;
}
static void noise(Arduino_Canvas &a, Ref &b) {
  for (size_t i = 0; i < a.fb.size(); i++) a.fb[i] = b.fb[i] = (uint16_t)rng();
}

// Shapes per kind per width. Every special case below (tiny, pill end, thin
// bar, card, sliver) is chosen by t modulo a small number, so each still comes
// up dozens of times at every width; 1500 bought only a slower suite.
static const int SHAPES = 500;

int main() {
  const int CW = 466, CH = 1010;
  const int widths[] = { 1440, 1080, 1220, 720, 1439 };   // the S24 first; odd scales too
  for (int physW : widths) {
    Arduino_Canvas fast(CW, CH, nullptr);
    Ref ref(CW, CH, nullptr);
    fast.setScale(physW);
    ref.setScale(physW);
    char what[160];

    // ---- filled rounded boxes ----
    int boxBad = 0;
    long where = -1;
    char shape[96] = "";
    for (int t = 0; t < SHAPES && !boxBad; t++) {
      if (t % 50 == 0) noise(fast, ref);
      gGfxOriginY = (int16_t)(t % 3 == 0 ? rnd(-300, 300) : 0);
      int x = rnd(-120, 560), y = rnd(-120, 1100), w = rnd(0, 420), h = rnd(0, 300), r = rnd(0, 70);
      if (t % 7 == 0) { w = rnd(1, 4); h = rnd(1, 4); }        // tiny
      if (t % 5 == 0) r = std::min(w, h) / 2;                   // a pill's round end
      if (t % 11 == 0) { h = rnd(1, 12); r = rnd(0, 20); }      // a thin bar
      const uint16_t c = (uint16_t)rng();
      fast.fillRoundRect(x, y, w, h, r, c);
      ref.roundBox(x, y, w, h, r, c);
      if ((where = firstDiff(fast, ref)) >= 0) {
        boxBad = 1;
        snprintf(shape, sizeof(shape), "box %d,%d %dx%d r%d origin %d", x, y, w, h, r, gGfxOriginY);
      }
    }
    if (boxBad) printf("      first difference at pixel %ld after %s\n", where, shape);
    snprintf(what, sizeof(what), "filled rounded boxes at %d px: %d shapes, every pixel the definition's", physW, SHAPES);
    ck(!boxBad, what);

    // ---- rings ----
    int ringBad = 0;
    for (int t = 0; t < SHAPES && !ringBad; t++) {
      if (t % 50 == 0) noise(fast, ref);
      gGfxOriginY = (int16_t)(t % 3 == 0 ? rnd(-300, 300) : 0);
      int x = rnd(-120, 560), y = rnd(-120, 1100), w = rnd(0, 420), h = rnd(0, 300), r = rnd(0, 70);
      if (t % 7 == 0) { w = rnd(1, 5); h = rnd(1, 5); }        // tiny, and the not-hollow ones
      if (t % 5 == 0) r = std::min(w, h) / 2;                   // a pill's round end
      if (t % 11 == 0) { h = rnd(1, 12); r = rnd(0, 20); }      // a thin bar
      if (t % 13 == 0) { w = 125; h = 132; r = 16; }            // a Pokedex card
      const uint16_t c = (uint16_t)rng();
      fast.drawRoundRect(x, y, w, h, r, c);
      ref.ringBox(x, y, w, h, r, c);
      if ((where = firstDiff(fast, ref)) >= 0) {
        ringBad = 1;
        printf("      first difference at pixel %ld after ring %d,%d %dx%d r%d origin %d\n", where, x, y, w, h, r, gGfxOriginY);
      }
    }
    snprintf(what, sizeof(what), "rounded rings at %d px: %d shapes, every pixel the definition's", physW, SHAPES);
    ck(!ringBad, what);

    // ---- triangles ----
    int triBad = 0;
    for (int t = 0; t < SHAPES && !triBad; t++) {
      if (t % 50 == 0) noise(fast, ref);
      gGfxOriginY = (int16_t)(t % 3 == 0 ? rnd(-300, 300) : 0);
      int p[6];
      for (int i = 0; i < 6; i += 2) { p[i] = rnd(-150, 600); p[i + 1] = rnd(-150, 1150); }
      if (t % 4 == 0) {   // small, like an iceberg facet or an eye
        const int cx = rnd(0, 466), cy = rnd(0, 1010);
        for (int i = 0; i < 6; i += 2) { p[i] = cx + rnd(-30, 30); p[i + 1] = cy + rnd(-30, 30); }
      }
      if (t % 6 == 0) p[3] = p[1] + rnd(-1, 1);              // a nearly level edge
      if (t % 9 == 0) p[2] = p[0] + rnd(-1, 1);              // a nearly upright one
      if (t % 13 == 0) { p[4] = p[0] + 1; p[5] = p[1] + rnd(50, 200); }   // a sliver
      const uint16_t c = (uint16_t)rng();
      fast.fillTriangle(p[0], p[1], p[2], p[3], p[4], p[5], c);
      ref.triangle(p[0], p[1], p[2], p[3], p[4], p[5], c);
      if ((where = firstDiff(fast, ref)) >= 0) {
        triBad = 1;
        printf("      first difference at pixel %ld after triangle %d,%d %d,%d %d,%d origin %d\n",
               where, p[0], p[1], p[2], p[3], p[4], p[5], gGfxOriginY);
      }
    }
    snprintf(what, sizeof(what), "triangles at %d px: %d shapes, every pixel the definition's", physW, SHAPES);
    ck(!triBad, what);
    gGfxOriginY = 0;
  }

  // ---- and it has to be worth it: the home screen's button, and a facet ----
  {
    Arduino_Canvas fast(CW, CH, nullptr);
    Ref ref(CW, CH, nullptr);
    fast.setScale(1440);
    ref.setScale(1440);
    auto time = [](auto fn) {
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < 200; i++) fn(i);
      return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 200;
    };
    const double bf = time([&](int i) { fast.fillRoundRect(24, 822, 88, 88, 20, (uint16_t)i); });
    const double br = time([&](int i) { ref.roundBox(24, 822, 88, 88, 20, (uint16_t)i); });
    const double tf = time([&](int i) { fast.fillTriangle(32, 270, 52, 239, 79, 227, (uint16_t)i); });
    const double tr = time([&](int i) { ref.triangle(32, 270, 52, 239, 79, 227, (uint16_t)i); });
    const double rf = time([&](int i) { fast.drawRoundRect(24, 300, 125, 132, 16, (uint16_t)i); });
    const double rr = time([&](int i) { ref.ringBox(24, 300, 125, 132, 16, (uint16_t)i); });
    printf("      88 px button: %.1f us against %.1f; iceberg facet: %.1f us against %.1f; card ring: %.1f us against %.1f\n",
           bf, br, tf, tr, rf, rr);
    ck(rf < rr * 0.6, "a Pokedex card's outline costs well under the pixel-by-pixel draw");
    ck(bf < br * 0.6, "a home-screen button costs well under the pixel-by-pixel draw");
    ck(tf < tr * 0.6, "an iceberg facet costs well under the pixel-by-pixel draw");
  }

  // ---- the board's canvas never takes either path ----
  {
    Arduino_Canvas board(466, 466, nullptr);
    board.fillRoundRect(100, 100, 88, 88, 20, 0xFFFF);
    board.fillTriangle(10, 10, 60, 20, 30, 70, 0xF800);
    ck(!board.scaled() && board.fb[(size_t)144 * 466 + 144] == 0xFFFF && board.fb[(size_t)100 * 466 + 100] == 0 &&
       board.fb[(size_t)30 * 466 + 33] == 0xF800,
       "the board's 466 canvas still draws whole pixels, unscaled");
  }

  printf("%s\n", bad ? "FAILED" : "all passed");
  return bad ? 1 : 0;
}
