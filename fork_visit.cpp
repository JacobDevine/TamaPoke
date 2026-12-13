// ANDROID FORK: live visits (fork_visit.h; android/TOWN_PLAN.md, phase 9).
#include "fork_visit.h"
#include "fork.h"
#include "fork_pvp.h"
#include "fork_raidnet.h"
#include "fork_friends.h"
#include "fork_town.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>

// STATE body. VB_PROTO and VB_PLAYER never move (fork_visit.h): a phone must
// always be able to read who an old friend is and that they cannot meet.
#define VB_PROTO 0
#define VB_FLAGS 1        // bit0 my pet can play
#define VB_BUILD 2        // u16
#define VB_PLAYER 4       // u32
#define VB_SESSION 8      // u32: changes each time the visit is opened
#define VB_CARD 12        // CARD_WIRE_LEN
#define VB_THROW (VB_CARD + CARD_WIRE_LEN)   // u16 seq, u16 x, u8 y, u8 arc, u8 fetch
#define VB_GIFT (VB_THROW + 7)               // u32 nonce, u8 flavour
#define VB_ATE (VB_GIFT + 5)                 // u32 the friend's nonce eaten, u8 reaction
#define VB_LEN (VB_ATE + 5)
static_assert(VISIT_HDR + VB_LEN <= 2 + LINK_MAX_PAYLOAD, "a visit state must fit a datagram");
static_assert(VB_LEN <= 255, "the frame's length is a byte");
#define BB_PLAYER 0
#define BB_LEN 4

static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static void wr32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t rd32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint16_t visitBuildTag() {
  uint32_t h = 2166136261u;
  const uint16_t bits[] = {
    linkBuildTag(), (uint16_t)FLAVOR_COUNT, (uint16_t)CARD_WIRE_LEN, (uint16_t)VB_LEN,
    (uint16_t)VISIT_X_MAX, (uint16_t)VISIT_Y_MAX,
  };
  for (uint16_t b : bits) { h ^= b; h *= 16777619u; }
  return (uint16_t)(h ^ (h >> 16));
}

void visitNameFor(uint32_t tid, char out[VISIT_NAME_LEN + 1]) {
  snprintf(out, VISIT_NAME_LEN + 1, "V-%08lx", (unsigned long)tid);
}

bool visitNameTid(const char *name, uint32_t *tid) {
  if (!name || name[0] != 'V' || name[1] != '-') return false;
  uint32_t v = 0;
  int n = 0;
  for (const char *p = name + 2; *p; p++, n++) {
    const char c = *p;
    uint8_t d;
    if (c >= '0' && c <= '9') d = (uint8_t)(c - '0');
    else if (c >= 'a' && c <= 'f') d = (uint8_t)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') d = (uint8_t)(c - 'A' + 10);
    else return false;   // NSD's " (2)" for a clash, or anything else: not ours
    if (n >= 8) return false;
    v = v << 4 | d;
  }
  if (n != 8 || !v) return false;
  if (tid) *tid = v;
  return true;
}

// --- the protocol ------------------------------------------------------------------

static void vsSend(VisitNet &n, uint8_t type, const uint8_t *body, uint8_t len) {
  if (!n.send) return;
  uint8_t pkt[VISIT_HDR + VB_LEN];
  if (len > VB_LEN) return;
  pkt[0] = type;
  pkt[1] = len;
  if (len) memcpy(pkt + VISIT_HDR, body, len);
  n.send(n.ctx, pkt, (uint8_t)(VISIT_HDR + len));
}

static void sendState(VisitNet &n, uint32_t now) {
  uint8_t b[VB_LEN];
  memset(b, 0, sizeof(b));
  b[VB_PROTO] = VISIT_PROTO;
  b[VB_FLAGS] = n.myCanPlay ? 1 : 0;
  wr16(b + VB_BUILD, visitBuildTag());
  wr32(b + VB_PLAYER, n.player);
  wr32(b + VB_SESSION, n.session);
  cardEncode(n.myCard, b + VB_CARD);
  wr16(b + VB_THROW, n.myThrow.seq);
  wr16(b + VB_THROW + 2, n.myThrow.x);
  b[VB_THROW + 4] = n.myThrow.y;
  b[VB_THROW + 5] = n.myThrow.arc;
  b[VB_THROW + 6] = n.myThrow.fetch;
  wr32(b + VB_GIFT, n.giftNonce);
  b[VB_GIFT + 4] = n.giftFlavor;
  wr32(b + VB_ATE, n.ateNonce);
  b[VB_ATE + 4] = n.ateReaction;
  vsSend(n, VS_STATE, b, VB_LEN);
  n.txAt = now;
  n.sendNow = false;
  n.resendSeq++;
}

