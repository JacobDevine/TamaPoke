// The Deep Den's run. See fork_denrun.h for the rules and
// android/ROGUELIKE_PLAN.md sections 4 and 9 for why they are these.
#include "fork_denrun.h"
#include "fork.h"
#include "ckpt.h"
#include "pet.h"
#include "moves.h"
#include "evo_rules.h"
#include "wild.h"
#include <Preferences.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

DenRun gDen;

// --- the dice ---

static uint32_t mix32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7FEB352Du;
  x ^= x >> 15;
  x *= 0x846CA68Bu;
  x ^= x >> 16;
  return x;
}

DenRng::DenRng(uint32_t seed, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
  s = mix32(seed ^ 0x9E3779B9u);
  s = mix32(s ^ a);
  s = mix32(s ^ (b * 0x85EBCA6Bu));
  s = mix32(s ^ (c * 0xC2B2AE35u));
  s = mix32(s ^ (d * 0x27D4EB2Fu));
  if (!s) s = 1;
}

uint32_t DenRng::next() {   // xorshift32
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s;
}

uint32_t DenRng::below(uint32_t n) { return n <= 1 ? 0 : next() % n; }

// Salts, so two kinds of roll at one place never share a stream.
enum : uint32_t { SALT_MAP = 1, SALT_PARTNER, SALT_BOSS, SALT_NODE, SALT_FIGHT };

// The dice inside a fight turn are battleAct()'s and aiChooseMove()'s own
// random(). Around one Den action they are reseeded from the run's seed and
// the place in the fight, and afterwards put back onto a stream drawn from the
// one that was running, so the rest of the game stays as random as it was.
static uint32_t gDiceKeep = 1;
static void diceOn(const DenRun &r, uint32_t salt) {
  gDiceKeep = ((uint32_t)random(65536) << 16) | (uint32_t)random(65536);
  DenRng g(r.seed, SALT_FIGHT, r.fightNo, salt);
  randomSeed(g.next());
}
static void diceOff() { randomSeed(gDiceKeep ? gDiceKeep : 1); }

// --- the map ---

static bool crosses(const DenNode map[DEN_FLOORS][DEN_COLS], uint8_t width, uint8_t f,
                    uint8_t i, uint8_t j) {
  for (uint8_t a = 0; a < width; a++)
    for (uint8_t b = 0; b < DEN_COLS; b++)
      if ((map[f][a].next >> b) & 1)
        if ((a < i && b > j) || (a > i && b < j)) return true;
  return false;
}

static uint8_t bits(uint8_t m) {
  uint8_t n = 0;
  for (; m; m >>= 1) n += m & 1;
  return n;
}

static bool linksInto(const DenNode map[DEN_FLOORS][DEN_COLS], uint8_t width, uint8_t f,
                      uint8_t j) {
  for (uint8_t a = 0; a < width; a++)
    if ((map[f][a].next >> j) & 1) return true;
  return false;
}

void denMakeMap(uint32_t seed, uint8_t layer, DenNode map[DEN_FLOORS][DEN_COLS],
                uint8_t width[DEN_FLOORS]) {
  DenRng g(seed, SALT_MAP, layer);
  for (uint8_t f = 0; f < DEN_FLOORS; f++) {
    width[f] = (uint8_t)(DEN_COLS_MIN + g.below(DEN_COLS - DEN_COLS_MIN + 1));
    for (uint8_t c = 0; c < DEN_COLS; c++) map[f][c] = DenNode();
  }
  // Links: each node to the nearest node above it; then every node above
  // that nobody reached takes a link from the nearest node that can give one
  // without crossing; then, now and then, a second link to a neighbour.
  for (uint8_t f = 0; f + 1 < DEN_FLOORS; f++) {
    const uint8_t a = width[f], b = width[f + 1];
    for (uint8_t i = 0; i < a; i++) map[f][i].next |= (uint8_t)(1u << ((2 * i + 1) * b / (2 * a)));
    for (uint8_t j = 0; j < b; j++) {
      if (linksInto(map, a, f, j)) continue;
      const int near = (2 * j + 1) * a / (2 * b);
      for (int d = 0; d < 2 * DEN_COLS; d++) {
        const int i = near + ((d & 1) ? (d + 1) / 2 : -(d / 2));
        if (i < 0 || i >= a || bits(map[f][i].next) >= 2 || crosses(map, a, f, i, j)) continue;
        map[f][i].next |= (uint8_t)(1u << j);
        break;
      }
    }
    for (uint8_t i = 0; i < a; i++) {
      if (bits(map[f][i].next) >= 2 || g.below(3)) continue;
      uint8_t j = 0;
      while (!((map[f][i].next >> j) & 1)) j++;
      const int to = g.below(2) ? j + 1 : (int)j - 1;
      if (to < 0 || to >= b || crosses(map, a, f, i, (uint8_t)to)) continue;
      map[f][i].next |= (uint8_t)(1u << to);
    }
  }
  for (uint8_t i = 0; i < width[DEN_FLOORS - 1]; i++) map[DEN_FLOORS - 1][i].next = 1;   // the boss
  // Kinds: a FIGHT first and a CAMP before the boss; a CAMP never follows a CAMP.
  for (uint8_t f = 0; f < DEN_FLOORS; f++)
    for (uint8_t i = 0; i < width[f]; i++) {
      uint8_t k = DN_FIGHT;
      if (f == DEN_FLOORS - 1) k = DN_CAMP;
      else if (f > 0 && f < DEN_FLOORS - 2) {
        bool afterCamp = false;
        for (uint8_t p = 0; p < width[f - 1]; p++)
          if (map[f - 1][p].kind == DN_CAMP && ((map[f - 1][p].next >> i) & 1)) afterCamp = true;
        if (!afterCamp && g.below(100) < DEN_CAMP_PCT) k = DN_CAMP;
      }
      map[f][i].kind = k;
    }
}

