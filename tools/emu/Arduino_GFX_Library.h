// Desktop stand-in for Arduino_GFX. Renders into the same RGB565 framebuffer
// the real Arduino_Canvas uses; flush() just marks the frame ready for SDL.
#pragma once
#include "Arduino.h"
#include <vector>
#include <algorithm>
#include <cmath>

#define RGB565_BLACK 0x0000
#define RGB565_WHITE 0xFFFF
#define RGB565_RED 0xF800
#define RGB565_GREEN 0x07E0
#define RGB565_BLUE 0x001F

extern const uint8_t GLCD_FONT[];   // classic 5x7, from the real library
// The sketch's vertical translation (TamaPoke.ino, uiOrigin()). Host-only: the
// real Arduino_Canvas ignores it, and on the board it is always 0. It is what
// lets a 466-square screen sit centred on a taller phone canvas unmodified.
extern int16_t gGfxOriginY;
// ANDROID FORK (android/REDESIGN_PLAN.md, part 9): the pixel grid the canvas
// fills, kept in TamaPoke.ino beside gPanelH so the sketch's own pixel writers
// can map onto it. Width and height in grid pixels; gGridS16 is grid pixels per
// canvas pixel in 16.16. 1.0 everywhere but a phone that asked for its screen's
// own size (Arduino_Canvas::setScale()).
extern int gGridW, gGridH;
extern int32_t gGridS16;

class Arduino_DataBus {};
class Arduino_ESP32QSPI : public Arduino_DataBus {
public:
  Arduino_ESP32QSPI(int, int, int, int, int, int) {}
};
class Arduino_CO5300 {
public:
  Arduino_CO5300(Arduino_DataBus *, int, int, int, int, int, int, int, int) {}
  void setBrightness(uint8_t b) { brightness = b; }
  uint8_t brightness = 255;
};

class Arduino_Canvas {
public:
  int16_t _w, _h;
  Arduino_CO5300 *_panel;
  std::vector<uint16_t> fb;
  int16_t cursor_x = 0, cursor_y = 0;
  uint16_t textcolor = 0xFFFF;
  uint8_t textsize_x = 1, textsize_y = 1;
  volatile bool frameReady = false;

  // ANDROID FORK (REDESIGN_PLAN part 9): grid pixels per canvas pixel, 16.16.
  // At 1.0 -- the board's shots, the emulator, every test that does not ask --
  // each primitive below runs exactly the code it always did. Above it, the
  // framebuffer is the grid (pw x ph) and every primitive takes canvas
  // coordinates and fills grid pixels: rectangles on whole grid pixels (pixel
  // art stays pixel art, nearest), curves and slopes antialiased by coverage.
  int32_t s16 = 65536;
  int pw, ph;

  Arduino_Canvas(int16_t w, int16_t h, Arduino_CO5300 *p)
      : _w(w), _h(h), _panel(p), fb(w * h, 0), pw(w), ph(h) {}

  bool begin(uint32_t = 0) { return true; }
  // A phone host makes the canvas taller before setup(). Never called by the
  // firmware: the board's canvas is fixed at 466x466.
  void resize(int16_t w, int16_t h) {
    _w = w; _h = h;
    pw = X(w); ph = X(h);
    fb.assign((size_t)pw * ph, 0);
    gGridW = pw; gGridH = ph; gGridS16 = s16;
  }
  // ANDROID FORK: draw at `physW` pixels across rather than the canvas's own
  // width, keeping canvas coordinates. Rounded up, so the grid is exactly
  // physW wide. Never called by the firmware, nor by the emulator.
  void setScale(int physW) {
    s16 = physW > _w ? (int32_t)(((int64_t)physW * 65536 + _w - 1) / _w) : 65536;
    resize(_w, _h);
  }
  bool scaled() const { return s16 != 65536; }
  // a canvas coordinate -> the grid's (floor, so neighbouring rectangles tile)
  int X(int x) const { return (int)(((int64_t)x * s16) >> 16); }
  int Y(int y) const { return X(y + gGfxOriginY); }
  float S() const { return s16 / 65536.0f; }
  void flush() { frameReady = true; }
  const uint16_t *buffer() const { return fb.data(); }
  uint16_t *getFramebuffer() { return fb.data(); }   // the real Arduino_Canvas's name for it

