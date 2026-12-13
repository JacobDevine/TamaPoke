// den_sim (android/ROGUELIKE_PLAN.md section 8, build-order phase 4): plays
// whole Deep Den runs headless with two policies and reports how they fare.
// From phase 4 on every balance change is MEASURED here, not hoped for.
//
//  - SPAM is the playtest's complaint: the move that would hit hardest if
//    STALE did not exist, every turn (it still has to wait out cooldowns).
//  - GREEDY slams its hardest-hitting ready move (type chart, STAB and STALE
//    included) every turn, never GUARDs, never SWAPs by choice, walks the
//    first open node, recruits while there is room, and buys whatever it can.
//    SPAM and GREEDY share everything outside the fight.
//  - READER reads the foe's intent: it swaps a creature that would be knocked
//    out for one that would not, GUARDs a heavy hit it cannot dodge, breaks
//    shields with super-effective moves (above all while a boss charges its
//    MAX move, bracing when they cannot fall in time), avoids STALE when it costs, sets up
//    when the foe's next move is light, and picks nodes, drafts and wares
//    for what the team needs.
//
// The difference between the two IS the test that the fight rewards
// thinking: if the greedy bot won as often, the fight would still be solved.
// The absolute rates are printed, not pinned beyond a broad band: they are a
// bot's, not a player's, and they will move with every balance change.
//
// DEN_SIM_RUNS sets the runs per policy (default 240). For tuning:
// DEN_SIM_TRACE=<n> [DEN_SIM_POLICY=0|1|2] prints run n's fights blow by blow,
// DEN_SIM_LOSSES=1 lists every plain fight that cost a heart, DEN_SIM_RANKS=1
// plays Heat 0 at every explorer rank, and DEN_SIM_HEAT_RUNS sets the runs a
// Heat (default 120).
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_denrun.h"
#include "fork_denloot.h"
#include "battle.h"
#include "pet.h"
#include "moves.h"
#include "types.h"
#include <cstdio>
#include <cstdlib>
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
static uint32_t stuck = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

enum { SPAM, GREEDY, READER, POLICIES };
static const char *const NAME[POLICIES] = { "spam", "greedy", "reader" };

// --- what a move is worth ---------------------------------------------------

// The mean hit of team slot `slot` on the foe, as this fight would land it
// (`blind`: as if STALE did not exist -- the playtest's "slam one move").
static uint32_t hitOf(const DenFight &f, uint8_t slot, bool blind = false) {
  const DenMon &m = f.team[f.active];
  const uint8_t mv = m.mon.charging ? m.mon.charging : m.mon.moves[slot];
  if (!mv || mv >= MOVE_COUNT || MOVE_TBL[mv].cat == MC_STATUS) return 0;
  const uint32_t d = battleDamage(m.mon, f.foe.mon, mv, false, 236);
  const uint32_t acc = MOVE_TBL[mv].acc ? MOVE_TBL[mv].acc : 100;
  // a wind-up or a recharge costs a turn: half the value
  const uint8_t ef = MOVE_TBL[mv].effect;
  const uint32_t turns = (ef == EF_CHARGE || ef == EF_RECHARGE) && !m.mon.charging ? 2 : 1;
  return d * (blind ? 100 : denMovePct(f, slot)) / 100 * acc / 100 / turns;
}

static bool setupMove(uint8_t mv) {
  if (!mv || mv >= MOVE_COUNT) return false;
  const MoveEntry &e = MOVE_TBL[mv];
  return e.cat == MC_STATUS && e.effect == EF_STAGE && e.target == TG_SELF && e.stages > 0;
}

static uint8_t greedyMove(const DenFight &f, bool blind = false) {
  int best = -1;
  uint32_t bv = 0;
  for (uint8_t s = 0; s < MOVE_SLOTS; s++) {
    if (!denCanMove(f, s)) continue;
    const uint32_t v = hitOf(f, s, blind);
    if (best < 0 || v > bv) { best = s; bv = v; }
  }
  return best < 0 ? 0 : (uint8_t)best;
}

// --- the fight -------------------------------------------------------------

