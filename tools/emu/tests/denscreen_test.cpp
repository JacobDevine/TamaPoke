// The Deep Den's screens (android/ROGUELIKE_PLAN.md, phase 8), driven by TAPS:
// a whole run from the lobby to KEEP ONE, every page checked in all seven
// languages for labels that collide or leave the screen, and the creature kept
// at the end found banked. A second run is given up from the map with GIVE UP's
// two taps.
//
// Every tap aims at what the last frame drew (uiDenHit()), with the screen's
// own ids from fork_denhit.h, never at coordinates typed here: a test with its
// own copy of a layout passes for the wrong reason.
// A tap on something drawn unlit must change nothing, and that is checked too.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "battle.h"
#include "fork.h"
#include "fork_adv.h"
#include "fork_denrun.h"
#include "fork_denhit.h"
#include "fork_i18n.h"
#include "i18n.h"
#include <cstdio>
#include <cstring>

uint32_t g_seed = 31;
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
void uiExploreTabRect(int i, int *x, int *y, int *w, int *h);
int uiAdvLabels();
bool uiAdvLabel(uint8_t i, int *x, int *y, int *w, int *h);
int uiAdvOverlaps(bool dump);
bool uiDenHit(uint8_t id, uint8_t arg, int *x, int *y, int *w, int *h, bool *on);
uint8_t uiDenCharmShown();
bool uiDenPlaying();
bool uiDenOn();
uint8_t uiDenPicker();
uint8_t uiFxDrawnTake();   // the move effect last drawn (fork_movefx.h), cleared
uint8_t learnableFor(int16_t dex, uint8_t lvl, uint8_t *out, uint8_t max);   // the sketch's move picker
void rtcSetEpoch(uint32_t e);
extern Pet pet;
extern Party party;
extern bool exploreOpen;
extern uint16_t gRegionArt;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound;
extern Lang gLang;
extern bool denLobbyRaid;

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static const int H = 1010;
static const uint32_t T0 = 20769u * 86400u + 12 * 3600;

static void at(uint32_t ms) { emuAdvanceMs(ms); render(); }
static void settle() { render(); for (int i = 0; i < 80 && uiDenPlaying(); i++) at(200); }

// Taps the middle of what the last frame drew as (id, arg). False if it drew none.
static bool tap(uint8_t id, uint8_t arg = 0, bool *lit = nullptr) {
  render();
  int x, y, w, h;
  bool on = false;
  if (!uiDenHit(id, arg, &x, &y, &w, &h, &on)) return false;
  if (lit) *lit = on;
  onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
  settle();
  return true;
}
// A move tapped and its turn played a frame at a time: whether a move's
// effect (fork_movefx.h) was drawn while it played.
static bool tapMoveSawFx(uint8_t arg) {
  render();
  int x, y, w, h;
  bool on = false;
  if (!uiDenHit(DNH_MOVE, arg, &x, &y, &w, &h, &on)) return false;
  uiFxDrawnTake();
  onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
  bool saw = false;
  for (int i = 0; i < 1000 && uiDenPlaying(); i++) { at(16); if (uiFxDrawnTake()) saw = true; }
  settle();
  return saw;
}
// The first lit (id, arg) for arg in 0..n-1, or -1.
static int lit(uint8_t id, int n) {
  render();
  for (int a = 0; a < n; a++) {
    int x, y, w, h;
    bool on = false;
    if (uiDenHit(id, (uint8_t)a, &x, &y, &w, &h, &on) && on) return a;
  }
  return -1;
}

// The page as it stands, in every language: labels recorded, none colliding.
static void page(const char *what) {
  const Lang was = gLang;
  int worst = 0, fewest = 999;
  Lang at_ = LANG_EN;
  for (int l = 0; l < LANG_COUNT; l++) {
    gLang = (Lang)l;
    render();
    const int o = uiAdvOverlaps(false), n = uiAdvLabels();
    if (n < fewest) fewest = n;
    if (o > worst) { worst = o; at_ = (Lang)l; }
  }
  if (worst) { gLang = at_; render(); printf("      language %d:\n", (int)at_); uiAdvOverlaps(true); }
  gLang = was;
  render();
  char m[160];
  snprintf(m, sizeof(m), "%s: labels recorded in every language (at least %d)", what, fewest);
  ck(fewest >= 3, m);
  snprintf(m, sizeof(m), "%s: no label or pill overlaps another or leaves the screen", what);
  ck(worst == 0, m);
}