uint8_t denFoeLevel(uint8_t layer, uint8_t floor) {
  const uint16_t span = DEN_LAYERS * (DEN_FLOORS + 1) - 1;
  const uint16_t at = (uint16_t)layer * (DEN_FLOORS + 1) + (floor > DEN_FLOORS ? DEN_FLOORS : floor);
  uint16_t lvl = (DEN_START_LEVEL - 2) + at * 28 / span;
  if (floor >= DEN_FLOORS) lvl += DEN_BOSS_LEVELS;
  return (uint8_t)(lvl > MAX_LEVEL ? MAX_LEVEL : lvl);
}

// --- who may appear ---

static bool notSpecial(int16_t dex) {
  return DEX_TBL[dex].rarity != R_LEGENDARIO && !forkIsMythical(dex) && !advIsBoxLegend(dex);
}

// A form nobody evolves into: where a wild foe's line starts.
static bool baseForm(int16_t dex) {
  return advDrawable(dex) && DEX_TBL[dex].rarity != R_EVO && notSpecial(dex);
}

bool denPartnerOk(int16_t dex) {
  return dex >= 1 && dex <= DEX_COUNT && baseForm(dex) && DEX_TBL[dex].evolvesTo != 0 &&
         advCanAttackAt(dex, DEN_START_LEVEL);
}

uint8_t denEvoOptions(int16_t dex, int16_t *out, uint8_t max) {
  if (dex < 1 || dex > DEX_COUNT || !DEX_TBL[dex].evolvesTo) return 0;
  int16_t all[DEN_EVO_MAX + 1 + EVO_RULE_COUNT];
  uint8_t n = 0;
  all[n++] = (int16_t)DEX_TBL[dex].evolvesTo;
  for (const EvoRule &r : EVO_RULES)
    if (r.from == dex) all[n++] = (int16_t)r.to;
  if (dex == 133)
    for (int16_t e : EEVEE_EVOS) all[n++] = e;
  uint8_t k = 0;
  for (uint8_t i = 0; i < n; i++) {
    const int16_t to = all[i];
    if (to < 1 || to > DEX_COUNT || !advDrawable(to)) continue;
    bool seen = false;
    for (uint8_t j = 0; j < i; j++) seen |= all[j] == to;
    if (seen) continue;
    if (out && k < max) out[k] = to;
    k++;
  }
  return k;
}

bool denCanEvolve(const DenMember &t) {
  return t.present() && t.c.level >= DEX_TBL[t.m.dex].evolveLevel &&
         denEvoOptions(t.m.dex, nullptr, 0) > 0;
}

static void rollIvs(AdvMon &m, DenRng &g, uint8_t lo, uint8_t span) {
  for (uint8_t &v : m.iv) v = (uint8_t)(lo + g.below(span));
}

static int16_t pickWhere(DenRng &g, bool (*ok)(int16_t, uint8_t), uint8_t lvl) {
  uint16_t n = 0;
  for (int16_t d = 1; d <= DEX_COUNT; d++) n += ok(d, lvl) ? 1 : 0;
  if (!n) return 0;
  uint32_t k = g.below(n);
  for (int16_t d = 1; d <= DEX_COUNT; d++)
    if (ok(d, lvl) && k-- == 0) return d;
  return 0;
}

// A species' base stat total, against what a floor's level allows: a line
// whose evolved form is far stronger than its level (a single-stage MARACTUS
// on floor 1) waits for deeper floors. The boss is allowed more.
static uint16_t bst(int16_t d) {
  const DexEntry &e = DEX_TBL[d];
  return (uint16_t)(e.bHp + e.bAtk + e.bDef + e.bSpe + e.bSpA + e.bSpD);
}
uint16_t denBstCap(uint8_t lvl, bool boss) {
  return (uint16_t)((boss ? DEN_BST_BOSS : DEN_BST_BASE) + DEN_BST_PER_LEVEL * lvl);
}

static bool baseOk(int16_t d, uint8_t) { return baseForm(d); }
static bool partnerOk(int16_t d, uint8_t) { return denPartnerOk(d); }
static bool bossOk(int16_t d, uint8_t lvl) {
  return advDrawable(d) && DEX_TBL[d].evolvesTo == 0 && notSpecial(d) && advCanAttackAt(d, lvl) &&
         bst(d) <= denBstCap(lvl, true);
}

