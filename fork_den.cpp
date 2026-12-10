// The Deep Den's 1v1 fight. See fork_den.h for the rules and
// android/ROGUELIKE_PLAN.md section 5 for why they are these.
#include "fork_den.h"
#include "fork_i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
struct DenCtx {
  DenFight &f;
  DenTurn &out;
  RaidRoll roll;
  uint32_t draw(uint32_t n) {
    if (n <= 1) return 0;
    return roll ? roll(n) % n : (uint32_t)random((long)n);
  }
  DenEvent &next(bool mine, uint8_t who) {
    static DenEvent spill;   // past the cap: still applied, just not narrated
    DenEvent &e = out.n < DEN_EVENTS_MAX ? out.ev[out.n++] : spill;
    e = DenEvent();
    e.mine = mine;
    e.who = who;
    return e;
  }
  void stamp(DenEvent &e) {
    e.myHp = f.team[f.active].mon.hp;
    e.foeHp = f.foe.mon.hp;
    e.shieldsAfter = f.foe.shields;
  }
};

// The foe's own state as it will stand, carried through planned actions the
// way battleAct() would carry it.
struct PlanSt {
  bool rech = false;
  uint8_t chg = 0;
};
}  // namespace

static bool validMove(uint8_t mv) { return mv && mv < MOVE_COUNT; }

static bool monUp(const DenMon &m) { return m.present() && !m.mon.fainted(); }

uint8_t denAlive(const DenFight &f) {
  uint8_t n = 0;
  for (const DenMon &m : f.team) n += monUp(m) ? 1 : 0;
  return n;
}

// --- weather and the boss (phase 6) ---

static bool hasType(const Combatant &c, uint8_t t) { return battleStab(c, t); }

uint8_t denWeatherPct(uint8_t wx, uint8_t type) {
  if (wx == DEN_WX_RAIN) return type == T_WATER ? DEN_WX_UP_PCT : type == T_FIRE ? DEN_WX_DOWN_PCT : 100;
  if (wx == DEN_WX_SUN) return type == T_FIRE ? DEN_WX_UP_PCT : type == T_WATER ? DEN_WX_DOWN_PCT : 100;
  return 100;
}

bool denWeatherHurts(uint8_t wx, const Combatant &c) {
  if (wx == DEN_WX_SAND) return !hasType(c, T_ROCK) && !hasType(c, T_GROUND) && !hasType(c, T_STEEL);
  if (wx == DEN_WX_HAIL) return !hasType(c, T_ICE);
  return false;
}

uint8_t denWeatherFor(const Combatant &c, uint8_t fallback) {
  // its own types in order: a FIRE/ROCK boss brings the sun
  const uint8_t t[2] = { c.typed ? c.type1 : DEX_TBL[c.dex].type1,
                         c.typed ? c.type2 : DEX_TBL[c.dex].type2 };
  for (uint8_t x : t) {
    if (x == T_FIRE) return DEN_WX_SUN;
    if (x == T_WATER) return DEN_WX_RAIN;
    if (x == T_ROCK || x == T_GROUND || x == T_STEEL) return DEN_WX_SAND;
    if (x == T_ICE) return DEN_WX_HAIL;
  }
  return fallback;
}

uint8_t denMaxMove(const Combatant &c) {
  uint8_t best = 0;
  uint32_t bv = 0;
  for (uint8_t mv : c.moves) {
    if (!validMove(mv) || MOVE_TBL[mv].cat == MC_STATUS) continue;
    const MoveEntry &e = MOVE_TBL[mv];
    // a fixed-damage move (SEISMIC TOSS) counts as a middling one
    const uint32_t pw = e.power ? e.power : (e.effect == EF_FIXED_LVL || e.effect == EF_FIXED) ? 60 : 0;
    if (!pw) continue;
    const uint32_t v = pw * (battleStab(c, e.type) ? 3 : 2);
    if (v > bv) { bv = v; best = mv; }
  }
  return best;
}

bool denCharging(const DenFight &f) {
  const uint8_t k = f.foe.intent[0].kind;
  return k == INTENT_WINDUP || k == INTENT_MAX;
}

// --- intents ---

// One action from a state: the wind-up it has to release, the recharge it
// owes, or a fresh choice against the active creature.
static RaidIntent planFrom(const DenFight &f, const PlanSt &st) {
  RaidIntent in;
  if (st.rech) { in.kind = INTENT_RECHARGE; return in; }
  in.kind = INTENT_MOVE;
  if (st.chg) { in.mv = st.chg; return in; }
  in.mv = aiChooseMove(f.foe.mon, f.team[f.active].mon, f.foe.smart);
  return in;
}

// The state after an intent plays out as planned.
static PlanSt after(const RaidIntent &in, PlanSt st) {
  if (in.kind == INTENT_STUNNED) return PlanSt();
  if (in.kind == INTENT_RECHARGE) { st.rech = false; return st; }
  if (in.kind != INTENT_MOVE) return st;
  if (st.chg) { st.chg = 0; return st; }   // the wind-up fires
  const uint8_t ef = validMove(in.mv) ? MOVE_TBL[in.mv].effect : 0;
  if (ef == EF_CHARGE) st.chg = in.mv;
  if (ef == EF_RECHARGE) st.rech = true;
  return st;
}