  inline void px(int x, int y, uint16_t c) {
    if (scaled()) { fillRect(x, y, 1, 1, c); return; }
    y += gGfxOriginY;
    if (x < 0 || y < 0 || x >= _w || y >= _h) return;
    fb[(size_t)y * _w + x] = c;
  }

  // --- the scaled path's helpers: grid pixels, coverage 0..1 ---
  static uint16_t mix565(uint16_t bg, uint16_t c, int a) {   // a: 0..256
    const int r = (bg >> 11) + ((((c >> 11) - (bg >> 11)) * a) >> 8);
    const int g = ((bg >> 5) & 63) + (((((c >> 5) & 63) - ((bg >> 5) & 63)) * a) >> 8);
    const int b = (bg & 31) + ((((c & 31) - (bg & 31)) * a) >> 8);
    return (uint16_t)((r << 11) | (g << 5) | b);
  }
  inline void gpx(int X_, int Y_, uint16_t c, float cov) {
    if (cov <= 0.0f || X_ < 0 || Y_ < 0 || X_ >= pw || Y_ >= ph) return;
    uint16_t &d = fb[(size_t)Y_ * pw + X_];
    if (cov >= 0.999f) d = c;
    else d = mix565(d, c, (int)(cov * 256.0f + 0.5f));
  }
  inline void gspan(int X0, int X1, int Y_, uint16_t c) {   // [X0, X1) at full cover
    if (Y_ < 0 || Y_ >= ph) return;
    if (X0 < 0) X0 = 0;
    if (X1 > pw) X1 = pw;
    if (X1 > X0) std::fill(fb.begin() + (size_t)Y_ * pw + X0, fb.begin() + (size_t)Y_ * pw + X1, c);
  }
  static float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
  // Coverage of grid pixel (X_, Y_) by a box [L,R)x[T,B) whose corners are
  // rounded to `rad` grid pixels.
  static float rrCov(int X_, int Y_, float L, float T, float R, float B, float rad) {
    const float cx = X_ + 0.5f, cy = Y_ + 0.5f;
    if (cx < L || cx >= R || cy < T || cy >= B) return 0.0f;
    if (rad <= 0.0f) return 1.0f;
    float dx = 0.0f, dy = 0.0f;
    if (cx < L + rad) dx = L + rad - cx; else if (cx > R - rad) dx = cx - (R - rad);
    if (cy < T + rad) dy = T + rad - cy; else if (cy > B - rad) dy = cy - (B - rad);
    if (dx <= 0.0f || dy <= 0.0f) return 1.0f;
    return clamp01(rad - sqrtf(dx * dx + dy * dy) + 0.5f);
  }
  // A disc (cx, cy, rad) in grid pixels, minus an inner one (rin < 0: none).
  void gDisc(float cx, float cy, float rad, float rin, uint16_t c) {
    if (rad <= 0.0f) return;
    const int y0 = (int)floorf(cy - rad - 1), y1 = (int)ceilf(cy + rad + 1);
    for (int Y_ = y0; Y_ <= y1; Y_++) {
      if (Y_ < 0 || Y_ >= ph) continue;
      const float dy = Y_ + 0.5f - cy;
      const float ho2 = (rad + 0.5f) * (rad + 0.5f) - dy * dy;
      if (ho2 <= 0.0f) continue;
      const float ho = sqrtf(ho2);
      // fully covered: centre within rad - 0.5, and outside rin + 0.5
      const float hi2 = (rad - 0.5f) * (rad - 0.5f) - dy * dy;
      const float hi = hi2 > 0.0f && rad > 0.5f ? sqrtf(hi2) : -1.0f;
      const float hin2 = rin >= 0.0f ? (rin + 0.5f) * (rin + 0.5f) - dy * dy : -1.0f;
      const float hin = hin2 > 0.0f ? sqrtf(hin2) : -1.0f;
      const int xa = (int)floorf(cx - ho), xb = (int)ceilf(cx + ho);
      for (int X_ = xa; X_ <= xb; X_++) {
        if (X_ < 0 || X_ >= pw) continue;
        const float dx = fabsf(X_ + 0.5f - cx);
        if (dx <= hi && (hin < 0.0f || dx >= hin)) {
          if (hin < 0.0f) {   // the solid middle of a row: one fill
            const int xe = (int)floorf(cx + hi - 0.5f);
            gspan(X_, xe + 1, Y_, c);
            if (xe > X_) { X_ = xe; continue; }
          } else gpx(X_, Y_, c, 1.0f);
          continue;
        }
        const float d = sqrtf(dx * dx + dy * dy);
        float cov = clamp01(rad - d + 0.5f);
        if (rin >= 0.0f) cov -= clamp01(rin - d + 0.5f);
        gpx(X_, Y_, c, cov);
      }
    }
  }