// A wild foe: a line's first form, evolved as far as the level allows
// (choosing a branch by the roll), and able to attack at that level.
static void rollFoe(AdvMon &m, DenRng &g, uint8_t lvl) {
  m = AdvMon();
  for (uint8_t tries = 0; tries < 32; tries++) {
    int16_t d = pickWhere(g, baseOk, lvl);
    if (!d) return;
    while (DEX_TBL[d].evolvesTo && DEX_TBL[d].evolveLevel && DEX_TBL[d].evolveLevel <= lvl) {
      int16_t opt[DEN_EVO_MAX];
      const uint8_t n = denEvoOptions(d, opt, DEN_EVO_MAX);
      if (!n) break;
      d = opt[g.below(n < DEN_EVO_MAX ? n : DEN_EVO_MAX)];
    }
    m.dex = d;
    if (advCanAttackAt(d, lvl) && bst(d) <= denBstCap(lvl, false)) break;
  }
  rollIvs(m, g, 0, 32);
  m.shiny = wildShinyForRoll(g.below(WILD_SHINY_SCALE), 0);
  wildApplyShiny(m.shiny, m.iv[0], m.iv[1], m.iv[2], m.iv[3]);
}

static void rollBoss(DenRun &r) {
  DenRng g(r.seed, SALT_BOSS, r.layer);
  r.boss = AdvMon();
  r.boss.dex = pickWhere(g, bossOk, denFoeLevel(r.layer, DEN_FLOORS));
  rollIvs(r.boss, g, 10, 22);
}

static void newLayer(DenRun &r) {
  denMakeMap(r.seed, r.layer, r.map, r.width);
  rollBoss(r);
  r.floor = DEN_AT_ENTRANCE;
  r.col = 0;
}

// --- the team ---

uint8_t denTeamCount(const DenRun &r) {
  uint8_t n = 0;
  while (n < DEN_TEAM && r.team[n].present()) n++;
  return n;
}

static bool known(const Combatant &c, uint8_t mv) {
  for (uint8_t m : c.moves)
    if (m == mv) return true;
  return false;
}

static void putInEmpty(Combatant &c, uint8_t mv) {
  if (!mv || mv >= MOVE_COUNT || mv == MV_STRUGGLE || known(c, mv)) return;
  for (uint8_t &m : c.moves)
    if (!m) { m = mv; return; }
}

static void setMember(DenMember &t, const AdvMon &m, uint8_t lvl) {
  t.m = m;
  t.m.form = 0;
  advBuild(t.c, t.m, lvl, false);
}

// Rebuilds the stats at a new level or species, keeping the moves it has and
// filling empty slots only; HP rises by what the maximum rose, and a creature
// that is down stays down.
static void rebuild(DenMember &t, int16_t dex, uint8_t lvl, bool heal) {
  const Combatant old = t.c;
  AdvMon m = t.m;
  m.dex = dex;
  Combatant c;
  advBuild(c, m, lvl, false);
  const Combatant fresh = c;
  memcpy(c.moves, old.moves, MOVE_SLOTS);
  if (dex != old.dex)   // a new species may know more: room only
    for (uint8_t mv : fresh.moves) putInEmpty(c, mv);
  for (uint8_t i = 0; i < learnCount(dex); i++) {
    const uint8_t ul = moveUnlockLevel(dex, i);
    if (ul > old.level && ul <= lvl) putInEmpty(c, learnMove(dex, i));
  }
  if (heal) c.hp = c.maxHp;
  else if (!old.hp) c.hp = 0;
  else {
    const int32_t hp = (int32_t)old.hp + (int32_t)c.maxHp - (int32_t)old.maxHp;
    c.hp = (uint16_t)(hp < 1 ? 1 : hp > c.maxHp ? c.maxHp : hp);
  }
  t.m = m;
  t.c = c;
}

static void levelUp(DenRun &r, uint8_t n) {
  for (DenMember &t : r.team) {
    if (!t.present()) continue;
    const uint16_t lvl = t.c.level + n;
    rebuild(t, t.m.dex, (uint8_t)(lvl > MAX_LEVEL ? MAX_LEVEL : lvl), false);
  }
}

static void reviveDown(DenRun &r) {
  for (DenMember &t : r.team)
    if (t.present() && !t.c.hp) {
      const uint32_t hp = (uint32_t)t.c.maxHp * DEN_REVIVE_PCT / 100;
      t.c.hp = (uint16_t)(hp ? hp : 1);
    }
}

// --- the run ---

uint32_t denStartCost(uint32_t day) { return gDen.freeDay == day ? ADV_RUN_PRICE : 0; }

bool denStart(uint32_t day, uint32_t seed) {
  if (gDen.phase != DR_IDLE) return false;
  DenRun &r = gDen;
  r = DenRun();
  r.freeDay = day;
  r.seed = seed ? seed : 1;
  r.hearts = DEN_HEARTS;
  DenRng g(r.seed, SALT_PARTNER);
  for (uint8_t i = 0; i < DEN_PARTNERS; i++) {
    AdvMon &m = r.partner[i];
    for (uint8_t tries = 0; tries < 24; tries++) {
      m = AdvMon();
      m.dex = pickWhere(g, partnerOk, DEN_START_LEVEL);
      bool clash = !m.dex;
      for (uint8_t j = 0; j < i && !clash; j++)
        clash = r.partner[j].dex == m.dex || DEX_TBL[r.partner[j].dex].type1 == DEX_TBL[m.dex].type1;
      if (!clash) break;
    }
    if (!m.dex) { r = DenRun(); r.freeDay = day; return false; }
    rollIvs(m, g, 10, 16);
  }
  newLayer(r);
  r.phase = DR_PARTNER;
  denRunSave();
  return true;
}