// A stun pending crosses an intent out: it keeps the move it would have
// used, so the screen can strike it through.
static void crossOut(RaidIntent &a) {
  if (a.kind == INTENT_RECHARGE || a.kind == INTENT_NONE) a.mv = 0;   // a charge keeps its move
  a.kind = INTENT_STUNNED;
}

// Fills whatever of the plan is still open, against the creature now active:
// intent[0] if nothing is promised yet, and an alpha's "then".
static void fillPlan(DenFight &f) {
  DenFoe &k = f.foe;
  if (f.state != DEN_ON || k.mon.fainted() || !monUp(f.team[f.active])) return;
  // A boss's charge overrides whatever it had promised: the phase began.
  if (k.charge == DEN_CHG_PENDING) {
    k.intent[0].kind = INTENT_WINDUP; k.intent[0].mv = k.maxMv;
    k.intent[1].kind = INTENT_MAX; k.intent[1].mv = k.maxMv;
    return;
  }
  if (k.charge == DEN_CHG_WOUND) {
    k.intent[0].kind = INTENT_MAX; k.intent[0].mv = k.maxMv;
    k.intent[1] = planFrom(f, PlanSt());
    return;
  }
  const PlanSt real{ k.mon.recharge, k.mon.charging };
  if (k.intent[0].kind == INTENT_NONE) {
    k.intent[0] = planFrom(f, real);
    if (k.stunned) crossOut(k.intent[0]);
  }
  k.intent[1] = RaidIntent();
  if (k.alpha) k.intent[1] = planFrom(f, k.stunned ? PlanSt() : after(k.intent[0], real));
}

// The end of a turn. An alpha's shown "then" is a promise, so it becomes
// intent[0] unchanged; anything else is chosen afresh by fillPlan(), which
// waits for a knocked-out creature's replacement to know who it aims at.
static void replan(DenFight &f) {
  DenFoe &k = f.foe;
  RaidIntent a = k.alpha ? k.intent[1] : RaidIntent();
  // a charge a BREAK cancelled is no promise any more
  if ((a.kind == INTENT_WINDUP || a.kind == INTENT_MAX) && k.charge == DEN_CHG_NONE) a = RaidIntent();
  if (a.kind != INTENT_NONE && k.stunned) crossOut(a);
  k.intent[0] = a;
  k.intent[1] = RaidIntent();
  fillPlan(f);
}

// --- setup ---

// A creature that knows nothing from the move table (DITTO, the cocoons,
// SMEARGLE) fights with STRUGGLE, as in the games, rather than with no button.
static void struggleIfEmpty(Combatant &c) {
  for (uint8_t m : c.moves)
    if (validMove(m)) return;
  c.moves[0] = MV_STRUGGLE;
}

void denBegin(DenFight &f, const Combatant team[], uint8_t n, const Combatant &foe,
              bool smart, RaidRoll, const DenMods *mods) {
  f = DenFight();
  if (mods) f.mods = *mods;
  const uint16_t guards = DEN_GUARDS + f.mods.guards;
  for (uint8_t i = 0; i < n && i < DEN_TEAM; i++) {
    f.team[i].mon = team[i];
    f.team[i].mon.dmgPct = 100;
    f.team[i].guards = (uint8_t)(guards > DEN_GUARDS_MAX ? DEN_GUARDS_MAX : guards);
    if (f.team[i].present()) struggleIfEmpty(f.team[i].mon);
  }
  f.active = DEN_TEAM;
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    if (monUp(f.team[i])) { f.active = i; break; }
  f.foe.mon = foe;
  f.foe.mon.dmgPct = 100;
  struggleIfEmpty(f.foe.mon);
  f.foe.smart = smart;
  if (f.active == DEN_TEAM) { f.active = 0; f.state = DEN_LOST; return; }
  fillPlan(f);
}

void denMakeAlpha(DenFight &f, uint8_t shields, const uint8_t barrierPct[RAID_BARRIERS_MAX],
                  RaidRoll) {
  DenFoe &k = f.foe;
  k.alpha = true;
  k.shieldsMax = shields;
  for (int i = 0; i < RAID_BARRIERS_MAX; i++) k.barrierPct[i] = barrierPct ? barrierPct[i] : 0;
  for (RaidIntent &in : k.intent) in = RaidIntent();
  fillPlan(f);
}

void denMakeBoss(DenFight &f, uint8_t weather) {
  DenFoe &k = f.foe;
  k.boss = true;
  k.alpha = true;
  k.maxMv = denMaxMove(k.mon);
  k.phaseWx = weather;
  k.charge = DEN_CHG_NONE;
}

// --- what the screen asks ---

bool denLocked(const DenFight &f) {
  const Combatant &c = f.team[f.active].mon;
  return c.charging || c.recharge;
}

bool denCanMove(const DenFight &f, uint8_t slot) {
  if (f.state != DEN_ON || !monUp(f.team[f.active])) return false;
  const DenMon &m = f.team[f.active];
  if (denLocked(f)) return slot < MOVE_SLOTS;   // the turn is forced either way
  return raidReadyFor(m.mon.moves, m.cool, slot);
}

bool denCanGuard(const DenFight &f) {
  return f.state == DEN_ON && monUp(f.team[f.active]) && !denLocked(f) &&
         f.team[f.active].guards > 0;
}

bool denCanSwap(const DenFight &f, uint8_t to) {
  if (to >= DEN_TEAM || to == f.active || !monUp(f.team[to])) return false;
  if (f.state == DEN_REPLACE) return true;
  return f.state == DEN_ON && !denLocked(f);
}

