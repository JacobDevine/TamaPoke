// ANDROID FORK: friends you have met (fork_friends.h; android/TOWN_PLAN.md, phase 8).
#include "fork_friends.h"
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>
#include "ckpt.h"
#include "dex.h"
#include "pet.h"
#include "fork.h"
#include "noart.h"

static_assert(CKPT_HDR + FRIENDS_HDR + FRIENDS_MAX * (CARD_WIRE_LEN + FRIEND_TAIL) + CKPT_CRC <= FRIENDS_CAP,
              "the friend list fits its buffer");
static_assert(FRIENDS_MAX <= 255, "the count is a byte");

static Friend gFriends[FRIENDS_MAX];
static uint8_t gFriendsN = 0;
static uint32_t gFriendsGen = 0;
static Preferences gFriendsPrefs;
static bool gFriendsOpen = false;

uint8_t friendHearts(uint16_t points) {
  static const uint16_t AT[FRIEND_HEARTS] = { 1, 3, 7, 14, 30 };
  uint8_t h = 0;
  while (h < FRIEND_HEARTS && points >= AT[h]) h++;
  return h;
}

uint8_t friendsCount() { return gFriendsN; }
const Friend *friendAt(uint8_t i) { return i < gFriendsN ? &gFriends[i] : nullptr; }

int16_t friendFind(uint32_t tid) {
  if (!tid) return -1;
  for (uint8_t i = 0; i < gFriendsN; i++)
    if (gFriends[i].card.tid == tid) return i;
  return -1;
}

uint8_t friendsOrder(uint8_t out[FRIENDS_MAX]) {
  for (uint8_t i = 0; i < gFriendsN; i++) out[i] = i;
  // insertion sort: a couple of dozen entries
  for (uint8_t i = 1; i < gFriendsN; i++) {
    const uint8_t v = out[i];
    uint8_t j = i;
    while (j > 0) {
      const Friend &a = gFriends[out[j - 1]], &b = gFriends[v];
      const bool before = b.seenDay > a.seenDay ||
                          (b.seenDay == a.seenDay && b.points > a.points);
      if (!before) break;
      out[j] = out[j - 1];
      j--;
    }
    out[j] = v;
  }
  return gFriendsN;
}

// Rule 3: the entry a newcomer replaces on a full list, or -1 when every
// entry was seen today. Those are the people in the room right now: letting
// two newcomers evict each other rewrote the list on every frame of a raid.
static int16_t friendVictim(uint32_t day) {
  int16_t best = -1;
  for (uint8_t i = 0; i < gFriendsN; i++) {
    const Friend &a = gFriends[i];
    if (a.seenDay == day) continue;
    if (best < 0) { best = i; continue; }
    const Friend &b = gFriends[best];
    const bool aNever = a.points == 0, bNever = b.points == 0;
    if (aNever != bNever) { if (aNever) best = i; continue; }
    const uint32_t ta = a.seenDay > a.playDay ? a.seenDay : a.playDay;
    const uint32_t tb = b.seenDay > b.playDay ? b.seenDay : b.playDay;
    if (ta < tb) best = i;
  }
  return best;
}

static bool cardSameBytes(const TrainerCard &a, const TrainerCard &b) {
  uint8_t x[CARD_WIRE_LEN], y[CARD_WIRE_LEN];
  cardEncode(a, x);
  cardEncode(b, y);
  return memcmp(x, y, CARD_WIRE_LEN) == 0;
}

int16_t friendMeet(const TrainerCard &in, uint32_t me, uint32_t day) {
  if (!in.valid() || in.tid == me) return -1;
  TrainerCard c = in;
  cardSanitize(c);
  int16_t i = friendFind(c.tid);
  bool changed = false;
  if (i < 0) {
    if (gFriendsN < FRIENDS_MAX) i = gFriendsN++;
    else if ((i = friendVictim(day)) < 0) return -1;   // all met today: no room
    gFriends[i] = Friend();
    gFriends[i].card = c;
    gFriends[i].metDay = gFriends[i].seenDay = day;
    gFriends[i].meets = 1;
    changed = true;
  } else {
    Friend &f = gFriends[i];
    if (!cardSameBytes(f.card, c)) { f.card = c; changed = true; }
    if (f.seenDay != day) {
      f.seenDay = day;
      if (f.meets < 0xFFFF) f.meets++;
      changed = true;
    }
  }
  if (changed) friendsSave();
  return i;
}

