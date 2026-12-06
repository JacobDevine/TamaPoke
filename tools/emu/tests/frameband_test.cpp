// The phone's changed-row finder (android/app/src/main/cpp/phone_frame.h):
// android_main.cpp converts and uploads only the band it reports, so a row it
// misses is a row the screen never updates. Standalone: no sketch, no SDL.
#include "phone_frame.h"
#include <cstdio>
#include <vector>

static int bad = 0;
static void ck(bool ok, const char *w) { printf("%s  %s\n", ok ? "PASS" : "FAIL", w); if (!ok) bad++; }

int main() {
  const int W = 1440, H = 3121;   // the S24's grid
  std::vector<uint16_t> a((size_t)W * H), b;
  for (size_t i = 0; i < a.size(); i++) a[i] = (uint16_t)(i * 2654435761u >> 16);
  b = a;
  int lo = -1, hi = -1;

  ck(!frameChangedBand(a.data(), b.data(), W, 0, H, &lo, &hi) && lo == 0 && hi == 0,
     "identical frames give no band");

  b[(size_t)1234 * W + 777] ^= 1;
  ck(frameChangedBand(a.data(), b.data(), W, 0, H, &lo, &hi) && lo == 1234 && hi == 1235,
     "one changed pixel gives exactly its row");
  b = a;

  b[W - 1] ^= 0x8000;                       // the last pixel of the first row
  b[(size_t)(H - 1) * W] ^= 0x8000;         // the first pixel of the last row
  ck(frameChangedBand(a.data(), b.data(), W, 0, H, &lo, &hi) && lo == 0 && hi == H,
     "changes in the first and last rows span the whole frame");
  b = a;

  b[(size_t)100 * W + 5] ^= 4;
  b[(size_t)2000 * W + 1439] ^= 4;
  ck(frameChangedBand(a.data(), b.data(), W, 0, H, &lo, &hi) && lo == 100 && hi == 2001,
     "two changes give the span between them, unchanged rows inside included");

  // The square frame searches only its own rows: a change outside is not one.
  ck(!frameChangedBand(a.data(), b.data(), W, 101, 2000, &lo, &hi) && lo == 101 && hi == 101,
     "a change outside the searched rows is ignored");
  ck(frameChangedBand(a.data(), b.data(), W, 50, 1000, &lo, &hi) && lo == 100 && hi == 101,
     "and one inside them is found, in frame rows");
  ck(!frameChangedBand(a.data(), b.data(), W, 7, 7, &lo, &hi), "an empty range finds nothing");

  printf("%s\n", bad ? "FAILURES" : "every changed row reaches the screen");
  return bad ? 1 : 0;
}