// STALE needs a CHOICE. A creature whose only ready damaging move is this
// one is not punished for using it: a level-12 partner often knows one
// attack, and halving it taught nothing but losing (den_sim's first run).
static uint8_t staleOf(const DenMon &m, uint8_t mv) {
  const uint8_t p = raidStaleFor(m.lastMv, m.streak, mv);
  if (p == 100) return p;
  for (uint8_t s = 0; s < MOVE_SLOTS; s++) {
    const uint8_t o = m.mon.moves[s];
    if (validMove(o) && o != mv && MOVE_TBL[o].cat != MC_STATUS && !m.cool[s]) return p;
  }
  return 100;
}

// Your hit's share of its damage: STALE, EXPOSED and the attacking charms.
// The one place they meet, read by the button (denMovePct) and the hit.
static uint8_t pctFor(const DenFight &f, const DenMon &m, uint8_t mv) {
  uint32_t p = staleOf(m, mv);
  if (f.foe.exposed) p = p * DEN_EXPOSE_PCT / 100;
  if (validMove(mv) && MOVE_TBL[mv].cat != MC_STATUS) {
    const DenMods &d = f.mods;
    const MoveEntry &e = MOVE_TBL[mv];
    if (e.type < TYPE_COUNT) p = p * d.typePct[e.type] / 100;
    p = p * denWeatherPct(f.weather, e.type) / 100;
    p = p * (e.cat == MC_PHYS ? d.physPct : d.specPct) / 100;
    if (battleEffVs(e.type, f.foe.mon) > 100) p = p * d.sePct / 100;
    p = p * d.orbPct / 100;
  }
  return (uint8_t)(p > 255 ? 255 : p);
}

// A hit on team slot `i`: the defensive charms (GUARD is the caller's).
static uint8_t takenFor(const DenFight &f, const DenMon &m, uint8_t mv) {
  if (!validMove(mv) || MOVE_TBL[mv].cat == MC_STATUS) return 100;
  const DenMods &d = f.mods;
  const MoveEntry &e = MOVE_TBL[mv];
  uint32_t p = d.takenPct;
  p = p * denWeatherPct(f.weather, e.type) / 100;
  if (DEX_TBL[m.mon.dex].evolvesTo) p = p * d.evioPct / 100;   // EEVEE's branches too
  if (e.cat == MC_SPEC) p = p * d.specTakenPct / 100;
  if (battleEffVs(e.type, m.mon) > 100) p = p * d.seTakenPct / 100;
  return (uint8_t)(p > 255 ? 255 : p);
}

uint8_t denTakenPct(const DenFight &f, uint8_t i, uint8_t mv) {
  if (i >= DEN_TEAM || !f.team[i].present()) return 100;
  return takenFor(f, f.team[i], mv);
}

uint8_t denMovePct(const DenFight &f, uint8_t slot) {
  const DenMon &m = f.team[f.active];
  if (slot >= MOVE_SLOTS) return 100;
  const uint8_t mv = m.mon.charging ? m.mon.charging : m.mon.moves[slot];
  return pctFor(f, m, mv);
}

uint8_t denStalePct(const DenFight &f, uint8_t slot) {
  const DenMon &m = f.team[f.active];
  if (slot >= MOVE_SLOTS || m.mon.charging) return 100;
  return staleOf(m, m.mon.moves[slot]);
}

// A MAX move's share of its damage on team slot `i`: the defensive charms
// and the weather, then DEN_MAX_PCT. The hit and the threat word both ask.
static uint8_t maxPctFor(const DenFight &f, const DenMon &m) {
  const uint32_t p = (uint32_t)takenFor(f, m, f.foe.maxMv) * DEN_MAX_PCT / 100;
  return (uint8_t)(p > 255 ? 255 : p ? p : 1);
}

uint8_t denMaxThreatFor(const DenFight &f, uint8_t i) {
  if (i >= DEN_TEAM || !f.team[i].present() || !denCharging(f) || !validMove(f.foe.maxMv)) return THREAT_LIGHT;
  return raidThreatOf(f.foe.mon, f.team[i].mon, f.foe.maxMv, maxPctFor(f, f.team[i]));
}

uint8_t denThreatFor(const DenFight &f, uint8_t i) {
  if (i >= DEN_TEAM || !f.team[i].present()) return THREAT_LIGHT;
  if (denCharging(f)) return denMaxThreatFor(f, i);
  const RaidIntent &in = f.foe.intent[0];
  if (in.kind != INTENT_MOVE) return THREAT_LIGHT;
  const uint8_t mv = f.foe.mon.charging ? f.foe.mon.charging : in.mv;
  return raidThreatOf(f.foe.mon, f.team[i].mon, mv, takenFor(f, f.team[i], mv));
}

// --- stat changes ---

uint8_t denStatChips(const Combatant &c, DenChip out[2]) {
  uint8_t n = 0;
  for (uint8_t s = 0; s < SI_COUNT; s++) {
    const int8_t v = c.stage[s];
    if (!v) continue;
    const uint8_t mag = v < 0 ? -v : v;
    // insert by magnitude, keeping the earlier stat on a tie
    uint8_t at = n;
    while (at > 0) {
      const int8_t o = out[at - 1].stage;
      if ((o < 0 ? -o : o) >= mag) break;
      at--;
    }
    if (at >= 2) continue;
    if (n < 2) n++;
    for (uint8_t k = n - 1; k > at; k--) out[k] = out[k - 1];
    out[at].stat = s;
    out[at].stage = v;
  }
  return n;
}

