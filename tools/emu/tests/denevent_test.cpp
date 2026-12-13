// The Deep Den's events (fork_denevent.h, fork_denrun.h; android/ROGUELIKE_PLAN.md
// section 7, build-order phase 5): the story table and its strings in all
// seven languages, every outcome measured from a known state, the TEAM ONLY
// gate, the no-repeat roll, seeded coins across a killed app, a story's fight
// and its prize, and the record.
//
// Each section starts from one saved snapshot standing on an event node, not
// from wherever the section before it left the run.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_denrun.h"
#include "fork_denloot.h"
#include "fork_denevent.h"
#include "fork_i18n.h"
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
extern Lang gLang;

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static const uint32_t DAY = 30700;

static uint8_t charm(const char *name) {
  for (uint8_t i = 1; i < DEN_CHARM_COUNT; i++)
    if (!strcmp(DEN_CHARMS[i].name, name)) return i;
  printf("      no charm %s\n", name);
  bad++;
  return 0;
}

// The story's row whose option has this outcome (and, for a TEAM ONLY one, the tag).
static int optionWith(uint8_t story, uint8_t outcome, int tag = -1, int param = -1) {
  const DenStory &s = DEN_STORIES[story];
  for (uint8_t i = 0; i < s.options; i++)
    if (s.opt[i].outcome == outcome && (tag < 0 || s.opt[i].tag == tag) && (param < 0 || s.opt[i].param == param))
      return i;
  printf("      story %u has no option with outcome %u\n", story, outcome);
  bad++;
  return 0;
}

static uint8_t storyWith(uint8_t outcome) {
  for (uint8_t s = 1; s < DEN_STORY_COUNT; s++)
    for (uint8_t i = 0; i < DEN_STORIES[s].options; i++)
      if (DEN_STORIES[s].opt[i].outcome == outcome) return s;
  printf("      no story with outcome %u\n", outcome);
  bad++;
  return 1;
}

// A drawable first form of `type` (as its first type), to stand in the team.
static int16_t speciesOf(uint8_t type) {
  for (int16_t d = 1; d <= DEX_COUNT; d++)
    if (DEX_TBL[d].type1 == type && DEX_TBL[d].evolvesTo && advDrawable(d) && advCanAttackAt(d, 12)) return d;
  return 0;
}

static void putMember(uint8_t slot, int16_t dex, uint8_t lvl = 14) {
  DenMember &t = gDen.team[slot];
  t.m = AdvMon();
  t.m.dex = dex;
  for (uint8_t &v : t.m.iv) v = 15;
  advBuild(t.c, t.m, lvl, false);
}

static void foeAtOneHp() {
  uint8_t tackle = 0;
  for (uint8_t i = 1; i < MOVE_COUNT; i++)
    if (!strcmp(MOVE_TBL[i].name, "TACKLE")) tackle = i;
  DenFight &f = gDen.fight;
  f.foe.mon.hp = 1;
  f.foe.shields = 0;
  f.foe.shieldsMax = 0;
  f.foe.mon.typed = true;
  f.foe.mon.type1 = T_NORMAL;
  f.foe.mon.type2 = T_NONE;
  for (RaidIntent &in : f.foe.intent) in = RaidIntent();
  f.foe.intent[0].kind = INTENT_MOVE;
  f.foe.intent[0].mv = tackle;
  f.foe.mon.moves[0] = tackle;
  for (DenMon &m : f.team)
    if (m.present()) {
      memset(m.mon.moves, 0, MOVE_SLOTS);
      m.mon.moves[0] = tackle;
      m.cool[0] = 0;
      m.streak = 0;
      m.lastMv = 0;
    }
}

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

