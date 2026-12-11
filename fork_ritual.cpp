#include "fork_ritual.h"
#include "fork.h"
#include "fork_i18n.h"
#include "pet.h"
#include "dex.h"
#include "types.h"
#include <string.h>
#include <math.h>

// See fork_ritual.h. Every ritual here is a few lines of rules over the finger
// and the clock; the sketch draws them from the same struct.

static ForkRit R;
static int16_t gTestType = -1;

const ForkRit &forkRitual() { return R; }

static uint32_t dayOf(const Pet &p) { return p.lastSeenEpoch / 86400; }

uint8_t forkRitualType(const Pet &p) {
  if (!forkFeatures() || p.isEgg()) return 0xFF;
  if (gTestType >= 0 && gTestType < TYPE_COUNT) return (uint8_t)gTestType;
  if (p.speciesId < 1 || p.speciesId > DEX_COUNT) return 0xFF;
  const DexEntry &d = DEX_TBL[p.speciesId];
  const bool second = d.type2 < TYPE_COUNT && d.type2 != d.type1 && (dayOf(p) & 1);
  const uint8_t t = second ? d.type2 : d.type1;
  return t < TYPE_COUNT ? t : 0xFF;
}

bool forkRitualDoneToday(const Pet &p) {
  return forkData.st.ritDay != 0 && forkData.st.ritDay == dayOf(p);
}

bool forkRitualAvailable(const Pet &p) {
  return forkTouchable(p) && !R.active && !forkRitualDoneToday(p) &&
         forkRitualType(p) < TYPE_COUNT;
}

bool forkRitualActive() { return forkFeatures() && R.active; }

uint32_t forkRitualMsLeft(uint32_t ms) {
  if (!forkRitualActive()) return 0;
  return (int32_t)(R.until - ms) > 0 ? R.until - ms : 0;
}

// --- helpers -------------------------------------------------------------------

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float d2(float ax, float ay, float bx, float by) {
  const float dx = ax - bx, dy = ay - by;
  return dx * dx + dy * dy;
}
static bool nearP(const ForkRitProp &q, float x, float y, float r) { return d2(q.x, q.y, x, y) <= r * r; }
static float wrapAng(float a) {
  while (a > (float)M_PI) a -= 2.0f * (float)M_PI;
  while (a <= -(float)M_PI) a += 2.0f * (float)M_PI;
  return a;
}
static void event(uint8_t e, int8_t prop, uint32_t ms) {
  R.ev = e;
  R.evT = ms ? ms : 1;
  R.evProp = prop;
}
static void trail(int16_t x, int16_t y, uint32_t ms) {
  R.trX[R.trHead] = x;
  R.trY[R.trHead] = y;
  R.trT[R.trHead] = ms ? ms : 1;
  R.trHead = (uint8_t)((R.trHead + 1) % FORK_RIT_TRAIL);
}
// x kept inside the scene, `m` px from its edge.
static float inX(float x, float m) { return clampf(x, -(float)R.g.half + m, (float)R.g.half - m); }
// Somewhere on one side of the creature, inside the scene.
static float side(int s, float gap) { return inX(s * (R.g.bodyHalf + gap), 30); }
static void prop(uint8_t i, float x, float y) {
  ForkRitProp &q = R.p[i];
  q = ForkRitProp();
  q.x = q.bx = x;
  q.y = q.by = y;
  if (R.n < i + 1) R.n = i + 1;
}
static bool inBody(float x, float y) {
  return fabsf(x) <= R.g.bodyHalf + 30 && y >= R.g.head - 30 && y <= 20;
}
// Up to `n` spots in a box, apart from each other where they can be.
static void scatter(uint8_t first, uint8_t n, float x0, float x1, float y0, float y1, float apart) {
  if (y1 < y0 + 20) y1 = y0 + 20;
  for (uint8_t i = 0; i < n; i++) {
    float x = 0, y = 0;
    for (int tries = 0; tries < 200; tries++) {
      x = x0 + (float)random((long)(x1 - x0 + 1));
      y = y0 + (float)random((long)(y1 - y0 + 1));
      bool ok = true;
      for (uint8_t k = first; k < first + i && ok; k++) ok = d2(R.p[k].x, R.p[k].y, x, y) >= apart * apart;
      if (ok) break;
    }
    prop(first + i, x, y);
  }
}
static void newSeq(uint8_t len) {
  R.len = len;
  for (uint8_t i = 0; i < len; i++) {
    uint8_t k;
    do { k = (uint8_t)random(4); } while (i && k == R.seq[i - 1]);
    R.seq[i] = k;
  }
  R.pos = 0;
}
// Dark: where the shadows' three slots are.
static float darkSlotX(uint8_t s) {
  float w = R.g.bodyHalf + 40;
  if (w < 100) w = 100;
  if (w > R.g.half - 50) w = R.g.half - 50;
  return ((int)s - 1) * w;
}
static float darkY() {
  float y = R.g.head - 80;
  return y < R.g.sky + 60 ? R.g.sky + 60 : y;
}

