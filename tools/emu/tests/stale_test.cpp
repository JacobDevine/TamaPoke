// Adventures, 12m (android/ROGUELIKE_PLAN.md 5.2, 5.3, 5.5): the rules that
// stop one move pressed every turn from being the answer. STALE (each repeat
// hits softer), COOLDOWNS (a big move sits out), the shield rule (a stale hit
// breaks at most one) and the BREAK stun, plus the run record that keeps all of
// it across a killed app.
//
// Damage is pinned with SEISMIC TOSS, which hits for the user's level, so a
// stale share lands on an exact number rather than inside a damage spread.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_adv.h"
#include "battle.h"
#include "ckpt.h"
#include "pet.h"
#include <cstdio>
#include <cstring>

#ifndef TAMA_NATIVE_TEST
uint32_t g_seed = 29;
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

// One seat (MACHAMP at 100) against a boss that cannot act, past every barrier
// and with no shields, so each hit lands in full.
static void tossFight(RaidBattle &b, uint8_t a, uint8_t c = 0) {
  raidBegin(b, RAID_EASY, nullptr);
  Combatant k;
  raidMon(k, 143, 100, 15, false);
  moves(k, 0);
  raidSetBoss(b, k, 0, false);
  b.boss.mon.maxHp = b.boss.mon.hp = 60000;
  b.boss.barrier = RAID_BARRIERS_MAX;
  Combatant s;
  raidMon(s, 68, 100, 15, false);
  moves(s, a, c);
  raidSeat(b, 0, SEAT_LOCAL, s);
}

