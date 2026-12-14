#include "fork_pvp.h"
#include "fork.h"
#include "fork_adv.h"
#include "fork_raidnet.h"
#include "fork_visit.h"
#include "fork_trade_evo.h"
#include "fork_held.h"   // HELD_COUNT: an offer's item
#include "pet.h"
#include "dex.h"
#include "moves.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>

// See fork_pvp.h for the rules. Packets are [type][u8 length][payload].

// STATE body
#define SB_PROTO 0
#define SB_FLAGS 1        // bit0 the sender hosts, bit1 busy
#define SB_BUILD 2        // u16
#define SB_PLAYER 4       // u32
#define SB_NAME 8         // PVP_NAME_LEN
#define SB_TEAM 20
#define SB_BATTLE 21      // host: its last start; guest: ignored
#define SB_OFFER 22       // u32 nonce, 0 = none
#define SB_CONFIRM 26     // u32: the other side's nonce accepted
#define SB_TRADE 30       // u32: host, its last commit; guest, the last applied
#define SB_THOST 34       // u32: host, the committed pair's host nonce
#define SB_TGUEST 38      // u32: ...and guest nonce
#define SB_FORM 42
#define SB_MON 43         // sizeof(PartyMon)
#define SB_HELD (SB_MON + (int)sizeof(PartyMon))   // u8: the offer's held item (fork_held.h)
#define SB_CARD (SB_HELD + 1)   // CARD_WIRE_LEN: the sender's card, last
#define SB_LEN (SB_CARD + CARD_WIRE_LEN)
static_assert(PVP_HDR + SB_LEN <= 2 + LINK_MAX_PAYLOAD,
              "a lobby state must fit the link socket's datagram");
// OT body: the offer's nonce, then its original trainer's card
#define OB_NONCE 0
#define OB_CARD 4
#define OB_LEN (OB_CARD + CARD_WIRE_LEN)
static_assert(PVP_HDR + OB_LEN <= 2 + LINK_MAX_PAYLOAD, "an OT card must fit a datagram");

static void wr32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t rd32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint16_t pvpBuildTag() {
  uint32_t h = 2166136261u;
  const uint16_t bits[] = {
    linkBuildTag(), (uint16_t)sizeof(PartyMon), (uint16_t)PVP_NAME_LEN,
    (uint16_t)FORM_COUNT, (uint16_t)SB_LEN, (uint16_t)OB_LEN,
  };
  for (uint16_t b : bits) { h ^= b; h *= 16777619u; }
  return (uint16_t)(h ^ (h >> 16));
}

static uint32_t pvRandom() {
  uint32_t v = 0;
  while (!v) v = ((uint32_t)random(0x10000) << 16) ^ (uint32_t)random(0x10000);
  return v;
}

int16_t pvpTradeEvolve(int16_t dex) {
  for (uint8_t i = 0; i < TRADE_EVO_COUNT; i++) {
    if (TRADE_EVOS[i].from != (uint16_t)dex) continue;
    const int16_t to = (int16_t)TRADE_EVOS[i].to;
    // Evolution is one-way: never into a creature that can only ever draw as a
    // number (pet.cpp filters Eevee's branches by the same two questions).
    if (!speciesShowable(to)) return dex;
    return to;
  }
  return dex;
}

// Nothing off the wire is trusted to index a table (link.cpp, linkMonTo()).
static bool sanitizeMon(PartyMon &m) {
  if (m.dex < 1 || m.dex > DEX_COUNT) return false;
  if (m.level < 1) m.level = 1;
  if (m.level > MAX_LEVEL) m.level = MAX_LEVEL;
  uint8_t *iv[4] = { &m.ivAtk, &m.ivDef, &m.ivSpe, &m.ivHp };
  for (uint8_t *v : iv) if (*v > 31) *v = 31;
  for (uint8_t i = 0; i < MOVE_SLOTS; i++) m.moves[i] = linkSafeMove(m.moves[i]);
  m.nick[sizeof(m.nick) - 1] = 0;
  m.shiny = m.shiny ? 1 : 0;
  return true;
}

