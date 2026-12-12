// Town phase 9: the live visit's protocol (fork_visit.h). Two phones in one
// process, each a VisitNet with a pretend friend list and a pretend pet, over
// a bus that drops, duplicates and reorders packets on purpose. The gift's two
// hooks count, so "eaten once, paid once" is measured, not assumed.
//
//   - who may come in: a friend calling a looking phone, a stranger ignored
//     (and the caller told nothing, then LOST), a typed address letting in
//     whoever answers, two friends calling each other at once
//   - a throw seen exactly once, the newest only, never an old one replayed to
//     a phone that reopened
//   - a gift eaten exactly once and paid for exactly once, under loss and
//     duplicates; a refused gift never paid for; a hostile one never eaten
//   - another protocol refused on BOTH phones, a goodbye, silence
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_visit.h"
#include "fork_town.h"
#include <cstdio>
#include <cstring>
#include <deque>
#include <set>
#include <vector>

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

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

struct Phone {
  VisitNet net;
  uint32_t tid = 0;
  std::set<uint32_t> friends;
  std::deque<std::vector<uint8_t>> inbox;
  bool offline = false;
  int eaten = 0, paidN = 0;
  uint8_t lastFlavor = 0xEE, lastPaidReaction = 0xEE;
  uint8_t reaction = TOWN_LIKE;   // what this phone's pet thinks of any treat
};
static Phone A, B, C;
static uint32_t gNow = 1000;
static uint32_t gRng = 4242;
static int gDropPct = 0, gDupPct = 0;
static uint32_t rnd(uint32_t n) { gRng = gRng * 1103515245u + 12345u; return (gRng >> 8) % n; }

// Each phone's transport is aimed at one other phone (the socket's lock).
static Phone *gAim[3] = { nullptr, nullptr, nullptr };
static int idx(Phone *p) { return p == &A ? 0 : p == &B ? 1 : 2; }
static void busSend(void *ctx, const uint8_t *b, uint8_t n) {
  Phone *from = (Phone *)ctx;
  Phone *to = gAim[idx(from)];
  if (!to || from->offline || to->offline) return;
  if ((int)rnd(100) < gDropPct) return;
  to->inbox.emplace_back(b, b + n);
  if ((int)rnd(100) < gDupPct) to->inbox.emplace_back(b, b + n);
}
static bool fakeKnown(void *ctx, uint32_t tid) { return ((Phone *)ctx)->friends.count(tid) != 0; }
static uint8_t fakeEat(void *ctx, uint8_t flavor, const TrainerCard &) {
  Phone *p = (Phone *)ctx;
  if (p->reaction == VISIT_GIFT_REFUSED) return VISIT_GIFT_REFUSED;
  p->eaten++;
  p->lastFlavor = flavor;
  return p->reaction;
}
static void fakePaid(void *ctx, uint8_t, uint8_t r) {
  Phone *p = (Phone *)ctx;
  p->paidN++;
  p->lastPaidReaction = r;
}
static TrainerCard cardOf(uint32_t tid, const char *name) {
  TrainerCard c;
  cardDefaultLook(c, 1);
  c.tid = tid;
  snprintf(c.name, sizeof(c.name), "%s", name);
  c.lead = 25;
  return c;
}
static void wire(Phone &p) {
  p.net.send = busSend; p.net.ctx = &p;
  p.net.known = fakeKnown; p.net.eat = fakeEat; p.net.paid = fakePaid; p.net.gameCtx = &p;
}
// The socket: a looking phone is not aimed at anybody until it lets someone
// in, and then only at them (phone_net.cpp's netVisitPoll()).
static void deliver(Phone &p) {
  if (p.inbox.size() > 1 && rnd(100) < 10) std::swap(p.inbox.front(), p.inbox.back());
  while (!p.inbox.empty()) {
    std::vector<uint8_t> b = p.inbox.front();
    p.inbox.pop_front();
    const uint8_t before = p.net.state;
    p.net.onPacket(b.data(), (uint8_t)b.size());
    if (!gAim[idx(&p)] && before == VISIT_LOOKING && p.net.state != VISIT_LOOKING) {
      // whoever sent it: find them by the player id the state carried
      for (Phone *q : { &A, &B, &C }) if (q->net.player == p.net.peerPlayer) gAim[idx(&p)] = q;
    }
  }
}
static void step(int frames = 1) {
  for (int i = 0; i < frames; i++) {
    gNow += 50;
    deliver(A); deliver(B); deliver(C);
    A.net.tick(gNow); B.net.tick(gNow); C.net.tick(gNow);
  }
}
static void open(Phone &p, uint32_t session) {
  p.inbox.clear();
  p.net.reset();
  wire(p);
  p.net.setCard(cardOf(p.tid, p.tid == 111 ? "ANNA" : p.tid == 222 ? "BEN" : "CORA"));
  p.net.look(p.tid, session);
  gAim[idx(&p)] = nullptr;
  p.eaten = p.paidN = 0;
}
static void callFrom(Phone &p, Phone &to, bool byAddress = false) {
  gAim[idx(&p)] = &to;
  p.net.call(byAddress ? 0 : to.tid);
}
static void meetAB() {
  open(A, 0xA1); open(B, 0xB1);
  callFrom(A, B);
  step(10);
}

