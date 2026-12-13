// The Deep Den's run (fork_denrun.h; android/ROGUELIKE_PLAN.md sections 4
// and 9, build-order phase 3): the partner, walking the map, fights and their
// hearts, the recruit, the camp, the boss and the next layer, the end of a
// run, and the record.
//
// The run is driven through its own API and the real store, never by poking
// its phase. Where a test needs a strong or a weak team it rebuilds the team's
// creatures (advBuild()), which is a creature's state, never the run's.
//
// The headline check is RESUME: a run whose app is killed after every single
// step, with the game's own random() scrambled in between, plays out byte for
// byte like one never interrupted. That is what "seeded by place" buys, and it
// is what makes a bad spoil impossible to reroll by killing the app.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_denrun.h"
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

static const uint32_t DAY = 20500;

static void reload() {
  gDen = DenRun();
  denRunBegin();
}

static void endRun() {
  denForfeit();
  denFinish();
}

static uint16_t bstOf(int16_t d) {
  const DexEntry &e = DEX_TBL[d];
  return (uint16_t)(e.bHp + e.bAtk + e.bDef + e.bSpe + e.bSpA + e.bSpD);
}

static bool attacks(const Combatant &c) {
  for (uint8_t m : c.moves)
    if (m && m < MOVE_COUNT && MOVE_TBL[m].cat != MC_STATUS) return true;
  return false;
}

// Rebuilds team creature `i` at a level, full HP (a test's way to a strong or
// weak team; the run's phase is never touched).
static void setLevel(uint8_t i, uint8_t lvl) {
  DenMember &t = gDen.team[i];
  advBuild(t.c, t.m, lvl, false);
}

// One step of a plain player: the lowest open node, the hardest-hitting ready
// move, the first creature that can come in, every recruit while there is
// room, and an evolution at a camp before a rest. A function of the run's
// state only, so two copies of a run take the same steps.
static bool botStep(DenTurn *turn = nullptr) {
  DenRun &r = gDen;
  DenTurn t;
  switch (r.phase) {
    case DR_PARTNER: return denPickPartner(0);
    case DR_MAP:
      for (uint8_t c = 0; c < DEN_COLS; c++)
        if ((denChoices(r) >> c) & 1) return denGo(c);
      return false;
    case DR_FIGHT: {
      const DenFight &f = r.fight;
      if (f.state == DEN_REPLACE) {
        for (uint8_t i = 0; i < DEN_TEAM; i++)
          if (denCanSwap(f, i)) return denRunAct(DEN_ACT_SWAP, i, turn ? *turn : t);
        return false;
      }
      int best = 0, bp = -1;
      for (uint8_t s = 0; s < MOVE_SLOTS; s++) {
        if (!denCanMove(f, s)) continue;
        const uint8_t mv = f.team[f.active].mon.moves[s];
        const int p = (mv < MOVE_COUNT ? MOVE_TBL[mv].power : 0) * denMovePct(f, s);
        if (p > bp) { bp = p; best = s; }
      }
      return denRunAct(DEN_ACT_MOVE, (uint8_t)best, turn ? *turn : t);
    }
    case DR_SPOILS: {
      // every third draft is rerolled once, when affordable (the resume test
      // then covers a reroll's dice); recruits while there is room, then a
      // charm, then the dust
      if (!r.rerolls && r.fightsWon % 3 == 0 && r.dust >= denRerollCost(r)) return denReroll();
      const uint8_t n = denTeamCount(r);
      if (n < DEN_TEAM) return denTake(0, n);
      for (uint8_t i = 0; i < DEN_CARDS; i++)
        if (r.card[i].kind == DC_CHARM && denTake(i)) return true;
      return denSkip();
    }
    case DR_MART:
      // the first ware it can afford and use (a disc into the lead's last slot)
      for (uint8_t i = 0; i < DEN_WARES; i++)
        if (denWareUsable(r, i, 0, MOVE_SLOTS - 1) && r.dust >= denWareCost(r, i))
          return denBuy(i, 0, MOVE_SLOTS - 1);
      // nothing affordable: on an odd number of wins, steal the first it can use
      if (r.fightsWon & 1)
        for (uint8_t i = 0; i < DEN_WARES; i++)
          if (denWareUsable(r, i, 0, MOVE_SLOTS - 1)) return denSteal(i, 0, MOVE_SLOTS - 1);
      return denLeave();
    case DR_CAMP:
      for (uint8_t i = 0; i < DEN_TEAM; i++)
        if (denCanEvolve(r.team[i])) return denCamp(DEN_CAMP_EVOLVE, i, 0);
      return denCamp(DEN_CAMP_REST);
    case DR_EVENT: {
      // the first open option from one that moves with the run, so the
      // resume test meets fights, snatches and bets, not only the way out
      const uint8_t n = DEN_STORIES[r.story].options;
      for (uint8_t k = 0; k < n; k++) {
        const uint8_t i = (uint8_t)((r.fightsWon + r.layer + k) % n);
        if (denOptionOpen(r, i, 0)) return denChoose(i, 0);
      }
      return false;
    }
    default: return false;
  }
}

