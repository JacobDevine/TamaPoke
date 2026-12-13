// The Deep Den's bosses, weather and layers (fork_den.h's "Phase 6", fork_denrun.h's
// layers; android/ROGUELIKE_PLAN.md sections 4, 5.5 and 5.6, build-order phase 6).
//
//  - A BOSS's barrier begins a PHASE: shields, its weather, and a CHARGE that
//    is shown as two intents (POWERING UP, then MAX) and always acts LAST, so
//    two actions of yours come before the MAX lands.
//  - The MAX hits the whole team, bench included; GUARD holds for the active
//    creature; a BREAK cancels the charge; an ALPHA never charges.
//  - Weather: RAIN / SUN move the numbers both ways through the same
//    functions the buttons and threat words ask; SANDSTORM / HAIL chip.
//  - Layers: themed bosses and wild foes, a floor's weather from the seed,
//    the boss's second type shown from floor 6, and the record keeps it all.
//
// Damage is pinned with SEISMIC TOSS, which hits for the user's level: a MAX
// SEISMIC TOSS from a level 100 boss is exactly 100 * DEN_MAX_PCT / 100.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_adv.h"
#include "fork_den.h"
#include "fork_denrun.h"
#include "ckpt.h"
#include "battle.h"
#include "pet.h"
#include <cstdio>
#include <cstring>

#ifndef TAMA_NATIVE_TEST
uint32_t g_seed = 37;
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

static uint32_t zero(uint32_t) { return 0; }

static Combatant mon(int16_t dex, uint8_t lvl, uint8_t a, uint8_t b = 0) {
  Combatant c;
  raidMon(c, dex, lvl, 15, false);
  c.moves[0] = a; c.moves[1] = b; c.moves[2] = 0; c.moves[3] = 0;
  return c;
}

static const uint8_t BAR50[RAID_BARRIERS_MAX] = { 50, 0, 0 };
static const int16_t MACHAMP = 68, JOLTEON = 135, SNORLAX = 143, GOLEM = 76;

// Three level-100 MACHAMP against a faster level-100 JOLTEON boss (1000 HP,
// 560 left: one SEISMIC TOSS of 100 crosses its 50% barrier) that knows only
// SEISMIC TOSS. `boss` false makes it a plain alpha with the same barrier.
static void bossFight(DenFight &f, uint8_t a, uint8_t b, bool boss = true, uint8_t wx = DEN_WX_RAIN) {
  Combatant t[DEN_TEAM];
  for (uint8_t i = 0; i < 3; i++) t[i] = mon(MACHAMP, 100, a, b);
  t[3].dex = 0;
  Combatant k = mon(JOLTEON, 100, mv("SEISMIC TOSS"));
  k.maxHp = 1000;
  k.hp = 560;
  denBegin(f, t, DEN_TEAM, k, false, zero);
  denMakeAlpha(f, 3, BAR50, zero);
  if (boss) denMakeBoss(f, wx);
}

static bool act(DenFight &f, uint8_t kind, uint8_t arg, DenTurn &out) { return denAct(f, kind, arg, out, zero); }

