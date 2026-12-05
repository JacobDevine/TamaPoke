// ANDROID FORK (android/REDESIGN_PLAN.md, part 9c): UI text at the grid's own
// size, for a phone that draws at its screen's resolution.
//
// uifont_hi.h is uifont.h's five Fredoka sizes baked UIFH_SCALE (3) times
// larger, plus UIFH_MICRO for the 5x7 size-1 font. The grid's factor is not a
// whole number (1440 / 466 is 3.09, 1080 / 466 is 2.32), so each glyph is
// resampled to it once, area-weighted, and kept. Layout never changes: the pen
// still advances by uifont.h's own widths, in canvas pixels, and only where
// each glyph lands and how finely it is drawn come from the big table.
//
// The sketch reaches this through gHiText (TamaPoke.ino); the board leaves
// that null and never links this file.
#include "Arduino_GFX_Library.h"
#include "uifont.h"
#include "uifont_hi.h"
#include <cmath>
#include <vector>

extern Arduino_Canvas *gfx;
extern int16_t gPanelH;

#define HI_FONTS 6
#define HI_MICRO 5   // the size-1 stand-in; TamaPoke.ino passes this index

static const UiFontHi *const HI[HI_FONTS] = { &UIFH_TINY, &UIFH_SMALL, &UIFH_MID, &UIFH_BIG, &UIFH_HUGE, &UIFH_MICRO };
static const UiFont *const LO[5] = { &UIF_TINY, &UIF_SMALL, &UIF_MID, &UIF_BIG, &UIF_HUGE };

namespace {
struct HiGlyph {
  bool ready = false;
  int w = 0, h = 0, xo = 0, yo = 0;   // grid pixels, from the pen on the baseline
  std::vector<uint8_t> a;             // coverage 0..255
};
std::vector<HiGlyph> gCache[HI_FONTS];
int32_t gCacheS16 = 0;

inline int srcAt(const UiFontHi &f, const UiGlyphHi &g, int x, int y) {
  if (x < 0 || y < 0 || x >= g.w || y >= g.h) return 0;
  const int n = y * g.w + x;
  return ((f.bits[g.off + (n >> 1)] >> ((n & 1) ? 0 : 4)) & 15) * 17;
}

// Grid pixels per baked pixel.
inline float ratio() { return gfx->s16 / 65536.0f / UIFH_SCALE; }

const HiGlyph &glyphFor(int font, uint8_t ch) {
  if (gCacheS16 != gfx->s16) {   // a new factor: everything is resampled again
    for (auto &v : gCache) v.clear();
    gCacheS16 = gfx->s16;
  }
  std::vector<HiGlyph> &v = gCache[font];
  if (v.empty()) v.resize(95);
  HiGlyph &G = v[ch - 32];
  if (G.ready) return G;
  G.ready = true;
  const UiFontHi &f = *HI[font];
  const UiGlyphHi &g = f.g[ch - 32];
  if (!g.w || !g.h) return G;
  const float r = ratio();
  G.xo = (int)floorf(g.xo * r);
  G.yo = (int)floorf(g.yo * r);
  G.w = (int)ceilf((g.xo + g.w) * r) - G.xo;
  G.h = (int)ceilf((g.yo + g.h) * r) - G.yo;
  G.a.assign((size_t)G.w * G.h, 0);
  // Each grid pixel averages the baked pixels under it, by area.
  for (int v_ = 0; v_ < G.h; v_++) {
    const float sy0 = (G.yo + v_) / r - g.yo, sy1 = (G.yo + v_ + 1) / r - g.yo;
    for (int u = 0; u < G.w; u++) {
      const float sx0 = (G.xo + u) / r - g.xo, sx1 = (G.xo + u + 1) / r - g.xo;
      float sum = 0.0f;
      for (int y = (int)floorf(sy0); y < sy1; y++) {
        const float wy = fminf(sy1, y + 1.0f) - fmaxf(sy0, (float)y);
        if (wy <= 0.0f) continue;
        for (int x = (int)floorf(sx0); x < sx1; x++) {
          const float wx = fminf(sx1, x + 1.0f) - fmaxf(sx0, (float)x);
          if (wx > 0.0f) sum += wx * wy * srcAt(f, g, x, y);
        }
      }
      const int a = (int)(sum / ((sx1 - sx0) * (sy1 - sy0)) + 0.5f);
      G.a[(size_t)v_ * G.w + u] = (uint8_t)(a > 255 ? 255 : a);
    }
  }
  return G;
}

// One glyph with its pen at grid (gx, gy) on the baseline, clipped the way
// UiCanvas::write() clips: inside the canvas's rows and its 466 columns.
void blitGlyph(const HiGlyph &G, int gx, int gy, uint16_t col) {
  uint16_t *fb = gfx->getFramebuffer();
  const int maxY = gfx->X(gPanelH) < gfx->ph ? gfx->X(gPanelH) : gfx->ph;
  for (int j = 0; j < G.h; j++) {
    const int Y = gy + G.yo + j;
    if (Y < 0 || Y >= maxY) continue;
    uint16_t *row = fb + (size_t)Y * gfx->pw;
    const uint8_t *src = G.a.data() + (size_t)j * G.w;
    for (int i = 0; i < G.w; i++) {
      const int a = src[i];
      if (!a) continue;
      const int X = gx + G.xo + i;
      if (X < 0 || X >= gfx->pw) continue;
      row[X] = a == 255 ? col : Arduino_Canvas::mix565(row[X], col, a + (a >> 7));
    }
  }
}
}  // namespace

// Draws `s` with its pen starting at canvas x on canvas baseline baseY (the
// origin already applied), advancing by uifont.h's widths -- exactly where
// UiCanvas::write() would put each glyph. For HI_MICRO, (x, baseY) is the
// size-1 text's top-left corner instead, and the run is centred in the 6 px
// cells the 5x7 font would have used.
bool hiTextDraw(int font, const uint8_t *s, size_t len, int x, int baseY, uint16_t col) {
  if (!gfx || !gfx->scaled() || font < 0 || font >= HI_FONTS) return false;
  for (size_t k = 0; k < len; k++)
    if (s[k] < 32 || s[k] >= 127) return false;
  const float S = gfx->S();
  if (font == HI_MICRO) {
    // the baked advances, in canvas pixels; squeezed if they overrun the cells
    const float r = 1.0f / UIFH_SCALE, monoW = 6.0f * len;
    float total = 0.0f;
    for (size_t k = 0; k < len; k++) total += HI[font]->g[s[k] - 32].adv * r;
    const float k_ = total > monoW - 1.0f ? (monoW - 1.0f) / total : 1.0f;
    float pen = x + (monoW - 1.0f - total * k_) / 2.0f;
    const int gy = (int)lroundf((baseY + 7) * S);   // the 5x7 font's baseline
    for (size_t k = 0; k < len; k++) {
      const HiGlyph &G = glyphFor(font, s[k]);
      if (G.w) blitGlyph(G, (int)lroundf(pen * S), gy, col);
      pen += HI[font]->g[s[k] - 32].adv * r * k_;
    }
    return true;
  }
  const UiFont &lo = *LO[font];
  const int gy = (int)lroundf(baseY * S);
  int pen = x;
  for (size_t k = 0; k < len; k++) {
    const HiGlyph &G = glyphFor(font, s[k]);
    if (G.w) blitGlyph(G, (int)lroundf(pen * S), gy, col);
    pen += lo.g[s[k] - 32].adv;
  }
  return true;
}