// --- setting each one up --------------------------------------------------------

static void setup(uint32_t ms) {
  const ForkRitGeom &g = R.g;
  switch (R.type) {
    case T_NORMAL: prop(0, side(1, 50), -20); break;
    case T_FIRE:
      prop(0, side(-1, 55), -4);
      R.a = 30;   // the heat
      break;
    case T_WATER: R.spawnT = ms; break;
    case T_GRASS: prop(0, 0, g.head - 60); break;
    case T_ICE: prop(0, side(1, 65), -4); break;
    case T_FIGHTING:
      prop(0, side(-1, 55), g.head * 0.5f);
      prop(1, side(1, 55), g.head * 0.5f);
      R.lit = -1;
      R.phaseT = ms + 700;
      break;
    case T_POISON: prop(0, side(-1, 75), -30); break;
    case T_GROUND: prop(0, side(1, 70), -6); break;
    case T_FLYING: prop(0, side(-1, 60), g.head + 10); break;
    case T_PSYCHIC: {
      const float top = g.head - 30 < g.sky + 40 ? g.sky + 40 : g.head - 30;
      const float low = g.head * 0.35f;
      prop(0, side(-1, 55), top);
      prop(1, side(1, 55), top);
      prop(2, side(-1, 55), low);
      prop(3, side(1, 55), low);
      newSeq(3);
      R.phase = FORK_RIT_PH_SHOW;
      R.phaseT = ms + 700;
      break;
    }
    case T_BUG: {
      const float lo = g.sky + 40, hi = g.head - 40 > lo + 60 ? g.head - 40 : lo + 60;
      scatter(0, 5, -g.half + 40, g.half - 40, lo, hi, 80);
      break;
    }
    case T_ROCK:
      for (uint8_t i = 0; i < 3; i++) prop(i, inX(-(g.bodyHalf + 45 + 44 * i), 24), -12);
      prop(3, side(1, 70), 0);
      break;
    case T_GHOST:
      scatter(0, 3, -g.half + 40, g.half - 40, g.sky + 40, -40, 90);
      break;
    case T_DARK:
      for (uint8_t i = 0; i < 3; i++) { prop(i, darkSlotX(i), darkY()); R.p[i].st = i; }
      R.b = (float)random(3);   // which shadow it is under
      R.phase = FORK_RIT_PH_SHOW;
      R.phaseT = ms + 1200;
      break;
    default: break;   // ELECTRIC, DRAGON, STEEL, FAIRY: the finger is all they need
  }
}

bool forkRitualBegin(const Pet &p, const ForkRitGeom &g, uint32_t ms) {
  if (!forkRitualAvailable(p)) return false;
  R = ForkRit();
  R.active = true;
  R.type = forkRitualType(p);
  R.g = g;
  if (R.g.head > -40) R.g.head = -40;
  if (R.g.sky > R.g.head - 60) R.g.sky = (int16_t)(R.g.head - 60);
  if (R.g.half < 120) R.g.half = 120;
  if (R.g.bodyHalf < 20) R.g.bodyHalf = 20;
  R.start = R.lastTick = R.upT = ms;
  R.until = ms + FORK_RIT_MS;
  setup(ms);
  Serial.printf("fork: ritual %s\n", typeName(R.type));
  return true;
}

void forkRitualCancel() {
  if (!R.active) return;
  R.active = false;
  Serial.println("fork: ritual cancelled");
}

// --- the finger ------------------------------------------------------------------

