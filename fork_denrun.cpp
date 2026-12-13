// The Deep Den's run. See fork_denrun.h for the rules and
// android/ROGUELIKE_PLAN.md sections 4 and 9 for why they are these.
#include "fork_denrun.h"
#include "fork.h"
#include "ckpt.h"
#include "pet.h"
#include "moves.h"
#include "evo_rules.h"
#include "wild.h"
#include "types.h"
#include "fork_i18n.h"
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
enum : uint32_t { SALT_MAP = 1, SALT_PARTNER, SALT_BOSS, SALT_NODE, SALT_FIGHT, SALT_SPOILS, SALT_MART,
                   SALT_STEAL, SALT_MARTSPOT, SALT_EVENT, SALT_CHOICE, SALT_WEATHER, SALT_THEME };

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
  denMakeMapAt(seed, layer, 0, map, width);
}

void denMakeMapAt(uint32_t seed, uint8_t layer, uint8_t heat, DenNode map[DEN_FLOORS][DEN_COLS],
                  uint8_t width[DEN_FLOORS]) {
  // DH_ALPHAS: twice the alphas, from floor 2. Only that share moves, and the
  // base game's maps stay exactly as they were.
  const bool moreAlphas = denHeatRule(heat, DH_ALPHAS);
  const uint32_t alphaPct = moreAlphas ? 2 * DEN_ALPHA_PCT : DEN_ALPHA_PCT;
  const uint8_t alphaFloor = moreAlphas ? 1 : 2;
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
  // Kinds: a FIGHT first and a CAMP before the boss; a CAMP never follows a
  // CAMP nor a MART a MART; no ALPHA on floors 1-2. One roll a node picks
  // among CAMP, MART, ALPHA and EVENT by their shares, so each keeps its own.
  bool mart = false;
  for (uint8_t f = 0; f < DEN_FLOORS; f++)
    for (uint8_t i = 0; i < width[f]; i++) {
      uint8_t k = DN_FIGHT;
      if (f == DEN_FLOORS - 1) k = DN_CAMP;
      else if (f > 0) {
        bool afterCamp = false, afterMart = false;
        for (uint8_t p = 0; p < width[f - 1]; p++)
          if ((map[f - 1][p].next >> i) & 1) {
            afterCamp |= map[f - 1][p].kind == DN_CAMP;
            afterMart |= map[f - 1][p].kind == DN_MART;
          }
        const uint32_t roll = g.below(100);
        if (roll < DEN_CAMP_PCT) {
          if (f < DEN_FLOORS - 2 && !afterCamp) k = DN_CAMP;
        } else if (roll < DEN_CAMP_PCT + DEN_MART_PCT) {
          if (!afterMart) k = DN_MART;
        } else if (roll < DEN_CAMP_PCT + DEN_MART_PCT + alphaPct) {
          if (f >= alphaFloor) k = DN_ALPHA;
        } else if (roll < DEN_CAMP_PCT + DEN_MART_PCT + alphaPct + DEN_EVENT_PCT) {
          k = DN_EVENT;
        }
      }
      mart |= k == DN_MART;
      map[f][i].kind = k;
    }
  // Every layer has a MART: if none was rolled, one node on floors 3-6
  // becomes one (nothing it replaces can break a rule: there are no MARTs to
  // follow, and removing a CAMP never puts two in a row).
  if (!mart) {
    DenRng h(seed, SALT_MARTSPOT, layer);
    const uint8_t f = (uint8_t)(2 + h.below(4));
    map[f][h.below(width[f])].kind = DN_MART;
  }
}

uint8_t denFoeLevel(uint8_t layer, uint8_t floor) {
  const uint16_t span = DEN_LAYERS * (DEN_FLOORS + 1) - 1;
  const uint16_t at = (uint16_t)layer * (DEN_FLOORS + 1) + (floor > DEN_FLOORS ? DEN_FLOORS : floor);
  uint16_t lvl = (DEN_START_LEVEL - DEN_FOE_LAG) + at * DEN_FOE_RAMP / span;
  if (floor >= DEN_FLOORS) lvl += DEN_BOSS_LEVELS;
  return (uint8_t)(lvl > MAX_LEVEL ? MAX_LEVEL : lvl);
}

// --- who may appear ---

static uint16_t bst(int16_t d);

static bool notSpecial(int16_t dex) {
  return DEX_TBL[dex].rarity != R_LEGENDARIO && !forkIsMythical(dex) && !advIsBoxLegend(dex);
}

// A form nobody evolves into: where a wild foe's line starts.
static bool baseForm(int16_t dex) {
  return advDrawable(dex) && DEX_TBL[dex].rarity != R_EVO && notSpecial(dex);
}