// Walks (lowest open node, an EVENT whenever one is open) until on an event.
static bool walkToEvent(int limit = 400) {
  DenRun &r = gDen;
  while (r.phase != DR_EVENT && r.phase != DR_OVER && limit-- > 0) {
    switch (r.phase) {
      case DR_PARTNER: denPickPartner(0); break;
      case DR_MAP: {
        const uint8_t ch = denChoices(r);
        const uint8_t next = r.floor == DEN_AT_ENTRANCE ? 0 : (uint8_t)(r.floor + 1);
        int pick = -1;
        for (uint8_t c = 0; c < DEN_COLS; c++)
          if ((ch >> c) & 1) {
            if (pick < 0) pick = c;
            if (next < DEN_FLOORS && r.map[next][c].kind == DN_EVENT) { pick = c; break; }
          }
        denGo((uint8_t)pick);
        break;
      }
      case DR_FIGHT: winNow(); break;
      case DR_SPOILS: denSkip(); break;
      case DR_CAMP: denCamp(DEN_CAMP_REST); break;
      case DR_MART: denLeave(); break;
      default: return false;
    }
  }
  return r.phase == DR_EVENT;
}

// Standing on an event, with the story and the team set for one check.
static DenRun gAt;
static void at(uint8_t story, uint8_t prize, uint8_t gift = 0) {
  gDen = gAt;
  gDen.story = story;
  gDen.prize = prize;
  gDen.gift = gift;
}

static uint32_t hpSum(const DenRun &r) {
  uint32_t s = 0;
  for (const DenMember &t : r.team)
    if (t.present()) s += t.c.hp;
  return s;
}

// '%' specifiers in a format: how many, and whether every one is "%s".
static void specs(const char *s, int &n, bool &onlyS) {
  n = 0;
  onlyS = true;
  for (const char *p = s; *p; p++)
    if (*p == '%') {
      n++;
      onlyS &= p[1] == 's';
      if (p[1]) p++;
    }
}