void VisitNet::reset() {
  void (*s)(void *, const uint8_t *, uint8_t) = send;
  void *c = ctx;
  bool (*k)(void *, uint32_t) = known;
  uint8_t (*e)(void *, uint8_t, const TrainerCard &) = eat;
  void (*p)(void *, uint8_t, uint8_t) = paid;
  void *g = gameCtx;
  const TrainerCard mine = myCard;
  *this = VisitNet();
  send = s; ctx = c; known = k; eat = e; paid = p; gameCtx = g;
  myCard = mine;
}

void VisitNet::look(uint32_t me, uint32_t sess) {
  reset();
  player = me;
  session = sess ? sess : 1;
  state = VISIT_LOOKING;
}

void VisitNet::call(uint32_t tid) {
  if (state != VISIT_LOOKING) return;
  target = tid;
  state = VISIT_CALLING;
  armed = false;      // the call's clock starts now
  sendNow = true;
}

void VisitNet::leave() {
  if (state == VISIT_CALLING || state == VISIT_ON) {
    uint8_t b[BB_LEN];
    wr32(b + BB_PLAYER, player);
    // Said twice: a goodbye is not resent, and losing it costs the friend a timeout.
    vsSend(*this, VS_BYE, b, BB_LEN);
    vsSend(*this, VS_BYE, b, BB_LEN);
  }
  state = VISIT_OFF;
}

void VisitNet::setCard(const TrainerCard &c) {
  uint8_t a[CARD_WIRE_LEN], b[CARD_WIRE_LEN];
  cardEncode(myCard, a);
  cardEncode(c, b);
  if (!memcmp(a, b, CARD_WIRE_LEN)) return;
  myCard = c;
  sendNow = true;
}

void VisitNet::setCanPlay(bool b) {
  if (myCanPlay == b) return;
  myCanPlay = b;
  sendNow = true;
}

bool VisitNet::throwBall(uint16_t x, uint8_t y, uint8_t arc, uint8_t fetch) {
  if (state != VISIT_ON) return false;
  uint16_t s = (uint16_t)(myThrow.seq + 1);
  if (!s) s = 1;   // 0 is "none yet"
  myThrow.seq = s;
  myThrow.x = x > VISIT_X_MAX ? VISIT_X_MAX : x;
  myThrow.y = y > VISIT_Y_MAX ? VISIT_Y_MAX : y;
  myThrow.arc = arc;
  myThrow.fetch = fetch == VISIT_FETCH_OTHER ? VISIT_FETCH_OTHER : VISIT_FETCH_THROWER;
  sendNow = true;
  return true;
}

// Is sequence number a newer than b? Wraps, as TCP's do.
static bool newer16(uint16_t a, uint16_t b) { return (int16_t)(uint16_t)(a - b) > 0; }
static bool newer32(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }

bool VisitNet::gift(uint8_t flavor) {
  if (state != VISIT_ON || giftNonce || flavor >= FLAVOR_COUNT) return false;
  if (!++giftCount) giftCount = 1;   // 0 is "nothing on offer"
  giftNonce = giftCount;
  giftFlavor = flavor;
  sendNow = true;
  return true;
}

bool VisitNet::takeThrow(VisitThrow *out) {
  if (!throwDue) return false;
  throwDue = false;
  if (out) *out = dueThrow;
  return true;
}

bool VisitNet::takeGiftDone(uint8_t *flavor, uint8_t *reaction) {
  if (!giftDone) return false;
  giftDone = false;
  if (flavor) *flavor = giftDoneFlavor;
  if (reaction) *reaction = giftReaction;
  return true;
}

