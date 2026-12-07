// The Deep Den's 1v1 fight (fork_den.h; android/ROGUELIKE_PLAN.md section 5,
// build-order phase 2): GUARD, SWAP, the free replacement, the raid's fight
// rules on one creature at a time, alpha shields and the BREAK, and the stat
// chips. Then 500 fights asserting every foe action was the intent it showed,
// and that an alpha's "then" was kept.
//
// Damage is pinned with SEISMIC TOSS, which hits for the user's level, so a
// share lands on an exact number rather than inside a damage spread.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_adv.h"
#include "fork_den.h"
#include "battle.h"
#include "pet.h"
#include <cstdio>
#include <cstring>

#ifndef TAMA_NATIVE_TEST
uint32_t g_seed = 31;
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

static uint8_t mv(const char *name) {
  for (uint8_t i = 1; i < MOVE_COUNT; i++)
    if (!strcmp(MOVE_TBL[i].name, name)) return i;
  printf("      no move %s\n", name);
  return 0;
}

static void moves(Combatant &c, uint8_t a, uint8_t b = 0, uint8_t d = 0, uint8_t e = 0) {
  c.moves[0] = a; c.moves[1] = b; c.moves[2] = d; c.moves[3] = e;
}

static uint32_t zero(uint32_t) { return 0; }

static Combatant mon(int16_t dex, uint8_t lvl, uint8_t a, uint8_t b = 0) {
  Combatant c;
  raidMon(c, dex, lvl, 15, false);
  moves(c, a, b);
  return c;
}

// A team of `n` MACHAMP (fast enough to matter little) against a big SNORLAX
// that uses `foeMv` every turn.
static void tossFight(DenFight &f, uint8_t n, uint8_t a, uint8_t b, uint8_t foeMv,
                      uint8_t foeLvl = 40) {
  Combatant t[DEN_TEAM];
  for (uint8_t i = 0; i < n; i++) t[i] = mon(68, 100, a, b);
  Combatant k = mon(143, foeLvl, foeMv);
  k.maxHp = k.hp = 60000;
  denBegin(f, t, n, k, false, zero);
}

