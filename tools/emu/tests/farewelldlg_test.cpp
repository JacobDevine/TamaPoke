// ANDROID FORK: the farewell is offered ONCE. Every way the offer's dialog can
// close other than GOODBYE must record the decline -- STAY, a tap beside both
// buttons, and the dialog timing out. Only STAY used to, so a dialog closed
// either other way left the gold button to come back on the next launch.
//
// Driven through onTap()/render() on the real sketch, not through
// Pet::declineFarewell(): retire_test already proves the rule, and the bug was
// the CALLER not asking it.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include <cstdio>

uint32_t g_seed = 91;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void FakeESP::restart() { exit(0); }

void emuAdvanceMs(uint32_t ms);
void setup();
void render();
void onTap(int16_t x, int16_t y);
void uiChoiceRect(int i, int *x, int *y, int *w, int *h);
int uiSceneOy();
extern Pet pet;
extern uint8_t choiceKind;

static int failures = 0;
static void check(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) failures++;
}

// A fresh final-form creature past its farewell level, offered the farewell.
static void ready() {
  pet.dbgHatchAs(6, false);   // CHARIZARD: final form
  pet.ageMinutes = FAREWELL_AGE_MIN + 60;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 100;
  while (pet.hasLearnOffer()) pet.declineLearn();
  render();
}
// Taps the gold farewell button (FAR_BTN_*: centred, y 176..234 in the scene).
static bool openOffer() {
  onTap(233, 205 + uiSceneOy());
  return choiceKind == 2;
}
static void tapChoice(int i) {
  int x, y, w, h;
  uiChoiceRect(i, &x, &y, &w, &h);
  onTap(x + w / 2, y + h / 2);
}

int main() {
  gRegionArt = 0xFFFF;
  setup();
  render();
  if (pet.awaitingStarter()) pet.dbgHatchAs(4, false);

  // --- a tap beside both buttons
  ready();
  check(pet.wantFarewellButton(), "the farewell is offered");
  check(openOffer(), "its button opens the dialog");
  onTap(20, 233);   // the far left edge: neither button
  check(choiceKind == 0, "a tap beside the buttons closes the dialog");
  check(pet.farewellDeclined && !pet.wantFarewellButton(),
        "and declines the farewell, so it is not offered again");

  // --- left to time out
  ready();
  check(pet.wantFarewellButton(), "the next creature is offered its own farewell");
  check(openOffer(), "its button opens the dialog");
  emuAdvanceMs(13000);
  render();
  check(choiceKind == 0, "the dialog closes itself after 12 s");
  check(pet.farewellDeclined && !pet.wantFarewellButton(),
        "and a timed-out offer is declined too");

  // --- STAY, as before
  ready();
  check(openOffer(), "the dialog opens again for a fresh creature");
  tapChoice(1);
  check(choiceKind == 0 && pet.farewellDeclined && !pet.ceremony,
        "STAY declines and keeps the creature");

  // --- GOODBYE is the one way out that does not decline
  ready();
  check(openOffer(), "and once more");
  tapChoice(0);
  check(pet.ceremony == CER_FAREWELL && !pet.farewellDeclined,
        "GOODBYE starts the farewell and records no decline");

  printf("%s\n", failures ? "FAILURES" : "all good");
  return failures ? 1 : 0;
}