void forkRitualDown(int16_t x, int16_t y, uint32_t ms) {
  if (!forkRitualActive()) return;
  R.down = true;
  R.fx = R.x0 = x;
  R.fy = R.y0 = y;
  R.downT = R.moveT = ms;
  R.grab = -1;
  R.hasPrev = false;
  switch (R.type) {
    case T_NORMAL:
      if (R.p[0].st == 0 && nearP(R.p[0], x, y, 56)) R.grab = 0;
      break;
    case T_WATER: {
      int8_t best = -1;
      float bd = 46.0f * 46.0f;
      for (uint8_t i = 0; i < R.n; i++) {
        if (R.p[i].st != 1) continue;
        const float d = d2(R.p[i].x, R.p[i].y, x, y);
        if (d <= bd) { bd = d; best = (int8_t)i; }
      }
      if (best >= 0) {
        R.p[best].st = 2;   // popped: drawn as a burst for a moment
        R.p[best].t = ms;
        R.count++;
        R.prog = R.count * 10.0f;
        event(FORK_RIT_EV_GOOD, best, ms);
      }
      break;
    }
    case T_ICE:
      if (nearP(R.p[0], x, y, 62)) {
        R.count++;
        R.prog = R.count * 100.0f / 12;
        event(R.count >= 12 ? FORK_RIT_EV_GOOD : FORK_RIT_EV_STEP, 0, ms);
      }
      break;
    case T_FIGHTING:
      for (uint8_t k = 0; k < 2; k++) {
        if (!nearP(R.p[k], x, y, 56)) continue;
        if (k == R.lit) {
          R.count++;
          R.prog = R.count * 100.0f / 8;
          event(FORK_RIT_EV_GOOD, (int8_t)k, ms);
        } else if (R.lit >= 0) {
          event(FORK_RIT_EV_BAD, (int8_t)k, ms);
        } else {
          break;   // between pads: nothing to hit yet
        }
        R.lit = -1;
        R.phaseT = ms + 350;
        break;
      }
      break;
    case T_GROUND:
      if (nearP(R.p[0], x, y, 64)) R.grab = 0;
      break;
    case T_PSYCHIC:
      if (R.phase != FORK_RIT_PH_INPUT) break;
      for (uint8_t k = 0; k < 4; k++) {
        if (!nearP(R.p[k], x, y, 50)) continue;
        R.p[k].t = ms;   // a flash where it was touched
        if (k == R.seq[R.pos]) {
          R.p[k].st = 1;
          if (++R.pos >= R.len) {
            R.round++;
            R.prog = R.round * 100.0f / 3;
            event(FORK_RIT_EV_GOOD, (int8_t)k, ms);
            if (R.round < 3) newSeq((uint8_t)(3 + R.round));
            R.phase = FORK_RIT_PH_SHOW;
            R.phaseT = ms + 900;
          } else {
            event(FORK_RIT_EV_STEP, (int8_t)k, ms);
          }
        } else {
          R.p[k].st = 2;
          event(FORK_RIT_EV_BAD, (int8_t)k, ms);
          R.pos = 0;   // the same order again
          R.phase = FORK_RIT_PH_SHOW;
          R.phaseT = ms + 1000;
        }
        break;
      }
      break;
    case T_BUG:
      R.count = nearP(R.p[0], x, y, 46) ? 1 : 0;
      if (R.count) { R.prog = 20; event(FORK_RIT_EV_STEP, 0, ms); }
      break;
    case T_ROCK: {
      for (uint8_t i = 0; i < 3; i++)
        if (R.p[i].st == 0 && nearP(R.p[i], x, y, 46)) { R.grab = (int8_t)i; R.p[i].st = 1; break; }
      break;
    }
    case T_DARK:
      if (R.phase != FORK_RIT_PH_INPUT) break;
      for (uint8_t i = 0; i < 3; i++) {
        if (!nearP(R.p[i], x, y, 60)) continue;
        const bool hit = i == (uint8_t)R.b;
        if (hit) {
          R.round++;
          R.prog = R.round * 100.0f / 3;
        }
        event(hit ? FORK_RIT_EV_GOOD : FORK_RIT_EV_BAD, (int8_t)i, ms);
        R.lit = (int8_t)i;   // the one picked, shown in the reveal
        R.phase = FORK_RIT_PH_REVEAL;
        R.phaseT = ms + 1000;
        break;
      }
      break;
    default: break;
  }
  if (R.type == T_FAIRY || R.type == T_ELECTRIC || R.type == T_STEEL) trail(x, y, ms);
}