uint16_t denStagePct(int8_t stage) { return stagedStat(100, stage); }

// --- one turn ---

// The foe after anything that lowered its HP: a crossed barrier stops it
// there and raises the shields (the raid's rule, fork_adv.cpp settleBoss()).
// A boss also begins a PHASE there: its weather comes up and it starts to
// charge its MAX move (the next turn powers up, the one after unleashes).
static void settleFoe(DenFight &f, uint16_t hpBefore, DenEvent &e) {
  DenFoe &k = f.foe;
  if (k.barrier >= RAID_BARRIERS_MAX || !k.barrierPct[k.barrier] || !k.shieldsMax) return;
  const uint16_t line = raidBarrierHp(k.mon.maxHp, k.barrierPct[k.barrier]);
  if (hpBefore <= line || k.mon.hp > line) return;
  k.mon.hp = line;
  k.shields = k.shieldsMax;
  k.barrier++;
  e.barrier = true;
  e.log.targetFainted = false;
  if (k.boss) {
    e.phase = true;
    if (k.phaseWx != DEN_WX_NONE) f.weather = k.phaseWx;
    if (validMove(k.maxMv)) k.charge = DEN_CHG_PENDING;
  }
}

// SITRUS BERRY: the first time a creature of yours ends an action at half
// HP or under (and standing), it heals.
static void berry(DenFight &f, DenMon &m, DenEvent &e) {
  if (!f.mods.sitrus || m.sitrusUsed || m.mon.fainted() || m.mon.hp * 2 > m.mon.maxHp) return;
  m.sitrusUsed = true;
  const uint16_t was = m.mon.hp;
  const uint32_t hp = m.mon.hp + (uint32_t)m.mon.maxHp * f.mods.sitrus / 100;
  m.mon.hp = (uint16_t)(hp > m.mon.maxHp ? m.mon.maxHp : hp);
  e.healed += m.mon.hp - was;
}

static void iAttack(DenCtx &x, uint8_t slot) {
  DenFight &f = x.f;
  DenFoe &k = f.foe;
  DenMon &m = f.team[f.active];
  DenEvent &e = x.next(true, f.active);
  const uint8_t mv = slot < MOVE_SLOTS ? m.mon.moves[slot] : 0;
  const uint8_t fires = m.mon.charging ? m.mon.charging : mv;
  const uint8_t pct = pctFor(f, m, fires);
  const bool stale = staleOf(m, fires) < 100;
  const Combatant before = k.mon;
  m.mon.dmgPct = pct;
  battleAct(m.mon, k.mon, mv, e.log);
  m.mon.dmgPct = 100;
  const TurnLog &l = e.log;
  const bool used = !l.skipped && !l.hurtSelf && !l.charged && validMove(l.move);
  if (used) {
    e.dmgPct = pct;
    raidUsedMove(m.mon.moves, m.cool, m.lastMv, m.streak, l.move);
  }
  const bool landed = used && !l.missed && !l.immune && MOVE_TBL[l.move].cat != MC_STATUS;
  if (k.shields) {
    // Nothing gets through a shield; the foe's own state (a wind-up) stays.
    k.mon.hp = before.hp;
    k.mon.ailment = before.ailment;
    k.mon.ailTurns = before.ailTurns;
    k.mon.confuseTurns = before.confuseTurns;
    for (int s = 0; s < SI_COUNT; s++) k.mon.stage[s] = before.stage[s];
    e.log.targetFainted = false;
    e.log.inflicted = AIL_NONE;
    if (landed) {
      // STALE is what caps the break; the +50% of an exposed foe does not.
      uint8_t n = raidShieldBreak(l.effPct, stale);
      if (n > k.shields) n = k.shields;
      k.shields -= n;
      e.shielded = true;
      e.shieldsBroken = n;
      if (!k.shields) {
        e.broke = true;
        k.stunned = true;
        k.exposed = 2;   // this turn's end, then the next turn
        if (k.charge != DEN_CHG_NONE) {   // and the MAX move never comes
          k.charge = DEN_CHG_NONE;
          e.cancelled = true;
        }
      }
    }
  } else {
    settleFoe(f, before.hp, e);
    const DenMods &d = f.mods;
    const uint16_t dealt = before.hp - k.mon.hp;
    if (d.bellDiv && dealt && !m.mon.fainted()) {   // SHELL BELL
      const uint16_t was = m.mon.hp;
      const uint32_t hp = m.mon.hp + (uint32_t)(dealt / d.bellDiv ? dealt / d.bellDiv : 1);
      m.mon.hp = (uint16_t)(hp > m.mon.maxHp ? m.mon.maxHp : hp);
      e.healed += m.mon.hp - was;
    }
  }
  if (landed && f.mods.orbCost && !m.mon.fainted()) {   // LIFE ORB, shields or not
    const uint16_t cost = (uint16_t)((uint32_t)m.mon.maxHp * f.mods.orbCost / 100);
    const uint16_t c = cost ? cost : 1;
    e.charmHurt = c >= m.mon.hp ? m.mon.hp : c;
    m.mon.hp -= e.charmHurt;
  }
  berry(f, m, e);
  x.stamp(e);
}

