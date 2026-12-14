// Held items (fork_held.h; android/COMMUNITY_PLAN.md, Phase C): one effect
// table with the Den's charms, each item's effect through the real battle
// engine, the record (give, take, the bag, evolution, a stranger's bytes), the
// Mart's item of the day, the trainers' items, and what the trainers holding
// items does to the hard ladder's win rate.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_held.h"
#include "fork_denloot.h"
#include "fork_card.h"
#include "fork_items.h"
#include "ckpt.h"
#include "pet.h"
#include "party.h"
#include "battle.h"
#include "trainers.h"
#include "save.h"
#include "link.h"
#include "dex.h"
#include "moves.h"
#include <cstdio>
#include <cstring>

#ifndef TAMA_NATIVE_TEST
uint32_t g_seed = 99;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
bool wasPressed = false;
uint32_t millis() { return 0; }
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

static uint8_t mvNamed(const char *n) {
  for (uint8_t i = 1; i < MOVE_COUNT; i++)
    if (!strcmp(MOVE_TBL[i].name, n)) return i;
  printf("no move %s\n", n);
  bad++;
  return 0;
}
static uint8_t heldNamed(const char *n) {
  for (uint8_t i = 1; i < HELD_COUNT; i++)
    if (!strcmp(HELD_TBL[i].name, n)) return i;
  printf("no held item %s\n", n);
  bad++;
  return 0;
}
static uint8_t charmNamed(const char *n) {
  for (uint8_t i = 1; i < DEN_CHARM_COUNT; i++)
    if (!strcmp(DEN_CHARMS[i].name, n)) return i;
  return 0;
}

static void mk(Combatant &c, int16_t dex, uint8_t lvl, uint8_t iv = 31) {
  Pet p;
  p.dbgHatchAs(dex, false);
  p.ivAtk = p.ivDef = p.ivSpe = p.ivHp = iv;
  p.ageMinutes = (uint32_t)(lvl - 1) * MINUTES_PER_LEVEL;
  p.relearnFromLevel();
  combatantFromPet(c, p);
}

// One action with the items around it, exactly as btlHeldAct() orders it.
static HeldNews act(Combatant &a, Combatant &b, uint8_t mv, TurnLog &lg) {
  const uint16_t before = heldBeforeAct(a, b, mv);
  battleAct(a, b, mv, lg);
  return heldAfterAct(a, b, before, lg);
}

// The damage `mv` does from a to a fresh b, with the dice fixed.
static uint16_t hitFor(const Combatant &a0, const Combatant &b0, uint8_t mv, uint32_t seed) {
  Combatant a = a0, b = b0;
  b.hp = b.maxHp = 60000;   // nothing faints, so the whole roll shows
  TurnLog lg;
  g_seed = seed;
  act(a, b, mv, lg);
  return lg.damage;
}

// --- the hard ladder, measured -----------------------------------------------------

static bool foeItems = true;
// One trainer, hard: a team of `n` from the pool at the leader's top level
// against its team, both sides smart. The turn is btlResolve()'s order.
static bool fightTrainer(const Trainer &t, const int16_t *pool, uint8_t n, bool youHold) {
  uint8_t top = 0;
  for (int k = 0; k < t.count; k++) if (t.team[k].level > top) top = t.team[k].level;
  Combatant you[6], foe;
  for (uint8_t i = 0; i < n; i++) {
    mk(you[i], pool[i], top);
    if (youHold) forkSquadHeld(you[i], heldNamed("LEFTOVERS"));
  }
  uint8_t ya = 0, fa = 0;
  auto nextFoe = [&](uint8_t i) {
    mk(foe, t.team[i].dex, t.team[i].level, HARD_IV);
    if (foeItems) forkSquadHeld(foe, heldForTrainer(t.team[i].dex, i, t.count, true));
  };
  nextFoe(0);
  for (int turn = 0; turn < 400; turn++) {
    Combatant &me = you[ya];
    const uint8_t mm = aiChooseMove(me, foe, true), fm = aiChooseMove(foe, me, true);
    bool meFirst = battleMovesFirst(me, mm, foe, fm);
    const int8_t claw = heldQuickOrder(me, foe);
    if (claw) meFirst = claw > 0;
    heldClawSpend(me);
    heldClawSpend(foe);
    Combatant *a = meFirst ? &me : &foe, *b = meFirst ? &foe : &me;
    TurnLog lg;
    act(*a, *b, meFirst ? mm : fm, lg);
    if (!b->fainted()) act(*b, *a, meFirst ? fm : mm, lg);
    if (!me.fainted() && !foe.fainted()) {
      battleEndTurn(me, lg);
      heldEndTurn(me, nullptr, nullptr);
      battleEndTurn(foe, lg);
      heldEndTurn(foe, nullptr, nullptr);
    }
    if (foe.fainted()) {
      if (++fa >= t.count) return true;
      nextFoe(fa);
    }
    if (me.fainted() && ++ya >= n) return false;
  }
  return false;
}