void forkRitualMove(int16_t x, int16_t y, uint32_t ms) {
  if (!forkRitualActive() || !R.down) return;
  const float mx = (float)(x - R.fx), my = (float)(y - R.fy);
  const float seg = sqrtf(mx * mx + my * my);
  const uint32_t dtm = ms > R.moveT ? ms - R.moveT : 1;
  switch (R.type) {
    case T_NORMAL:
      if (R.grab == 0) { R.p[0].x = x; R.p[0].y = y; }
      break;
    case T_ELECTRIC:
      if (inBody(x, y) && seg / (float)dtm >= 0.45f) {
        R.a = clampf(R.a + seg * 0.03f, 0, 100);
        trail(x, y, ms);
      }
      break;
    case T_POISON: {
      const ForkRitProp &c = R.p[0];
      const float r2 = d2(c.x, c.y, x, y);
      if (r2 >= 18.0f * 18 && r2 <= 125.0f * 125) {
        const float ang = atan2f(y - c.y, x - c.x);
        if (R.hasPrev) R.sum += wrapAng(ang - R.prevAng);
        R.prevAng = ang;
        R.hasPrev = true;
        R.prog = clampf(fabsf(R.sum) / (6.0f * (float)M_PI) * 100.0f, 0, 100);
      } else {
        R.hasPrev = false;
      }
      break;
    }
    case T_GROUND:
      if (R.grab == 0 && my > 0) {
        const int before = (int)(R.prog / 20);
        R.prog = clampf(R.prog + my * 0.4f, 0, 100);
        if ((int)(R.prog / 20) > before) event(FORK_RIT_EV_STEP, 0, ms);
      }
      break;
    case T_BUG:
      if (R.count > 0 && R.count < 5 && nearP(R.p[R.count], x, y, 42)) {
        R.count++;
        R.prog = R.count * 20.0f;
        event(R.count == 5 ? FORK_RIT_EV_GOOD : FORK_RIT_EV_STEP, (int8_t)(R.count - 1), ms);
      }
      break;
    case T_ROCK:
      if (R.grab >= 0) { R.p[R.grab].x = x; R.p[R.grab].y = y; }
      break;
    case T_STEEL:
      if (seg < 3) return;   // too short to have a heading: wait for more
      if (inBody(x, y)) {
        const float h = atan2f(my, mx);
        if (R.hasPrev) {
          const float d = wrapAng(h - R.prevAng);
          if (fabsf(d) < 2.2f) R.sum += d;   // turning, not reversing
        }
        R.prevAng = h;
        R.hasPrev = true;
        R.prog = clampf(fabsf(R.sum) / (10.0f * (float)M_PI) * 100.0f, 0, 100);
        trail(x, y, ms);
      } else {
        R.hasPrev = false;
      }
      break;
    case T_FAIRY:
      if (y <= R.g.head - 5 && R.fy <= R.g.head - 5) {
        R.prog = clampf(R.prog + seg * 0.12f, 0, 100);
        trail(x, y, ms);
      }
      break;
    default: break;
  }
  R.fx = x;
  R.fy = y;
  R.moveT = ms;
}

float forkRitualRoarLevel(uint32_t ms) {
  if (!R.active || !R.down) return 0;
  const uint32_t ph = (ms - R.downT) % 2400;
  return ph < 1200 ? ph / 12.0f : (2400 - ph) / 12.0f;
}

void forkRitualUp(int16_t x, int16_t y, uint32_t ms) {
  if (!forkRitualActive() || !R.down) return;
  if (x != R.fx || y != R.fy) forkRitualMove(x, y, ms);
  const float dx = (float)(x - R.x0), dy = (float)(y - R.y0);
  const uint32_t held = ms - R.downT;
  switch (R.type) {
    case T_NORMAL:
      if (R.grab == 0) {
        const float len = sqrtf(dx * dx + dy * dy);
        if (len >= 50) {
          R.p[0].st = 1;   // in flight
          R.p[0].t = ms;
          R.p[0].vx = dx / len * 700;
          R.p[0].vy = dy / len * 700;
          event(FORK_RIT_EV_STEP, 0, ms);
        } else {
          R.p[0].x = R.p[0].bx;
          R.p[0].y = R.p[0].by;
        }
      }
      break;
    case T_FIRE:
      if (dy <= -40 && held < 800) {
        R.a += 18;
        event(FORK_RIT_EV_STEP, 0, ms);
      }
      break;
    case T_FLYING:
      if (fabsf(dx) >= 60 && fabsf(dx) > 1.5f * fabsf(dy) && held < 800) {
        R.a = clampf(R.a + 30, 0, 100);
        event(FORK_RIT_EV_STEP, 0, ms);
      }
      break;
    case T_BUG:
      if (R.count > 0 && R.count < 5) {
        event(FORK_RIT_EV_BAD, -1, ms);   // let go too soon: start again from 1
        R.count = 0;
        R.prog = 0;
      }
      break;
    case T_ROCK:
      if (R.grab >= 0) {
        ForkRitProp &s = R.p[R.grab];
        if (nearP(R.p[3], x, y, 70)) {
          s.st = 2;
          s.x = R.p[3].x;
          s.y = -12.0f - 24.0f * R.count;
          R.count++;
          R.prog = R.count * 100.0f / 3;
          event(FORK_RIT_EV_GOOD, R.grab, ms);
        } else {
          s.st = 0;
          s.x = s.bx;
          s.y = s.by;
        }
      }
      break;
    case T_DRAGON: {
      const float lvl = forkRitualRoarLevel(ms);
      if (lvl >= FORK_RIT_ROAR_LO && lvl <= FORK_RIT_ROAR_HI) {
        R.count++;
        R.prog = R.count * 100.0f / 3;
        event(FORK_RIT_EV_GOOD, -1, ms);
      } else {
        event(FORK_RIT_EV_BAD, -1, ms);
      }
      R.a = lvl;   // the last roar's strength, for drawing
      break;
    }
    default: break;
  }
  R.down = false;
  R.grab = -1;
  R.hasPrev = false;
  R.upT = ms;
}