bool denPickPartner(uint8_t i) {
  DenRun &r = gDen;
  if (r.phase != DR_PARTNER || i >= DEN_PARTNERS || !r.partner[i].dex) return false;
  setMember(r.team[0], r.partner[i], DEN_START_LEVEL);
  r.phase = DR_MAP;
  denRunSave();
  return true;
}

uint8_t denChoices(const DenRun &r) {
  if (r.phase != DR_MAP) return 0;
  if (r.floor == DEN_AT_ENTRANCE) return (uint8_t)((1u << r.width[0]) - 1);
  if (r.floor >= DEN_FLOORS - 1) return 1;   // the boss (again, after losing to it)
  return r.map[r.floor][r.col].next;
}

static void beginFight(DenRun &r, bool boss) {
  r.fightNo++;
  Combatant team[DEN_TEAM];
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    if (r.team[i].present()) team[i] = r.team[i].c;
    else team[i].dex = 0;
  Combatant foe;
  advBuild(foe, r.foe, r.foeLevel, false);
  if (boss) foe.maxHp = foe.hp = (uint16_t)(foe.maxHp * DEN_BOSS_HP_MULT);
  diceOn(r, 0xFFFF);
  denBegin(r.fight, team, DEN_TEAM, foe, false);
  if (boss) {
    static const uint8_t BAR[RAID_BARRIERS_MAX] = { 50, 0, 0 };
    denMakeAlpha(r.fight, DEN_BOSS_SHIELDS, BAR);
  }
  diceOff();
  r.phase = DR_FIGHT;
}

bool denGo(uint8_t col) {
  DenRun &r = gDen;
  if (r.phase != DR_MAP || col >= DEN_COLS || !((denChoices(r) >> col) & 1)) return false;
  if (r.floor != DEN_AT_ENTRANCE && r.floor >= DEN_FLOORS - 1) {
    r.floor = DEN_FLOORS;
    r.col = 0;
    r.foe = r.boss;
    r.foeLevel = denFoeLevel(r.layer, DEN_FLOORS);
    beginFight(r, true);
  } else {
    r.floor = r.floor == DEN_AT_ENTRANCE ? 0 : (uint8_t)(r.floor + 1);
    r.col = col;
    if (r.map[r.floor][col].kind == DN_CAMP) {
      reviveDown(r);
      r.phase = DR_CAMP;
    } else {
      r.foeLevel = denFoeLevel(r.layer, r.floor);
      DenRng g(r.seed, SALT_NODE, r.layer, r.floor, col);
      rollFoe(r.foe, g, r.foeLevel);
      beginFight(r, false);
    }
  }
  denRunSave();
  return true;
}

static uint8_t downCount(const DenFight &f) {
  uint8_t n = 0;
  for (const DenMon &m : f.team) n += m.present() && m.mon.fainted() ? 1 : 0;
  return n;
}

static void copyBack(DenRun &r) {
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    if (r.team[i].present()) r.team[i].c.hp = r.fight.team[i].mon.hp;
  r.fight = DenFight();
}

static void endRun(DenRun &r, bool won) {
  r.won = won;
  r.phase = DR_OVER;
}

bool denRunAct(uint8_t kind, uint8_t arg, DenTurn &out) {
  DenRun &r = gDen;
  if (r.phase != DR_FIGHT) return false;
  DenFight &f = r.fight;
  const uint8_t downBefore = downCount(f);
  diceOn(r, (uint32_t)f.turn * 2 + (f.state == DEN_REPLACE ? 1 : 0));
  const bool ok = denAct(f, kind, arg, out);
  diceOff();
  if (!ok) return false;
  const uint8_t lost = (uint8_t)(downCount(f) - downBefore);
  r.hearts = lost >= r.hearts ? 0 : (uint8_t)(r.hearts - lost);
  const bool boss = r.floor == DEN_FLOORS;
  const bool won = f.state == DEN_WON;
  if (!r.hearts) {
    // The knockout that spends the last heart ends the run, even on the
    // action that won the fight; only the last boss falling makes it a win.
    copyBack(r);
    endRun(r, won && boss && r.layer + 1 == DEN_LAYERS);
  } else if (won) {
    copyBack(r);
    r.fightsWon++;
    levelUp(r, boss ? 2 : 1);
    if (!boss) r.phase = DR_RECRUIT;
    else if (r.layer + 1 == DEN_LAYERS) endRun(r, true);
    else {
      r.layer++;
      newLayer(r);
      r.phase = DR_MAP;
    }
  } else if (f.state == DEN_LOST) {
    copyBack(r);
    reviveDown(r);
    if (boss) r.floor = DEN_FLOORS - 1;   // stand before it again
    r.phase = DR_MAP;
  }
  denRunSave();
  return true;
}

bool denRecruit(uint8_t slot) {
  DenRun &r = gDen;
  if (r.phase != DR_RECRUIT) return false;
  const uint8_t n = denTeamCount(r);
  if (slot != DEN_KEEP_NONE) {
    if (slot > n || slot >= DEN_TEAM || !r.foe.dex) return false;
    setMember(r.team[slot], r.foe, r.foeLevel);
  }
  r.foe = AdvMon();
  r.phase = DR_MAP;
  denRunSave();
  return true;
}