int16_t friendPet(const Friend &f, bool *shiny) {
  int16_t d = f.card.lead;
  bool s = f.card.leadShiny;
  if (d < 1 || d > DEX_COUNT) {
    d = f.card.fav[0];
    s = (f.card.favShiny & 1) != 0;
  }
  if (d < 1 || d > DEX_COUNT) { d = 0; s = false; }
  if (shiny) *shiny = s;
  return d;
}

bool friendPetCanVisit(int16_t d) {
  return d >= 1 && d <= DEX_COUNT && speciesHasArt(d) && regionAvailable(regionOfDex(d));
}

static uint32_t mix(uint32_t x) {
  x ^= x >> 16; x *= 0x7FEB352Du;
  x ^= x >> 15; x *= 0x846CA68Bu;
  x ^= x >> 16;
  return x;
}

int16_t friendVisitor(uint32_t day) {
  if (!day || mix(day * 0x9E3779B1u ^ 0x46524E44u) % 100 >= FRIEND_VISIT_PCT) return -1;
  int16_t best = -1;
  uint32_t bestH = 0;
  for (uint8_t i = 0; i < gFriendsN; i++) {
    if (!friendPetCanVisit(friendPet(gFriends[i]))) continue;
    const uint32_t h = mix(gFriends[i].card.tid ^ mix(day));
    if (best < 0 || h > bestH) { best = i; bestH = h; }
  }
  return best;
}

bool friendPlayedOn(uint8_t i, uint32_t day) { return i < gFriendsN && day && gFriends[i].playDay == day; }

uint8_t friendPlayLive(uint8_t i, uint32_t day) {
  if (i >= gFriendsN || !day || gFriends[i].liveDay == day) return 0;
  Friend &f = gFriends[i];
  const uint8_t add = f.playDay == day ? FRIEND_LIVE_POINTS - 1 : FRIEND_LIVE_POINTS;
  f.playDay = f.liveDay = day;
  const uint16_t was = f.points;
  f.points = f.points + add > FRIEND_POINTS_MAX ? FRIEND_POINTS_MAX : f.points + add;
  friendsSave();
  return (uint8_t)(f.points - was);
}

bool friendPlay(uint8_t i, uint32_t day) {
  if (i >= gFriendsN || !day || gFriends[i].playDay == day) return false;
  Friend &f = gFriends[i];
  f.playDay = day;
  if (f.points < FRIEND_POINTS_MAX) f.points++;
  friendsSave();
  return true;
}

// --- the record -------------------------------------------------------------------

void friendsClear() {
  for (auto &f : gFriends) f = Friend();
  gFriendsN = 0;
}

uint16_t friendsEncode(uint8_t *buf, size_t cap, uint32_t generation) {
  const size_t bodyEnd = CKPT_HDR + FRIENDS_HDR + (size_t)gFriendsN * (CARD_WIRE_LEN + FRIEND_TAIL);
  if (cap < bodyEnd + CKPT_CRC) return 0;
  memset(buf, 0, bodyEnd + CKPT_CRC);
  uint8_t *b = buf + CKPT_HDR;
  b[0] = gFriendsN;
  b[1] = CARD_WIRE_LEN;
  b[2] = FRIEND_TAIL;
  uint8_t *e = b + FRIENDS_HDR;
  for (uint8_t i = 0; i < gFriendsN; i++) {
    const Friend &f = gFriends[i];
    cardEncode(f.card, e);
    e += CARD_WIRE_LEN;
    ckptWr16(e, f.points);
    ckptWr16(e + 2, f.meets);
    ckptWr32(e + 4, f.metDay);
    ckptWr32(e + 8, f.seenDay);
    ckptWr32(e + 12, f.playDay);
    ckptWr32(e + 16, f.liveDay);
    e += FRIEND_TAIL;
  }
  return ckptSeal(buf, bodyEnd, FRIENDS_MAGIC, FRIENDS_VERSION, generation);
}