// --- the ghost finger -------------------------------------------------------------

bool forkRitualHint(uint32_t ms, ForkHint *h) {
  *h = ForkHint();
  if (!forkRitualActive() || R.down || !forkHintDue(ms, R.upT)) return false;
  const uint32_t t = forkHintT(ms, R.upT);
  const ForkRitGeom &g = R.g;
  const float mid = g.head * 0.5f;   // half way up the creature
  switch (R.type) {
    case T_NORMAL: {   // grab the ball and fling it away from the creature
      const ForkRitProp &b = R.p[0];
      if (b.st != 0) return false;
      const float out = b.x >= 0 ? 1.0f : -1.0f;
      forkHintDrag(h, t, b.x, b.y, b.x + out * 110, b.y - 70, true);
      break;
    }
    case T_FIRE: {     // flick up from the fire, three in a row: one flick
      // adds less than the heat loses in a loop, so a hand showing one at a
      // time would show a pace at which the fire never warms (ritual_test)
      const uint32_t u = t % 2400, f = u % 600;
      const float x = R.p[0].x, y0 = R.p[0].y - 10;
      h->on = u < 1800;
      h->x = x;
      h->y = f < 100 ? y0 : y0 - 100 * forkHintEase((f - 100) / 250.0f);
      h->press = f >= 100 && f < 350;
      break;
    }
    case T_WATER: {    // tap a bubble: the lowest, which has the longest left
      int8_t best = -1;
      for (uint8_t i = 0; i < R.n; i++)
        if (R.p[i].st == 1 && (best < 0 || R.p[i].y > R.p[best].y)) best = (int8_t)i;
      if (best < 0) return false;
      forkHintTap(h, t, R.p[best].x, R.p[best].y);
      break;
    }
    case T_ELECTRIC:   // rub the creature, fast
      forkHintRub(h, t, 0, mid, g.bodyHalf * 0.7f, 0, 4.0f);
      break;
    case T_GRASS:      // hold the can where it is, over its head
      forkHintHold(h, t, R.p[0].x, R.p[0].y, 1800);
      break;
    case T_ICE:        // pat the snow
      forkHintTap(h, t, R.p[0].x, R.p[0].y - 10);
      break;
    case T_FIGHTING:   // hit the pad that is lit; nothing between pads
      if (R.lit < 0 || R.lit > 1) return false;
      forkHintTap(h, t, R.p[R.lit].x, R.p[R.lit].y);
      break;
    case T_POISON:     // laps round the cauldron
      forkHintCircle(h, t, R.p[0].x, R.p[0].y, 45);   // inside the 18-125 band, and on screen at the edge
      break;
    case T_GROUND:     // drag down from the mound
      forkHintDrag(h, t, R.p[0].x, R.p[0].y - 30, R.p[0].x, R.p[0].y + 60);
      break;
    case T_FLYING: {   // flick sideways by the pinwheel, one way then the other
      const float dir = (t / 1900) % 2 ? -1.0f : 1.0f;
      forkHintDrag(h, t, R.p[0].x - dir * 60, R.p[0].y + 50, R.p[0].x + dir * 60, R.p[0].y + 50, true);
      break;
    }
    case T_PSYCHIC:    // point at the orbs in turn, never in the answer's order
    case T_DARK: {
      if (R.phase != FORK_RIT_PH_INPUT) return false;
      const uint8_t n = R.type == T_PSYCHIC ? 4 : 3;
      const uint8_t k = (uint8_t)((t / 700) % n);
      h->on = true;
      h->x = R.p[k].x + 10;
      h->y = R.p[k].y + 24;
      h->press = false;
      break;
    }
    case T_BUG: {      // one stroke through the fireflies, 1 to 5
      const uint32_t u = t % 2600;
      h->on = u < 2300;
      if (u < 300) { h->x = R.p[0].x; h->y = R.p[0].y; h->press = u >= 200; break; }
      const float f = (u - 300) / 1700.0f * 4;
      const uint8_t seg = f >= 4 ? 3 : (uint8_t)f;
      const float e = forkHintEase(f >= 4 ? 1 : f - seg);
      h->x = R.p[seg].x + (R.p[seg + 1].x - R.p[seg].x) * e;
      h->y = R.p[seg].y + (R.p[seg + 1].y - R.p[seg].y) * e;
      h->press = u < 2000;
      break;
    }
    case T_ROCK: {     // drag a loose stone onto the pile
      for (uint8_t i = 0; i < 3; i++) {
        if (R.p[i].st != 0) continue;
        forkHintDrag(h, t, R.p[i].x, R.p[i].y, R.p[3].x, R.p[3].y - 24.0f * R.count - 12);
        return h->on;
      }
      return false;
    }
    case T_GHOST: {    // hold the light on a wisp not yet found
      for (uint8_t i = 0; i < R.n; i++) {
        if (R.p[i].st) continue;
        forkHintHold(h, t, R.p[i].x, R.p[i].y, 900);
        return true;
      }
      return false;
    }
    case T_DRAGON:     // hold, and let go with the gauge in the green (~860-1100 ms)
      forkHintHold(h, t, 0, mid, 1000);
      break;
    case T_STEEL:      // little circles on the creature
      forkHintCircle(h, t, 0, mid, 24, 3);
      break;
    case T_FAIRY:      // a trail across the sky above its head
      forkHintDrag(h, t, -g.half * 0.6f, g.head - 40, g.half * 0.6f, g.head - 70);
      break;
    default: return false;
  }
  return h->on;
}

