// The Deep Den's meta progress (fork_denmeta.h; android/ROGUELIKE_PLAN.md
// sections 8 and 11, build-order phase 7): every Heat rule through the run
// that obeys it, the Heat lock, explorer rank and what each rank opens, the
// journal, the Daily Dive, and both records.
//
// Each rule is checked through what a PLAYER meets (the fight's foe, the
// price charged, the hearts left), never by reading the rule table back, and
// each has a Heat 0 companion so a check cannot pass by the rule doing
// nothing anywhere. The odds every Heat gives are den_sim's (densim_test).
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_denrun.h"
#include "fork_denmeta.h"
#include "battle.h"
#include "ckpt.h"
#include "pet.h"
#include "moves.h"
#include "types.h"
#include <cstdio>
#include <cstring>

#ifndef TAMA_NATIVE_TEST
uint32_t g_seed = 23;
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

extern uint16_t gRegionArt;

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static const uint32_t DAY = 20600;

static void endRun() {
  denForfeit();
  denFinish();
}

// The meta record as a test wants it: `xp` of explorer XP, every Heat open.
static void setMeta(uint32_t xp, uint16_t heatWon = 0x7FF) {
  const uint32_t started = gDenMeta.started, logged = gDenMeta.logged;
  gDenMeta = DenMeta();
  gDenMeta.started = started;
  gDenMeta.logged = logged;
  gDenMeta.xp = xp;
  gDenMeta.heatWon = heatWon;
  denMetaSave();
}

static void strong() {
  for (DenMember &t : gDen.team)
    if (t.present()) advBuild(t.c, t.m, 100, false);
}

// One step of a strong, plain player: the first open node, the hardest ready
// move, recruits while there is room, a charm, the way past every event.
static bool step(DenTurn *out = nullptr) {
  DenRun &r = gDen;
  DenTurn t;
  DenTurn &tt = out ? *out : t;
  switch (r.phase) {
    case DR_PARTNER: return denPickPartner(0);
    case DR_MAP:
      strong();
      for (uint8_t c = 0; c < DEN_COLS; c++)
        if ((denChoices(r) >> c) & 1) return denGo(c);
      return false;
    case DR_FIGHT: {
      const DenFight &f = r.fight;
      if (f.state == DEN_REPLACE) {
        for (uint8_t i = 0; i < DEN_TEAM; i++)
          if (denCanSwap(f, i)) return denRunAct(DEN_ACT_SWAP, i, tt);
        return false;
      }
      int best = 0, bp = -1;
      for (uint8_t s = 0; s < MOVE_SLOTS; s++) {
        if (!denCanMove(f, s)) continue;
        const uint8_t mv = f.team[f.active].mon.moves[s];
        const int p = (mv < MOVE_COUNT ? MOVE_TBL[mv].power : 0) * denMovePct(f, s);
        if (p > bp) { bp = p; best = s; }
      }
      return denRunAct(DEN_ACT_MOVE, (uint8_t)best, tt);
    }
    case DR_SPOILS: {
      const uint8_t n = denTeamCount(r);
      if (n < DEN_TEAM) return denTake(0, n);
      for (uint8_t i = 0; i < DEN_CARDS; i++)
        if (r.card[i].kind == DC_CHARM && denTake(i)) return true;
      return denSkip();
    }
    case DR_MART: return denLeave();
    case DR_CAMP: return denCamp(DEN_CAMP_REST);
    case DR_EVENT: return denChoose((uint8_t)(DEN_STORIES[r.story].options - 1));
    default: return false;
  }
}

static bool until(bool (*done)(), int limit = 4000) {
  while (!done() && gDen.phase != DR_OVER && limit-- > 0)
    if (!step()) return false;
  return done();
}
static uint8_t gLayer = 0;
static bool atBoss() { return gDen.phase == DR_FIGHT && gDen.floor == DEN_FLOORS && gDen.layer == gLayer; }
static bool inPlainFight() {
  return gDen.phase == DR_FIGHT && gDen.floor < DEN_FLOORS && gDen.map[gDen.floor][gDen.col].kind == DN_FIGHT;
}
static bool inAlphaFight() {
  return gDen.phase == DR_FIGHT && gDen.floor < DEN_FLOORS && gDen.map[gDen.floor][gDen.col].kind == DN_ALPHA;
}
static bool atMart() { return gDen.phase == DR_MART; }
static bool atCamp() { return gDen.phase == DR_CAMP; }

