// See phone_frame.h.
#include "phone_frame.h"
#include <string.h>

bool frameChangedBand(const uint16_t *prev, const uint16_t *cur, int w, int r0, int r1,
                      int *lo, int *hi) {
  const size_t row = (size_t)w * sizeof(uint16_t);
  int a = r0;
  while (a < r1 && memcmp(prev + (size_t)a * w, cur + (size_t)a * w, row) == 0) a++;
  if (a >= r1) { *lo = *hi = r0; return false; }
  // from the bottom: the unchanged rows below the band are skipped as cheaply
  int b = r1;
  while (b > a + 1 && memcmp(prev + (size_t)(b - 1) * w, cur + (size_t)(b - 1) * w, row) == 0) b--;
  *lo = a; *hi = b;
  return true;
}
