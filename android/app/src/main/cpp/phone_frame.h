// Which rows of a frame changed (android/REDESIGN_PLAN.md, part 10b).
//
// The phone draws every frame at the screen's own size (part 9), and turning
// the whole RGB565 framebuffer into ARGB and uploading it costs ~5 ms a frame.
// Most frames change a band of rows -- a creature walking, a bar filling -- so
// android_main.cpp keeps a copy of the last frame it uploaded, asks this which
// rows differ, and converts and uploads only those. Kept apart from SDL so a
// host test can drive it (tools/emu/tests/frameband_test.cpp).
#pragma once
#include <stdint.h>

// Rows [r0, r1) of two frames `w` pixels wide. On a difference, *lo and *hi
// are the first changed row and one past the last, and it returns true. With
// none (or an empty range) it returns false and sets *lo = *hi = r0.
bool frameChangedBand(const uint16_t *prev, const uint16_t *cur, int w, int r0, int r1,
                      int *lo, int *hi);