// An event's last option is SAFE and always open: the way past it.
static bool passEvent() { return denChoose((uint8_t)(DEN_STORIES[gDen.story].options - 1)); }

// Steps until `phase` (or the run is over). False if it got stuck.
static bool stepUntil(uint8_t phase, int limit = 3000) {
  while (gDen.phase != phase && gDen.phase != DR_OVER && limit-- > 0)
    if (!botStep()) return false;
  return gDen.phase == phase;
}

// Wins the fight on: the team at level 100.
static bool winFight() {
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    if (gDen.team[i].present()) setLevel(i, 100);
  // The fight already holds its copies; give them the same.
  for (uint8_t i = 0; i < DEN_TEAM; i++)
    if (gDen.team[i].present()) {
      const uint8_t g = gDen.fight.team[i].guards;
      gDen.fight.team[i] = DenMon();
      gDen.fight.team[i].mon = gDen.team[i].c;
      gDen.fight.team[i].guards = g;
    }
  for (int k = 0; k < 400 && gDen.phase == DR_FIGHT; k++) botStep();
  return gDen.phase != DR_FIGHT;
}

// A shortcut past a fight the test is not about: the foe at 1 HP and of no
// type that is immune to anything, and the team hitting with TACKLE. (A
// partner with only NORMAL moves cannot touch a 1-HP HONEDGE at all.)
static void foeAtOneHp() {
  static uint8_t tackle = 0;
  for (uint8_t i = 1; !tackle && i < MOVE_COUNT; i++)
    if (!strcmp(MOVE_TBL[i].name, "TACKLE")) tackle = i;
  DenFight &f = gDen.fight;
  f.foe.mon.hp = 1;
  f.foe.mon.typed = true;
  f.foe.mon.type1 = T_NORMAL;
  f.foe.mon.type2 = T_NONE;
  for (DenMon &m : f.team)
    if (m.present()) {
      memset(m.mon.moves, 0, MOVE_SLOTS);
      m.mon.moves[0] = tackle;
    }
}

