// The Deep Den's layer map (fork_denrun.h; android/ROGUELIKE_PLAN.md section
// 4, build-order phase 3): over thousands of seeds, every rule the map
// promises holds, and the rules that only bite now and then did bite.
//
// Each rule is checked against the generator's output, never against a copy
// of how it is built: a second edge, a CAMP after a CAMP or a crossing link
// fails here however it got there.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_denrun.h"
#include <cstdio>
#include <cstring>

#ifndef TAMA_NATIVE_TEST
uint32_t g_seed = 7;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
bool wasPressed = false;
static uint32_t gNowMs = 0;
uint32_t millis() { return gNowMs; }
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void sfxPlay(uint8_t) {}
#endif

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static uint8_t outs(const DenNode &n) {
  uint8_t k = 0;
  for (uint8_t m = n.next; m; m >>= 1) k += m & 1;
  return k;
}

struct Map {
  DenNode n[DEN_FLOORS][DEN_COLS];
  uint8_t w[DEN_FLOORS];
};

int main() {
  forkSetFeatures(true);
  const uint32_t SEEDS = 3000;
  bool widths = true, empties = true, first = true, last = true, kinds = true, degree = true,
       incoming = true, crossing = true, campCamp = true, reach = true, again = true,
       martMart = true, alphaLate = true, martEvery = true;
  uint32_t nodes = 0, camps = 0, campable = 0, doubles = 0, afterCamp = 0, maps = 0;
  uint32_t marts = 0, alphas = 0, martable = 0, alphable = 0, afterMart = 0, events = 0, eventable = 0;
  uint32_t widthSeen[DEN_COLS + 1] = {};
  for (uint32_t s = 1; s <= SEEDS; s++)
    for (uint8_t layer = 0; layer < DEN_LAYERS; layer++) {
      Map m;
      denMakeMap(s, layer, m.n, m.w);
      maps++;
      Map m2;
      denMakeMap(s, layer, m2.n, m2.w);
      again &= !memcmp(m.w, m2.w, sizeof(m.w));
      for (int f = 0; f < DEN_FLOORS; f++)
        for (int c = 0; c < DEN_COLS; c++)
          again &= m.n[f][c].kind == m2.n[f][c].kind && m.n[f][c].next == m2.n[f][c].next;
      bool seen[DEN_FLOORS][DEN_COLS] = {};
      bool hasMart = false;
      for (uint8_t c = 0; c < m.w[0]; c++) seen[0][c] = true;
      for (uint8_t f = 0; f < DEN_FLOORS; f++) {
        const uint8_t w = m.w[f];
        widths &= w >= DEN_COLS_MIN && w <= DEN_COLS;
        if (w <= DEN_COLS) widthSeen[w]++;
        const uint8_t above = f + 1 < DEN_FLOORS ? m.w[f + 1] : 1;
        for (uint8_t c = 0; c < DEN_COLS; c++) {
          const DenNode &n = m.n[f][c];
          if (c >= w) { empties &= n.kind == DN_NONE && !n.next; continue; }
          nodes++;
          kinds &= n.kind == DN_FIGHT || n.kind == DN_CAMP || n.kind == DN_ALPHA || n.kind == DN_MART ||
                   n.kind == DN_EVENT;
          if (f > 0 && f < DEN_FLOORS - 1) { eventable++; events += n.kind == DN_EVENT; }
          if (f == 0) first &= n.kind == DN_FIGHT;
          if (f == DEN_FLOORS - 1) last &= n.kind == DN_CAMP && n.next == 1;
          if (f == DEN_FLOORS - 2) last &= n.kind != DN_CAMP;   // floor 8's CAMP never follows one
          if (f > 0 && f < DEN_FLOORS - 2) { campable++; camps += n.kind == DN_CAMP; }
          if (f > 0 && f < DEN_FLOORS - 1) { martable++; marts += n.kind == DN_MART; }
          if (f >= 2 && f < DEN_FLOORS - 1) { alphable++; alphas += n.kind == DN_ALPHA; }
          if (f < 2) alphaLate &= n.kind != DN_ALPHA;
          hasMart |= n.kind == DN_MART;
          degree &= outs(n) >= 1 && outs(n) <= 2 && !(n.next >> above);
          doubles += outs(n) == 2 && f + 1 < DEN_FLOORS;
          if (f + 1 < DEN_FLOORS)
            for (uint8_t j = 0; j < above; j++) {
              if (!((n.next >> j) & 1)) continue;
              if (seen[f][c]) seen[f + 1][j] = true;
              if (n.kind == DN_CAMP) {
                afterCamp++;
                campCamp &= m.n[f + 1][j].kind != DN_CAMP;
              }
              if (n.kind == DN_MART) {
                afterMart++;
                martMart &= m.n[f + 1][j].kind != DN_MART;
              }
              for (uint8_t c2 = 0; c2 < w; c2++)
                for (uint8_t j2 = 0; j2 < above; j2++)
                  if ((m.n[f][c2].next >> j2) & 1)
                    crossing &= !((c2 < c && j2 > j) || (c2 > c && j2 < j));
            }
          if (f > 0) {
            bool in = false;
            for (uint8_t p = 0; p < m.w[f - 1]; p++) in |= (m.n[f - 1][p].next >> c) & 1;
            incoming &= in;
          }
        }
      }
      for (uint8_t f = 0; f < DEN_FLOORS; f++)
        for (uint8_t c = 0; c < m.w[f]; c++) reach &= seen[f][c];
      martEvery &= hasMart;
    }
  ck(widths, "every floor holds 2-4 nodes");
  ck(widthSeen[2] && widthSeen[3] && widthSeen[4], "...and all three widths occur");
  ck(empties, "columns past a floor's width are empty");
  ck(kinds, "every node is a FIGHT, a CAMP, an ALPHA, a MART or an EVENT");
  ck(first, "floor 1 is always a FIGHT");
  ck(last, "floor 8 is always a CAMP linking to the boss, after a floor with no CAMP");
  ck(degree, "every node links to 1-2 nodes on the floor above, and only to nodes that exist");
  ck(incoming, "every node above floor 1 has a way in");
  ck(reach, "every node is reachable from floor 1 (so every path reaches the boss)");
  ck(crossing, "no two links cross");
  ck(campCamp, "a CAMP never links to another CAMP");
  ck(afterCamp > 1000, "...and that rule was exercised: CAMPs with links out were common");
  ck(martMart, "a MART never links to another MART");
  ck(afterMart > 1000, "...and that rule was exercised");
  ck(martEvery, "every layer has a MART");
  ck(alphaLate, "no ALPHA on floors 1-2");
  ck(alphas > 1000, "...while ALPHAs are common above them");
  ck(again, "the same seed and layer always make the same map");
  const double campShare = 100.0 * camps / campable, dbl = 100.0 * doubles / nodes;
  printf("      %u maps, %u nodes: floors 2-6 are %.1f%% CAMP, %.1f%% of nodes link twice\n",
         maps, nodes, campShare, dbl);
  ck(campShare > 12 && campShare < DEN_CAMP_PCT + 1, "CAMPs on floors 2-6 near DEN_CAMP_PCT, less the no-two-in-a-row rule");
  ck(dbl > 10 && dbl < 60, "a fair share of nodes offer a choice of two");
  const double martShare = 100.0 * marts / martable, alphaShare = 100.0 * alphas / alphable;
  printf("      floors 2-7 are %.1f%% MART, floors 3-7 %.1f%% ALPHA\n", martShare, alphaShare);
  ck(martShare > DEN_MART_PCT - 4 && martShare < DEN_MART_PCT + 4, "MARTs near DEN_MART_PCT (the one a layer is promised included)");
  ck(alphaShare > DEN_ALPHA_PCT - 3 && alphaShare < DEN_ALPHA_PCT + 2, "ALPHAs near DEN_ALPHA_PCT");
  const double eventShare = 100.0 * events / eventable;
  printf("      floors 2-7 are %.1f%% EVENT\n", eventShare);
  ck(eventShare > DEN_EVENT_PCT - 3 && eventShare < DEN_EVENT_PCT + 2, "EVENTs near DEN_EVENT_PCT, on floors 2-7 only (first and last are checked above)");

  // Different seeds, and different layers of one seed, make different maps.
  {
    uint32_t same = 0, sameLayer = 0;
    for (uint32_t s = 1; s <= 200; s++) {
      Map a, b, c;
      denMakeMap(s, 0, a.n, a.w);
      denMakeMap(s + 1, 0, b.n, b.w);
      denMakeMap(s, 1, c.n, c.w);
      same += !memcmp(&a, &b, sizeof(a));
      sameLayer += !memcmp(&a, &c, sizeof(a));
    }
    ck(same == 0 && sameLayer == 0, "neighbouring seeds and layers make different maps");
  }

  // The level curve: rising floor by floor, a boss above its floor, ~40 at the end.
  {
    bool rises = true;
    uint8_t prev = 0;
    for (uint8_t l = 0; l < DEN_LAYERS; l++)
      for (uint8_t f = 0; f < DEN_FLOORS; f++) {
        const uint8_t v = denFoeLevel(l, f);
        rises &= v >= prev;
        prev = v;
        rises &= denFoeLevel(l, DEN_FLOORS) > v;
      }
    printf("      foe levels: %u .. %u, last boss %u\n", denFoeLevel(0, 0),
           denFoeLevel(DEN_LAYERS - 1, DEN_FLOORS - 1), denFoeLevel(DEN_LAYERS - 1, DEN_FLOORS));
    ck(rises, "foe levels never fall floor to floor, and a boss is above its floor");
    ck(denFoeLevel(0, 0) < DEN_START_LEVEL, "the first foe is below the partner's level");
    ck(denFoeLevel(DEN_LAYERS - 1, DEN_FLOORS) >= 36 && denFoeLevel(DEN_LAYERS - 1, DEN_FLOORS) <= 44,
       "the last boss is around level 40");
  }

  printf("%s\n", bad ? "denmap_test: FAILED" : "denmap_test: all passed");
  return bad ? 1 : 0;
}