// One action; the foe's HP lost, or -1 if refused.
static int act(DenFight &f, uint8_t kind, uint8_t arg, DenTurn *keep = nullptr) {
  DenTurn out;
  const uint16_t before = f.foe.mon.hp;
  if (!denAct(f, kind, arg, out, zero)) return -1;
  if (keep) *keep = out;
  return before - f.foe.mon.hp;
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  const uint8_t TOSS = mv("SEISMIC TOSS"), TACKLE = mv("TACKLE"), EQ = mv("EARTHQUAKE"),
                SOLAR = mv("SOLAR BEAM"), HBEAM = mv("HYPER BEAM"), DPUNCH = mv("DYNAMIC PUNCH"),
                SDANCE = mv("SWORDS DANCE"), GROWL = mv("GROWL");
  ck(TOSS && TACKLE && EQ && SOLAR && HBEAM && SDANCE && GROWL, "the moves this test uses exist");
  (void)DPUNCH;

  // --- the foe shows its move, and the turn plays it ------------------------
  {
    DenFight f;
    tossFight(f, 2, TACKLE, 0, TOSS);
    ck(f.state == DEN_ON && f.active == 0, "the first creature leads");
    ck(f.foe.intent[0].kind == INTENT_MOVE && f.foe.intent[0].mv == TOSS,
       "a foe's intent is planned before the first turn");
    ck(f.foe.intent[1].kind == INTENT_NONE, "an ordinary foe shows no 'then'");
    DenTurn out;
    act(f, DEN_ACT_MOVE, 0, &out);
    const uint16_t lost = f.team[0].mon.maxHp - f.team[0].mon.hp;
    ck(lost == 40, "SEISMIC TOSS from a level 40 foe takes 40");
  }

  // --- GUARD ----------------------------------------------------------------
  {
    DenFight f;
    tossFight(f, 2, TACKLE, 0, TOSS);
    ck(denCanGuard(f), "a fresh creature can guard");
    DenTurn out;
    ck(act(f, DEN_ACT_GUARD, 0, &out) == 0, "guarding deals no damage");
    const uint16_t lost = f.team[0].mon.maxHp - f.team[0].mon.hp;
    printf("      guarded SEISMIC TOSS: %u of 40\n", lost);
    ck(lost == 40 * DEN_GUARD_PCT / 100, "a guarded hit deals 25%");
    bool flagged = false;
    for (uint8_t i = 0; i < out.n; i++) flagged |= !out.ev[i].mine && out.ev[i].guarded;
    ck(out.n >= 2 && out.ev[0].mine && out.ev[0].guard && flagged,
       "the guard goes first, and the hit it softened says so");
    ck(!denCanGuard(f) && act(f, DEN_ACT_GUARD, 0) == -1, "once a fight per creature");
    act(f, DEN_ACT_MOVE, 0);
    const uint16_t hp = f.team[0].mon.hp;
    act(f, DEN_ACT_MOVE, 0);
    ck(hp - f.team[0].mon.hp == 40, "the guard lasts one turn");
    ck(denCanSwap(f, 1), "(and the bench creature can come in)");
    act(f, DEN_ACT_SWAP, 1);
    ck(denCanGuard(f), "the bench creature has its own guard");
  }

  // --- SWAP -----------------------------------------------------------------
  {
    DenFight f;
    tossFight(f, 3, TOSS, TACKLE, TOSS);
    act(f, DEN_ACT_MOVE, 0);
    act(f, DEN_ACT_MOVE, 0);
    ck(f.team[0].streak == 2, "(premise: the lead has a STALE streak)");
    f.team[0].mon.stage[SI_ATK] = 2;
    const uint16_t leadHp = f.team[0].mon.hp, benchHp = f.team[1].mon.hp;
    DenTurn out;
    ck(act(f, DEN_ACT_SWAP, 1, &out) == 0 && f.active == 1, "SWAP brings the bench creature in");
    ck(f.team[0].mon.hp == leadHp && f.team[1].mon.hp == benchHp - 40,
       "the newcomer takes the foe's intended move, the one leaving does not");
    ck(out.ev[0].mine && out.ev[0].swapIn && out.ev[0].to == 1, "and the swap goes first");
    ck(f.team[0].streak == 0 && f.team[0].lastMv == 0 && f.team[0].mon.stage[SI_ATK] == 0,
       "a creature swapped out comes back fresh: no streak, no stages");
    ck(!denCanSwap(f, 1) && !denCanSwap(f, 3) && act(f, DEN_ACT_SWAP, 1) == -1,
       "no swap to the creature already in, or to an empty slot");

    // The threat word on every bench button is the hit's own formula.
    DenFight g;
    Combatant t[3] = { mon(68, 50, TACKLE), mon(129, 5, TACKLE), mon(130, 60, TACKLE) };
    Combatant k = mon(6, 60, mv("FLAMETHROWER"));
    denBegin(g, t, 3, k, false, zero);
    int same = 0;
    for (uint8_t i = 0; i < 3; i++)
      same += denThreatFor(g, i) == raidThreatOf(g.foe.mon, g.team[i].mon, g.foe.intent[0].mv);
    ck(same == 3, "each SWAP button's threat word is raidThreatOf() for that creature");
    ck(denThreatFor(g, 1) == THREAT_KO && denThreatFor(g, 2) == THREAT_LIGHT,
       "a level 5 MAGIKARP reads CAN KO, a level 60 GYARADOS reads LIGHT");
  }

  // --- STALE and cooldowns, per creature ---------------------------------------
  {
    DenFight f;
    tossFight(f, 2, TOSS, TACKLE, GROWL);
    int d[5];
    for (int i = 0; i < 5; i++) d[i] = act(f, DEN_ACT_MOVE, 0);
    printf("      SEISMIC TOSS five times: %d %d %d %d %d\n", d[0], d[1], d[2], d[3], d[4]);
    ck(d[0] == 100 && d[1] == 80 && d[2] == 65 && d[3] == 50 && d[4] == 50,
       "the same move again hits for 100, 80, 65, then 50%");
    ck(denMovePct(f, 0) == 50 && denMovePct(f, 1) == 100, "the badge shows the next hit's share");
    act(f, DEN_ACT_SWAP, 1);
    act(f, DEN_ACT_SWAP, 0);
    ck(act(f, DEN_ACT_MOVE, 0) == 100, "a swap out and back freshens it");

    DenFight c;
    tossFight(c, 2, EQ, TOSS, GROWL);
    ck(act(c, DEN_ACT_MOVE, 0) > 0, "EARTHQUAKE lands");
    ck(!denCanMove(c, 0) && act(c, DEN_ACT_MOVE, 0) == -1, "then it cools: refused");
    act(c, DEN_ACT_MOVE, 1);
    ck(act(c, DEN_ACT_MOVE, 0) == -1, "still cooling a turn later");
    act(c, DEN_ACT_MOVE, 1);
    ck(act(c, DEN_ACT_MOVE, 0) > 0, "back two turns after");
    ck(!denCanMove(c, 2), "an empty slot is never a move");
  }

  // --- a wind-up locks the turn ---------------------------------------------------
  {
    DenFight f;
    tossFight(f, 2, SOLAR, TOSS, GROWL);
    act(f, DEN_ACT_MOVE, 0);
    ck(f.team[0].mon.charging == SOLAR && denLocked(f), "SOLAR BEAM winds up: the creature is locked");
    ck(!denCanGuard(f) && !denCanSwap(f, 1) && act(f, DEN_ACT_SWAP, 1) == -1 &&
       act(f, DEN_ACT_GUARD, 0) == -1, "locked: no GUARD, no SWAP");
    ck(act(f, DEN_ACT_MOVE, 1) > 0 && f.team[0].lastMv == SOLAR, "any button fires the wind-up");
    ck(!denLocked(f), "and it is free again");
  }

  // --- a foe's wind-up lost to sleep is lost, not fired later off the books ------
  {
    DenFight f;
    tossFight(f, 1, TACKLE, 0, SOLAR);
    act(f, DEN_ACT_MOVE, 0);
    ck(f.foe.mon.charging == SOLAR && f.foe.intent[0].kind == INTENT_MOVE &&
       f.foe.intent[0].mv == SOLAR, "(premise: the foe wound up SOLAR BEAM, and shows it firing)");
    f.foe.mon.ailment = AIL_SLEEP;
    f.foe.mon.ailTurns = 3;
    const uint16_t hp = f.team[0].mon.hp;
    act(f, DEN_ACT_MOVE, 0);
    ck(f.team[0].mon.hp == hp && f.foe.mon.charging == 0,
       "asleep through its release: the wind-up is gone, not kept for later");
  }

  // --- the free replacement, and the end -----------------------------------------
  {
    DenFight f;
    tossFight(f, 2, TACKLE, 0, TOSS, 100);
    f.team[0].mon.hp = 50;   // the next TOSS (100) knocks it out
    act(f, DEN_ACT_MOVE, 0);
    ck(f.state == DEN_REPLACE && f.koCount == 1, "a knocked-out lead asks for its replacement");
    ck(act(f, DEN_ACT_MOVE, 0) == -1 && act(f, DEN_ACT_GUARD, 0) == -1, "only a swap is legal then");
    ck(act(f, DEN_ACT_SWAP, 0) == -1, "and never to the one that is down");
    const uint16_t benchHp = f.team[1].mon.hp;
    const uint16_t turn = f.turn;
    DenTurn out;
    ck(act(f, DEN_ACT_SWAP, 1, &out) == 0 && f.state == DEN_ON && f.active == 1, "the replacement comes in");
    ck(f.team[1].mon.hp == benchHp && f.turn == turn && out.n == 1,
       "for free: no turn passes and the foe does not act");
    ck(f.foe.intent[0].kind == INTENT_MOVE, "and the foe aims its next move at it");
    f.team[1].mon.hp = 50;
    act(f, DEN_ACT_MOVE, 0);
    ck(f.state == DEN_LOST && f.koCount == 2, "the last creature down loses the fight");
    ck(act(f, DEN_ACT_MOVE, 0) == -1 && act(f, DEN_ACT_SWAP, 0) == -1, "nothing is legal after");

    DenFight w;
    tossFight(w, 1, TOSS, 0, GROWL);
    w.foe.mon.hp = 90;
    act(w, DEN_ACT_MOVE, 0);
    ck(w.state == DEN_WON, "knocking the foe out wins");
  }

  // --- alphas: shields, the BREAK, the stun and the exposure -------------------------
  {
    static const uint8_t BAR[RAID_BARRIERS_MAX] = { 50, 0, 0 };
    DenFight f;
    tossFight(f, 2, TOSS, TACKLE, TOSS, 40);
    denMakeAlpha(f, 3, BAR, zero);
    ck(f.foe.alpha && f.foe.intent[1].kind == INTENT_MOVE, "an alpha shows its next move too");
    f.foe.mon.hp = 30001;   // one TOSS from the 50% barrier
    DenTurn out;
    act(f, DEN_ACT_MOVE, 0, &out);
    ck(f.foe.mon.hp == 30000 && f.foe.shields == 3 && out.ev[0].barrier,
       "crossing the barrier stops the hit there and raises 3 shields");
    // FIGHTING on NORMAL: super effective, but the move is stale now.
    act(f, DEN_ACT_MOVE, 0, &out);
    ck(f.foe.shields == 2 && f.foe.mon.hp == 30000, "a STALE super-effective hit breaks only one, and no HP");
    act(f, DEN_ACT_MOVE, 1);   // TACKLE: freshens TOSS
    ck(f.foe.shields == 1, "an ordinary hit breaks one");
    act(f, DEN_ACT_MOVE, 0, &out);
    bool broke = false;
    for (uint8_t i = 0; i < out.n; i++) broke |= out.ev[i].mine && out.ev[i].broke;
    ck(f.foe.shields == 0 && broke, "the last shield BREAKS");
    // MACHAMP is faster than SNORLAX, so it broke before the foe acted: that
    // action was lost on the spot.
    bool lost = false;
    for (uint8_t i = 0; i < out.n; i++) lost |= !out.ev[i].mine && out.ev[i].stunned;
    ck(lost, "a foe broken before it acted loses that action");
    ck(f.foe.exposed == 1 && denMovePct(f, 1) == 150, "and is EXPOSED: the next turn's hits do +50%");
    ck(act(f, DEN_ACT_MOVE, 1) > 0, "(the exposed hit lands)");
    ck(f.foe.exposed == 0 && denMovePct(f, 0) == 100, "for that turn only");

    // A slower attacker breaks AFTER the foe acted: the NEXT action is crossed out.
    DenFight g;
    Combatant t[1] = { mon(143, 100, TOSS) };   // SNORLAX: slow
    Combatant k = mon(65, 40, TOSS);            // ALAKAZAM: fast
    k.maxHp = k.hp = 60000;
    denBegin(g, t, 1, k, false, zero);
    denMakeAlpha(g, 1, BAR, zero);
    g.foe.shields = 1;
    g.foe.barrier = 1;
    const uint8_t then = g.foe.intent[1].mv;
    act(g, DEN_ACT_MOVE, 0);
    ck(g.foe.stunned && g.foe.intent[0].kind == INTENT_STUNNED && g.foe.intent[0].mv == then,
       "broken after it acted: its next intent is shown crossed out");
    const uint16_t hp = g.team[0].mon.hp;
    act(g, DEN_ACT_MOVE, 0);
    ck(g.team[0].mon.hp == hp && !g.foe.stunned, "and that action does not happen");
  }

  // --- stat chips --------------------------------------------------------------------
  {
    Combatant c;
    DenChip ch[2];
    ck(denStatChips(c, ch) == 0, "no changes, no chips");
    c.stage[SI_SPE] = -1;
    c.stage[SI_ATK] = 2;
    c.stage[SI_DEF] = -2;
    c.stage[SI_SPA] = 1;
    const uint8_t n = denStatChips(c, ch);
    ck(n == 2 && ch[0].stat == SI_ATK && ch[0].stage == 2 && ch[1].stat == SI_DEF && ch[1].stage == -2,
       "the two largest changes, ties in stat order");
    ck(denStagePct(0) == 100 && denStagePct(2) == 200 && denStagePct(-2) == 50 && denStagePct(6) == 400,
       "the sheet's multiplier is stagedStat()'s");

    DenFight f;
    tossFight(f, 1, SDANCE, TOSS, TOSS);
    act(f, DEN_ACT_MOVE, 0);
    ck(denStatChips(f.team[0].mon, ch) == 1 && ch[0].stat == SI_ATK && ch[0].stage == 2,
       "SWORDS DANCE in a fight shows ATK +2");
  }

  // --- 500 fights: every foe action was the intent it showed -------------------------
  {
    int actions = 0, wrong = 0, promises = 0, broken = 0, fights = 0, stuns = 0;
    for (int n = 0; n < 500; n++) {
      Combatant t[DEN_TEAM];
      for (uint8_t i = 0; i < DEN_TEAM; i++)
        raidMon(t[i], (int16_t)(1 + (n * 7 + i * 31) % 386), 40, 15, false);
      Combatant k;
      raidMon(k, (int16_t)(1 + (n * 13) % 386), 42, 20, false);
      DenFight f;
      denBegin(f, t, DEN_TEAM, k, n % 2 == 0);
      if (n % 3 == 0) {
        static const uint8_t BAR[RAID_BARRIERS_MAX] = { 66, 33, 0 };
        denMakeAlpha(f, 2, BAR);
      }
      fights++;
      for (int turn = 0; turn < 80 && (f.state == DEN_ON || f.state == DEN_REPLACE); turn++) {
        DenTurn out;
        if (f.state == DEN_REPLACE) {
          for (uint8_t i = 0; i < DEN_TEAM; i++)
            if (denCanSwap(f, i)) { denAct(f, DEN_ACT_SWAP, i, out); break; }
          continue;
        }
        const RaidIntent shown = f.foe.intent[0], then = f.foe.intent[1];
        // a mix of moves, guards and swaps
        const uint32_t r = (uint32_t)random(10);
        bool ok = false;
        if (r == 0 && denCanGuard(f)) ok = denAct(f, DEN_ACT_GUARD, 0, out);
        else if (r == 1) {
          for (uint8_t i = 0; i < DEN_TEAM && !ok; i++)
            if (denCanSwap(f, i)) ok = denAct(f, DEN_ACT_SWAP, i, out);
        }
        for (uint8_t s = 0; s < MOVE_SLOTS && !ok; s++)
          if (denCanMove(f, (uint8_t)((s + r) % MOVE_SLOTS)))
            ok = denAct(f, DEN_ACT_MOVE, (uint8_t)((s + r) % MOVE_SLOTS), out);
        if (!ok) { wrong++; printf("      fight %d turn %d: no legal action (dex %d moves %u %u %u %u cool %u %u %u %u chg %u rech %d)\n", n, turn, f.team[f.active].mon.dex, f.team[f.active].mon.moves[0], f.team[f.active].mon.moves[1], f.team[f.active].mon.moves[2], f.team[f.active].mon.moves[3], f.team[f.active].cool[0], f.team[f.active].cool[1], f.team[f.active].cool[2], f.team[f.active].cool[3], f.team[f.active].mon.charging, f.team[f.active].mon.recharge); break; }
        for (uint8_t i = 0; i < out.n; i++) {
          const DenEvent &e = out.ev[i];
          if (e.mine || e.endTurn) continue;
          actions++;
          bool match;
          if (shown.kind == INTENT_STUNNED || e.stunned) { match = shown.kind == INTENT_STUNNED || e.stunned; stuns += e.stunned; }
          else if (shown.kind == INTENT_RECHARGE) match = e.log.skipped && !e.log.damage;
          else match = e.log.move == shown.mv || (e.log.charged && shown.mv == e.log.move) ||
                       e.log.skipped || e.log.hurtSelf;
          if (!match) {
            wrong++;
            if (wrong < 6)
              printf("      fight %d turn %d: showed kind %u %s, did %s\n", n, turn, shown.kind,
                     MOVE_TBL[shown.mv].name, MOVE_TBL[e.log.move].name);
          }
        }
        if (f.foe.alpha && then.kind == INTENT_MOVE && f.state == DEN_ON) {
          promises++;
          const RaidIntent &now = f.foe.intent[0];
          if (now.mv != then.mv || (now.kind != INTENT_MOVE && now.kind != INTENT_STUNNED)) {
            broken++;
            if (broken < 4)
              printf("      fight %d turn %d: promised %s, now kind %u %s\n", n, turn,
                     MOVE_TBL[then.mv].name, now.kind, MOVE_TBL[now.mv].name);
          }
        }
      }
    }
    printf("      %d fights, %d foe actions, %d stunned, %d alpha promises\n", fights, actions, stuns, promises);
    ck(actions > 3000 && promises > 500 && stuns > 10, "(premise: thousands of foe actions, promises and stuns)");
    ck(wrong == 0, "every foe action was the intent it showed");
    ck(broken == 0, "an alpha's 'then' is next turn's intent, every time");
  }

  printf(bad ? "\n%d FAILED\n" : "\nall passed\n", bad);
  return bad ? 1 : 0;
}