// The MAX move lands on the whole team, the bench too: never misses, no
// secondary effects, the active creature's GUARD holds. The charge is spent
// and the shields stay up.
static void foeMax(DenCtx &x, bool guarding) {
  DenFight &f = x.f;
  DenFoe &k = f.foe;
  const uint8_t mv = k.maxMv;
  k.charge = DEN_CHG_NONE;
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    DenMon &m = f.team[i];
    if (!monUp(m)) continue;
    DenEvent &e = x.next(false, i);
    e.maxHit = true;
    e.log.move = mv;
    e.log.effPct = battleEffVs(MOVE_TBL[mv].type, m.mon);
    const uint8_t roll = (uint8_t)(217 + x.draw(39));
    uint32_t d = battleDamage(k.mon, m.mon, mv, false, roll);
    if (d) {
      uint32_t pct = maxPctFor(f, m);
      if (guarding && i == f.active) { pct = pct * DEN_GUARD_PCT / 100; e.guarded = true; }
      d = d * pct / 100;
      if (!d) d = 1;
    }
    e.log.immune = !e.log.effPct;
    const uint16_t before = m.mon.hp;
    m.mon.hp = d >= m.mon.hp ? 0 : (uint16_t)(m.mon.hp - d);
    e.log.damage = (uint16_t)(before - m.mon.hp);
    if (f.mods.sash && !m.sashUsed && !m.mon.hp && before == m.mon.maxHp) {
      m.mon.hp = 1;
      m.sashUsed = true;
      e.sash = true;
    }
    e.log.targetFainted = m.mon.fainted();
    berry(f, m, e);
    x.stamp(e);
    e.myHp = m.mon.hp;   // the creature it hit, bench or not
  }
}

static void foeActs(DenCtx &x, bool guarding) {
  DenFight &f = x.f;
  DenFoe &k = f.foe;
  DenMon &m = f.team[f.active];
  if (k.mon.fainted() || !monUp(m)) return;
  const RaidIntent in = k.intent[0];
  if (in.kind == INTENT_MAX && !k.stunned) {   // every creature of yours still standing
    foeMax(x, guarding);
    return;
  }
  DenEvent &e = x.next(false, f.active);
  if (k.stunned) {   // a BREAK: this action is lost, and a wind-up with it
    k.stunned = false;
    k.mon.charging = 0;
    k.mon.recharge = false;
    e.stunned = true;
    e.log.skipped = true;
    e.log.move = in.mv;
    x.stamp(e);
    return;
  }
  if (in.kind == INTENT_WINDUP) {
    e.windup = true;
    e.log.move = in.mv;
    k.charge = DEN_CHG_WOUND;
    x.stamp(e);
    return;
  }
  if (in.kind == INTENT_RECHARGE && !k.mon.recharge) {
    // It planned to recharge after a move that then missed: a lost breath,
    // not a fresh choice it never showed.
    e.log.skipped = true;
    x.stamp(e);
    return;
  }
  const uint8_t mv = in.kind == INTENT_MOVE ? in.mv : 0;
  const uint8_t wound = k.mon.charging;
  const uint16_t hpBefore = k.mon.hp;
  const uint16_t mineBefore = m.mon.hp;
  uint32_t pct = takenFor(f, m, wound ? wound : mv);
  if (guarding) pct = pct * DEN_GUARD_PCT / 100;
  k.mon.dmgPct = (uint8_t)(pct > 255 ? 255 : pct);
  battleAct(k.mon, m.mon, mv, e.log);
  k.mon.dmgPct = 100;
  e.guarded = guarding && e.log.damage && !e.log.hurtSelf;
  // A wind-up lost to sleep, freeze, paralysis or confusion is lost (12m).
  if (wound && (e.log.skipped || e.log.hurtSelf)) k.mon.charging = 0;
  const bool hit = e.log.damage && !e.log.hurtSelf && !e.log.skipped && m.mon.hp < mineBefore;
  // FOCUS SASH: a blow that would have knocked it out from full leaves 1 HP.
  if (hit && f.mods.sash && !m.sashUsed && m.mon.fainted() && mineBefore == m.mon.maxHp) {
    m.mon.hp = 1;
    m.sashUsed = true;
    e.sash = true;
    e.log.targetFainted = false;
  }
  // ROCKY HELMET: a foe that hurts you hurts itself, unless its shields are up.
  if (hit && f.mods.helmetDiv && !k.shields && !k.mon.fainted()) {
    const uint16_t c = k.mon.maxHp / f.mods.helmetDiv;
    const uint16_t before = k.mon.hp;
    e.charmHurt = c ? (c >= k.mon.hp ? k.mon.hp : c) : 1;
    k.mon.hp -= e.charmHurt;
    settleFoe(f, before, e);
  }
  settleFoe(f, hpBefore, e);   // its own recoil may cross a barrier
  berry(f, m, e);
  x.stamp(e);
}

static void swapIn(DenFight &f, uint8_t to) {
  DenMon &out = f.team[f.active];
  out.lastMv = out.streak = 0;   // it comes back fresh
  for (int8_t &s : out.mon.stage) s = 0;
  out.mon.confuseTurns = 0;
  out.mon.charging = 0;
  out.mon.recharge = false;
  f.active = to;
}

