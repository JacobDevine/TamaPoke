// Phase 15: the link room's protocol (fork_pvp.h). Two phones in one process,
// each a PvpNet with its own pretend party, over a bus that drops, duplicates
// and delays packets on purpose. The trade's apply hook is a fake party of
// four slots per phone, so "exactly once on each side" is counted, not assumed.
//
//   - a host waits as long as its player does; a guest says nothing until a
//     host is chosen, and gives up on one that never answers
//   - the lobby: names, teams, busy, START only when it may, a guest seeing
//     each start once and never an old one
//   - a trade: both offers, both confirmations for THAT pair, then each phone
//     applies its half exactly once -- under loss, duplicates and a guest
//     withdrawing in the instant the host commits
//   - a trade evolution, the refused build, silence and goodbye
//   - trainer cards: each side's card, and the creature's ORIGINAL TRAINER
//     travelling with it -- never confirmable without it, in either order
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_pvp.h"
#include "fork_trade_evo.h"
#include "pet.h"
#include "dex.h"
#include <cstdio>
#include <cstring>
#include <deque>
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

// --- the phones -----------------------------------------------------------------
#define SLOTS 4
struct Phone {
  PvpNet net;
  PartyMon slot[SLOTS];
  uint8_t form[SLOTS] = { 0 };
  uint8_t held[SLOTS] = { 0 };   // the item each arrived holding (fork_held.h)
  int applies = 0;
  bool failApply = false;
  std::deque<std::vector<uint8_t>> inbox;
  bool offline = false;
  TrainerCard card;            // this phone's own card
  TrainerCard lastOt;          // what the last apply was told raised its creature
};
static Phone H, G;   // the host and the guest
static uint32_t gNow = 1000;
static uint32_t gRng = 12345;
static int gDropPct = 0, gDupPct = 0;
static bool gDropOt = false;   // drop every OT card in flight (the state still goes)
static uint32_t rnd(uint32_t n) { gRng = gRng * 1103515245u + 12345u; return (gRng >> 8) % n; }

static void busSend(void *ctx, const uint8_t *b, uint8_t n) {
  Phone *from = (Phone *)ctx;
  Phone *to = from == &H ? &G : &H;
  if (from->offline || to->offline) return;
  if ((int)rnd(100) < gDropPct) return;
  if (gDropOt && b[0] == PV_OT) return;
  to->inbox.emplace_back(b, b + n);
  if ((int)rnd(100) < gDupPct) to->inbox.emplace_back(b, b + n);
}
static bool fakeApply(void *ctx, const PvpSlot &at, const PartyMon &give, const PartyMon &get,
                      uint8_t form, uint8_t held, const TrainerCard &ot) {
  Phone *p = (Phone *)ctx;
  if (p->failApply || at.inBox || at.slot >= SLOTS) return false;
  if (memcmp(&p->slot[at.slot], &give, sizeof(PartyMon))) return false;
  p->slot[at.slot] = get;
  p->form[at.slot] = form;
  p->held[at.slot] = held;
  p->lastOt = ot;
  p->applies++;
  return true;
}
static TrainerCard cardOf(uint32_t tid, const char *name, uint8_t body) {
  TrainerCard c;
  cardDefaultLook(c, body);
  c.tid = tid;
  snprintf(c.name, sizeof(c.name), "%s", name);
  snprintf(c.motto, sizeof(c.motto), "MOTTO %u", (unsigned)tid);
  return c;
}
static bool sameCard(const TrainerCard &a, const TrainerCard &b) {
  uint8_t x[CARD_WIRE_LEN], y[CARD_WIRE_LEN];
  cardEncode(a, x); cardEncode(b, y);
  return !memcmp(x, y, sizeof(x));
}
static void wire(Phone &p) {
  p.net.send = busSend; p.net.ctx = &p;
  p.net.apply = fakeApply; p.net.applyCtx = &p;
}
static void deliver(Phone &p) {
  // a little reordering too: now and then the newest packet goes first
  if (p.inbox.size() > 1 && rnd(100) < 10) std::swap(p.inbox.front(), p.inbox.back());
  while (!p.inbox.empty()) {
    std::vector<uint8_t> b = p.inbox.front();
    p.inbox.pop_front();
    p.net.onPacket(b.data(), (uint8_t)b.size());
  }
}
static bool gTargeted = true;
static void step(int frames = 1) {
  for (int i = 0; i < frames; i++) {
    gNow += 50;
    deliver(H); deliver(G);
    H.net.tick(gNow, true);
    G.net.tick(gNow, gTargeted);
  }
}
static PartyMon mon(int16_t dex, uint8_t lvl, uint8_t iv) {
  PartyMon m; m.dex = dex; m.level = lvl;
  m.ivAtk = m.ivDef = m.ivSpe = m.ivHp = iv;
  m.moves[0] = 1;
  return m;
}
static void fill(Phone &p, int16_t base) {
  for (int i = 0; i < SLOTS; i++) { p.slot[i] = mon((int16_t)(base + i), (uint8_t)(10 + i), (uint8_t)(i + 1)); p.form[i] = 0; }
  p.applies = 0;
}
static PvpSlot at(uint16_t s) { PvpSlot r; r.inBox = false; r.slot = s; return r; }
static void connect() {
  H.inbox.clear(); G.inbox.clear();
  H.net.reset(); G.net.reset();
  wire(H); wire(G);
  H.net.host(111, "HOSTY");
  G.net.join(222, "GUESTY");
  H.net.setCard(H.card);
  G.net.setCard(G.card);
  gTargeted = true;
  for (int i = 0; i < 200 && !(H.net.state == PVP_LOBBY && G.net.state == PVP_LOBBY); i++) step();
}
static bool same(const PartyMon &a, const PartyMon &b) { return !memcmp(&a, &b, sizeof(PartyMon)); }

