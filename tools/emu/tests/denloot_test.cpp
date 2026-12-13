// The Deep Den's loot (fork_denloot.h, fork_denrun.h; android/ROGUELIKE_PLAN.md
// sections 4 and 6, build-order phase 4): every charm's effect measured in a
// real fight against the same fight without it, the partner's trait, the
// draft (recruit / move / charm, reroll, skip), dust, Kecleon's Mart and the
// theft, the camp's TUTOR and DIG, alphas, and the record's new fields.
//
// A charm is checked by playing ONE action twice from the same dice, with and
// without it, and comparing what the firmware did -- never by restating the
// percentage the charm table holds and multiplying it back.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_denrun.h"
#include "fork_denloot.h"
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

static const uint32_t DAY = 30500;

static uint8_t mv(const char *name) {
  for (uint8_t i = 1; i < MOVE_COUNT; i++)
    if (!strcmp(MOVE_TBL[i].name, name)) return i;
  printf("      no move %s\n", name);
  bad++;
  return 0;
}

static uint8_t charm(const char *name) {
  for (uint8_t i = 1; i < DEN_CHARM_COUNT; i++)
    if (!strcmp(DEN_CHARMS[i].name, name)) return i;
  printf("      no charm %s\n", name);
  bad++;
  return 0;
}

static DenMods with(const char *name) {
  const uint8_t id = charm(name);
  return denModsFor(&id, 1, 0);
}

static Combatant mon(int16_t dex, uint8_t lvl, uint8_t move) {
  AdvMon m;
  m.dex = dex;
  for (uint8_t &v : m.iv) v = 15;
  Combatant c;
  advBuild(c, m, lvl, false);
  memset(c.moves, 0, MOVE_SLOTS);
  c.moves[0] = move;
  return c;
}

// One action from the same dice: the fight `f` is left as it ended.
static DenTurn act(DenFight &f, const DenMods *mods, const Combatant *team, uint8_t n, const Combatant &foe,
                   uint8_t kind = DEN_ACT_MOVE, uint8_t arg = 0, uint32_t seed = 7) {
  randomSeed(seed);
  denBegin(f, team, n, foe, false, nullptr, mods);
  DenTurn t;
  t.n = 0;
  denAct(f, kind, arg, t);
  return t;
}

static const DenEvent *mine(const DenTurn &t) {
  for (uint8_t i = 0; i < t.n; i++)
    if (t.ev[i].mine && !t.ev[i].endTurn && !t.ev[i].swapIn && !t.ev[i].guard) return &t.ev[i];
  return nullptr;
}
static const DenEvent *theirs(const DenTurn &t) {
  for (uint8_t i = 0; i < t.n; i++)
    if (!t.ev[i].mine && !t.ev[i].endTurn) return &t.ev[i];
  return nullptr;
}
static uint16_t dealt(const DenTurn &t) { const DenEvent *e = mine(t); return e ? e->log.damage : 0; }
static uint16_t taken(const DenTurn &t) { const DenEvent *e = theirs(t); return e ? e->log.damage : 0; }
static uint16_t scaled(uint16_t d, uint32_t pct) {
  const uint32_t v = (uint32_t)d * pct / 100;
  return v ? (uint16_t)v : 1;
}

// --- the run, for the draft and the mart ---

static void foeAtOneHp() {
  const uint8_t tackle = mv("TACKLE");
  DenFight &f = gDen.fight;
  f.foe.mon.hp = 1;
  f.foe.shields = 0;
  f.foe.shieldsMax = 0;
  f.foe.mon.typed = true;
  f.foe.mon.type1 = T_NORMAL;
  f.foe.mon.type2 = T_NONE;
  for (DenMon &m : f.team)
    if (m.present()) { memset(m.mon.moves, 0, MOVE_SLOTS); m.mon.moves[0] = tackle; }
}

// Wins the fight in progress at once.
static void winNow() {
  DenTurn t;
  for (int k = 0; k < 20 && gDen.phase == DR_FIGHT; k++) {
    foeAtOneHp();
    if (gDen.fight.state == DEN_REPLACE) {
      for (uint8_t i = 0; i < DEN_TEAM; i++)
        if (denCanSwap(gDen.fight, i)) { denRunAct(DEN_ACT_SWAP, i, t); break; }
    } else {
      denRunAct(DEN_ACT_MOVE, 0, t);
    }
  }
}

// Walks the map (lowest open node) until standing in `phase`, winning every
// fight, taking recruits while there is room and skipping drafts otherwise.
// `kind`, if given, is the node kind to walk onto when one is open.
static bool walkTo(uint8_t phase, uint8_t kind = DN_NONE, int limit = 400) {
  DenRun &r = gDen;
  while (r.phase != phase && r.phase != DR_OVER && limit-- > 0) {
    switch (r.phase) {
      case DR_PARTNER: denPickPartner(0); break;
      case DR_MAP: {
        const uint8_t ch = denChoices(r);
        const uint8_t next = r.floor == DEN_AT_ENTRANCE ? 0 : (uint8_t)(r.floor + 1);
        int pick = -1;
        for (uint8_t c = 0; c < DEN_COLS; c++)
          if ((ch >> c) & 1) {
            if (pick < 0) pick = c;
            if (kind != DN_NONE && next < DEN_FLOORS && r.map[next][c].kind == kind) { pick = c; break; }
          }
        denGo((uint8_t)pick);
        break;
      }
      case DR_FIGHT: winNow(); break;
      case DR_SPOILS: {
        const uint8_t n = denTeamCount(r);
        if (n < 2) denTake(0, n);
        else denSkip();
        break;
      }
      case DR_CAMP: denCamp(DEN_CAMP_REST); break;
      case DR_MART: denLeave(); break;
      case DR_EVENT: denChoose((uint8_t)(DEN_STORIES[r.story].options - 1)); break;
      default: return false;
    }
  }
  return r.phase == phase;
}