bool denAct(DenFight &f, uint8_t kind, uint8_t arg, DenTurn &out, RaidRoll roll) {
  out.n = 0;
  DenCtx x{ f, out, roll };

  if (f.state == DEN_REPLACE) {   // a free swap for the one that went down
    if (kind != DEN_ACT_SWAP || !denCanSwap(f, arg)) return false;
    DenEvent &e = x.next(true, f.active);
    swapIn(f, arg);
    e.swapIn = true;
    e.to = arg;
    x.stamp(e);
    f.state = DEN_ON;
    fillPlan(f);
    return true;
  }

  if (kind == DEN_ACT_MOVE && !denCanMove(f, arg)) return false;
  if (kind == DEN_ACT_GUARD && !denCanGuard(f)) return false;
  if (kind == DEN_ACT_SWAP && !denCanSwap(f, arg)) return false;
  if (kind > DEN_ACT_SWAP) return false;

  if (kind == DEN_ACT_GUARD) {
    DenEvent &e = x.next(true, f.active);
    f.team[f.active].guards--;
    e.guard = true;
    x.stamp(e);
    foeActs(x, true);
  } else if (kind == DEN_ACT_SWAP) {
    DenEvent &e = x.next(true, f.active);
    swapIn(f, arg);
    e.swapIn = true;
    e.to = arg;
    x.stamp(e);
    foeActs(x, false);   // the newcomer takes the intended move
  } else {
    DenMon &m = f.team[f.active];
    const uint8_t mine = m.mon.charging ? m.mon.charging : m.mon.moves[arg];
    const RaidIntent &in = f.foe.intent[0];
    bool first = true;
    if (f.mods.quick && f.turn == 0) {
      first = true;   // QUICK CLAW: the opening blow is yours
    } else if (in.kind == INTENT_MOVE && !f.foe.stunned) {
      const uint8_t theirs = f.foe.mon.charging ? f.foe.mon.charging : in.mv;
      const int8_t pa = battlePriority(mine), pb = battlePriority(theirs);
      if (pa != pb) first = pa > pb;
      else {
        const uint16_t sa = battleSpeed(m.mon), sb = battleSpeed(f.foe.mon);
        first = sa != sb ? sa > sb : x.draw(2) == 0;
      }
    }
    if (first) { iAttack(x, arg); foeActs(x, false); }
    else { foeActs(x, false); iAttack(x, arg); }
  }

  // Burn and poison, on both sides; shields keep the chip off the foe.
  if (!f.foe.mon.fainted()) {
    DenMon &m = f.team[f.active];
    if (!m.mon.fainted()) {
      TurnLog l;
      battleEndTurn(m.mon, l);
      if (l.damage) { DenEvent &e = x.next(true, f.active); e.log = l; e.endTurn = true; berry(f, m, e); x.stamp(e); }
    }
    if (!m.mon.fainted() && denWeatherHurts(f.weather, m.mon)) {   // SANDSTORM / HAIL
      DenEvent &e = x.next(true, f.active);
      e.endTurn = e.weatherHurt = true;
      const uint16_t c = m.mon.maxHp / DEN_WX_CHIP_DIV;
      e.log.damage = c ? (c >= m.mon.hp ? m.mon.hp : c) : 1;
      m.mon.hp -= e.log.damage;
      e.log.targetFainted = m.mon.fainted();
      berry(f, m, e);
      x.stamp(e);
    }
    if (f.mods.leftovers && !m.mon.fainted() && m.mon.hp < m.mon.maxHp) {   // LEFTOVERS
      DenEvent &e = x.next(true, f.active);
      e.endTurn = true;
      const uint16_t was = m.mon.hp;
      const uint32_t add = (uint32_t)m.mon.maxHp * f.mods.leftovers / 100;
      const uint32_t hp = m.mon.hp + (add ? add : 1);
      m.mon.hp = (uint16_t)(hp > m.mon.maxHp ? m.mon.maxHp : hp);
      e.healed = m.mon.hp - was;
      x.stamp(e);
    }
    if (!f.foe.shields) {
      TurnLog l;
      const uint16_t before = f.foe.mon.hp;
      battleEndTurn(f.foe.mon, l);
      if (l.damage) {
        DenEvent &e = x.next(false, f.active);
        e.log = l;
        e.endTurn = true;
        settleFoe(f, before, e);
        x.stamp(e);
      }
    }
    if (!f.foe.shields && !f.foe.mon.fainted() && denWeatherHurts(f.weather, f.foe.mon)) {
      DenEvent &e = x.next(false, f.active);
      e.endTurn = e.weatherHurt = true;
      const uint16_t before = f.foe.mon.hp;
      const uint16_t c = f.foe.mon.maxHp / DEN_WX_CHIP_DIV;
      e.log.damage = c ? (c >= before ? before : c) : 1;
      f.foe.mon.hp -= e.log.damage;
      settleFoe(f, before, e);
      x.stamp(e);
    }
  }

  // The end of the turn: cooldowns tick on everyone, the exposure wears off.
  for (DenMon &m : f.team)
    for (uint8_t &c : m.cool)
      if (c) c--;
  if (f.foe.exposed) f.foe.exposed--;
  f.turn++;

  if (f.team[f.active].mon.fainted()) f.koCount++;
  if (f.foe.mon.fainted()) {
    f.state = DEN_WON;   // even on the hit that downed yours
    if (f.mods.koHeal)   // the KO heals everyone still standing
      for (DenMon &m : f.team) {
        if (!monUp(m)) continue;
        const uint32_t hp = m.mon.hp + (uint32_t)m.mon.maxHp * f.mods.koHeal / 100;
        m.mon.hp = (uint16_t)(hp > m.mon.maxHp ? m.mon.maxHp : hp);
      }
  }
  else if (!denAlive(f)) f.state = DEN_LOST;
  else if (f.team[f.active].mon.fainted()) f.state = DEN_REPLACE;
  if (f.state == DEN_ON || f.state == DEN_REPLACE) replan(f);
  else for (RaidIntent &in : f.foe.intent) in = RaidIntent();
  return true;
}