static bool givesCharm(uint8_t outcome) {
  return outcome == EO_FIGHT || outcome == EO_SNATCH || outcome == EO_LIFT || outcome == EO_WISH || outcome == EO_GIFT;
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  denRunBegin();
  // Every story open: an explorer rank holds one back (fork_denmeta.h), and
  // denheat_test checks that gate.
  gDenMeta.xp = DEN_RANK_TBL[DEN_RANK_ALL].xp;

  // --- the table ---------------------------------------------------------------
  {
    bool shape = true, lastOpen = true, team = true, tagged = true;
    for (uint8_t s = 1; s < DEN_STORY_COUNT; s++) {
      const DenStory &st = DEN_STORIES[s];
      shape &= st.options >= 2 && st.options <= DEN_OPTIONS && st.title < FS_COUNT && st.body < FS_COUNT;
      const DenOption &last = st.opt[st.options - 1];
      lastOpen &= last.tag == DT_SAFE && (last.outcome == EO_LEAVE || last.outcome == EO_SOAK);
      bool hasTeam = false;
      for (uint8_t i = 0; i < st.options; i++) {
        const DenOption &o = st.opt[i];
        tagged &= o.tag < DT_TAGS && o.outcome < EO_OUTCOMES;
        if (o.tag == DT_TEAM) { hasTeam = true; team &= o.needType < TYPE_COUNT; }
        else team &= o.needType == 0;
      }
      team &= hasTeam;
    }
    ck(DEN_STORY_COUNT - 1 >= 4, "at least four stories at launch");
    ck(shape, "every story has a title, a body and 2-4 options");
    ck(lastOpen, "every story ends in a SAFE option that is always open (leave, or soak)");
    ck(tagged, "every option has a known tag and outcome");
    ck(team, "every story has a TEAM ONLY option, each needing a type (and only those do)");

    // the strings, in every language: present, ASCII, and the format rules
    const char *LANGS[] = { "ES", "EN", "FR", "DE", "IT", "PT", "NL" };
    bool present = true, ascii = true, fmt = true, tags = true;
    const Lang was = gLang;
    for (uint8_t l = 0; l < LANG_COUNT; l++) {
      gLang = (Lang)l;
      for (uint8_t t = 0; t < DT_TAGS; t++) {
        const char *w = denTagWord(t);
        tags &= w && *w && strlen(w) <= 11 && !strchr(w, '%');
      }
      for (uint8_t s = 1; s < DEN_STORY_COUNT; s++) {
        const DenStory &st = DEN_STORIES[s];
        const FStrId plain[2] = { st.title, st.body };
        for (FStrId id : plain) {
          const char *v = FT(id);
          present &= v && *v;
          int n;
          bool onlyS;
          specs(v, n, onlyS);
          if (n) { fmt = false; printf("      %s story %u: a '%%' in plain text\n", LANGS[l], s); }
        }
        for (uint8_t i = 0; i < st.options; i++) {
          const DenOption &o = st.opt[i];
          const char *lab = FT(o.label), *desc = FT(o.desc);
          present &= *lab && *desc;
          int n;
          bool onlyS;
          specs(lab, n, onlyS);
          const bool labOk = onlyS && (o.tag == DT_TEAM ? n == 1 : n == 0);
          specs(desc, n, onlyS);
          const bool descOk = onlyS && n <= 1 && (!givesCharm(o.outcome) || n == 1);
          if (!labOk || !descOk) {
            fmt = false;
            printf("      %s story %u option %u: \"%s\" / \"%s\"\n", LANGS[l], s, i + 1, lab, desc);
          }
        }
      }
      for (int id = FS_DT_FIGHT; id < FS_COUNT; id++)
        for (const char *p = FT((FStrId)id); *p; p++) ascii &= (unsigned char)*p < 0x80;
    }
    gLang = was;
    ck(present, "every story string exists in all seven languages");
    ck(ascii, "...in ASCII (the bitmap font has no accents)");
    ck(fmt, "a TEAM ONLY label names its member with one %s, a prize's description the charm with one, and nothing else has a %");
    ck(tags, "the four tags fit their pill (11 letters) in every language");
  }

  // --- standing on an event ----------------------------------------------------
  uint32_t seed = 0;
  for (uint32_t s = 900; s < 1000 && !seed; s++) {
    denStart(DAY, s);
    if (walkToEvent() && gDen.layer == 0) seed = s;
    else { denForfeit(); denFinish(); }
  }
  ck(seed != 0, "a run reaches an event node");
  DenRun &r = gDen;
  ck(r.phase == DR_EVENT && r.story > 0 && r.story < DEN_STORY_COUNT && ((r.seen >> r.story) & 1),
     "arriving rolls a story and marks it met");
  ck(r.prize && r.gift && r.prize != r.gift, "...with a prize and a different gift ready");
  {
    // a killed app comes back to the same story
    const DenRun before = gDen;
    denRunBegin();
    ck(gDen.phase == DR_EVENT && gDen.story == before.story && gDen.prize == before.prize &&
       gDen.gift == before.gift && gDen.seen == before.seen, "a killed app comes back to the same story and prize");
  }
  // a fixed team for the checks: the partner and one plain NORMAL creature
  putMember(1, speciesOf(T_NORMAL));
  for (uint8_t i = 2; i < DEN_TEAM; i++) gDen.team[i] = DenMember();
  memset(gDen.charms, 0, sizeof(gDen.charms));
  gDen.hearts = DEN_HEARTS;
  gDen.dust = 100;
  for (uint8_t i = 0; i < 2; i++) {
    const uint8_t t1 = DEX_TBL[gDen.team[i].m.dex].type1, t2 = DEX_TBL[gDen.team[i].m.dex].type2;
    if (t1 == T_DARK || t2 == T_DARK || t1 == T_PSYCHIC || t2 == T_PSYCHIC || t1 == T_GRASS || t2 == T_GRASS ||
        t1 == T_FAIRY || t2 == T_FAIRY)
      putMember(i, speciesOf(T_NORMAL));   // nobody opens a TEAM ONLY option yet
  }
  gAt = gDen;

  const uint8_t LEFTOVERS = charm("LEFTOVERS"), SHELL = charm("SHELL BELL"), QUICK = charm("QUICK CLAW");
  const uint8_t SLEEPER = storyWith(EO_SNATCH), COIN = storyWith(EO_BET), SPRING = storyWith(EO_BATHE),
                STAR = storyWith(EO_WISH);

  // --- TEAM ONLY ----------------------------------------------------------------
  {
    const int lift = optionWith(SLEEPER, EO_LIFT, DT_TEAM);
    at(SLEEPER, LEFTOVERS);
    ck(!denOptionOpen(r, lift) && denOptionWho(r, lift) == DEN_KEEP_NONE && !denChoose(lift),
       "a TEAM ONLY option is closed without a member of its type");
    char lab[64];
    denOptionText(r, lift, lab, sizeof(lab), nullptr, 0);
    ck(strstr(lab, "DARK") != nullptr, "...whose label names the type it needs");
    putMember(1, speciesOf(T_DARK));
    denOptionText(r, lift, lab, sizeof(lab), nullptr, 0);
    ck(denOptionOpen(r, lift) && denOptionWho(r, lift) == 1 && strstr(lab, DEX_TBL[r.team[1].m.dex].name),
       "...and open with one, naming it");
    r.team[1].c.hp = 0;
    ck(!denOptionOpen(r, lift), "...but not while that member is down");
    r.team[1].c.hp = r.team[1].c.maxHp;
    ck(denChoose(lift) && r.charms[0] == LEFTOVERS && r.phase == DR_MAP && r.story == 0 && r.prize == 0,
       "LIFT: the prize, no fight, and the story is over");
  }

  // --- the sleeper's fight: its creature, an alpha above the floor, the prize --
  {
    const int fight = optionWith(SLEEPER, EO_FIGHT);
    at(SLEEPER, LEFTOVERS);
    const uint8_t floorLvl = denFoeLevel(r.layer, r.floor);
    ck(denChoose(fight) && r.phase == DR_FIGHT && r.foe.dex == DEN_STORIES[SLEEPER].dex && r.fight.foe.alpha &&
       r.foeLevel == floorLvl + DEN_ALPHA_LEVELS && r.story == SLEEPER,
       "FIGHT: the story's own creature, as an alpha above the floor, the story kept for its prize");
    denRunBegin();
    ck(gDen.phase == DR_FIGHT && gDen.story == SLEEPER && gDen.prize == LEFTOVERS, "...through a killed app");
    winNow();
    ck(r.phase == DR_SPOILS && r.charms[0] == LEFTOVERS && r.story == 0, "winning it gives the prize, then the draft");
    ck(r.card[0].kind == DC_RECRUIT && r.card[0].id == DEN_STORIES[SLEEPER].dex,
       "...whose recruit is the creature you beat");

    // losing it: no prize, the story over, the run moves on
    at(SLEEPER, LEFTOVERS);
    denChoose(fight);
    for (uint8_t i = 0; i < DEN_TEAM; i++)
      if (r.fight.team[i].present()) r.fight.team[i].mon.hp = 1;
    r.fight.foe.mon.hp = r.fight.foe.mon.maxHp;
    DenTurn t;
    for (int k = 0; k < 60 && r.phase == DR_FIGHT; k++) {
      if (r.fight.state == DEN_REPLACE) {
        for (uint8_t i = 0; i < DEN_TEAM; i++)
          if (denCanSwap(r.fight, i)) { denRunAct(DEN_ACT_SWAP, i, t); break; }
      } else {
        r.fight.team[r.fight.active].mon.hp = 1;
        denRunAct(DEN_ACT_GUARD, 0, t) || denRunAct(DEN_ACT_MOVE, 0, t);
      }
    }
    ck(r.phase == DR_MAP && denCharmCount(r) == 0 && r.story == 0, "losing it: no prize, and the story is over");
  }

  // --- the snatch: luck, or hurt and the fight ---------------------------------
  {
    uint32_t lucky = 0, caught = 0, tries = 0;
    bool luckOk = true, caughtOk = true, neverKo = true;
    const int snatch = optionWith(SLEEPER, EO_SNATCH);
    for (uint8_t f = 0; f < DEN_FLOORS - 1; f++)
      for (uint8_t c = 0; c < DEN_COLS; c++) {
        at(SLEEPER, LEFTOVERS);
        r.floor = f;
        r.col = c;   // another place: other dice
        r.team[1].c.hp = 1;   // a creature at 1 HP is never knocked out by an event
        const uint32_t hp0 = hpSum(r);
        DenOutcome o;
        if (!denChoose(snatch, 0, &o)) continue;
        tries++;
        if (o.lucky) {
          lucky++;
          luckOk &= r.phase == DR_MAP && r.charms[0] == LEFTOVERS && hpSum(r) == hp0 && !o.fight;
        } else {
          caught++;
          const uint16_t cut = (uint16_t)(gAt.team[0].c.maxHp * DEN_SNATCH_HURT / 100);
          caughtOk &= o.fight && r.phase == DR_FIGHT && denCharmCount(r) == 0 &&
                      r.team[0].c.hp == gAt.team[0].c.hp - cut && o.hurt == 3;
          neverKo &= r.team[1].c.hp == 1;
        }
      }
    printf("      snatch: %u lucky, %u caught of %u\n", lucky, caught, tries);
    ck(lucky > tries / 4 && caught > tries / 4, "a snatch comes off about half the time");
    ck(luckOk, "...lucky: the prize, unhurt, no fight");
    ck(caughtOk, "...caught: everyone standing loses a quarter, then the fight, no prize yet");
    ck(neverKo, "...and an event never knocks anyone out (1 HP stays 1)");
  }

  // --- the coin ------------------------------------------------------------------
  {
    const int half = optionWith(COIN, EO_BET, -1, 50), all = optionWith(COIN, EO_BET, -1, 100);
    const int sure = optionWith(COIN, EO_BET_SURE), walk = DEN_STORIES[COIN].options - 1;
    uint32_t won = 0, lost = 0;
    bool exact = true;
    for (uint8_t f = 0; f < DEN_FLOORS - 1; f++)
      for (uint8_t c = 0; c < DEN_COLS; c++) {
        at(COIN, 0);
        r.floor = f;
        r.col = c;
        r.dust = 101;
        DenOutcome o;
        denChoose(half, 0, &o);
        if (o.lucky) { won++; exact &= r.dust == 151 && o.dust == 50; }
        else { lost++; exact &= r.dust == 51 && o.dust == -50; }
        exact &= r.phase == DR_MAP;
      }
    printf("      half bets: %u won, %u lost\n", won, lost);
    ck(won > 5 && lost > 5, "a bet is a real coin");
    ck(exact, "...half of 101 dust is 50, doubled or gone");
    at(COIN, 0);
    r.dust = 80;
    ck(!denOptionOpen(r, sure), "reading the coin needs a PSYCHIC");
    putMember(1, speciesOf(T_PSYCHIC));
    DenOutcome o;
    ck(denChoose(sure, 0, &o) && r.dust == 120 && o.lucky, "...and with one, half the dust is won for sure");
    at(COIN, 0);
    r.dust = 1;
    ck(!denOptionOpen(r, half) && denOptionOpen(r, all) && denOptionOpen(r, walk), "1 dust: no half to bet, but all of it");
    r.dust = 0;
    ck(!denOptionOpen(r, half) && !denOptionOpen(r, all) && denOptionOpen(r, walk) && denChoose(walk) &&
       r.phase == DR_MAP && r.dust == 0, "no dust: no bets, and walking away is free");
  }

  // --- the spring -----------------------------------------------------------------
  {
    const int bathe = optionWith(SPRING, EO_BATHE, -1, 0), net = optionWith(SPRING, EO_BATHE, DT_TEAM);
    const int soak = optionWith(SPRING, EO_SOAK);
    at(SPRING, 0);
    r.charms[0] = SHELL; r.charms[1] = LEFTOVERS; r.charms[2] = QUICK;
    r.team[0].c.hp = 1;
    r.team[1].c.hp = 0;
    ck(!denOptionOpen(r, bathe, 3) && denOptionOpen(r, bathe, 1), "a bath must name a charm the team holds");
    DenOutcome o;
    ck(denChoose(bathe, 1, &o) && o.lost == LEFTOVERS && r.charms[0] == SHELL && r.charms[1] == QUICK &&
       r.charms[2] == 0, "BATHE: the charm you pick washes away, the rest close ranks");
    ck(r.team[0].c.hp == r.team[0].c.maxHp && r.team[1].c.hp == r.team[1].c.maxHp, "...and everyone is whole, the fainted too");

    at(SPRING, 0);
    r.team[0].c.hp = 1;
    ck(denOptionOpen(r, bathe, 0) && denChoose(bathe, 7) && r.team[0].c.hp == r.team[0].c.maxHp,
       "with no charms the bath costs nothing");

    at(SPRING, 0);
    r.charms[0] = SHELL;
    ck(!denOptionOpen(r, net), "the net needs a GRASS type");
    putMember(1, speciesOf(T_GRASS));
    r.team[0].c.hp = 1;
    ck(denChoose(net) && r.charms[0] == SHELL && r.team[0].c.hp == r.team[0].c.maxHp, "...and with one nothing washes away");

    at(SPRING, 0);
    r.team[0].c.hp = 1;
    r.team[1].c.hp = 0;
    ck(denChoose(soak) && r.team[0].c.hp == 1 + r.team[0].c.maxHp * DEN_SOAK_PCT / 100 && r.team[1].c.hp == 0,
       "SOAK: the standing heal a quarter; the fainted stay down");
  }

  // --- the star -------------------------------------------------------------------
  {
    const int wish = optionWith(STAR, EO_WISH), gift = optionWith(STAR, EO_GIFT);
    at(STAR, LEFTOVERS, SHELL);
    r.hearts = 1;
    ck(!denOptionOpen(r, wish), "a wish never spends the last heart");
    r.hearts = 2;
    DenOutcome o;
    ck(denChoose(wish, 0, &o) && r.hearts == 1 && r.charms[0] == LEFTOVERS && o.got == LEFTOVERS,
       "WISH: a heart for the prize");
    at(STAR, LEFTOVERS, SHELL);
    for (uint8_t i = 0; i < DEN_CHARMS_MAX; i++) r.charms[i] = (uint8_t)(16 + i);   // a full bag
    ck(!denOptionOpen(r, wish), "...and none with no room in the bag");
    at(STAR, LEFTOVERS, SHELL);
    ck(!denOptionOpen(r, gift), "a lullaby needs a FAIRY");
    putMember(1, speciesOf(T_FAIRY));
    ck(denOptionCharm(r, gift) == SHELL && denChoose(gift) && r.charms[0] == SHELL && r.hearts == DEN_HEARTS,
       "...and with one, the gift charm, free");
  }

  // --- the dice: seeded by the place and the option, never by the order ----------
  {
    // The app killed after the coin was rolled but before its result was
    // saved comes back to the coin unflipped: flipping it again, with the
    // game's own random() scrambled, must land the same way.
    const int half = optionWith(COIN, EO_BET, -1, 50);
    static uint8_t pre[DEN_BLOB_CAP];
    bool same = true;
    uint32_t places = 0;
    for (uint8_t f = 0; f < DEN_FLOORS - 1; f++)
      for (uint8_t c = 0; c < gAt.width[f]; c++) {
        at(COIN, 0);
        r.floor = f;
        r.col = c;
        r.map[f][c].kind = DN_EVENT;
        r.dust = 60;
        const uint16_t n = denEncode(r, pre, sizeof(pre), 1);
        randomSeed(f * 7 + c);
        denChoose(half);
        const uint16_t a = r.dust;
        DenRun back;
        same &= denDecode(pre, n, back);
        gDen = back;
        randomSeed(9999 - f * 13 - c);
        for (int j = 0; j < c + f; j++) random(100);
        same &= denChoose(half) && gDen.dust == a;
        places++;
      }
    ck(places > 10 && same, "a killed app cannot re-flip the coin");
  }

  // --- the roll: no story twice until all are met --------------------------------
  {
    bool fresh = true, valid = true;
    uint32_t met = 0, runs = 0;
    for (uint32_t s = 1; s <= 60; s++) {
      denForfeit();
      denFinish();
      denStart(DAY + s, 2000 + s);
      uint32_t seen = 0;
      uint8_t count = 0;
      for (int k = 0; k < 40 && walkToEvent(); k++) {
        const uint8_t st = gDen.story;
        valid &= st > 0 && st < DEN_STORY_COUNT;
        if (count < DEN_STORY_COUNT - 1) fresh &= !((seen >> st) & 1);
        seen |= 1u << st;
        count++;
        met++;
        denChoose((uint8_t)(DEN_STORIES[st].options - 1));
      }
      runs++;
    }
    printf("      %u events met over %u runs\n", met, runs);
    ck(met > runs, "runs meet events");
    ck(valid && fresh, "no story comes twice in a run before every story has come once");
  }

  // --- the record ------------------------------------------------------------------
  {
    denForfeit();
    denFinish();
    gDen = gAt;
    static uint8_t buf[DEN_BLOB_CAP];
    uint16_t n = denEncode(gDen, buf, sizeof(buf), 1);
    DenRun out;
    ck(n && denDecode(buf, n, out) && out.story == gAt.story && out.prize == gAt.prize && out.gift == gAt.gift &&
       out.seen == gAt.seen, "an event's story, prize, gift and the stories met survive the record");
    // the block's offsets: story prize gift pad | seen, before phase 6's and 7's blocks
    uint8_t *e = buf + n - CKPT_CRC - (DEN_BOSS_B + DEN_META_B + DEN_LEARN_B) - 8;
    const uint8_t story = e[0];
    e[0] = DEN_STORY_COUNT;
    ckptSeal(buf, n - CKPT_CRC, DEN_MAGIC, DEN_VERSION, 1);
    ck(!denDecode(buf, n, out), "a story past the table is refused");
    e[0] = 0;
    ckptSeal(buf, n - CKPT_CRC, DEN_MAGIC, DEN_VERSION, 1);
    ck(!denDecode(buf, n, out), "an EVENT with no story is refused");
    e[0] = story;
    e[1] = DEN_CHARM_COUNT;
    ckptSeal(buf, n - CKPT_CRC, DEN_MAGIC, DEN_VERSION, 1);
    ck(!denDecode(buf, n, out), "a prize past the charm table is refused");
    e[1] = gAt.prize;
    ckptSeal(buf, n - CKPT_CRC, DEN_MAGIC, DEN_VERSION, 1);
    ck(denDecode(buf, n, out), "(and the record put back decodes again)");
    gDen.map[gDen.floor][gDen.col].kind = DN_FIGHT;
    n = denEncode(gDen, buf, sizeof(buf), 1);
    ck(!denDecode(buf, n, out), "an EVENT standing on a node that is no event is refused");
    // a phase-4 record (no event block) still reads, with no story met
    gDen = gAt;
    gDen.phase = DR_MAP;
    gDen.story = gDen.prize = gDen.gift = 0;
    n = denEncode(gDen, buf, sizeof(buf), 1);
    ckptSeal(buf, n - CKPT_CRC - 8 - (DEN_BOSS_B + DEN_META_B + DEN_LEARN_B), DEN_MAGIC, 2, 1);
    ck(denDecode(buf, n - 8 - (DEN_BOSS_B + DEN_META_B + DEN_LEARN_B), out) && out.seen == 0 && out.story == 0 && out.phase == DR_MAP,
       "a record from before events reads, with no story met");
  }

  printf("%s\n", bad ? "denevent_test: FAILED" : "denevent_test: all passed");
  return bad ? 1 : 0;
}