void VisitNet::onPacket(const uint8_t *buf, uint8_t len) {
  if (!live() || !buf || len < VISIT_HDR || buf[1] != len - VISIT_HDR) return;
  const uint8_t type = buf[0];
  const uint8_t *b = buf + VISIT_HDR;
  if (type == VS_BYE) {
    if (buf[1] != BB_LEN || state == VISIT_LOOKING) return;
    const uint32_t who = rd32(b + BB_PLAYER);
    if (state == VISIT_ON && who != peerPlayer) return;
    if (state == VISIT_CALLING && target && who != target) return;
    state = VISIT_LOST;
    peerLeft = true;
    return;
  }
  if (type != VS_STATE || buf[1] < VB_PLAYER + 4) return;
  const uint32_t who = rd32(b + VB_PLAYER);
  if (!who || who == player) return;   // my own echo, or nobody
  // Who may come in: the friend I called, whoever answers an address I typed,
  // or -- while only looking -- any trainer on my friend list.
  if (state == VISIT_ON) {
    if (who != peerPlayer) return;
  } else if (state == VISIT_CALLING) {
    if (target && who != target) return;
  } else {   // LOOKING
    if (!known || !known(gameCtx, who)) return;
  }
  if (b[VB_PROTO] != VISIT_PROTO || buf[1] != VB_LEN || rd16(b + VB_BUILD) != visitBuildTag()) {
    // Tell them too: one state of mine, which they read the same way.
    // (Sent by tick(), once the transport has locked onto them.)
    peerPlayer = who;
    state = VISIT_REFUSED;
    sendNow = true;
    return;
  }
  TrainerCard c;
  if (!cardDecode(b + VB_CARD, CARD_WIRE_LEN, c) || c.tid != who) return;
  sawRx = true;
  const uint32_t sess = rd32(b + VB_SESSION);
  const uint16_t tseq = rd16(b + VB_THROW);
  if (state != VISIT_ON || sess != peerSession) {
    // A new friend, or the same friend after reopening: what they had thrown
    // before is history, never thrown again here.
    if (state != VISIT_ON) { state = VISIT_ON; sendNow = true; }
    peerPlayer = who;
    peerSession = sess;
    peerThrowSeq = tseq;
    throwDue = false;
    ateNonce = 0;   // their gifts count from 1 again in a new session
  }
  peerCard = c;
  peerCanPlay = (b[VB_FLAGS] & 1) != 0;

  // their throw
  if (newer16(tseq, peerThrowSeq)) {
    peerThrowSeq = tseq;
    VisitThrow t;
    t.seq = tseq;
    const uint16_t x = rd16(b + VB_THROW + 2);
    t.x = x > VISIT_X_MAX ? VISIT_X_MAX : x;
    t.y = b[VB_THROW + 4] > VISIT_Y_MAX ? VISIT_Y_MAX : b[VB_THROW + 4];
    t.arc = b[VB_THROW + 5];
    t.fetch = b[VB_THROW + 6] == VISIT_FETCH_OTHER ? VISIT_FETCH_OTHER : VISIT_FETCH_THROWER;
    dueThrow = t;
    throwDue = true;
  }

  // their gift: eaten once, by nonce
  const uint32_t g = rd32(b + VB_GIFT);
  if (g && newer32(g, ateNonce)) {
    const uint8_t f = b[VB_GIFT + 4];
    uint8_t r = VISIT_GIFT_REFUSED;
    if (f < FLAVOR_COUNT && eat) r = eat(gameCtx, f, peerCard);
    if (r != VISIT_GIFT_REFUSED && r > TOWN_DISLIKE) r = TOWN_MEH;
    ateNonce = g;
    ateReaction = r;
    sendNow = true;
  }

  // the answer to mine
  if (giftNonce && rd32(b + VB_ATE) == giftNonce) {
    uint8_t r = b[VB_ATE + 4];
    if (r != VISIT_GIFT_REFUSED && r > TOWN_DISLIKE) r = TOWN_MEH;
    if (r != VISIT_GIFT_REFUSED && paid) paid(gameCtx, giftFlavor, r);
    giftDone = true;
    giftReaction = r;
    giftDoneFlavor = giftFlavor;
    giftNonce = 0;
    sendNow = true;
  }
}

void VisitNet::tick(uint32_t now) {
  if (state == VISIT_REFUSED && sendNow) { sendState(*this, now); return; }
  if (state != VISIT_CALLING && state != VISIT_ON) {
    armed = false;   // looking: nobody has been called, so nobody is late
    return;
  }
  if (!armed) { armed = true; lastRx = now; txAt = now - VISIT_RESEND_MS; }
  if (sawRx) { sawRx = false; lastRx = now; }
  const uint32_t limit = state == VISIT_CALLING ? VISIT_CALL_TIMEOUT_MS : VISIT_TIMEOUT_MS;
  if (now - lastRx > limit) {
    state = VISIT_LOST;
    return;
  }
  const uint32_t every = VISIT_RESEND_MS + (uint32_t)((resendSeq * 37u) % VISIT_JITTER_MS);
  if (sendNow || now - txAt >= every) sendState(*this, now);
}