// --- the clock --------------------------------------------------------------------

static void tick(uint32_t ms, float dt) {
  const ForkRitGeom &g = R.g;
  switch (R.type) {
    case T_NORMAL: {
      ForkRitProp &b = R.p[0];
      if (b.st == 1) {
        b.x += b.vx * dt;
        b.y += b.vy * dt;
        if (ms - b.t >= 450) { b.st = 2; b.t = ms; }   // gone: it runs after it
      } else if (b.st == 2 && ms - b.t >= 950) {
        b.st = 0;
        b.x = b.bx;
        b.y = b.by;
        R.count++;
        R.prog = R.count * 25.0f;
        event(FORK_RIT_EV_GOOD, 0, ms);   // brought back
      }
      break;
    }
    case T_FIRE:
      R.a -= 7 * dt;
      if (R.a < 0) R.a = 0;
      if (R.a > 100) {
        R.a = 45;   // too much: it flares and dies down
        R.prog = R.prog > 20 ? R.prog - 20 : 0;
        event(FORK_RIT_EV_BAD, 0, ms);
      } else if (R.a >= FORK_RIT_FIRE_LO && R.a <= FORK_RIT_FIRE_HI) {
        R.prog = clampf(R.prog + 18 * dt, 0, 100);
      }
      break;
    case T_WATER: {
      uint8_t alive = 0;
      for (uint8_t i = 0; i < R.n; i++) {
        ForkRitProp &b = R.p[i];
        if (b.st == 2 && ms - b.t > 250) b.st = 0;   // the burst fades
        if (b.st != 1) continue;
        alive++;
        b.y += b.vy * dt;
        b.x = b.bx + 12 * sinf(b.v + (ms - b.t) / 1000.0f * 3);
        if (b.y < g.sky + 10) b.st = 0;   // floated away
      }
      if (alive < 7 && (int32_t)(ms - R.spawnT) >= 650) {
        R.spawnT = ms;
        for (uint8_t i = 0; i < FORK_RIT_PROPS; i++) {
          if (i < R.n && R.p[i].st != 0) continue;
          prop(i, (float)(-g.half + 30 + random((long)(2 * g.half - 60))), -10);
          ForkRitProp &b = R.p[i];
          b.st = 1;
          b.t = ms;
          b.vy = -(float)(70 + random(50));
          b.v = (float)random(628) / 100.0f;
          break;
        }
      }
      break;
    }
    case T_GRASS: {
      const bool over = R.down && fabsf((float)R.fx) <= g.bodyHalf + 40 &&
                        R.fy <= g.head + 20 && R.fy >= g.sky;
      R.a = over ? 1 : 0;   // pouring
      if (R.down) { R.p[0].x = R.fx; R.p[0].y = R.fy; }
      if (over) R.prog = clampf(R.prog + 25 * dt, 0, 100);
      break;
    }
    case T_ELECTRIC:
      if (R.a >= 100) { R.prog = 100; break; }   // full: charged, before it leaks
      R.a = clampf(R.a - 6 * dt, 0, 100);
      R.prog = R.a;
      break;
    case T_FIGHTING:
      if (R.lit < 0 && (int32_t)(ms - R.phaseT) >= 0) {
        R.lit = (int8_t)random(2);
        R.phaseT = ms + 1000;
      } else if (R.lit >= 0 && (int32_t)(ms - R.phaseT) >= 0) {
        event(FORK_RIT_EV_BAD, R.lit, ms);   // too slow
        R.lit = -1;
        R.phaseT = ms + 350;
      }
      break;
    case T_FLYING:
      R.a = clampf(R.a - 18 * dt, 0, 100);
      R.b += R.a * 0.12f * dt;   // the pinwheel's angle
      R.prog = clampf(R.prog + R.a * 0.3f * dt, 0, 100);
      break;
    case T_PSYCHIC:
      if (R.phase == FORK_RIT_PH_SHOW) {
        const int32_t t = (int32_t)(ms - R.phaseT);
        if (t < 0) { R.lit = -1; break; }
        const uint32_t step = (uint32_t)t / 750;
        if (step >= R.len) {
          R.phase = FORK_RIT_PH_INPUT;
          R.pos = 0;
          R.lit = -1;
        } else {
          R.lit = ((uint32_t)t % 750 < 550) ? (int8_t)R.seq[step] : -1;
        }
      }
      for (uint8_t k = 0; k < 4; k++)
        if (R.p[k].st && ms - R.p[k].t > 300) R.p[k].st = 0;
      break;
    case T_GHOST:
      for (uint8_t i = 0; i < R.n; i++) {
        ForkRitProp &w = R.p[i];
        w.y = w.by + 6 * sinf((ms % 6283) / 400.0f + i * 2);
        if (w.st || !R.down) continue;
        if (!nearP(w, R.fx, R.fy, 50)) continue;
        w.v += dt * 1000;
        if (w.v >= 600) {
          w.st = 1;
          w.t = ms;
          R.count++;
          R.prog = R.count * 100.0f / 3;
          event(FORK_RIT_EV_GOOD, (int8_t)i, ms);
        }
      }
      break;
    case T_DARK: {
      const int32_t t = (int32_t)(ms - R.phaseT);
      const uint32_t swapMs = (uint32_t)(520 - 90 * (R.round < 3 ? R.round : 2));
      if (R.phase == FORK_RIT_PH_SHOW && t >= 0) {
        R.phase = FORK_RIT_PH_SHUFFLE;
        R.pos = 0;
        R.len = (uint8_t)(3 + 2 * R.round);
        R.seq[0] = (uint8_t)random(3);
        R.seq[1] = (uint8_t)((R.seq[0] + 1 + random(2)) % 3);
        R.phaseT = ms;
      } else if (R.phase == FORK_RIT_PH_SHUFFLE) {
        // the two shadows in slots seq[0] and seq[1] trade places, in an arc
        const float f = clampf((float)(ms - R.phaseT) / swapMs, 0, 1);
        for (uint8_t i = 0; i < 3; i++) {
          ForkRitProp &s = R.p[i];
          if (s.st == R.seq[0] || s.st == R.seq[1]) {
            const uint8_t to = s.st == R.seq[0] ? R.seq[1] : R.seq[0];
            const float x0 = darkSlotX(s.st), x1 = darkSlotX(to);
            s.x = x0 + (x1 - x0) * f;
            s.y = darkY() + (s.st == R.seq[0] ? -1 : 1) * 34 * sinf(f * (float)M_PI);
          } else {
            s.x = darkSlotX(s.st);
            s.y = darkY();
          }
        }
        if (f >= 1) {
          for (uint8_t i = 0; i < 3; i++) {
            ForkRitProp &s = R.p[i];
            if (s.st == R.seq[0]) s.st = R.seq[1];
            else if (s.st == R.seq[1]) s.st = R.seq[0];
            s.x = darkSlotX(s.st);
            s.y = darkY();
          }
          if (++R.pos >= R.len) {
            R.phase = FORK_RIT_PH_INPUT;
          } else {
            R.seq[0] = (uint8_t)random(3);
            R.seq[1] = (uint8_t)((R.seq[0] + 1 + random(2)) % 3);
            R.phaseT = ms;
          }
        }
      } else if (R.phase == FORK_RIT_PH_REVEAL && t >= 0) {
        R.lit = -1;
        R.phase = FORK_RIT_PH_SHOW;
        R.phaseT = ms + 1000;
      }
      break;
    }
    default: break;
  }
}