  void fillScreen(uint16_t c) { std::fill(fb.begin(), fb.end(), c); }

  void fillRect(int x, int y, int w, int h, uint16_t c) {
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    if (scaled()) {
      // the canvas's clip, then whole grid pixels
      int y0 = y + gGfxOriginY, y1 = y0 + h, x1 = x + w;
      if (x < 0) x = 0;
      if (x1 > _w) x1 = _w;
      if (y0 < 0) y0 = 0;
      if (y1 > _h) y1 = _h;
      if (x1 <= x || y1 <= y0) return;
      const int X0 = X(x), X1 = X(x1), Y1 = X(y1);
      for (int Y_ = X(y0); Y_ < Y1; Y_++) gspan(X0, X1, Y_, c);
      return;
    }
    for (int j = 0; j < h; j++)
      for (int i = 0; i < w; i++) px(x + i, y + j, c);
  }
  void drawFastHLine(int x, int y, int w, uint16_t c) { fillRect(x, y, w, 1, c); }
  void drawFastVLine(int x, int y, int h, uint16_t c) { fillRect(x, y, 1, h, c); }
  void drawRect(int x, int y, int w, int h, uint16_t c) {
    fillRect(x, y, w, 1, c); fillRect(x, y + h - 1, w, 1, c);
    fillRect(x, y, 1, h, c); fillRect(x + w - 1, y, 1, h, c);
  }

  // The canvas's circles cover the pixels within r of the centre pixel: a disc
  // of r + 0.5 around that pixel's middle, which is what the grid draws.
  void fillCircle(int x0, int y0, int r, uint16_t c) {
    if (r < 0) return;
    if (scaled()) {
      const float s = S();
      gDisc((x0 + 0.5f) * s, (y0 + gGfxOriginY + 0.5f) * s, (r + 0.5f) * s, -1.0f, c);
      return;
    }
    for (int y = -r; y <= r; y++)
      for (int x = -r; x <= r; x++)
        if (x * x + y * y <= r * r) px(x0 + x, y0 + y, c);
  }
  void drawCircle(int x0, int y0, int r, uint16_t c) {
    if (r <= 0) return;
    if (scaled()) {
      const float s = S();
      gDisc((x0 + 0.5f) * s, (y0 + gGfxOriginY + 0.5f) * s, (r + 0.5f) * s, (r - 0.5f) * s, c);
      return;
    }
    int f = 1 - r, ddx = 1, ddy = -2 * r, x = 0, y = r;
    px(x0, y0 + r, c); px(x0, y0 - r, c); px(x0 + r, y0, c); px(x0 - r, y0, c);
    while (x < y) {
      if (f >= 0) { y--; ddy += 2; f += ddy; }
      x++; ddx += 2; f += ddx;
      px(x0 + x, y0 + y, c); px(x0 - x, y0 + y, c);
      px(x0 + x, y0 - y, c); px(x0 - x, y0 - y, c);
      px(x0 + y, y0 + x, c); px(x0 - y, y0 + x, c);
      px(x0 + y, y0 - x, c); px(x0 - y, y0 - x, c);
    }
  }