static int find(const DenTurn &t, bool (*pred)(const DenEvent &)) {
  for (uint8_t i = 0; i < t.n; i++)
    if (pred(t.ev[i])) return i;
  return -1;
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  const uint8_t TOSS = mv("SEISMIC TOSS"), TACKLE = mv("TACKLE"), WGUN = mv("WATER GUN"),
                EMBER = mv("EMBER"), GROWL = mv("GROWL");
  ck(TOSS && TACKLE && WGUN && EMBER && GROWL, "the moves this test uses exist");
  const uint16_t MAXHIT = 100 * DEN_MAX_PCT / 100;

  // --- a phase begins at the barrier ---------------------------------------------
  {
    DenFight f;
    bossFight(f, TOSS, TACKLE);
    ck(f.foe.boss && f.foe.maxMv == TOSS, "a boss's MAX move is its strongest (here its only) attack");
    ck(f.weather == DEN_WX_NONE && f.foe.phase() == 0, "the fight opens in the first phase, in clear weather");
    DenTurn t;
    act(f, DEN_ACT_MOVE, 0, t);
    const int ph = find(t, [](const DenEvent &e) { return e.phase; });
    ck(ph >= 0 && t.ev[ph].mine && t.ev[ph].barrier, "crossing the barrier begins a phase");
    ck(f.foe.mon.hp == 500 && f.foe.shields == 3, "...the HP stops at the line and the shields come up");
    ck(f.weather == DEN_WX_RAIN, "...and the boss's weather comes up");
    ck(f.foe.charge == DEN_CHG_PENDING && f.foe.intent[0].kind == INTENT_WINDUP && f.foe.intent[0].mv == TOSS &&
       f.foe.intent[1].kind == INTENT_MAX && f.foe.intent[1].mv == TOSS,
       "...and the charge shows at once: POWERING UP, then MAX");
    ck(denCharging(f), "denCharging() says so");

    // the wind-up turn: the boss is FASTER, and still acts last
    const uint16_t hp0 = f.team[0].mon.hp;
    act(f, DEN_ACT_MOVE, 1, t);
    ck(t.n >= 2 && t.ev[0].mine && !t.ev[0].log.missed, "you act first on a charge turn, even against a faster boss");
    const int w = find(t, [](const DenEvent &e) { return e.windup; });
    ck(w >= 0 && !t.ev[w].mine && f.team[0].mon.hp == hp0, "it powers up, and the wind-up hurts nobody");
    ck(f.foe.shields == 2, "your hit broke a shield meanwhile");
    ck(f.foe.charge == DEN_CHG_WOUND && f.foe.intent[0].kind == INTENT_MAX, "the MAX is next");

    // the release: every creature of yours, bench included
    uint16_t before[DEN_TEAM];
    for (uint8_t i = 0; i < DEN_TEAM; i++) before[i] = f.team[i].mon.hp;
    ck(denMaxThreatFor(f, 1) == denThreatFor(f, 1), "a bench creature's threat word during a charge is the MAX's");
    act(f, DEN_ACT_MOVE, 0, t);
    ck(t.ev[0].mine, "...and on the MAX turn too");
    uint8_t hits = 0;
    bool exact = true;
    for (uint8_t i = 0; i < t.n; i++)
      if (t.ev[i].maxHit) {
        hits++;
        exact &= t.ev[i].log.damage == MAXHIT && before[t.ev[i].who] - f.team[t.ev[i].who].mon.hp == MAXHIT;
      }
    printf("      MAX SEISMIC TOSS from a level 100 boss: %u on each\n", MAXHIT);
    ck(hits == 3 && exact, "the MAX hits all three, bench included, for its share");
    ck(f.foe.shields == 1 && f.foe.charge == DEN_CHG_NONE, "a MAX that lands leaves the shields standing");
    ck(f.foe.intent[0].kind == INTENT_MOVE, "then the boss goes back to ordinary moves");
  }

  // --- GUARD on the MAX turn ---------------------------------------------------------
  {
    DenFight f;
    bossFight(f, TOSS, TACKLE);
    DenTurn t;
    act(f, DEN_ACT_MOVE, 0, t);
    act(f, DEN_ACT_MOVE, 1, t);
    const uint16_t a0 = f.team[0].mon.hp, b0 = f.team[1].mon.hp;
    act(f, DEN_ACT_GUARD, 0, t);
    ck(a0 - f.team[0].mon.hp == MAXHIT * DEN_GUARD_PCT / 100 && b0 - f.team[1].mon.hp == MAXHIT,
       "a GUARD holds the MAX off the active creature only");
  }

  // --- a BREAK cancels the charge -------------------------------------------------------
  {
    DenFight f;
    bossFight(f, TOSS, TACKLE);
    DenTurn t;
    act(f, DEN_ACT_MOVE, 0, t);
    f.foe.shields = 1;   // one hit from breaking
    act(f, DEN_ACT_MOVE, 1, t);
    const int br = find(t, [](const DenEvent &e) { return e.broke; });
    ck(br >= 0 && t.ev[br].cancelled, "a BREAK while it charges cancels the charge");
    const int st = find(t, [](const DenEvent &e) { return e.stunned; });
    ck(st >= 0 && t.ev[st].log.move == TOSS && find(t, [](const DenEvent &e) { return e.windup; }) < 0,
       "...the stun eats the wind-up, which keeps its move's name");
    ck(f.foe.charge == DEN_CHG_NONE && f.foe.intent[0].kind == INTENT_MOVE && f.foe.intent[1].kind != INTENT_MAX,
       "...and no MAX is shown or comes");
    act(f, DEN_ACT_MOVE, 0, t);
    ck(find(t, [](const DenEvent &e) { return e.maxHit; }) < 0, "(it really never lands)");
  }

  // --- a bench creature the MAX can knock out ---------------------------------------------
  {
    DenFight f;
    bossFight(f, TOSS, TACKLE);
    DenTurn t;
    act(f, DEN_ACT_MOVE, 0, t);
    f.team[2].mon.hp = MAXHIT - 5;
    ck(denThreatFor(f, 2) == THREAT_KO, "the threat word warns about a bench creature too");
    act(f, DEN_ACT_MOVE, 1, t);
    act(f, DEN_ACT_MOVE, 0, t);
    ck(f.team[2].mon.fainted() && f.state == DEN_ON, "the MAX can knock a bench creature out; the fight goes on");
  }

  // --- an alpha never charges (the negative of the above) -----------------------------------
  {
    DenFight f;
    bossFight(f, TOSS, TACKLE, false);
    DenTurn t;
    act(f, DEN_ACT_MOVE, 0, t);
    ck(f.foe.shields == 3 && find(t, [](const DenEvent &e) { return e.barrier; }) >= 0,
       "an alpha's barrier raises its shields");
    ck(find(t, [](const DenEvent &e) { return e.phase; }) < 0 && f.foe.charge == DEN_CHG_NONE &&
       !denCharging(f) && f.weather == DEN_WX_NONE, "...but no phase, no weather and no charge");
  }

  // --- weather ---------------------------------------------------------------------------------
  {
    ck(denWeatherPct(DEN_WX_RAIN, T_WATER) == DEN_WX_UP_PCT && denWeatherPct(DEN_WX_RAIN, T_FIRE) == DEN_WX_DOWN_PCT &&
       denWeatherPct(DEN_WX_SUN, T_FIRE) == DEN_WX_UP_PCT && denWeatherPct(DEN_WX_SUN, T_WATER) == DEN_WX_DOWN_PCT &&
       denWeatherPct(DEN_WX_SAND, T_WATER) == 100 && denWeatherPct(DEN_WX_NONE, T_FIRE) == 100,
       "RAIN and SUN raise one type and lower the other");
    Combatant c;
    ck(denWeatherFor(mon(6, 50, EMBER), 0) == DEN_WX_SUN && denWeatherFor(mon(9, 50, WGUN), 0) == DEN_WX_RAIN &&
       denWeatherFor(mon(GOLEM, 50, TACKLE), 0) == DEN_WX_SAND && denWeatherFor(mon(131, 50, WGUN), 0) == DEN_WX_RAIN &&
       denWeatherFor(mon(SNORLAX, 50, TACKLE), DEN_WX_HAIL) == DEN_WX_HAIL,
       "a boss's weather follows its first type that has one, else the layer's");
    (void)c;

    // the button and the threat word ask the same numbers the hit uses
    DenFight f;
    Combatant t[1] = { mon(MACHAMP, 50, WGUN, EMBER) };
    denBegin(f, t, 1, mon(SNORLAX, 50, EMBER), false, zero);
    f.weather = DEN_WX_RAIN;
    ck(denMovePct(f, 0) == DEN_WX_UP_PCT && denMovePct(f, 1) == DEN_WX_DOWN_PCT, "RAIN shows on your move buttons");
    ck(denTakenPct(f, 0, EMBER) == DEN_WX_DOWN_PCT, "...and on the foe's hits on you");
    f.weather = DEN_WX_SUN;
    ck(denMovePct(f, 0) == DEN_WX_DOWN_PCT && denTakenPct(f, 0, EMBER) == DEN_WX_UP_PCT, "SUN the other way round");

    // SANDSTORM chips both sides, but not a ROCK type
    DenFight s;
    Combatant u[1] = { mon(MACHAMP, 50, GROWL) };
    denBegin(s, u, 1, mon(SNORLAX, 50, GROWL), false, zero);
    s.weather = DEN_WX_SAND;
    DenTurn out;
    const uint16_t me = s.team[0].mon.hp, foe = s.foe.mon.hp;
    act(s, DEN_ACT_MOVE, 0, out);
    ck(me - s.team[0].mon.hp == s.team[0].mon.maxHp / DEN_WX_CHIP_DIV &&
       foe - s.foe.mon.hp == s.foe.mon.maxHp / DEN_WX_CHIP_DIV, "SANDSTORM takes 1/16 from both sides a turn");
    ck(find(out, [](const DenEvent &e) { return e.weatherHurt; }) >= 0, "...and says so");
    DenFight g;
    Combatant v[1] = { mon(GOLEM, 50, GROWL) };
    denBegin(g, v, 1, mon(SNORLAX, 50, GROWL), false, zero);
    g.weather = DEN_WX_SAND;
    const uint16_t gh = g.team[0].mon.hp;
    act(g, DEN_ACT_MOVE, 0, out);
    ck(g.team[0].mon.hp == gh, "...but not from a ROCK type");
    g.weather = DEN_WX_HAIL;
    act(g, DEN_ACT_MOVE, 0, out);
    ck(g.team[0].mon.hp < gh, "HAIL does chip it");
  }

  // --- the layers -----------------------------------------------------------------------------
  {
    uint8_t bar[RAID_BARRIERS_MAX];
    denBossBarriers(2, bar);
    ck(bar[0] == 50 && bar[1] == 0, "two phases: one barrier at 50%");
    denBossBarriers(3, bar);
    ck(bar[0] == 67 && bar[1] == 34 && bar[2] == 0, "three phases: 67% and 34%");

    nvs().clear();
    denRunBegin();
    uint32_t themed[DEN_LAYERS] = {}, bosses[DEN_LAYERS] = {}, wild = 0, wildThemed = 0;
    uint32_t wx = 0, floors = 0, wrongWx = 0, wxOnFirst = 0;
    bool bossFightOk = true, typesOk = true, weatherFightSeen = false, weatherFightOk = true;
    for (uint32_t seed = 1; seed <= 120; seed++) {
      denForfeit();
      denFinish();
      if (!denStart(5000 + seed, seed * 977) || !denPickPartner(0)) { bossFightOk = false; break; }
      DenRun &r = gDen;
      for (uint8_t layer = 0; layer < DEN_LAYERS; layer++) {
        bosses[layer]++;
        themed[layer] += denThemeHas(layer, r.boss.dex);
        for (uint8_t fl = 0; fl < DEN_FLOORS; fl++) {
          const uint8_t w = denFloorWeather(r.seed, layer, fl);
          if (fl == 0) { wxOnFirst += w != DEN_WX_NONE; continue; }
          floors++;
          wx += w != DEN_WX_NONE;
          wrongWx += w != DEN_WX_NONE && w != DEN_LAYER_TBL[layer].weather;
        }
        // floor 1 is always a fight: its foe
        r.phase = DR_MAP;
        r.floor = DEN_AT_ENTRANCE;
        if (denGo(0)) {
          wild++;
          wildThemed += denThemeHas(layer, r.foe.dex);
        }
        // a floor-2 fight under the layer's weather, if this map has one
        if (denFloorWeather(r.seed, layer, 1)) {
          for (uint8_t c = 0; c < r.width[0] && !weatherFightSeen; c++)
            for (uint8_t c2 = 0; c2 < r.width[1]; c2++) {
              if (!((r.map[0][c].next >> c2) & 1) || r.map[1][c2].kind != DN_FIGHT) continue;
              r.fight = DenFight();
              r.phase = DR_MAP; r.floor = 0; r.col = c;
              if (denGo(c2)) {
                weatherFightSeen = true;
                weatherFightOk &= r.fight.weather == DEN_LAYER_TBL[layer].weather;
              }
              break;
            }
        }
        // the boss, from the floor before it
        r.fight = DenFight();
        r.phase = DR_MAP; r.floor = DEN_FLOORS - 1; r.col = 0;
        typesOk &= denBossTypesShown(r) == 2;
        r.floor = DEN_BOSS_TYPE2_FLOOR - 1;
        typesOk &= denBossTypesShown(r) == 1;
        r.floor = DEN_FLOORS - 1;
        const int16_t boss = r.boss.dex;
        if (!denGo(0)) { bossFightOk = false; break; }
        const DenFoe &k = r.fight.foe;
        bossFightOk &= k.mon.dex == boss && k.boss && k.alpha && r.fight.weather == DEN_WX_NONE &&
                       k.shieldsMax == DEN_BOSS_SHIELDS && k.barrierPct[0] == 50 && k.barrierPct[1] == 0 &&
                       k.phaseWx == denWeatherFor(k.mon, DEN_LAYER_TBL[layer].weather);
        // on to the next layer, as a beaten boss's draft does
        if (layer + 1 < DEN_LAYERS) {
          r.fight = DenFight();
          r.phase = DR_SPOILS;
          r.card[0].kind = DC_RECRUIT;
          r.foe = r.boss;
          if (!denSkip() || r.layer != layer + 1) { bossFightOk = false; break; }
        }
      }
    }
    for (uint8_t l = 0; l < DEN_LAYERS; l++)
      printf("      layer %u (%s): %u of %u bosses of its types\n", l + 1, FT((FStrId)DEN_LAYER_TBL[l].name),
             themed[l], bosses[l]);
    printf("      first-floor foes of the layer's types: %u of %u; floors with weather: %u of %u\n", wildThemed,
           wild, wx, floors);
    ck(themed[0] == bosses[0] && themed[1] == bosses[1] && themed[2] == bosses[2],
       "every boss has one of its layer's types");
    ck(wild > 300 && wildThemed * 100 >= wild * 50 && wildThemed * 100 <= wild * 95,
       "wild foes lean to the layer's types, but not only them");
    ck(!wrongWx && !wxOnFirst, "a floor's weather is its layer's, never on the first floor");
    ck(wx * 100 >= floors * (DEN_WX_FLOOR_PCT - 10) && wx * 100 <= floors * (DEN_WX_FLOOR_PCT + 10),
       "about DEN_WX_FLOOR_PCT of the floors have it");
    ck(weatherFightSeen && weatherFightOk, "a fight on a weather floor is fought in that weather");
    ck(bossFightOk, "a boss fight opens clear, with its phases, shields and the weather it will raise");
    ck(typesOk, "the boss's second type shows from floor 6, not before");
  }

  // --- the record --------------------------------------------------------------------------------
  {
    DenRun &r = gDen;   // standing in the last layer's boss fight
    ck(r.phase == DR_FIGHT && r.fight.foe.boss, "(the run is in a boss fight)");
    DenFight &f = r.fight;
    f.weather = DEN_WX_SUN;
    f.foe.charge = DEN_CHG_WOUND;
    f.foe.intent[0].kind = INTENT_MAX;
    f.foe.intent[0].mv = f.foe.maxMv;
    static uint8_t buf[DEN_BLOB_CAP];
    uint16_t n = denEncode(r, buf, sizeof(buf), 1);
    DenRun out;
    ck(n && denDecode(buf, n, out) && out.fight.weather == DEN_WX_SUN && out.fight.foe.boss &&
       out.fight.foe.charge == DEN_CHG_WOUND && out.fight.foe.maxMv == f.foe.maxMv &&
       out.fight.foe.phaseWx == f.foe.phaseWx && out.fight.foe.intent[0].kind == INTENT_MAX,
       "a boss mid-charge, and its weather, survive the record");
    uint8_t *w = buf + n - CKPT_CRC - (DEN_BOSS_B + DEN_META_B + DEN_LEARN_B);
    w[4] = DEN_CHG_WOUND + 1;
    ckptSeal(buf, n - CKPT_CRC, DEN_MAGIC, DEN_VERSION, 1);
    ck(!denDecode(buf, n, out), "a charge of no kind is refused");
    w[4] = DEN_CHG_WOUND;
    w[1] = 0;
    ckptSeal(buf, n - CKPT_CRC, DEN_MAGIC, DEN_VERSION, 1);
    ck(!denDecode(buf, n, out), "a charge on a foe that is no boss is refused");
    w[1] = 1;
    w[0] = DEN_WX_KINDS;
    ckptSeal(buf, n - CKPT_CRC, DEN_MAGIC, DEN_VERSION, 1);
    ck(!denDecode(buf, n, out), "a weather of no kind is refused");
    w[0] = DEN_WX_SUN;
    ckptSeal(buf, n - CKPT_CRC, DEN_MAGIC, DEN_VERSION, 1);
    ck(denDecode(buf, n, out), "(and the record put back decodes again)");
    // a phase-5 record (no boss block), outside a fight, still reads
    f = DenFight();
    r.phase = DR_MAP;
    r.floor = DEN_FLOORS - 1;
    n = denEncode(r, buf, sizeof(buf), 1);
    ckptSeal(buf, n - CKPT_CRC - (DEN_BOSS_B + DEN_META_B + DEN_LEARN_B), DEN_MAGIC, 3, 1);
    ck(denDecode(buf, n - (DEN_BOSS_B + DEN_META_B + DEN_LEARN_B), out) && out.phase == DR_MAP && !out.fight.foe.boss &&
       out.fight.weather == DEN_WX_NONE, "a record from before bosses reads, with no boss and no weather");
  }

  printf("%s\n", bad ? "denboss_test: FAILED" : "denboss_test: all passed");
  return bad ? 1 : 0;
}