int main() {
  gRegionArt = 0xFFFF;
  wire(H); wire(G);
  H.card = cardOf(111, "HOSTY", 2);
  G.card = cardOf(222, "GUESTY", 5);

  // ---- waiting -------------------------------------------------------------------
  H.net.host(111, "HOSTY");
  G.net.join(222, "GUESTY");
  gTargeted = false;
  G.offline = true;              // the host's packets go nowhere: nobody has reached it
  step(1200);                    // a minute
  ck(H.net.state == PVP_WAITING, "a host waits a minute for a guest and is still waiting");
  ck(G.net.state == PVP_WAITING, "a guest still choosing a host is never timed out");
  G.offline = false;
  gTargeted = true;
  step(1);
  ck(!H.inbox.empty() || H.net.state == PVP_LOBBY, "once a host is chosen the guest speaks");
  for (int i = 0; i < 100 && G.net.state != PVP_LOBBY; i++) step();
  ck(H.net.state == PVP_LOBBY && G.net.state == PVP_LOBBY, "both reach the lobby");
  ck(!strcmp(H.net.peer.name, "GUESTY") && !strcmp(G.net.peer.name, "HOSTY"), "each knows the other's name");

  // a guest whose host never answers
  {
    PvpNet lone; lone.join(5, "LONE");
    lone.tick(0, true);
    lone.tick(PVP_JOIN_TIMEOUT_MS - 100, true);
    ck(lone.state == PVP_WAITING, "a guest waits out the pairing time for its host");
    lone.tick(PVP_JOIN_TIMEOUT_MS + 100, true);
    ck(lone.state == PVP_LOST, "and gives up on a host that never answers");
  }

  // ---- the lobby and START -----------------------------------------------------
  ck(!H.net.canStart(), "no START before either has a team");
  H.net.setTeam(3); step(10);
  ck(!H.net.canStart() && G.net.peer.teamN == 3, "the guest sees the host's team; still no START");
  G.net.setTeam(2); G.net.setBusy(true); step(10);
  ck(H.net.peer.teamN == 2 && !H.net.canStart(), "a guest in the team picker cannot be started");
  ck(!G.net.canStart() && !G.net.start(), "and a guest can never start");
  G.net.setBusy(false); step(10);
  ck(H.net.canStart(), "both teams chosen and nobody busy: START");
  ck(H.net.start() && H.net.battleDue, "the host starts");
  H.net.battleDue = false;
  for (int i = 0; i < 40 && !G.net.battleDue; i++) step();
  ck(G.net.battleDue, "the guest sees the start");
  G.net.battleDue = false;
  step(100);
  ck(!G.net.battleDue, "and sees it once, not on every repeat of the state");
  {
    // a second guest arriving after two starts must not start an old fight
    H.net.start(); H.net.battleDue = false; step(20); G.net.battleDue = false;
    PvpNet late; late.join(333, "LATE");
    uint8_t pkt[256]; uint8_t pn = 0;
    // capture one of the host's states
    H.net.send = [](void *c, const uint8_t *b, uint8_t n) {
      memcpy(((uint8_t *)c), b, n); ((uint8_t *)c)[255] = n;
    };
    H.net.ctx = pkt; H.net.sendNow = true; H.net.tick(gNow += 50, true);
    pn = pkt[255];
    late.onPacket(pkt, pn);
    ck(late.state == PVP_LOBBY && !late.battleDue, "a guest arriving in a room never starts the fight already fought");
    wire(H);
  }

  // ---- a trade -------------------------------------------------------------------
  connect();
  fill(H, 1); fill(G, 100);
  const PartyMon h1 = H.slot[1], g2 = G.slot[2];
  // the host's creature holds LEFTOVERS (1); the guest's an item no build knows
  ck(H.net.offer(at(1), h1, 0, H.card, 1) && G.net.offer(at(2), g2, 0, G.card, 250), "both offer");
  step(10);
  ck(same(H.net.peer.offer, g2) && same(G.net.peer.offer, h1), "each sees the other's offer exactly");
  ck(H.net.confirm(), "the host confirms");
  step(20);
  ck(H.applies == 0 && G.applies == 0, "one confirmation trades nothing");
  ck(G.net.peerConfirmed(), "the guest sees the host's confirmation");
  ck(G.net.confirm(), "the guest confirms");
  step(20);
  ck(H.applies == 1 && G.applies == 1, "both confirmations: each phone applies once");
  ck(same(H.slot[1], g2) && same(G.slot[2], h1), "the creatures changed places, slot for slot");
  ck(G.held[2] == 1, "a held item crosses with its creature");
  ck(H.held[1] == 0, "an item no build knows arrives as nothing held");
  ck(H.net.news.fresh && G.net.news.fresh && same(G.net.news.got, h1) && same(H.net.news.got, g2),
     "both screens get the news of what arrived");
  ck(!H.net.me.offerNonce && !G.net.me.offerNonce, "and both tables are clear");
  step(200);
  ck(H.applies == 1 && G.applies == 1, "ten seconds of repeats apply nothing twice");
  ck(H.net.tradeAcked, "the host knows the guest holds it");

  // a changed offer voids an acceptance
  fill(H, 1); fill(G, 100);
  H.net.offer(at(0), H.slot[0], 0, H.card); G.net.offer(at(0), G.slot[0], 0, G.card); step(10);
  G.net.confirm(); step(10);
  H.net.offer(at(3), H.slot[3], 0, H.card);   // the host changes its mind
  step(10);
  ck(!G.net.confirmed(), "the guest's acceptance is void once the host offers another");
  H.net.confirm(); step(20);
  ck(H.applies == 0 && G.applies == 0, "so the host's confirmation alone trades nothing");
  G.net.confirm(); step(20);
  ck(H.applies == 1 && G.applies == 1 && same(G.slot[0], mon(4, 13, 4)),
     "confirming the new pair trades the new creature");
  H.net.news.fresh = G.net.news.fresh = false;

  // the other race: the host swaps its offer and confirms at once, while the
  // guest's acceptance of the OLD offer is still the last thing it heard
  fill(H, 1); fill(G, 100);
  H.net.offer(at(0), H.slot[0], 0, H.card); G.net.offer(at(0), G.slot[0], 0, G.card); step(10);
  G.net.confirm(); step(10);
  H.net.offer(at(2), H.slot[2], 0, H.card);
  H.net.confirm();
  step(20);
  ck(H.applies == 0 && G.applies == 0,
     "an acceptance of the old offer never trades the new one, even before it is withdrawn");
  H.net.withdraw(); G.net.withdraw(); step(10);

  // the race: the guest withdraws in the instant the host commits
  fill(H, 1); fill(G, 100);
  H.net.offer(at(0), H.slot[0], 0, H.card); G.net.offer(at(1), G.slot[1], 0, G.card); step(10);
  H.net.confirm(); step(10);
  G.net.confirm();
  deliver(H); deliver(G);
  G.net.tick(gNow += 50, true);   // the confirmation goes out...
  G.net.withdraw();               // ...and the guest pulls its offer before hearing back
  deliver(H);                      // the host commits on the confirmation
  step(20);
  ck(H.applies == 1 && G.applies == 1, "a trade the host committed happens on the guest too, even withdrawn");
  ck(same(G.slot[1], mon(1, 10, 1)) && same(H.slot[0], mon(101, 11, 2)), "with the pair that was confirmed");

  // a failed store on the host: nothing happens anywhere
  fill(H, 1); fill(G, 100);
  H.failApply = true;
  H.net.offer(at(0), H.slot[0], 0, H.card); G.net.offer(at(0), G.slot[0], 0, G.card); step(10);
  G.net.confirm(); step(10); H.net.confirm(); step(20);
  ck(H.applies == 0 && G.applies == 0 && H.net.tradeFailed, "a host that cannot store commits nothing");
  ck(!H.net.confirmed(), "and stands down, so the guest is not left waiting on it");
  H.failApply = false;
  H.net.withdraw(); G.net.withdraw(); step(10);

  // ---- under loss -------------------------------------------------------------------
  gDropPct = 30; gDupPct = 10;
  connect();
  ck(H.net.state == PVP_LOBBY && G.net.state == PVP_LOBBY, "with 30% loss and duplicates the two still meet");
  int okRounds = 0;
  for (int r = 0; r < 20; r++) {
    fill(H, (int16_t)(1 + r)); fill(G, (int16_t)(200 + r));
    const uint16_t hs = (uint16_t)(r % SLOTS), gs = (uint16_t)((r + 1) % SLOTS);
    const PartyMon hm = H.slot[hs], gm = G.slot[gs];
    H.net.offer(at(hs), hm, 0, H.card); G.net.offer(at(gs), gm, 0, G.card);
    for (int i = 0; i < 200 && !(H.net.peerOtHeld() && G.net.peerOtHeld() &&
                                 same(H.net.peer.offer, gm) && same(G.net.peer.offer, hm)); i++) step();
    G.net.confirm();
    for (int i = 0; i < 200 && !H.net.peerConfirmed(); i++) step();
    H.net.confirm();
    for (int i = 0; i < 400 && G.applies == 0; i++) step();
    step(100);
    if (H.applies == 1 && G.applies == 1 && same(H.slot[hs], gm) && same(G.slot[gs], hm)) okRounds++;
  }
  ck(okRounds == 20, "20 trades in a row over a lossy channel, each applied exactly once on each side");
  gDropPct = gDupPct = 0;

  // ---- a trade evolution --------------------------------------------------------
  connect();
  fill(H, 1); fill(G, 100);
  H.slot[0] = mon(64, 30, 10);   // KADABRA
  H.net.offer(at(0), H.slot[0], 0, H.card); G.net.offer(at(0), G.slot[0], 0, G.card); step(10);
  H.net.confirm(); G.net.confirm(); step(20);
  ck(G.slot[0].dex == 65, "a traded KADABRA arrives as ALAKAZAM");
  ck(G.net.news.evolvedFrom == 64 && G.net.news.got.dex == 65, "and the news says it evolved");
  ck(H.net.news.got.dex == 100 && H.net.news.evolvedFrom == 0, "the other side's creature arrives as it was");
  ck(pvpTradeEvolve(25) == 25, "a PIKACHU does not evolve by trade");
  bool tableOk = true;
  for (int i = 0; i < TRADE_EVO_COUNT; i++)
    if (DEX_TBL[TRADE_EVOS[i].from].evolvesTo != TRADE_EVOS[i].to) tableOk = false;
  ck(tableOk && TRADE_EVO_COUNT > 10, "every trade evolution is dex.h's own evolution");
  {
    const uint16_t keep = gRegionArt;
    gRegionArt = (uint16_t)(1u << regionOfDex(64));   // KADABRA's pack only: STEELIX is Johto's
    ck(pvpTradeEvolve(95) == 95 && pvpTradeEvolve(64) == 65,
       "without the target's pack it stays as it was (ONIX), with it it evolves (KADABRA)");
    gRegionArt = keep;
  }

  // ---- trainer cards (fork_card.h) ------------------------------------------------
  connect();
  step(10);
  ck(sameCard(H.net.peer.card, G.card) && sameCard(G.net.peer.card, H.card),
     "each phone holds the other's card, exactly");
  {
    TrainerCard g2 = G.card;
    snprintf(g2.motto, sizeof(g2.motto), "NEW MOTTO");
    G.net.setCard(g2);
    step(5);
    ck(sameCard(H.net.peer.card, g2), "a changed card reaches the room at once");
    G.net.setCard(G.card); step(5);
  }
  // the OT travels with the creature: the host offers one raised by somebody else
  fill(H, 1); fill(G, 100);
  {
    const TrainerCard third = cardOf(333, "THIRD", 7);
    H.net.offer(at(0), H.slot[0], 0, third); G.net.offer(at(0), G.slot[0], 0, G.card);
    step(10);
    ck(H.net.peerOtHeld() && G.net.peerOtHeld(), "both hold the OT card of the creature on offer");
    ck(sameCard(G.net.peer.offerOt, third), "the OT is the creature's original trainer, not the sender");
    H.net.confirm(); G.net.confirm(); step(20);
    ck(H.applies == 1 && G.applies == 1, "the trade goes through");
    ck(sameCard(G.lastOt, third) && sameCard(H.lastOt, G.card), "each apply is handed the creature's own OT");
    ck(sameCard(G.net.news.ot, third), "and the news carries it");
  }
  // no OT, no confirmation
  fill(H, 1); fill(G, 100);
  gDropOt = true;
  H.net.offer(at(1), H.slot[1], 0, H.card); G.net.offer(at(1), G.slot[1], 0, G.card);
  step(40);
  ck(H.net.peerOffering() && !H.net.peerOtHeld(), "an offer whose OT card is lost is seen, but not held");
  ck(!H.net.confirm() && !G.net.confirm(), "and neither side may confirm it");
  step(40);
  ck(H.applies == 0 && G.applies == 0, "so nothing trades without its original trainer");
  gDropOt = false;
  step(10);
  ck(H.net.confirm() && G.net.confirm(), "once the card arrives, both may confirm");
  step(20);
  ck(H.applies == 1 && G.applies == 1, "and it trades");
  // an OT arriving BEFORE the state that names its offer still counts
  fill(H, 1); fill(G, 100);
  {
    uint8_t pk[2][256]; uint8_t pn[2] = { 0, 0 }; int k = 0;
    struct Cap { uint8_t (*pk)[256]; uint8_t *pn; int *k; } cap{ pk, pn, &k };
    G.net.send = [](void *c, const uint8_t *b, uint8_t n) {
      Cap *cp = (Cap *)c;
      if (*cp->k < 2) { memcpy(cp->pk[*cp->k], b, n); cp->pn[*cp->k] = n; (*cp->k)++; }
    };
    G.net.ctx = &cap;
    G.net.offer(at(2), G.slot[2], 0, G.card);
    G.net.tick(gNow += 50, true);   // STATE then OT
    ck(k == 2 && pk[0][0] == PV_STATE && pk[1][0] == PV_OT, "an offer goes out as a state and its OT card");
    H.net.onPacket(pk[1], pn[1]);   // the OT first...
    ck(!H.net.peerOtHeld(), "an OT card alone is not an offer");
    H.net.onPacket(pk[0], pn[0]);   // ...then the state
    ck(H.net.peerOtHeld(), "and the state that follows it finds it held");
    wire(G);
    G.net.withdraw(); step(10);
  }
  // a card off the wire is cleaned (fork_card.h rule 2)
  {
    uint8_t raw[2 + 200]; uint8_t n = 0;
    struct Cap2 { uint8_t *b; uint8_t *n; } c2{ raw, &n };
    H.net.send = [](void *c, const uint8_t *b, uint8_t len) {
      Cap2 *cp = (Cap2 *)c;
      if (b[0] == PV_STATE) { memcpy(cp->b, b, len); *cp->n = len; }
    };
    H.net.ctx = &c2; H.net.sendNow = true; H.net.tick(gNow += 50, true);
    wire(H);
    // the card's name sits CARD_WIRE_LEN from the end; poison all of it
    for (int i = n - CARD_WIRE_LEN; i < n; i++) if (i >= n - CARD_WIRE_LEN + 5) raw[i] = 0xFF;
    G.net.onPacket(raw, n);
    bool clean = true;
    for (const char *t : { G.net.peer.card.name, G.net.peer.card.motto })
      for (size_t i = 0; t[i]; i++) if (t[i] < 32 || t[i] > 126) clean = false;
    ck(clean && G.net.peer.card.body < TRAINER_BODIES && G.net.peer.card.title < CARD_TITLES,
       "a hostile card off the wire arrives cleaned and in range");

    // a card naming a different trainer than the phone sending it is refused,
    // and the same packet carrying the sender's own id is taken
    cardEncode(cardOf(333, "FORGED", 1), raw + n - CARD_WIRE_LEN);
    G.net.onPacket(raw, n);
    ck(G.net.peer.card.tid == 111 && strcmp(G.net.peer.card.name, "FORGED"),
       "a card claiming another trainer's id is refused");
    cardEncode(cardOf(111, "FORGED", 1), raw + n - CARD_WIRE_LEN);
    G.net.onPacket(raw, n);
    ck(G.net.peer.card.tid == 111 && !strcmp(G.net.peer.card.name, "FORGED"),
       "and the same card under the sender's own id is taken");
  }

  // ---- refused, silent, goodbye ------------------------------------------------
  {
    connect();
    uint8_t forged[2 + 200]; memset(forged, 0, sizeof(forged));
    // a state from a build with another protocol number
    H.net.send = [](void *c, const uint8_t *b, uint8_t n) { memcpy(c, b, n); ((uint8_t *)c)[201] = n; };
    H.net.ctx = forged; H.net.sendNow = true; H.net.tick(gNow += 50, true);
    forged[2] = PVP_PROTO + 1;
    G.net.onPacket(forged, forged[201]);
    ck(G.net.state == PVP_REFUSED, "another protocol is refused, loudly");
    wire(H);
  }
  connect();
  G.offline = true;
  step(PVP_TIMEOUT_MS / 50 + 20);
  ck(H.net.state == PVP_LOST && G.net.state == PVP_LOST, "a silent room ends as LOST on both phones");
  G.offline = false;
  connect();
  G.net.leave(); step(5);
  ck(H.net.state == PVP_LOST, "a goodbye ends it at once");

  printf("%s\n", bad ? "pvpnet_test FAILED" : "pvpnet_test OK");
  return bad ? 1 : 0;
}
