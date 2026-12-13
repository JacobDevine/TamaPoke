// The Town's friends (fork_friends.h; android/TOWN_PLAN.md, phase 8): a card
// met is kept once per trainer and refreshed on meeting again, never your own;
// a full list drops the friend done least with; a snapshot with a bad species
// or name is cleaned; the visitor is a pure function of the list and the day,
// never one that cannot be drawn here; play raises the friendship once a day;
// the card carries its trainer's pet; and the record survives a reload.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_card.h"
#include "fork_friends.h"
#include "ckpt.h"
#include "pet.h"
#include "dex.h"
#include "noart.h"
#include <cstdio>
#include <cstring>

#ifndef TAMA_NATIVE_TEST
uint32_t g_seed = 7;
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

static const uint32_t ME = 0xABCDu;
static const uint32_t DAY = 20000;

static TrainerCard card(uint32_t tid, const char *name, int16_t lead) {
  TrainerCard c;
  cardDefaultLook(c, (uint8_t)(tid % TRAINER_BODIES));
  c.tid = tid;
  snprintf(c.name, sizeof(c.name), "%s", name);
  c.lead = lead;
  return c;
}

// The first species from region r with art, for a visitor that can come.
static int16_t drawable(uint8_t r) {
  for (int16_t d = 1; d <= DEX_COUNT; d++)
    if (regionOfDex(d) == r && speciesHasArt(d)) return d;
  return 0;
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  friendsBegin();
  const int16_t KANTO = drawable(0);
  ck(KANTO > 0, "Kanto has a species with art");

  // --- meeting -------------------------------------------------------------------------
  {
    ck(friendMeet(card(ME, "ME", 25), ME, DAY) < 0 && friendsCount() == 0, "your own card is never a friend");
    ck(friendMeet(TrainerCard(), ME, DAY) < 0 && friendsCount() == 0, "a card with no trainer id is not a friend");
    const int16_t a = friendMeet(card(100, "ANA", 25), ME, DAY);
    ck(a == 0 && friendsCount() == 1, "a new trainer is added");
    ck(friendMeet(card(100, "ANA", 25), ME, DAY) == a && friendsCount() == 1, "meeting again does not add twice");
    ck(friendAt(a)->meets == 1, "meeting twice the same day counts one meeting");
    friendMeet(card(100, "ANA", 26), ME, DAY + 3);
    ck(friendAt(a)->card.lead == 26, "meeting again refreshes the snapshot: the pet evolved");
    ck(friendAt(a)->meets == 2 && friendAt(a)->seenDay == DAY + 3 && friendAt(a)->metDay == DAY,
       "a later meeting counts, and the first meeting is kept");
  }

  // --- a snapshot is cleaned ---------------------------------------------------------------
  {
    TrainerCard c = card(200, "BAD", 0);
    c.lead = DEX_COUNT + 50;
    c.leadShiny = true;
    memcpy(c.name, "\x01\xC3\xA9X\x7F", 6);
    for (char &ch : c.motto) ch = 'Z';   // no terminator
    c.body = 200;
    const int16_t i = friendMeet(c, ME, DAY);
    const Friend *f = friendAt((uint8_t)i);
    ck(f && f->card.lead == 0 && !f->card.leadShiny, "a bad species is clamped to none, and loses its shine");
    bool ascii = true;
    for (const char *s : { f->card.name, f->card.motto })
      for (size_t k = 0; s[k]; k++) ascii = ascii && s[k] >= 32 && s[k] < 127;
    ck(ascii && strlen(f->card.motto) < CARD_MOTTO_LEN, "a bad name and motto are cleaned to terminated ASCII");
    ck(f->card.body < TRAINER_BODIES, "a bad body is clamped");
    ck(friendPet(*f) == 0, "a friend with no pet and no favourite has none");
  }

  // --- the card carries its trainer's pet ----------------------------------------------------
  {
    TrainerCard c = card(300, "CARL", 384);
    c.leadShiny = true;
    uint8_t w[CARD_WIRE_LEN];
    cardEncode(c, w);
    TrainerCard back;
    ck(cardDecode(w, CARD_WIRE_LEN, back) && back.lead == 384 && back.leadShiny, "the pet rides the card's wire");
    TrainerCard old;
    ck(cardDecode(w, CARD_WIRE_LEN - 2, old) && old.lead == 0, "a card without those bytes reads as no pet");
    c.lead = 0;
    c.fav[0] = 7;
    c.favShiny = 1;
    bool sh = false;
    Friend f;
    f.card = c;
    ck(friendPet(f, &sh) == 7 && sh, "with no pet, the first favourite visits");

    nvs().clear();
    Pet p;
    p.begin();
    p.dbgHatchAs(133, true);
    TrainerCard mine = forkCardMine(p);
    ck(mine.lead == 133 && mine.leadShiny, "your own card names your live pet");
    forkCardSave();
    forkCardBegin(0);
    ck(forkCardEdit().lead == 0, "but the stored choices never do: it is derived");
    friendsClear();
  }

  // --- a full list --------------------------------------------------------------------------
  {
    friendsClear();
    for (uint32_t i = 0; i < FRIENDS_MAX; i++) friendMeet(card(1000 + i, "F", KANTO), ME, DAY + i);
    ck(friendsCount() == FRIENDS_MAX, "the list fills to its cap");
    // everybody but two has been played with; the older of those two goes first
    for (uint32_t i = 0; i < FRIENDS_MAX; i++)
      if (i != 5 && i != 9) friendPlay((uint8_t)friendFind(1000 + i), DAY + 100);
    friendMeet(card(2000, "NEW", KANTO), ME, DAY + 200);
    ck(friendsCount() == FRIENDS_MAX, "a newcomer does not grow a full list");
    ck(friendFind(2000) >= 0 && friendFind(1005) < 0 && friendFind(1009) >= 0,
       "it replaces the never-played-with friend met longest ago");
    ck(friendFind(1000) >= 0, "a friend with hearts stays though met earlier than the one dropped");
    friendMeet(card(2001, "NEW2", KANTO), ME, DAY + 201);
    ck(friendFind(1009) < 0, "then the other never-played-with friend");
    friendMeet(card(2002, "NEW3", KANTO), ME, DAY + 202);
    // now only friends with hearts remain besides the two newcomers -- who have none
    ck(friendFind(2000) < 0 && friendFind(2001) >= 0, "a newcomer nobody played with goes before any friend with hearts");
    friendsClear();
  }

  // --- a full list in a raid: two newcomers, met every frame ------------------------------
  {
    friendsClear();
    for (uint32_t i = 0; i < FRIENDS_MAX; i++) {
      friendMeet(card(1000 + i, "F", KANTO), ME, DAY + i);
      friendPlay((uint8_t)friendFind(1000 + i), DAY + i);
    }
    const uint32_t today = DAY + 300;
    // the first frame takes them both in, over the two oldest friends
    friendMeet(card(3000, "RAIDA", KANTO), ME, today);
    friendMeet(card(3001, "RAIDB", KANTO), ME, today);
    ck(friendFind(3000) >= 0 && friendFind(3001) >= 0, "both raid players join a full list");
    ck(friendFind(1000) < 0 && friendFind(1001) < 0 && friendFind(1002) >= 0,
       "each over a friend not seen today, the oldest first");
    const NvsStore before = nvs();
    for (int frame = 0; frame < 20; frame++) {
      friendMeet(card(3000, "RAIDA", KANTO), ME, today);
      friendMeet(card(3001, "RAIDB", KANTO), ME, today);
    }
    ck(nvs() == before && friendFind(3000) >= 0 && friendFind(3001) >= 0,
       "later frames neither change the list nor write it");
    // with all of the list seen today, a newcomer is turned away
    for (uint32_t i = 0; i < FRIENDS_MAX; i++) {
      const Friend *f = friendAt((uint8_t)i);
      friendMeet(f->card, ME, today);
    }
    ck(friendMeet(card(3002, "LATE", KANTO), ME, today) < 0 && friendFind(3002) < 0 &&
       friendsCount() == FRIENDS_MAX, "a list of today's company turns a newcomer away");
    ck(friendMeet(card(3002, "LATE", KANTO), ME, today + 1) >= 0, "and takes them the next day");
    friendsClear();
  }

  // --- hearts and play --------------------------------------------------------------------
  {
    ck(friendHearts(0) == 0 && friendHearts(1) == 1 && friendHearts(2) == 1 && friendHearts(3) == 2 &&
       friendHearts(7) == 3 && friendHearts(14) == 4 && friendHearts(30) == 5 && friendHearts(999) == 5,
       "hearts at 1, 3, 7, 14 and 30 days of play");
    const int16_t i = friendMeet(card(400, "DEE", KANTO), ME, DAY);
    ck(friendPlay((uint8_t)i, DAY) && friendAt(i)->points == 1, "playing raises the friendship");
    ck(!friendPlay((uint8_t)i, DAY) && friendAt(i)->points == 1, "only once a day");
    ck(friendPlayedOn((uint8_t)i, DAY), "and the day is remembered");
    ck(friendPlay((uint8_t)i, DAY + 1) && friendAt(i)->points == 2, "the next day it rises again");
    ck(!friendPlay(FRIENDS_MAX, DAY + 2) && !friendPlay((uint8_t)i, 0), "no such friend, or no clock: nothing");
    // phase 9: playing LIVE (a visit) counts FRIEND_LIVE_POINTS for the day
    ck(friendPlayLive((uint8_t)i, DAY + 5) == FRIEND_LIVE_POINTS && friendAt(i)->points == 2 + FRIEND_LIVE_POINTS,
       "playing live raises it faster than a snapshot");
    ck(!friendPlayLive((uint8_t)i, DAY + 5) && !friendPlay((uint8_t)i, DAY + 5) && friendAt(i)->points == 2 + FRIEND_LIVE_POINTS,
       "...once a day, and the snapshot's point is spent with it");
    const uint16_t pl = friendAt(i)->points;
    ck(friendPlay((uint8_t)i, DAY + 6) && friendPlayLive((uint8_t)i, DAY + 6) == FRIEND_LIVE_POINTS - 1 &&
       friendAt(i)->points == pl + FRIEND_LIVE_POINTS, "a snapshot first, then live: the day still totals the live amount");
    ck(!friendPlayLive(FRIENDS_MAX, DAY + 7) && !friendPlayLive((uint8_t)i, 0), "no such friend, or no clock: nothing live either");
    friendsClear();
  }

  // --- who visits -----------------------------------------------------------------------
  {
    for (uint32_t i = 0; i < 6; i++) friendMeet(card(500 + i * 977, "V", KANTO), ME, DAY);
    uint32_t visits = 0, same = 0;
    bool stable = true;
    for (uint32_t d = DAY; d < DAY + 400; d++) {
      const int16_t v = friendVisitor(d);
      stable = stable && friendVisitor(d) == v;
      if (v >= 0) visits++;
      if (v >= 0 && friendVisitor(d + 1) >= 0 && friendAt(v)->card.tid == friendAt(friendVisitor(d + 1))->card.tid) same++;
    }
    ck(stable, "the visitor is the same every time it is asked for a day");
    char msg[96];
    snprintf(msg, sizeof(msg), "about %u%% of days have a visitor (%u of 400)", FRIEND_VISIT_PCT, (unsigned)visits);
    ck(visits > 400 * (FRIEND_VISIT_PCT - 12) / 100 && visits < 400 * (FRIEND_VISIT_PCT + 12) / 100, msg);
    ck(same < visits / 2, "and it is not the same friend every day");

    // the order of the list does not matter: rebuild it backwards
    int16_t before[60];
    uint32_t tids[60];
    for (uint32_t d = 0; d < 60; d++) {
      before[d] = friendVisitor(DAY + d);
      tids[d] = before[d] >= 0 ? friendAt(before[d])->card.tid : 0;
    }
    Friend copy[6];
    for (uint8_t i = 0; i < 6; i++) copy[i] = *friendAt(i);
    friendsClear();
    for (int8_t i = 5; i >= 0; i--) friendMeet(copy[i].card, ME, DAY);
    bool sameWho = true;
    for (uint32_t d = 0; d < 60; d++) {
      const int16_t v = friendVisitor(DAY + d);
      sameWho = sameWho && (v >= 0 ? friendAt(v)->card.tid : 0) == tids[d];
    }
    ck(sameWho, "the visitor does not depend on the order of the list");

    // nobody who cannot be drawn here
    friendsClear();
    int16_t noArt = 0;
    for (int16_t d = 1; d <= DEX_COUNT && !noArt; d++) if (!speciesHasArt(d)) noArt = d;
    const int16_t johto = drawable(1);
    friendMeet(card(600, "NOART", noArt), ME, DAY);
    friendMeet(card(601, "JOHTO", johto), ME, DAY);
    gRegionArt = 1u << 0;   // only Kanto's pack on the card
    bool none = true;
    for (uint32_t d = DAY; d < DAY + 200; d++) none = none && friendVisitor(d) < 0;
    ck(noArt > 0 && none, "a pet with no art, or from a region whose pack is missing, never visits");
    gRegionArt = 0xFFFF;
    bool johtoCame = false, artless = false;
    for (uint32_t d = DAY; d < DAY + 200; d++) {
      const int16_t v = friendVisitor(d);
      johtoCame = johtoCame || (v >= 0 && friendAt(v)->card.tid == 601);
      artless = artless || (v >= 0 && friendAt(v)->card.tid == 600);
    }
    ck(!artless, "the art-less pet stays home");
    ck(johtoCame, "and with its pack in, the Johto pet does visit: the filter is not blanket");
    ck(friendVisitor(0) < 0, "no clock, no visitor");
    friendsClear();
  }

  // --- the order the list shows -----------------------------------------------------------
  {
    friendMeet(card(700, "OLD", KANTO), ME, DAY);
    friendMeet(card(701, "NEW", KANTO), ME, DAY + 5);
    friendMeet(card(702, "MID", KANTO), ME, DAY + 2);
    uint8_t o[FRIENDS_MAX];
    ck(friendsOrder(o) == 3 && friendAt(o[0])->card.tid == 701 && friendAt(o[1])->card.tid == 702 &&
       friendAt(o[2])->card.tid == 700, "the list shows the most recently met first");
    friendsClear();
  }

  // --- the record ------------------------------------------------------------------------
  {
    nvs().clear();
    friendsBegin();
    ck(friendsCount() == 0, "a fresh save has no friends");
    const int16_t a = friendMeet(card(800, "SAVED", 25), ME, DAY);
    friendPlay((uint8_t)a, DAY);
    friendPlay((uint8_t)a, DAY + 1);
    friendMeet(card(801, "TOO", 4), ME, DAY + 1);
    ck(nvs().count("frnA") || nvs().count("frnB"), "the list is written to its own keys");
    friendsClear();
    friendsBegin();
    const int16_t b = friendFind(800);
    ck(friendsCount() == 2 && b >= 0 && friendAt(b)->points == 2 && friendAt(b)->playDay == DAY + 1 &&
       !strcmp(friendAt(b)->card.name, "SAVED") && friendAt(b)->card.lead == 25 && friendFind(801) >= 0,
       "the list, the hearts and the pets survive a reload");

    // a later build's longer entries still read: the prefix rule
    uint8_t buf[FRIENDS_CAP];
    const uint16_t n = friendsEncode(buf, sizeof(buf), 9);
    {
      // ...and phase 8's SHORTER ones, written before liveDay joined the tail:
      // every friend list saved by that build must still load
      uint8_t v1[FRIENDS_CAP];
      const uint8_t cnt1 = buf[CKPT_HDR];
      const size_t now = CARD_WIRE_LEN + FRIEND_TAIL, was = CARD_WIRE_LEN + FRIEND_TAIL_V1;
      memcpy(v1, buf, CKPT_HDR + FRIENDS_HDR);
      v1[CKPT_HDR + 2] = FRIEND_TAIL_V1;
      for (uint8_t i = 0; i < cnt1; i++)
        memcpy(v1 + CKPT_HDR + FRIENDS_HDR + i * was, buf + CKPT_HDR + FRIENDS_HDR + i * now, was);
      const uint16_t m1 = ckptSeal(v1, CKPT_HDR + FRIENDS_HDR + cnt1 * was, FRIENDS_MAGIC, FRIENDS_VERSION, 9);
      ck(m1 && friendsDecode(v1, m1) && friendsCount() == 2 && friendAt(friendFind(800))->points == 2 &&
         friendAt(friendFind(800))->liveDay == 0, "a phase-8 list (no liveDay in its tail) still loads, as never played live");
    }
    uint8_t big[FRIENDS_CAP];
    const uint8_t cnt = buf[CKPT_HDR];
    const size_t old = CARD_WIRE_LEN + FRIEND_TAIL, wide = old + 10;
    memcpy(big, buf, CKPT_HDR + FRIENDS_HDR);
    big[CKPT_HDR + 2] = FRIEND_TAIL + 10;
    for (uint8_t i = 0; i < cnt; i++) {
      memcpy(big + CKPT_HDR + FRIENDS_HDR + i * wide, buf + CKPT_HDR + FRIENDS_HDR + i * old, old);
      memset(big + CKPT_HDR + FRIENDS_HDR + i * wide + old, 0x5A, 10);
    }
    const uint16_t m = ckptSeal(big, CKPT_HDR + FRIENDS_HDR + cnt * wide, FRIENDS_MAGIC, FRIENDS_VERSION, 9);
    ck(n && m && friendsDecode(big, m) && friendsCount() == 2 && friendAt(friendFind(800))->points == 2,
       "a later build's longer entries read by their prefix");
    big[CKPT_HDR] = 200;   // more entries than the bytes hold
    ck(!friendsDecode(big, m) && friendsCount() == 0, "a count past the record's end is refused, whole");

    // nothing without the fork
    forkSetFeatures(false);
    nvs().clear();
    friendsBegin();
    friendMeet(card(900, "BOARD", 25), ME, DAY);
    ck(!nvs().count("frnA") && !nvs().count("frnB"), "the board never writes the list");
    forkSetFeatures(true);
  }

  printf(bad ? "FAILED (%d)\n" : "PASSED (0 failed)\n", bad);
  return bad ? 1 : 0;
}