  // rounded-rect containment, used by both the filled and outlined versions
  static bool inRR(int x, int y, int rx, int ry, int w, int h, int r) {
    if (x < rx || y < ry || x >= rx + w || y >= ry + h) return false;
    int dx = 0, dy = 0;
    if (x < rx + r) dx = rx + r - x; else if (x >= rx + w - r) dx = x - (rx + w - r - 1);
    if (y < ry + r) dy = ry + r - y; else if (y >= ry + h - r) dy = y - (ry + h - r - 1);
    if (dx == 0 || dy == 0) return true;
    return dx * dx + dy * dy <= r * r;
  }
  // One row of a filled rounded box, the pixels it covers [Xl, Xr). The same
  // coverage as rrCov() pixel by pixel, which is the definition, but asked only
  // where it can be partial: on this row each corner's arc is solid closer than
  // `hi` to its centre column and empty past `ho`, so everything else is one
  // fill or nothing. A pixel of margin each way keeps float rounding on the
  // per-pixel side (REDESIGN_PLAN part 10f; primitive_test holds it to the
  // pixel-by-pixel answer).
  // Where a rounded box's row Y_ is decided: coverage is 0 outside [*a, *b)
  // and 1 on [*f0, *f1), which may be empty (f0 >= f1). False when the row
  // misses the box. Shared by the filled row and the ring's.
  bool rrRowSpans(int Y_, int Xl, int Xr, float L, float T, float R, float B, float rad,
                  int *a, int *b, int *f0, int *f1) const {
    const float cy = Y_ + 0.5f;
    if (cy < T || cy >= B) return false;
    float dy = 0.0f;
    if (cy < T + rad) dy = T + rad - cy; else if (cy > B - rad) dy = cy - (B - rad);
    if (rad <= 0.0f || dy <= 0.0f) { *a = *f0 = Xl; *b = *f1 = Xr; return true; }
    const float ho2 = (rad + 0.5f) * (rad + 0.5f) - dy * dy;
    const float hi2 = (rad - 0.5f) * (rad - 0.5f) - dy * dy;
    const float ho = ho2 > 0.0f ? sqrtf(ho2) : 0.0f;
    const float hi = hi2 > 0.0f && rad > 0.5f ? sqrtf(hi2) : 0.0f;
    const float ax = L + rad, bx = R - rad;   // the two arcs' centre columns
    // pixels to ask: past them coverage is 0; solid: [f0, f1)
    *a = std::max({ Xl, (int)floorf(ax - ho - 1.5f), 0 });
    *b = std::min({ Xr, (int)ceilf(bx + ho + 1.5f), pw });
    *f0 = std::max((int)ceilf(ax - hi - 0.5f) + 1, *a);
    *f1 = std::min((int)floorf(bx + hi - 1.5f) + 1, *b);
    return true;
  }
  void gRoundRow(int Y_, int Xl, int Xr, float L, float T, float R, float B, float rad, uint16_t c) {
    int a, b, f0, f1;
    if (!rrRowSpans(Y_, Xl, Xr, L, T, R, B, rad, &a, &b, &f0, &f1)) return;
    auto ask = [&](int x0, int x1) {
      for (int X_ = x0; X_ < x1; X_++) gpx(X_, Y_, c, rrCov(X_, Y_, L, T, R, B, rad));
    };
    if (f0 >= f1) { ask(a, b); return; }
    ask(a, f0);
    gspan(f0, f1, Y_, c);
    ask(f1, b);
  }
  // One row of a rounded RING: the outer box's coverage minus the inner's,
  // pixel by pixel -- the definition -- asked only where either can be
  // partial. Where the outer is solid and the inner empty it is one fill;
  // where both are solid it is nothing (REDESIGN_PLAN part 10g: an outlined
  // Pokedex card's corners were a quarter of the grid's frame).
  void gRingRow(int Y_, int Xl, int Xr, float L, float T, float R, float B, float rad,
                float Li, float Ti, float Ri, float Bi, float radi, uint16_t c) {
    int a, b, f0, f1;
    if (!rrRowSpans(Y_, Xl, Xr, L, T, R, B, rad, &a, &b, &f0, &f1)) return;
    int ai, bi, g0, g1;
    if (!rrRowSpans(Y_, (int)Li, (int)Ri, Li, Ti, Ri, Bi, radi, &ai, &bi, &g0, &g1)) ai = bi = g0 = g1 = a;
    if (f0 >= f1) f0 = f1 = a;
    if (g0 >= g1) g0 = g1 = ai;
    int pts[8] = { a, b, f0, f1, ai, bi, g0, g1 };
    for (int &p : pts) p = std::min(std::max(p, a), b);
    std::sort(pts, pts + 8);
    for (int k = 0; k < 7; k++) {
      const int p = pts[k], q = pts[k + 1];
      if (q <= p) continue;
      const bool outerSolid = p >= f0 && q <= f1;
      const bool innerSolid = p >= g0 && q <= g1;
      const bool innerZero = q <= ai || p >= bi;
      if (outerSolid && innerSolid) continue;
      if (outerSolid && innerZero) { gspan(p, q, Y_, c); continue; }
      for (int X_ = p; X_ < q; X_++)
        gpx(X_, Y_, c, rrCov(X_, Y_, L, T, R, B, rad) - rrCov(X_, Y_, Li, Ti, Ri, Bi, radi));
    }
  }
  // The scaled rounded box, filled (inner == false) or as a one-canvas-pixel
  // ring. Straight edges land on whole grid pixels; only the corners blend.
  void gRoundRect(int x, int y, int w, int h, int r, uint16_t c, bool ring) {
    const float s = S();
    const int yo = y + gGfxOriginY;
    const float L = (float)X(x), R = (float)X(x + w), T = (float)X(yo), B = (float)X(yo + h);
    // the canvas's corner reaches r + 0.5 from its centre pixel's middle
    float rad = r > 0 ? (r + 0.5f) * s : 0.0f;
    // never past half the box: r == w / 2 on the canvas is a pill's round end
    if (rad > 0.5f * std::min(R - L, B - T)) rad = 0.5f * std::min(R - L, B - T);
    const float Li = (float)X(x + 1), Ri = (float)X(x + w - 1), Ti = (float)X(yo + 1), Bi = (float)X(yo + h - 1);
    float radi = rad;   // the canvas insets the box by one, same radius
    if (radi > 0.5f * std::min(Ri - Li, Bi - Ti)) radi = std::max(0.0f, 0.5f * std::min(Ri - Li, Bi - Ti));
    const bool hollow = ring && w > 2 && h > 2;
    const int cz = (int)ceilf(rad + s) + 1;   // corner zone, grid pixels from each edge
    const int Yt = (int)T, Yb = (int)B, Xl = (int)L, Xr = (int)R;
    for (int Y_ = Yt < 0 ? 0 : Yt; Y_ < Yb && Y_ < ph; Y_++) {
      const bool cornerRow = Y_ < Yt + cz || Y_ >= Yb - cz;
      if (!cornerRow) {
        if (!hollow) gspan(Xl, Xr, Y_, c);
        else { gspan(Xl, (int)Li, Y_, c); gspan((int)Ri, Xr, Y_, c); }
        continue;
      }
      if (!hollow) { gRoundRow(Y_, Xl, Xr, L, T, R, B, rad, c); continue; }
      gRingRow(Y_, Xl, Xr, L, T, R, B, rad, Li, Ti, Ri, Bi, radi, c);
    }
  }
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) {
    if (w <= 0 || h <= 0) return;
    r = std::min(r, std::min(w / 2, h / 2));
    if (scaled()) { gRoundRect(x, y, w, h, r, c, false); return; }
    for (int j = y; j < y + h; j++)
      for (int i = x; i < x + w; i++)
        if (inRR(i, j, x, y, w, h, r)) px(i, j, c);
  }
  void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) {
    if (w <= 0 || h <= 0) return;
    r = std::min(r, std::min(w / 2, h / 2));
    if (scaled()) { gRoundRect(x, y, w, h, r, c, true); return; }
    for (int j = y; j < y + h; j++)
      for (int i = x; i < x + w; i++)
        if (inRR(i, j, x, y, w, h, r) && !inRR(i, j, x + 1, y + 1, w - 2, h - 2, r))
          px(i, j, c);
  }

  void drawLine(int x0, int y0, int x1, int y1, uint16_t c) {
    if (scaled()) {
      if (x0 == x1 || y0 == y1) {   // straight: whole grid pixels
        fillRect(std::min(x0, x1), std::min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1, c);
        return;
      }
      // one canvas pixel wide, between the two end pixels' middles
      const float s = S(), oy = (float)gGfxOriginY;
      const float ax = (x0 + 0.5f) * s, ay = (y0 + oy + 0.5f) * s;
      const float bx = (x1 + 0.5f) * s, by = (y1 + oy + 0.5f) * s;
      const float hw = 0.5f * s, vx = bx - ax, vy = by - ay, vv = vx * vx + vy * vy;
      const int gx0 = (int)floorf(std::min(ax, bx) - hw - 1), gx1 = (int)ceilf(std::max(ax, bx) + hw + 1);
      const int gy0 = (int)floorf(std::min(ay, by) - hw - 1), gy1 = (int)ceilf(std::max(ay, by) + hw + 1);
      for (int Y_ = std::max(gy0, 0); Y_ <= gy1 && Y_ < ph; Y_++)
        for (int X_ = std::max(gx0, 0); X_ <= gx1 && X_ < pw; X_++) {
          const float px_ = X_ + 0.5f - ax, py_ = Y_ + 0.5f - ay;
          float t = (px_ * vx + py_ * vy) / vv;
          t = t < 0 ? 0 : t > 1 ? 1 : t;
          const float dx = px_ - t * vx, dy = py_ - t * vy;
          gpx(X_, Y_, c, clamp01(hw + 0.5f - sqrtf(dx * dx + dy * dy)));
        }
      return;
    }
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
      px(x0, y0, c);
      if (x0 == x1 && y0 == y1) break;
      int e2 = 2 * err;
      if (e2 >= dy) { err += dy; x0 += sx; }
      if (e2 <= dx) { err += dx; y0 += sy; }
    }
  }

  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
    int minx = std::min({ x0, x1, x2 }), maxx = std::max({ x0, x1, x2 });
    int miny = std::min({ y0, y1, y2 }), maxy = std::max({ y0, y1, y2 });
    if (scaled()) {
      // The canvas fills the pixels whose middles are inside, so its triangle
      // reaches half a pixel past each edge: grow by that, kept to the box
      // those pixels span so a sharp tip cannot run on.
      const float s = S(), oy = (float)gGfxOriginY;
      float vx[3] = { (x0 + 0.5f) * s, (x1 + 0.5f) * s, (x2 + 0.5f) * s };
      float vy[3] = { (y0 + oy + 0.5f) * s, (y1 + oy + 0.5f) * s, (y2 + oy + 0.5f) * s };
      const float area = (vx[1] - vx[0]) * (vy[2] - vy[0]) - (vx[2] - vx[0]) * (vy[1] - vy[0]);
      const float sg = area < 0 ? -1.0f : 1.0f;
      float nx[3], ny[3], nc[3];
      for (int i = 0; i < 3; i++) {
        const int j = (i + 1) % 3;
        float ex = vx[j] - vx[i], ey = vy[j] - vy[i];
        float len = sqrtf(ex * ex + ey * ey);
        if (len < 1e-4f) { nx[i] = ny[i] = 0; nc[i] = 1e9f; continue; }
        nx[i] = -ey / len * sg; ny[i] = ex / len * sg;   // inward
        nc[i] = -(nx[i] * vx[i] + ny[i] * vy[i]);
      }
      const float grow = 0.5f * s;
      const int GX0 = X(minx), GX1 = X(maxx + 1), GY0 = X(miny + gGfxOriginY), GY1 = X(maxy + 1 + gGfxOriginY);
      if (fabsf(area) < 1e-3f) {   // all in a line: the line, end to end
        int ax = x0, ay = y0, bx = x1, by = y1;
        if (abs(x2 - ax) + abs(y2 - ay) > abs(bx - ax) + abs(by - ay)) { bx = x2; by = y2; }
        if (abs(x2 - x1) + abs(y2 - y1) > abs(bx - ax) + abs(by - ay)) { ax = x1; ay = y1; bx = x2; by = y2; }
        drawLine(ax, ay, bx, by, c);
        return;
      }
      // Each row asks the per-pixel coverage only where it can be partial
      // (REDESIGN_PLAN part 10f). Edge i's distance is linear along a row, so
      // where it clears the solid threshold, or falls past the empty one, is
      // one division; the margin in distance (EPS, far above float rounding at
      // this size) leaves anything close to either on the per-pixel side.
      // primitive_test holds it to the pixel-by-pixel answer.
      const double EPS = 0.02, tFull = 0.5 - grow, tNone = -(grow + 0.5);
      const int RX0 = std::max(GX0, 0), RX1 = std::min(GX1, pw);
      for (int Y_ = std::max(GY0, 0); Y_ < GY1 && Y_ < ph; Y_++) {
        const float py_ = Y_ + 0.5f;
        // solid [s0, s1] and any-coverage [z0, z1], in pixel columns
        double s0 = RX0, s1 = RX1 - 1, z0 = RX0, z1 = RX1 - 1;
        bool solid = true;   // false: no column of this row is surely solid
        bool empty = false;  // true: every column of it is surely empty
        for (int i = 0; i < 3; i++) {
          const double k = (double)nx[i] * 0.5 + (double)ny[i] * py_ + nc[i];   // distance at column 0
          const double n = nx[i];
          if (n == 0.0) {
            if (k < tFull + EPS) solid = false;
            if (k <= tNone - EPS) empty = true;
            continue;
          }
          const double xs = (tFull + EPS - k) / n, xz = (tNone - EPS - k) / n;
          if (n > 0) { s0 = std::max(s0, std::ceil(xs)); z0 = std::max(z0, std::floor(xz)); }
          else       { s1 = std::min(s1, std::floor(xs)); z1 = std::min(z1, std::ceil(xz)); }
        }
        // A nearly level edge divides to any size: clamp before the casts, to a
        // column past each side so that a run ending off the row stays empty.
        auto cl = [&](double v) { return std::min(std::max(v, RX0 - 1.0), (double)RX1); };
        s0 = cl(s0); s1 = cl(s1); z0 = cl(z0); z1 = cl(z1);
        const int a = std::max(RX0, (int)z0), b = std::min(RX1, (int)z1 + 1);
        auto ask = [&](int x0, int x1) {
          for (int X_ = x0; X_ < x1; X_++) {
            const float px_ = X_ + 0.5f;
            float d = 1e9f;
            for (int i = 0; i < 3; i++) d = std::min(d, nx[i] * px_ + ny[i] * py_ + nc[i]);
            gpx(X_, Y_, c, clamp01(d + grow + 0.5f));
          }
        };
        if (empty || a >= b) continue;
        const int f0 = std::max(a, (int)s0), f1 = std::min(b, (int)s1 + 1);
        if (!solid) { ask(a, b); continue; }
        if (f0 >= f1) { ask(a, b); continue; }
        ask(a, f0);
        gspan(f0, f1, Y_, c);
        ask(f1, b);
      }
      return;
    }
    auto sign = [](int ax, int ay, int bx, int by, int cx_, int cy_) {
      return (ax - cx_) * (by - cy_) - (bx - cx_) * (ay - cy_);
    };
    for (int y = miny; y <= maxy; y++)
      for (int x = minx; x <= maxx; x++) {
        int d1 = sign(x, y, x0, y0, x1, y1);
        int d2 = sign(x, y, x1, y1, x2, y2);
        int d3 = sign(x, y, x2, y2, x0, y0);
        bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
        bool pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
        if (!(neg && pos)) px(x, y, c);
      }
  }

  // --- text: the classic 5x7 glyphs, 6*size advance, same as Adafruit_GFX ---
  void setTextColor(uint16_t c) { textcolor = c; }
  void setTextSize(uint8_t s) { textsize_x = textsize_y = (s ? s : 1); }
  void setCursor(int16_t x, int16_t y) { cursor_x = x; cursor_y = y; }

  void drawChar(char ch, int x, int y) {
    const uint8_t *g = GLCD_FONT + (uint8_t)ch * 5;
    for (int i = 0; i < 5; i++) {
      uint8_t line = g[i];
      for (int j = 0; j < 8; j++, line >>= 1)
        if (line & 1) fillRect(x + i * textsize_x, y + j * textsize_y, textsize_x, textsize_y, textcolor);
    }
  }
  virtual size_t write(uint8_t ch) {
    if (ch == '\n') { cursor_y += 8 * textsize_y; cursor_x = 0; return 1; }
    drawChar((char)ch, cursor_x, cursor_y);
    cursor_x += 6 * textsize_x;
    return 1;
  }
  virtual size_t write(const uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) write(buf[i]);
    return len;
  }
  void print(char ch) { write((uint8_t)ch); }
  void print(const char *s) { if (s) write((const uint8_t *)s, strlen(s)); }
  void print(const String &s) { write((const uint8_t *)s.c_str(), s.length()); }
  template <typename... A> void printf(const char *f, A... a) {
    char buf[256];
    snprintf(buf, sizeof(buf), f, a...);
    print(buf);
  }
};