bool denCamp(uint8_t kind, uint8_t who, uint8_t opt) {
  DenRun &r = gDen;
  if (r.phase != DR_CAMP) return false;
  if (kind == DEN_CAMP_REST) {
    for (DenMember &t : r.team) {
      if (!t.present()) continue;
      const uint32_t hp = t.c.hp + (uint32_t)t.c.maxHp * DEN_REST_PCT / 100;
      t.c.hp = (uint16_t)(hp > t.c.maxHp ? t.c.maxHp : hp);
    }
  } else if (kind == DEN_CAMP_EVOLVE) {
    if (who >= DEN_TEAM || !denCanEvolve(r.team[who])) return false;
    int16_t to[DEN_EVO_MAX];
    const uint8_t n = denEvoOptions(r.team[who].m.dex, to, DEN_EVO_MAX);
    if (opt >= n || opt >= DEN_EVO_MAX) return false;
    rebuild(r.team[who], to[opt], r.team[who].c.level, true);   // evolving heals it
  } else {
    return false;
  }
  r.phase = DR_MAP;
  denRunSave();
  return true;
}

bool denForfeit() {
  DenRun &r = gDen;
  if (r.phase == DR_IDLE || r.phase == DR_OVER) return false;
  if (r.phase == DR_FIGHT) copyBack(r);
  endRun(r, false);
  denRunSave();
  return true;
}

bool denFinish() {
  DenRun &r = gDen;
  if (r.phase != DR_OVER) return false;
  const uint32_t day = r.freeDay;
  r = DenRun();
  r.freeDay = day;
  denRunSave();
  return true;
}

// --- the record ---
//
// Body, by offset. APPEND-ONLY like every checkpoint (ckpt.h). The two entry
// sizes that may grow (a creature, a combatant) are written in the header and
// read by their prefix; the shape (team, floors, columns) is written too and
// must match: changing one is a MAGIC bump, never a quiet reinterpretation.

#define DEN_HDR       24   // phase layer floor col | hearts won foeLevel team |
                           // u32 seed | u32 freeDay | u16 fightNo u16 fightsWon |
                           // monSize cmbSize floors cols
#define DEN_FIGHT_HDR 5    // active state turn(2) koCount
#define DEN_FMON      7    // per team creature: cool[4] lastMv streak guards
#define DEN_FFOE      15   // alpha smart shields shieldsMax barrier barrierPct[3]
                           // stunned exposed | intent kind mv (x2) | pad

struct DenLayout {
  size_t partner, team, teamStride, width, map, boss, foe, fight, fmon, ffoe, foeCmb, end;
};

static DenLayout denLayout(size_t mon, size_t cmb) {
  DenLayout L;
  L.partner = DEN_HDR;
  L.team = L.partner + DEN_PARTNERS * mon;
  L.teamStride = mon + cmb;
  L.width = L.team + DEN_TEAM * L.teamStride;
  L.map = L.width + DEN_FLOORS;
  L.boss = L.map + DEN_FLOORS * DEN_COLS * 2;
  L.foe = L.boss + mon;
  L.fight = L.foe + mon;
  L.fmon = L.fight + DEN_FIGHT_HDR;   // stride DEN_FMON + cmb
  L.ffoe = L.fmon + DEN_TEAM * (DEN_FMON + cmb);
  L.foeCmb = L.ffoe + DEN_FFOE;
  L.end = L.foeCmb + cmb;
  return L;
}

uint16_t denEncode(const DenRun &r, uint8_t *buf, size_t cap, uint32_t generation) {
  const DenLayout L = denLayout(ADV_MON_BYTES, ADV_CMB_BYTES);
  const size_t bodyEnd = CKPT_HDR + L.end;
  if (cap < bodyEnd + CKPT_CRC) return 0;
  memset(buf, 0, bodyEnd + CKPT_CRC);
  uint8_t *b = buf + CKPT_HDR;
  b[0] = r.phase; b[1] = r.layer; b[2] = r.floor; b[3] = r.col;
  b[4] = r.hearts; b[5] = r.won ? 1 : 0; b[6] = r.foeLevel; b[7] = DEN_TEAM;
  ckptWr32(b + 8, r.seed);
  ckptWr32(b + 12, r.freeDay);
  ckptWr16(b + 16, r.fightNo);
  ckptWr16(b + 18, r.fightsWon);
  b[20] = ADV_MON_BYTES; b[21] = ADV_CMB_BYTES; b[22] = DEN_FLOORS; b[23] = DEN_COLS;
  for (int i = 0; i < DEN_PARTNERS; i++) advWrMon(b + L.partner + i * ADV_MON_BYTES, r.partner[i]);
  for (int i = 0; i < DEN_TEAM; i++) {
    uint8_t *t = b + L.team + i * L.teamStride;
    advWrMon(t, r.team[i].m);
    advWrCmb(t + ADV_MON_BYTES, r.team[i].present() ? r.team[i].c : Combatant{});
  }
  memcpy(b + L.width, r.width, DEN_FLOORS);
  for (int f = 0; f < DEN_FLOORS; f++)
    for (int c = 0; c < DEN_COLS; c++) {
      uint8_t *n = b + L.map + (f * DEN_COLS + c) * 2;
      n[0] = r.map[f][c].kind;
      n[1] = r.map[f][c].next;
    }
  advWrMon(b + L.boss, r.boss);
  advWrMon(b + L.foe, r.foe);
  const DenFight &f = r.fight;
  uint8_t *p = b + L.fight;
  p[0] = f.active; p[1] = f.state; ckptWr16(p + 2, f.turn); p[4] = f.koCount;
  for (int i = 0; i < DEN_TEAM; i++) {
    uint8_t *m = b + L.fmon + i * (DEN_FMON + ADV_CMB_BYTES);
    const DenMon &dm = f.team[i];
    memcpy(m, dm.cool, MOVE_SLOTS);
    m[4] = dm.lastMv; m[5] = dm.streak; m[6] = dm.guards;
    advWrCmb(m + DEN_FMON, dm.mon);
  }
  const DenFoe &k = f.foe;
  uint8_t *q = b + L.ffoe;
  q[0] = k.alpha ? 1 : 0; q[1] = k.smart ? 1 : 0; q[2] = k.shields; q[3] = k.shieldsMax;
  q[4] = k.barrier;
  memcpy(q + 5, k.barrierPct, RAID_BARRIERS_MAX);
  q[8] = k.stunned ? 1 : 0; q[9] = k.exposed;
  for (int a = 0; a < DEN_INTENTS; a++) { q[10 + 2 * a] = k.intent[a].kind; q[11 + 2 * a] = k.intent[a].mv; }
  advWrCmb(b + L.foeCmb, k.mon);
  return ckptSeal(buf, bodyEnd, DEN_MAGIC, DEN_VERSION, generation);
}