// Every member forgets all but its first move, so its own learnset has moves
// left to draft: a creature that knows everything it can learn is offered none.
static void forgetMoves() {
  for (DenMember &t : gDen.team)
    if (t.present()) memset(t.c.moves + 1, 0, MOVE_SLOTS - 1);
}

static void reload() {
  gDen = DenRun();
  denRunBegin();
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  denRunBegin();

  // --- the tables -------------------------------------------------------------
  {
    bool ascii = true, fx = true, typesOnce = true;
    uint8_t perType[TYPE_COUNT] = {};
    for (uint8_t i = 1; i < DEN_CHARM_COUNT; i++) {
      const DenCharm &c = DEN_CHARMS[i];
      for (const char *p = c.name; *p; p++) ascii &= *p >= 32 && *p < 127;
      ascii &= strlen(c.name) > 0 && strlen(c.name) <= 13;
      fx &= c.fx > FX_NONE && c.fx < FX_COUNT;
      if (c.fx == FX_TYPE) { fx &= c.param < TYPE_COUNT; if (c.param < TYPE_COUNT) perType[c.param]++; }
    }
    for (uint8_t t = 0; t < TYPE_COUNT; t++) typesOnce &= perType[t] == 1;
    for (const DenTrait &t : DEN_TRAITS) {
      for (const char *p = t.name; *p; p++) ascii &= *p >= 32 && *p < 127;
      fx &= t.fx > FX_NONE && t.fx < FX_COUNT;
    }
    printf("      %u charms, %u traits\n", DEN_CHARM_COUNT - 1, (unsigned)TYPE_COUNT);
    ck(DEN_CHARM_COUNT - 1 >= 20, "about twenty charms or more to start (plan section 4)");
    ck(ascii, "every charm and trait name is short ASCII (the bitmap font has nothing else)");
    ck(fx, "every one has a real effect");
    ck(typesOnce, "one type booster for each of the 18 types");
    ck(denTraitFor(4) == T_FIRE + 1 && !strcmp(DEN_TRAITS[T_FIRE].name, "BLAZE"), "a fire partner brings BLAZE");
    const DenMods none = denModsFor(nullptr, 0, 0);
    bool neutral = none.physPct == 100 && none.specPct == 100 && none.sePct == 100 && none.orbPct == 100 &&
                   none.takenPct == 100 && !none.quick && !none.sash && !none.guards && !none.koHeal;
    for (uint8_t p : none.typePct) neutral &= p == 100;
    ck(neutral, "no charms: every number neutral");
  }

  const uint8_t TACKLE = mv("TACKLE"), SWIFT = mv("SWIFT"), WATER_GUN = mv("WATER GUN"),
                EMBER = mv("EMBER"), BODY_SLAM = mv("BODY SLAM"), HYPER_VOICE = mv("HYPER VOICE");

  // --- attacking charms, against the same dice without them -------------------
  {
    DenFight f;
    Combatant me = mon(7, 30, WATER_GUN);   // SQUIRTLE
    Combatant foe = mon(143, 30, TACKLE);   // SNORLAX: big, NORMAL
    foe.maxHp = foe.hp = 60000;
    const uint16_t base = dealt(act(f, nullptr, &me, 1, foe));
    DenMods m = with("MYSTIC WATER");
    ck(base > 0 && dealt(act(f, &m, &me, 1, foe)) == scaled(base, 100 + DEN_TYPE_BOOST),
       "MYSTIC WATER: a WATER move hits +20%");
    m = with("CHARCOAL");
    ck(dealt(act(f, &m, &me, 1, foe)) == base, "...CHARCOAL does nothing for it");
    m = with("WISE GLASSES");
    ck(dealt(act(f, &m, &me, 1, foe)) == scaled(base, 115), "WISE GLASSES: a special move +15%");
    m = with("MUSCLE BAND");
    ck(dealt(act(f, &m, &me, 1, foe)) == base, "...MUSCLE BAND does not touch a special one");
    m = with("EXPERT BELT");
    ck(dealt(act(f, &m, &me, 1, foe)) == base, "EXPERT BELT does nothing for a neutral hit");
    {
      Combatant fire = mon(4, 30, TACKLE);   // CHARMANDER: weak to water
      fire.maxHp = fire.hp = 60000;
      const uint16_t se = dealt(act(f, nullptr, &me, 1, fire));
      ck(dealt(act(f, &m, &me, 1, fire)) == scaled(se, 125), "...and +25% for a super-effective one");
    }
    m = with("LIFE ORB");
    DenTurn t = act(f, &m, &me, 1, foe);
    ck(dealt(t) == scaled(base, 130), "LIFE ORB: every damaging move +30%");
    ck(mine(t) && mine(t)->charmHurt == me.maxHp * DEN_ORB_COST / 100 &&
       f.team[0].mon.hp == me.maxHp - mine(t)->charmHurt - taken(t), "...for a tenth of the user's HP a hit");
    // two boosts multiply, as the button says
    const uint8_t two[2] = { charm("MYSTIC WATER"), charm("WISE GLASSES") };
    m = denModsFor(two, 2, 0);
    act(f, &m, &me, 1, foe);
    randomSeed(7);
    denBegin(f, &me, 1, foe, false, nullptr, &m);
    const uint8_t shown = denMovePct(f, 0);
    DenTurn t2;
    t2.n = 0;
    denAct(f, DEN_ACT_MOVE, 0, t2);
    ck(shown == 138 && dealt(t2) == scaled(base, shown), "two boosts stack, and the button shows what the hit does");
    // the partner's trait is a charm you start with
    m = denModsFor(nullptr, 0, denTraitFor(7));   // TORRENT
    ck(dealt(act(f, &m, &me, 1, foe)) == scaled(base, 100 + DEN_TYPE_BOOST), "a WATER partner's TORRENT works like MYSTIC WATER");
  }

  // --- SHELL BELL, LEFTOVERS, QUICK CLAW ----------------------------------------
  {
    DenFight f;
    Combatant me = mon(7, 30, WATER_GUN);
    me.hp = me.maxHp / 2;
    Combatant foe = mon(143, 30, mv("GROWL"));   // does no damage
    foe.maxHp = foe.hp = 60000;
    DenMods m = with("SHELL BELL");
    DenTurn t = act(f, &m, &me, 1, foe);
    ck(mine(t) && mine(t)->healed == dealt(t) / 8 && f.team[0].mon.hp == me.hp + dealt(t) / 8,
       "SHELL BELL: heals an eighth of the damage dealt");
    m = with("LEFTOVERS");
    t = act(f, &m, &me, 1, foe);
    ck(f.team[0].mon.hp == me.hp + me.maxHp * 6 / 100, "LEFTOVERS: the active creature heals 6% at the turn's end");
    act(f, nullptr, &me, 1, foe);
    ck(f.team[0].mon.hp == me.hp, "...and without it, nothing");

    Combatant slow = mon(79, 30, TACKLE);    // SLOWPOKE
    Combatant fast = mon(25, 30, TACKLE);    // PIKACHU
    fast.maxHp = fast.hp = 60000;
    t = act(f, nullptr, &slow, 1, fast);
    ck(t.n >= 2 && !t.ev[0].mine, "a slow creature acts second...");
    m = with("QUICK CLAW");
    t = act(f, &m, &slow, 1, fast);
    ck(t.n >= 2 && t.ev[0].mine, "...QUICK CLAW makes the opening blow its own");
    DenTurn t2;
    t2.n = 0;
    denAct(f, DEN_ACT_MOVE, 0, t2);
    ck(t2.n >= 2 && !t2.ev[0].mine, "...on the first turn only");
  }

  // --- defensive charms ---------------------------------------------------------
  {
    DenFight f;
    Combatant squirtle = mon(7, 30, mv("GROWL"));    // can still evolve
    Combatant blastoise = mon(9, 30, mv("GROWL"));   // cannot
    Combatant phys = mon(143, 40, BODY_SLAM), spec = mon(143, 40, HYPER_VOICE);
    const uint16_t a = taken(act(f, nullptr, &squirtle, 1, phys));
    DenMods m = with("EVIOLITE");
    ck(a > 0 && taken(act(f, &m, &squirtle, 1, phys)) == scaled(a, 75), "EVIOLITE: a creature that can still evolve takes 25% less");
    const uint16_t b = taken(act(f, nullptr, &blastoise, 1, phys));
    ck(taken(act(f, &m, &blastoise, 1, phys)) == b, "...a final form takes it all");
    m = with("ASSAULT VEST");
    ck(taken(act(f, &m, &blastoise, 1, phys)) == b, "ASSAULT VEST: a physical hit lands in full...");
    const uint16_t s = taken(act(f, nullptr, &blastoise, 1, spec));
    ck(taken(act(f, &m, &blastoise, 1, spec)) == scaled(s, 80), "...a special one 20% softer");
    // the threat word asks the same numbers
    {
      Combatant frail = blastoise;
      frail.hp = (uint16_t)(s + s / 10);   // one special hit leaves it just standing
      randomSeed(1);
      denBegin(f, &frail, 1, spec, false, nullptr, &m);
      const uint8_t vest = denThreatFor(f, 0);
      ck(vest == raidThreatOf(f.foe.mon, frail, f.foe.intent[0].mv, denTakenPct(f, 0, f.foe.intent[0].mv)) &&
         denTakenPct(f, 0, f.foe.intent[0].mv) == 80, "the threat word reads the defensive charms (one function)");
    }
    // GUARD stacks on top
    m = with("EVIOLITE");
    const uint16_t g0 = taken(act(f, nullptr, &squirtle, 1, phys, DEN_ACT_GUARD));
    const uint16_t g1 = taken(act(f, &m, &squirtle, 1, phys, DEN_ACT_GUARD));
    ck(g0 > 1 && g1 < g0, "a GUARD on top of EVIOLITE lets even less through");
    m = with("PROTECTOR");
    denBegin(f, &squirtle, 1, phys, false, nullptr, &m);
    ck(f.team[0].guards == DEN_GUARDS + 1, "PROTECTOR: one more GUARD a fight");
  }

  // --- FOCUS SASH, ROCKY HELMET, SITRUS BERRY, a KO's heal -------------------
  {
    DenFight f;
    Combatant me = mon(7, 10, mv("GROWL"));
    Combatant big = mon(143, 60, BODY_SLAM);
    big.maxHp = big.hp = 60000;
    DenTurn t = act(f, nullptr, &me, 1, big);
    ck(f.team[0].mon.fainted(), "a level-60 BODY SLAM knocks a level-10 SQUIRTLE out...");
    DenMods m = with("FOCUS SASH");
    t = act(f, &m, &me, 1, big);
    ck(f.team[0].mon.hp == 1 && theirs(t) && theirs(t)->sash && !theirs(t)->log.targetFainted,
       "...FOCUS SASH leaves it 1 HP from full");
    DenTurn t2;
    t2.n = 0;
    denAct(f, DEN_ACT_MOVE, 0, t2);
    ck(f.team[0].mon.fainted(), "...once a fight");
    Combatant hurt = me;
    hurt.hp = me.maxHp - 1;
    act(f, &m, &hurt, 1, big);
    ck(f.team[0].mon.fainted(), "...and only from full");

    Combatant tough = mon(9, 50, mv("GROWL"));
    Combatant foe = mon(143, 30, TACKLE);
    m = with("ROCKY HELMET");
    t = act(f, &m, &tough, 1, foe);
    ck(theirs(t) && theirs(t)->charmHurt == foe.maxHp / 8 && f.foe.mon.hp == foe.maxHp - foe.maxHp / 8,
       "ROCKY HELMET: a foe that hurts you loses an eighth of its HP");
    Combatant foe2 = foe;
    foe2.moves[0] = mv("GROWL");
    t = act(f, &m, &tough, 1, foe2);
    ck(f.foe.mon.hp == foe2.maxHp, "...and one that does not, nothing");

    Combatant half = tough;
    half.hp = tough.maxHp / 2 + 5;
    m = with("SITRUS BERRY");
    Combatant hitter = mon(143, 40, BODY_SLAM);
    hitter.maxHp = hitter.hp = 60000;
    t = act(f, &m, &half, 1, hitter);
    const uint16_t after = f.team[0].mon.hp;
    ck(theirs(t) && theirs(t)->healed == tough.maxHp * 25 / 100 &&
       after == half.hp - taken(t) + tough.maxHp * 25 / 100, "SITRUS BERRY: under half HP, it heals a quarter");
    t2.n = 0;
    denAct(f, DEN_ACT_MOVE, 0, t2);
    ck(!theirs(t2) || !theirs(t2)->healed, "...once a fight");

    Combatant two[2] = { tough, tough };
    two[0].moves[0] = TACKLE;
    two[0].hp = two[0].maxHp / 2;
    two[1].hp = two[1].maxHp / 2;
    Combatant weak = mon(10, 5, mv("STRING SHOT"));   // CATERPIE
    weak.hp = 1;
    const uint8_t soul = (uint8_t)(T_GHOST + 1);
    m = denModsFor(nullptr, 0, soul);   // SOUL SIPHON
    act(f, &m, two, 2, weak);
    ck(f.state == DEN_WON && f.team[0].mon.hp == two[0].hp + two[0].maxHp * 8 / 100 &&
       f.team[1].mon.hp == two[1].hp + two[1].maxHp * 8 / 100, "SOUL SIPHON: a won fight heals everyone standing 8%");
  }

  // --- the draft ----------------------------------------------------------------
  {
    ck(denStart(DAY, 4747), "a run");
    DenRun &r = gDen;
    ck(walkTo(DR_MAP), "the partner");
    ck(r.trait == denTraitFor(r.team[0].m.dex) && r.trait, "the partner brings its type's trait");
    ck(r.dust == 0 && denCharmCount(r) == 0, "a run starts with no dust and no charms");
    ck(walkTo(DR_FIGHT), "a first fight");
    const int16_t foe = r.foe.dex;
    forgetMoves();
    winNow();
    ck(r.phase == DR_SPOILS, "a won fight opens the draft");
    ck(r.dust == denDustFor(r, DEN_DUST_FIGHT), "...and pays its dust");
    ck(r.card[0].kind == DC_RECRUIT && r.card[0].id == foe, "card 1 is the foe, as a recruit");
    ck(r.card[1].kind == DC_MOVE && r.card[1].id, "card 2 is a move");
    ck(denCanTeach(r, 0, (uint8_t)r.card[1].id), "...one the partner can learn: its learnset, at its level");
    ck(r.card[2].kind == DC_CHARM && r.card[2].id, "card 3 is a charm");
    const DenCard c1 = r.card[1], c2 = r.card[2];
    reload();
    ck(gDen.phase == DR_SPOILS && gDen.card[1].id == c1.id && gDen.card[2].id == c2.id,
       "a killed app comes back to the same three cards (no rerolling by quitting)");
    ck(!denReroll() && r.dust < denRerollCost(r), "a reroll costs dust it does not have yet");
    r.dust = 200;
    const uint16_t cost = denRerollCost(r);
    ck(denReroll() && r.dust == 200 - cost && r.rerolls == 1, "a reroll takes its price");
    ck(r.card[0].kind == DC_RECRUIT && r.card[0].id == foe, "...the recruit stays");
    ck(denRerollCost(r) == cost + DEN_REROLL_STEP, "...and the next one costs more");
    // reroll until the move card changes, to prove it rerolls at all
    bool changed = r.card[1].id != c1.id || r.card[2].id != c2.id;
    for (int k = 0; k < 6 && !changed; k++) {
      r.dust = 500;
      denReroll();
      changed = r.card[1].id != c1.id || r.card[2].id != c2.id;
    }
    ck(changed, "...and the other two cards change");
    // a move card: into a slot, never one it knows
    const uint8_t teach = (uint8_t)r.card[1].id;
    uint8_t known = r.team[0].c.moves[0];
    ck(!denTake(1, 0, MOVE_SLOTS), "a move slot past the four is refused");
    ck(!denTake(1, 3, 0), "...as is a team member that is not there");
    {
      // a move outside the partner's learnset is refused, whatever the card says
      uint8_t alien = 0;
      for (uint8_t m = 1; m < MOVE_COUNT && !alien; m++)
        if (m != MV_STRUGGLE && !denCanLearn(r.team[0], m)) alien = m;
      const DenCard keep = r.card[1];
      r.card[1].id = alien;
      ck(alien && !denTake(1, 0, MOVE_SLOTS - 1) && r.team[0].c.moves[MOVE_SLOTS - 1] != alien,
         "a move the creature cannot learn is refused");
      r.card[1] = keep;
    }
    ck(denTake(1, 0, MOVE_SLOTS - 1) && r.team[0].c.moves[MOVE_SLOTS - 1] == teach && r.team[0].c.moves[0] == known,
       "taking the move puts it in the slot chosen, the rest untouched");
    ck(r.phase == DR_MAP && r.card[0].kind == DC_NONE && r.rerolls == 0, "...and the draft is over");

    // the next draft: a charm, then skip
    ck(walkTo(DR_FIGHT, DN_FIGHT), "the next fight");
    winNow();
    int k = 0;
    while (r.card[2].kind != DC_CHARM && k++ < 20) { r.dust = 500; denReroll(); }
    const uint8_t id = (uint8_t)r.card[2].id;
    ck(r.card[2].kind == DC_CHARM && denTake(2) && denCharmCount(r) == 1 && r.charms[0] == id, "taking a charm holds it");
    ck(walkTo(DR_FIGHT, DN_FIGHT), "the next fight");
    {
      const DenMods want = denRunMods(r);
      ck(!memcmp(&want, &r.fight.mods, sizeof(DenMods)), "a fight begins with the run's charms and trait");
      reload();
      ck(!memcmp(&want, &gDen.fight.mods, sizeof(DenMods)), "...and gets them back after a killed app");
    }
    winNow();
    const uint16_t d0 = r.dust;
    ck(denSkip() && r.dust == d0 + DEN_SKIP_DUST && r.phase == DR_MAP, "SKIP pays DEN_SKIP_DUST");
    // a draft never offers a charm already held
    bool noRepeat = true;
    for (int i = 0; i < 40; i++) {
      walkTo(DR_FIGHT, DN_FIGHT);
      if (r.phase != DR_FIGHT) break;
      winNow();
      if (r.phase != DR_SPOILS) break;
      for (uint8_t c = 0; c < DEN_CARDS; c++)
        if (r.card[c].kind == DC_CHARM)
          for (uint8_t j = 0; j < denCharmCount(r); j++) noRepeat &= r.charms[j] != r.card[c].id;
      if (r.card[2].kind == DC_CHARM && denCharmCount(r) < DEN_CHARMS_MAX) denTake(2);
      else denSkip();
    }
    ck(noRepeat, "a draft never offers a charm already held");
    denForfeit();
    denFinish();
  }

  // --- a full charm bag: the third card is a second move ---------------------
  {
    denStart(DAY + 1, 99);
    DenRun &r = gDen;
    walkTo(DR_FIGHT);
    for (uint8_t i = 0; i < DEN_CHARMS_MAX; i++) r.charms[i] = (uint8_t)(i + 1);
    forgetMoves();
    winNow();
    ck(r.phase == DR_SPOILS && r.card[2].kind == DC_MOVE && r.card[2].id != r.card[1].id,
       "with the bag full, the charm card is another move");
    const uint16_t d = r.dust;
    const uint16_t pickup = r.trait && DEN_TRAITS[r.trait - 1].fx == FX_DUST ? DEN_TRAITS[r.trait - 1].param : 0;
    ck(denSkip() && r.dust == d + denDustFor(r, DEN_SKIP_DUST) && denDustFor(r, 20) == 20 * (150 + pickup) / 100,
       "AMULET COIN (charm 8, in the bag) makes the skip pay 50% more (on top of a PICKUP partner)");
    denForfeit();
    denFinish();
  }

  // --- an ALPHA: level, HP, shields, dust, a rare draft ----------------------
  {
    bool found = false;
    for (uint32_t seed = 1; seed < 60 && !found; seed++) {
      denStart(DAY + 2, seed);
      DenRun &r = gDen;
      for (int k = 0; k < 40 && !found && r.phase != DR_OVER; k++) {
        walkTo(DR_MAP);
        const uint8_t next = r.floor == DEN_AT_ENTRANCE ? 0 : (uint8_t)(r.floor + 1);
        if (next >= DEN_FLOORS) break;
        const uint8_t ch = denChoices(r);
        int a = -1;
        for (uint8_t c = 0; c < DEN_COLS; c++)
          if (((ch >> c) & 1) && r.map[next][c].kind == DN_ALPHA) a = c;
        if (a < 0) { walkTo(DR_FIGHT); if (r.phase == DR_FIGHT) winNow(); continue; }
        found = true;
        denGo((uint8_t)a);
        ck(r.phase == DR_FIGHT && r.fight.foe.alpha && r.fight.foe.shieldsMax == DEN_ALPHA_SHIELDS,
           "an ALPHA node is a fight against an alpha with shields");
        ck(r.foeLevel == denFoeLevel(r.layer, r.floor) + DEN_ALPHA_LEVELS, "...above its floor's level");
        Combatant plain;
        advBuild(plain, r.foe, r.foeLevel, false);
        ck(r.fight.foe.mon.maxHp == plain.maxHp * DEN_ALPHA_HP_PCT / 100, "...with half as much HP again");
        ck(r.fight.foe.intent[1].kind != INTENT_NONE, "...and its next move shown too");
        const uint16_t d = r.dust;
        winNow();
        ck(r.dust == d + denDustFor(r, (DEN_DUST_FIGHT + DEN_DUST_LAYER * r.layer) * DEN_DUST_ALPHA),
           "an alpha pays double dust");
        ck(r.card[2].kind != DC_CHARM || DEN_CHARMS[r.card[2].id].rare, "...and drafts from the rare shelf");
      }
      denForfeit();
      denFinish();
    }
    ck(found, "an alpha was reached");
  }

  // --- what a creature may learn, and the level-up move prompt --------------
  {
    // the rule itself: a level-up move behind its level, a TM behind 40, and an
    // earlier form's move still open to the later one
    DenMember t;
    t.m.dex = 5;   // CHARMELEON
    bool tmGated = false, lineMove = false, alienNever = true;
    for (uint8_t lvl : { 22, 39, 40, 60 }) {
      t.c.level = lvl;
      for (uint8_t m = 1; m < MOVE_COUNT; m++) {
        bool inLine = false;
        int16_t line[1 + PRE_EVO_MAX] = { 5 };
        const uint8_t forms = 1 + preEvolutions(5, line + 1, PRE_EVO_MAX);
        for (uint8_t f = 0; f < forms; f++)
          for (uint8_t i = 0; i < learnCount(line[f]); i++)
            if (learnMove(line[f], i) == m && moveUnlockLevel(line[f], i) <= lvl) inLine = true;
        if (denCanLearn(t, m) != (inLine && m != MV_STRUGGLE)) alienNever = false;
      }
    }
    // a TM (stored at level 0) stays shut below 40 and opens at 40
    for (uint8_t i = 0; i < learnCount(5); i++)
      if (!learnLevel(5, i)) {
        const uint8_t m = learnMove(5, i);
        t.c.level = 39;
        const bool shut = !denCanLearn(t, m);
        t.c.level = 40;
        tmGated = shut && denCanLearn(t, m);
        break;
      }
    // a move only an earlier form learns (any species with one) is the later form's too
    for (int16_t d = 1; d <= DEX_COUNT && !lineMove; d++) {
      const int16_t to = DEX_TBL[d].evolvesTo;
      if (to < 1 || to > DEX_COUNT) continue;
      for (uint8_t i = 0; i < learnCount(d); i++) {
        const uint8_t m = learnMove(d, i);
        bool own = false;
        for (uint8_t j = 0; j < learnCount(to); j++) own |= learnMove(to, j) == m;
        if (!m || m >= MOVE_COUNT || m == MV_STRUGGLE || own) continue;
        DenMember later;
        later.m.dex = to;
        later.c.level = 100;
        lineMove = denCanLearn(later, m);
        break;
      }
    }
    ck(alienNever, "a creature may learn exactly its line's moves at its level, nothing else");
    ck(tmGated, "a TM is shut below level 40 and open from it");
    ck(lineMove, "an earlier form's own move is open to the later form");
  }
  {
    denStart(DAY + 5, 5151);
    DenRun &r = gDen;
    ck(walkTo(DR_MART, DN_MART), "a MART, for a RARE CANDY");
    DenMember &t = r.team[0];
    // a level-up move a candy's levels will cross
    uint8_t target = 0, at = 0;
    for (uint8_t i = 0; i < learnCount(t.m.dex) && !target; i++) {
      const uint8_t l = learnLevel(t.m.dex, i), m = learnMove(t.m.dex, i);
      if (l < 2 || l + DEN_CANDY_LVLS > MAX_LEVEL || !m || m >= MOVE_COUNT || m == MV_STRUGGLE) continue;
      bool alone = true;   // the only move the candy's levels unlock, so the checks below are about it
      for (uint8_t j = 0; j < learnCount(t.m.dex); j++) {
        const uint8_t lj = moveUnlockLevel(t.m.dex, j);
        if (learnMove(t.m.dex, j) != m && lj >= l && lj < l + DEN_CANDY_LVLS) alone = false;
      }
      if (alone) { target = m; at = l; }
    }
    ck(target != 0, "(premise: the partner has a level-up move to reach)");
    auto setUp = [&]() {
      t.c.level = (uint8_t)(at - 1);
      uint8_t k = 0;
      for (uint8_t m = 1; m < MOVE_COUNT && k < MOVE_SLOTS; m++)
        if (m != target && m != MV_STRUGGLE) t.c.moves[k++] = m;
      r.learnN = 0;
      r.ware[3].sold = false;
      r.dust = 1000;
    };
    setUp();
    uint8_t four[MOVE_SLOTS];
    memcpy(four, t.c.moves, MOVE_SLOTS);
    ck(denBuy(3, 0) && !memcmp(four, t.c.moves, MOVE_SLOTS), "a level up with four moves known overwrites none");
    const DenLearn *q = denLearnNext();
    ck(q && q->who == 0 && q->mv == target, "...the new move waits for an answer");
    reload();
    q = denLearnNext();
    ck(q && q->mv == target, "...and is still waiting after a killed app");
    DenRun &r2 = gDen;
    ck(denLearnAnswer(1) && r2.team[0].c.moves[1] == target && r2.team[0].c.moves[0] == four[0] &&
       r2.team[0].c.moves[2] == four[2] && r2.team[0].c.moves[3] == four[3],
       "answering with a slot puts it there, the rest untouched");
    ck(!denLearnNext() || denLearnNext()->mv != target, "...and it is answered");
    ck(!denLearnAnswer(MOVE_SLOTS), "a slot past the four is refused");
    setUp();
    memcpy(four, t.c.moves, MOVE_SLOTS);
    denBuy(3, 0);
    ck(denLearnNext() && denLearnAnswer(DEN_LEARN_SKIP) && !memcmp(four, t.c.moves, MOVE_SLOTS) && !r.learnN,
       "DON'T LEARN lets it go, the four untouched");
    setUp();
    t.c.moves[3] = 0;
    denBuy(3, 0);
    ck(t.c.moves[3] == target && !denLearnNext(), "with an empty slot it is learnt at once, nothing asked");
    // one waiting for a member who has since been replaced is not asked
    setUp();
    denBuy(3, 0);
    ck(denLearnNext() != nullptr, "(premise: one waits)");
    t.m.dex = t.m.dex == 1 ? 4 : 1;
    t.c.dex = t.m.dex;
    ck(!denLearnNext() && !r.learnN, "a move waiting for a member who was replaced is dropped");
    denForfeit();
    denFinish();
  }

  // --- Kecleon's Mart ---------------------------------------------------------
  {
    denStart(DAY + 3, 4242);
    DenRun &r = gDen;
    walkTo(DR_MAP);
    forgetMoves();   // so the disc has a move somebody can learn
    ck(walkTo(DR_MART, DN_MART), "a MART on the way");
    ck(r.ware[0].kind == DW_CHARM && r.ware[1].kind == DW_HERB && r.ware[2].kind == DW_DISC &&
       r.ware[3].kind == DW_CANDY && r.ware[4].kind == DW_POTION && r.ware[5].kind == DW_CHARM && r.ware[5].hidden,
       "six wares: a charm, a herb, a disc, a candy, a potion and a mystery charm");
    ck(!strcmp(denWareName(r.ware[5]), "MYSTERY ITEM"), "...the mystery one shows no name");
    const DenWare shelf0 = r.ware[0];
    reload();
    ck(gDen.phase == DR_MART && gDen.ware[0].id == shelf0.id, "a killed app comes back to the same shelf");
    r.dust = 0;
    ck(!denBuy(0), "no dust, no sale");
    r.dust = 1000;
    ck(!denBuy(1), "a REVIVAL HERB with every heart is no use");
    r.hearts = DEN_HEARTS - 1;
    ck(denBuy(1) && r.hearts == DEN_HEARTS && r.dust == 1000 - denWarePrice(r.ware[1]), "...one heart down, it gives it back");
    ck(!denBuy(1), "a sold ware stays sold");
    const uint8_t lvl = r.team[0].c.level;
    ck(denBuy(3, 0) && r.team[0].c.level == lvl + DEN_CANDY_LVLS, "a RARE CANDY: two levels");
    ck(!denBuy(4, 0), "a POTION on a creature at full HP is no use");
    r.team[0].c.hp = r.team[0].c.maxHp / 4;
    const uint16_t hp = r.team[0].c.hp;
    ck(denBuy(4, 0) && r.team[0].c.hp == hp + r.team[0].c.maxHp / 2, "...on a hurt one it heals half");
    const uint8_t n = denCharmCount(r);
    ck(denBuy(5) && denCharmCount(r) == n + 1 && !r.ware[5].hidden, "the mystery charm, bought, is revealed and held");
    ck(denLeave() && r.phase == DR_MAP, "LEAVE");
    denForfeit();
    denFinish();
  }

  // --- stealing ---------------------------------------------------------------
  {
    uint32_t caught = 0, free = 0;
    bool kecleon = true, closed = true, kept = true;
    for (uint32_t seed = 1; seed <= 40; seed++) {
      denStart(DAY + 4, seed);
      DenRun &r = gDen;
      if (!walkTo(DR_MART, DN_MART)) { denForfeit(); denFinish(); continue; }
      r.hearts = DEN_HEARTS - 1;
      kept &= denSteal(1) && r.hearts == DEN_HEARTS;
      for (const DenWare &w : r.ware) closed &= w.kind == DW_NONE;
      if (r.phase == DR_FIGHT) {
        caught++;
        kecleon &= r.fight.foe.mon.dex == DEN_KECLEON && r.fight.foe.alpha &&
                   r.foeLevel == denFoeLevel(r.layer, r.floor) + DEN_KECLEON_LEVELS;
      } else {
        free++;
        kecleon &= r.phase == DR_MAP;
      }
      denForfeit();
      denFinish();
    }
    printf("      %u thefts: %u caught, %u got away\n", caught + free, caught, free);
    ck(kept, "a stolen ware is yours either way");
    ck(closed, "...and the mart is closed to a thief");
    ck(kecleon, "caught: an alpha KECLEON above its floor; not caught: back to the map");
    ck(caught > free && free > 0, "Kecleon notices most thefts, not all");
  }

  // --- the camp: TUTOR and DIG, and SOOTHE BELL ----------------------------
  {
    denStart(DAY + 5, 515);
    DenRun &r = gDen;
    ck(walkTo(DR_CAMP, DN_CAMP), "a camp");
    DenMember &t = r.team[0];
    uint8_t opts[DEN_TUTOR_MAX];
    // empty three slots so the learnset has something to offer
    t.c.moves[1] = t.c.moves[2] = t.c.moves[3] = 0;
    uint8_t n = denTutorOptions(t, opts, DEN_TUTOR_MAX);
    if (!n) {   // a partner whose whole learnset is in use at its level: raise it
      t.c.level = 60;
      n = denTutorOptions(t, opts, DEN_TUTOR_MAX);
    }
    bool fresh = n > 0;
    for (uint8_t i = 0; i < n; i++)
      for (uint8_t m : t.c.moves) fresh &= m != opts[i];
    ck(fresh, "the TUTOR offers learnset moves it does not know");
    ck(n && denTutorOptions(t, nullptr, 0) >= n, "...and the count the screen asks for (no buffer) finds them too");
    ck(!denCamp(DEN_CAMP_TUTOR, 0, n, 1), "an option past the list is refused");
    ck(denCamp(DEN_CAMP_TUTOR, 0, 0, 1) && t.c.moves[1] == opts[0] && r.phase == DR_MAP, "TUTOR teaches it, and is the camp's one action");
    ck(walkTo(DR_CAMP, DN_CAMP), "the next camp");
    const uint16_t d = r.dust;
    ck(denCamp(DEN_CAMP_DIG) && r.dust == d + denDustFor(r, (uint16_t)(DEN_DIG_DUST + 10 * r.layer)), "DIG finds dust");
    ck(walkTo(DR_CAMP, DN_CAMP), "the next camp");
    r.charms[denCharmCount(r)] = charm("SOOTHE BELL");
    r.team[0].c.hp = 1;
    ck(denCamp(DEN_CAMP_REST) && r.team[0].c.hp == 1 + r.team[0].c.maxHp * 60 / 100, "SOOTHE BELL: a rest heals 60%");
    denForfeit();
    denFinish();
  }

  // --- the record ---------------------------------------------------------------
  {
    static uint8_t buf[DEN_BLOB_CAP];
    denStart(DAY + 6, 4242);
    DenRun &r = gDen;
    walkTo(DR_MART, DN_MART);
    r.dust = 321;
    r.charms[0] = 3; r.charms[1] = 17;
    r.ware[2].sold = true;
    uint16_t n = denEncode(r, buf, sizeof(buf), 1);
    DenRun out;
    ck(n && denDecode(buf, n, out), "a run at the mart encodes and decodes");
    bool same = out.dust == 321 && out.trait == r.trait && out.charms[0] == 3 && out.charms[1] == 17 && !out.charms[2];
    for (uint8_t i = 0; i < DEN_WARES; i++)
      same &= out.ware[i].kind == r.ware[i].kind && out.ware[i].id == r.ware[i].id &&
              out.ware[i].hidden == r.ware[i].hidden && out.ware[i].sold == r.ware[i].sold;
    ck(same, "dust, trait, charms and the shelf come back as they were");
    printf("      the record is %u bytes of %u\n", n, DEN_BLOB_CAP);
    r.charms[2] = 3;
    n = denEncode(r, buf, sizeof(buf), 1);
    ck(!denDecode(buf, n, out), "a charm held twice is refused");
    r.charms[2] = DEN_CHARM_COUNT;
    n = denEncode(r, buf, sizeof(buf), 1);
    ck(!denDecode(buf, n, out), "a charm past the table is refused");
    r.charms[2] = 0; r.charms[3] = 5;
    n = denEncode(r, buf, sizeof(buf), 1);
    ck(!denDecode(buf, n, out), "a gap in the charms is refused");
    r.charms[3] = 0;
    r.ware[0].kind = DW_KINDS;
    n = denEncode(r, buf, sizeof(buf), 1);
    ck(!denDecode(buf, n, out), "an unknown ware is refused");
    r.ware[0].kind = DW_CHARM;
    n = denEncode(r, buf, sizeof(buf), 1);
    ck(denDecode(buf, n, out), "(and put right, it decodes again)");
    denForfeit();
    denFinish();
  }

  printf("%s\n", bad ? "denloot_test: FAILED" : "denloot_test: all passed");
  return bad ? 1 : 0;
}
