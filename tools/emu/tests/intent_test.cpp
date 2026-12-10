// Adventures, 12m (android/ROGUELIKE_PLAN.md 5.1): the boss's INTENTS. The
// screen shows what the boss will do next turn -- the move, the seat and a
// threat word -- and this test holds the engine to it: across hundreds of
// whole fights, every boss action is the intent shown at the start of that
// turn. The only allowed differences are the ones fork_adv.h lists: a BREAK
// stun, a recharge that never came, and a target that went down first (then
// it re-aims with the same move).
//
// Played through the real raidResolve() with the real AI on every seat, so it
// tests the boss the player fights, not a model of it.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_adv.h"
#include "battle.h"
#include "pet.h"
#include "noart.h"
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

static uint32_t rnd(uint32_t n) { return (uint32_t)random((long)n); }

static int16_t anySpecies() {
  for (;;) {
    const int16_t d = (int16_t)(1 + random(DEX_COUNT));
    if (speciesHasArt(d)) return d;
  }
}

int main() {
  forkSetFeatures(true);
  randomSeed(4242);

  // --- the threat word is battleDamage() against the target's HP now ---------
  {
    const uint8_t TACKLE = mv("TACKLE"), GROWL = mv("GROWL");
    Combatant boss, t;
    raidMon(boss, 143, 50, 15, false);
    raidMon(t, 25, 50, 15, false);
    const uint16_t d = battleDamage(boss, t, TACKLE, false, 236);
    t.hp = d;
    ck(raidThreatOf(boss, t, TACKLE) == THREAT_KO, "a hit for all it has left is CAN KO");
    t.hp = d + 1;
    ck(raidThreatOf(boss, t, TACKLE) == THREAT_HEAVY, "one HP more is HEAVY");
    // LIGHT is strictly under 35% of what it has left
    t.hp = (uint16_t)((uint32_t)d * 100 / 35);   // d is then at least 35% of hp
    const bool atLeast = (uint32_t)d * 100 >= (uint32_t)t.hp * 35;
    ck(atLeast && raidThreatOf(boss, t, TACKLE) == THREAT_HEAVY, "35% of its HP is still HEAVY");
    t.hp = (uint16_t)((uint32_t)d * 100 / 35 + 3);
    ck(raidThreatOf(boss, t, TACKLE) == THREAT_LIGHT, "under 35% is LIGHT");
    ck(raidThreatOf(boss, t, GROWL) == THREAT_LIGHT, "a status move is LIGHT");
  }

  // --- a fresh boss shows its plan before the first turn ----------------------
  {
    RaidBattle b;
    raidBegin(b, RAID_NORMAL, nullptr);
    Combatant s, k;
    for (uint8_t i = 0; i < RAID_SEATS; i++) { raidMon(s, 25, 50, 15, false); raidSeat(b, i, SEAT_AI, s); }
    raidMon(k, 143, 50, 15, false);
    raidSetBoss(b, k, 0, true);
    bool shown = b.boss.actions == 2;
    for (uint8_t a = 0; a < b.boss.actions; a++)
      shown &= b.boss.intent[a].kind == INTENT_MOVE && b.boss.intent[a].target < RAID_SEATS &&
               b.boss.intent[a].mv && b.boss.intent[a].mv < MOVE_COUNT;
    ck(shown, "a final boss on normal shows both of its actions before the first turn");
    RaidBattle e;
    raidBegin(e, RAID_NORMAL, nullptr);
    raidSetBoss(e, k, 0, true);
    ck(e.boss.intent[0].kind == INTENT_NONE, "with nobody seated it has nothing to aim at yet");
  }

  // --- the honesty sweep -------------------------------------------------------
  {
    int fights = 0, actions = 0, moves = 0, wrongMove = 0, wrongTarget = 0, reaimed = 0;
    int stuns = 0, badStun = 0, recharges = 0, badRecharge = 0, missingPlan = 0, charges = 0;
    for (int f = 0; f < 500; f++) {
      RaidBattle b;
      uint8_t hearts = RAID_HEARTS;
      raidBegin(b, (uint8_t)(f % RAID_DIFFS), &hearts);
      const uint8_t lvl = raidRules(b.diff).level;
      for (uint8_t i = 0; i < RAID_SEATS; i++) {
        Combatant s;
        raidMon(s, anySpecies(), lvl, 15, false);
        raidSeat(b, i, SEAT_AI, s);
      }
      Combatant k;
      raidMon(k, anySpecies(), lvl, 20, false);
      raidSetBoss(b, k, 0, f % 2 == 0);
      fights++;
      for (int turn = 0; turn < 60 && b.state == RAID_ON; turn++) {
        RaidIntent shown[RAID_INTENTS];
        memcpy(shown, b.boss.intent, sizeof(shown));
        if (shown[0].kind == INTENT_NONE) missingPlan++;
        raidFillAI(b);
        RaidTurn out;
        raidResolve(b, out, rnd);
        uint8_t downSoFar = 0, a = 0;
        bool brokeThisTurn = false;
        for (uint8_t i = 0; i < out.n; i++) {
          const RaidEvent &e = out.ev[i];
          if (e.actor == RAID_BOSS_ACTOR && !e.endTurn && !e.revived) {
            const RaidIntent in = a < RAID_INTENTS ? shown[a] : RaidIntent();
            actions++;
            if (e.stunned) {
              stuns++;
              if (!(in.kind == INTENT_STUNNED || brokeThisTurn)) badStun++;
            } else if (in.kind == INTENT_STUNNED) {
              badStun++;   // it said it was stunned, and acted
            } else if (in.kind == INTENT_RECHARGE) {
              recharges++;
              if (!e.log.skipped) badRecharge++;
            } else if (in.kind == INTENT_MOVE) {
              moves++;
              if (MOVE_TBL[in.mv].effect == EF_CHARGE) charges++;
              if (e.log.move != in.mv) {
                wrongMove++;
                if (wrongMove <= 5)
                  printf("      DBG intent %s got %s skipped=%d hurtSelf=%d charged=%d target %u->%u ail=%u\n",
                         MOVE_TBL[in.mv].name, MOVE_TBL[e.log.move].name, e.log.skipped, e.log.hurtSelf,
                         e.log.charged, in.target, e.target, b.boss.mon.ailment);
              }
              if (e.target != in.target) {
                if ((downSoFar >> in.target) & 1) reaimed++;
                else wrongTarget++;
              }
            }
            a++;
          }
          if (e.staggered) brokeThisTurn = true;
          if (e.heartsLost) {
            if (e.target < RAID_SEATS && !e.targetHp) downSoFar |= 1 << e.target;
            if (e.actor < RAID_SEATS && !e.actorHp) downSoFar |= 1 << e.actor;
          }
        }
      }
    }
    printf("      %d fights, %d boss actions: %d moves (%d charge moves), %d re-aimed at a seat already down,\n"
           "      %d stunned, %d recharging\n", fights, actions, moves, charges, reaimed, stuns, recharges);
    ck(actions > 2000 && moves > 1500, "(premise: thousands of boss actions, nearly all of them moves)");
    ck(stuns > 50 && recharges > 0 && reaimed > 0,
       "(premise: stuns, recharges and re-aims all happened, so their rules were exercised)");
    ck(missingPlan == 0, "every turn of every fight started with an intent shown");
    ck(wrongMove == 0, "every boss move was the move its intent showed");
    ck(wrongTarget == 0, "and at the seat it showed, unless that seat had already gone down");
    ck(badStun == 0, "it lost an action to a stun only after a BREAK, and never acted through one");
    ck(badRecharge == 0, "a turn shown as recharging was never an attack");
  }

  // --- after a BREAK, the next turn's intent says so ---------------------------
  {
    const uint8_t QUICK = mv("QUICK ATTACK"), TOSS = mv("SEISMIC TOSS");
    RaidBattle b;
    raidBegin(b, RAID_EASY, nullptr);
    Combatant s, k;
    raidMon(s, 68, 50, 15, false);
    s.moves[0] = QUICK; s.moves[1] = s.moves[2] = s.moves[3] = 0;
    raidSeat(b, 0, SEAT_LOCAL, s);
    raidMon(k, 143, 50, 15, false);
    k.moves[0] = TOSS; k.moves[1] = k.moves[2] = k.moves[3] = 0;
    raidSetBoss(b, k, 0, false);   // a stage foe: one action
    // The boss moves FIRST (QUICK ATTACK is +1, so make the boss the faster
    // and use a move without priority): its action is spent before the break.
    b.seat[0].mon.moves[0] = TOSS;
    b.boss.shields = 1;
    b.boss.barrier = 1;
    b.boss.mon.base[SI_SPE] = 999;
    raidPlanIntents(b);
    raidSetAction(b, 0, 0);
    RaidTurn out;
    raidResolve(b, out, rnd);
    ck(b.boss.shields == 0 && b.boss.stunned, "the last shield broken after the boss acted: the stun waits");
    ck(b.boss.intent[0].kind == INTENT_STUNNED, "and the next turn's intent shows it stunned");
    const uint16_t hp = b.seat[0].mon.hp;
    raidSetAction(b, 0, 0);
    raidResolve(b, out, rnd);
    bool lost = false;
    for (uint8_t i = 0; i < out.n; i++) lost |= out.ev[i].actor == RAID_BOSS_ACTOR && out.ev[i].stunned;
    ck(lost && b.seat[0].mon.hp == hp && !b.boss.stunned, "that turn it loses its action, and only that one");
    ck(b.boss.intent[0].kind == INTENT_MOVE, "then it plans to act again");
  }

  printf("%s (%d failed)\n", bad ? "FAILED" : "all passed", bad);
  return bad ? 1 : 0;
}