static bool mapOk(const DenRun &r) {
  for (uint8_t f = 0; f < DEN_FLOORS; f++) {
    const uint8_t w = r.width[f];
    if (w < DEN_COLS_MIN || w > DEN_COLS) return false;
    const uint8_t above = f + 1 < DEN_FLOORS ? r.width[f + 1] : 1;
    for (uint8_t c = 0; c < DEN_COLS; c++) {
      const DenNode &n = r.map[f][c];
      if (c >= w) { if (n.kind || n.next) return false; continue; }
      if (n.kind != DN_FIGHT && n.kind != DN_CAMP) return false;
      if (!n.next || (n.next >> above)) return false;
    }
  }
  return true;
}

bool denDecode(const uint8_t *buf, uint16_t n, DenRun &out) {
  out = DenRun();
  if (n < CKPT_HDR + DEN_HDR + CKPT_CRC) return false;
  const uint8_t *b = buf + CKPT_HDR;
  const size_t body = n - CKPT_HDR - CKPT_CRC;
  // The day comes out first and survives a run this build cannot read, so a
  // bad record never hands out a second free run.
  out.freeDay = ckptRd32(b + 12);
  const size_t mon = b[20], cmb = b[21];
  if (mon < ADV_MON_BYTES || cmb < ADV_CMB_BYTES) return false;
  if (b[7] != DEN_TEAM || b[22] != DEN_FLOORS || b[23] != DEN_COLS) return false;
  const DenLayout L = denLayout(mon, cmb);
  if (L.end > body) return false;
  DenRun r;
  r.phase = b[0]; r.layer = b[1]; r.floor = b[2]; r.col = b[3];
  r.hearts = b[4]; r.won = b[5] & 1; r.foeLevel = b[6];
  r.seed = ckptRd32(b + 8);
  r.freeDay = out.freeDay;
  r.fightNo = ckptRd16(b + 16);
  r.fightsWon = ckptRd16(b + 18);
  if (r.phase >= DR_PHASES || r.layer >= DEN_LAYERS || r.hearts > DEN_HEARTS || r.col >= DEN_COLS ||
      (r.floor > DEN_FLOORS && r.floor != DEN_AT_ENTRANCE) || r.foeLevel > MAX_LEVEL)
    return false;
  bool ok = true;
  for (int i = 0; i < DEN_PARTNERS; i++) ok &= advRdMon(b + L.partner + i * mon, r.partner[i]);
  bool gap = false;
  for (int i = 0; i < DEN_TEAM; i++) {
    const uint8_t *t = b + L.team + i * L.teamStride;
    DenMember &dm = r.team[i];
    ok &= advRdMon(t, dm.m) && advRdCmb(t + mon, dm.c);
    ok &= dm.m.dex == dm.c.dex;
    if (!dm.present()) gap = true;
    else ok &= !gap;   // packed from slot 0
  }
  memcpy(r.width, b + L.width, DEN_FLOORS);
  for (int f = 0; f < DEN_FLOORS; f++)
    for (int c = 0; c < DEN_COLS; c++) {
      const uint8_t *nd = b + L.map + (f * DEN_COLS + c) * 2;
      r.map[f][c].kind = nd[0];
      r.map[f][c].next = nd[1];
    }
  ok &= advRdMon(b + L.boss, r.boss) && advRdMon(b + L.foe, r.foe);
  DenFight &f = r.fight;
  const uint8_t *p = b + L.fight;
  f.active = p[0]; f.state = p[1]; f.turn = ckptRd16(p + 2); f.koCount = p[4];
  ok &= f.active < DEN_TEAM && f.state <= DEN_LOST;
  for (int i = 0; i < DEN_TEAM; i++) {
    const uint8_t *m = b + L.fmon + i * (DEN_FMON + cmb);
    DenMon &dm = f.team[i];
    memcpy(dm.cool, m, MOVE_SLOTS);
    dm.lastMv = m[4]; dm.streak = m[5]; dm.guards = m[6];
    for (uint8_t c : dm.cool) ok &= c <= 3;
    ok &= dm.lastMv < MOVE_COUNT && dm.streak <= RAID_STALE_MAX && dm.guards <= DEN_GUARDS;
    ok &= advRdCmb(m + DEN_FMON, dm.mon);
  }
  DenFoe &k = f.foe;
  const uint8_t *q = b + L.ffoe;
  k.alpha = q[0] & 1; k.smart = q[1] & 1; k.shields = q[2]; k.shieldsMax = q[3];
  k.barrier = q[4];
  memcpy(k.barrierPct, q + 5, RAID_BARRIERS_MAX);
  k.stunned = q[8] & 1; k.exposed = q[9];
  for (int a = 0; a < DEN_INTENTS; a++) {
    k.intent[a].kind = q[10 + 2 * a];
    k.intent[a].mv = q[11 + 2 * a];
    ok &= k.intent[a].kind <= INTENT_STUNNED && k.intent[a].mv < MOVE_COUNT;
  }
  ok &= k.shields <= k.shieldsMax && k.barrier <= RAID_BARRIERS_MAX && k.exposed <= 2;
  ok &= advRdCmb(b + L.foeCmb, k.mon);
  // A run that needs something it does not have is not a run.
  if (r.phase != DR_IDLE && r.phase != DR_OVER) ok &= r.seed != 0 && r.hearts > 0;
  if (r.phase == DR_PARTNER) ok &= r.partner[0].dex != 0;
  if (r.phase >= DR_MAP && r.phase <= DR_CAMP) ok &= r.team[0].present() && mapOk(r) && r.boss.dex;
  if (r.phase == DR_MAP || r.phase == DR_CAMP || r.phase == DR_RECRUIT)
    ok &= r.floor == DEN_AT_ENTRANCE || r.floor >= DEN_FLOORS || r.col < r.width[r.floor];
  if (r.phase == DR_FIGHT) ok &= k.mon.dex != 0 && (f.state == DEN_ON || f.state == DEN_REPLACE);
  if (r.phase == DR_FIGHT) ok &= f.team[f.active].present();
  if (r.phase == DR_RECRUIT) ok &= r.foe.dex != 0;
  if (!ok) return false;
  out = r;
  return true;
}