static void bytesOf(uint8_t *buf, uint16_t &n) { n = denEncode(gDen, buf, DEN_BLOB_CAP, 1); }

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  denRunBegin();
  static uint8_t buf[DEN_BLOB_CAP], buf2[DEN_BLOB_CAP];

  // --- the evolution options ------------------------------------------------
  {
    int16_t o[DEN_EVO_MAX];
    ck(denEvoOptions(133, o, DEN_EVO_MAX) == 8, "EEVEE may become any of its eight");
    ck(denEvoOptions(79, o, DEN_EVO_MAX) == 2, "SLOWPOKE branches two ways");
    ck(denEvoOptions(4, o, DEN_EVO_MAX) == 1 && o[0] == 5, "CHARMANDER becomes CHARMELEON");
    ck(denEvoOptions(6, o, DEN_EVO_MAX) == 0, "CHARIZARD goes nowhere");
    ck(denPartnerOk(4) && !denPartnerOk(5) && !denPartnerOk(6), "a partner is a first form");
    ck(!denPartnerOk(144) && !denPartnerOk(151), "...never a legendary or mythical");
    ck(denEvoDeadEnd(755) && !denPartnerOk(755), "...never one whose next form has no sprite (MORELULL)");
    bool noDead = true;
    for (int16_t x = 1; x <= DEX_COUNT; x++) if (denPartnerOk(x) && denEvoOptions(x, nullptr, 0) == 0) noDead = false;
    ck(noDead && !denEvoDeadEnd(4) && !denEvoDeadEnd(6), "every partner can evolve; CHARMANDER and a final form are no dead ends");
  }

  // --- starting, and the partner --------------------------------------------
  {
    ck(denStartCost(DAY) == 0, "the day's first run is free");
    ck(denStart(DAY, 4242), "a run starts");
    DenRun &r = gDen;
    ck(r.phase == DR_PARTNER && r.hearts == DEN_HEARTS, "it opens on the partner pick with every heart");
    bool okP = true, distinct = true;
    for (uint8_t i = 0; i < DEN_PARTNERS; i++) {
      okP &= denPartnerOk(r.partner[i].dex);
      for (uint8_t j = 0; j < i; j++)
        distinct &= DEX_TBL[r.partner[i].dex].type1 != DEX_TBL[r.partner[j].dex].type1;
    }
    ck(okP, "all three partners are first forms");
    ck(distinct, "...of three different types");
    ck(r.boss.dex && !DEX_TBL[r.boss.dex].evolvesTo &&
       bstOf(r.boss.dex) <= denBstCap(denFoeLevel(0, DEN_FLOORS), true),
       "the layer's boss is known from the start: a final form within the boss cap");
    ck(denStartCost(DAY) == ADV_RUN_PRICE && denStartCost(DAY + 1) == 0, "the free run is spent; tomorrow's is not");
    ck(!denStart(DAY, 1), "no second run while one is on");
    ck(!denGo(0), "no walking before a partner");
    ck(!denPickPartner(DEN_PARTNERS), "a partner past the three is refused");
    const int16_t want = r.partner[1].dex;
    ck(denPickPartner(1) && r.team[0].m.dex == want && denTeamCount(r) == 1, "the partner is the whole team");
    ck(r.team[0].c.level == DEN_START_LEVEL && r.team[0].c.hp == r.team[0].c.maxHp && attacks(r.team[0].c),
       "...at the starting level, at full HP, with an attacking move");
    ck(r.phase == DR_MAP && r.floor == DEN_AT_ENTRANCE && denChoices(r) == (1u << r.width[0]) - 1,
       "the map opens with every floor-1 node to choose");
    reload();
    ck(gDen.phase == DR_MAP && gDen.team[0].m.dex == want, "a killed app comes back to the map with its partner");
  }

  // --- a fight, the level up, the recruit -----------------------------------
  {
    DenRun &r = gDen;
    ck(!denGo(r.width[0]), "a column past the floor is refused");
    ck(denGo(0) && r.phase == DR_FIGHT && r.floor == 0 && r.col == 0, "walking onto a FIGHT starts it");
    ck(r.foeLevel == denFoeLevel(0, 0) && r.fight.foe.mon.level == r.foeLevel, "the foe is at its floor's level");
    ck(r.fight.foe.mon.dex == r.foe.dex && !r.fight.foe.alpha, "an ordinary foe, no shields");
    const int16_t foe = r.foe.dex;
    ck(!denGo(0) && !denTake(0, 1) && !denCamp(DEN_CAMP_REST), "nothing else while fighting");
    reload();
    ck(gDen.phase == DR_FIGHT && gDen.fight.foe.mon.dex == foe, "a fight survives a killed app");
    ck(winFight(), "a strong team wins");
    ck(r.phase == DR_SPOILS && r.hearts == DEN_HEARTS, "a won fight offers its foe, and costs no heart");
    ck(r.team[0].c.level == 100, "(the level-100 test team stays capped)");
    ck(!denTake(0, 2), "recruiting past the team's end is refused");
    const uint8_t joins = denRecruitLevel(r);
    ck(joins == 100 - DEN_RECRUIT_LAG, "a recruit joins near the team's best level, not its own floor's");
    ck(denTake(0, 1) && denTeamCount(r) == 2 && r.team[1].m.dex == foe, "the foe joins in the next slot");
    ck(r.team[1].c.level == joins && r.team[1].c.hp == r.team[1].c.maxHp, "...at that level, at full HP");
    ck(r.phase == DR_MAP && r.floor == 0 && denChoices(r) == r.map[0][0].next, "back on the map, onward from that node only");
  }

  // --- a level up keeps the moves and carries the HP ------------------------
  {
    DenRun &r = gDen;
    setLevel(0, 20);
    setLevel(1, 20);
    r.team[0].c.hp = r.team[0].c.maxHp / 2;
    r.team[1].c.hp = 0;   // down: stays down
    const uint8_t keep[MOVE_SLOTS] = { r.team[0].c.moves[0], r.team[0].c.moves[1],
                                       r.team[0].c.moves[2], r.team[0].c.moves[3] };
    const uint16_t max0 = r.team[0].c.maxHp;
    // walk to the next fight and win it at these levels: every floor walked
    // onto is a level, whatever stands on it, and a fight won against a
    // weaker foe adds none
    uint8_t c = 0;
    while (!((denChoices(r) >> c) & 1)) c++;
    uint8_t walked = 0;
    bool perFloor = true;
    while (true) {
      const uint8_t before = r.team[0].c.level;
      denGo(c);
      walked++;
      perFloor &= r.team[0].c.level == before + DEN_FLOOR_LEVELS;
      if (r.phase == DR_FIGHT) break;
      if (r.phase == DR_CAMP) denCamp(DEN_CAMP_REST);
      else if (r.phase == DR_MART) denLeave();
      else if (r.phase == DR_EVENT) passEvent();
      c = 0;
      while (!((denChoices(r) >> c) & 1)) c++;
    }
    ck(perFloor && r.team[0].c.level == 20 + walked * DEN_FLOOR_LEVELS && r.team[1].c.level == r.team[0].c.level,
       "every floor walked onto is a level for every creature, the downed one too");
    const uint8_t atFight = r.team[0].c.level;
    // win it outright: knock the foe's HP to almost nothing
    foeAtOneHp();
    for (int k = 0; k < 50 && r.phase == DR_FIGHT; k++) botStep();
    ck(r.phase == DR_SPOILS, "a one-HP foe falls");
    ck(r.foeLevel < atFight && r.team[0].c.level == atFight, "...and beating a weaker foe adds no level of its own");
    bool kept = true;
    for (uint8_t m : keep)
      if (m) {
        bool has = false;
        for (uint8_t n : r.team[0].c.moves) has |= n == m;
        kept &= has;
      }
    ck(kept, "a level up keeps every move the creature had");
    ck(r.team[0].c.maxHp > max0 && r.team[0].c.hp > 0 && r.team[0].c.hp < r.team[0].c.maxHp,
       "HP rises with the maximum but is not healed");
    ck(r.team[1].c.hp == 0, "a downed creature stays down after a level up");
    denSkip();
    ck(denTeamCount(r) == 2 && r.phase == DR_MAP, "a recruit may be declined");
  }

  // --- the camp: the downed come back, then one action ----------------------
  {
    DenRun &r = gDen;
    // walk until a CAMP (floor 8 always is one), winning fights on the way
    while (r.phase != DR_CAMP) {
      if (r.phase == DR_MAP) { botStep(); continue; }
      if (r.phase == DR_FIGHT) { foeAtOneHp(); botStep(); continue; }
      if (r.phase == DR_SPOILS) { denSkip(); continue; }
      if (r.phase == DR_MART) { denLeave(); continue; }
      if (r.phase == DR_EVENT) { passEvent(); continue; }
      break;
    }
    ck(r.phase == DR_CAMP, "the path reaches a camp");
    ck(r.team[1].c.hp == (uint16_t)(r.team[1].c.maxHp * DEN_REVIVE_PCT / 100), "a downed creature is back at 25% on arrival");
    const uint16_t a = r.team[0].c.hp, b = r.team[1].c.hp;
    ck(!denCamp(DEN_CAMP_EVOLVE, 3, 0), "evolving an empty slot is refused");
    ck(denCamp(DEN_CAMP_REST), "REST");
    const uint16_t wantA = a + r.team[0].c.maxHp * DEN_REST_PCT / 100;
    ck(r.team[0].c.hp == (wantA > r.team[0].c.maxHp ? r.team[0].c.maxHp : wantA) &&
       r.team[1].c.hp == b + r.team[1].c.maxHp * DEN_REST_PCT / 100, "...heals everyone 40% of their maximum");
    ck(r.phase == DR_MAP && !denCamp(DEN_CAMP_REST), "one action a camp");
  }

  // --- EVOLVE ---------------------------------------------------------------
  {
    DenRun &r = gDen;
    // the next camp, with the partner at its evolution level
    while (r.phase != DR_CAMP && r.phase != DR_OVER) {
      if (r.phase == DR_MAP) { botStep(); continue; }
      if (r.phase == DR_FIGHT) { foeAtOneHp(); botStep(); continue; }
      if (r.phase == DR_SPOILS) { denSkip(); continue; }
      if (r.phase == DR_MART) { denLeave(); continue; }
      if (r.phase == DR_EVENT) { passEvent(); continue; }
    }
    const int16_t was = r.team[0].m.dex;
    setLevel(0, 5);
    ck(!denCanEvolve(r.team[0]) && !denCamp(DEN_CAMP_EVOLVE, 0, 0), "below its evolution level it cannot evolve");
    setLevel(0, DEX_TBL[was].evolveLevel);
    r.team[0].c.hp = 1;
    int16_t to[DEN_EVO_MAX];
    const uint8_t n = denEvoOptions(was, to, DEN_EVO_MAX);
    const uint8_t lvl = r.team[0].c.level;
    const uint8_t mv0 = r.team[0].c.moves[0];
    ck(denCanEvolve(r.team[0]) && n >= 1, "at its level it can");
    ck(!denCamp(DEN_CAMP_EVOLVE, 0, n), "an option past the list is refused");
    ck(denCamp(DEN_CAMP_EVOLVE, 0, n - 1), "EVOLVE");
    ck(r.team[0].m.dex == to[n - 1] && r.team[0].c.dex == to[n - 1], "it becomes the option chosen");
    ck(r.team[0].c.level == lvl && r.team[0].c.hp == r.team[0].c.maxHp, "...at the same level, fully healed");
    bool has = false;
    for (uint8_t m : r.team[0].c.moves) has |= m == mv0;
    ck(has, "...keeping its moves");
    reload();
    ck(gDen.team[0].m.dex == to[n - 1] && gDen.phase == DR_MAP, "an evolution survives a killed app");
  }

  // --- hearts: knockouts, a lost fight, a lost boss -------------------------
  {
    DenRun &r = gDen;
    // to the boss, then lose to it with a weak team
    while (!(r.phase == DR_MAP && r.floor == DEN_FLOORS - 1)) {
      if (r.phase == DR_MAP) { botStep(); continue; }
      if (r.phase == DR_FIGHT) { foeAtOneHp(); botStep(); continue; }
      if (r.phase == DR_SPOILS) { denSkip(); continue; }
      if (r.phase == DR_MART) { denLeave(); continue; }
      if (r.phase == DR_EVENT) { passEvent(); continue; }
      if (r.phase == DR_CAMP) { denCamp(DEN_CAMP_REST); continue; }
    }
    ck(denChoices(r) == 1, "after floor 8 the one way on is the boss");
    const uint8_t hearts = r.hearts;
    ck(denGo(0) && r.phase == DR_FIGHT && r.floor == DEN_FLOORS && r.foe.dex == r.boss.dex, "the boss fight");
    // whichever layer the walk reached: the camp sections above stop at the
    // first CAMP they meet, which on some maps is floor 8's, past a boss
    const uint8_t layer0 = r.layer;
    ck(layer0 + 1 < DEN_LAYERS, "(the boss checks start below the last layer)");
    ck(r.fight.foe.alpha && r.fight.foe.shieldsMax == DEN_BOSS_SHIELDS && r.foeLevel == denFoeLevel(layer0, DEN_FLOORS),
       "...an alpha with shields, at the boss's level");
    // a team of two at level 1
    const uint8_t team = denTeamCount(r);
    for (uint8_t i = 0; i < team; i++) {
      setLevel(i, 1);
      r.fight.team[i].mon = r.team[i].c;
    }
    r.hearts = DEN_HEARTS;   // room for the whole team to fall
    int kos = 0;
    for (int k = 0; k < 400 && r.phase == DR_FIGHT; k++) {
      const uint8_t h = r.hearts;
      botStep();
      kos += h - r.hearts;
    }
    ck(r.phase == DR_MAP, "losing a fight with hearts left goes on");
    ck(team >= 2 && kos == DEN_FIGHT_HEARTS && r.hearts == DEN_HEARTS - DEN_FIGHT_HEARTS,
       "a lost fight cost one heart, however many of the team fell");
    bool back = true;
    for (uint8_t i = 0; i < team; i++) back &= r.team[i].c.hp == (uint16_t)(r.team[i].c.maxHp * DEN_REVIVE_PCT / 100);
    ck(back, "the team is back at 25%");
    ck(r.floor == DEN_FLOORS - 1 && denChoices(r) == 1, "a lost boss is fought again");
    (void)hearts;
    // a fight won on the blow that downs the last of yours: everybody is
    // down, so the team gets up as after a loss, and the next fight can be
    // fought (it once began lost, with no action left to take)
    {
      const uint8_t h = r.hearts;
      denGo(0);
      for (uint8_t i = 0; i < team; i++) {
        setLevel(i, 50);
        r.team[i].c.hp = 0;
        r.fight.team[i].mon = r.team[i].c;
      }
      r.team[0].c.hp = r.fight.team[0].mon.hp = 1;   // one left, at 1 HP
      r.fight.active = 0;
      // a hit that cannot miss and the foe is not immune to (whatever the lead
      // happened to know once made this blow a miss on some maps)
      const DexEntry &fe = DEX_TBL[r.fight.foe.mon.dex];
      for (uint8_t mv = 1; mv < MOVE_COUNT; mv++)
        if (MOVE_TBL[mv].effect == EF_NEVER_MISS && MOVE_TBL[mv].cat != MC_STATUS &&
            typeEffPct(MOVE_TBL[mv].type, fe.type1, fe.type2) > 0) {
          r.fight.team[0].mon.moves[0] = mv;
          break;
        }
      r.fight.team[0].cool[0] = 0;
      r.fight.team[0].streak = 0;
      r.fight.team[0].lastMv = 0;
      r.fight.mods.orbCost = 50;                     // a LIFE ORB that will finish it
      r.fight.foe.shields = 0;
      r.fight.foe.mon.hp = 1;
      memset(r.fight.foe.mon.moves, 0, MOVE_SLOTS);
      r.fight.foe.mon.moves[0] = MV_GROWL;
      // ...and its shown intent too: the foe keeps the promise it made before
      // the turn (a QUICK ATTACK there once struck first and lost the fight)
      for (RaidIntent &in : r.fight.foe.intent) in = RaidIntent();
      r.fight.foe.intent[0].kind = INTENT_MOVE;
      r.fight.foe.intent[0].mv = MV_GROWL;
      DenTurn t;
      denRunAct(DEN_ACT_MOVE, 0, t);
      bool up = true;
      for (uint8_t i = 0; i < team; i++) up &= r.team[i].c.hp > 0 && r.team[i].c.hp * 100 <= r.team[i].c.maxHp * 35;
      ck(r.phase == DR_SPOILS && r.hearts == h - DEN_FIGHT_HEARTS + DEN_BOSS_HEARTS,
         "a boss won on the blow that downed the last of yours is still won (a heart lost, the boss's heart back)");
      ck(up, "...and with nobody standing, the team gets up at about 25% (the level up adds a little)");
      ck(denSkip() && r.phase == DR_MAP && r.layer == layer0 + 1, "...and walks on to the next layer");
      uint8_t c = 0;
      while (!((denChoices(r) >> c) & 1)) c++;
      ck(denGo(c) && r.phase == DR_FIGHT && r.fight.state == DEN_ON && denAlive(r.fight) == team,
         "...where the next fight begins with everyone able to act");
    }
    // back to the end of layer 1 for the last-heart check
    for (int k = 0; k < 3000 && !(r.phase == DR_MAP && r.floor == DEN_FLOORS - 1); k++) {
      if (r.phase == DR_MAP) { botStep(); continue; }
      if (r.phase == DR_FIGHT) { foeAtOneHp(); botStep(); continue; }
      if (r.phase == DR_SPOILS) { denSkip(); continue; }
      if (r.phase == DR_MART) { denLeave(); continue; }
      if (r.phase == DR_EVENT) { passEvent(); continue; }
      if (r.phase == DR_CAMP) { denCamp(DEN_CAMP_REST); continue; }
    }
    // and the last heart ends the run at once
    r.hearts = 1;
    denGo(0);
    for (uint8_t i = 0; i < team; i++) { setLevel(i, 1); r.fight.team[i].mon = r.team[i].c; }
    for (int k = 0; k < 400 && r.phase == DR_FIGHT; k++) botStep();
    ck(r.phase == DR_OVER && !r.won && r.hearts == 0, "the knockout that spends the last heart ends the run, lost");
    ck(!denGo(0) && !denForfeit(), "an ended run takes no steps and cannot be given up again");
    reload();
    ck(gDen.phase == DR_OVER && !gDen.won, "...and stays over through a killed app");
    ck(denFinish() && gDen.phase == DR_IDLE && gDen.freeDay == DAY, "finishing clears the run but not the day");
    ck(denStartCost(DAY) == ADV_RUN_PRICE, "...so a second run today costs");
  }

  // --- a whole run won: three layers, three bosses --------------------------
  {
    ck(denStart(DAY + 1, 777), "a new run");
    DenRun &r = gDen;
    int16_t bosses[DEN_LAYERS] = {};
    uint8_t layers = 0;
    bool fresh = true, foesOk = true;
    for (int k = 0; k < 6000 && r.phase != DR_OVER; k++) {
      if (r.phase == DR_MAP && r.floor == DEN_AT_ENTRANCE) {
        if (layers < DEN_LAYERS) bosses[layers] = r.boss.dex;
        fresh &= r.layer == layers;
        layers++;
      }
      if (r.phase == DR_FIGHT && r.fight.turn == 0 && r.fight.state == DEN_ON) {
        const bool boss = r.floor == DEN_FLOORS;
        foesOk &= bstOf(r.foe.dex) <= denBstCap(r.foeLevel, boss) && attacks(r.fight.foe.mon);
        for (uint8_t i = 0; i < DEN_TEAM; i++)
          if (r.team[i].present()) { setLevel(i, 100); r.fight.team[i].mon = r.team[i].c; }
      }
      botStep();
    }
    ck(r.phase == DR_OVER && r.won, "a team that wins every fight clears the Den");
    ck(layers == DEN_LAYERS && fresh, "...through three layers, each starting at its entrance");
    ck(bosses[0] && bosses[1] && bosses[2], "...each with its boss");
    ck(foesOk, "every foe kept to its floor's base-stat cap and could attack");
    ck(r.fightsWon >= DEN_LAYERS * 4, "...winning a fight on most floors");
    denFinish();
  }

  // --- the same seed is the same run; another is not ------------------------
  {
    denStart(DAY + 2, 31337);
    const DenRun a = gDen;
    endRun();
    denStart(DAY + 3, 31337);
    const DenRun b = gDen;
    endRun();
    denStart(DAY + 4, 31338);
    const DenRun c = gDen;
    endRun();
    bool same = a.boss.dex == b.boss.dex && !memcmp(a.width, b.width, DEN_FLOORS);
    for (uint8_t i = 0; i < DEN_PARTNERS; i++)
      same &= a.partner[i].dex == b.partner[i].dex && !memcmp(a.partner[i].iv, b.partner[i].iv, 4);
    ck(same, "one seed: the same partners, map and boss (the Daily Dive, later)");
    bool differ = a.boss.dex != c.boss.dex || memcmp(a.width, c.width, DEN_FLOORS);
    for (uint8_t i = 0; i < DEN_PARTNERS; i++) differ |= a.partner[i].dex != c.partner[i].dex;
    ck(differ, "the next seed: another run");
  }

  // --- RESUME: killed after every step, the run plays out the same ----------
  //
  // A plays straight through. B reloads from the store after every step and
  // scrambles the game's own random() in between. The bot is a function of
  // the run's state, so if every roll comes from the seed and the place, the
  // two end byte for byte the same.
  {
    static const uint32_t SEEDS[] = { 2026, 7, 99, 1234, 4321, 555, 31, 8080 };
    uint32_t steps = 0, turns = 0, drafts = 0, marts = 0, steals = 0, events = 0, storyFights = 0;
    bool same = true;
    for (uint32_t seed : SEEDS) {
      uint32_t st[2] = {};
      uint16_t n[2] = {};
      uint8_t *out[2] = { buf, buf2 };
      for (int pass = 0; pass < 2; pass++) {
        randomSeed(pass ? 999 : 5);
        gDenMeta.xp = 0;   // the first pass's XP would open more partners and charms to the second
        denStart(DAY + 10 + pass, seed);
        for (int k = 0; k < 4000 && gDen.phase != DR_OVER; k++) {
          if (!pass && gDen.phase == DR_FIGHT) turns++;
          if (!pass && gDen.phase == DR_SPOILS) drafts++;
          if (!pass && gDen.phase == DR_MART) marts++;
          if (!pass && gDen.phase == DR_EVENT) events++;
          const uint8_t ph = gDen.phase;
          if (!botStep()) break;
          if (!pass && ph == DR_MART && gDen.phase == DR_FIGHT) steals++;
          if (!pass && ph == DR_EVENT && gDen.phase == DR_FIGHT) storyFights++;
          st[pass]++;
          if (pass) {
            reload();
            randomSeed(12345 + k * 7);
            for (int j = 0; j < k % 5; j++) random(100);
          }
        }
        gDen.freeDay = 0;   // the two fields the two runs set differently on purpose:
        gDen.runNo = 0;     // the day, and the meta record's count of runs started
        bytesOf(out[pass], n[pass]);
        endRun();
      }
      steps += st[0];
      same &= st[0] == st[1] && n[0] == n[1] && !memcmp(buf, buf2, n[0]);
    }
    printf("      %u runs, %u steps (%u fight turns, %u draft steps, %u mart steps, %u caught stealing,\n"
           "      %u events, %u of them fights), each killed after every step\n",
           (unsigned)(sizeof(SEEDS) / sizeof(SEEDS[0])), steps, turns, drafts, marts, steals, events, storyFights);
    ck(turns > 100 && drafts > 10 && marts > 2, "the resumed runs are real ones: fights, drafts and marts");
    ck(steals > 0, "...and a theft that Kecleon caught");
    ck(events > 3 && storyFights > 0, "...and events, one of which started a fight");
    ck(same, "a run killed after every step ends exactly like one never interrupted");
  }

  // --- the record -----------------------------------------------------------
  {
    denStart(DAY + 20, 88);
    while (gDen.phase != DR_FIGHT) botStep();
    botStep();   // one turn in
    uint16_t n = denEncode(gDen, buf, sizeof(buf), 1);
    ck(n > 0 && n <= DEN_BLOB_CAP, "a run mid-fight fits its blob cap");
    printf("      the record is %u bytes of %u\n", n, DEN_BLOB_CAP);
    DenRun out;
    ck(denDecode(buf, n, out), "it decodes");
    bool same = out.phase == gDen.phase && out.seed == gDen.seed && out.hearts == gDen.hearts &&
                out.layer == gDen.layer && out.floor == gDen.floor && out.col == gDen.col &&
                out.fightNo == gDen.fightNo && out.foeLevel == gDen.foeLevel && out.foe.dex == gDen.foe.dex &&
                out.boss.dex == gDen.boss.dex && out.fight.turn == gDen.fight.turn &&
                out.fight.active == gDen.fight.active && out.fight.foe.mon.hp == gDen.fight.foe.mon.hp &&
                out.fight.foe.intent[0].kind == gDen.fight.foe.intent[0].kind &&
                out.fight.foe.intent[0].mv == gDen.fight.foe.intent[0].mv &&
                !memcmp(out.width, gDen.width, DEN_FLOORS);
    for (uint8_t i = 0; i < DEN_TEAM; i++) {
      same &= out.team[i].m.dex == gDen.team[i].m.dex && out.team[i].c.hp == gDen.team[i].c.hp;
      same &= out.fight.team[i].streak == gDen.fight.team[i].streak &&
              out.fight.team[i].lastMv == gDen.fight.team[i].lastMv &&
              !memcmp(out.fight.team[i].cool, gDen.fight.team[i].cool, MOVE_SLOTS) &&
              out.fight.team[i].mon.hp == gDen.fight.team[i].mon.hp;
    }
    for (uint8_t f = 0; f < DEN_FLOORS; f++)
      for (uint8_t c = 0; c < DEN_COLS; c++)
        same &= out.map[f][c].kind == gDen.map[f][c].kind && out.map[f][c].next == gDen.map[f][c].next;
    ck(same, "field by field, the decoded run is the run");

    uint8_t *b = buf + CKPT_HDR;
    const uint8_t phase = b[0];
    b[0] = DR_PHASES;
    ck(!denDecode(buf, n, out), "an unknown phase is refused");
    b[0] = phase;
    b[22] = DEN_FLOORS + 1;
    ck(!denDecode(buf, n, out), "a map of another height is refused (a MAGIC bump, never a reinterpretation)");
    b[22] = DEN_FLOORS;
    const uint16_t dex = ckptRd16(b + 24);
    ckptWr16(b + 24, DEX_COUNT + 1);
    ck(!denDecode(buf, n, out), "a partner past the dex is refused");
    ckptWr16(b + 24, dex);
    ck(!denDecode(buf, n - 20, out), "a truncated record is refused");
    ck(denDecode(buf, n, out), "(and the record put back decodes again)");

    const uint32_t day = gDen.freeDay;
    b[0] = DR_PHASES;
    ckptSeal(buf, n - CKPT_CRC, DEN_MAGIC, DEN_VERSION, 1000);
    nvs().clear();
    Preferences p;
    p.begin("tamapoke", false);
    p.putBytes("denA", buf, n);
    reload();
    ck(gDen.phase == DR_IDLE && gDen.freeDay == day, "an unreadable run is dropped; today's free run stays taken");
  }

  // --- forfeit from anywhere --------------------------------------------------
  {
    nvs().clear();
    denRunBegin();
    bool all = true;
    for (uint8_t want = DR_PARTNER; want <= DR_CAMP; want++) {
      denStart(DAY + 30 + want, 500 + want);
      int k = 0;
      while (gDen.phase != want && gDen.phase != DR_OVER && k++ < 3000) {
        if (gDen.phase == DR_FIGHT && want != DR_FIGHT) foeAtOneHp();
        botStep();
      }
      all &= gDen.phase == want && denForfeit() && gDen.phase == DR_OVER && !gDen.won;
      denFinish();
    }
    ck(all, "a run can be given up from the partner pick, the map, a fight, a recruit and a camp");
  }

  printf("%s\n", bad ? "denrun_test: FAILED" : "denrun_test: all passed");
  return bad ? 1 : 0;
}
