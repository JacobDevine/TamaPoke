// ANDROID FORK: the ghost finger (section 23, "show, don't tell").
//
// Playtesters did not know what to do in the bath scrub or the type ritual.
// More words would have had to be written seven times and read by nobody, so
// instead a hand appears after a moment of idling and PERFORMS the gesture on
// the real target: it rubs the dirt that is left, flicks the fire, taps the pad
// that is lit. It goes the moment a finger touches the glass and comes back
// after FORK_HINT_IDLE_MS without one, so it never gets in the way of someone
// who already knows.
//
// Pure: positions in whatever offsets the caller uses, time in ms. The scrub and
// the ritual each say WHERE (from their own state); these say HOW, as a loop.
// The sketch draws the hand (drawForkHint()).
#pragma once
#include <stdint.h>
#include <math.h>

#define FORK_HINT_IDLE_MS 1500u   // no finger for this long and the hand appears

struct ForkHint {
  bool on = false;
  float x = 0, y = 0;   // where the fingertip is
  bool press = false;   // touching (drawn with a ring) or hovering
};

// The time into the hint, for an idle that began at `since`.
static inline uint32_t forkHintT(uint32_t ms, uint32_t since) {
  return ms - since - FORK_HINT_IDLE_MS;
}
// Idle long enough (and not before `since`)?
static inline bool forkHintDue(uint32_t ms, uint32_t since) {
  return (int32_t)(ms - since) >= (int32_t)FORK_HINT_IDLE_MS;
}
static inline float forkHintEase(float f) { return f < 0 ? 0 : f > 1 ? 1 : f * f * (3 - 2 * f); }

// Hover in from below-right, press for a moment, lift: a tap. 1200 ms.
static inline void forkHintTap(ForkHint *h, uint32_t t, float x, float y) {
  t %= 1200;
  h->on = true;
  const float in = forkHintEase(t / 400.0f);
  h->x = x + 26 * (1 - in);
  h->y = y + 26 * (1 - in);
  h->press = t >= 400 && t < 650;
}
// Press at a, slide to b, lift: a drag, a flick when `fast`. 1900 ms.
static inline void forkHintDrag(ForkHint *h, uint32_t t, float ax, float ay, float bx, float by, bool fast = false) {
  t %= 1900;
  const uint32_t go = fast ? 250 : 800;
  h->on = t < 400 + go + 350;   // then gone, so the next loop reads as a new go
  if (t < 400) { h->x = ax; h->y = ay; h->press = t >= 250; return; }
  const float f = forkHintEase((t - 400) / (float)go);
  h->x = ax + (bx - ax) * f;
  h->y = ay + (by - ay) * f;
  h->press = t < 400 + go;
}
// Pressed, back and forth along (ax, ay) either side of (x, y): a rub. 2000 ms.
static inline void forkHintRub(ForkHint *h, uint32_t t, float x, float y, float ax, float ay, float hz = 2.5f) {
  t %= 2000;
  h->on = true;
  const float s = t < 250 || t >= 1750 ? 0 : sinf((t - 250) / 1000.0f * 2 * (float)M_PI * hz);
  h->x = x + ax * s;
  h->y = y + ay * s;
  h->press = t >= 250 && t < 1750;
}
// Pressed, round a circle of radius r about (x, y). 2400 ms.
static inline void forkHintCircle(ForkHint *h, uint32_t t, float x, float y, float r, float laps = 2) {
  t %= 2400;
  h->on = true;
  const float a = t < 300 ? 0 : (t - 300) / 1800.0f * 2 * (float)M_PI * laps;
  const float e = t >= 2100 ? 2 * (float)M_PI * laps : a;
  h->x = x + r * cosf(e);
  h->y = y + r * sinf(e);
  h->press = t >= 300 && t < 2100;
}
// Pressed and held still for `holdMs`, then lifted.
static inline void forkHintHold(ForkHint *h, uint32_t t, float x, float y, uint32_t holdMs = 1500) {
  t %= 400 + holdMs + 600;
  h->on = true;
  h->x = x;
  h->y = y;
  h->press = t >= 400 && t < 400 + holdMs;
}