bool friendsDecode(const uint8_t *buf, uint16_t n) {
  friendsClear();
  if (!buf || n < CKPT_HDR + FRIENDS_HDR + CKPT_CRC) return false;
  const uint8_t *b = buf + CKPT_HDR;
  const size_t body = n - CKPT_HDR - CKPT_CRC;
  const uint8_t count = b[0], cardSize = b[1], tailSize = b[2];
  // The prefix rule. A phase-8 entry's tail is FRIEND_TAIL_V1 long (no
  // liveDay): it reads as never played live. Demanding today's FRIEND_TAIL
  // here would drop every friend list saved before the tail grew.
  if (cardSize < CARD_WIRE_LEN - 2 || tailSize < FRIEND_TAIL_V1) return false;
  if (FRIENDS_HDR + (size_t)count * (cardSize + tailSize) > body) return false;
  const uint8_t *e = b + FRIENDS_HDR;
  for (uint8_t i = 0; i < count; i++, e += cardSize + tailSize) {
    if (gFriendsN >= FRIENDS_MAX) break;   // a later build's longer list: keep the first
    Friend f;
    if (!cardDecode(e, cardSize, f.card) || !f.card.valid()) continue;
    if (friendFind(f.card.tid) >= 0) continue;   // one entry per trainer
    const uint8_t *t = e + cardSize;
    f.points = ckptRd16(t);
    if (f.points > FRIEND_POINTS_MAX) f.points = FRIEND_POINTS_MAX;
    f.meets = ckptRd16(t + 2);
    f.metDay = ckptRd32(t + 4);
    f.seenDay = ckptRd32(t + 8);
    f.playDay = ckptRd32(t + 12);
    f.liveDay = tailSize >= FRIEND_TAIL ? ckptRd32(t + 16) : 0;
    gFriends[gFriendsN++] = f;
  }
  return true;
}

static bool friendsOpen() {
  if (!forkFeatures()) return false;
  if (!gFriendsOpen) gFriendsOpen = gFriendsPrefs.begin("tamapoke", false);
  if (!gFriendsOpen) Serial.println("save: NVS would not open for the friend list");
  return gFriendsOpen;
}

void friendsBegin() {
  friendsClear();
  gFriendsGen = 0;
  if (!friendsOpen()) return;
  static uint8_t buf[FRIENDS_CAP];
  const uint16_t n = ckptReadNewest(gFriendsPrefs, "frnA", "frnB", FRIENDS_MAGIC, buf, sizeof(buf));
  if (n && friendsDecode(buf, n)) gFriendsGen = ckptRd32(buf + 8);
  else friendsClear();
}

bool friendsSave() {
  if (!friendsOpen()) return false;
  static uint8_t buf[FRIENDS_CAP];
  const uint32_t next = gFriendsGen + 1;
  const uint16_t n = friendsEncode(buf, sizeof(buf), next);
  if (!n) return false;
  const char *key = ckptSlot(next, "frnA", "frnB");
  if (gFriendsPrefs.putBytes(key, buf, n) != n) {
    Serial.printf("save: the friend list (%s) did not write\n", key);
    return false;
  }
  gFriendsGen = next;
  return true;
}

void friendsPrint() {
  Serial.printf("FRIENDS %u/%u\n", (unsigned)gFriendsN, (unsigned)FRIENDS_MAX);
  uint8_t order[FRIENDS_MAX];
  const uint8_t n = friendsOrder(order);
  for (uint8_t k = 0; k < n; k++) {
    const Friend &f = gFriends[order[k]];
    const int16_t d = friendPet(f);
    Serial.printf("  %-11s tid=%08lx pet=%s hearts=%u points=%u meets=%u seen=%lu played=%lu\n",
                  f.card.name, (unsigned long)f.card.tid, d ? DEX_TBL[d].name : "-",
                  (unsigned)friendHearts(f.points), (unsigned)f.points, (unsigned)f.meets,
                  (unsigned long)f.seenDay, (unsigned long)f.playDay);
  }
}