static bool fightGreedy(DenTurn &t, bool blind) {
  const DenFight &f = gDen.fight;
  if (f.state == DEN_REPLACE) {
    for (uint8_t i = 0; i < DEN_TEAM; i++)
      if (denCanSwap(f, i)) return denRunAct(DEN_ACT_SWAP, i, t);
    return false;
  }
  return denRunAct(DEN_ACT_MOVE, greedyMove(f, blind), t);
}

// The bench creature best placed to take the foe's intended move: the
// lowest threat word, then the most HP left.
static int bestIncoming(const DenFight &f, uint8_t maxThreat) {
  int best = -1;
  uint32_t score = 0;
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    if (!denCanSwap(f, i)) continue;
    const uint8_t th = denThreatFor(f, i);
    if (th > maxThreat) continue;
    const Combatant &c = f.team[i].mon;
    const uint32_t s = (uint32_t)(3 - th) * 1000 + (uint32_t)c.hp * 999 / (c.maxHp ? c.maxHp : 1);
    if (best < 0 || s > score) { best = i; score = s; }
  }
  return best;
}

static bool fightReader(DenTurn &t) {
  const DenFight &f = gDen.fight;
  if (f.state == DEN_REPLACE) {
    const int i = bestIncoming(f, THREAT_KO);
    return i >= 0 && denRunAct(DEN_ACT_SWAP, (uint8_t)i, t);
  }
  const DenMon &m = f.team[f.active];
  const RaidIntent &in = f.foe.intent[0];
  const bool attacking = in.kind == INTENT_MOVE && in.mv && MOVE_TBL[in.mv].cat != MC_STATUS;
  const uint8_t threat = attacking ? denThreatFor(f, f.active) : THREAT_LIGHT;
  if (!denLocked(f) && denCharging(f)) {
    // A MAX move is coming for the whole team: swapping only moves who is
    // active, so break the shields; on the last turn, if they cannot fall
    // in time and it would knock the active one out, brace instead.
    uint8_t most = 0;
    for (uint8_t s = 0; s < MOVE_SLOTS; s++) {
      const uint8_t mv = m.mon.moves[s];
      if (!denCanMove(f, s) || !mv || mv >= MOVE_COUNT || MOVE_TBL[mv].cat == MC_STATUS) continue;
      const bool stale = raidStaleFor(m.lastMv, m.streak, mv) < 100;
      const uint8_t n = raidShieldBreak(battleEffVs(MOVE_TBL[mv].type, f.foe.mon), stale);
      most = n > most ? n : most;
    }
    if (in.kind == INTENT_MAX && most < f.foe.shields && denMaxThreatFor(f, f.active) == THREAT_KO &&
        denCanGuard(f))
      return denRunAct(DEN_ACT_GUARD, 0, t);
  } else if (!denLocked(f)) {
    // can it finish the foe first? then there is nothing to dodge
    const uint8_t g = greedyMove(f);
    const bool faster = battleSpeed(m.mon) > battleSpeed(f.foe.mon);
    const bool finishes = !f.foe.shields && faster && hitOf(f, g) >= f.foe.mon.hp;
    if (!finishes && threat == THREAT_KO) {
      // only into a creature the move barely scratches: a swap into a HEAVY
      // hit just moves the damage, and hands the foe a free turn
      const int i = bestIncoming(f, THREAT_LIGHT);
      if (i >= 0) return denRunAct(DEN_ACT_SWAP, (uint8_t)i, t);
      if (denCanGuard(f)) return denRunAct(DEN_ACT_GUARD, 0, t);
    }
    if (!finishes && threat == THREAT_HEAVY && denCanGuard(f) && m.mon.hp * 2 < m.mon.maxHp)
      return denRunAct(DEN_ACT_GUARD, 0, t);
    // set up while the foe's next move is light and it is healthy
    if (threat == THREAT_LIGHT && !f.foe.exposed && m.mon.hp * 10 > m.mon.maxHp * 7)
      for (uint8_t s = 0; s < MOVE_SLOTS; s++) {
        const uint8_t mv = m.mon.moves[s];
        if (!setupMove(mv) || !denCanMove(f, s)) continue;
        const MoveEntry &e = MOVE_TBL[mv];
        int8_t worst = 6;
        for (uint8_t k = 0; k < SI_COUNT; k++)
          if (e.statMask & (1u << k)) worst = m.mon.stage[k] < worst ? m.mon.stage[k] : worst;
        if (worst < 2) return denRunAct(DEN_ACT_MOVE, s, t);
      }
  }
  // the move: the most damage, and against shields a super-effective one
  // (breaks two) unless STALE caps it
  int best = -1;
  uint32_t bv = 0;
  for (uint8_t s = 0; s < MOVE_SLOTS; s++) {
    if (!denCanMove(f, s)) continue;
    uint32_t v = hitOf(f, s);
    const uint8_t mv = m.mon.charging ? m.mon.charging : m.mon.moves[s];
    if (f.foe.shields && v && mv && mv < MOVE_COUNT) {
      const bool stale = raidStaleFor(m.lastMv, m.streak, mv) < 100;
      const uint8_t n = raidShieldBreak(battleEffVs(MOVE_TBL[mv].type, f.foe.mon), stale);
      v = n * 100000u + v;   // breaking the shields comes first
    }
    if (best < 0 || v > bv) { best = s; bv = v; }
  }
  return denRunAct(DEN_ACT_MOVE, best < 0 ? 0 : (uint8_t)best, t);
}