static int ladderPct(bool items, bool youHold, int runs) {
  foeItems = items;
  const int16_t pool[6] = { 6, 9, 3, 65, 68, 143 };
  int wins = 0, total = 0;
  for (uint8_t i = 0; i < TRAINER_COUNT; i++) {
    const Trainer &t = TRAINER_SETS[0].list[i];
    for (int r = 0; r < runs; r++) {
      g_seed = 1000 + i * 97 + r;   // the same dice with and without items
      if (fightTrainer(t, pool, t.count, youHold)) wins++;
      total++;
    }
  }
  return wins * 100 / total;
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  heldBegin();

  // ---- the table ------------------------------------------------------------------
  {
    bool names = true, icons = true, boost = true, prices = true;
    for (uint8_t i = 1; i < HELD_COUNT; i++) {
      const HeldItem &h = HELD_TBL[i];
      names &= h.name && strlen(h.name) >= 1 && strlen(h.name) <= 13;
      for (const char *c = h.name; *c; c++) names &= *c >= 32 && *c < 127;
      icons &= h.icon > ICON_NONE && h.icon < ICON_COUNT;
      prices &= h.price > 0;
      if (h.fx == FX_TYPE) boost &= h.param < TYPE_COUNT;
    }
    ck(HELD_COUNT == 27, "26 held items, and nothing at 0");
    ck(names, "every name is ASCII and fits 13 characters");
    ck(prices, "every item has a price");
    ck(icons, "every item has an icon");
    for (uint8_t t = 0; t < TYPE_COUNT; t++)
      boost &= HELD_TBL[HELD_COUNT - TYPE_COUNT + t].fx == FX_TYPE && HELD_TBL[HELD_COUNT - TYPE_COUNT + t].param == t;
    ck(boost, "the type boosters are the tail, one per type in order");
    ck(!heldValid(0) && !heldValid(HELD_COUNT) && !heldValid(255) && heldValid(1), "an id is valid only inside the table");
    ck(!strcmp(heldName(200), "-"), "an unknown id is named as nothing");
  }

  // ---- ONE EFFECT TABLE: a held item is the Den's charm of the same name ------------
  {
    int same = 0, compared = 0;
    for (uint8_t i = 1; i < HELD_COUNT; i++) {
      const uint8_t c = charmNamed(HELD_TBL[i].name);
      if (!c || DEN_CHARMS[c].fx != HELD_TBL[i].fx || DEN_CHARMS[c].param != HELD_TBL[i].param) continue;
      compared++;
      const DenMods a = heldMods(i), b = denModsFor(&c, 1, 0xFF);
      if (!memcmp(&a, &b, sizeof(a))) same++;
    }
    printf("     %d held items share a Den charm's effect and strength\n", compared);
    ck(compared >= 20 && same == compared, "each one builds the identical DenMods the Den's charm does");
    const DenMods band = heldMods(heldNamed("MUSCLE BAND"));
    ck(band.physPct == 110 && band.specPct == 100, "MUSCLE BAND held is +10% physical (the Den's charm is a run's +15%)");
    ck(heldMods(heldNamed("LUM BERRY")).lum && !denModsFor(nullptr, 0, 0xFF).lum, "LUM is held-only: no charm builds it");
  }

  // ---- through the real battle engine ---------------------------------------------
  {
    const uint8_t EMBER = mvNamed("EMBER"), TACKLE = mvNamed("SCRATCH");
    Combatant zard, bulba;
    mk(zard, 4, 90);    // CHARMANDER, high enough that a 10% band shows in the damage
    mk(bulba, 7, 90);   // SQUIRTLE
    const uint16_t plain = hitFor(zard, bulba, EMBER, 7);
    Combatant zc = zard;
    forkSquadHeld(zc, heldNamed("CHARCOAL"));
    const uint16_t charcoal = hitFor(zc, bulba, EMBER, 7);
    printf("     EMBER: %u plain, %u with CHARCOAL\n", plain, charcoal);
    ck(plain > 0 && charcoal >= plain * 120 / 100 && charcoal <= plain * 120 / 100 + 1,
       "CHARCOAL: a fire move +20%, from the same dice");
    ck(hitFor(zc, bulba, TACKLE, 7) == hitFor(zard, bulba, TACKLE, 7), "CHARCOAL leaves a normal move alone");
    Combatant zm = zard;
    forkSquadHeld(zm, heldNamed("MUSCLE BAND"));
    ck(hitFor(zm, bulba, TACKLE, 9) > hitFor(zard, bulba, TACKLE, 9), "MUSCLE BAND: a physical move hits harder");
    ck(hitFor(zm, bulba, EMBER, 9) == hitFor(zard, bulba, EMBER, 9), "MUSCLE BAND leaves a special move alone");
    // nobody holding anything is exactly upstream's battle
    Combatant a = zard, b = bulba, a2 = zard, b2 = bulba;
    TurnLog l1, l2;
    g_seed = 3; battleAct(a, b, EMBER, l1);
    g_seed = 3; act(a2, b2, EMBER, l2);
    ck(a2.dmgPct == 100 && b.hp == b2.hp && l1.damage == l2.damage, "with no items the hooks change nothing");

    // FOCUS SASH: a KO from full leaves 1 HP, once
    Combatant big, sash;
    mk(big, 6, 100);
    mk(sash, 10, 5);   // CATERPIE at 5 against a level 100 CHARIZARD
    forkSquadHeld(sash, heldNamed("FOCUS SASH"));
    TurnLog lg;
    g_seed = 5;
    HeldNews n = act(big, sash, mvNamed("FLAMETHROWER"), lg);
    ck(n.sash && sash.hp == 1 && !lg.targetFainted, "FOCUS SASH: a KO from full HP leaves 1 HP");
    sash.hp = sash.maxHp;
    n = act(big, sash, mvNamed("FLAMETHROWER"), lg);
    ck(!n.sash && sash.fainted(), "and only once a fight");
    Combatant hurt;
    mk(hurt, 10, 5);
    forkSquadHeld(hurt, heldNamed("FOCUS SASH"));
    hurt.hp = hurt.maxHp - 1;
    n = act(big, hurt, mvNamed("FLAMETHROWER"), lg);
    ck(!n.sash && hurt.fainted(), "not from below full HP");

    // SITRUS and ORAN: under half after a hit, a share of max HP, once
    Combatant s;
    mk(s, 143, 50);   // SNORLAX: a big pool, so the shares are clean
    forkSquadHeld(s, heldNamed("SITRUS BERRY"));
    s.hp = s.maxHp / 2 - 1;
    Combatant poke;
    mk(poke, 19, 2);
    n = act(poke, s, mvNamed("TACKLE"), lg);
    const uint16_t share = s.maxHp / 4;
    ck(n.defHeal >= share - 1 && n.defHeal <= share && n.defBerry == heldNamed("SITRUS BERRY"),
       "SITRUS BERRY: under half, a quarter of max HP");
    s.hp = s.maxHp / 2 - 1;
    n = act(poke, s, mvNamed("TACKLE"), lg);
    ck(!n.defHeal, "and only once a fight");
    Combatant o;
    mk(o, 143, 50);
    forkSquadHeld(o, heldNamed("ORAN BERRY"));
    o.hp = o.maxHp / 2;
    n = act(poke, o, mvNamed("TACKLE"), lg);
    ck(n.defHeal == o.maxHp / 10 || n.defHeal + 1 == o.maxHp / 10, "ORAN BERRY: a tenth");

    // LUM: an ailment, cured once
    Combatant l;
    mk(l, 143, 50);
    forkSquadHeld(l, heldNamed("LUM BERRY"));
    l.ailment = AIL_BURN;
    l.confuseTurns = 2;
    n = act(poke, l, mvNamed("TACKLE"), lg);
    ck(n.defLum && l.ailment == AIL_NONE && !l.confuseTurns, "LUM BERRY cures a burn and confusion");
    l.ailment = AIL_POISON;
    n = act(poke, l, mvNamed("TACKLE"), lg);
    ck(!n.defLum && l.ailment == AIL_POISON, "once a fight");

    // LEFTOVERS at the end of a turn
    Combatant lo;
    mk(lo, 143, 50);
    forkSquadHeld(lo, heldNamed("LEFTOVERS"));
    lo.hp = lo.maxHp / 2;
    const uint16_t was = lo.hp;
    const uint16_t healed = heldEndTurn(lo, nullptr, nullptr);
    ck(healed == lo.maxHp * 6 / 100 && lo.hp == was + healed, "LEFTOVERS heals 6% a turn");
    lo.hp = lo.maxHp;
    ck(!heldEndTurn(lo, nullptr, nullptr) && lo.hp == lo.maxHp, "never past full");
    lo.hp = 0;
    ck(!heldEndTurn(lo, nullptr, nullptr) && !lo.hp, "never for a fainted one");
    // the same heal the Den's LEFTOVERS charm gives, through the same function
    const uint8_t lc = charmNamed("LEFTOVERS");
    const DenMods dm = denModsFor(&lc, 1, 0xFF);
    ck(denHealBy(100, 400, dm.leftovers, true) - 100 == 24 && dm.leftovers == HELD_TBL[heldNamed("LEFTOVERS")].param,
       "the Den's charm heals by the same rule and amount");

    // QUICK CLAW: first, once
    Combatant q, slow;
    mk(q, 143, 50);
    mk(slow, 143, 50);
    forkSquadHeld(q, heldNamed("QUICK CLAW"));
    ck(heldQuickOrder(q, slow) == 1 && heldQuickOrder(slow, q) == -1, "QUICK CLAW goes first on its first action");
    heldClawSpend(q);
    ck(heldQuickOrder(q, slow) == 0, "then never again that fight");
    Combatant q2 = slow;
    forkSquadHeld(q2, heldNamed("QUICK CLAW"));
    Combatant q3 = q2;
    ck(heldQuickOrder(q2, q3) == 0, "two claws cancel");
  }

  // ---- the record -------------------------------------------------------------------
  {
    heldClear();
    heldSave();
    const uint32_t K = forkKeyOf(10, 20, 30, 5, false);
    const uint8_t LEFT = heldNamed("LEFTOVERS"), SCARF = heldNamed("SILK SCARF");
    ck(!heldGive(K, 4, LEFT), "nothing to give from an empty bag");
    ck(heldAdd(LEFT, 2) && heldAdd(SCARF), "items go in the bag");
    ck(heldGive(K, 4, LEFT) && heldOf(K, 4) == LEFT && heldOwned(LEFT) == 1, "give: it holds it, the bag has one fewer");
    ck(heldOf(K, 5) == LEFT && heldOf(K, 6) == LEFT, "CHARMELEON and CHARIZARD are the same creature: it keeps it evolving");
    ck(heldOf(K, 7) == HELD_NONE, "a SQUIRTLE with the same IVs is someone else");
    ck(heldGive(K, 4, SCARF) && heldOf(K, 4) == SCARF && heldOwned(LEFT) == 2 && heldOwned(SCARF) == 0,
       "giving another swaps: the first goes back to the bag");
    ck(heldGive(K, 4, HELD_NONE) && heldOf(K, 4) == HELD_NONE && heldOwned(SCARF) == 1 && !heldHolders(),
       "take: back in the bag, and no entry left behind");
    ck(!heldGive(0, 4, LEFT), "an egg (key 0) holds nothing");
    ck(heldKinds() == 2 && heldKindAt(0) == LEFT && heldKindAt(1) == SCARF && !heldKindAt(2), "the bag lists its kinds in order");

    // it survives the store
    heldGive(K, 4, LEFT);
    heldBegin();
    ck(heldOf(K, 6) == LEFT && heldOwned(LEFT) == 1 && heldOwned(SCARF) == 1, "the record reloads from the store");

    // a record round-trips, and a stranger's bytes load safely
    static uint8_t buf[HELD_BLOB_CAP];
    const uint16_t n = heldEncode(buf, sizeof(buf), 7);
    ck(n && heldDecode(buf, n) && heldOf(K, 4) == LEFT, "encode then decode is the same record");
    buf[CKPT_HDR + 4 + HELD_COUNT + 6] = 200;   // the entry's item: an id no build has
    ck(heldDecode(buf, n) && heldOf(K, 4) == HELD_NONE && heldOwned(LEFT) == 1,
       "an unknown stored item loads as nothing held, and the bag still loads");
    // a later build's: a longer table and a wider entry
    static uint8_t lat[HELD_BLOB_CAP];
    memset(lat, 0, sizeof(lat));
    uint8_t *b = lat + CKPT_HDR;
    b[0] = 40; b[1] = 12; ckptWr16(b + 2, 1);
    lat[CKPT_HDR + 4 + LEFT] = 3;
    lat[CKPT_HDR + 4 + 39] = 9;   // an item this build does not have
    uint8_t *e = lat + CKPT_HDR + 4 + 40;
    ckptWr32(e, K); ckptWr16(e + 4, 4); e[6] = SCARF;
    const uint16_t ln = ckptSeal(lat, CKPT_HDR + 4 + 40 + 12, HELD_MAGIC, 2, 1);
    ck(heldDecode(lat, ln) && heldOwned(LEFT) == 3 && heldOf(K, 4) == SCARF,
       "a later build's longer record reads as far as this one knows");
    ck(!heldDecode(lat, 10), "a short record refuses rather than reading past its end");
    heldBegin();   // back to the stored one
    ck(heldSet(K, 4, SCARF) && heldOf(K, 4) == SCARF && heldOwned(SCARF) == 1, "a trade's set leaves the bag alone");
    heldSet(K, 4, HELD_NONE);
    ck(!heldHolders(), "and a set to nothing removes the entry");
  }

  // ---- EXPORT and IMPORT carry it -------------------------------------------------
  {
    const uint32_t K = forkKeyOf(1, 2, 3, 4, true);
    Pet owner;          // EXPORT needs the game's own stores open, as at boot
    owner.begin();
    party.begin();
    heldAdd(heldNamed("FOCUS SASH"));
    heldGive(K, 25, heldNamed("FOCUS SASH"));
    static uint8_t blob[SAVE_TRANSFER_MAX];
    const size_t n = saveExport(blob, sizeof(blob));
    ck(n > 0, "EXPORT writes a backup");
    heldClear();
    heldSave();
    heldSave();   // both slots now hold the empty record
    heldBegin();
    ck(heldOf(K, 25) == HELD_NONE, "the record is emptied");
    ck(saveImport(blob, n), "IMPORT takes it back");
    heldBegin();
    ck(heldOf(K, 26) == heldNamed("FOCUS SASH"), "and the held item came back with it");
  }

  // ---- the Mart --------------------------------------------------------------------
  {
    bool differ = true;
    uint32_t seen = 0;
    for (uint32_t d = 20000; d < 20000 + HELD_COUNT - 1; d++) {
      differ &= heldOfDay(d) != heldOfDay(d + 1);
      seen |= 1u << heldOfDay(d);
    }
    ck(differ, "the Mart's held item changes every day");
    ck(seen == (((1u << HELD_COUNT) - 1) & ~1u), "and every item comes round within 26 days");
    const uint8_t it = heldNamed("CHARCOAL");
    heldClear();
    heldSave();
    forkData.st.coins = 49;
    ck(heldBuy(it) == FORK_BUY_COINS && forkData.st.coins == 49 && !heldOwned(it), "too few coins: nothing changes");
    forkData.st.coins = 120;
    ck(heldBuy(it) == FORK_BUY_OK && forkData.st.coins == 70 && heldOwned(it) == 1, "a purchase: the coins go, the item comes");
    heldAdd(it, HELD_OWN_MAX - 1);
    ck(heldBuy(it) == FORK_BUY_FULL && forkData.st.coins == 70, "a full stack costs nothing");
  }

  // ---- a LAN squad carries its items ------------------------------------------------
  {
    Combatant c, back;
    mk(c, 6, 50);
    forkSquadHeld(c, heldNamed("CHARCOAL"));
    LinkMon m;
    linkMonFrom(m, c);
    linkMonTo(back, m);
    ck(m.held == heldNamed("CHARCOAL") && back.held == m.held && !back.heldSpent, "a squad member's item crosses the link");
    m.held = 250;
    linkMonTo(back, m);
    ck(!back.held, "an item off the wire that no build knows is none");
    ck(sizeof(LinkMon) == 34, "LinkMon keeps its size: the item is in what was padding");
  }

  // ---- the trainers' items -----------------------------------------------------------
  {
    ck(heldForTrainer(6, 2, 3, false) == heldNamed("ORAN BERRY") &&
       heldForTrainer(6, 2, 3, true) == heldNamed("SITRUS BERRY"), "the ace holds a berry: ORAN on easy, SITRUS on hard");
    ck(heldForTrainer(6, 0, 3, false) == HELD_NONE, "on easy the rest hold nothing");
    ck(heldForTrainer(6, 0, 3, true) == heldNamed("CHARCOAL") && heldForTrainer(9, 1, 3, true) == heldNamed("MYSTIC WATER"),
       "on hard the rest hold their first type's booster");
  }

  // ---- the hard ladder, with and without the trainers' items ---------------------------
  {
    const int off = ladderPct(false, false, 12), on = ladderPct(true, false, 12);
    const int mine = ladderPct(true, true, 12);
    printf("     hard Kanto ladder at the leader's level: %d%% without foe items, %d%% with, %d%% when yours hold LEFTOVERS\n",
           off, on, mine);
    ck(on <= off, "the trainers' items do not make the hard ladder easier");
    ck(mine >= on, "and your own items help you");
  }

  // ---- the switch -------------------------------------------------------------------
  {
    forkSetFeatures(false);
    Combatant c;
    mk(c, 6, 50);
    forkSquadHeld(c, 1);
    ck(!c.held, "with the switch off no squad member holds anything");
    ck(heldForTrainer(6, 2, 3, true) == HELD_NONE, "and no trainer");
    ck(heldOf(forkKeyOf(1, 2, 3, 4, true), 25) == HELD_NONE, "and no creature");
    forkSetFeatures(true);
  }

  printf("%s\n", bad ? "SOME CHECKS FAILED" : "all held-item checks passed");
  return bad ? 1 : 0;
}