// A partner is chosen for the forms ahead of it, so one whose next form has
// no sprite (MORELULL, PIDOVE...) is never offered: it would never evolve.
bool denPartnerOk(int16_t dex) {
  return dex >= 1 && dex <= DEX_COUNT && baseForm(dex) && !denEvoDeadEnd(dex) &&
         DEX_TBL[dex].evolvesTo != 0 &&
         bst(dex) >= DEN_PARTNER_BST && advCanAttackAt(dex, DEN_START_LEVEL);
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

bool denEvoDeadEnd(int16_t dex) {
  return dex >= 1 && dex <= DEX_COUNT && DEX_TBL[dex].evolvesTo != 0 && denEvoOptions(dex, nullptr, 0) == 0;
}

bool denCanEvolve(const DenMember &t) {
  return t.present() && t.c.level >= DEX_TBL[t.m.dex].evolveLevel &&
         denEvoOptions(t.m.dex, nullptr, 0) > 0;
}

static void rollIvs(AdvMon &m, DenRng &g, uint8_t lo, uint8_t span) {
  for (uint8_t &v : m.iv) v = (uint8_t)(lo + g.below(span));
}

// --- the layers ---

const DenLayer DEN_LAYER_TBL[DEN_LAYERS] = {
  { FS_DEN_LAYER1, { T_GRASS, T_BUG, T_POISON }, DEN_WX_RAIN },
  { FS_DEN_LAYER2, { T_ROCK, T_STEEL, T_ICE }, DEN_WX_SAND },
  { FS_DEN_LAYER3, { T_FIRE, T_DRAGON, T_DARK }, DEN_WX_SUN },
};

bool denThemeHas(uint8_t layer, int16_t dex) {
  if (layer >= DEN_LAYERS || dex < 1 || dex > DEX_COUNT) return false;
  for (uint8_t t : DEN_LAYER_TBL[layer].types)
    if (DEX_TBL[dex].type1 == t || DEX_TBL[dex].type2 == t) return true;
  return false;
}

uint8_t denFloorWeather(uint32_t seed, uint8_t layer, uint8_t floor) {
  if (layer >= DEN_LAYERS || floor == 0 || floor >= DEN_FLOORS) return DEN_WX_NONE;
  DenRng g(seed, SALT_WEATHER, layer, floor);
  return g.below(100) < DEN_WX_FLOOR_PCT ? DEN_LAYER_TBL[layer].weather : DEN_WX_NONE;
}

uint8_t denBossTypesShown(const DenRun &r) {
  return r.floor != DEN_AT_ENTRANCE && r.floor >= DEN_BOSS_TYPE2_FLOOR ? 2 : 1;
}

void denBossBarriers(uint8_t phases, uint8_t out[RAID_BARRIERS_MAX]) {
  for (uint8_t i = 0; i < RAID_BARRIERS_MAX; i++) out[i] = 0;
  if (phases > RAID_BARRIERS_MAX + 1) phases = RAID_BARRIERS_MAX + 1;
  for (uint8_t i = 1; i < phases; i++) out[i - 1] = (uint8_t)(100 - 100 * i / phases);
}

// `theme`: a layer whose types the pick must have (DEN_LAYERS: any).
static int16_t pickWhere(DenRng &g, bool (*ok)(int16_t, uint8_t), uint8_t lvl, uint8_t theme = DEN_LAYERS) {
  auto fits = [&](int16_t d) { return ok(d, lvl) && (theme >= DEN_LAYERS || denThemeHas(theme, d)); };
  uint16_t n = 0;
  for (int16_t d = 1; d <= DEX_COUNT; d++) n += fits(d) ? 1 : 0;
  if (!n) return 0;
  uint32_t k = g.below(n);
  for (int16_t d = 1; d <= DEX_COUNT; d++)
    if (fits(d) && k-- == 0) return d;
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
// The partners a run is offered: denPartnerOk(), from the generations its
// explorer rank has opened.
static bool partnerOk(int16_t d, uint8_t) { return denPartnerOk(d) && d <= denPartnerDexMax(gDen.rank); }
static bool bossOk(int16_t d, uint8_t lvl) {
  return advDrawable(d) && DEX_TBL[d].evolvesTo == 0 && notSpecial(d) && advCanAttackAt(d, lvl) &&
         bst(d) <= denBstCap(lvl, true);
}

// A wild foe: a line's first form, evolved as far as the level allows
// (choosing a branch by the roll), and able to attack at that level.
// `layer`: DEN_THEME_PCT of the time the line starts in its types (DEN_LAYERS:
// never).
static void rollFoe(AdvMon &m, DenRng &g, uint8_t lvl, uint8_t layer) {
  m = AdvMon();
  const uint8_t theme = layer < DEN_LAYERS && g.below(100) < DEN_THEME_PCT ? layer : DEN_LAYERS;
  for (uint8_t tries = 0; tries < 32; tries++) {
    int16_t d = pickWhere(g, baseOk, lvl, tries < 16 ? theme : DEN_LAYERS);
    if (!d) d = pickWhere(g, baseOk, lvl);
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

// DH_LEGEND's last boss: a box legendary that can be drawn and can attack.
static bool legendOk(int16_t d, uint8_t lvl) { return advIsBoxLegend(d) && advDrawable(d) && advCanAttackAt(d, lvl); }

static void rollBoss(DenRun &r) {
  DenRng g(r.seed, SALT_BOSS, r.layer);
  r.boss = AdvMon();
  const uint8_t lvl = denRunFoeLevel(r, DEN_FLOORS);
  if (denHeatRule(r.heat, DH_LEGEND) && r.layer + 1 == DEN_LAYERS) {
    r.boss.dex = pickWhere(g, legendOk, lvl, r.layer);
    if (!r.boss.dex) r.boss.dex = pickWhere(g, legendOk, lvl);
    if (r.boss.dex) {
      rollIvs(r.boss, g, 20, 12);
      return;
    }
  }
  r.boss.dex = pickWhere(g, bossOk, lvl, r.layer);   // the layer's types, if any fits
  if (!r.boss.dex) r.boss.dex = pickWhere(g, bossOk, lvl);
  rollIvs(r.boss, g, 10, 22);
}

// --- charms, dust ---

uint8_t denCharmCount(const DenRun &r) {
  uint8_t n = 0;
  while (n < DEN_CHARMS_MAX && r.charms[n]) n++;
  return n;
}

DenMods denRunMods(const DenRun &r) { return denModsFor(r.charms, denCharmCount(r), r.trait); }

uint16_t denDustFor(const DenRun &r, uint16_t base) {
  const uint32_t v = (uint32_t)base * (100 + denFxSum(r.charms, denCharmCount(r), r.trait, FX_DUST)) / 100;
  return (uint16_t)(v > 0xFFFF ? 0xFFFF : v);
}

static bool addCharm(DenRun &r, uint8_t id);

static void addDust(DenRun &r, uint16_t base) {
  const uint32_t v = (uint32_t)r.dust + denDustFor(r, base);
  r.dust = (uint16_t)(v > 0xFFFF ? 0xFFFF : v);
}

static bool hasCharm(const DenRun &r, uint8_t id) {
  for (uint8_t c : r.charms)
    if (c == id) return true;
  return false;
}

static void newLayer(DenRun &r) {
  denMakeMapAt(r.seed, r.layer, r.heat, r.map, r.width);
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

uint8_t denLearnable(int16_t dex, uint8_t lvl, uint8_t *out, uint8_t max) {
  if (dex < 1 || dex > DEX_COUNT) return 0;
  int16_t line[1 + PRE_EVO_MAX];
  line[0] = dex;
  const uint8_t forms = 1 + preEvolutions(dex, line + 1, PRE_EVO_MAX);
  uint8_t w = 0;
  for (uint8_t f = 0; f < forms; f++)
    for (uint8_t i = 0; i < learnCount(line[f]); i++) {
      if (moveUnlockLevel(line[f], i) > lvl) continue;
      const uint8_t mv = learnMove(line[f], i);
      if (!mv || mv >= MOVE_COUNT || mv == MV_STRUGGLE) continue;
      bool dup = false;
      for (uint8_t j = 0; j < w && !dup; j++) dup = out && out[j] == mv;
      if (dup) continue;
      if (out && w >= max) return w;
      if (out) out[w] = mv;
      w++;
    }
  return w;
}

bool denCanLearn(const DenMember &t, uint8_t mv) {
  if (!t.present() || !mv || mv >= MOVE_COUNT) return false;
  uint8_t all[MOVE_COUNT];
  const uint8_t n = denLearnable(t.m.dex, t.c.level, all, sizeof(all));
  for (uint8_t i = 0; i < n; i++)
    if (all[i] == mv) return true;
  return false;
}

bool denCanTeach(const DenRun &r, uint8_t who, uint8_t mv) {
  return who < DEN_TEAM && r.team[who].present() && !known(r.team[who].c, mv) && denCanLearn(r.team[who], mv);
}

// A level up's move for a member with no empty slot: it waits for the player.
static void queueLearn(DenRun &r, uint8_t who, uint8_t mv) {
  for (uint8_t i = 0; i < r.learnN; i++)
    if (r.learn[i].who == who && r.learn[i].mv == mv) return;
  if (r.learnN >= DEN_LEARN_MAX) return;   // the TUTOR still has it
  DenLearn &q = r.learn[r.learnN++];
  q.who = who;
  q.dex = r.team[who].m.dex;
  q.mv = mv;
}

static bool learnLive(const DenRun &r, const DenLearn &q) {
  return q.who < DEN_TEAM && r.team[q.who].present() && r.team[q.who].m.dex == q.dex &&
         denCanTeach(r, q.who, q.mv);
}

static void popLearn(DenRun &r) {
  if (!r.learnN) return;
  for (uint8_t i = 0; i + 1 < r.learnN; i++) r.learn[i] = r.learn[i + 1];
  r.learn[--r.learnN] = DenLearn();
}

const DenLearn *denLearnNext() {
  DenRun &r = gDen;
  while (r.learnN && !learnLive(r, r.learn[0])) popLearn(r);
  return r.learnN ? &r.learn[0] : nullptr;
}

bool denLearnAnswer(uint8_t slot) {
  DenRun &r = gDen;
  const DenLearn *q = denLearnNext();
  if (!q || (slot >= MOVE_SLOTS && slot != DEN_LEARN_SKIP)) return false;
  if (slot != DEN_LEARN_SKIP) r.team[q->who].c.moves[slot] = q->mv;
  popLearn(r);
  denRunSave();
  return true;
}

static void setMember(DenMember &t, const AdvMon &m, uint8_t lvl) {
  t.m = m;
  t.m.form = 0;
  advBuild(t.c, t.m, lvl, false);
}

// Rebuilds the stats at a new level or species, keeping the moves it has and
// filling empty slots only; a level-up move with no slot free joins the LEARN
// queue (the main game's level-up rule: real level-up moves, never TMs). HP
// rises by what the maximum rose, and a creature that is down stays down.
static void rebuild(DenRun &r, uint8_t who, int16_t dex, uint8_t lvl, bool heal) {
  DenMember &t = r.team[who];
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
    if (ul <= old.level || ul > lvl) continue;
    const uint8_t mv = learnMove(dex, i);
    putInEmpty(c, mv);
    if (learnLevel(dex, i) > 0 && mv && mv < MOVE_COUNT && mv != MV_STRUGGLE && !known(c, mv))
      queueLearn(r, who, mv);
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

// `n` levels for everyone (a floor walked, a boss beaten), and with
// `catchUp`, one more for a creature below the foe it just beat: recruits
// can join below the floors, and without it they fall hopelessly behind
// (den_sim).
static void levelUp(DenRun &r, uint8_t n, bool catchUp) {
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    const DenMember &t = r.team[i];
    if (!t.present()) continue;
    const uint16_t lvl = t.c.level + n + (catchUp && t.c.level < r.foeLevel ? DEN_CATCH_UP : 0);
    if (lvl == t.c.level) continue;
    rebuild(r, i, t.m.dex, (uint8_t)(lvl > MAX_LEVEL ? MAX_LEVEL : lvl), false);
  }
}

// A step onto any node: the creatures standing heal DEN_WALK_PCT, as in a
// Mystery Dungeon, so one lost fight is not every fight after it.
static void walkHeal(DenRun &r) {
  for (DenMember &t : r.team)
    if (t.present() && t.c.hp) {
      const uint32_t hp = t.c.hp + (uint32_t)t.c.maxHp * DEN_WALK_PCT / 100;
      t.c.hp = (uint16_t)(hp > t.c.maxHp ? t.c.maxHp : hp);
    }
}

static void reviveDown(DenRun &r) {
  for (DenMember &t : r.team)
    if (t.present() && !t.c.hp) {
      const uint32_t hp = (uint32_t)t.c.maxHp * DEN_REVIVE_PCT / 100;
      t.c.hp = (uint16_t)(hp ? hp : 1);
    }
}

// --- the draft and the mart's shelf ---

// Somebody on the team could take `mv`: the draft never offers a move nobody
// can learn.
static bool anyoneCanTake(const DenRun &r, uint8_t mv) {
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    if (denCanTeach(r, i, mv)) return true;
  return false;
}

static bool teamHasType(const DenRun &r, uint8_t type) {
  for (const DenMember &t : r.team)
    if (t.present() && (DEX_TBL[t.m.dex].type1 == type || DEX_TBL[t.m.dex].type2 == type)) return true;
  return false;
}

static bool teamUsesType(const DenRun &r, uint8_t type) {
  for (const DenMember &t : r.team)
    if (t.present())
      for (uint8_t m : t.c.moves)
        if (m && m < MOVE_COUNT && MOVE_TBL[m].cat != MC_STATUS && MOVE_TBL[m].type == type) return true;
  return false;
}

// A move worth drafting: deeper layers and rare drafts reach harder hitters.
// Pools, by the roll: a move of the team's own types (most often), any type
// (coverage), or a self-boost or a heal (a setup move, which STALE makes
// worth a turn). Only a move somebody can learn and does not know, never
// STRUGGLE; if no pool has one in its power window, any such attack (POOL_LEARN).
enum : uint8_t { POOL_STAB, POOL_ANY, POOL_SETUP, POOL_LEARN };
static bool movePool(const DenRun &r, uint8_t mv, uint8_t pool, bool rare, uint8_t avoid) {
  if (!mv || mv >= MOVE_COUNT || mv == MV_STRUGGLE || mv == avoid || !anyoneCanTake(r, mv)) return false;
  const MoveEntry &e = MOVE_TBL[mv];
  if (pool == POOL_LEARN) return e.cat != MC_STATUS && e.power;
  if (pool == POOL_SETUP)
    return e.cat == MC_STATUS && ((e.effect == EF_STAGE && e.target == TG_SELF && e.stages > 0) ||
                                  e.effect == EF_HEAL);
  if (e.cat == MC_STATUS || !e.power) return false;
  static const uint8_t LO[DEN_LAYERS] = { 40, 55, 65 }, HI[DEN_LAYERS] = { 80, 100, 150 };
  const uint8_t L = r.layer < DEN_LAYERS ? r.layer : DEN_LAYERS - 1;
  const uint16_t lo = LO[L] + (rare ? 15 : 0), hi = HI[L] + (rare ? 30 : 0);
  if (e.power < lo || e.power > hi) return false;
  return pool == POOL_ANY || teamHasType(r, e.type);
}

static uint8_t rollMove(const DenRun &r, DenRng &g, bool rare, uint8_t avoid) {
  const uint32_t roll = g.below(6);
  uint8_t order[4] = { POOL_STAB, POOL_ANY, POOL_SETUP, POOL_LEARN };
  if (roll == 4) { order[0] = POOL_ANY; order[1] = POOL_STAB; }
  if (roll == 5) { order[0] = POOL_SETUP; order[2] = POOL_STAB; }
  for (uint8_t pool : order) {
    uint16_t n = 0;
    for (uint8_t mv = 1; mv < MOVE_COUNT; mv++) n += movePool(r, mv, pool, rare, avoid) ? 1 : 0;
    if (!n) continue;
    uint32_t k = g.below(n);
    for (uint8_t mv = 1; mv < MOVE_COUNT; mv++)
      if (movePool(r, mv, pool, rare, avoid) && k-- == 0) return mv;
  }
  return 0;
}

// A charm not held yet; a type booster only for a type the team attacks
// with. `rare` draws from the rare shelf if it has anything left; a common
// draw is rare one time in ten.
static bool charmOk(const DenRun &r, uint8_t id, bool rare, uint8_t avoid) {
  if (!id || id >= DEN_CHARM_COUNT || id == avoid || hasCharm(r, id) || DEN_CHARMS[id].rare != rare) return false;
  if (!denCharmOpen(r.rank, id)) return false;   // an explorer rank opens it
  const DenCharm &c = DEN_CHARMS[id];
  return c.fx != FX_TYPE || teamUsesType(r, c.param);
}

// `anyRoom`: roll one even when the bag is full (an event shows its prize
// whether or not it would fit).
static uint8_t rollCharm(const DenRun &r, DenRng &g, bool rare, uint8_t avoid = 0, bool anyRoom = false) {
  if (!anyRoom && denCharmCount(r) >= DEN_CHARMS_MAX) return 0;
  if (!rare && g.below(10) == 0) rare = true;
  for (uint8_t pass = 0; pass < 2; pass++, rare = !rare) {
    uint16_t n = 0;
    for (uint8_t id = 1; id < DEN_CHARM_COUNT; id++) n += charmOk(r, id, rare, avoid) ? 1 : 0;
    if (!n) continue;
    uint32_t k = g.below(n);
    for (uint8_t id = 1; id < DEN_CHARM_COUNT; id++)
      if (charmOk(r, id, rare, avoid) && k-- == 0) return id;
  }
  return 0;
}

static uint8_t nodeKind(const DenRun &r) {
  if (r.floor >= DEN_FLOORS) return DN_NONE;   // the boss
  if (r.floor == DEN_AT_ENTRANCE) return DN_NONE;
  return r.map[r.floor][r.col].kind;
}

static uint32_t placeOf(const DenRun &r) { return (uint32_t)r.floor * DEN_COLS + r.col; }

// The draft: the foe as a recruit, a move, and a charm (a second move when
// the charms are full, a second charm when nobody can learn a move it lacks).
// Alphas, Kecleon and bosses draft from the rare shelf.
static void rollCards(DenRun &r) {
  DenRng g(r.seed, SALT_SPOILS, r.layer, placeOf(r), r.rerolls);
  const bool rare = r.floor >= DEN_FLOORS || nodeKind(r) == DN_ALPHA || nodeKind(r) == DN_MART ||
                    nodeKind(r) == DN_EVENT;
  for (DenCard &c : r.card) c = DenCard();
  r.card[0].kind = DC_RECRUIT;
  r.card[0].id = (uint16_t)r.foe.dex;
  const uint8_t mv = rollMove(r, g, rare, 0);
  if (mv) { r.card[1].kind = DC_MOVE; r.card[1].id = mv; }
  const uint8_t ch = rollCharm(r, g, rare);
  if (ch) { r.card[2].kind = DC_CHARM; r.card[2].id = ch; }
  else {
    const uint8_t mv2 = rollMove(r, g, rare, mv);
    if (mv2) { r.card[2].kind = DC_MOVE; r.card[2].id = mv2; }
  }
  // nobody can learn a move it lacks (early on, most often): a second charm
  if (!mv && ch && denCharmCount(r) + 1 < DEN_CHARMS_MAX) {
    const uint8_t ch2 = rollCharm(r, g, rare, ch);
    if (ch2) { r.card[1].kind = DC_CHARM; r.card[1].id = ch2; }
  }
}

// Kecleon's shelf: a charm, a revival herb, a move disc, a rare candy, a
// potion, and a MYSTERY charm (rare one time in two), seeded by the place.
static void rollWares(DenRun &r) {
  DenRng g(r.seed, SALT_MART, r.layer, placeOf(r));
  for (DenWare &w : r.ware) w = DenWare();
  r.ware[0].kind = DW_CHARM;
  r.ware[0].id = rollCharm(r, g, false);
  r.ware[1].kind = DW_HERB;
  r.ware[2].kind = DW_DISC;
  r.ware[2].id = rollMove(r, g, false, 0);
  r.ware[3].kind = DW_CANDY;
  r.ware[4].kind = DW_POTION;
  r.ware[5].kind = DW_CHARM;
  r.ware[5].id = rollCharm(r, g, g.below(2) == 0, (uint8_t)r.ware[0].id);
  r.ware[5].hidden = true;
  for (uint8_t i : { 0, 2, 5 })
    if (!r.ware[i].id) r.ware[i] = DenWare();   // nothing left to offer
}

// An event: a story not met yet this run (any, once all have been), seeded
// by the place. Its prize is its own charm unless the team holds it, else a
// rare one; its gift a common one.
static void rollStory(DenRun &r) {
  DenRng g(r.seed, SALT_EVENT, r.layer, placeOf(r));
  // Only the stories the run's explorer rank has opened.
  uint8_t n = 0, open = 0;
  for (uint8_t i = 1; i < DEN_STORY_COUNT; i++)
    if (denStoryOpen(r.rank, i)) {
      open++;
      n += (r.seen >> i) & 1 ? 0 : 1;
    }
  const bool fresh = n > 0;
  if (!fresh) n = open;
  uint32_t k = g.below(n);
  r.story = 0;
  for (uint8_t i = 1; i < DEN_STORY_COUNT && !r.story; i++)
    if (denStoryOpen(r.rank, i) && (!fresh || !((r.seen >> i) & 1)) && k-- == 0) r.story = i;
  r.seen |= 1u << r.story;
  const DenStory &s = DEN_STORIES[r.story];
  r.prize = s.prize && !hasCharm(r, s.prize) ? s.prize : rollCharm(r, g, true, 0, true);
  r.gift = rollCharm(r, g, false, r.prize, true);
}

static void clearStory(DenRun &r) {
  r.story = 0;
  r.prize = 0;
  r.gift = 0;
}

// --- the run ---

uint32_t denStartCost(uint32_t day) { return gDen.freeDay == day ? ADV_RUN_PRICE : 0; }

// --- Heat ---

uint8_t denHeartsMax(const DenRun &r) { return denHeatRule(r.heat, DH_HEARTS) ? DEN_HEARTS - 1 : DEN_HEARTS; }

uint8_t denRunFoeLevel(const DenRun &r, uint8_t floor) {
  const uint16_t lvl = denFoeLevel(r.layer, floor) + (denHeatRule(r.heat, DH_LEVELS) ? 2 : 0);
  return (uint8_t)(lvl > MAX_LEVEL ? MAX_LEVEL : lvl);
}

uint16_t denWareCost(const DenRun &r, uint8_t i) {
  if (i >= DEN_WARES) return 0;
  const uint32_t p = denWarePrice(r.ware[i]);
  return (uint16_t)(denHeatRule(r.heat, DH_MART) ? (p * 125 + 99) / 100 : p);
}

uint8_t denRestPct(const DenRun &r) { return denHeatRule(r.heat, DH_CAMP) ? 25 : DEN_REST_PCT; }

uint8_t denBossPhases(const DenRun &r, uint8_t layer) {
  if (denHeatRule(r.heat, DH_LEGEND) && layer + 1 == DEN_LAYERS) return DEN_BOSS_PHASES + 2;
  return denHeatRule(r.heat, DH_THIRD_PHASE) ? DEN_BOSS_PHASES + 1 : DEN_BOSS_PHASES;
}

uint8_t denAlphaShields(const DenRun &r) {
  return denHeatRule(r.heat, DH_SHIELD) ? DEN_ALPHA_SHIELDS + 1 : DEN_ALPHA_SHIELDS;
}

uint8_t denDepth(const DenRun &r) {
  if (r.won) return DEN_LAYERS * (DEN_FLOORS + 1);
  const uint8_t on = r.floor == DEN_AT_ENTRANCE ? 0 : r.floor >= DEN_FLOORS ? DEN_FLOORS + 1 : (uint8_t)(r.floor + 1);
  // a boss beaten and its draft not yet left: the layer has not ticked over
  return (uint8_t)(r.layer * (DEN_FLOORS + 1) + (r.bosses > r.layer ? DEN_FLOORS + 1 : on));
}

DenRunSummary denSummary(const DenRun &r) {
  DenRunSummary s;
  s.runNo = r.runNo;
  s.heat = r.heat;
  s.daily = r.daily;
  s.day = r.freeDay;
  s.won = r.won;
  s.depth = denDepth(r);
  s.alphas = r.alphas;
  s.bosses = r.bosses;
  s.partnerType = r.trait;   // a trait id IS the partner's first type + 1 (fork_denloot.h)
  s.bestHit = r.bestHit;
  s.bestHitDex = r.bestHitDex;
  s.bestHitMv = r.bestHitMv;
  return s;
}

static bool startRun(uint32_t day, uint32_t seed, uint8_t heat, bool daily) {
  if (gDen.phase != DR_IDLE || heat > DEN_HEAT_MAX) return false;
  if (daily ? !denDailyOpen(gDenMeta, day) : heat > denHeatOpen(gDenMeta)) return false;
  DenRun &r = gDen;
  r = DenRun();
  r.freeDay = day;
  r.seed = seed ? seed : 1;
  r.heat = heat;
  r.daily = daily;
  // A Daily Dive opens everything, so every player draws the same run.
  r.rank = daily ? (uint8_t)DEN_RANK_ALL : denRankFor(gDenMeta.xp);
  r.hearts = denHeartsMax(r);
  r.dust = denStartDust(r.rank);
  r.freeRerolls = denFreeRerolls(r.rank);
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
  r.runNo = denMetaStart(daily, day);
  denRunSave();
  return true;
}

bool denStart(uint32_t day, uint32_t seed, uint8_t heat) { return startRun(day, seed, heat, false); }

bool denStartDaily(uint32_t day) { return startRun(day, denDailySeed(day), DEN_DAILY_HEAT, true); }

bool denPickPartner(uint8_t i) {
  DenRun &r = gDen;
  if (r.phase != DR_PARTNER || i >= DEN_PARTNERS || !r.partner[i].dex) return false;
  setMember(r.team[0], r.partner[i], DEN_START_LEVEL);
  r.trait = denTraitFor(r.partner[i].dex);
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

enum : uint8_t { FOE_PLAIN, FOE_ALPHA, FOE_BOSS };

static void beginFight(DenRun &r, uint8_t kind) {
  r.fightNo++;
  Combatant team[DEN_TEAM];
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    if (r.team[i].present()) team[i] = r.team[i].c;
    else team[i].dex = 0;
  Combatant foe;
  advBuild(foe, r.foe, r.foeLevel, false);
  uint32_t hp = foe.maxHp;
  if (kind == FOE_BOSS) hp = hp * DEN_BOSS_HP_PCT / 100;
  if (kind == FOE_ALPHA) hp = hp * DEN_ALPHA_HP_PCT / 100;
  foe.maxHp = foe.hp = (uint16_t)(hp > 0xFFFF ? 0xFFFF : hp);
  const DenMods mods = denRunMods(r);
  diceOn(r, 0xFFFF);
  // DH_SMART_FOES / DH_SMART_BOSS: the hard-mode AI plays the matchup.
  const bool smart = denHeatRule(r.heat, kind == FOE_BOSS ? DH_SMART_BOSS : DH_SMART_FOES);
  denBegin(r.fight, team, DEN_TEAM, foe, smart, nullptr, &mods);
  if (kind == FOE_ALPHA) {
    static const uint8_t BAR[RAID_BARRIERS_MAX] = { 50, 0, 0 };
    denMakeAlpha(r.fight, denAlphaShields(r), BAR);
  } else if (kind == FOE_BOSS) {
    uint8_t bar[RAID_BARRIERS_MAX];
    denBossBarriers(denBossPhases(r, r.layer), bar);
    denMakeAlpha(r.fight, DEN_BOSS_SHIELDS, bar);
    denMakeBoss(r.fight, denWeatherFor(r.fight.foe.mon, DEN_LAYER_TBL[r.layer].weather));
  }
  // the floor's weather; a boss's comes with its second phase
  r.fight.weather = kind == FOE_BOSS ? DEN_WX_NONE : denFloorWeather(r.seed, r.layer, r.floor);
  diceOff();
  r.phase = DR_FIGHT;
}

bool denGo(uint8_t col) {
  DenRun &r = gDen;
  if (r.phase != DR_MAP || col >= DEN_COLS || !((denChoices(r) >> col) & 1)) return false;
  walkHeal(r);
  if (r.floor != DEN_AT_ENTRANCE && r.floor >= DEN_FLOORS - 1) {
    r.floor = DEN_FLOORS;
    r.col = 0;
    r.foe = r.boss;
    r.foeLevel = denRunFoeLevel(r, DEN_FLOORS);
    beginFight(r, FOE_BOSS);
  } else {
    r.floor = r.floor == DEN_AT_ENTRANCE ? 0 : (uint8_t)(r.floor + 1);
    r.col = col;
    levelUp(r, DEN_FLOOR_LEVELS, false);   // growth comes with the floors, not only the fights
    const uint8_t kind = r.map[r.floor][col].kind;
    if (kind == DN_CAMP) {
      reviveDown(r);
      r.phase = DR_CAMP;
    } else if (kind == DN_MART) {
      rollWares(r);
      r.phase = DR_MART;
    } else if (kind == DN_EVENT) {
      rollStory(r);
      r.phase = DR_EVENT;
    } else {
      const bool alpha = kind == DN_ALPHA;
      r.foeLevel = denRunFoeLevel(r, r.floor);
      if (alpha) r.foeLevel = (uint8_t)(r.foeLevel + DEN_ALPHA_LEVELS);
      DenRng g(r.seed, SALT_NODE, r.layer, r.floor, col);
      rollFoe(r.foe, g, r.foeLevel, r.layer);
      beginFight(r, alpha ? FOE_ALPHA : FOE_PLAIN);
    }
  }
  denRunSave();
  return true;
}

// Knockouts this fight: creatures that came into it standing and are down
// now. The run's own copy of the team is only written back when the fight
// ends, so it still holds who was standing at the start.
static uint8_t knockedOut(const DenRun &r) {
  uint8_t n = 0;
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    n += r.team[i].present() && r.team[i].c.hp && r.fight.team[i].mon.fainted() ? 1 : 0;
  return n;
}

static void copyBack(DenRun &r) {
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    if (r.team[i].present()) r.team[i].c.hp = r.fight.team[i].mon.hp;
  r.fight = DenFight();
}

// The run's end goes into the meta record once (denMetaLog() is keyed by the
// run's number), so a crash before the run's own record is written cannot
// count it twice, and denRunBegin() counts an OVER run that never was.
static void endRun(DenRun &r, bool won) {
  r.won = won;
  r.phase = DR_OVER;
  denMetaLog(denSummary(r));
}

bool denRunAct(uint8_t kind, uint8_t arg, DenTurn &out) {
  DenRun &r = gDen;
  if (r.phase != DR_FIGHT) return false;
  DenFight &f = r.fight;
  const uint8_t koBefore = knockedOut(r);
  diceOn(r, (uint32_t)f.turn * 2 + (f.state == DEN_REPLACE ? 1 : 0));
  const bool ok = denAct(f, kind, arg, out);
  diceOff();
  if (!ok) return false;
  // The journal's best hit: a move of yours, on the foe.
  for (uint8_t i = 0; i < out.n; i++) {
    const DenEvent &e = out.ev[i];
    if (!e.mine || e.guard || e.swapIn || e.endTurn || !e.log.move || e.log.damage <= r.bestHit) continue;
    r.bestHit = e.log.damage;
    r.bestHitMv = e.log.move;
    r.bestHitDex = (uint16_t)f.team[e.who < DEN_TEAM ? e.who : 0].mon.dex;
  }
  const bool alphaFoe = f.foe.alpha && !f.foe.boss;
  // A fight costs ONE heart the moment the first of yours falls in it, and
  // no more however many follow (they stay down until a camp, which is
  // their cost). Every knockout costing one made a team of four a liability:
  // one lost fight took all four hearts (den_sim).
  const uint8_t ko = knockedOut(r);
  const uint8_t was = koBefore < DEN_FIGHT_HEARTS ? koBefore : DEN_FIGHT_HEARTS;
  const uint8_t now = ko < DEN_FIGHT_HEARTS ? ko : DEN_FIGHT_HEARTS;
  const uint8_t lost = (uint8_t)(now - was);
  r.hearts = lost >= r.hearts ? 0 : (uint8_t)(r.hearts - lost);
  const bool boss = r.floor == DEN_FLOORS;
  const bool won = f.state == DEN_WON;
  // Counted before anything can end the run: a last boss beaten on the blow
  // that spends the last heart is still a boss beaten.
  if (won && boss && r.bosses < 0xFF) r.bosses++;
  if (won && alphaFoe && r.alphas < 0xFF) r.alphas++;
  // A fight an event started: winning it gives the story's prize (if the
  // bag has room); either way the story is over once the fight is.
  if (!boss && nodeKind(r) == DN_EVENT && (won || f.state == DEN_LOST || !r.hearts)) {
    if (won && r.hearts) addCharm(r, r.prize);
    clearStory(r);
  }
  if (!r.hearts) {
    // The knockout that spends the last heart ends the run, even on the
    // action that won the fight; only the last boss falling makes it a win.
    copyBack(r);
    endRun(r, won && boss && r.layer + 1 == DEN_LAYERS);
  } else if (won) {
    copyBack(r);
    // Won on the blow that downed the last of yours: nobody is standing, and
    // a step heals only the standing, so the next fight would begin lost with
    // no action to take. The team gets up as it does after a loss.
    bool standing = false;
    for (const DenMember &t : r.team) standing |= t.present() && t.c.hp;
    if (!standing) reviveDown(r);
    r.fightsWon++;
    levelUp(r, boss ? DEN_BOSS_LEVELUP : 0, true);
    if (boss) {
      addDust(r, (uint16_t)(DEN_DUST_BOSS + 10 * r.layer));
      const uint16_t h = r.hearts + DEN_BOSS_HEARTS;   // a layer cleared gives hearts back
      r.hearts = (uint8_t)(h > denHeartsMax(r) ? denHeartsMax(r) : h);
    }
    else {
      const uint16_t d = (uint16_t)(DEN_DUST_FIGHT + DEN_DUST_LAYER * r.layer);
      addDust(r, nodeKind(r) == DN_FIGHT ? d : (uint16_t)(d * DEN_DUST_ALPHA));
    }
    if (boss && r.layer + 1 == DEN_LAYERS) endRun(r, true);
    else {
      r.rerolls = 0;
      rollCards(r);
      r.phase = DR_SPOILS;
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

// A move into team member `who`'s slot `slot`, if it can learn it.
static bool canTeach(const DenRun &r, uint8_t who, uint8_t slot, uint8_t mv) {
  return slot < MOVE_SLOTS && denCanTeach(r, who, mv);
}

// Out of the draft: on to the map, or after a boss, to the next layer.
static void leaveSpoils(DenRun &r) {
  for (DenCard &c : r.card) c = DenCard();
  r.rerolls = 0;
  r.foe = AdvMon();
  if (r.floor >= DEN_FLOORS) {
    r.layer++;
    newLayer(r);
  }
  r.phase = DR_MAP;
}

static bool addCharm(DenRun &r, uint8_t id) {
  const uint8_t n = denCharmCount(r);
  if (!id || id >= DEN_CHARM_COUNT || n >= DEN_CHARMS_MAX || hasCharm(r, id)) return false;
  r.charms[n] = id;
  return true;
}

bool denTake(uint8_t i, uint8_t who, uint8_t slot) {
  DenRun &r = gDen;
  if (r.phase != DR_SPOILS || i >= DEN_CARDS) return false;
  const DenCard c = r.card[i];
  if (c.kind == DC_RECRUIT) {
    if (who > denTeamCount(r) || who >= DEN_TEAM || !r.foe.dex) return false;
    setMember(r.team[who], r.foe, denRecruitLevel(r));
  } else if (c.kind == DC_MOVE) {
    if (!canTeach(r, who, slot, (uint8_t)c.id)) return false;
    r.team[who].c.moves[slot] = (uint8_t)c.id;
  } else if (c.kind == DC_CHARM) {
    if (!addCharm(r, (uint8_t)c.id)) return false;
  } else {
    return false;
  }
  leaveSpoils(r);
  denRunSave();
  return true;
}

// A recruit joins at the foe's level or DEN_RECRUIT_LAG below the team's
// best, whichever is higher. At the foe's own level it would stay level with
// the floors for good, and an even 1v1 is a coin flip a heart rides on.
uint8_t denRecruitLevel(const DenRun &r) {
  uint8_t top = 0;
  for (const DenMember &t : r.team)
    if (t.present() && t.c.level > top) top = t.c.level;
  const int lvl = (int)top - DEN_RECRUIT_LAG;
  return (uint8_t)(lvl > r.foeLevel ? lvl : r.foeLevel);
}

uint16_t denRerollCost(const DenRun &r) {
  return r.freeRerolls ? 0 : (uint16_t)(DEN_REROLL_DUST + DEN_REROLL_STEP * r.rerolls);
}

bool denSkip() {
  DenRun &r = gDen;
  if (r.phase != DR_SPOILS) return false;
  addDust(r, DEN_SKIP_DUST);
  leaveSpoils(r);
  denRunSave();
  return true;
}

bool denReroll() {
  DenRun &r = gDen;
  const uint16_t cost = denRerollCost(r);
  if (r.phase != DR_SPOILS || r.dust < cost || r.rerolls == 0xFF) return false;
  r.dust -= cost;
  if (r.freeRerolls) r.freeRerolls--;   // an explorer rank's, once a run
  r.rerolls++;
  rollCards(r);
  denRunSave();
  return true;
}

uint8_t denTutorOptions(const DenMember &t, uint8_t *out, uint8_t max) {
  if (!t.present()) return 0;
  uint8_t all[MOVE_COUNT];
  const uint8_t n = denLearnable(t.m.dex, t.c.level, all, sizeof(all));
  uint8_t k = 0;
  for (uint8_t i = 0; i < n; i++) {
    if (known(t.c, all[i])) continue;
    if (out && k >= max) break;   // with no `out`, it counts them all (the screen asks that way)
    if (out) out[k] = all[i];
    k++;
  }
  return k;
}

bool denCamp(uint8_t kind, uint8_t who, uint8_t opt, uint8_t slot) {
  DenRun &r = gDen;
  if (r.phase != DR_CAMP) return false;
  if (kind == DEN_CAMP_REST) {
    const uint16_t soothe = denFxSum(r.charms, denCharmCount(r), r.trait, FX_CAMP);
    const uint16_t rest = denRestPct(r);
    const uint16_t pct = soothe > rest ? soothe : rest;
    for (DenMember &t : r.team) {
      if (!t.present()) continue;
      const uint32_t hp = t.c.hp + (uint32_t)t.c.maxHp * pct / 100;
      t.c.hp = (uint16_t)(hp > t.c.maxHp ? t.c.maxHp : hp);
    }
  } else if (kind == DEN_CAMP_TUTOR) {
    if (who >= DEN_TEAM) return false;
    uint8_t mv[DEN_TUTOR_MAX];
    const uint8_t n = denTutorOptions(r.team[who], mv, DEN_TUTOR_MAX);
    if (opt >= n || opt >= DEN_TUTOR_MAX || !canTeach(r, who, slot, mv[opt])) return false;
    r.team[who].c.moves[slot] = mv[opt];
  } else if (kind == DEN_CAMP_DIG) {
    addDust(r, (uint16_t)(DEN_DIG_DUST + 10 * r.layer));
  } else if (kind == DEN_CAMP_EVOLVE) {
    if (who >= DEN_TEAM || !denCanEvolve(r.team[who])) return false;
    int16_t to[DEN_EVO_MAX];
    const uint8_t n = denEvoOptions(r.team[who].m.dex, to, DEN_EVO_MAX);
    if (opt >= n || opt >= DEN_EVO_MAX) return false;
    rebuild(r, who, to[opt], r.team[who].c.level, true);   // evolving heals it
    for (uint8_t i = 0; i < r.learnN; i++)   // what it waited to learn, it still may
      if (r.learn[i].who == who) r.learn[i].dex = to[opt];
  } else {
    return false;
  }
  r.phase = DR_MAP;
  denRunSave();
  return true;
}

// --- the mart ---

bool denWareUsable(const DenRun &r, uint8_t i, uint8_t who, uint8_t slot) {
  if (r.phase != DR_MART || i >= DEN_WARES) return false;
  const DenWare &w = r.ware[i];
  if (w.sold) return false;
  const bool member = who < DEN_TEAM && r.team[who].present();
  switch (w.kind) {
    case DW_CHARM:
      return w.id && w.id < DEN_CHARM_COUNT && !hasCharm(r, (uint8_t)w.id) && denCharmCount(r) < DEN_CHARMS_MAX;
    case DW_HERB: return r.hearts < denHeartsMax(r);
    case DW_DISC: return canTeach(r, who, slot, (uint8_t)w.id);
    case DW_CANDY: return member && r.team[who].c.level < MAX_LEVEL;
    case DW_POTION: return member && r.team[who].c.hp && r.team[who].c.hp < r.team[who].c.maxHp;
    default: return false;
  }
}

static void applyWare(DenRun &r, DenWare &w, uint8_t who, uint8_t slot) {
  switch (w.kind) {
    case DW_CHARM: addCharm(r, (uint8_t)w.id); break;
    case DW_HERB: r.hearts++; break;
    case DW_DISC: r.team[who].c.moves[slot] = (uint8_t)w.id; break;
    case DW_CANDY: {
      DenMember &t = r.team[who];
      const uint16_t lvl = t.c.level + DEN_CANDY_LVLS;
      rebuild(r, who, t.m.dex, (uint8_t)(lvl > MAX_LEVEL ? MAX_LEVEL : lvl), false);
      break;
    }
    case DW_POTION: {
      Combatant &c = r.team[who].c;
      const uint32_t hp = c.hp + (uint32_t)c.maxHp * DEN_POTION_PCT / 100;
      c.hp = (uint16_t)(hp > c.maxHp ? c.maxHp : hp);
      break;
    }
    default: break;
  }
  w.sold = true;
  w.hidden = false;
}

bool denBuy(uint8_t i, uint8_t who, uint8_t slot) {
  DenRun &r = gDen;
  if (!denWareUsable(r, i, who, slot)) return false;
  const uint16_t price = denWareCost(r, i);
  if (r.dust < price) return false;
  r.dust -= price;
  applyWare(r, r.ware[i], who, slot);
  denRunSave();
  return true;
}

bool denSteal(uint8_t i, uint8_t who, uint8_t slot) {
  DenRun &r = gDen;
  if (!denWareUsable(r, i, who, slot)) return false;
  applyWare(r, r.ware[i], who, slot);
  for (DenWare &w : r.ware) w = DenWare();   // the mart is closed to a thief
  DenRng g(r.seed, SALT_STEAL, r.layer, placeOf(r));
  if (g.below(DEN_STEAL_OF) < DEN_STEAL_SEEN) {
    r.foe = AdvMon();
    r.foe.dex = advDrawable(DEN_KECLEON) ? DEN_KECLEON : 0;
    r.foeLevel = (uint8_t)(denRunFoeLevel(r, r.floor) + DEN_KECLEON_LEVELS);
    if (!r.foe.dex) rollFoe(r.foe, g, r.foeLevel, r.layer);
    else rollIvs(r.foe, g, 20, 12);
    beginFight(r, FOE_ALPHA);
  } else {
    r.phase = DR_MAP;
  }
  denRunSave();
  return true;
}

bool denLeave() {
  DenRun &r = gDen;
  if (r.phase != DR_MART) return false;
  for (DenWare &w : r.ware) w = DenWare();
  r.phase = DR_MAP;
  denRunSave();
  return true;
}

// --- events ---

static const DenOption *optionOf(const DenRun &r, uint8_t i) {
  if (r.phase != DR_EVENT || !r.story || r.story >= DEN_STORY_COUNT) return nullptr;
  const DenStory &s = DEN_STORIES[r.story];
  return i < s.options && i < DEN_OPTIONS ? &s.opt[i] : nullptr;
}

uint8_t denOptionWho(const DenRun &r, uint8_t i) {
  const DenOption *o = optionOf(r, i);
  if (!o || o->tag != DT_TEAM) return DEN_KEEP_NONE;
  for (uint8_t k = 0; k < DEN_TEAM; k++) {
    const DenMember &t = r.team[k];
    if (t.present() && t.c.hp && (DEX_TBL[t.m.dex].type1 == o->needType || DEX_TBL[t.m.dex].type2 == o->needType))
      return k;
  }
  return DEN_KEEP_NONE;
}

uint8_t denOptionCharm(const DenRun &r, uint8_t i) {
  const DenOption *o = optionOf(r, i);
  if (!o) return 0;
  switch (o->outcome) {
    case EO_FIGHT: case EO_SNATCH: case EO_LIFT: case EO_WISH: return r.prize;
    case EO_GIFT: return r.gift;
    default: return 0;
  }
}

void denOptionText(const DenRun &r, uint8_t i, char *label, size_t labelCap, char *desc, size_t descCap) {
  const DenOption *o = optionOf(r, i);
  if (label && labelCap) label[0] = 0;
  if (desc && descCap) desc[0] = 0;
  if (!o) return;
  const uint8_t who = denOptionWho(r, i), ch = denOptionCharm(r, i);
  const char *name = who < DEN_TEAM ? DEX_TBL[r.team[who].m.dex].name : typeName(o->needType);
  if (label && labelCap) snprintf(label, labelCap, FT(o->label), name);
  if (desc && descCap) snprintf(desc, descCap, FT(o->desc), DEN_CHARMS[ch < DEN_CHARM_COUNT ? ch : 0].name);
}

static uint16_t stakeOf(const DenRun &r, const DenOption &o) {
  return (uint16_t)((uint32_t)r.dust * o.param / 100);
}

bool denOptionOpen(const DenRun &r, uint8_t i, uint8_t arg) {
  const DenOption *o = optionOf(r, i);
  if (!o) return false;
  if (o->tag == DT_TEAM && denOptionWho(r, i) == DEN_KEEP_NONE) return false;
  const uint8_t ch = denOptionCharm(r, i);
  const bool fits = ch && ch < DEN_CHARM_COUNT && !hasCharm(r, ch) && denCharmCount(r) < DEN_CHARMS_MAX;
  switch (o->outcome) {
    case EO_LEAVE: case EO_SOAK: case EO_FIGHT: return true;
    case EO_SNATCH: case EO_LIFT: case EO_GIFT: return fits;
    case EO_WISH: return fits && r.hearts >= 2;   // a wish never spends the last heart
    case EO_BET: case EO_BET_SURE: return stakeOf(r, *o) >= 1;
    case EO_BATHE: return o->param || !denCharmCount(r) || arg < denCharmCount(r);
    default: return false;
  }
}

// The fight an event starts: its creature, as an alpha a little above the
// floor; a story with no creature (or none drawable) rolls a wild one.
static void storyFight(DenRun &r, DenRng &g) {
  const DenStory &s = DEN_STORIES[r.story];
  r.foeLevel = (uint8_t)(denRunFoeLevel(r, r.floor) + DEN_ALPHA_LEVELS);
  r.foe = AdvMon();
  if (s.dex > 0 && s.dex <= DEX_COUNT && advDrawable(s.dex)) {
    r.foe.dex = s.dex;
    rollIvs(r.foe, g, 15, 17);
  } else {
    rollFoe(r.foe, g, r.foeLevel, r.layer);
  }
  beginFight(r, FOE_ALPHA);
}

static void hurtStanding(DenRun &r, uint8_t pct, DenOutcome &out) {
  for (uint8_t k = 0; k < DEN_TEAM; k++) {
    Combatant &c = r.team[k].c;
    if (!r.team[k].present() || !c.hp) continue;
    const uint32_t cut = (uint32_t)c.maxHp * pct / 100;
    c.hp = (uint16_t)(c.hp > cut + 1 ? c.hp - cut : 1);   // an event never knocks anyone out
    out.hurt |= (uint8_t)(1u << k);
  }
}

bool denChoose(uint8_t i, uint8_t arg, DenOutcome *outp) {
  DenRun &r = gDen;
  if (!denOptionOpen(r, i, arg)) return false;
  DenOutcome out;
  const DenOption &o = *optionOf(r, i);
  DenRng g(r.seed, SALT_CHOICE, r.layer, placeOf(r), i);
  switch (o.outcome) {
    case EO_FIGHT:
      out.fight = true;
      break;
    case EO_SNATCH:
      if (g.below(DEN_SNATCH_OF) == 0) {
        out.lucky = true;
        addCharm(r, r.prize);
        out.got = r.prize;
      } else {
        hurtStanding(r, DEN_SNATCH_HURT, out);
        out.fight = true;
      }
      break;
    case EO_LIFT: case EO_WISH: case EO_GIFT: {
      const uint8_t ch = denOptionCharm(r, i);
      addCharm(r, ch);
      out.got = ch;
      if (o.outcome == EO_WISH) r.hearts--;
      break;
    }
    case EO_BET: case EO_BET_SURE: {
      const uint16_t stake = stakeOf(r, o);
      if (o.outcome == EO_BET_SURE || g.below(DEN_BET_OF) == 0) {
        out.lucky = true;
        const uint32_t d = (uint32_t)r.dust + stake;
        r.dust = (uint16_t)(d > 0xFFFF ? 0xFFFF : d);
        out.dust = stake;
      } else {
        r.dust -= stake;
        out.dust = -(int32_t)stake;
      }
      break;
    }
    case EO_BATHE: {
      const uint8_t n = denCharmCount(r);
      if (!o.param && n) {
        out.lost = r.charms[arg];
        for (uint8_t k = arg; k + 1 < DEN_CHARMS_MAX; k++) r.charms[k] = r.charms[k + 1];
        r.charms[DEN_CHARMS_MAX - 1] = 0;
      }
      for (DenMember &t : r.team)
        if (t.present()) t.c.hp = t.c.maxHp;
      break;
    }
    case EO_SOAK:
      for (DenMember &t : r.team)
        if (t.present() && t.c.hp) {
          const uint32_t hp = t.c.hp + (uint32_t)t.c.maxHp * DEN_SOAK_PCT / 100;
          t.c.hp = (uint16_t)(hp > t.c.maxHp ? t.c.maxHp : hp);
        }
      break;
    default: break;
  }
  if (out.fight) storyFight(r, g);   // the story stays until the fight ends: it holds the prize
  else {
    clearStory(r);
    r.phase = DR_MAP;
  }
  if (outp) *outp = out;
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

#define DEN_LOOT_HDR  8    // charmsMax cards wares team | u16 dust | trait rerolls
#define DEN_CARD_B    3    // kind u16 id
#define DEN_WARE_B    4    // kind u16 id flags(hidden 1, sold 2)

// Phase 4's block (dust, the trait, charms, the draft, the shelf, and what
// each creature spent of its once-a-fight charms) follows phase 3's body,
// and phase 5's (the event) follows that. A record without phase 5's block
// reads as one with no story met.
#define DEN_EVENT_B   8    // story prize gift pad | u32 seen

struct DenLayout {
  size_t partner, team, teamStride, width, map, boss, foe, fight, fmon, ffoe, foeCmb, end;
  size_t loot, charms, cards, wares, once, lootEnd;
  size_t event, eventEnd;
  size_t bossB, bossEnd;
  size_t meta, metaEnd;
  size_t learn, learnEnd;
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
  L.loot = L.end;
  L.charms = L.loot + DEN_LOOT_HDR;
  L.cards = L.charms + DEN_CHARMS_MAX;
  L.wares = L.cards + DEN_CARDS * DEN_CARD_B;
  L.once = L.wares + DEN_WARES * DEN_WARE_B;
  L.lootEnd = L.once + DEN_TEAM;
  L.event = L.lootEnd;
  L.eventEnd = L.event + DEN_EVENT_B;
  L.bossB = L.eventEnd;
  L.bossEnd = L.bossB + DEN_BOSS_B;
  L.meta = L.bossEnd;
  L.metaEnd = L.meta + DEN_META_B;
  L.learn = L.metaEnd;
  L.learnEnd = L.learn + DEN_LEARN_B;
  return L;
}

uint16_t denEncode(const DenRun &r, uint8_t *buf, size_t cap, uint32_t generation) {
  const DenLayout L = denLayout(ADV_MON_BYTES, ADV_CMB_BYTES);
  const size_t bodyEnd = CKPT_HDR + L.learnEnd;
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
  uint8_t *o = b + L.loot;
  o[0] = DEN_CHARMS_MAX; o[1] = DEN_CARDS; o[2] = DEN_WARES; o[3] = DEN_TEAM;
  ckptWr16(o + 4, r.dust);
  o[6] = r.trait; o[7] = r.rerolls;
  memcpy(b + L.charms, r.charms, DEN_CHARMS_MAX);
  for (int i = 0; i < DEN_CARDS; i++) {
    uint8_t *c = b + L.cards + i * DEN_CARD_B;
    c[0] = r.card[i].kind;
    ckptWr16(c + 1, r.card[i].id);
  }
  for (int i = 0; i < DEN_WARES; i++) {
    uint8_t *w = b + L.wares + i * DEN_WARE_B;
    w[0] = r.ware[i].kind;
    ckptWr16(w + 1, r.ware[i].id);
    w[3] = (uint8_t)((r.ware[i].hidden ? 1 : 0) | (r.ware[i].sold ? 2 : 0));
  }
  for (int i = 0; i < DEN_TEAM; i++)
    b[L.once + i] = (uint8_t)((f.team[i].sashUsed ? 1 : 0) | (f.team[i].sitrusUsed ? 2 : 0));
  uint8_t *e = b + L.event;
  e[0] = r.story; e[1] = r.prize; e[2] = r.gift;
  ckptWr32(e + 4, r.seen);
  uint8_t *w = b + L.bossB;
  w[0] = f.weather; w[1] = k.boss ? 1 : 0; w[2] = k.maxMv; w[3] = k.phaseWx; w[4] = k.charge;
  uint8_t *x = b + L.meta;
  x[0] = r.heat; x[1] = r.daily ? 1 : 0; x[2] = r.rank; x[3] = r.alphas;
  x[4] = r.bosses; x[5] = r.freeRerolls; x[6] = r.bestHitMv;
  ckptWr32(x + 8, r.runNo);
  ckptWr16(x + 12, r.bestHit);
  ckptWr16(x + 14, r.bestHitDex);
  uint8_t *l = b + L.learn;
  l[0] = r.learnN;
  for (int i = 0; i < DEN_LEARN_MAX; i++) {
    uint8_t *e = l + 1 + i * 4;
    e[0] = r.learn[i].who; e[1] = r.learn[i].mv;
    ckptWr16(e + 2, (uint16_t)r.learn[i].dex);
  }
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
      if (n.kind == DN_NONE || n.kind >= DN_KINDS) return false;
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
  if (L.lootEnd > body) return false;
  // An older record ends where one of its blocks ends, a newer one past
  // ours: anything else was cut off mid-block.
  if (body != L.lootEnd && body != L.eventEnd && body != L.bossEnd && body != L.metaEnd && body < L.learnEnd)
    return false;
  const uint8_t *o = b + L.loot;
  if (o[0] != DEN_CHARMS_MAX || o[1] != DEN_CARDS || o[2] != DEN_WARES || o[3] != DEN_TEAM) return false;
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
    ok &= dm.lastMv < MOVE_COUNT && dm.streak <= RAID_STALE_MAX && dm.guards <= DEN_GUARDS_MAX;
    dm.sashUsed = b[L.once + i] & 1;
    dm.sitrusUsed = (b[L.once + i] >> 1) & 1;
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
    ok &= k.intent[a].kind < INTENT_KINDS && k.intent[a].mv < MOVE_COUNT;
  }
  ok &= k.shields <= k.shieldsMax && k.barrier <= RAID_BARRIERS_MAX && k.exposed <= 2;
  ok &= advRdCmb(b + L.foeCmb, k.mon);
  r.dust = ckptRd16(o + 4);
  r.trait = o[6];
  r.rerolls = o[7];
  ok &= r.trait <= TYPE_COUNT;
  memcpy(r.charms, b + L.charms, DEN_CHARMS_MAX);
  bool gapC = false;
  for (int i = 0; i < DEN_CHARMS_MAX; i++) {
    const uint8_t c = r.charms[i];
    if (!c) { gapC = true; continue; }
    ok &= !gapC && c < DEN_CHARM_COUNT;   // packed, known
    for (int j = 0; j < i; j++) ok &= r.charms[j] != c;   // no repeats
  }
  for (int i = 0; i < DEN_CARDS; i++) {
    const uint8_t *c = b + L.cards + i * DEN_CARD_B;
    DenCard &d = r.card[i];
    d.kind = c[0];
    d.id = ckptRd16(c + 1);
    ok &= d.kind < DC_KINDS;
    if (d.kind == DC_MOVE) ok &= d.id && d.id < MOVE_COUNT;
    if (d.kind == DC_CHARM) ok &= d.id && d.id < DEN_CHARM_COUNT;
  }
  for (int i = 0; i < DEN_WARES; i++) {
    const uint8_t *w = b + L.wares + i * DEN_WARE_B;
    DenWare &d = r.ware[i];
    d.kind = w[0];
    d.id = ckptRd16(w + 1);
    d.hidden = w[3] & 1;
    d.sold = (w[3] >> 1) & 1;
    ok &= d.kind < DW_KINDS;
    if (d.kind == DW_DISC) ok &= d.id && d.id < MOVE_COUNT;
    if (d.kind == DW_CHARM) ok &= d.id && d.id < DEN_CHARM_COUNT;
  }
  if (L.eventEnd <= body) {
    const uint8_t *e = b + L.event;
    r.story = e[0]; r.prize = e[1]; r.gift = e[2];
    r.seen = ckptRd32(e + 4);
    ok &= r.story < DEN_STORY_COUNT && r.prize < DEN_CHARM_COUNT && r.gift < DEN_CHARM_COUNT;
  }
  if (L.bossEnd <= body) {
    const uint8_t *w = b + L.bossB;
    f.weather = w[0]; k.boss = w[1] & 1; k.maxMv = w[2]; k.phaseWx = w[3]; k.charge = w[4];
    ok &= f.weather < DEN_WX_KINDS && k.phaseWx < DEN_WX_KINDS && k.maxMv < MOVE_COUNT &&
          k.charge <= DEN_CHG_WOUND;
    ok &= !k.charge || (k.boss && k.maxMv);   // only a boss charges, and only a move it has
  }
  if (L.metaEnd <= body) {
    const uint8_t *x = b + L.meta;
    r.heat = x[0]; r.daily = x[1] & 1; r.rank = x[2]; r.alphas = x[3];
    r.bosses = x[4]; r.freeRerolls = x[5]; r.bestHitMv = x[6];
    r.runNo = ckptRd32(x + 8);
    r.bestHit = ckptRd16(x + 12);
    r.bestHitDex = ckptRd16(x + 14);
    ok &= r.heat <= DEN_HEAT_MAX && r.rank < DEN_RANKS && r.bosses <= DEN_LAYERS && r.bestHitMv < MOVE_COUNT &&
          r.bestHitDex <= DEX_COUNT;
    ok &= r.hearts <= denHeartsMax(r);
  }
  if (L.learnEnd <= body) {
    const uint8_t *l = b + L.learn;
    r.learnN = l[0];
    ok &= r.learnN <= DEN_LEARN_MAX;
    for (int i = 0; i < DEN_LEARN_MAX && ok; i++) {
      const uint8_t *e = l + 1 + i * 4;
      DenLearn &q = r.learn[i];
      q.who = e[0]; q.mv = e[1]; q.dex = (int16_t)ckptRd16(e + 2);
      if (i < r.learnN) ok &= q.who < DEN_TEAM && q.mv && q.mv < MOVE_COUNT && q.dex >= 1 && q.dex <= DEX_COUNT;
      else ok &= !q.who && !q.mv && !q.dex;
    }
  }
  // A charge shown needs the charge behind it.
  for (const RaidIntent &in : k.intent)
    if ((in.kind == INTENT_WINDUP || in.kind == INTENT_MAX) && in.mv) ok &= k.boss;
  // The fight's charms are not stored: they are the run's, rebuilt.
  f.mods = denRunMods(r);
  // A run that needs something it does not have is not a run.
  if (r.phase != DR_IDLE && r.phase != DR_OVER) ok &= r.seed != 0 && r.hearts > 0;
  if (r.phase == DR_PARTNER) ok &= r.partner[0].dex != 0;
  if ((r.phase >= DR_MAP && r.phase <= DR_CAMP) || r.phase == DR_MART || r.phase == DR_EVENT)
    ok &= r.team[0].present() && mapOk(r) && r.boss.dex;
  if (r.phase == DR_MAP || r.phase == DR_CAMP || r.phase == DR_SPOILS || r.phase == DR_MART ||
      r.phase == DR_EVENT)
    ok &= r.floor == DEN_AT_ENTRANCE || r.floor >= DEN_FLOORS || r.col < r.width[r.floor];
  if (r.phase == DR_MART) ok &= r.floor < DEN_FLOORS && r.map[r.floor][r.col].kind == DN_MART;
  if (r.phase == DR_EVENT)
    ok &= r.story != 0 && r.floor < DEN_FLOORS && r.map[r.floor][r.col].kind == DN_EVENT;
  if (r.phase == DR_SPOILS) ok &= r.card[0].kind == DC_RECRUIT;
  if (r.phase == DR_FIGHT) ok &= k.mon.dex != 0 && (f.state == DEN_ON || f.state == DEN_REPLACE);
  if (r.phase == DR_FIGHT) ok &= f.team[f.active].present();
  if (r.phase == DR_SPOILS) ok &= r.foe.dex != 0;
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
  denMetaBegin();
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
  // A run that ended without reaching the meta record (a cut between the
  // two writes) is counted now; one already counted is not (denMetaLog()).
  if (gDen.phase == DR_OVER) denMetaLog(denSummary(gDen));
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

static const char *const PHASE_WORD[DR_PHASES] = { "IDLE", "PARTNER", "MAP", "FIGHT", "SPOILS", "CAMP", "OVER", "MART",
                                                   "EVENT" };

static void printMember(uint8_t i, const DenMember &t) {
  Serial.printf(" %u %s L%u hp %u/%u", i + 1, DEX_TBL[t.m.dex].name, t.c.level, t.c.hp, t.c.maxHp);
  if (t.m.shiny) Serial.print(" *");
  if (!t.c.hp) Serial.print(" (down)");
  if (denCanEvolve(t)) Serial.print(" (can evolve)");
  Serial.print("  [");
  for (uint8_t s = 0; s < MOVE_SLOTS; s++)
    Serial.printf("%s%s", s ? " / " : "", t.c.moves[s] && t.c.moves[s] < MOVE_COUNT ? MOVE_TBL[t.c.moves[s]].name : "-");
  Serial.println("]");
}

static const char NODE_CH[DN_KINDS] = { ' ', 'F', 'C', 'A', 'M', 'E' };

void denRunPrint() {
  const DenRun &r = gDen;
  Serial.printf("den run: %s  layer %u  hearts %u/%u  seed %lu\n", PHASE_WORD[r.phase % DR_PHASES],
                r.layer + 1, r.hearts, denHeartsMax(r), (unsigned long)r.seed);
  if (r.phase == DR_IDLE) return;
  Serial.printf("  heat %u%s  explorer rank %u  depth %u\n", r.heat, r.daily ? "  DAILY DIVE" : "", r.rank + 1,
                denDepth(r));
  if (r.phase == DR_PARTNER) {
    for (uint8_t i = 0; i < DEN_PARTNERS; i++)
      Serial.printf(" partner %u: %s\n", i + 1, DEX_TBL[r.partner[i].dex].name);
    return;
  }
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    if (r.team[i].present()) printMember(i, r.team[i]);
  if (const DenLearn *q = denLearnNext())
    Serial.printf(" %s wants to learn %s: LEARN <slot> or LEARN SKIP\n", DEX_TBL[r.team[q->who].m.dex].name,
                  MOVE_TBL[q->mv].name);
  Serial.printf(" dust %u", r.dust);
  if (r.trait) Serial.printf("  trait %s", DEN_TRAITS[r.trait - 1].name);
  if (denCharmCount(r)) {
    Serial.print("  charms:");
    for (uint8_t i = 0; i < denCharmCount(r); i++) Serial.printf(" %s", DEN_CHARMS[r.charms[i]].name);
  }
  Serial.println();
  if (r.phase == DR_OVER) {
    Serial.println(r.won ? "the Den is cleared" : "the run is over");
    return;
  }
  // the boss's name is the screen's call; the map gives its types as they show
  Serial.printf(" %s  boss: %s L%u  types %s", FT((FStrId)DEN_LAYER_TBL[r.layer].name), DEX_TBL[r.boss.dex].name,
                denRunFoeLevel(r, DEN_FLOORS), typeName(DEX_TBL[r.boss.dex].type1));
  if (DEX_TBL[r.boss.dex].type2 != T_NONE)
    Serial.printf("/%s", denBossTypesShown(r) > 1 ? typeName(DEX_TBL[r.boss.dex].type2) : "?");
  Serial.println();
  const uint8_t ch = denChoices(r);
  for (int f = DEN_FLOORS - 1; f >= 0; f--) {
    Serial.printf(" %u ", f + 1);
    for (uint8_t c = 0; c < r.width[f]; c++) {
      const DenNode &n = r.map[f][c];
      const bool here = r.floor == f && r.col == c;
      const bool open = r.phase == DR_MAP && ((r.floor == DEN_AT_ENTRANCE && f == 0) ||
                        (r.floor != DEN_AT_ENTRANCE && f == r.floor + 1)) && ((ch >> c) & 1);
      Serial.printf(" %c%c%c", here ? '[' : open ? '<' : ' ', NODE_CH[n.kind % DN_KINDS],
                    here ? ']' : open ? '>' : ' ');
      Serial.print(f + 1 < DEN_FLOORS ? "->" : "  ");
      for (uint8_t j = 0; j < DEN_COLS; j++)
        Serial.printf("%c", f + 1 < DEN_FLOORS && ((n.next >> j) & 1) ? '1' + j : ' ');
    }
    const uint8_t wx = denFloorWeather(r.seed, r.layer, (uint8_t)f);
    if (wx) Serial.printf("  %s", FT((FStrId)(FS_DEN_WX_RAIN + wx - 1)));
    Serial.println();
  }
  if (r.phase == DR_MAP && r.floor != DEN_AT_ENTRANCE && r.floor >= DEN_FLOORS - 1)
    Serial.println(" next: the boss (DEN RUN GO 1)");
  if (r.phase == DR_FIGHT) denPrint(r.fight);
  if (r.phase == DR_SPOILS) {
    Serial.printf(" spoils: DEN RUN TAKE <card> [who] [slot] | SKIP (+%u dust) | REROLL (%u dust)\n",
                  denDustFor(r, DEN_SKIP_DUST), denRerollCost(r));
    for (uint8_t i = 0; i < DEN_CARDS; i++) {
      const DenCard &c = r.card[i];
      if (c.kind == DC_RECRUIT) Serial.printf("  %u RECRUIT %s L%u\n", i + 1, DEX_TBL[r.foe.dex].name, r.foeLevel);
      else if (c.kind == DC_MOVE) {
        const MoveEntry &e = MOVE_TBL[c.id];
        Serial.printf("  %u MOVE %s (%s, power %u)\n", i + 1, e.name, typeName(e.type), e.power);
      } else if (c.kind == DC_CHARM)
        Serial.printf("  %u CHARM %s%s\n", i + 1, DEN_CHARMS[c.id].name, DEN_CHARMS[c.id].rare ? " (rare)" : "");
    }
  }
  if (r.phase == DR_MART) {
    Serial.println(" Kecleon's Mart: DEN RUN BUY <ware> [who] [slot] | STEAL <ware> [who] [slot] | LEAVE");
    for (uint8_t i = 0; i < DEN_WARES; i++) {
      const DenWare &w = r.ware[i];
      if (w.kind == DW_NONE) continue;
      Serial.printf("  %u %s  %u dust%s\n", i + 1, denWareName(w), denWareCost(r, i), w.sold ? "  (sold)" : "");
    }
  }
  if (r.phase == DR_EVENT && r.story && r.story < DEN_STORY_COUNT) {
    const DenStory &s = DEN_STORIES[r.story];
    Serial.printf(" EVENT: %s\n  %s\n", FT(s.title), FT(s.body));
    Serial.println(" DEN RUN PICK <option> [charm, for a BATHE]");
    for (uint8_t i = 0; i < s.options && i < DEN_OPTIONS; i++) {
      const DenOption &o = s.opt[i];
      char label[64], desc[192];
      denOptionText(r, i, label, sizeof(label), desc, sizeof(desc));
      Serial.printf("  %u %s [%s]%s\n     %s\n", i + 1, label, denTagWord(o.tag),
                    denOptionOpen(r, i, 0) ? "" : "  (closed)", desc);
    }
  }
  if (r.phase == DR_CAMP) {
    Serial.println(" camp: DEN RUN CAMP REST | EVOLVE <who> [opt] | TUTOR <who> <opt> <slot> | DIG");
    for (uint8_t i = 0; i < DEN_TEAM; i++) {
      uint8_t mv[DEN_TUTOR_MAX];
      const uint8_t n = denTutorOptions(r.team[i], mv, DEN_TUTOR_MAX);
      if (!n) continue;
      Serial.printf("  %u tutor:", i + 1);
      for (uint8_t o = 0; o < n && o < DEN_TUTOR_MAX; o++) Serial.printf(" %u:%s", o + 1, MOVE_TBL[mv[o]].name);
      Serial.println();
    }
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
    const char *h = strstr(a, "HEAT");
    const int heat = h ? atoi(h + 4) : 0;
    if (sscanf(a + 5, "%lu", &seed) != 1 || !seed)
      seed = ((uint32_t)random(65536) << 16) | (uint32_t)random(65536);
    ok = heat >= 0 && denStart(day, (uint32_t)seed, (uint8_t)heat);
  } else if (!strncmp(a, "DAILY", 5)) {
    ok = denStartDaily(day);
  } else if (!strncmp(a, "META", 4)) {
    denMetaPrint();
    Serial.println("DONE");
    return true;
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
  } else if (!strncmp(a, "TAKE", 4) || !strncmp(a, "BUY", 3) || !strncmp(a, "STEAL", 5)) {
    int i = 0, who = 1, slot = 1;
    sscanf(a + (a[0] == 'B' ? 3 : 5), "%d %d %d", &i, &who, &slot);
    const uint8_t I = (uint8_t)(i - 1), W = (uint8_t)(who - 1), S = (uint8_t)(slot - 1);
    if (a[0] == 'T') ok = denTake(I, W, S);
    else if (a[0] == 'B') ok = denBuy(I, W, S);
    else ok = denSteal(I, W, S);
  } else if (!strncmp(a, "SKIP", 4)) {
    ok = denSkip();
  } else if (!strncmp(a, "REROLL", 6)) {
    ok = denReroll();
  } else if (!strncmp(a, "LEAVE", 5)) {
    ok = denLeave();
  } else if (!strncmp(a, "PICK", 4)) {
    int i = 0, ch = 1;
    sscanf(a + 4, "%d %d", &i, &ch);
    DenOutcome o;
    ok = denChoose((uint8_t)(i - 1), (uint8_t)(ch - 1), &o);
    if (ok) {
      if (o.lucky) Serial.println("it came off!");
      if (o.dust) Serial.printf("dust %+ld\n", (long)o.dust);
      if (o.got) Serial.printf("got %s\n", DEN_CHARMS[o.got].name);
      if (o.lost) Serial.printf("%s washed away\n", DEN_CHARMS[o.lost].name);
      if (o.hurt) Serial.println("the team got hurt");
    }
  } else if (!strncmp(a, "CAMP", 4)) {
    const char *s = a + 4;
    while (*s == ' ') s++;
    if (!strncmp(s, "REST", 4)) ok = denCamp(DEN_CAMP_REST);
    else if (!strncmp(s, "EVOLVE", 6)) {
      int who = 0, opt = 1;
      sscanf(s + 6, "%d %d", &who, &opt);
      ok = denCamp(DEN_CAMP_EVOLVE, (uint8_t)(who - 1), (uint8_t)(opt - 1));
    } else if (!strncmp(s, "TUTOR", 5)) {
      int who = 0, opt = 0, slot = 0;
      sscanf(s + 5, "%d %d %d", &who, &opt, &slot);
      ok = denCamp(DEN_CAMP_TUTOR, (uint8_t)(who - 1), (uint8_t)(opt - 1), (uint8_t)(slot - 1));
    } else if (!strncmp(s, "DIG", 3)) {
      ok = denCamp(DEN_CAMP_DIG);
    } else ok = false;
  } else if (!strncmp(a, "LEARN", 5)) {
    const char *s = a + 5;
    while (*s == ' ') s++;
    ok = denLearnAnswer(!strncmp(s, "SKIP", 4) ? DEN_LEARN_SKIP : (uint8_t)(atoi(s) - 1));
  } else if (!strncmp(a, "QUIT", 4)) {
    ok = denForfeit();
  } else if (*a) {
    Serial.println("DEN RUN START [seed] | PARTNER <n> | GO <col> | MOVE <n> | GUARD | SWAP <n> |");
    Serial.println("        TAKE <card> [who] [slot] | SKIP | REROLL | BUY|STEAL <ware> [who] [slot] | LEAVE |");
    Serial.println("        PICK <option> [charm] | LEARN <slot>|SKIP |");
    Serial.println("        CAMP REST|DIG | CAMP EVOLVE <who> [opt] | CAMP TUTOR <who> <opt> <slot> | QUIT | KEEP <n>|NONE");
    Serial.println("DONE");
    return true;
  }
  if (!ok) Serial.println("not now");
  if (t.n) denPrintTurn(before, t);
  denRunPrint();
  Serial.println("DONE");
  return true;
}