// --- between fights ----------------------------------------------------------

static uint32_t teamHpPct(const DenRun &r) {
  uint32_t hp = 0, max = 0;
  for (const DenMember &t : r.team)
    if (t.present()) { hp += t.c.hp; max += t.c.maxHp; }
  return max ? hp * 100 / max : 0;
}

static uint8_t weakestSlot(const DenMember &t) {
  uint8_t s = 0, p = 255;
  for (uint8_t i = 0; i < MOVE_SLOTS; i++) {
    const uint8_t mv = t.c.moves[i];
    const uint8_t pw = !mv ? 0 : MOVE_TBL[mv].cat == MC_STATUS ? 30 : MOVE_TBL[mv].power;
    if (pw < p) { p = pw; s = i; }
  }
  return s;
}

// Who learns a drafted / bought move: the member for whom it is a STAB
// upgrade over its weakest move, or none.
static bool bestLearner(const DenRun &r, uint8_t mv, uint8_t &who, uint8_t &slot) {
  if (!mv || mv >= MOVE_COUNT) return false;
  const MoveEntry &e = MOVE_TBL[mv];
  int gain = 0;
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    const DenMember &t = r.team[i];
    if (!denCanTeach(r, i, mv)) continue;   // knows it, or cannot learn it
    const uint8_t s = weakestSlot(t);
    const uint8_t old = t.c.moves[s];
    const int oldPw = !old ? 0 : MOVE_TBL[old].cat == MC_STATUS ? 30 : MOVE_TBL[old].power;
    const bool stab = DEX_TBL[t.m.dex].type1 == e.type || DEX_TBL[t.m.dex].type2 == e.type;
    const int newPw = e.cat == MC_STATUS ? 35 : e.power * (stab ? 3 : 2) / 2;
    const int g = newPw - oldPw * 3 / 2;
    if (g > gain) { gain = g; who = i; slot = s; }
  }
  return gain > 0;
}

// A level up's move waiting: take it over the weakest move when it is an
// upgrade (bestLearner()'s sum, for that one member), or let it go. Both bots
// answer it, as a player has to before anything else.
static bool learnStep() {
  const DenLearn *q = denLearnNext();
  if (!q) return false;
  const DenMember &t = gDen.team[q->who];
  const MoveEntry &e = MOVE_TBL[q->mv];
  const uint8_t s = weakestSlot(t);
  const uint8_t old = t.c.moves[s];
  const int oldPw = !old ? 0 : MOVE_TBL[old].cat == MC_STATUS ? 30 : MOVE_TBL[old].power;
  const bool stab = DEX_TBL[t.m.dex].type1 == e.type || DEX_TBL[t.m.dex].type2 == e.type;
  const int newPw = e.cat == MC_STATUS ? 35 : e.power * (stab ? 3 : 2) / 2;
  return denLearnAnswer(newPw > oldPw * 3 / 2 ? s : DEN_LEARN_SKIP);
}