// --- what it pays ---------------------------------------------------------------

static void pay(Pet &p) {
  ForkState &s = forkData.st;
  const uint32_t day = dayOf(p);
  const bool onward = s.ritDay && s.ritDay + 1 == day;
  // A run per TYPE (fork.h section 21): days in a row the ritual was done by a
  // creature of that type, whichever ritual it was that day -- so both types of
  // a dual-typed creature count, though its ritual alternates between them.
  const DexEntry &de = DEX_TBL[p.speciesId];
  for (uint8_t t = 0; t < TYPE_COUNT; t++) {
    const bool has = de.type1 == t || de.type2 == t;
    s.ritRun[t] = has ? (uint8_t)(onward && s.ritRun[t] < 0xFF ? s.ritRun[t] + 1 : 1) : 0;
    if (s.ritRun[t] >= FORK_MYTH_RIT_DAYS) s.ritSeven |= 1u << t;
  }
  s.ritStreak = (onward && s.ritStreak < 0xFFFF) ? s.ritStreak + 1 : 1;
  if (s.ritStreak > s.ritBest) s.ritBest = s.ritStreak;
  s.ritDay = day;
  s.ritKey = forkCreatureKey(p);
  forkData.markDirty();
  p.forkTouchCare(FORK_RIT_JOY, FORK_RIT_BOND);
  forkBannerPush(FT(FS_RIT_DONE), FT(FS_RIT_GLOW));
  // The streak's weekly beats.
  char l1[32], l2[32];
  snprintf(l1, sizeof(l1), FT(FS_RIT_STREAK_FMT), (unsigned)s.ritStreak);
  const uint8_t beat = (uint8_t)(s.ritStreak % 7);
  if (beat == 3) {
    snprintf(l2, sizeof(l2), FT(FS_GOT_COINS), (unsigned long)forkAddCoins(FORK_RIT_GIFT_COINS_3));
    forkBannerPush(l1, l2);
  } else if (beat == 5) {
    if (s.medicine < 99) {
      s.medicine++;
      snprintf(l2, sizeof(l2), "+1 %s", FT(FS_MEDICINE));
    } else {
      snprintf(l2, sizeof(l2), FT(FS_GOT_COINS), (unsigned long)forkAddCoins(FORK_RIT_GIFT_COINS_3));
    }
    forkBannerPush(l1, l2);
  } else if (beat == 0) {
    const uint8_t charm = forkAccCharmFor(R.type);
    if (!forkAccOwned(charm)) {
      forkBannerPush(l1, forkAccName(charm));
      forkAccGive(charm);
    } else {
      snprintf(l2, sizeof(l2), FT(FS_GOT_COINS), (unsigned long)forkAddCoins(FORK_RIT_GIFT_COINS_7));
      forkBannerPush(l1, l2);
    }
  }
  forkData.markDirty();
  forkFlush();
  Serial.printf("fork: ritual done, streak %u\n", (unsigned)s.ritStreak);
}