static void pvSend(PvpNet &n, uint8_t type, const uint8_t *body, uint8_t len) {
  if (!n.send || len > LINK_MAX_PAYLOAD) return;
  uint8_t pkt[PVP_HDR + LINK_MAX_PAYLOAD];
  pkt[0] = type;
  pkt[1] = len;
  if (len) memcpy(pkt + PVP_HDR, body, len);
  n.send(n.ctx, pkt, (uint8_t)(PVP_HDR + len));
}

static void sendState(PvpNet &n, uint32_t now) {
  uint8_t b[SB_LEN];
  memset(b, 0, sizeof(b));
  b[SB_PROTO] = PVP_PROTO;
  b[SB_FLAGS] = (n.isHost ? 1 : 0) | (n.me.busy ? 2 : 0);
  const uint16_t tag = pvpBuildTag();
  b[SB_BUILD] = (uint8_t)tag;
  b[SB_BUILD + 1] = (uint8_t)(tag >> 8);
  wr32(b + SB_PLAYER, n.player);
  memcpy(b + SB_NAME, n.me.name, PVP_NAME_LEN);
  b[SB_TEAM] = n.me.teamN;
  b[SB_BATTLE] = n.battleNo;
  wr32(b + SB_OFFER, n.me.offerNonce);
  wr32(b + SB_CONFIRM, n.me.confirmFor);
  wr32(b + SB_TRADE, n.tradeId);
  wr32(b + SB_THOST, n.isHost ? n.tradeHostNonce : 0);
  wr32(b + SB_TGUEST, n.isHost ? n.tradeGuestNonce : 0);
  if (n.me.offerNonce) {
    b[SB_FORM] = n.me.offerForm;
    b[SB_HELD] = n.me.offerHeld;
    memcpy(b + SB_MON, &n.me.offer, sizeof(PartyMon));
  }
  cardEncode(n.me.card, b + SB_CARD);
  pvSend(n, PV_STATE, b, SB_LEN);
  // The offer's original trainer rides beside every state (fork_pvp.h), so a
  // lost one costs a resend, never a trade without its history.
  if (n.me.offerNonce) {
    uint8_t o[OB_LEN];
    wr32(o + OB_NONCE, n.me.offerNonce);
    cardEncode(n.me.offerOt, o + OB_CARD);
    pvSend(n, PV_OT, o, OB_LEN);
  }
  n.txAt = now;
  n.sendNow = false;
  n.resendSeq++;
}

void PvpNet::reset() {
  // Everything but the transport and the apply hook, which belong to whoever
  // owns them, not to one room.
  auto s = send; auto c = ctx; auto a = apply; auto ac = applyCtx;
  *this = PvpNet();
  send = s; ctx = c; apply = a; applyCtx = ac;
}

void PvpNet::host(uint32_t p, const char *name) {
  reset();
  state = PVP_WAITING;
  isHost = true;
  player = p ? p : 1;
  snprintf(me.name, sizeof(me.name), "%s", name ? name : "");
}

void PvpNet::join(uint32_t p, const char *name) {
  reset();
  state = PVP_WAITING;
  isHost = false;
  player = p ? p : 1;
  snprintf(me.name, sizeof(me.name), "%s", name ? name : "");
}

void PvpNet::leave() {
  if (live()) pvSend(*this, PV_BYE, nullptr, 0);
  state = PVP_OFF;
}

bool PvpNet::confirmed() const {
  return me.offerNonce && peer.offerNonce && me.confirmFor == peer.offerNonce;
}
bool PvpNet::peerConfirmed() const {
  return me.offerNonce && peer.offerNonce && peer.confirmFor == me.offerNonce;
}

void PvpNet::setTeam(uint8_t n) {
  if (me.teamN != n) { me.teamN = n; sendNow = true; }
}
void PvpNet::setBusy(bool b) {
  if (me.busy != b) { me.busy = b; sendNow = true; }
}

void PvpNet::setCard(const TrainerCard &c) {
  uint8_t a[CARD_WIRE_LEN], b[CARD_WIRE_LEN];
  cardEncode(me.card, a);
  cardEncode(c, b);
  if (!memcmp(a, b, sizeof(a))) return;
  me.card = c;
  sendNow = true;
}