static bool stepGreedy(DenTurn &t, bool blind) {
  DenRun &r = gDen;
  if (r.phase != DR_FIGHT && learnStep()) return true;
  switch (r.phase) {
    case DR_PARTNER: return denPickPartner(0);
    case DR_MAP:
      for (uint8_t c = 0; c < DEN_COLS; c++)
        if ((denChoices(r) >> c) & 1) return denGo(c);
      return false;
    case DR_FIGHT: return fightGreedy(t, blind);
    case DR_SPOILS: {
      const uint8_t n = denTeamCount(r);
      if (n < DEN_TEAM) return denTake(0, n);
      for (uint8_t i = 0; i < DEN_CARDS; i++)
        if (r.card[i].kind == DC_CHARM && denTake(i)) return true;
      return denSkip();
    }
    case DR_CAMP:
      for (uint8_t i = 0; i < DEN_TEAM; i++)
        if (denCanEvolve(r.team[i])) return denCamp(DEN_CAMP_EVOLVE, i, 0);
      return denCamp(DEN_CAMP_REST);
    case DR_MART:
      for (uint8_t i = 0; i < DEN_WARES; i++)
        if (denWareUsable(r, i, 0, MOVE_SLOTS - 1) && r.dust >= denWareCost(r, i))
          return denBuy(i, 0, MOVE_SLOTS - 1);
      return denLeave();
    case DR_EVENT:   // the first option it may take: the boldest, as the table lists them
      for (uint8_t i = 0; i < DEN_OPTIONS; i++)
        if (denOptionOpen(r, i, 0)) return denChoose(i, 0);
      return false;
    default: return false;
  }
}

// The reader at an event: a TEAM ONLY option whenever it has one (they are
// the reward for the team it built); a fight when the team is healthy and
// more than one; the spring's full heal when hurt or someone is down; a wish
// with hearts to spare; never Meowth's coin (it pays nothing on average).
static bool eventReader(const DenRun &r) {
  const DenStory &s = DEN_STORIES[r.story];
  const uint32_t hp = teamHpPct(r);
  bool down = false;
  for (const DenMember &m : r.team) down |= m.present() && !m.c.hp;
  int best = -1, bs = -1000;
  for (uint8_t i = 0; i < s.options; i++) {
    const uint8_t n = denCharmCount(r);
    if (!denOptionOpen(r, i, n ? (uint8_t)(n - 1) : 0)) continue;
    const DenOption &o = s.opt[i];
    int v = 0;
    switch (o.outcome) {
      case EO_LIFT: case EO_GIFT: case EO_BET_SURE: v = 100; break;
      case EO_BATHE: v = o.param ? 100 : (hp < 50 || down ? 60 : -10); break;
      case EO_FIGHT: v = hp > 70 && denTeamCount(r) >= 2 ? 40 : -20; break;
      case EO_SNATCH: v = hp > 85 && denTeamCount(r) >= 2 ? 30 : -30; break;
      case EO_WISH: v = r.hearts >= 3 ? 50 : -50; break;
      case EO_SOAK: v = 20; break;
      case EO_BET: v = -5; break;
      default: v = 0; break;
    }
    if (v > bs) { bs = v; best = i; }
  }
  if (best < 0) return false;
  const uint8_t n = denCharmCount(r);
  return denChoose((uint8_t)best, n ? (uint8_t)(n - 1) : 0);   // a bath washes the newest charm away
}