// --- the serial console (phase 2's only way in, before a screen exists) ---

static DenFight gDenSerial;
static bool gDenSerialOn = false;

static const char *const THREAT_WORD[3] = { "LIGHT", "HEAVY", "CAN KO" };
static const char *const STAT_WORD[SI_COUNT] = { "ATK", "DEF", "SP.ATK", "SP.DEF", "SPEED" };

static const char *wxName(uint8_t wx) {
  return wx && wx < DEN_WX_KINDS ? FT((FStrId)(FS_DEN_WX_RAIN + wx - 1)) : "-";
}

static const char *mvName(uint8_t mv) { return validMove(mv) ? MOVE_TBL[mv].name : "-"; }

static void printChips(const Combatant &c) {
  DenChip ch[2];
  const uint8_t n = denStatChips(c, ch);
  for (uint8_t i = 0; i < n; i++)
    Serial.printf(" [%s %+d]", STAT_WORD[ch[i].stat], ch[i].stage);
}

static void printIntent(const char *label, const RaidIntent &in, const DenFight &f, bool threat) {
  Serial.printf("%s ", label);
  switch (in.kind) {
    case INTENT_MOVE:
      Serial.printf("%s", mvName(in.mv));
      if (threat) Serial.printf(" (%s)", THREAT_WORD[denThreatFor(f, f.active) % 3]);
      break;
    case INTENT_RECHARGE: Serial.print("recharging"); break;
    case INTENT_STUNNED: Serial.printf("STUNNED (was %s)", mvName(in.mv)); break;
    case INTENT_WINDUP: Serial.printf("powering up MAX %s", mvName(in.mv)); break;
    case INTENT_MAX:
      Serial.printf("MAX %s: hits your whole team", mvName(in.mv));
      if (threat) Serial.printf(" (%s)", THREAT_WORD[denMaxThreatFor(f, f.active) % 3]);
      break;
    default: Serial.print("-"); break;
  }
  Serial.println();
}

void denPrint(const DenFight &f) {
  const DenFoe &k = f.foe;
  Serial.printf("turn %u  state %s\n", f.turn,
                f.state == DEN_ON ? "ON" : f.state == DEN_REPLACE ? "REPLACE" :
                f.state == DEN_WON ? "WON" : "LOST");
  Serial.printf("foe %s L%u hp %u/%u", DEX_TBL[k.mon.dex].name, k.mon.level, k.mon.hp, k.mon.maxHp);
  if (k.alpha) Serial.printf(" ALPHA shields %u/%u", k.shields, k.shieldsMax);
  if (k.boss) Serial.printf(" BOSS phase %u", k.phase() + 1);
  if (k.exposed) Serial.print(" EXPOSED");
  printChips(k.mon);
  Serial.println();
  if (f.weather) Serial.printf("weather: %s\n", wxName(f.weather));
  if (f.state == DEN_ON) {
    printIntent("  next:", k.intent[0], f, true);
    if (k.alpha) printIntent("  then:", k.intent[1], f, false);
  }
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    const DenMon &m = f.team[i];
    if (!m.present()) continue;
    Serial.printf("%c%u %s L%u hp %u/%u guard %u", i == f.active ? '*' : ' ', i + 1,
                  DEX_TBL[m.mon.dex].name, m.mon.level, m.mon.hp, m.mon.maxHp, m.guards);
    printChips(m.mon);
    if (i != f.active && denCanSwap(f, i) && k.intent[0].kind == INTENT_MOVE)
      Serial.printf("  swap: %s", THREAT_WORD[denThreatFor(f, i) % 3]);
    if (i != f.active && monUp(m) && denCharging(f))
      Serial.printf("  MAX: %s", THREAT_WORD[denMaxThreatFor(f, i) % 3]);
    Serial.println();
    if (i != f.active) continue;
    for (uint8_t s = 0; s < MOVE_SLOTS; s++) {
      if (!validMove(m.mon.moves[s])) continue;
      Serial.printf("   %u %s", s + 1, mvName(m.mon.moves[s]));
      if (!denCanMove(f, s)) Serial.printf(" (READY IN %u)", m.cool[s]);
      const uint8_t pct = denMovePct(f, s);
      if (pct != 100) Serial.printf(" (%u%%)", pct);
      Serial.println();
    }
  }
}