static void openTab() {
  exploreOpen = true;
  int x, y, w, h;
  uiExploreTabRect(2, &x, &y, &w, &h);
  onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
  render();
}

int main() {
  gRegionArt = 0xFFFF;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  forkSetFeatures(true);
  setup();
  if (pet.awaitingStarter()) pet.chooseStarter(0);
  rtcSetEpoch(T0);
  pet.dbgSetSeen(T0);
  forkData.begin();
  forkTestSetSickness(false);
  advBegin();
  forkData.st.coins = 500;

  // The Den's learn rule IS the main game's move picker's, for every species at
  // every level a run reaches: a second copy of the rule that drifted is how a
  // Den creature came to learn moves it never could at home.
  {
    int differ = 0;
    for (int16_t d = 1; d <= DEX_COUNT; d++)
      for (uint8_t lvl : { 1, 12, 20, 39, 40, 55, 70, 100 }) {
        uint8_t a[MOVE_COUNT], b[MOVE_COUNT];
        const uint8_t na = denLearnable(d, lvl, a, sizeof(a)), nb = learnableFor(d, lvl, b, sizeof(b));
        uint8_t nb2 = 0;   // the picker lists STRUGGLE where a learnset has it; the Den never teaches it
        for (uint8_t i = 0; i < nb; i++) if (b[i] != MV_STRUGGLE) b[nb2++] = b[i];
        bool same = na == nb2;
        for (uint8_t i = 0; i < na && same; i++) {
          bool in = false;
          for (uint8_t j = 0; j < nb2; j++) in |= a[i] == b[j];
          same = in;
        }
        if (!same && differ++ < 3) printf("      dex %d at level %u: %u vs %u\n", d, lvl, na, nb2);
      }
    ck(differ == 0, "the Den's learnable moves are the move picker's, every species, every level");
  }
  openTab();

  // --- the lobby ---
  ck(uiDenOn(), "the Explore page's adventure tab opens on the Deep Den");
  page("the lobby");
  ck(tap(DNH_MODE, 1) && !uiDenOn(), "DEN RAID shows the raid's own lobby");
  ck(tap(DNH_MODE, 0) && uiDenOn(), "and DEEP DEN brings the Den back");
  {
    bool on = true;
    ck(tap(DNH_HEAT_UP, 0, &on) && !on, "(premise: Heat 1 is not open to a new explorer, so + is unlit)");
  }
  const uint32_t coins = forkData.st.coins;
  ck(tap(DNH_START) && gDen.phase == DR_PARTNER, "START begins a run, at the partner");
  ck(forkData.st.coins == coins, "the day's first run is free");

  // --- the partner ---
  page("the partner");
  {
    bool on = true;
    tap(DNH_PARTNER_GO, 0, &on);
    ck(!on && gDen.phase == DR_PARTNER, "GO DOWN is unlit, and does nothing, before a partner is picked");
  }
  tap(DNH_PARTNER, 1);
  ck(tap(DNH_PARTNER_GO) && gDen.phase == DR_MAP, "picking one and GO DOWN goes to the map");
  ck(gDen.team[0].m.dex == gDen.partner[1].dex, "with the partner tapped, not another");

  // --- the run, page by page, to its end ---
  bool seen[DR_EVENT + 1] = {};
  bool sawReplace = false, sawPicker = false, sawBoss = false, sawStats = false, sawSwap = false, sawFx = false;
  int learnTook = 0, learnSkipped = 0;
  int steps = 0;
  const uint16_t banked = party.count() + party.boxCount();
  while (gDen.phase != DR_OVER && steps++ < 300) {
    // a level up's new move, with four known: the prompt comes before the page
    if (const DenLearn *q = denLearnNext()) {
      render();
      int x, y, w, h;
      if (!uiDenHit(DNH_LEARN_SKIP, 0, &x, &y, &w, &h, nullptr)) {
        ck(false, "a waiting level-up move is drawn as the prompt");
        steps = 999;
        break;
      }
      const uint8_t who = q->who, mv = q->mv;
      if (!learnTook) {
        page("the level-up move prompt");
        const DenMember &t = gDen.team[who];
        const uint8_t keep[3] = { t.c.moves[0], t.c.moves[1], t.c.moves[3] };
        ck(lit(DNH_MOVE, MOVE_SLOTS) < 0 && lit(DNH_NODE, DEN_COLS) < 0, "the prompt hides the page under it");
        ck(tap(DNH_LEARN_SLOT, 2) && t.c.moves[2] == mv && t.c.moves[0] == keep[0] && t.c.moves[1] == keep[1] &&
           t.c.moves[3] == keep[2], "tapping a move replaces that one with the new move, the rest untouched");
        learnTook++;
      } else {
        const uint8_t before = gDen.learnN;
        uint8_t was[MOVE_SLOTS];
        memcpy(was, gDen.team[who].c.moves, MOVE_SLOTS);
        tap(DNH_LEARN_SKIP);
        if (!learnSkipped)
          ck(gDen.learnN < before && !memcmp(was, gDen.team[who].c.moves, MOVE_SLOTS),
             "DON'T LEARN lets it go, the four untouched");
        learnSkipped++;
      }
      continue;
    }
    const uint8_t ph = gDen.phase;
    if (ph <= DR_EVENT && !seen[ph]) {
      seen[ph] = true;
      static const char *NAME[] = { "idle", "partner", "the map", "a fight", "the spoils", "camp", "over", "the mart", "an event" };
      page(NAME[ph]);
    }
    switch (ph) {
      case DR_MAP: {
        const int c = lit(DNH_NODE, DEN_COLS);
        if (c < 0) { ck(false, "the map has a lit node to go to"); steps = 999; break; }
        // a shot of the mart is wanted: the next node becomes one (a test, not a run)
        const uint8_t next = gDen.floor == DEN_AT_ENTRANCE ? 0 : gDen.floor + 1;
        if (!seen[DR_MART] && seen[DR_FIGHT] && next < DEN_FLOORS) gDen.map[next][c].kind = DN_MART;
        tap(DNH_NODE, (uint8_t)c);
        break;
      }
      case DR_FIGHT: {
        DenFight &f = gDen.fight;
        if (f.foe.boss && !sawBoss) { sawBoss = true; page("a boss fight"); }
        if (f.state == DEN_REPLACE) {
          if (!sawReplace) { sawReplace = true; page("WHO GOES IN"); }
          const int b = lit(DNH_BENCH, 4);
          if (b < 0) { ck(false, "a replacement is offered"); steps = 999; break; }
          tap(DNH_BENCH, (uint8_t)b);
          break;
        }
        if (!sawStats && f.state == DEN_ON) {   // STATS and SWAP, opened and closed by taps
          sawStats = true;
          ck(tap(DNH_STATS), "STATS is drawn");
          // Each charm is one tap from what it does: a row of bare names was
          // all the sheet said, and playtesters could not tell what they held.
          {
            uint8_t keep[DEN_CHARMS_MAX];
            memcpy(keep, gDen.charms, sizeof(keep));
            memset(gDen.charms, 0, sizeof(gDen.charms));
            gDen.charms[0] = 1; gDen.charms[1] = 2; gDen.charms[2] = 3;
            render();
            int x, y, w, h;
            ck(uiDenHit(DNH_CHARM_SEL, 0, &x, &y, &w, &h, nullptr) && uiDenHit(DNH_CHARM_SEL, 2, &x, &y, &w, &h, nullptr),
               "every charm held has its tap on the STATS sheet");
            ck(uiDenCharmShown() == 0, "the first is explained before anything is tapped");
            ck(tap(DNH_CHARM_SEL, 2) && uiDenCharmShown() == 2, "tapping the third explains the third");
            ck(uiDenHit(DNH_CLOSE, 0, &x, &y, &w, &h, nullptr), "and the sheet stays open");
            {   // the longest case: a foe with shields (a line more) and SHELL BELL's
                // two-line note, whose second line came 4 px from CLOSE on the S24
              const uint8_t sh = gDen.fight.foe.shieldsMax;
              if (!sh) gDen.fight.foe.shieldsMax = 2;
              tap(DNH_CHARM_SEL, 0);
              int clear = 999;
              const Lang was = gLang;
              for (int l = 0; l < LANG_COUNT; l++) {
                gLang = (Lang)l;
                render();
                int cx, cy, cw, chh, lx, ly, lw, lh;
                if (!uiDenHit(DNH_CLOSE, 0, &cx, &cy, &cw, &chh, nullptr)) { clear = -999; break; }
                for (uint8_t i = 0; uiAdvLabel(i, &lx, &ly, &lw, &lh); i++) {
                  if (ly >= cy && ly + lh <= cy + chh) continue;   // CLOSE's own label
                  if (ly + lh <= cy && cy - (ly + lh) < clear) clear = cy - (ly + lh);
                  if (ly < cy + chh && ly + lh > cy) clear = -1;   // straddles the button
                }
              }
              gLang = was;
              gDen.fight.foe.shieldsMax = sh;
              tap(DNH_CHARM_SEL, 2);
              ck(clear >= 8, "the charm's note stands clear of CLOSE, in every language");
              if (clear < 8) printf("      %d px\n", clear);
            }
            page("the STATS sheet, a charm picked");
            memcpy(gDen.charms, keep, sizeof(keep));
            render();
            ck(uiDenCharmShown() < denCharmCount(gDen) || denCharmCount(gDen) == 0, "back to the run's own charms, the pick in range");
          }
          page("the STATS sheet");
          ck(tap(DNH_CLOSE) && lit(DNH_MOVE, MOVE_SLOTS) >= 0, "CLOSE shuts it, the moves back");
        }
        if (!sawSwap && f.state == DEN_ON && denTeamCount(gDen) >= 2) {
          bool on = false;
          tap(DNH_SWAP, 0, &on);
          if (on) {
            sawSwap = true;
            page("the SWAP list");
            ck(lit(DNH_BENCH, 4) >= 0, "SWAP lists who can come in");
            {   // a full team of four: all three on the bench get a row, none
                // pushed off the end behind CANCEL (it once showed only two)
              const DenFight keep = f;
              for (uint8_t i = 0; i < DEN_TEAM; i++)
                if (!f.team[i].present()) f.team[i] = f.team[f.active];
              render();
              int rows = 0, x, y, w, h, cx, cy, cw, ch;
              bool clear = uiDenHit(DNH_CANCEL, 0, &cx, &cy, &cw, &ch, nullptr);
              for (uint8_t i = 0; i < DEN_TEAM; i++) {
                if (i == f.active) continue;
                if (!uiDenHit(DNH_BENCH, i, &x, &y, &w, &h, nullptr)) continue;
                rows++;
                if (y + h > cy) clear = false;
              }
              char m[96];
              snprintf(m, sizeof(m), "SWAP with four: all %d on the bench listed (%d)", DEN_TEAM - 1, rows);
              ck(rows == DEN_TEAM - 1, m);
              ck(clear, "SWAP with four: no row runs under CANCEL");
              page("the SWAP list, a full team");
              f = keep;
              render();
            }
            ck(tap(DNH_CANCEL) && lit(DNH_MOVE, MOVE_SLOTS) >= 0, "CANCEL goes back to the moves");
          }
        }
        if (!sawReplace && f.state == DEN_ON && !f.foe.boss && denTeamCount(gDen) >= 2) {
          // WHO GOES IN: yours one blow from fainting, the foe at full
          f.team[f.active].mon.hp = 1;
          for (int k = 0; k < 6 && gDen.phase == DR_FIGHT && f.state == DEN_ON; k++) {
            f.team[f.active].mon.hp = 1;
            const int m = lit(DNH_MOVE, MOVE_SLOTS);
            if (m >= 0) tap(DNH_MOVE, (uint8_t)m); else break;
          }
          if (gDen.phase != DR_FIGHT || f.state == DEN_REPLACE) break;
        }
        f.foe.mon.hp = 1;   // a test, not a fight: one blow from the end
        f.foe.shields = 0;
        f.foe.barrier = RAID_BARRIERS_MAX;
        const int m = lit(DNH_MOVE, MOVE_SLOTS);
        if (m >= 0) { if (tapMoveSawFx((uint8_t)m)) sawFx = true; }
        else tap(DNH_GUARD);
        break;
      }
      case DR_SPOILS: {
        // take a card when it needs no picker, else skip: both paths run
        int mv = -1;
        for (uint8_t i = 0; i < DEN_CARDS; i++) if (gDen.card[i].kind == DC_MOVE) mv = i;
        int rc = -1;
        for (uint8_t i = 0; i < DEN_CARDS; i++) if (gDen.card[i].kind == DC_RECRUIT) rc = i;
        if (rc >= 0 && denTeamCount(gDen) < DEN_TEAM) {
          tap(DNH_CARD, (uint8_t)rc);
          const uint8_t had = denTeamCount(gDen);
          tap(DNH_TAKE);
          ck(denTeamCount(gDen) == had + 1, "a RECRUIT taken joins the team");
        }
        else if (gDen.card[0].kind == DC_CHARM) { tap(DNH_CARD, 0); tap(DNH_TAKE); }
        else if (mv >= 0 && !sawPicker) {
          tap(DNH_CARD, (uint8_t)mv);
          tap(DNH_TAKE);
          sawPicker = uiDenPicker() != 0;
          if (sawPicker) page("the picker: who learns it");
          if (lit(DNH_ROW, 4) >= 0) tap(DNH_ROW, (uint8_t)lit(DNH_ROW, 4));
          while (uiDenPicker() && lit(DNH_ROW, 16) >= 0) tap(DNH_ROW, (uint8_t)lit(DNH_ROW, 16));
          if (uiDenPicker()) tap(DNH_CANCEL);
          if (gDen.phase == DR_SPOILS) tap(DNH_SKIP);
        } else tap(DNH_SKIP);
        break;
      }
      case DR_CAMP: tap(DNH_CAMP, DEN_CAMP_REST); break;
      case DR_MART: tap(DNH_LEAVE); break;
      case DR_EVENT: {
        const int o = lit(DNH_OPTION, 4);
        if (o < 0) { ck(false, "an event has an open option"); steps = 999; break; }
        tap(DNH_OPTION, (uint8_t)o);
        while (uiDenPicker() && lit(DNH_ROW, 16) >= 0) tap(DNH_ROW, (uint8_t)lit(DNH_ROW, 16));
        break;
      }
      default: steps = 999; break;
    }
  }
  ck(gDen.phase == DR_OVER, "the run reaches its end by taps alone");
  ck(gDen.won, "(premise: with every foe one blow from the end, the Den is cleared)");
  ck(seen[DR_MAP] && seen[DR_FIGHT] && seen[DR_SPOILS], "the map, a fight and the spoils were all on screen");
  ck(sawBoss, "a boss fight was on screen");
  ck(seen[DR_MART], "the mart was on screen");
  ck(sawStats && sawSwap, "the STATS sheet and the SWAP list were on screen");
  ck(sawFx, "a move's effect is drawn while a Den turn plays");
  ck(sawReplace, "WHO GOES IN was on screen (one of yours fainted)");
  ck(sawPicker, "a picker was on screen (a NEW MOVE for one of the team)");
  ck(learnTook && learnSkipped, "a level up offered a new move to a full moveset, and both answers were tapped");
  page("the run cleared, KEEP ONE");
  {
    bool on = true;
    tap(DNH_KEEP, 0, &on);
    ck(!on && gDen.phase == DR_OVER, "BANK is unlit, and does nothing, before a creature is picked");
  }
  const int16_t keep = gDen.team[0].m.dex;
  const uint8_t lvl = gDen.team[0].c.level;
  tap(DNH_KEEP_TILE, 0);
  page("KEEP ONE, one chosen");
  ck(tap(DNH_KEEP) && gDen.phase == DR_IDLE, "BANK ends the run, back at the lobby");
  ck(party.count() + party.boxCount() == banked + 1, "and the creature kept is banked");
  {
    bool found = false;
    for (uint8_t i = 0; i < PARTY_SLOTS; i++)
      if (party.slots[i].dex == keep && party.slots[i].level == lvl) found = true;
    for (uint16_t i = 0; i < BOX_SLOTS && !found; i++)
      if (party.box[i].dex == keep && party.box[i].level == lvl) found = true;
    ck(found, "as itself, at the level it reached in the run");
  }
  ck(uiDenOn(), "the lobby shows again");
  page("the lobby, after a run");

  // --- a second run, given up ---
  forkData.st.coins = 500;
  const uint32_t before = forkData.st.coins;
  tap(DNH_START);
  ck(gDen.phase == DR_IDLE, "the second run of the day costs: the first tap only asks");
  page("the lobby, asking to pay");
  tap(DNH_START);
  ck(gDen.phase == DR_PARTNER && forkData.st.coins < before, "and the second tap pays and starts it");
  tap(DNH_PARTNER, 0);
  tap(DNH_PARTNER_GO);
  tap(DNH_GIVEUP);
  ck(gDen.phase == DR_MAP, "GIVE UP's first tap only asks");
  page("the map, GIVE UP asking");
  tap(DNH_GIVEUP);
  ck(gDen.phase == DR_OVER && !gDen.won, "and the second gives the run up");
  page("the run given up, KEEP ONE");
  const uint16_t had = party.count() + party.boxCount();
  ck(tap(DNH_KEEP_NONE) && gDen.phase == DR_IDLE, "KEEP NONE ends it");
  ck(party.count() + party.boxCount() == had, "and banks nobody");

  printf(bad ? "SOME CHECKS FAILED\n" : "ALL CHECKS PASSED\n");
  return bad ? 1 : 0;
}
