// The type ritual (fork_ritual.h, section 19; android/FEATURES_PLAN.md, Phase
// 13). Each of the 18 rituals is FINISHED by a player that follows its rule
// and NOT finished by one that does nothing or breaks it, through the real
// fork_ritual.cpp; then what finishing pays (joy, bond, the glow, the streak
// and its gifts) and the record that keeps it; then the phone through the
// REAL sketch: the sparkle, real fingers, Back, a tap off the scene, and the
// charms page. Set RIT_DUMP=<dir> to write a PPM of each ritual mid-play.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "dex.h"
#include "types.h"
#include "fork.h"
#include "fork_ritual.h"
#include "fork_i18n.h"
#include "fork_acc_art.h"
#include "i18n.h"
#include "ckpt.h"
#include "sdmon.h"
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <vector>
#include <functional>

uint32_t g_seed = 0x2171;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }

void setup();
void loop();
void render();
extern Pet pet;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound, cardOpen;
extern uint8_t cardPage;
extern uint64_t feedMenuUntil;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
extern const char *const SCREEN_NAME[];
int uiSceneOy();
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
void emuFireInterrupt();
void rtcSetEpoch(uint32_t e);
uint32_t rtcEpoch();
void uiButtonAt(int i, int *cx, int *cy, int *half);
bool uiBackArrowOn();
void uiBackKey();
int uiPetX();
int uiTabBarTop();
bool uiRitualSparkleAt(int *x, int *y);
bool uiRitualSparkleOn();
void uiRitualClose(int *x, int *y);
void uiRitualToScreen(float dx, float dy, int *x, int *y);
uint8_t uiCharmAt(int x, int y);
void uiCharmCenter(uint8_t a, int *x, int *y);
uint8_t uiCardCharmsPage();
const char *statusMsg();

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void step(int n, uint32_t ms = 20) {
  for (int i = 0; i < n; i++) { emuAdvanceMs(ms); loop(); }
}
static void down(int x, int y) { g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); step(3); }
static void move(int x, int y) { g_touchX = x; g_touchY = y; emuFireInterrupt(); step(2); }
static void up() { g_touchDown = false; emuFireInterrupt(); step(3); }
static void tap(int x, int y) { down(x, y); up(); }
static void fakeBackup() {}
static const char *scr() { return SCREEN_NAME[uiCurrentScreen()]; }
static uint32_t localEpoch(int y, int m, int d, int hh) {
  return forkDayNumber((uint16_t)y, (uint8_t)m, (uint8_t)d) * 86400u + hh * 3600u;
}
static bool asciiFits(const char *t, size_t max) {
  if (!t || !*t || strlen(t) > max) return false;
  for (const char *p = t; *p; p++) if (*p < 32 || *p > 126) return false;
  return true;
}
static std::vector<uint16_t> frame() {
  render();
  const uint16_t *b = gfx->buffer();
  return std::vector<uint16_t>(b, b + 466 * H);
}
static void dump(const char *name) {
  const char *dir = getenv("RIT_DUMP");
  if (!dir) return;
  render();
  char path[512];
  snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
  FILE *f = fopen(path, "wb");
  if (!f) return;
  fprintf(f, "P6\n466 %d\n255\n", H);
  const uint16_t *b = gfx->buffer();
  for (int i = 0; i < 466 * H; i++) {
    const uint16_t p = b[i];
    const uint8_t rgb[3] = { (uint8_t)(((p >> 11) & 31) * 255 / 31), (uint8_t)(((p >> 5) & 63) * 255 / 63),
                             (uint8_t)((p & 31) * 255 / 31) };
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}
static void healthyPet() {
  while (pet.hasLearnOffer()) pet.declineLearn();
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 80;
  pet.poops = 0;
  pet.lastSeenEpoch = rtcEpoch();
}

// ---- the logic, driven straight (its own clock, made-up geometry) ----

static uint32_t gT = 1000000;
static const ForkRitGeom G = { -180, -480, 217, 70 };
static uint8_t res = FORK_RIT_GOING;
static void tick(int n = 1) {
  for (int i = 0; i < n && res == FORK_RIT_GOING; i++) {
    gT += 20;
    res = forkRitualPoll(pet, true, gT);
  }
}
static void fDown(float x, float y) { forkRitualDown((int16_t)lroundf(x), (int16_t)lroundf(y), gT); tick(); }
static void fMove(float x, float y) { forkRitualMove((int16_t)lroundf(x), (int16_t)lroundf(y), gT); tick(); }
static void fUp(float x, float y) { forkRitualUp((int16_t)lroundf(x), (int16_t)lroundf(y), gT); tick(); }
static void fTap(float x, float y) { fDown(x, y); fUp(x, y); }
static void fLine(float x0, float y0, float x1, float y1, int n) {
  for (int i = 1; i <= n; i++) fMove(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n);
}
static const ForkRit &R() { return forkRitual(); }
static bool begin(uint8_t type) {
  forkRitualTestReset();
  forkRitualTestType(type);
  forkData.st.ritDay = 0;
  healthyPet();
  res = FORK_RIT_GOING;
  return forkRitualBegin(pet, G, gT);
}
static bool timeLeft() { return res == FORK_RIT_GOING && forkRitualMsLeft(gT) > 0; }

// One player per ritual that does what it asks.
static void solve(uint8_t type) {
  switch (type) {
    case T_NORMAL:
      while (timeLeft()) {
        if (R().p[0].st != 0) { tick(); continue; }
        const float x = R().p[0].x, y = R().p[0].y;
        fDown(x, y); fLine(x, y, x + 20, y - 90, 3); fUp(x + 20, y - 90);
      }
      break;
    case T_FIRE:
      while (timeLeft()) {
        if (R().a < 62) { fDown(0, -40); fLine(0, -40, 0, -120, 3); fUp(0, -120); }
        else tick();
      }
      break;
    case T_WATER:
      while (timeLeft()) {
        bool hit = false;
        for (uint8_t i = 0; i < R().n && !hit; i++)
          if (R().p[i].st == 1) { fTap(R().p[i].x, R().p[i].y); hit = true; }
        if (!hit) tick();
      }
      break;
    case T_GRASS:
      fDown(0, G.head - 40);
      while (timeLeft()) tick();
      break;
    case T_ELECTRIC:
      fDown(-60, -90);
      for (int k = 0; timeLeft(); k++) fMove((k & 1) ? 60 : -60, -90);
      break;
    case T_ICE:
      while (timeLeft()) fTap(R().p[0].x, R().p[0].y);
      break;
    case T_FIGHTING:
      while (timeLeft()) {
        if (R().lit >= 0) fTap(R().p[R().lit].x, R().p[R().lit].y);
        else tick();
      }
      break;
    case T_POISON: {
      const float cx = R().p[0].x, cy = R().p[0].y;
      fDown(cx + 70, cy);
      for (int k = 1; timeLeft(); k++) fMove(cx + 70 * cosf(k * 0.2f), cy + 70 * sinf(k * 0.2f));
      break;
    }
    case T_GROUND:
      while (timeLeft()) {
        const float x = R().p[0].x, y = R().p[0].y;
        fDown(x, y); fLine(x, y, x, y + 120, 12); fUp(x, y + 120);
      }
      break;
    case T_FLYING:
      while (timeLeft()) { fDown(-100, -100); fLine(-100, -100, 40, -100, 3); fUp(40, -100); tick(8); }
      break;
    case T_PSYCHIC:
      while (timeLeft()) {
        if (R().phase == FORK_RIT_PH_INPUT) { const uint8_t k = R().seq[R().pos]; fTap(R().p[k].x, R().p[k].y); }
        else tick();
      }
      break;
    case T_BUG:
      while (timeLeft()) {
        fDown(R().p[0].x, R().p[0].y);
        for (uint8_t i = 1; i < 5 && timeLeft(); i++) fLine(R().p[i - 1].x, R().p[i - 1].y, R().p[i].x, R().p[i].y, 6);
        if (timeLeft()) fUp(R().fx, R().fy);
      }
      break;
    case T_ROCK:
      for (uint8_t i = 0; i < 3 && timeLeft(); i++) {
        const float x = R().p[i].x, y = R().p[i].y;
        fDown(x, y); fLine(x, y, R().p[3].x, R().p[3].y, 8); fUp(R().p[3].x, R().p[3].y);
      }
      break;
    case T_GHOST:
      for (uint8_t i = 0; i < R().n && timeLeft(); i++) {
        fDown(R().p[i].x, R().p[i].y);
        for (int k = 0; k < 40 && timeLeft() && !R().p[i].st; k++) tick();
        if (timeLeft()) fUp(R().fx, R().fy);
      }
      break;
    case T_DRAGON:
      while (timeLeft()) {
        fDown(0, -100);
        while (timeLeft() && forkRitualRoarLevel(gT) < 80) tick();
        if (timeLeft()) fUp(0, -100);
      }
      break;
    case T_DARK:
      while (timeLeft()) {
        if (R().phase == FORK_RIT_PH_INPUT) { const uint8_t b = (uint8_t)R().b; fTap(R().p[b].x, R().p[b].y); }
        else tick();
      }
      break;
    case T_STEEL:
      fDown(25, -90);
      for (int k = 1; timeLeft(); k++) fMove(25 * cosf(k * 0.4f), -90 + 25 * sinf(k * 0.4f));
      break;
    case T_FAIRY:
      fDown(-180, G.head - 100);
      for (int k = 1; timeLeft(); k++) fMove((k / 12) % 2 ? 180 - (k % 12) * 30 : -180 + (k % 12) * 30, G.head - 100);
      break;
  }
}

int main() {
  // ===================== the strings, all seven languages =====================
  {
    int problems = 0;
    for (uint8_t l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (uint8_t t = 0; t < TYPE_COUNT; t++) {
        if (!asciiFits(forkRitualName(t), 16) || !asciiFits(forkRitualSay(t), 24)) {
          printf("  lang %u type %u: '%s' / '%s'\n", l, t, forkRitualName(t), forkRitualSay(t)); problems++;
        }
      }
      char b[64];
      snprintf(b, sizeof(b), FT(FS_RIT_STREAK_FMT), 365u);
      problems += !asciiFits(b, 23);
      snprintf(b, sizeof(b), FT(FS_RIT_CARD_FMT), 365u, 365u);
      problems += !asciiFits(b, 24);
      problems += !asciiFits(FT(FS_RIT_DONE), 23) + !asciiFits(FT(FS_RIT_GLOW), 23) + !asciiFits(FT(FS_RIT_TIMEOUT), 23) +
                  !asciiFits(FT(FS_RIT_AGAIN), 23) + !asciiFits(FT(FS_RIT_DONE_TODAY), 24) + !asciiFits(FT(FS_RIT_TODO), 24) +
                  !asciiFits(FT(FS_CHARMS), 16);
    }
    setLang(LANG_EN);
    CHECK(problems == 0, "every ritual name, line and banner is there, ASCII and fits, in all seven languages");
    CHECK(!strcmp(forkRitualName(T_FIRE), "STOKE THE FLAME") && !strcmp(forkRitualName(T_GRASS), "WATER IT") &&
          !strcmp(forkRitualName(T_FAIRY), "STARDUST") && !*forkRitualName(TYPE_COUNT),
          "the names sit in PkType order, and past the end is empty");
  }

  // ===================== the charms: one per type =====================
  CHECK(FORK_ACC_CHARM_END == FORK_ACC_CHARM_FIRST + TYPE_COUNT && FORK_ACC_CHARM_FIRST == FORK_ACC_SANTA + 1,
        "18 charms, appended after the SANTA HAT so no accessory's bit moves");
  {
    bool ok = true;
    for (uint8_t t = 0; t < TYPE_COUNT; t++) ok &= forkAccCharmFor(t) == FORK_ACC_CHARM_FIRST + t;
    CHECK(ok && forkAccCharmFor(T_NONE) == FORK_ACC_NONE && forkAccCharmFor(TYPE_COUNT) == FORK_ACC_NONE,
          "a type's charm is its own, and nothing for no type");
    CHECK(!strcmp(forkAccName(FORK_ACC_CHARM_FIRE), "FIRE CHARM") && !strcmp(forkAccName(FORK_ACC_CHARM_FIGHTING), "FIGHTING CHARM"),
          "named after the type: '%s'", forkAccName(FORK_ACC_CHARM_FIRE));
    const char *a = forkAccName(FORK_ACC_CHARM_ICE), *b = forkAccName(FORK_ACC_CHARM_ROCK);
    CHECK(strcmp(a, b) != 0, "two names asked for at once are both still whole ('%s', '%s')", a, b);
    int problems = 0;
    for (uint8_t l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (uint8_t a2 = FORK_ACC_CHARM_FIRST; a2 < FORK_ACC_CHARM_END; a2++)
        if (!asciiFits(forkAccName(a2), 16) || !asciiFits(forkAccHint(a2), 24)) { printf("  lang %u charm %u: '%s'\n", l, a2, forkAccName(a2)); problems++; }
    }
    setLang(LANG_EN);
    CHECK(problems == 0, "every charm's name and hint fits, in all seven languages");
  }

  // ===================== the record =====================
  {
    ForkState s;
    s.ritDay = 20400; s.ritStreak = 9; s.ritBest = 12; s.ritKey = 0xABCDEF;
    s.accOwnedHi = 1u << (FORK_ACC_CHARM_DRAGON - 17);
    s.accWorn = FORK_ACC_CHARM_DRAGON; s.accKey = 77;
    uint8_t buf[FORK_BLOB_CAP];
    uint16_t n = Fork::encode(s, buf, sizeof(buf), 5);
    ForkState back;
    CHECK(n && Fork::decode(buf, n, back) && back.ritDay == 20400 && back.ritStreak == 9 && back.ritBest == 12 &&
          back.ritKey == 0xABCDEF, "the ritual's day, streak, best and glow key survive the record");
    CHECK(forkAccBit(back, FORK_ACC_CHARM_DRAGON) && back.accWorn == FORK_ACC_CHARM_DRAGON && back.accKey == 77,
          "a charm past the first sixteen is owned and can be worn after a reload");
    CHECK(!forkAccBit(back, FORK_ACC_BOW) && !forkAccBit(back, FORK_ACC_CHARM_FIRE), "and only that one");
    // A record written before the ritual existed: everything at its default.
    n = (uint16_t)ckptSeal(buf, CKPT_HDR + FORK_OFF_RIT_DAY, FORK_MAGIC, FORK_VERSION, 5);
    CHECK(Fork::decode(buf, n, back) && back.ritDay == 0 && back.ritStreak == 0 && back.ritKey == 0 && back.accOwnedHi == 0,
          "an older record reads as never done, no streak, no charms");
    // A later build's accessory bits are not this build's to wear.
    s.accOwnedHi = 0xFFFFFFFFu;
    n = Fork::encode(s, buf, sizeof(buf), 6);
    CHECK(Fork::decode(buf, n, back) && back.accOwnedHi == (1u << (FORK_ACC_COUNT - 17)) - 1,
          "bits past this build's last accessory are dropped (0x%08x)", (unsigned)back.accOwnedHi);
    s.ritStreak = 30; s.ritBest = 4;
    n = Fork::encode(s, buf, sizeof(buf), 7);
    CHECK(Fork::decode(buf, n, back) && back.ritBest == 30, "a best below the streak is lifted to it");
  }

  // ===================== switch off: none of it =====================
  rtcSetEpoch(localEpoch(2026, 11, 26, 10));
  pet.dbgHatchAs(6, false);   // CHARIZARD, fire/flying
  healthyPet();
  CHECK(forkRitualType(pet) == 0xFF && !forkRitualAvailable(pet) && !forkRitualBegin(pet, G, gT) && !forkRitualActive(),
        "switch off: no ritual is wanted, offered or started");
  CHECK(!forkRitualGlowing(pet), "and nothing glows");

  // ===================== the phone, set up =====================
  forkSetFeatures(true);
  gHostSaveBackup = fakeBackup;
  gHostSaveRestore = fakeBackup;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  setup();
  emuSetClockPaused(true);
  step(3);
  if (pet.awaitingStarter()) pet.chooseStarter(0);
  pet.dbgHatchAs(6, false);
  healthyPet();
  step(3);
  CHECK(!strcmp(scr(), "main"), "on the pet screen (%s)", scr());

  // ===================== which ritual =====================
  {
    const uint32_t day = pet.lastSeenEpoch / 86400;
    const uint8_t t = forkRitualType(pet);
    CHECK(t == ((day & 1) ? T_FLYING : T_FIRE), "CHARIZARD on day %u wants %s", (unsigned)day, typeName(t));
    pet.lastSeenEpoch += 86400;
    const uint8_t t2 = forkRitualType(pet);
    pet.lastSeenEpoch -= 86400;
    CHECK(t2 != t && (t2 == T_FIRE || t2 == T_FLYING), "and the next day the other of its two (%s)", typeName(t2));
    pet.dbgHatchAs(4, false);   // CHARMANDER, fire only
    healthyPet();
    bool fire = true;
    for (int d = 0; d < 4; d++) { fire &= forkRitualType(pet) == T_FIRE; pet.lastSeenEpoch += 86400; }
    healthyPet();
    CHECK(fire, "a single-typed creature wants its one type every day");
  }

  // ===================== every ritual can be finished, and idling cannot =====================
  {
    int solved = 0, idled = 0;
    for (uint8_t t = 0; t < TYPE_COUNT; t++) {
      if (!begin(t)) { printf("  %s would not begin\n", typeName(t)); continue; }
      solve(t);
      const bool ok = res == FORK_RIT_DONE;
      const uint32_t took = gT - R().start;
      if (!ok) printf("  %s: not finished (res %u, prog %.0f)\n", typeName(t), res, R().prog);
      else printf("       %-8s done in %.1f s\n", typeName(t), took / 1000.0f);
      solved += ok;
      // nobody touches it
      begin(t);
      while (res == FORK_RIT_GOING) tick();
      if (res == FORK_RIT_FAILED && forkData.st.ritDay == 0) idled++;
      else printf("  %s: idle ended %u with ritDay %u\n", typeName(t), res, (unsigned)forkData.st.ritDay);
    }
    CHECK(solved == TYPE_COUNT, "all 18 rituals are finished by a player doing what each asks (%d)", solved);
    CHECK(idled == TYPE_COUNT, "and none by a player who does nothing: each runs out of time and pays nothing (%d)", idled);
  }

  // ===================== the ghost finger (fork_hint.h) =====================
  // Playtesters could not tell what each ritual wanted. After a moment idle a
  // hand performs the gesture on the real props. The test FOLLOWS the hand:
  // the hint is pure, so one loop of it is read ahead without moving the clock,
  // then replayed as a real finger. A hand that shows a gesture which does not
  // work fails here, ritual by ritual -- not just "a hand appears".
  {
    int shown = 0, worked = 0, early = 0, whileDown = 0;
    for (uint8_t t = 0; t < TYPE_COUNT; t++) {
      if (t == T_PSYCHIC || t == T_DARK) continue;   // below: never answered
      if (!begin(t)) continue;
      ForkHint h;
      early += forkRitualHint(gT + FORK_HINT_IDLE_MS - 40, &h);
      bool any = false;
      for (int loops = 0; loops < 8 && res == FORK_RIT_GOING && R().prog <= 0 && R().count == 0; loops++) {
        tick((FORK_HINT_IDLE_MS + 60) / 20);   // idle until the hand is due
        // read one loop of it ahead
        struct { float x, y; bool on, press; } path[150];
        for (int k = 0; k < 150; k++) {
          ForkHint q;
          forkRitualHint(gT + k * 20, &q);
          path[k] = { q.x, q.y, q.on, q.press };
          any |= q.on && q.press;
        }
        // and do it
        bool fingerDown = false;
        float lx = 0, ly = 0;
        for (int k = 0; k < 150 && res == FORK_RIT_GOING; k++) {
          if (path[k].press && !fingerDown) {
            fDown(path[k].x, path[k].y); fingerDown = true;
            whileDown += forkRitualHint(gT + 5000, &h);
          } else if (path[k].press) fMove(path[k].x, path[k].y);
          else {
            if (fingerDown) { fUp(lx, ly); fingerDown = false; }
            else tick();
          }
          lx = path[k].x; ly = path[k].y;
        }
        if (fingerDown) fUp(lx, ly);
      }
      shown += any;
      const bool ok = R().prog > 0 || R().count > 0 || res == FORK_RIT_DONE;
      worked += ok;
      if (!ok) printf("  %s: following the hand did nothing (prog %.0f, hand %s)\n", typeName(t), R().prog, any ? "shown" : "never shown");
    }
    CHECK(early == 0, "no hand before %u ms idle, in any ritual", FORK_HINT_IDLE_MS);
    CHECK(shown == TYPE_COUNT - 2, "every ritual but the two memory games shows a hand that touches (%d)", shown);
    CHECK(worked == TYPE_COUNT - 2, "and doing what the hand does makes progress in every one of them (%d)", worked);
    CHECK(whileDown == 0, "the hand is gone while a finger is down");

    // The memory games are never answered: the hand points, never presses,
    // and is off while the order or the shuffle is being shown.
    int pressed = 0, duringShow = 0, pointed = 0;
    for (uint8_t t : { (uint8_t)T_PSYCHIC, (uint8_t)T_DARK }) {
      begin(t);
      for (int i = 0; i < 1500 && res == FORK_RIT_GOING; i++) {
        tick();
        ForkHint q;
        const bool on = forkRitualHint(gT, &q);
        pressed += on && q.press;
        duringShow += on && R().phase != FORK_RIT_PH_INPUT;
        pointed += on;
      }
    }
    CHECK(pointed > 0, "PSYCHIC and DARK do point, while it is their turn (%d frames)", pointed);
    CHECK(pressed == 0 && duringShow == 0, "but never press, nor show while the answer is shown (%d, %d)", pressed, duringShow);
  }

  // ===================== the rules, broken on purpose =====================
  {
    // FIRE: stoked too hard it flares, and loses progress
    begin(T_FIRE);
    for (int k = 0; k < 3; k++) { fDown(0, -40); fLine(0, -40, 0, -120, 3); fUp(0, -120); }
    tick(50);   // a second in the band
    const float before = R().prog;
    bool flared = false;
    for (int k = 0; k < 6 && !flared; k++) {
      fDown(0, -40); fLine(0, -40, 0, -120, 3);
      forkRitualUp(0, -120, gT);   // no tick yet: catch the flare on the poll after it
      tick();
      flared = R().ev == FORK_RIT_EV_BAD;
    }
    CHECK(before > 10 && flared && R().a < 60 && R().prog < before,
          "FIRE: stoked past 100 it flares (heat %.0f, progress %.0f -> %.0f)", R().a, before, R().prog);
    // FIRE: a slow drag up is not a flick
    begin(T_FIRE);
    const float a0 = R().a;
    fDown(0, -40);
    for (int k = 0; k < 50; k++) tick();
    fLine(0, -40, 0, -120, 3); fUp(0, -120);
    CHECK(R().a < a0, "FIRE: a one-second press dragged up stokes nothing");

    // PSYCHIC: a wrong orb replays the order, with no progress
    begin(T_PSYCHIC);
    while (R().phase != FORK_RIT_PH_INPUT && timeLeft()) tick();
    const uint8_t wrong = (uint8_t)((R().seq[0] + 1) % 4);
    fTap(R().p[wrong].x, R().p[wrong].y);
    CHECK(R().ev == FORK_RIT_EV_BAD && R().pos == 0 && R().round == 0 && R().prog == 0 && R().phase == FORK_RIT_PH_SHOW,
          "PSYCHIC: a wrong orb shows the order again and gives nothing");

    // DARK: the wrong shadow
    begin(T_DARK);
    while (R().phase != FORK_RIT_PH_INPUT && timeLeft()) tick();
    const uint8_t miss = (uint8_t)(((uint8_t)R().b + 1) % 3);
    fTap(R().p[miss].x, R().p[miss].y);
    CHECK(R().ev == FORK_RIT_EV_BAD && R().round == 0 && R().prog == 0, "DARK: the wrong shadow gives nothing");
    // ...and the shadows really moved: the one it is under is not always where it started
    int moved = 0;
    for (int k = 0; k < 6; k++) {
      begin(T_DARK);
      const uint8_t start = R().p[(uint8_t)R().b].st;
      while (R().phase != FORK_RIT_PH_INPUT && timeLeft()) tick();
      moved += R().p[(uint8_t)R().b].st != start;
    }
    CHECK(moved > 0, "DARK: the shuffle moves it (%d of 6 rounds ended in another slot)", moved);

    // BUG: let go before the fifth and it starts again from one
    begin(T_BUG);
    fDown(R().p[0].x, R().p[0].y);
    fLine(R().p[0].x, R().p[0].y, R().p[1].x, R().p[1].y, 6);
    fLine(R().p[1].x, R().p[1].y, R().p[2].x, R().p[2].y, 6);
    const uint8_t mid = R().count;
    fUp(R().fx, R().fy);
    CHECK(mid == 3 && R().count == 0 && R().prog == 0 && R().ev == FORK_RIT_EV_BAD, "BUG: three joined, then let go: back to none");
    // ...and they must be in order: 1 then 3 joins nothing
    fDown(R().p[0].x, R().p[0].y);
    fLine(R().p[0].x, R().p[0].y, R().p[2].x, R().p[2].y, 6);
    CHECK(R().count <= 2, "BUG: skipping straight to 3 does not count it (%u)", R().count);
    fUp(R().fx, R().fy);

    // ROCK: dropped away from the pile it goes home
    begin(T_ROCK);
    const float hx = R().p[0].x;
    fDown(hx, R().p[0].y); fLine(hx, R().p[0].y, 0, -300, 6); fUp(0, -300);
    CHECK(R().p[0].st == 0 && R().p[0].x == hx && R().count == 0, "ROCK: a stone dropped in the sky goes back where it was");

    // DRAGON: let go too soon
    begin(T_DRAGON);
    fDown(0, -100); tick(10); fUp(0, -100);
    CHECK(R().ev == FORK_RIT_EV_BAD && R().count == 0, "DRAGON: let go at %.0f, under the band: a puff, no roar", R().a);

    // STEEL: rubbing back and forth is not polishing in circles
    begin(T_STEEL);
    fDown(-50, -90);
    for (int k = 0; k < 150; k++) fMove((k & 1) ? 50 : -50, -90 + (k % 3));
    CHECK(R().prog < 10, "STEEL: three seconds of rubbing back and forth polishes almost nothing (%.1f)", R().prog);

    // ELECTRIC: a slow rub does not charge
    begin(T_ELECTRIC);
    fDown(-60, -90);
    for (int k = 0; k < 120; k++) fMove(-60 + k, -90);
    CHECK(R().a < 5, "ELECTRIC: a slow drag charges nothing (%.1f)", R().a);

    // GRASS: held beside it, not over it
    begin(T_GRASS);
    fDown(200, -20);
    tick(150);
    CHECK(R().prog == 0, "GRASS: the can held beside it, not over its head, waters nothing");
    fUp(200, -20);

    // GHOST: a quick sweep over a wisp does not find it
    begin(T_GHOST);
    fDown(R().p[0].x, R().p[0].y); tick(5); fUp(R().p[0].x, R().p[0].y);
    CHECK(R().count == 0, "GHOST: a wisp needs the light held on it, not a pass");

    // FIGHTING: hitting the dark pad is a miss
    begin(T_FIGHTING);
    while (R().lit < 0 && timeLeft()) tick();
    const uint8_t dark = (uint8_t)(1 - R().lit);
    fTap(R().p[dark].x, R().p[dark].y);
    CHECK(R().ev == FORK_RIT_EV_BAD && R().count == 0, "FIGHTING: the unlit pad is a miss");

    // POISON: back and forth across the cauldron is not stirring
    begin(T_POISON);
    const float cx = R().p[0].x, cy = R().p[0].y;
    fDown(cx - 70, cy);
    for (int k = 0; k < 60; k++) fLine((k & 1) ? cx + 70 : cx - 70, cy, (k & 1) ? cx - 70 : cx + 70, cy, 2);
    CHECK(R().prog < 20, "POISON: wiping across the pot stirs almost nothing (%.1f)", R().prog);

    // FAIRY: painting below its head does not count
    begin(T_FAIRY);
    fDown(-180, -20);
    for (int k = 0; k < 60; k++) fMove((k & 1) ? 180 : -180, -20);
    CHECK(R().prog == 0, "FAIRY: the sky is above its head; the ground is not painted");

    // GROUND: dragging up is not digging
    begin(T_GROUND);
    fDown(R().p[0].x, R().p[0].y + 100); fLine(R().p[0].x, R().p[0].y + 100, R().p[0].x, R().p[0].y - 100, 10);
    CHECK(R().prog == 0, "GROUND: a drag that starts off the mound digs nothing");

    // NORMAL: a little nudge is not a throw
    begin(T_NORMAL);
    fDown(R().p[0].x, R().p[0].y); fLine(R().p[0].x, R().p[0].y, R().p[0].x + 20, R().p[0].y, 2); fUp(R().p[0].x, R().p[0].y);
    CHECK(R().p[0].st == 0 && R().p[0].x == R().p[0].bx, "NORMAL: a 20 px nudge puts the ball back, no throw");

    // FLYING: an upward flick does not spin it
    begin(T_FLYING);
    fDown(0, -50); fLine(0, -50, 0, -200, 3); fUp(0, -200);
    CHECK(R().a == 0, "FLYING: a flick up is not a gust");

    // ICE: taps away from the pile do nothing
    begin(T_ICE);
    for (int k = 0; k < 20; k++) fTap(-150, -300);
    CHECK(R().count == 0, "ICE: tapping the sky builds no snowman");

    // WATER: a tap where no bubble is
    begin(T_WATER);
    tick(60);
    fTap(0, 0);
    CHECK(R().count == 0 || R().ev == FORK_RIT_EV_GOOD, "WATER: only a bubble pops");
    forkRitualCancel();
  }

  // ===================== what it pays =====================
  {
    // a new day, so the bond's daily allowance is whole
    rtcSetEpoch(rtcEpoch() + 86400);
    pet.dbgHatchAs(4, false);   // CHARMANDER
    healthyPet();
    pet.joy = 50;
    const uint8_t bond0 = pet.bond;
    forkData.st.ritStreak = 0;
    forkData.st.ritBest = 0;
    begin(T_ICE);
    pet.joy = 50;   // begin() put it at 80
    CHECK(forkRitualActive() && !forkRitualAvailable(pet), "while it runs, it is not offered again");
    solve(T_ICE);
    const uint32_t day = pet.lastSeenEpoch / 86400;
    CHECK(res == FORK_RIT_DONE, "done");
    // the bond is AT LEAST the ritual's: as the day's first care it also counts
    // as upstream's daily care (registerCare()), which has a bond of its own
    CHECK(pet.joy == 50 + FORK_RIT_JOY && pet.bond >= bond0 + FORK_RIT_BOND, "joy +%u and bond +%u or more (joy %u, bond %u -> %u)",
          FORK_RIT_JOY, FORK_RIT_BOND, pet.joy, bond0, pet.bond);
    CHECK(forkData.st.ritDay == day && forkData.st.ritStreak == 1 && forkData.st.ritBest == 1 && forkRitualStreak(pet) == 1,
          "today is marked, and the streak starts at 1");
    CHECK(forkRitualDoneToday(pet) && !forkRitualAvailable(pet) && !forkRitualBegin(pet, G, gT),
          "once a day: not offered and not startable again today");
    CHECK(forkRitualGlowing(pet) && forkData.st.ritKey == forkCreatureKey(pet), "the creature that did it glows, stamped by its key");
    forkData.begin();
    CHECK(forkData.st.ritDay == day && forkData.st.ritStreak == 1 && forkRitualGlowing(pet), "all of it survives a reload");
    // a different creature does not glow, and cannot do another today
    pet.dbgHatchAs(7, false);   // SQUIRTLE
    healthyPet();
    CHECK(!forkRitualGlowing(pet) && !forkRitualAvailable(pet), "another creature does not glow, and today's is spent for the player");
  }

  // ===================== the glow, through the real tick =====================
  {
    // Thirty awake minutes, glowing and not, from the same needs. Sickness is
    // off so that what is measured is only the drain.
    forkTestSetSickness(false);
    auto drainOver = [](bool glow) {
      healthyPet();
      pet.fullness = pet.joy = pet.energy = pet.hygiene = 90;
      pet.weight = 0;
      if (!glow) forkData.st.ritKey = 1;   // somebody else's
      else forkData.st.ritKey = forkCreatureKey(pet);
      step(30 * 60, 1000);
      return (int)pet.fullness + pet.joy + pet.energy + pet.hygiene;
    };
    const int with = drainOver(true), without = drainOver(false);
    CHECK(with > without + 20, "glowing, thirty minutes cost less (%d left vs %d)", with, without);
    forkData.st.ritKey = forkCreatureKey(pet);
    forkTestSetSickness(true);
  }

  // ===================== the streak and its gifts =====================
  {
    pet.dbgHatchAs(4, false);
    healthyPet();
    const uint32_t today = pet.lastSeenEpoch / 86400;
    auto doneWith = [&](uint16_t prevStreak, uint32_t prevDay) {
      forkRitualTestReset();
      forkRitualTestType(T_ICE);
      forkData.st.ritStreak = prevStreak;
      forkData.st.ritDay = prevDay;
      res = FORK_RIT_GOING;
      if (!forkRitualBegin(pet, G, gT)) return false;
      solve(T_ICE);
      return res == FORK_RIT_DONE;
    };
    CHECK(doneWith(4, today - 1) && forkData.st.ritStreak == 5, "yesterday's streak of 4 becomes 5");
    CHECK(doneWith(4, today - 2) && forkData.st.ritStreak == 1, "a missed day starts it again at 1");
    CHECK(forkRitualStreak(pet) == 1, "and the card reads it");
    forkData.st.ritDay = today - 2;
    CHECK(forkRitualStreak(pet) == 0, "a streak whose last day was the day before yesterday reads 0");
    const uint32_t coins0 = forkData.st.coins;
    CHECK(doneWith(2, today - 1) && forkData.st.coins == coins0 + FORK_RIT_GIFT_COINS_3,
          "day 3: +%u coins (%lu -> %lu)", FORK_RIT_GIFT_COINS_3, (unsigned long)coins0, (unsigned long)forkData.st.coins);
    const uint8_t med0 = forkData.st.medicine;
    CHECK(doneWith(4, today - 1) && forkData.st.medicine == med0 + 1, "day 5: a medicine (%u -> %u)", med0, forkData.st.medicine);
    forkData.st.accOwnedHi = 0;
    CHECK(!forkAccOwned(FORK_ACC_CHARM_ICE), "no ICE CHARM yet");
    CHECK(doneWith(6, today - 1) && forkAccOwned(FORK_ACC_CHARM_ICE) && !forkAccOwned(FORK_ACC_CHARM_FIRE),
          "day 7: the charm of the type that day's ritual was for, ICE, and no other");
    const uint32_t coins1 = forkData.st.coins;
    CHECK(doneWith(13, today - 1) && forkData.st.coins == coins1 + FORK_RIT_GIFT_COINS_7,
          "day 14, the charm already owned: +%u coins instead", FORK_RIT_GIFT_COINS_7);
    const uint32_t coins2 = forkData.st.coins;
    const uint8_t med2 = forkData.st.medicine;
    CHECK(doneWith(0, 0) && forkData.st.coins == coins2 && forkData.st.medicine == med2,
          "day 1 gives the ritual's own reward and no gift");
    CHECK(forkAccWear(pet, FORK_ACC_CHARM_ICE) && forkAccWorn(pet) == FORK_ACC_CHARM_ICE, "an owned charm can be worn");
    forkAccWear(pet, FORK_ACC_NONE);
  }
  forkRitualTestType(-1);

  // ===================== the phone: the sparkle and real fingers =====================
  {
    pet.dbgHatchAs(4, false);   // CHARMANDER: FIRE every day
    healthyPet();
    forkData.st.ritDay = 0;
    { const char *a, *b; for (int k = 0; k < 2000 && forkBanner(&a, &b); k++) step(10); }   // earlier banners gone
    step(5);
    int sx, sy;
    CHECK(uiRitualSparkleAt(&sx, &sy), "the sparkle is up while today's ritual waits");
    CHECK(sx >= 50 && sx <= 416 && sy > uiSceneOy() && sy < uiTabBarTop(), "on the scene, inside the screen (%d, %d)", sx, sy);
    {
      // what it adds to the frame
      const std::vector<uint16_t> with = frame();
      forkData.st.ritDay = pet.lastSeenEpoch / 86400;
      const std::vector<uint16_t> without = frame();
      forkData.st.ritDay = 0;
      int d = 0;
      for (int y = sy - 30; y < sy + 30; y++) for (int x = sx - 30; x < sx + 30; x++) d += with[y * 466 + x] != without[y * 466 + x];
      CHECK(d > 300, "it is drawn where it is tapped (%d px)", d);
    }
    dump("sparkle");
    // pet.sleeping: no sparkle
    pet.sleeping = true;
    CHECK(!uiRitualSparkleOn(), "asleep, no sparkle");
    pet.sleeping = false;
    // the board: none
    forkSetFeatures(false);
    CHECK(!uiRitualSparkleOn(), "switch off: no sparkle");
    forkSetFeatures(true);
    step(2);

    tap(sx, sy);
    CHECK(forkRitualActive() && R().type == T_FIRE && !strcmp(scr(), "main"), "a tap on it starts today's ritual, FIRE, on the pet screen");
    CHECK(uiPetX() == 233, "the creature steps to the middle, so both sides have room (x %d)", uiPetX());
    CHECK(!strcmp(statusMsg(), forkRitualSay(T_FIRE)), "the header says what to do: '%s'", statusMsg());
    CHECK(!uiBackArrowOn() && !uiRitualSparkleOn(), "no back arrow (the pet screen's corner is taken), and the sparkle is gone while it runs");
    // wide horizontal drags: never a tile swipe while a ritual runs
    for (int k = 0; k < 3; k++) {
      down(60, 500);
      for (int i = 1; i <= 8; i++) move(60 + i * 45, 500);
      up();
    }
    CHECK(!strcmp(scr(), "main") && forkRitualActive(), "360 px swipes across the scene stay with the ritual (%s)", scr());
    // flicks up stoke it, through real fingers
    const float h0 = R().a;
    int fx, fy;
    uiRitualToScreen(0, -40, &fx, &fy);
    down(fx, fy); move(fx, fy - 40); move(fx, fy - 80); up();
    CHECK(R().a > h0 + 10, "a real flick up stokes the fire (%.0f -> %.0f)", h0, R().a);
    dump("fire");
    // System Back stops it, paying nothing
    uiBackKey();
    step(2);
    CHECK(!forkRitualActive() && !forkRitualDoneToday(pet) && !strcmp(scr(), "main"), "Back stops it, nothing paid, still home");
    CHECK(uiRitualSparkleOn(), "and the sparkle is back");
    // a tap on the lower panel stops it, and does nothing else
    uiRitualSparkleAt(&sx, &sy);
    tap(sx, sy);
    CHECK(forkRitualActive(), "started again");
    int bx, by;
    uiButtonAt(0, &bx, &by, nullptr);   // FOOD
    tap(bx, by);
    CHECK(!forkRitualActive() && feedMenuUntil == 0, "a tap on the care buttons stops it, and opens no food menu");
    step(2);
    // the HUD's close button stops it
    uiRitualSparkleAt(&sx, &sy);
    tap(sx, sy);
    int cx, cy;
    uiRitualClose(&cx, &cy);
    CHECK(cx + 16 < 466, "the close button is on the screen (%d, %d)", cx, cy);
    tap(cx, cy);
    CHECK(!forkRitualActive() && !strcmp(scr(), "main") && !forkRitualDoneToday(pet), "its close button stops it, paying nothing");

    // One played to the end with real fingers: ICE, the snow pile.
    forkRitualTestType(T_ICE);
    step(2);
    uiRitualSparkleAt(&sx, &sy);
    tap(sx, sy);
    CHECK(forkRitualActive() && R().type == T_ICE, "ICE begun");
    int px, py;
    uiRitualToScreen(R().p[0].x, R().p[0].y, &px, &py);
    for (int k = 0; k < 6; k++) tap(px, py);
    dump("ice");
    for (int k = 0; k < 8 && forkRitualActive(); k++) tap(px, py);
    step(3);
    CHECK(!forkRitualActive() && forkRitualDoneToday(pet) && forkRitualGlowing(pet), "twelve real pats on the pile finish it; it glows");
    CHECK(!uiRitualSparkleOn(), "and the sparkle is gone for the day");
    const char *l1, *l2;
    CHECK(forkBanner(&l1, &l2) && !strcmp(l1, FT(FS_RIT_DONE)), "a banner says so (%s)", l1);
    step(200);
    dump("glow");
    forkRitualTestType(-1);
  }

  // ===================== every ritual draws =====================
  {
    pet.dbgHatchAs(6, false);
    healthyPet();
    int quiet = 0;
    for (uint8_t t = 0; t < TYPE_COUNT; t++) {
      forkData.st.ritDay = 0;
      forkRitualTestType(t);
      int sx, sy;
      step(2);
      if (!uiRitualSparkleAt(&sx, &sy)) { quiet++; continue; }
      const std::vector<uint16_t> before = frame();
      tap(sx, sy);
      step(40);
      if (t == T_GHOST) { int gx, gy; uiRitualToScreen(R().p[0].x, R().p[0].y, &gx, &gy); down(gx, gy); step(5); }
      const std::vector<uint16_t> during = frame();
      char name[32];
      snprintf(name, sizeof(name), "rit_%02u_%s", t, typeName(t));
      dump(name);
      if (t == T_GHOST) up();
      int d = 0;
      for (int i = 0; i < 466 * H; i++) d += before[i] != during[i];
      if (d < 2000) { printf("  %s changed only %d px\n", typeName(t), d); quiet++; }
      uiBackKey();
      step(2);
    }
    CHECK(quiet == 0, "each of the 18 draws its own scene over the pet screen");
    forkRitualTestType(-1);
  }

  // ===================== the charms page =====================
  {
    forkData.st.accOwnedHi = 0;
    forkAccBitSet(forkData.st, FORK_ACC_CHARM_FIRE);
    pet.dbgHatchAs(4, false);
    healthyPet();
    cardOpen = true;
    cardPage = uiCardCharmsPage();
    step(3);
    CHECK(!strcmp(scr(), "card"), "the card is open on the charms page (%s)", scr());
    // ask the page where a tile is, never restate it; the page is the third
    // of the fork's, stacked on the phone, so find its offset from a tap
    int cx, cy;
    uiCharmCenter(FORK_ACC_CHARM_FIRE, &cx, &cy);
    CHECK(uiCharmAt(cx, cy) == FORK_ACC_CHARM_FIRE, "the FIRE tile answers at its own centre");
    int fdx, fdy;
    uiCharmCenter(FORK_ACC_CHARM_FAIRY, &fdx, &fdy);
    CHECK(uiCharmAt(fdx, fdy) == FORK_ACC_CHARM_FAIRY && fdx < 466 && fdy < 330, "the last, FAIRY, fits above the streak line");
    dump("charms");
    cardOpen = false;
    step(2);
  }

  printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
  return fails ? 1 : 0;
}