uint8_t forkRitualPoll(Pet &p, bool onMain, uint32_t ms) {
  if (!forkRitualActive()) return FORK_RIT_GOING;
  float dt = (float)(ms - R.lastTick) / 1000.0f;
  if (dt < 0 || dt > 0.1f) dt = 0.1f;   // a stall is not a burst of progress
  R.lastTick = ms;
  if (!onMain || !forkTouchable(p)) {
    R.active = false;
    Serial.println("fork: ritual stopped");
    return FORK_RIT_STOPPED;
  }
  tick(ms, dt);
  if (R.prog >= 100) {
    R.active = false;
    pay(p);
    return FORK_RIT_DONE;
  }
  if ((int32_t)(ms - R.until) >= 0) {
    R.active = false;
    forkBannerPush(FT(FS_RIT_TIMEOUT), FT(FS_RIT_AGAIN));
    Serial.println("fork: ritual ran out of time");
    return FORK_RIT_FAILED;
  }
  return FORK_RIT_GOING;
}

// --- the glow and the streak -----------------------------------------------------

bool forkRitualGlowing(const Pet &p) {
  if (!forkFeatures() || p.isEgg() || p.ceremony != CER_NONE) return false;
  return forkRitualDoneToday(p) && forkData.st.ritKey && forkData.st.ritKey == forkCreatureKey(p);
}

// Counts awake minutes for the relief, like natures do; not saved (a restart
// costs at most two minutes' worth).
static uint32_t gGlowMinutes = 0;

void forkRitualGlowTick(Pet &p) {
  if (!forkRitualGlowing(p) || p.sleeping) return;
  if (++gGlowMinutes % FORK_RIT_GLOW_EVERY) return;
  uint8_t *needs[4] = { &p.fullness, &p.joy, &p.hygiene, &p.energy };
  for (uint8_t *v : needs)
    if (*v < 100) (*v)++;
}

uint16_t forkRitualStreak(const Pet &p) {
  const ForkState &s = forkData.st;
  const uint32_t day = dayOf(p);
  if (!s.ritDay || (s.ritDay != day && s.ritDay + 1 != day)) return 0;
  return s.ritStreak;
}

uint16_t forkRitualBest() { return forkData.st.ritBest; }

uint8_t forkRitualRun(const Pet &p, uint8_t type) {
  if (type >= TYPE_COUNT || !forkRitualStreak(p)) return 0;   // the streak broke, and every run with it
  return forkData.st.ritRun[type];
}

const char *forkRitualName(uint8_t type) {
  return type < TYPE_COUNT ? FT((FStrId)(FS_RIT_NAME_0 + type)) : "";
}
const char *forkRitualSay(uint8_t type) {
  return type < TYPE_COUNT ? FT((FStrId)(FS_RIT_SAY_0 + type)) : "";
}

void forkRitualTestReset() {
  R = ForkRit();
  gGlowMinutes = 0;
}
void forkRitualTestType(int16_t type) { gTestType = type; }