bool PvpNet::offer(const PvpSlot &at, const PartyMon &m, uint8_t form, const TrainerCard &ot,
                   uint8_t held) {
  if (state != PVP_LOBBY || m.dex < 1 || m.dex > DEX_COUNT || !ot.valid()) return false;
  me.offer = m;
  me.offerForm = form;
  me.offerHeld = held < HELD_COUNT ? held : 0;
  me.offerOt = ot;
  me.offerNonce = pvRandom();
  me.confirmFor = 0;
  mySlot = at;
  tradeFailed = false;
  sendNow = true;
  return true;
}

void PvpNet::withdraw() {
  if (!me.offerNonce) return;
  me.offerNonce = 0;
  me.confirmFor = 0;
  me.offer = PartyMon();
  me.offerHeld = 0;
  me.offerOt = TrainerCard();
  sendNow = true;
}

// The trade's two halves meet here: the host's at its commit, the guest's when
// it hears of it. `get` arrives evolved if it evolves by trade.
static bool pvApply(PvpNet &n, const PvpSlot &at, const PartyMon &give, const PartyMon &sent,
                    uint8_t form, uint8_t held, const TrainerCard &ot) {
  if (!n.apply) return false;
  PartyMon get = sent;
  const int16_t to = pvpTradeEvolve(get.dex);
  const bool evolved = to != get.dex;
  if (evolved) {
    get.dex = to;
    form = 0;   // a form belongs to the species it was kept as
  }
  // An evolution keeps the item: it is the creature's line that holds it.
  if (!n.apply(n.applyCtx, at, give, get, form, held, ot)) {
    n.tradeFailed = true;
    return false;
  }
  n.tradeFailed = false;
  n.news.fresh = true;
  n.news.gave = give;
  n.news.got = get;
  n.news.ot = ot;
  n.news.evolvedFrom = evolved ? sent.dex : 0;
  return true;
}

static void hostTryCommit(PvpNet &n) {
  if (!n.isHost || n.state != PVP_LOBBY) return;
  if (!n.confirmed() || !n.peerConfirmed() || !n.peerOtHeld()) return;
  if (!pvApply(n, n.mySlot, n.me.offer, n.peer.offer, n.peer.offerForm, n.peer.offerHeld, n.peer.offerOt)) {
    n.me.confirmFor = 0;   // say so by standing down; the player can try again
    n.sendNow = true;
    return;
  }
  n.tradeId = pvRandom();
  n.tradeHostNonce = n.me.offerNonce;
  n.tradeGuestNonce = n.peer.offerNonce;
  n.tradeAcked = false;
  n.me.offerNonce = 0;
  n.me.confirmFor = 0;
  n.me.offer = PartyMon();
  n.me.offerHeld = 0;
  n.me.offerOt = TrainerCard();
  n.peer.offerNonce = 0;   // spent: a late repeat of it is ignored below
  n.peer.confirmFor = 0;
  n.sendNow = true;
}

bool PvpNet::confirm() {
  if (state != PVP_LOBBY || !me.offerNonce || !peer.offerNonce) return false;
  if (!peerOtHeld()) return false;   // never a creature without its original trainer
  me.confirmFor = peer.offerNonce;
  if (!isHost) {
    // Kept until the host commits it or this phone confirms another pair: the
    // host may commit in the instant after a withdrawal, and then it must
    // still happen here (fork_pvp.h).
    pendOk = true;
    pendMine = me.offerNonce;
    pendTheirs = peer.offerNonce;
    pendSlot = mySlot;
    pendGive = me.offer;
    pendGet = peer.offer;
    pendGetForm = peer.offerForm;
    pendGetHeld = peer.offerHeld;
    pendGetOt = peer.offerOt;
  }
  sendNow = true;
  hostTryCommit(*this);
  return true;
}

bool PvpNet::canStart() const {
  return isHost && state == PVP_LOBBY && me.teamN && peer.teamN && !peer.busy &&
         !me.offerNonce && !peer.offerNonce;
}