int main() {
  A.tid = 111; B.tid = 222; C.tid = 333;
  A.friends = { 222 }; B.friends = { 111 }; C.friends = {};

  // ---- names -----------------------------------------------------------------
  {
    char n[VISIT_NAME_LEN + 1];
    visitNameFor(0x0012abcdu, n);
    uint32_t t = 0;
    ck(!strcmp(n, "V-0012abcd") && visitNameTid(n, &t) && t == 0x0012abcdu, "an NSD name carries the trainer id both ways");
    ck(!visitNameTid("V-0012abcd (2)", &t) && !visitNameTid("ANNA", &t) && !visitNameTid("V-00000000", &t) &&
       !visitNameTid("V-12", &t), "anything else is not a visiting phone");
  }

  // ---- who may come in ------------------------------------------------------------
  meetAB();
  ck(A.net.state == VISIT_ON && B.net.state == VISIT_ON, "a friend calling a looking phone: both in the park");
  ck(A.net.peerCard.tid == 222 && !strcmp(A.net.peerCard.name, "BEN") && B.net.peerCard.tid == 111 &&
     B.net.peerCard.lead == 25, "each holds the other's card, with the pet it brings");

  B.net.reset(); gAim[1] = nullptr;   // B goes quiet, or it would simply call A again
  open(A, 0xA2); open(C, 0xC2);
  callFrom(C, A);   // C knows nobody, and A has never met C
  step(40);
  ck(A.net.state == VISIT_LOOKING && C.net.state == VISIT_CALLING,
     "a stranger calling is not let in, and is not answered");
  step(VISIT_CALL_TIMEOUT_MS / 50 + 10);
  ck(C.net.state == VISIT_LOST && !C.net.peerLeft && A.net.state == VISIT_LOOKING,
     "the unanswered call ends as LOST; the looking phone waits on");

  open(C, 0xC3); open(A, 0xA3);
  callFrom(A, C, true);   // A typed C's address: whoever answers there may come in
  C.friends = { 111 };    // ...and C has A on its list
  step(10);
  ck(A.net.state == VISIT_ON && C.net.state == VISIT_ON && A.net.peerPlayer == 333,
     "a call to a typed address lets in whoever answers there");
  C.friends = {};

  open(A, 0xA4); open(B, 0xB4);
  callFrom(A, B); callFrom(B, A);   // both at once
  step(10);
  ck(A.net.state == VISIT_ON && B.net.state == VISIT_ON, "two friends calling each other at once simply meet");

  open(A, 0xA5); open(B, 0xB5);
  callFrom(A, B);
  // a third phone's packet on an address it should not have: ignored mid-visit
  step(10);
  {
    std::vector<uint8_t> pkt;
    C.net.reset(); wire(C); C.net.setCard(cardOf(333, "CORA")); C.net.look(333, 0xC5);
    gAim[2] = &A; C.net.call(111);
    C.net.tick(gNow += 50);
    deliver(A);
    ck(A.net.state == VISIT_ON && A.net.peerPlayer == 222, "a third phone cannot cut into a visit");
    gAim[2] = nullptr; C.net.reset();
  }

  // ---- throws --------------------------------------------------------------------
  meetAB();
  gDropPct = 25; gDupPct = 25;
  {
    VisitThrow t;
    ck(!B.net.takeThrow(&t), "nothing thrown yet: nothing to take");
    A.net.throwBall(700, 20, 90, VISIT_FETCH_OTHER);
    step(30);
    const bool got = B.net.takeThrow(&t);
    ck(got && t.x == 700 && t.y == 20 && t.arc == 90 && t.fetch == VISIT_FETCH_OTHER,
       "a throw arrives with its spot and whose pet runs");
    step(30);
    ck(!B.net.takeThrow(&t), "...exactly once, however often it was resent");
    int seen = 0, replays = 0;
    for (int i = 0; i < 20; i++) {
      A.net.throwBall((uint16_t)(100 + i * 40), 5, 60, VISIT_FETCH_THROWER);
      for (int k = 0; k < 30; k++) {
        step();
        while (B.net.takeThrow(&t)) { if (t.x == 100 + i * 40) seen++; else replays++; }
      }
      // an old state, overtaken, arriving late: the bus's reordering, made certain
      if (i == 10) {
        const int dp = gDropPct; gDropPct = 0;
        A.net.myThrow.seq--; A.net.myThrow.x = 1; A.net.sendNow = true;
        A.net.tick(gNow); deliver(B);
        gDropPct = dp;
        A.net.myThrow.seq++; A.net.myThrow.x = (uint16_t)(100 + i * 40);
        while (B.net.takeThrow(&t)) replays++;
      }
    }
    ck(seen == 20 && replays == 0, "twenty throws under loss, duplicates and a late old packet: each seen once, none again");
    A.net.throwBall(300, 1, 60, 0);
    A.net.throwBall(400, 2, 60, 0);   // before the first could go
    step(30);
    ck(B.net.takeThrow(&t) && t.x == 400 && !B.net.takeThrow(&t), "two quick throws: the newest one, not a backlog");
    A.net.throwBall(5000, 250, 60, 7);   // out of range on purpose
    step(30);
    ck(B.net.takeThrow(&t) && t.x == VISIT_X_MAX && t.y == VISIT_Y_MAX && t.fetch == VISIT_FETCH_THROWER,
       "a throw out of the park is clamped into it");
  }
  gDropPct = 0; gDupPct = 0;
  {
    // B goes home and comes back: A's last throw is history, not a new one
    A.net.throwBall(222, 3, 60, 0);
    step(20);
    VisitThrow t;
    B.net.takeThrow(&t);
    open(B, 0xB6);
    callFrom(B, A);
    step(20);
    ck(B.net.state == VISIT_ON && !B.net.takeThrow(&t), "a phone that reopened is not thrown an old ball");
  }

  // ---- gifts ---------------------------------------------------------------------
  meetAB();
  {
    ck(A.net.gift(FLAVOR_SWEET) && A.net.giftPending() && !A.net.gift(FLAVOR_DRY),
       "a gift goes out; a second waits for the first");
    step(20);
    uint8_t f = 0, r = 0;
    ck(B.eaten == 1 && B.lastFlavor == FLAVOR_SWEET, "the friend's pet eats it, on its own phone");
    ck(A.paidN == 1 && A.lastPaidReaction == TOWN_LIKE && !A.net.giftPending(), "the giver pays once, when it was eaten");
    ck(A.net.takeGiftDone(&f, &r) && f == FLAVOR_SWEET && r == TOWN_LIKE && !A.net.takeGiftDone(&f, &r),
       "the giver's screen hears how it went, once");
    gDropPct = 30; gDupPct = 30;
    B.reaction = TOWN_DISLIKE;
    int done = 0;
    for (int i = 0; i < 40; i++) {
      if (!A.net.gift((uint8_t)(i % FLAVOR_COUNT))) continue;
      for (int k = 0; k < 200 && A.net.giftPending(); k++) step();
      if (A.net.takeGiftDone(&f, &r) && r == TOWN_DISLIKE) done++;
    }
    step(40);
    ck(done == 40 && B.eaten == 41 && A.paidN == 41, "forty more under loss and duplicates: each eaten once, paid once");
    gDropPct = 0; gDupPct = 0;
    {
      // the last gift's state again, overtaken and arriving late: never eaten twice
      const int was = B.eaten;
      A.net.giftNonce = A.net.giftCount - 1; A.net.giftFlavor = FLAVOR_DRY; A.net.sendNow = true;
      A.net.tick(gNow); deliver(B);
      ck(B.eaten == was, "an old gift arriving late is not eaten again");
      A.net.giftNonce = 0;
      step(10);
      A.net.takeGiftDone(&f, &r);
    }
    B.reaction = VISIT_GIFT_REFUSED;   // asleep, say
    A.net.gift(FLAVOR_SOUR);
    step(20);
    ck(A.net.takeGiftDone(&f, &r) && r == VISIT_GIFT_REFUSED && A.paidN == 41 && B.eaten == 41,
       "a gift the pet could not eat is not paid for");
    B.reaction = TOWN_LIKE;
    // a hostile gift: a flavour that does not exist is never eaten
    A.net.giftNonce = ++A.net.giftCount; A.net.giftFlavor = 9; A.net.sendNow = true;
    step(20);
    ck(B.eaten == 41 && A.net.takeGiftDone(&f, &r) && r == VISIT_GIFT_REFUSED,
       "a gift of no flavour is refused, not eaten");
  }

  // ---- the end ---------------------------------------------------------------------
  {
    // a state from a build with another protocol number, from a friend
    meetAB();
    open(A, 0xA7); open(B, 0xB7);
    uint8_t forged[2 + 255];
    uint8_t got = 0;
    A.net.send = [](void *c, const uint8_t *b, uint8_t n) { memcpy(c, b, n); ((uint8_t *)c)[256] = n; };
    static uint8_t cap[257];
    A.net.ctx = cap;
    A.net.call(222);
    A.net.tick(gNow += 50);
    got = cap[256];
    memcpy(forged, cap, got);
    forged[2] = VISIT_PROTO + 1;
    gAim[1] = nullptr;
    B.net.onPacket(forged, got);
    ck(B.net.state == VISIT_REFUSED, "another protocol is refused, loudly");
    // ...and B says so, once: its state, which the caller (on the other
    // protocol, played here by bumping the byte) refuses in turn
    cap[256] = 0;
    B.net.send = A.net.send; B.net.ctx = cap;
    B.net.tick(gNow += 50);
    const uint8_t n1 = cap[256];
    cap[256] = 0;
    B.net.tick(gNow += 50);
    ck(n1 > 0 && cap[256] == 0, "the refusing phone sends its state once");
    memcpy(forged, cap, n1);
    forged[2] = VISIT_PROTO + 1;
    wire(A);
    A.net.onPacket(forged, n1);
    ck(A.net.state == VISIT_REFUSED, "...and the caller hears it, rather than waiting out a timeout");
  }
  meetAB();
  B.offline = true;
  step(VISIT_TIMEOUT_MS / 50 + 20);
  ck(A.net.state == VISIT_LOST && B.net.state == VISIT_LOST && !A.net.peerLeft, "a silent visit ends as LOST on both phones");
  B.offline = false;
  meetAB();
  B.net.leave(); step(3);
  ck(A.net.state == VISIT_LOST && A.net.peerLeft, "a goodbye ends it at once, and says it was one");
  {
    meetAB();
    A.net.tick(gNow);
    const uint8_t was = A.net.state;
    A.net.onPacket(nullptr, 0);
    uint8_t junk[3] = { VS_STATE, 200, 0 };
    A.net.onPacket(junk, 3);
    ck(was == VISIT_ON && A.net.state == VISIT_ON, "junk off the wire changes nothing");
  }

  printf("%s\n", bad ? "visitnet_test FAILED" : "visitnet_test OK");
  return bad ? 1 : 0;
}
