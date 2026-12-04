// ANDROID FORK: the fork's own timers across millis() wrapping (49.7 days).
//
// Upstream's wrap_test covers Pet's deadlines and the deadline.h helpers. The
// fork set its own deadlines as `millis() + N` and read them as
// `millis() > until`. That is wrong both ways at the wrap. Set 1 s before it,
// the 32-bit sum wraps to a small number and the deadline ends at once. Stored
// as 64-bit but compared against the 32-bit clock, it never ends at all. For
// the farewell offer that is not cosmetic, because a dialog that times out is
// a DECLINED farewell (farewelldlg_test).
//
// Driven through the real sketch: onTap()/render() for the dialog, and the
// fork's touch care for the heart, each set just before the counter wraps.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "fork.h"
#include "deadline.h"
#include <cstdio>

uint32_t g_seed = 4977;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void FakeESP::restart() { exit(0); }

void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
void setup();
void render();
void onTap(int16_t x, int16_t y);
int uiSceneOy();
extern Pet pet;
extern uint8_t choiceKind;

static int failures = 0;
static void check(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) failures++;
}

// Parks the clock `ms` before the 32-bit counter wraps, reading it on the way
// as the render loop would, so millis64() sees the wrap.
static void parkBeforeWrap(uint32_t ms) {
  emuAdvanceMs(UINT32_MAX - ms - millis() + 1);
  (void)millis64();
}

int main() {
  gRegionArt = 0xFFFF;
  forkSetFeatures(true);
  setup();
  emuSetClockPaused(true);
  render();
  if (pet.awaitingStarter()) pet.dbgHatchAs(4, false);

  // --- the farewell offer, opened 1 s before the wrap
  pet.dbgHatchAs(6, false);   // CHARIZARD: final form
  pet.ageMinutes = FAREWELL_AGE_MIN + 60;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 100;
  while (pet.hasLearnOffer()) pet.declineLearn();
  render();
  check(pet.wantFarewellButton(), "the farewell is offered");
  parkBeforeWrap(1000);
  check(millis() == UINT32_MAX - 999, "clock parked 1 s before the wrap");
  onTap(233, 205 + uiSceneOy());   // the gold button (farewelldlg_test)
  check(choiceKind == 2, "its dialog opens 1 s before the wrap");
  emuAdvanceMs(3000);
  render();
  check(millis() < 3000, "the 32-bit counter has wrapped");
  check(choiceKind == 2 && !pet.farewellDeclined,
        "2 s after the wrap the dialog is still open and nothing is declined");
  emuAdvanceMs(10000);
  render();
  check(choiceKind == 0 && pet.farewellDeclined,
        "and it still times out (and declines) 12 s after it opened");

  // --- a fork touch's heart, 200 ms before the wrap
  pet.dbgHatchAs(4, false);
  pet.joy = 50;
  parkBeforeWrap(200);
  pet.forkTouchCare(5, 0);
  check(pet.showHeart(), "a touch shows the heart, 200 ms before the wrap");
  emuAdvanceMs(400);
  (void)millis64();
  check(millis() < 400 && pet.showHeart(), "the heart is still up after the wrap");
  emuAdvanceMs(HEART_MS);
  (void)millis64();
  check(!pet.showHeart(), "and goes on time");

  printf("%s\n", failures ? "FAILURES" : "all good");
  return failures ? 1 : 0;
}