bool PvpNet::start() {
  if (!canStart()) return false;
  if (++battleNo == 0) battleNo = 1;
  battleDue = true;
  sendNow = true;
  return true;
}

void PvpNet::onPacket(const uint8_t *buf, uint8_t len) {
  if (len < PVP_HDR || buf[1] != len - PVP_HDR) return;
  if (state != PVP_WAITING && state != PVP_LOBBY) return;
  const uint8_t type = buf[0];
  const uint8_t *b = buf + PVP_HDR;
  if (type == PV_BYE) {
    if (heard) state = PVP_LOST;
    return;
  }
  if (type == PV_OT) {
    // Only from the phone already in the room, and kept whatever order it
    // arrives in: peerOtHeld() pairs it with the STATE naming the same nonce.
    if (!heard || buf[1] != OB_LEN) return;
    TrainerCard c;
    const uint32_t nonce = rd32(b + OB_NONCE);
    if (!nonce || !cardDecode(b + OB_CARD, CARD_WIRE_LEN, c) || !c.valid()) return;
    peer.offerOt = c;
    peer.otFor = nonce;
    return;
  }
  if (type != PV_STATE || buf[1] != SB_LEN) return;
  const uint16_t tag = (uint16_t)(b[SB_BUILD] | (b[SB_BUILD + 1] << 8));
  if (b[SB_PROTO] != PVP_PROTO || tag != pvpBuildTag()) {
    state = PVP_REFUSED;
    return;
  }
  const bool fromHost = (b[SB_FLAGS] & 1) != 0;
  if (fromHost == isHost) return;   // two hosts or two guests: not our room
  const uint32_t who = rd32(b + SB_PLAYER);
  if (heard && who != peerPlayer) return;   // somebody else's phone on our address
  sawRx = true;
  if (!heard) {
    heard = true;
    peerPlayer = who;
    state = PVP_LOBBY;
    sendNow = true;
    // A guest arriving in a room takes the start count as it finds it, so an
    // old fight is never started again.
    if (!isHost) battleNo = b[SB_BATTLE];
  }
  memcpy(peer.name, b + SB_NAME, PVP_NAME_LEN);
  peer.name[PVP_NAME_LEN - 1] = 0;
  peer.teamN = b[SB_TEAM] > TRAINER_TEAM_MAX ? TRAINER_TEAM_MAX : b[SB_TEAM];
  peer.busy = (b[SB_FLAGS] & 2) != 0;
  {
    TrainerCard c;
    // A card is the SENDER's own, so it must carry the id this room locked
    // onto; one naming anybody else could pose as them (in the card book, and
    // later as a friend). The raid and the visit refuse it the same way.
    if (cardDecode(b + SB_CARD, CARD_WIRE_LEN, c) && (!c.valid() || c.tid == who))
      peer.card = c;
  }
  peer.confirmFor = rd32(b + SB_CONFIRM);
  uint32_t nonce = rd32(b + SB_OFFER);
  PartyMon m;
  if (nonce) {
    memcpy(&m, b + SB_MON, sizeof(PartyMon));
    if (!sanitizeMon(m)) nonce = 0;
  }
  // The host ignores a repeat of an offer it already traded for.
  if (isHost && nonce && nonce == tradeGuestNonce) nonce = 0;
  // An item this build does not know arrives as nothing held.
  const uint8_t held = nonce && b[SB_HELD] < HELD_COUNT ? b[SB_HELD] : 0;
  if (nonce != peer.offerNonce || (nonce && memcmp(&m, &peer.offer, sizeof(m))) ||
      held != peer.offerHeld) {
    peer.offerNonce = nonce;
    peer.offer = nonce ? m : PartyMon();
    peer.offerForm = nonce ? b[SB_FORM] : 0;
    peer.offerHeld = held;
  }
  // My acceptance was for the pair on screen; a new offer voids it.
  if (me.confirmFor && me.confirmFor != peer.offerNonce) { me.confirmFor = 0; sendNow = true; }

  const uint32_t trade = rd32(b + SB_TRADE);
  if (isHost) {
    if (!tradeAcked && trade == tradeId) tradeAcked = true;
    hostTryCommit(*this);
    return;
  }
  // --- guest: follow the host ---
  if (b[SB_BATTLE] != battleNo) {
    battleNo = b[SB_BATTLE];
    battleDue = true;
  }
  const uint32_t tHost = rd32(b + SB_THOST), tGuest = rd32(b + SB_TGUEST);
  if (trade && trade != tradeId && pendOk && tGuest == pendMine && tHost == pendTheirs) {
    if (pvApply(*this, pendSlot, pendGive, pendGet, pendGetForm, pendGetHeld, pendGetOt)) {
      tradeId = trade;
      pendOk = false;
      if (me.offerNonce == pendMine) {
        me.offerNonce = 0;
        me.offer = PartyMon();
        me.offerOt = TrainerCard();
      }
      me.confirmFor = 0;
      sendNow = true;
    }
  }
}