static Preferences gDenPrefs;   // its own handle, never copied
static bool gDenOpen = false;
static uint32_t gDenGen = 0;

void denRunBegin() {
  gDen = DenRun();
  gDenGen = 0;
  if (!forkFeatures()) return;
  if (!gDenOpen) gDenOpen = gDenPrefs.begin("tamapoke", false);
  if (!gDenOpen) {
    Serial.println("save: NVS would not open for the Den record");
    return;
  }
  static uint8_t buf[DEN_BLOB_CAP];
  const uint16_t n = ckptReadNewest(gDenPrefs, "denA", "denB", DEN_MAGIC, buf, sizeof(buf));
  if (!n) return;
  gDenGen = ckptRd32(buf + 8);
  // A record this build cannot read loses the run, never the day's free run.
  if (!denDecode(buf, n, gDen))
    Serial.println("save: the Den record did not decode; the run is dropped");
}

bool denRunSave() {
  if (!forkFeatures() || !gDenOpen) return false;
  static uint8_t buf[DEN_BLOB_CAP];
  const uint32_t next = gDenGen + 1;
  const uint16_t n = denEncode(gDen, buf, sizeof(buf), next);
  if (!n) return false;
  const char *key = ckptSlot(next, "denA", "denB");
  if (gDenPrefs.putBytes(key, buf, n) != n) {
    Serial.printf("save: the Den record (%s) did not write\n", key);
    return false;
  }
  gDenGen = next;
  return true;
}

// --- the serial console ---

static const char *const PHASE_WORD[DR_PHASES] = { "IDLE", "PARTNER", "MAP", "FIGHT", "RECRUIT", "CAMP", "OVER" };

static void printMember(uint8_t i, const DenMember &t) {
  Serial.printf(" %u %s L%u hp %u/%u", i + 1, DEX_TBL[t.m.dex].name, t.c.level, t.c.hp, t.c.maxHp);
  if (t.m.shiny) Serial.print(" *");
  if (!t.c.hp) Serial.print(" (down)");
  if (denCanEvolve(t)) Serial.print(" (can evolve)");
  Serial.println();
}