static bool stepReader(DenTurn &t) {
  DenRun &r = gDen;
  if (r.phase != DR_FIGHT && learnStep()) return true;
  switch (r.phase) {
    case DR_PARTNER: return denPickPartner(0);
    case DR_MAP: {
      const uint8_t ch = denChoices(r);
      const uint8_t next = r.floor == DEN_AT_ENTRANCE ? 0 : (uint8_t)(r.floor + 1);
      if (next >= DEN_FLOORS) return denGo(0);
      const uint32_t hp = teamHpPct(r);
      int best = -1, bs = -1000;
      for (uint8_t c = 0; c < DEN_COLS; c++) {
        if (!((ch >> c) & 1)) continue;
        int s = 0;
        switch (r.map[next][c].kind) {
          case DN_CAMP: s = hp < 60 ? 50 : 5; break;
          case DN_MART: s = r.dust >= 60 ? 40 : 0; break;
          case DN_ALPHA: s = hp > 75 && denTeamCount(r) >= 2 ? 30 : -20; break;
          case DN_EVENT: s = 25; break;
          default: s = 20; break;
        }
        if (s > bs) { bs = s; best = c; }
      }
      return denGo((uint8_t)best);
    }
    case DR_FIGHT: return fightReader(t);
    case DR_SPOILS: {
      const uint8_t n = denTeamCount(r);
      if (n < DEN_TEAM) return denTake(0, n);
      for (uint8_t i = 0; i < DEN_CARDS; i++)
        if (r.card[i].kind == DC_CHARM && denTake(i)) return true;
      for (uint8_t i = 0; i < DEN_CARDS; i++) {
        uint8_t who = 0, slot = 0;
        if (r.card[i].kind == DC_MOVE && bestLearner(r, (uint8_t)r.card[i].id, who, slot)) return denTake(i, who, slot);
      }
      // swap the weakest creature for a recruit well above it
      uint8_t lo = 0;
      for (uint8_t i = 1; i < n; i++)
        if (r.team[i].c.level < r.team[lo].c.level) lo = i;
      if (r.foeLevel >= r.team[lo].c.level + 4) return denTake(0, lo);
      return denSkip();
    }
    case DR_CAMP:
      for (uint8_t i = 0; i < DEN_TEAM; i++)
        if (denCanEvolve(r.team[i])) return denCamp(DEN_CAMP_EVOLVE, i, 0);
      if (teamHpPct(r) < 85) return denCamp(DEN_CAMP_REST);
      for (uint8_t i = 0; i < DEN_TEAM; i++) {
        uint8_t opts[DEN_TUTOR_MAX];
        const uint8_t k = denTutorOptions(r.team[i], opts, DEN_TUTOR_MAX);
        for (uint8_t o = 0; o < k; o++) {
          uint8_t who = 0, slot = 0;
          if (bestLearner(r, opts[o], who, slot) && who == i) return denCamp(DEN_CAMP_TUTOR, i, o, slot);
        }
      }
      return denCamp(DEN_CAMP_DIG);
    case DR_MART: {
      // a heart, a charm, a potion on the most hurt, a candy on the lowest level, a disc
      if (r.hearts < denHeartsMax(r) && r.dust >= denWareCost(r, 1) && denBuy(1)) return true;
      for (uint8_t i : { 0, 5 })
        if (denWareUsable(r, i, 0, 0) && r.dust >= denWareCost(r, i)) return denBuy(i);
      uint8_t hurt = 0, low = 0;
      for (uint8_t i = 1; i < denTeamCount(r); i++) {
        if (r.team[i].c.hp * 100 / r.team[i].c.maxHp < r.team[hurt].c.hp * 100 / r.team[hurt].c.maxHp && r.team[i].c.hp)
          hurt = i;
        if (r.team[i].c.level < r.team[low].c.level) low = i;
      }
      if (denWareUsable(r, 4, hurt, 0) && r.team[hurt].c.hp * 2 < r.team[hurt].c.maxHp &&
          r.dust >= denWareCost(r, 4))
        return denBuy(4, hurt);
      if (denWareUsable(r, 3, low, 0) && r.dust >= denWareCost(r, 3)) return denBuy(3, low);
      uint8_t who = 0, slot = 0;
      if (r.ware[2].kind == DW_DISC && bestLearner(r, (uint8_t)r.ware[2].id, who, slot) &&
          denWareUsable(r, 2, who, slot) && r.dust >= denWareCost(r, 2))
        return denBuy(2, who, slot);
      return denLeave();
    }
    case DR_EVENT: return eventReader(r);
    default: return false;
  }
}

struct Tally {
  uint32_t runs = 0, wins = 0, layers = 0, fights = 0, turns = 0, guards = 0, swaps = 0, hearts = 0;
  uint32_t charms = 0, dust = 0, reachedBoss[DEN_LAYERS] = {};
  uint32_t lostAt[4] = {};   // hearts lost in a plain fight, an alpha, a boss, Kecleon
  uint32_t bossWins[DEN_LAYERS] = {};
  uint32_t phases = 0, cancels = 0, maxes = 0, maxKos = 0;   // boss charges begun, broken, landed
};