// Plays slot `slot` once; returns the damage it did, or -1 if it was refused.
static int hit(RaidBattle &b, uint8_t slot) {
  if (!raidSetAction(b, 0, slot)) return -1;
  const uint16_t before = b.boss.mon.hp;
  RaidTurn out;
  raidResolve(b, out, zero);
  return before - b.boss.mon.hp;
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  const uint8_t TOSS = mv("SEISMIC TOSS"), TACKLE = mv("TACKLE"), QUICK = mv("QUICK ATTACK"),
                EQ = mv("EARTHQUAKE"), DCLAW = mv("DRAGON CLAW"), FLAME = mv("FLAMETHROWER"),
                HBEAM = mv("HYPER BEAM"), SOLAR = mv("SOLAR BEAM"), GROWL = mv("GROWL");
  ck(TOSS && TACKLE && QUICK && EQ && DCLAW && FLAME && HBEAM && SOLAR && GROWL,
     "the moves this test uses exist");

  // --- STALE --------------------------------------------------------------------
  {
    RaidBattle b;
    tossFight(b, TOSS, TACKLE);
    int d[6];
    for (int i = 0; i < 5; i++) d[i] = hit(b, 0);
    printf("      SEISMIC TOSS five times in a row: %d %d %d %d %d\n", d[0], d[1], d[2], d[3], d[4]);
    ck(d[0] == 100 && d[1] == 80 && d[2] == 65 && d[3] == 50 && d[4] == 50,
       "the same move again in a row hits for 100, 80, 65, then 50% and stays there");
    hit(b, 1);   // another move freshens it
    d[5] = hit(b, 0);
    ck(d[5] == 100, "using any other move in between freshens it");
    ck(raidStalePct(b.seat[0], TOSS) == 80 && raidStalePct(b.seat[0], TACKLE) == 100,
       "the badge's figure is the next hit's: 80% for the move just used, 100% for another");
  }

  // --- cooldowns, derived from the move -------------------------------------------
  {
    ck(raidMoveCooldown(QUICK) == 0 && raidMoveCooldown(TOSS) == 0, "a small move is always ready");
    ck(raidMoveCooldown(DCLAW) == 1 && raidMoveCooldown(FLAME) == 1, "power 80-99 sits out one turn");
    ck(raidMoveCooldown(EQ) == 2 && raidMoveCooldown(HBEAM) == 2 && raidMoveCooldown(SOLAR) == 2,
       "power 100+, a recharge or a charge move sits out two");
    ck(raidMoveCooldown(GROWL) == 2, "a status move sits out two");
    int wrong = 0;
    for (uint8_t m = 1; m < MOVE_COUNT; m++) {
      const MoveEntry &e = MOVE_TBL[m];
      const bool big = e.cat == MC_STATUS || e.power >= 100 || e.effect == EF_RECHARGE || e.effect == EF_CHARGE;
      if (big && raidMoveCooldown(m) != 2) wrong++;
    }
    ck(wrong == 0, "every big or status move in the table has a cooldown, none forgotten");

    RaidBattle b;
    tossFight(b, EQ, TOSS);
    ck(hit(b, 0) > 0, "EARTHQUAKE lands");
    ck(!raidSlotReady(b.seat[0], 0) && raidSlotReady(b.seat[0], 1), "then it is cooling, and the other move is not");
    ck(hit(b, 0) == -1, "a cooling move cannot be chosen");
    ck(hit(b, 1) >= 0 && hit(b, 0) == -1, "still cooling a turn later");
    ck(hit(b, 1) >= 0 && hit(b, 0) > 0, "and back two turns after it was used");

    // Every move cooling: the one back soonest may be pressed, so a seat is
    // never left with nothing.
    RaidBattle c;
    tossFight(c, EQ, DCLAW);
    c.seat[0].cool[0] = 2;
    c.seat[0].cool[1] = 1;
    ck(!raidSlotReady(c.seat[0], 0) && raidSlotReady(c.seat[0], 1),
       "with every move cooling, the one closest to ready is the one allowed");
    c.seat[0].cool[0] = 1;
    ck(raidSlotReady(c.seat[0], 0) && !raidSlotReady(c.seat[0], 1), "and on a tie, the lower slot");
    ck(!raidSlotReady(c.seat[0], 2), "an empty slot is never ready");
  }

  // --- a charge move cools from when it lands, and goes stale as what fired ------
  {
    RaidBattle b;
    tossFight(b, SOLAR, TOSS);
    raidSetAction(b, 0, 0);
    RaidTurn out;
    raidResolve(b, out, zero);
    ck(b.seat[0].mon.charging == SOLAR && raidSlotReady(b.seat[0], 0) && !b.seat[0].lastMv,
       "winding up is not a use: no cooldown, nothing stale");
    raidFillAI(b);
    raidResolve(b, out, zero);
    ck(!b.seat[0].mon.charging && !raidSlotReady(b.seat[0], 0) && b.seat[0].lastMv == SOLAR,
       "it cools once it fires");
  }

  // --- the companions follow the same rules ---------------------------------------
  {
    int picks = 0, cooling = 0;
    for (int f = 0; f < 60; f++) {
      RaidBattle b;
      uint8_t hearts = RAID_HEARTS;
      raidBegin(b, RAID_NORMAL, &hearts);
      for (uint8_t i = 0; i < RAID_SEATS; i++) {
        Combatant s;
        raidMon(s, (int16_t)(1 + (f * 7 + i * 31) % 151), 50, 15, false);
        raidSeat(b, i, SEAT_AI, s);
      }
      Combatant k;
      raidMon(k, (int16_t)(1 + (f * 13) % 151), 50, 15, false);
      raidSetBoss(b, k, 0, true);
      for (int t = 0; t < 40 && b.state == RAID_ON; t++) {
        RaidBattle before = b;
        raidFillAI(b);
        for (uint8_t i = 0; i < RAID_SEATS; i++)
          if (b.seat[i].pick) {
            picks++;
            if (!raidSlotReady(before.seat[i], b.seat[i].pick - 1)) cooling++;
          }
        RaidTurn out;
        raidResolve(b, out);
      }
    }
    printf("      %d companion picks, %d of a cooling move\n", picks, cooling);
    ck(picks > 500, "(premise: hundreds of companion picks)");
    ck(cooling == 0, "an AI companion never picks a move that is cooling down");
  }

  // --- shields: a stale hit breaks at most one; the last one stuns ----------------
  {
    auto shieldFight = [&](RaidBattle &b, uint8_t shields, bool stale) {
      raidBegin(b, RAID_EASY, nullptr);
      Combatant k;
      raidMon(k, 143, 30, 15, false);   // SNORLAX: normal, so fighting is super effective
      moves(k, 0);
      raidSetBoss(b, k, 0, false);
      b.boss.shields = shields;
      b.boss.barrier = 1;
      Combatant s;
      raidMon(s, 68, 30, 15, false);
      moves(s, TOSS);
      raidSeat(b, 0, SEAT_LOCAL, s);
      if (stale) { b.seat[0].lastMv = TOSS; b.seat[0].streak = 1; }
      raidSetAction(b, 0, 0);
    };
    RaidBattle b;
    RaidTurn out;
    shieldFight(b, 3, false);
    raidResolve(b, out, zero);
    ck(b.boss.shields == 1 && out.ev[0].shieldsBroken == 2 && out.ev[0].stalePct == 100,
       "a fresh super-effective hit breaks two");
    shieldFight(b, 3, true);
    raidResolve(b, out, zero);
    ck(b.boss.shields == 2 && out.ev[0].shieldsBroken == 1 && out.ev[0].stalePct == 80,
       "the same hit gone stale breaks only one");
    ck(raidShieldBreak(200, true) == 1 && raidShieldBreak(200, false) == 2 && raidShieldBreak(100, true) == 1,
       "raidShieldBreak() says so for the planner too");
    shieldFight(b, 1, false);
    b.boss.mon.base[SI_SPE] = 999;   // it acts first, so the stun waits for its next action
    raidResolve(b, out, zero);
    bool brk = false;
    for (uint8_t i = 0; i < out.n; i++) brk |= out.ev[i].staggered;
    ck(b.boss.shields == 0 && brk && b.boss.stunned, "breaking the last shield stuns the boss");

    // A boss that acts AFTER the break loses that very action.
    shieldFight(b, 1, false);
    moves(b.boss.mon, TOSS);
    b.seat[0].mon.moves[0] = QUICK;   // priority: the seat goes first
    b.seat[0].pick = 1;
    raidPlanIntents(b);
    const uint16_t hp = b.seat[0].mon.hp;
    raidResolve(b, out, zero);
    bool stunned = false;
    for (uint8_t i = 0; i < out.n; i++) stunned |= out.ev[i].actor == RAID_BOSS_ACTOR && out.ev[i].stunned;
    ck(stunned && b.seat[0].mon.hp == hp && !b.boss.stunned, "the boss acting after the break loses that action");
  }

  // --- the run's record keeps all of it --------------------------------------------
  {
    nvs().clear();
    advBegin();
    ck(advStart(RAID_NORMAL, 31000) && advPickLoan(0, zero) && advPickDoor(0), "a run in a fight");
    RaidBattle &b = gAdv.battle;
    b.seat[0].cool[1] = 2; b.seat[0].cool[3] = 1;
    b.seat[2].lastMv = TOSS; b.seat[2].streak = 3;
    b.boss.stunned = true;
    b.boss.intent[0].kind = INTENT_STUNNED;
    b.boss.intent[1].kind = INTENT_MOVE; b.boss.intent[1].mv = EQ; b.boss.intent[1].target = 2;
    static uint8_t buf[ADV_BLOB_CAP];
    const uint16_t n = advEncode(gAdv, buf, sizeof(buf), 5);
    AdvRun back;
    const bool ok = advDecode(buf, n, back);
    const RaidBattle &r = back.battle;
    ck(ok && r.seat[0].cool[1] == 2 && r.seat[0].cool[3] == 1 && r.seat[2].lastMv == TOSS &&
       r.seat[2].streak == 3 && r.boss.stunned && r.boss.intent[0].kind == INTENT_STUNNED &&
       r.boss.intent[1].mv == EQ && r.boss.intent[1].target == 2,
       "cooldowns, stale streaks, the stun and the intents come back from the record");

    // a record from before the block: the boss plans afresh rather than showing nothing
    AdvRun old;
    const bool okOld = advDecode(buf, (uint16_t)(n - ADV_DEN_BYTES), old);
    ck(okOld && old.phase == ADV_FIGHT && old.battle.boss.intent[0].kind == INTENT_MOVE &&
       !old.battle.seat[0].cool[1], "an older record loads, its boss planning its intents on the spot");
    bool cut = false;
    for (uint16_t k = 1; k < ADV_DEN_BYTES; k++) cut |= advDecode(buf, (uint16_t)(n - k), old);
    ck(!cut, "a record cut short inside the block is refused");

    // nothing off a record indexes a table unchecked
    const uint16_t den = (uint16_t)(n - CKPT_CRC - ADV_DEN_BYTES);
    struct Bad { uint16_t at; uint8_t v; const char *what; };
    const Bad bads[] = {
      { (uint16_t)(den + 0), 9, "a cooldown longer than any move has" },
      { (uint16_t)(den + 4), (uint8_t)MOVE_COUNT, "a stale move that does not exist" },
      { (uint16_t)(den + 5), RAID_STALE_MAX + 1, "a streak past the cap" },
      { (uint16_t)(den + 4 * 6 + 1), INTENT_STUNNED + 1, "an intent of no kind" },
      { (uint16_t)(den + 4 * 6 + 2), (uint8_t)MOVE_COUNT, "an intent move that does not exist" },
      { (uint16_t)(den + 4 * 6 + 3), RAID_SEATS + 1, "an intent aimed past the seats" },
    };
    for (const Bad &x : bads) {
      static uint8_t m[ADV_BLOB_CAP];
      memcpy(m, buf, n);
      m[x.at] = x.v;
      ckptSeal(m, (size_t)(n - CKPT_CRC), ADV_MAGIC, ADV_VERSION, 5);
      AdvRun out;
      char what[96];
      snprintf(what, sizeof(what), "refused: %s", x.what);
      ck(!advDecode(m, n, out), what);
    }
    // and the same edit with a legal value reads (so the refusals are the values, not the reseal)
    {
      static uint8_t m[ADV_BLOB_CAP];
      memcpy(m, buf, n);
      m[den] = 3;
      ckptSeal(m, (size_t)(n - CKPT_CRC), ADV_MAGIC, ADV_VERSION, 5);
      AdvRun out;
      ck(advDecode(m, n, out) && out.battle.seat[0].cool[0] == 3, "(control: a legal value in the same byte reads)");
    }
    advForfeit();
    advFinish();
  }

  printf("%s (%d failed)\n", bad ? "FAILED" : "all passed", bad);
  return bad ? 1 : 0;
}