void denPrintTurn(const DenFight &f, const DenTurn &t) {
  for (uint8_t i = 0; i < t.n; i++) {
    const DenEvent &e = t.ev[i];
    const char *who = e.mine ? DEX_TBL[f.team[e.who].mon.dex].name : DEX_TBL[f.foe.mon.dex].name;
    if (e.swapIn) { Serial.printf("> %s comes in\n", DEX_TBL[f.team[e.to].mon.dex].name); continue; }
    if (e.guard) { Serial.printf("> %s braces\n", who); continue; }
    if (e.stunned) { Serial.printf("> %s is stunned: %s is lost\n", who, mvName(e.log.move)); continue; }
    if (e.maxHit) { Serial.printf("> MAX %s hits %s: %u%s%s\n", mvName(e.log.move),
                                  DEX_TBL[f.team[e.who].mon.dex].name, e.log.damage,
                                  e.guarded ? " (guarded)" : "", e.log.targetFainted ? " -- DOWN" : ""); continue; }
    if (e.windup) { Serial.printf("> %s powers up MAX %s\n", who, mvName(e.log.move)); continue; }
    if (e.weatherHurt) { Serial.printf("> %s is buffeted by the %s (%u)\n", who,
                                       wxName(f.weather), e.log.damage); continue; }
    if (e.endTurn) { Serial.printf("> %s is hurt by its %s (%u)\n", who,
                                   e.log.inflicted == AIL_BURN ? "burn" : "poison", e.log.damage); continue; }
    if (e.log.charged) { Serial.printf("> %s winds up\n", who); continue; }
    if (e.log.skipped) { Serial.printf("> %s cannot act\n", who); continue; }
    if (e.log.hurtSelf) { Serial.printf("> %s hurt itself (%u)\n", who, e.log.damage); continue; }
    Serial.printf("> %s uses %s", who, mvName(e.log.move));
    if (e.log.missed) Serial.print(": missed");
    else if (e.log.immune) Serial.print(": no effect");
    else if (e.shielded) Serial.printf(": %u shield(s) broken", e.shieldsBroken);
    else if (e.log.damage) Serial.printf(": %u damage", e.log.damage);
    if (e.dmgPct != 100) Serial.printf(" (%u%%)", e.dmgPct);
    if (e.guarded) Serial.print(" (guarded)");
    if (e.barrier) Serial.print(" -- SHIELDS UP");
    if (e.broke) Serial.print(" -- BREAK!");
    if (e.cancelled) Serial.print(" -- the MAX move is cancelled");
    if (e.phase) Serial.printf(" -- NEW PHASE%s%s", f.weather ? ", " : "", f.weather ? wxName(f.weather) : "");
    Serial.println();
  }
}

bool denSerial(const char *line, const int16_t *team, uint8_t n) {
  if (strncmp(line, "DEN", 3) != 0) return false;
  const char *a = line + 3;
  while (*a == ' ') a++;
  DenTurn t;
  bool ok = true;
  if (!strncmp(a, "FIGHT", 5)) {
    int dex = 0, lvl = 30;
    char extra[8] = "";
    const int got = sscanf(a + 5, "%d %d %7s", &dex, &lvl, extra);
    if (got < 1 || dex < 1 || dex > DEX_COUNT || !n) {
      Serial.println("DEN FIGHT <dex> [lvl] [ALPHA|BOSS]");
      Serial.println("DONE");
      return true;
    }
    if (lvl < 1) lvl = 1;
    if (lvl > MAX_LEVEL) lvl = MAX_LEVEL;
    Combatant c[DEN_TEAM];
    uint8_t k = 0;
    for (uint8_t i = 0; i < n && k < DEN_TEAM; i++)
      if (team[i] >= 1 && team[i] <= DEX_COUNT) raidMon(c[k++], team[i], (uint8_t)lvl, 15, false);
    Combatant foe;
    raidMon(foe, (int16_t)dex, (uint8_t)lvl, 20, false);
    denBegin(gDenSerial, c, k, foe, false);
    if (!strcmp(extra, "BOSS")) {
      static const uint8_t BAR[RAID_BARRIERS_MAX] = { 50, 0, 0 };
      gDenSerial.foe.mon.maxHp = gDenSerial.foe.mon.hp = (uint16_t)(foe.maxHp * 3 / 2);
      denMakeAlpha(gDenSerial, 2, BAR);
      denMakeBoss(gDenSerial, denWeatherFor(gDenSerial.foe.mon, DEN_WX_NONE));
    } else if (!strcmp(extra, "ALPHA")) {
      static const uint8_t BAR[RAID_BARRIERS_MAX] = { 66, 33, 0 };
      gDenSerial.foe.mon.maxHp = gDenSerial.foe.mon.hp = (uint16_t)(foe.maxHp * 2);
      denMakeAlpha(gDenSerial, 3, BAR);
    }
    gDenSerialOn = true;
  } else if (!gDenSerialOn) {
    Serial.println("no Den fight: DEN FIGHT <dex> [lvl] [ALPHA|BOSS]");
    Serial.println("DONE");
    return true;
  } else if (!strncmp(a, "MOVE", 4)) {
    ok = denAct(gDenSerial, DEN_ACT_MOVE, (uint8_t)(atoi(a + 4) - 1), t);
  } else if (!strncmp(a, "GUARD", 5)) {
    ok = denAct(gDenSerial, DEN_ACT_GUARD, 0, t);
  } else if (!strncmp(a, "SWAP", 4)) {
    ok = denAct(gDenSerial, DEN_ACT_SWAP, (uint8_t)(atoi(a + 4) - 1), t);
  } else if (*a) {
    Serial.println("DEN FIGHT <dex> [lvl] [ALPHA|BOSS] | DEN MOVE <1-4> | DEN GUARD | DEN SWAP <1-4> | DEN");
    Serial.println("DONE");
    return true;
  }
  if (!ok) Serial.println("not now");
  denPrintTurn(gDenSerial, t);
  denPrint(gDenSerial);
  Serial.println("DONE");
  return true;
}