// --- the game's side ------------------------------------------------------------

VisitNet gVisit;
static bool gVisitSock = false;
static bool gVisitAsked = false;   // an address was asked for: call when it arrives

bool forkVisitOn() {
  return forkFeatures() && gForkHost.visitBegin && gForkHost.netRole;
}

bool forkVisitIsOpen() { return gVisitSock; }

void forkVisitStop() {
  gVisit.leave();
  if (gVisitSock && gForkHost.visitEnd) gForkHost.visitEnd();
  gVisitSock = false;
  gVisitAsked = false;
  gVisit.reset();
}

static uint32_t visitSession() {
  uint32_t v = 0;
  while (!v) v = ((uint32_t)random(0x10000) << 16) ^ (uint32_t)random(0x10000);
  return v;
}

bool forkVisitOpen() {
  forkVisitStop();
  gForkNetFail = NETFAIL_SOCKET;
  if (!forkVisitOn()) return false;
  // One socket, one port: a fight, a trade or an adventure is never cut off.
  if (gRaid.state != RNET_OFF) { gForkNetFail = NETFAIL_ADVENTURE; return false; }
  if (forkPvpActive()) { gForkNetFail = NETFAIL_PVP; return false; }
  const uint32_t me = forkRaidPlayer();
  char name[VISIT_NAME_LEN + 1];
  visitNameFor(me, name);
  gForkHost.netRole(true, name, FORK_NET_VISIT);
  if (!gForkHost.visitBegin(&gVisit)) {
    if (gForkHost.visitEnd) gForkHost.visitEnd();   // stop advertising and looking
    return false;
  }
  gForkNetFail = NETFAIL_NONE;
  gVisitSock = true;
  gVisit.look(me, visitSession());
  return true;
}

uint8_t forkVisitNearby(uint8_t *out, uint8_t max) {
  if (!gVisitSock) return 0;
  ForkNetHost hs[NET_LIST_MAX];
  const uint8_t n = forkNetHosts(hs, NET_LIST_MAX);
  const uint32_t me = forkRaidPlayer();
  uint8_t k = 0;
  for (uint8_t i = 0; i < n && k < max; i++) {
    uint32_t tid;
    if (!visitNameTid(hs[i].name, &tid) || tid == me) continue;
    const int16_t f = friendFind(tid);
    if (f < 0) continue;   // not a friend of THIS phone: not offered
    bool dup = false;
    for (uint8_t j = 0; j < k; j++) dup |= out[j] == (uint8_t)f;
    if (!dup) out[k++] = (uint8_t)f;
  }
  return k;
}

bool forkVisitCall(uint8_t i) {
  const Friend *f = friendAt(i);
  if (!gVisitSock || !f || gVisit.state != VISIT_LOOKING) return false;
  ForkNetHost hs[NET_LIST_MAX];
  const uint8_t n = forkNetHosts(hs, NET_LIST_MAX);
  for (uint8_t k = 0; k < n; k++) {
    uint32_t tid;
    if (!visitNameTid(hs[k].name, &tid) || tid != f->card.tid) continue;
    if (!forkNetJoin(hs[k].addr)) return false;
    gVisit.call(tid);
    return true;
  }
  return false;
}

void forkVisitAskAddress() {
  if (!gVisitSock || gVisit.state != VISIT_LOOKING) return;
  gVisitAsked = true;
  forkNetAskAddress();
}

void forkVisitPoll(uint32_t now) {
  if (!gVisitSock) return;
  if (gForkHost.visitPoll) gForkHost.visitPoll();
  // The address dialog answers from another thread, a frame or more later.
  if (gVisitAsked && gVisit.state == VISIT_LOOKING && gForkHost.netTargeted && gForkHost.netTargeted()) {
    gVisitAsked = false;
    gVisit.call(0);
  }
  // A friend called in before the dialog answered: the answer is moot now
  // (netJoin() refuses it), so it must not start a call later either.
  if (gVisit.state != VISIT_LOOKING) gVisitAsked = false;
  gVisit.tick(now);
}