void denRunPrint() {
  const DenRun &r = gDen;
  Serial.printf("den run: %s  layer %u  hearts %u/%u  seed %lu\n", PHASE_WORD[r.phase % DR_PHASES],
                r.layer + 1, r.hearts, DEN_HEARTS, (unsigned long)r.seed);
  if (r.phase == DR_IDLE) return;
  if (r.phase == DR_PARTNER) {
    for (uint8_t i = 0; i < DEN_PARTNERS; i++)
      Serial.printf(" partner %u: %s\n", i + 1, DEX_TBL[r.partner[i].dex].name);
    return;
  }
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    if (r.team[i].present()) printMember(i, r.team[i]);
  if (r.phase == DR_OVER) {
    Serial.println(r.won ? "the Den is cleared" : "the run is over");
    return;
  }
  Serial.printf(" boss: %s L%u\n", DEX_TBL[r.boss.dex].name, denFoeLevel(r.layer, DEN_FLOORS));
  const uint8_t ch = denChoices(r);
  for (int f = DEN_FLOORS - 1; f >= 0; f--) {
    Serial.printf(" %u ", f + 1);
    for (uint8_t c = 0; c < r.width[f]; c++) {
      const DenNode &n = r.map[f][c];
      const bool here = r.floor == f && r.col == c;
      const bool open = r.phase == DR_MAP && ((r.floor == DEN_AT_ENTRANCE && f == 0) ||
                        (r.floor != DEN_AT_ENTRANCE && f == r.floor + 1)) && ((ch >> c) & 1);
      Serial.printf(" %c%c%c", here ? '[' : open ? '<' : ' ', n.kind == DN_CAMP ? 'C' : 'F',
                    here ? ']' : open ? '>' : ' ');
      Serial.print(f + 1 < DEN_FLOORS ? "->" : "  ");
      for (uint8_t j = 0; j < DEN_COLS; j++)
        Serial.printf("%c", f + 1 < DEN_FLOORS && ((n.next >> j) & 1) ? '1' + j : ' ');
    }
    Serial.println();
  }
  if (r.phase == DR_MAP && r.floor != DEN_AT_ENTRANCE && r.floor >= DEN_FLOORS - 1)
    Serial.println(" next: the boss (DEN RUN GO 1)");
  if (r.phase == DR_FIGHT) denPrint(r.fight);
  if (r.phase == DR_RECRUIT)
    Serial.printf(" recruit %s L%u? DEN RUN RECRUIT <slot> | SKIP\n", DEX_TBL[r.foe.dex].name, r.foeLevel);
  if (r.phase == DR_CAMP) {
    Serial.println(" camp: DEN RUN CAMP REST | CAMP EVOLVE <who> [option]");
    for (uint8_t i = 0; i < DEN_TEAM; i++) {
      if (!denCanEvolve(r.team[i])) continue;
      int16_t to[DEN_EVO_MAX];
      const uint8_t n = denEvoOptions(r.team[i].m.dex, to, DEN_EVO_MAX);
      Serial.printf("  %u ->", i + 1);
      for (uint8_t o = 0; o < n && o < DEN_EVO_MAX; o++) Serial.printf(" %u:%s", o + 1, DEX_TBL[to[o]].name);
      Serial.println();
    }
  }
}

bool denRunSerial(const char *line, uint32_t day) {
  if (strncmp(line, "DEN RUN", 7) != 0) return false;
  const char *a = line + 7;
  while (*a == ' ') a++;
  DenTurn t;
  t.n = 0;
  const DenFight before = gDen.fight;   // names the turn's actors after the fight is gone
  bool ok = true;
  if (!strncmp(a, "START", 5)) {
    unsigned long seed = 0;
    if (sscanf(a + 5, "%lu", &seed) != 1 || !seed)
      seed = ((uint32_t)random(65536) << 16) | (uint32_t)random(65536);
    ok = denStart(day, (uint32_t)seed);
  } else if (!strncmp(a, "PARTNER", 7)) {
    ok = denPickPartner((uint8_t)(atoi(a + 7) - 1));
  } else if (!strncmp(a, "GO", 2)) {
    ok = denGo((uint8_t)(atoi(a + 2) - 1));
  } else if (!strncmp(a, "MOVE", 4)) {
    ok = denRunAct(DEN_ACT_MOVE, (uint8_t)(atoi(a + 4) - 1), t);
  } else if (!strncmp(a, "GUARD", 5)) {
    ok = denRunAct(DEN_ACT_GUARD, 0, t);
  } else if (!strncmp(a, "SWAP", 4)) {
    ok = denRunAct(DEN_ACT_SWAP, (uint8_t)(atoi(a + 4) - 1), t);
  } else if (!strncmp(a, "RECRUIT", 7)) {
    const char *s = a + 7;
    while (*s == ' ') s++;
    ok = denRecruit(!strncmp(s, "SKIP", 4) ? DEN_KEEP_NONE : (uint8_t)(atoi(s) - 1));
  } else if (!strncmp(a, "CAMP", 4)) {
    const char *s = a + 4;
    while (*s == ' ') s++;
    if (!strncmp(s, "REST", 4)) ok = denCamp(DEN_CAMP_REST);
    else if (!strncmp(s, "EVOLVE", 6)) {
      int who = 0, opt = 1;
      sscanf(s + 6, "%d %d", &who, &opt);
      ok = denCamp(DEN_CAMP_EVOLVE, (uint8_t)(who - 1), (uint8_t)(opt - 1));
    } else ok = false;
  } else if (!strncmp(a, "QUIT", 4)) {
    ok = denForfeit();
  } else if (*a) {
    Serial.println("DEN RUN START [seed] | PARTNER <n> | GO <col> | MOVE <n> | GUARD | SWAP <n> |");
    Serial.println("        RECRUIT <slot>|SKIP | CAMP REST | CAMP EVOLVE <who> [opt] | QUIT | KEEP <n>|NONE");
    Serial.println("DONE");
    return true;
  }
  if (!ok) Serial.println("not now");
  if (t.n) denPrintTurn(before, t);
  denRunPrint();
  Serial.println("DONE");
  return true;
}