// `rank`: the explorer rank the run starts at (its unlocks); `heat` its Heat.
// Both are pinned for every run, or the sim's own XP would open more as it
// went and drift its numbers.
static void play(int policy, uint32_t seed, Tally &tl, uint8_t heat = 0, uint8_t rank = DEN_RANK_ALL) {
  gDenMeta.xp = DEN_RANK_TBL[rank].xp;
  gDenMeta.heatWon = 0x7FF;
  denStart(1000 + seed, seed, heat);
  DenRun &r = gDen;
  uint8_t deepest = 0;
  bool reached[DEN_LAYERS] = {};
  for (int k = 0; k < 6000 && r.phase != DR_OVER; k++) {
    DenTurn t;
    t.n = 0;
    const bool fight = r.phase == DR_FIGHT;
    if (fight && r.floor == DEN_FLOORS && !reached[r.layer]) {
      reached[r.layer] = true;
      tl.reachedBoss[r.layer]++;
    }
    const uint8_t phBefore = r.phase;
    const uint8_t heartsBefore = r.hearts;
    const uint8_t where = r.floor >= DEN_FLOORS ? 2 : r.floor == DEN_AT_ENTRANCE ? 0 :
                          r.map[r.floor][r.col].kind == DN_ALPHA || r.map[r.floor][r.col].kind == DN_EVENT ? 1 :
                          r.map[r.floor][r.col].kind == DN_MART ? 3 : 0;
    const uint8_t layerBefore = r.layer;
    const bool ok = policy == READER ? stepReader(t) : stepGreedy(t, policy == SPAM);
    if (getenv("DEN_SIM_TRACE") && seed == (uint32_t)atoi(getenv("DEN_SIM_TRACE")) * 7919 &&
        policy == (getenv("DEN_SIM_POLICY") ? atoi(getenv("DEN_SIM_POLICY")) : READER)) {
      if (phBefore != DR_FIGHT && r.phase == DR_FIGHT) {
        printf("TRACE L%u F%u hearts %u  foe %s L%u hp %u |", r.layer, r.floor, r.hearts, DEX_TBL[r.foe.dex].name,
               r.foeLevel, r.fight.foe.mon.maxHp);
        for (const DenMember &m : r.team)
          if (m.present()) printf(" %s L%u %u/%u", DEX_TBL[m.m.dex].name, m.c.level, m.c.hp, m.c.maxHp);
        printf("\n");
      }
      if (phBefore == DR_FIGHT)
        for (uint8_t i = 0; i < t.n; i++) {
          const DenEvent &e = t.ev[i];
          printf("   %s %s %s dmg %u  hp me %u foe %u%s%s\n", e.mine ? "me " : "foe", e.guard ? "GUARD" : e.swapIn ? "SWAP" : "",
                 e.log.move < MOVE_COUNT ? MOVE_TBL[e.log.move].name : "?", e.log.damage, e.myHp, e.foeHp,
                 e.log.missed ? " miss" : "", e.log.skipped ? " skip" : "");
        }
      if (phBefore == DR_FIGHT && r.phase != DR_FIGHT) printf("TRACE -> phase %u hearts %u\n", r.phase, r.hearts);
    }
    if (!ok) {
      printf("      %s stuck in phase %u (seed %u)\n", NAME[policy], r.phase, seed);
      if (r.phase == DR_FIGHT) {
        const DenFight &f = r.fight;
        printf("        state %u active %u locked %d foe %s hp %u\n", f.state, f.active, denLocked(f),
               DEX_TBL[f.foe.mon.dex].name, f.foe.mon.hp);
        for (uint8_t i = 0; i < DEN_TEAM; i++) {
          const DenMon &m = f.team[i];
          if (!m.present()) continue;
          printf("        %u %s hp %u chg %u rech %d moves", i, DEX_TBL[m.mon.dex].name, m.mon.hp, m.mon.charging, m.mon.recharge);
          for (uint8_t k = 0; k < MOVE_SLOTS; k++) printf(" %u(cd%u,can%d)", m.mon.moves[k], m.cool[k], denCanMove(f, k));
          printf("\n");
        }
      }
      stuck++;
      break;
    }
    if (fight) {
      tl.turns++;
      bool landed = false;
      for (uint8_t i = 0; i < t.n; i++) {
        const DenEvent &e = t.ev[i];
        tl.guards += e.mine && e.guard;
        tl.swaps += e.mine && e.swapIn;
        tl.phases += e.phase;
        tl.cancels += e.cancelled;
        tl.maxKos += e.maxHit && e.log.targetFainted;
        landed |= e.maxHit;
      }
      tl.maxes += landed;
    }
    if (fight && r.hearts < heartsBefore) tl.lostAt[where] += heartsBefore - r.hearts;   // a boss gives one back
    if (getenv("DEN_SIM_LOSSES") && fight && where == 0 && heartsBefore != r.hearts) {
      const DenFight &f = r.phase == DR_FIGHT ? r.fight : r.fight;
      printf("LOSS seed#%u %s L%u F%u foe %s L%u (%u/%u) | ", seed / 7919, NAME[policy], r.layer, r.floor, DEX_TBL[r.foe.dex].name, r.foeLevel,
             f.foe.mon.hp, f.foe.mon.maxHp);
      for (const DenMember &m : r.team)
        if (m.present()) printf("%s L%u ", DEX_TBL[m.m.dex].name, m.c.level);
      printf("\n");
    }
    if (fight && where == 2 && (r.phase == DR_SPOILS || (r.phase == DR_OVER && r.won))) tl.bossWins[layerBefore]++;
    if (r.layer > deepest) deepest = r.layer;
  }
  tl.runs++;
  tl.wins += r.won ? 1 : 0;
  tl.layers += deepest + 1;
  tl.fights += r.fightsWon;
  tl.hearts += denHeartsMax(r) - r.hearts;
  tl.charms += denCharmCount(r);
  tl.dust += r.dust;
  denForfeit();
  denFinish();
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  denRunBegin();
  const char *env = getenv("DEN_SIM_RUNS");
  const uint32_t RUNS = env && atoi(env) > 0 ? (uint32_t)atoi(env) : 240;

  Tally tl[POLICIES];
  for (int p = 0; p < POLICIES; p++)
    for (uint32_t s = 1; s <= RUNS; s++) {
      randomSeed(s * 31 + p);
      play(p, s * 7919, tl[p]);
    }

  printf("      %u runs a policy, Heat 0, every explorer unlock\n", RUNS);
  printf("      policy  win%%  boss1 boss2 boss3  layers  fights  turns/fight  guards  swaps  hearts lost  charms\n");
  double win[POLICIES];
  for (int p = 0; p < POLICIES; p++) {
    const Tally &t = tl[p];
    win[p] = 100.0 * t.wins / t.runs;
    printf("      %-6s  %4.1f  %4.0f%% %4.0f%% %4.0f%%  %6.2f  %6.1f  %11.1f  %6.1f %6.1f  %11.2f  %6.2f\n", NAME[p],
           win[p], 100.0 * t.reachedBoss[0] / t.runs, 100.0 * t.reachedBoss[1] / t.runs,
           100.0 * t.reachedBoss[2] / t.runs, (double)t.layers / t.runs, (double)t.fights / t.runs,
           t.fights ? (double)t.turns / t.fights : 0.0, (double)t.guards / t.runs, (double)t.swaps / t.runs,
           (double)t.hearts / t.runs, (double)t.charms / t.runs);
  }
  for (int p = 0; p < POLICIES; p++)
    printf("      %-6s  hearts lost: %.2f fights, %.2f alphas, %.2f bosses, %.2f Kecleon; bosses beaten %u/%u/%u\n",
           NAME[p], (double)tl[p].lostAt[0] / tl[p].runs, (double)tl[p].lostAt[1] / tl[p].runs,
           (double)tl[p].lostAt[2] / tl[p].runs, (double)tl[p].lostAt[3] / tl[p].runs, tl[p].bossWins[0],
           tl[p].bossWins[1], tl[p].bossWins[2]);
  for (int p = 0; p < POLICIES; p++)
    printf("      %-6s  boss phases %.2f a run: %.2f charges broken, %.2f MAX moves landed, %.2f knockouts by them\n",
           NAME[p], (double)tl[p].phases / tl[p].runs, (double)tl[p].cancels / tl[p].runs,
           (double)tl[p].maxes / tl[p].runs, (double)tl[p].maxKos / tl[p].runs);
  // --- the Heat ladder (phase 7): the reader at every Heat, and at Heat 0
  // with a new player's explorer rank ---
  const char *henv = getenv("DEN_SIM_HEAT_RUNS");
  const uint32_t HRUNS = henv && atoi(henv) > 0 ? (uint32_t)atoi(henv) : 120;
  double heatWin[DEN_HEAT_MAX + 1];
  printf("      the reader up the Heat ladder, %u runs a Heat:\n", HRUNS);
  for (uint8_t h = 0; h <= DEN_HEAT_MAX; h++) {
    Tally t;
    for (uint32_t s = 1; s <= HRUNS; s++) {
      randomSeed(s * 31 + 7 + h);
      play(READER, s * 7919 + 13 * h, t, h);
    }
    heatWin[h] = 100.0 * t.wins / t.runs;
    printf("      heat %2u  win %5.1f%%  boss1 %3.0f%% boss2 %3.0f%% boss3 %3.0f%%  hearts lost %.2f\n", h, heatWin[h],
           100.0 * t.reachedBoss[0] / t.runs, 100.0 * t.reachedBoss[1] / t.runs, 100.0 * t.reachedBoss[2] / t.runs,
           (double)t.hearts / t.runs);
  }
  Tally novice;
  for (uint32_t s = 1; s <= HRUNS; s++) {
    randomSeed(s * 31 + 7);
    play(READER, s * 7919 + 13 * 0, novice, 0, 0);
  }
  const double noviceWin = 100.0 * novice.wins / novice.runs;
  // DEN_SIM_RANKS=1: the reader at Heat 0 at every explorer rank, to see
  // what each unlock does to the odds.
  if (getenv("DEN_SIM_RANKS"))
    for (uint8_t k = 0; k < DEN_RANKS; k++) {
      Tally t;
      for (uint32_t s = 1; s <= HRUNS; s++) {
        randomSeed(s * 31 + 7);
        play(READER, s * 7919, t, 0, k);
      }
      printf("      rank %u  win %5.1f%%\n", k + 1, 100.0 * t.wins / t.runs);
    }
  printf("      heat  0 at explorer rank 1 (a new player's unlocks): win %.1f%%\n", noviceWin);

  ck(!stuck, "no run ever reached a step with no legal action");
  ck(tl[READER].guards > 0 && tl[READER].swaps > 0, "the reader really guards and swaps");
  ck(tl[READER].cancels > 0 && tl[READER].maxes > 0 && tl[READER].maxKos > 0,
     "boss charges are really broken in some fights and land (and knock out) in others");
  ck(tl[GREEDY].guards == 0 && tl[SPAM].guards == 0, "...and the other two never guard");
  ck(win[GREEDY] >= win[SPAM], "minding STALE never loses to ignoring it");
  ck(win[READER] >= win[GREEDY] + 25, "reading the intents wins clearly more often than slamming the biggest move");
  ck(win[READER] >= 40 && win[READER] <= 85, "Heat 0 is beatable and not a formality, for a careful bot");
  ck(win[GREEDY] <= 40, "...and not for a bot that only slams");
  // The ladder: each band of Heat is harder than the one below it, and the
  // top is a real wall. Bands, not single steps: one rule alone moves the
  // rate by less than 120 runs can resolve.
  const double low = (heatWin[0] + heatWin[1] + heatWin[2]) / 3, mid = (heatWin[4] + heatWin[5] + heatWin[6]) / 3,
               high = (heatWin[8] + heatWin[9] + heatWin[10]) / 3;
  ck(low > mid + 10 && mid > high + 5, "the Heat ladder climbs: Heats 4-6 are clearly harder than 0-2, 8-10 than 4-6");
  ck(heatWin[DEN_HEAT_MAX] < 10, "Heat 10 is a wall even for a careful bot");
  ck(heatWin[DEN_HEAT_MAX] < heatWin[0] - 30, "...and far from Heat 0");
  ck(noviceWin >= 30, "a new player's explorer rank still wins Heat 0 often (unlocks are variety, not power)");
  printf("%s\n", bad ? "densim_test: FAILED" : "densim_test: all passed");
  return bad ? 1 : 0;
}