// A run at `heat` with every unlock, on `seed`.
static bool startAt(uint8_t heat, uint32_t seed) {
  endRun();
  setMeta(DEN_RANK_TBL[DEN_RANK_ALL].xp);
  return denStart(DAY, seed, heat);
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  denRunBegin();
  static uint8_t buf[DEN_BLOB_CAP];

  // --- the Heat lock --------------------------------------------------------
  {
    setMeta(0, 0);
    ck(denHeatOpen(gDenMeta) == 0 && !denStart(DAY, 11, 1) && gDen.phase == DR_IDLE,
       "a new player cannot start above Heat 0");
    ck(denStart(DAY, 11, 0), "...and can at Heat 0");
    endRun();
    DenRunSummary s;
    s.runNo = gDenMeta.started + 1;   // as if a run was started and then won
    gDenMeta.started = s.runNo;
    s.heat = 0;
    s.won = true;
    s.depth = DEN_LAYERS * (DEN_FLOORS + 1);
    ck(denMetaLog(s) && denHeatOpen(gDenMeta) == 1 && denStart(DAY, 11, 1) && gDen.heat == 1,
       "winning Heat 0 opens Heat 1");
    endRun();
    s.runNo = ++gDenMeta.started;
    s.won = false;
    s.heat = 1;
    ck(denMetaLog(s) && denHeatOpen(gDenMeta) == 1 && !denStart(DAY, 11, 2), "losing at Heat 1 opens nothing");
    ck(!denStart(DAY, 11, DEN_HEAT_MAX + 1), "no Heat past the last");
    endRun();
  }

  // --- hearts (DH_HEARTS) ---------------------------------------------------
  {
    startAt(DH_HEARTS - 1, 21);
    const uint8_t below = gDen.hearts;
    startAt(DH_HEARTS, 21);
    ck(below == DEN_HEARTS && gDen.hearts == DEN_HEARTS - 1 && denHeartsMax(gDen) == DEN_HEARTS - 1,
       "Heat 8 starts a run with three hearts, Heat 7 with four");
    // a boss's heart back stops at the Heat's most
    denPickPartner(0);
    gLayer = 0;
    ck(until(atBoss), "(a Heat 8 run reaches its first boss)");
    gDen.hearts = DEN_HEARTS - 1;
    gDen.fight.foe.mon.hp = 1;
    gDen.fight.foe.shields = 0;
    gDen.fight.foe.barrier = RAID_BARRIERS_MAX;
    for (int k = 0; k < 50 && gDen.phase == DR_FIGHT; k++) step();
    ck(gDen.phase == DR_SPOILS && gDen.hearts == DEN_HEARTS - 1, "...and a beaten boss gives no heart past three");
  }

  // --- the mart (DH_MART) ---------------------------------------------------
  {
    bool higher = true, charged = true, same = true;
    int marts = 0;
    for (uint32_t seed = 1; seed < 40 && marts < 4; seed++) {
      for (int heat = 0; heat <= DH_MART; heat += DH_MART) {
        startAt((uint8_t)heat, 300 + seed);
        denPickPartner(0);
        if (!until(atMart, 400)) break;
        for (uint8_t i = 0; i < DEN_WARES; i++) {
          if (!gDen.ware[i].kind) continue;
          const uint16_t base = denWarePrice(gDen.ware[i]);
          const uint16_t cost = denWareCost(gDen, i);
          if (heat) higher &= cost == (uint16_t)((base * 125 + 99) / 100) && cost > base;
          else same &= cost == base;
        }
        // buy what can be bought, and check the dust it took
        gDen.dust = 1000;
        for (uint8_t i = 0; i < DEN_WARES; i++)
          if (denWareUsable(gDen, i, 0, MOVE_SLOTS - 1)) {
            const uint16_t cost = denWareCost(gDen, i);
            charged &= denBuy(i, 0, MOVE_SLOTS - 1) && gDen.dust == 1000 - cost;
            break;
          }
        if (heat) marts++;
      }
    }
    ck(marts >= 2 && higher, "at Heat 2 Kecleon's wares cost 25% more, rounded up");
    ck(same, "...and at Heat 0 what they always cost");
    ck(charged, "...and a purchase takes exactly the price shown");
  }

  // --- alphas (DH_ALPHAS) ---------------------------------------------------
  {
    uint32_t a0 = 0, a1 = 0, early1 = 0, early0 = 0;
    bool baseSame = true;
    for (uint32_t seed = 1; seed <= 200; seed++)
      for (uint8_t layer = 0; layer < DEN_LAYERS; layer++) {
        DenNode m0[DEN_FLOORS][DEN_COLS], m1[DEN_FLOORS][DEN_COLS], mb[DEN_FLOORS][DEN_COLS];
        uint8_t w0[DEN_FLOORS], w1[DEN_FLOORS], wb[DEN_FLOORS];
        denMakeMapAt(seed, layer, 0, m0, w0);
        denMakeMapAt(seed, layer, DH_ALPHAS, m1, w1);
        denMakeMap(seed, layer, mb, wb);
        baseSame &= !memcmp(w0, wb, DEN_FLOORS) && !memcmp(m0, mb, sizeof(m0));
        for (uint8_t f = 0; f < DEN_FLOORS; f++)
          for (uint8_t c = 0; c < DEN_COLS; c++) {
            a0 += m0[f][c].kind == DN_ALPHA;
            a1 += m1[f][c].kind == DN_ALPHA;
            early0 += f < 2 && m0[f][c].kind == DN_ALPHA;
            early1 += f == 1 && m1[f][c].kind == DN_ALPHA;
          }
      }
    printf("      alphas over 600 maps: %u at Heat 0, %u at Heat 1\n", a0, a1);
    ck(a1 > a0 * 17 / 10 && a1 < a0 * 3, "Heat 1 maps hold about twice the alphas");
    ck(early0 == 0 && early1 > 0, "...from floor 2, where Heat 0 has none before floor 3");
    ck(baseSame, "Heat 0's maps are exactly the maps every earlier phase drew");
    // and the run walks the map of its own Heat
    startAt(DH_ALPHAS, 77);
    DenNode m1[DEN_FLOORS][DEN_COLS];
    uint8_t w1[DEN_FLOORS];
    denMakeMapAt(77, 0, DH_ALPHAS, m1, w1);
    ck(!memcmp(gDen.map, m1, sizeof(m1)), "a Heat 1 run walks a Heat 1 map");
  }

  // --- the boss's phases (DH_THIRD_PHASE, DH_LEGEND) ------------------------
  {
    uint8_t bars[3][RAID_BARRIERS_MAX];
    const uint8_t heats[3] = { 0, DH_THIRD_PHASE, DH_LEGEND };
    bool legend = true, bossOk = true;
    for (int h = 0; h < 3; h++) {
      startAt(heats[h], 404);
      denPickPartner(0);
      gLayer = 0;
      bossOk &= until(atBoss);
      memcpy(bars[h], gDen.fight.foe.barrierPct, RAID_BARRIERS_MAX);
      if (heats[h] == DH_LEGEND) {
        legend &= !advIsBoxLegend(gDen.boss.dex);   // not on the first layers
        // walk to the last layer's boss
        for (gLayer = 1; gLayer < DEN_LAYERS; gLayer++) {
          gDen.fight.foe.mon.hp = 1;
          gDen.fight.foe.shields = 0;
          gDen.fight.foe.barrier = RAID_BARRIERS_MAX;
          for (int k = 0; k < 50 && gDen.phase == DR_FIGHT; k++) step();
          bossOk &= until(atBoss);
        }
        legend &= advIsBoxLegend(gDen.fight.foe.mon.dex) && advIsBoxLegend(gDen.boss.dex);
        printf("      Heat 10's last boss: %s, barriers %u/%u/%u\n", DEX_TBL[gDen.boss.dex].name,
               gDen.fight.foe.barrierPct[0], gDen.fight.foe.barrierPct[1], gDen.fight.foe.barrierPct[2]);
        legend &= gDen.fight.foe.barrierPct[0] == 75 && gDen.fight.foe.barrierPct[1] == 50 &&
                  gDen.fight.foe.barrierPct[2] == 25;
      }
    }
    ck(bossOk, "(each run reaches its bosses)");
    ck(bars[0][0] == 50 && bars[0][1] == 0, "a Heat 0 boss has two phases (one barrier, at 50%)");
    ck(bars[1][0] == 67 && bars[1][1] == 34 && bars[1][2] == 0, "a Heat 3 boss has three (barriers at 67% and 34%)");
    ck(legend, "at Heat 10 the last boss, and only the last, is a box legendary with four phases");
    endRun();
  }

  // --- the AI (DH_SMART_FOES, DH_SMART_BOSS) --------------------------------
  {
    bool ok = true;
    const uint8_t heats[3] = { DH_SMART_FOES - 1, DH_SMART_FOES, DH_SMART_BOSS };
    bool plain[3], alpha[3] = { false, false, false }, boss[3], sawAlpha[3] = { false, false, false };
    for (int h = 0; h < 3; h++) {
      startAt(heats[h], 909);
      denPickPartner(0);
      ok &= until(inPlainFight);
      plain[h] = gDen.fight.foe.smart;
      // the first alpha on the way, if this map has one
      gLayer = 0;
      while (gDen.phase != DR_OVER && !atBoss()) {
        if (inAlphaFight() && !sawAlpha[h]) { sawAlpha[h] = true; alpha[h] = gDen.fight.foe.smart; }
        if (!step()) break;
      }
      ok &= atBoss();
      boss[h] = gDen.fight.foe.smart;
    }
    ck(ok, "(each run meets a plain fight and its boss)");
    ck(!plain[0] && !boss[0] && !(sawAlpha[0] && alpha[0]), "at Heat 3 no foe plays the matchup");
    ck(plain[1] && !boss[1] && (!sawAlpha[1] || alpha[1]), "at Heat 4 wild foes and alphas do, bosses not yet");
    ck(plain[2] && boss[2], "at Heat 7 the bosses do too");
    endRun();
  }

  // --- levels (DH_LEVELS) ---------------------------------------------------
  {
    startAt(DH_LEVELS - 1, 515);
    denPickPartner(0);
    until(inPlainFight);
    const uint8_t lv0 = gDen.foeLevel, f0 = gDen.floor, boss0 = denRunFoeLevel(gDen, DEN_FLOORS);
    startAt(DH_LEVELS, 515);
    denPickPartner(0);
    until(inPlainFight);
    ck(gDen.floor == f0 && gDen.foeLevel == lv0 + 2 && denRunFoeLevel(gDen, DEN_FLOORS) == boss0 + 2,
       "at Heat 5 the foe you meet, and the boss, are two levels up on Heat 4's");
  }

  // --- the camp (DH_CAMP) ---------------------------------------------------
  {
    uint16_t healed[2] = {};
    for (int h = 0; h < 2; h++) {
      startAt(h ? DH_CAMP : DH_CAMP - 1, 616);
      denPickPartner(0);
      until(atCamp);
      DenMember &t = gDen.team[0];
      t.c.hp = 1;
      const uint16_t before = t.c.hp;
      denCamp(DEN_CAMP_REST);
      healed[h] = (uint16_t)((t.c.hp - before) * 100 / t.c.maxHp);
    }
    printf("      a REST heals %u%% at Heat 5, %u%% at Heat 6\n", healed[0], healed[1]);
    ck(healed[0] >= DEN_REST_PCT - 1 && healed[0] <= DEN_REST_PCT, "a camp's REST heals 40% below Heat 6");
    ck(healed[1] >= 24 && healed[1] <= 25, "...and 25% from Heat 6");
  }

  // --- shields (DH_SHIELD) --------------------------------------------------
  {
    uint8_t shields[2] = {};
    bool met = true;
    for (int h = 0; h < 2; h++) {
      bool found = false;
      for (uint32_t seed = 1; seed < 60 && !found; seed++) {
        startAt(h ? DH_SHIELD : DH_SHIELD - 1, 700 + seed);
        denPickPartner(0);
        found = until(inAlphaFight, 600);
      }
      met &= found;
      shields[h] = gDen.fight.foe.shieldsMax;
    }
    ck(met && shields[0] == DEN_ALPHA_SHIELDS && shields[1] == DEN_ALPHA_SHIELDS + 1,
       "at Heat 9 an alpha carries one more shield than at Heat 8");
    endRun();
  }

  // --- explorer rank and its unlocks ----------------------------------------
  {
    bool climbs = true;
    for (uint8_t k = 1; k < DEN_RANKS; k++) {
      climbs &= DEN_RANK_TBL[k].xp > DEN_RANK_TBL[k - 1].xp;
      climbs &= denRankFor(DEN_RANK_TBL[k].xp) == k && denRankFor(DEN_RANK_TBL[k].xp - 1) == k - 1;
    }
    ck(climbs && denRankFor(0) == 0, "ranks climb, and each is reached at exactly its XP");
    // partners: a new player draws from Kanto to Hoenn, every rank from all
    int16_t topNew = 0, topAll = 0;
    for (uint32_t seed = 1; seed <= 80; seed++) {
      endRun();
      setMeta(0);
      denStart(DAY, 1000 + seed);
      if (seed == 1) ck(gDen.rank == 0, "(a new player's run is at rank 1)");
      for (const AdvMon &m : gDen.partner) topNew = m.dex > topNew ? m.dex : topNew;
      endRun();
      setMeta(DEN_RANK_TBL[DEN_RANK_ALL].xp);
      denStart(DAY, 1000 + seed);
      for (const AdvMon &m : gDen.partner) topAll = m.dex > topAll ? m.dex : topAll;
    }
    printf("      highest partner dex over 80 runs: %d new, %d with every rank\n", topNew, topAll);
    ck(topNew <= denPartnerDexMax(0) && topNew > 151, "a new player's partners come from Kanto to Hoenn");
    ck(topAll > denPartnerDexMax(0), "...and every rank opens the rest");
    // the story a rank holds back, met only once it is open
    uint32_t lockedMet[2] = {}, events[2] = {};
    uint8_t lockedStory = 0;
    for (uint8_t k = 1; k < DEN_RANKS; k++)
      if (DEN_RANK_TBL[k].kind == DU_STORY) lockedStory = (uint8_t)DEN_RANK_TBL[k].arg;
    for (int open = 0; open < 2; open++)
      for (uint32_t seed = 1; seed <= 40; seed++) {
        endRun();
        setMeta(open ? DEN_RANK_TBL[DEN_RANK_ALL].xp : 0);
        denStart(DAY, 5000 + seed);
        for (int k = 0; k < 2000 && gDen.phase != DR_OVER && !(gDen.layer == 1); k++) {
          if (gDen.phase == DR_EVENT && !gDen.fight.foe.mon.dex) {
            events[open]++;
            lockedMet[open] += gDen.story == lockedStory;
          }
          if (!step()) break;
        }
      }
    printf("      the held-back story: met %u of %u events at rank 1, %u of %u with every rank\n", lockedMet[0],
           events[0], lockedMet[1], events[1]);
    ck(lockedStory && events[0] > 20 && lockedMet[0] == 0, "a new player never meets the story a rank holds back");
    ck(lockedMet[1] > 0, "...and meets it once that rank is reached");
    // charms a rank holds back: never drafted, never on a shelf below it
    bool neverEarly = true;
    uint32_t seenLate = 0;
    for (int open = 0; open < 2; open++)
      for (uint32_t seed = 1; seed <= 40; seed++) {
        endRun();
        setMeta(open ? DEN_RANK_TBL[DEN_RANK_ALL].xp : 0);
        denStart(DAY, 9000 + seed);
        for (int k = 0; k < 3000 && gDen.phase != DR_OVER; k++) {
          for (const DenCard &c : gDen.card)
            if (c.kind == DC_CHARM && !denCharmOpen(0, (uint8_t)c.id)) (open ? seenLate++ : (neverEarly = false, 0));
          for (const DenWare &w : gDen.ware)
            if (w.kind == DW_CHARM && !denCharmOpen(0, (uint8_t)w.id)) (open ? seenLate++ : (neverEarly = false, 0));
          if (gDen.phase == DR_SPOILS && gDen.dust >= denRerollCost(gDen) && gDen.rerolls < 3) {
            denReroll();   // more cards a draft: more chances to catch a leak
            continue;
          }
          if (!step()) break;
        }
      }
    ck(neverEarly, "a charm a rank holds back is never drafted or sold below that rank");
    ck(seenLate > 0, "...and is, once it is open");
    // the conveniences
    endRun();
    setMeta(DEN_RANK_TBL[DEN_RANK_ALL].xp);
    denStart(DAY, 123);
    ck(gDen.dust == denStartDust(DEN_RANK_ALL) && gDen.dust > 0 && gDen.freeRerolls == 1,
       "the last ranks start a run with dust and a free reroll");
    denPickPartner(0);
    while (gDen.phase != DR_SPOILS && gDen.phase != DR_OVER) step();
    const uint16_t d = gDen.dust;
    ck(denRerollCost(gDen) == 0 && denReroll() && gDen.dust == d && denRerollCost(gDen) == DEN_REROLL_DUST + DEN_REROLL_STEP,
       "...the free reroll costs nothing, once, and the next costs dust");
    endRun();
    setMeta(0);
    denStart(DAY, 123);
    ck(gDen.dust == 0 && gDen.freeRerolls == 0, "...and a new player's run starts with neither");
  }

  // --- the journal and XP -----------------------------------------------------
  {
    endRun();
    setMeta(0);
    const uint32_t xp0 = gDenMeta.xp;
    const uint16_t runs0 = gDenMeta.runs;
    denStart(DAY, 4242);
    const uint32_t no = gDen.runNo;
    denPickPartner(0);
    uint16_t best = 0;
    for (int k = 0; k < 4000 && gDen.phase != DR_OVER && gDen.layer < 1; k++) {
      DenTurn t;
      t.n = 0;
      const bool fight = gDen.phase == DR_FIGHT;
      step(&t);
      for (uint8_t i = 0; fight && i < t.n; i++)
        if (t.ev[i].mine && !t.ev[i].guard && !t.ev[i].swapIn && !t.ev[i].endTurn && t.ev[i].log.move)
          best = t.ev[i].log.damage > best ? t.ev[i].log.damage : best;
    }
    ck(gDen.bestHit == best && best > 0 && gDen.bestHitDex && gDen.bestHitMv, "the run keeps its best hit, and who made it");
    const DenRunSummary s = denSummary(gDen);
    const uint8_t alphas = gDen.alphas, bosses = gDen.bosses, depth = denDepth(gDen);
    ck(bosses == 1 && depth >= DEN_FLOORS + 1, "(the run is past its first boss)");
    denForfeit();
    const uint32_t got = gDenMeta.xp - xp0;
    const uint32_t want = (depth * DEN_XP_FLOOR + alphas * DEN_XP_ALPHA + bosses * DEN_XP_BOSS) * denHeatRewardPct(0) / 100;
    printf("      a run to layer 2: depth %u, %u alphas, %u boss: %u XP\n", depth, alphas, bosses, got);
    ck(got == want && gDenMeta.runs == runs0 + 1 && gDenMeta.logged == no, "a lost run still earns its XP, once");
    ck(gDenMeta.bestHit == s.bestHit && gDenMeta.bestHitDex == s.bestHitDex && gDenMeta.deepest >= depth &&
       gDenMeta.bosses >= 1, "the journal takes the run's best hit, depth and boss");
    ck(!denMetaLog(s) && gDenMeta.xp - xp0 == got, "the same run is never counted twice");
    // Heat pays more for the same run
    DenRunSummary h = s;
    h.heat = DEN_HEAT_MAX;
    ck(denRunXp(h) == denRunXp(s) * 3, "Heat 10 pays three times Heat 0's XP");
    // a clear marks the partner's type
    DenRunSummary w = s;
    w.runNo = ++gDenMeta.started;
    w.won = true;
    w.partnerType = T_FIRE + 1;
    denMetaLog(w);
    ck(((gDenMeta.typeClears >> T_FIRE) & 1) && gDenMeta.wins >= 1, "a clear marks its partner's type in the journal");
    denFinish();
  }

  // --- a crash between the two records ---------------------------------------
  {
    endRun();
    setMeta(0);
    denStart(DAY, 3131);
    denPickPartner(0);
    for (int k = 0; k < 40; k++) step();
    const uint32_t no = gDen.runNo;
    // the run ends and its record is written; the meta record's write is lost
    gDenMeta.started = no;
    denMetaSave();
    const DenMeta before = gDenMeta;
    gDen.phase = DR_OVER;
    denRunSave();
    gDen = DenRun();
    denRunBegin();
    ck(gDen.phase == DR_OVER && gDenMeta.logged == no && gDenMeta.runs == before.runs + 1,
       "a run that ended without reaching the meta record is counted on the next start-up");
    const DenMeta once = gDenMeta;
    gDen = DenRun();
    denRunBegin();
    ck(gDenMeta.runs == once.runs && gDenMeta.xp == once.xp, "...once, however many start-ups follow");
    denFinish();
  }

  // --- the Daily Dive ---------------------------------------------------------
  {
    endRun();
    setMeta(0, 0);
    gDenMeta.diveDay = 0xFFFFFFFFu;
    const uint32_t day = DAY + 50;
    gDen.freeDay = 0;
    ck(denStartCost(day) == 0 && denStartDaily(day), "today's dive can be started");
    const DenRun a = gDen;
    ck(a.daily && a.heat == DEN_DAILY_HEAT && a.rank == DEN_RANK_ALL && a.seed == denDailySeed(day),
       "it is today's seed, at Heat 0, with every unlock, for a new player too");
    ck(denStartCost(day) == ADV_RUN_PRICE, "...and it spent the day's free run");
    endRun();
    ck(!denStartDaily(day), "one dive a day");
    ck(denStart(day, 77), "...though other runs can still be started (for coins)");
    endRun();
    // another player, another phone: the same dive
    const DenMeta mine = gDenMeta;
    setMeta(DEN_RANK_TBL[DEN_RANK_ALL].xp);
    gDenMeta.diveDay = 0xFFFFFFFFu;
    ck(denStartDaily(day), "(a second player dives the same day)");
    const DenRun b = gDen;
    bool same = a.boss.dex == b.boss.dex && !memcmp(a.width, b.width, DEN_FLOORS) && !memcmp(a.map, b.map, sizeof(a.map));
    for (int i = 0; i < DEN_PARTNERS; i++) same &= a.partner[i].dex == b.partner[i].dex;
    ck(same, "every player dives the same partners, map and boss, whatever their rank");
    ck(denDailySeed(day) != denDailySeed(day + 1), "...and tomorrow is another dive");
    // its best floor
    denPickPartner(0);
    for (int k = 0; k < 60; k++) step();
    const uint8_t depth = denDepth(gDen);
    endRun();
    ck(gDenMeta.diveDay == day && gDenMeta.diveDepth == depth && gDenMeta.dailyBest >= depth && depth > 0,
       "the dive's depth is today's, and the journal's deepest dive");
    gDenMeta = mine;
  }

  // --- the records ------------------------------------------------------------
  {
    startAt(DH_HEARTS, 8181);
    denPickPartner(0);
    for (int k = 0; k < 30; k++) step();
    gDen.alphas = 2;
    uint16_t n = denEncode(gDen, buf, sizeof(buf), 1);
    DenRun out;
    ck(n && denDecode(buf, n, out) && out.heat == gDen.heat && out.rank == gDen.rank && out.runNo == gDen.runNo &&
       out.alphas == 2 && out.bestHit == gDen.bestHit && out.daily == gDen.daily && out.freeRerolls == gDen.freeRerolls,
       "Heat, rank, the run's number and its journal survive the record");
    uint8_t *x = buf + n - CKPT_CRC - (DEN_META_B + DEN_LEARN_B);
    const uint8_t heat = x[0];
    x[0] = DEN_HEAT_MAX + 1;
    ckptSeal(buf, n - CKPT_CRC, DEN_MAGIC, DEN_VERSION, 1);
    ck(!denDecode(buf, n, out), "a Heat past the last is refused");
    x[0] = heat;
    const uint8_t hearts = gDen.hearts;
    gDen.hearts = DEN_HEARTS;
    n = denEncode(gDen, buf, sizeof(buf), 1);
    ck(!denDecode(buf, n, out), "four hearts at Heat 8 are refused");
    gDen.hearts = hearts;
    n = denEncode(gDen, buf, sizeof(buf), 1);
    ck(denDecode(buf, n, out), "(and the record put back decodes again)");
    ck(!denDecode(buf, n - 5, out), "a record cut off mid-block is refused");
    // a phase-6 record (no meta block) reads as Heat 0 with every unlock, uncounted
    gDen.phase = DR_MAP;
    gDen.fight = DenFight();
    gDen.heat = 0;
    gDen.hearts = 2;
    n = denEncode(gDen, buf, sizeof(buf), 1);
    ckptSeal(buf, n - CKPT_CRC - (DEN_META_B + DEN_LEARN_B), DEN_MAGIC, 4, 1);
    ck(denDecode(buf, n - (DEN_META_B + DEN_LEARN_B), out) && out.heat == 0 && out.rank == DEN_RANK_ALL && out.runNo == 0 &&
       !out.daily && out.phase == DR_MAP, "a record from before Heat reads as Heat 0 with every unlock, uncounted");
    endRun();

    // the meta record
    DenMeta m;
    m.xp = 777; m.started = 9; m.logged = 8; m.runs = 8; m.wins = 3; m.heatWon = 0x7;
    m.typeClears = 1u << T_WATER; m.alphas = 5; m.bosses = 11; m.bestHit = 321; m.bestHitDex = 6;
    m.bestHitMv = 1; m.deepest = 27; m.dailyBest = 14; m.diveDay = DAY; m.diveDepth = 9; m.diveWon = true;
    static uint8_t mb[DEN_META_CAP];
    const uint16_t mn = denMetaEncode(m, mb, sizeof(mb), 1);
    DenMeta mo;
    ck(mn && denMetaDecode(mb, mn, mo) &&
       (mo.xp == m.xp && mo.started == m.started && mo.logged == m.logged && mo.runs == m.runs && mo.wins == m.wins &&
        mo.heatWon == m.heatWon && mo.typeClears == m.typeClears && mo.alphas == m.alphas && mo.bosses == m.bosses &&
        mo.bestHit == m.bestHit && mo.bestHitDex == m.bestHitDex && mo.bestHitMv == m.bestHitMv &&
        mo.deepest == m.deepest && mo.dailyBest == m.dailyBest && mo.diveDay == m.diveDay &&
        mo.diveDepth == m.diveDepth && mo.diveWon == m.diveWon),
       "the meta record keeps every field");
    m.wins = 9;
    const uint16_t bn = denMetaEncode(m, mb, sizeof(mb), 1);
    ck(!denMetaDecode(mb, bn, mo), "a meta record with more wins than runs is refused");
    // it survives a restart through the real store
    setMeta(555, 0x3);
    gDenMeta = DenMeta();
    denRunBegin();
    ck(gDenMeta.xp == 555 && gDenMeta.heatWon == 0x3, "the meta record is read back at start-up");
  }

  printf("%s\n", bad ? "denheat_test: FAILED" : "denheat_test: all passed");
  return bad ? 1 : 0;
}