void PvpNet::tick(uint32_t now, bool targeted) {
  if (state != PVP_WAITING && state != PVP_LOBBY) return;
  if (!armed) { armed = true; lastRx = now; txAt = now; }
  if (sawRx) { sawRx = false; lastRx = now; }
  if (state == PVP_WAITING) {
    // Nobody has been invited yet, so nobody is late: a host waits as long as
    // its player does, and so does a guest still choosing (phone_net.h).
    if (isHost || !targeted) { lastRx = now; return; }
    if (now - lastRx > PVP_JOIN_TIMEOUT_MS) { state = PVP_LOST; return; }
  } else if (now - lastRx > PVP_TIMEOUT_MS) {
    state = PVP_LOST;
    return;
  }
  const uint32_t every = PVP_RESEND_MS + (uint32_t)((resendSeq * 37u) % PVP_JITTER_MS);
  if (sendNow || now - txAt >= every) sendState(*this, now);
}

// --- the game's side ----------------------------------------------------------

PvpNet gPvp;
static bool gPvpSock = false;

bool forkPvpOn() {
  return forkFeatures() && gForkHost.pvpBegin && gForkHost.netRole;
}

bool forkPvpActive() { return gPvpSock; }

void forkPvpStop(Link &lan) {
  if (lan.live()) lan.sendBye();
  lan.state = LINK_OFF;
  gPvp.leave();
  if (gPvpSock && gForkHost.pvpEnd) gForkHost.pvpEnd();
  gPvpSock = false;
  gPvp.reset();
}

static bool pvpOpen(Link &lan, bool host, const char *name) {
  forkPvpStop(lan);
  gForkNetFail = NETFAIL_SOCKET;
  if (!forkPvpOn()) return false;
  if (gRaid.state != RNET_OFF) {   // an adventure holds the port
    gForkNetFail = NETFAIL_ADVENTURE;
    return false;
  }
  if (forkVisitIsOpen()) { gForkNetFail = NETFAIL_VISIT; return false; }   // Town phase 9
  gForkHost.netRole(host, name ? name : "", FORK_NET_LINK);
  lan.state = LINK_OFF;   // the Link waits for a fight; the room owns the socket
  if (!gForkHost.pvpBegin(&lan, &gPvp)) {
    if (gForkHost.pvpEnd) gForkHost.pvpEnd();   // stop advertising or looking
    return false;
  }
  gForkNetFail = NETFAIL_NONE;
  gPvpSock = true;
  return true;
}

bool forkPvpHost(Link &lan, const char *name) {
  if (!pvpOpen(lan, true, name)) return false;
  gPvp.host(forkRaidPlayer(), name);
  return true;
}

bool forkPvpBrowse(Link &lan, const char *name) {
  if (!pvpOpen(lan, false, name)) return false;
  gPvp.join(forkRaidPlayer(), name);
  return true;
}

void forkPvpPoll(Link &lan, uint32_t now) {
  if (!gPvpSock) return;
  // During a fight the sketch's loop drains the socket for the Link (and this
  // room's packets with it); between fights nobody else does.
  if (!lan.live() && gForkHost.pvpPoll) gForkHost.pvpPoll();
  gPvp.tick(now, gForkHost.netTargeted && gForkHost.netTargeted());
}
