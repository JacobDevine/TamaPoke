// Phase 15: the link room on the LAN screen, through the real sketch with the
// app's real UDP transport (phone_net.cpp), against a second phone played by
// this test over localhost: its own PvpNet for the room and its own Link for
// the fight, on one socket, as phone_net.cpp routes them.
//
//   - HOST / JOIN come first, with no team; JOIN lists hosts by name
//   - the lobby: the team is chosen on arriving, a guest cannot start, the host
//     starts, both phones pair a Link and the fight opens on its own
//   - after the fight the room is still there (the socket stays open)
//   - a trade through the screens: offer from the list, confirm, and the
//     creature arriving in the slot -- evolved, since it is a KADABRA
//   - back steps out one level at a time, and the last one closes the socket
//   - a silent rival ends the room; OK goes back to HOST / JOIN
//
// TAMA_PVP_SHOTS=<dir> writes each view as a .ppm there, to look at.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "battle.h"
#include "link.h"
#include "fork.h"
#include "fork_pvp.h"
#include "fork_raidnet.h"
#include "fork_i18n.h"
#include "i18n.h"
#include "link_radio.h"
#include "phone_net.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

uint32_t g_seed = 37;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void FakeESP::restart() { exit(0); }

void emuAdvanceMs(uint32_t ms);
void setup();
void loop();
void render();
void onTap(int16_t x, int16_t y);
void lanBack();
const char *pvpStatusText();
uint8_t pvpViewNow();
void uiLanButtonRect(int i, int *x, int *y, int *w, int *h);
void uiLanActionRect(int *x, int *y, int *w, int *h);
bool uiLanHostRect(int i, int *x, int *y, int *w, int *h);
void uiPickButtonRect(bool fight, int *x, int *y, int *w, int *h);
void uiPvpButtonRect(int i, int half, int *x, int *y, int *w, int *h);
void uiPvpLobbyRect(int r, int *x, int *y, int *w, int *h);
void uiPvpOfferRect(int i, int *x, int *y, int *w, int *h);
void uiPvpPickRowRect(int i, int *x, int *y, int *w, int *h);
void uiPvpVsCardRect(int i, int *x, int *y, int *w, int *h);
bool uiPvpVsShowing();
bool uiBackArrowOn();
bool uiBtlPlateRect(uint8_t who, int *x, int *y, int *w, int *h);
const char *uiTcardName();
void pvpBack();
// ANDROID FORK: the box's picker (fork_boxui.h)
bool forkBoxTrading(); int forkBoxCurrent(); bool forkBoxSelected(uint16_t *slot);
void uiFbStripBtn(int i, int *x, int *y, int *w, int *h);
void uiFbCellRect(int v, int *x, int *y, int *w, int *h);
void uiFbArrowRect(int dir, int *x, int *y, int *w, int *h);
extern bool partyOpen, boxOpen;
static bool boxShowing() { return partyOpen && boxOpen; }
extern Pet pet;
extern Party party;
extern Link lan;
extern bool lanOpen, pickOpen, battleOpen, btlLink;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound;

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}
static const int H = 1010;
static const uint16_t PORT = 47493;   // not netlan_test's: suites run at once

static void tapMid(int x, int y, int w, int h) { onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2)); }
static void tapLobby(int r) { int x, y, w, h; uiPvpLobbyRect(r, &x, &y, &w, &h); tapMid(x, y, w, h); }
static void tapBtn(int i, int half) { int x, y, w, h; uiPvpButtonRect(i, half, &x, &y, &w, &h); tapMid(x, y, w, h); }
static bool flushes() { gfx->frameReady = false; render(); return gfx->frameReady; }
static void shot(const char *name) {
  const char *dir = getenv("TAMA_PVP_SHOTS");
  render();
  if (!dir) return;
  char path[256];
  snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
  FILE *f = fopen(path, "wb");
  if (!f) return;
  fprintf(f, "P6\n466 %d\n255\n", H);
  const uint16_t *b = gfx->getFramebuffer();
  for (int i = 0; i < 466 * H; i++) {
    const uint16_t c = b[i];
    const uint8_t px[3] = { (uint8_t)((c >> 11) << 3), (uint8_t)(((c >> 5) & 63) << 2), (uint8_t)((c & 31) << 3) };
    fwrite(px, 1, 3, f);
  }
  fclose(f);
}

// --- the other phone: one socket, a room and a Link -----------------------------
static int gSock = -1;
static sockaddr_in gTo;
static bool gToKnown = false;
static bool gSilent = false;
static PvpNet RP;
static Link RL;
static PartyMon rSlot[2];
static int rApplies = 0;
static void rSendRaw(const uint8_t *b, uint8_t n) {
  if (gToKnown && !gSilent) sendto(gSock, b, n, 0, (sockaddr *)&gTo, sizeof(gTo));
}
static void rSendL(void *, const uint8_t *b, uint8_t n) { rSendRaw(b, n); }
static TrainerCard rOt;   // the OT the rival was handed with what it received
static bool rApply(void *, const PvpSlot &at, const PartyMon &give, const PartyMon &get, uint8_t,
                   uint8_t, const TrainerCard &ot) {
  if (at.slot >= 2 || memcmp(&rSlot[at.slot], &give, sizeof(PartyMon))) return false;
  rSlot[at.slot] = get;
  rOt = ot;
  rApplies++;
  return true;
}
static uint16_t openSock() {
  if (gSock >= 0) close(gSock);
  gSock = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in me; memset(&me, 0, sizeof(me));
  me.sin_family = AF_INET; me.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  bind(gSock, (sockaddr *)&me, sizeof(me));
  fcntl(gSock, F_SETFL, fcntl(gSock, F_GETFL, 0) | O_NONBLOCK);
  socklen_t l = sizeof(me);
  getsockname(gSock, (sockaddr *)&me, &l);
  return ntohs(me.sin_port);
}
static void rDrain() {
  uint8_t buf[512];
  for (;;) {
    sockaddr_in from; socklen_t fl = sizeof(from);
    ssize_t n = recvfrom(gSock, buf, sizeof(buf), 0, (sockaddr *)&from, &fl);
    if (n <= 0) break;
    if (gSilent) continue;
    if (!gToKnown) { gTo = from; gToKnown = true; }   // a host learns its guest
    if (buf[0] >= PV_FIRST && buf[0] <= PV_LAST) RP.onPacket(buf, (uint8_t)n);
    else RL.onPacket(buf, (uint8_t)n);
  }
}
static LinkMon lmon(int16_t dex, const char *nm) {
  LinkMon m; memset(&m, 0, sizeof(m));
  m.dex = dex; m.level = 20; m.maxHp = 60;
  for (int i = 0; i < SI_COUNT; i++) m.base[i] = 40;
  m.moves[0] = 1;
  snprintf(m.name, sizeof(m.name), "%s", nm);
  return m;
}
static uint32_t gNow = 0;
static void rFight(bool host) {   // the other phone answers a start
  if (!RP.battleDue && !host) return;
  RP.battleDue = false;
  RL.begin(host, "RIVAL");
  RL.send = rSendL;
  RL.addMon(lmon(7, "SQUIRT"));
  RL.start();
}
static void step(int frames = 1) {
  for (int i = 0; i < frames; i++) {
    emuAdvanceMs(50); gNow += 50;
    loop();
    usleep(300);
    rDrain();
    if (!RP.isHost) rFight(false);
    RP.tick(gNow, true);
    RL.tick(gNow);
  }
}

// --- the hooks, as android_main.cpp plugs them -------------------------------------
static int gAsked = 0;
static uint8_t hosts(ForkNetHost *out, uint8_t max) {
  NetHost hs[NET_HOSTS_MAX];
  int n = netHosts(hs, max < NET_HOSTS_MAX ? max : NET_HOSTS_MAX);
  for (int i = 0; i < n; i++) {
    snprintf(out[i].name, sizeof(out[i].name), "%s", hs[i].name);
    snprintf(out[i].addr, sizeof(out[i].addr), "%s", hs[i].addr);
  }
  return (uint8_t)n;
}
static void ask(const char *) { gAsked++; }
static bool mine(char *o, uint8_t n) { snprintf(o, n, "10.1.2.3"); return true; }
static void endNet() { netEnd(); }
static void plug() {
  gLinkRadio.begin = netBegin; gLinkRadio.end = endNet;
  gLinkRadio.up = netUp; gLinkRadio.poll = netPoll;
  gForkHost.netRole = netRole; gForkHost.netHosts = hosts;
  gForkHost.netJoin = netJoin; gForkHost.netTargeted = netTargeted;
  gForkHost.netLocked = netLocked; gForkHost.netAskAddress = ask;
  gForkHost.netMyAddress = mine;
  gForkHost.pvpBegin = netPvpBegin; gForkHost.pvpPoll = netPoll; gForkHost.pvpEnd = endNet;
  gForkHost.raidBegin = netRaidBegin; gForkHost.raidPoll = netRaidPoll; gForkHost.raidEnd = endNet;
}
static void rWire() { RP.send = rSendL; RP.ctx = nullptr; RP.apply = rApply; }
static TrainerCard cardOf(uint32_t tid, const char *name, uint8_t body) {
  TrainerCard c;
  cardDefaultLook(c, body);
  c.tid = tid;
  snprintf(c.name, sizeof(c.name), "%s", name);
  return c;
}
extern bool tcardOpen, partyOpen, boxOpen;
extern uint16_t boxDetail;
bool uiSheetOtRect(const PartyMon &m, int *x, int *y, int *w, int *h);
uint32_t monKey(const PartyMon &m);
void uiPvpCardRect(int i, int *x, int *y, int *w, int *h);

int main() {
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  forkSetFeatures(true);
  setup();
  if (pet.awaitingStarter()) pet.chooseStarter(0);
  if (pet.isEgg()) pet.dbgHatchAs(6, false);
  snprintf(pet.trainerName, sizeof(pet.trainerName), "JUNI");
  for (int i = 0; i < 2; i++) {
    PartyMon m; m.dex = 25 + i; m.level = 30;
    m.ivAtk = m.ivDef = m.ivSpe = m.ivHp = 20;
    m.moves[0] = 1;
    party.replaceAt(i, m);
  }
  {
    PartyMon m; m.dex = 1; m.level = 12; m.moves[0] = 1;
    party.box[3] = m;
    party.boxSave();
  }

  // ---- unplugged: upstream's screen ---------------------------------------------
  lanOpen = true; lan.state = LINK_OFF;
  ck(!forkPvpOn(), "with no phone transport there is no room");
  tapMid(0, 0, 1, 1);
  plug();
  netTestPort(PORT);
  ck(forkPvpOn(), "with one, the LAN screen is the room");
  ck(flushes(), "HOST / JOIN flushes the panel");
  shot("pvp_idle");

  // ---- a refusal names its cause, not "no network" ---------------------------------
  // An adventure run holds the shared port: HOST is refused, and says that.
  gRaid.state = RNET_IN;
  { int x, y, w, h; uiLanButtonRect(0, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(!forkPvpActive() && !strcmp(pvpStatusText(), FT(FS_NET_ADV_OPEN)),
     "HOST while an adventure holds the link says so");
  gRaid.state = RNET_OFF;

  // ---- this phone joins ------------------------------------------------------------
  const uint16_t rPort = openSock();
  netHostsClear();
  { int x, y, w, h; uiLanButtonRect(1, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(forkPvpActive() && gPvp.state == PVP_WAITING && !pickOpen,
     "JOIN opens the room at once: no team is asked for first");
  ck(!strcmp(pvpStatusText(), FT(FS_NET_LOOKING)), "and says it is looking");
  // ... and the other way round: the adventure's JOIN, refused while the room is open.
  ck(!forkRaidBrowse("JUNI") && gForkNetFail == NETFAIL_PVP && forkPvpActive(),
     "an adventure JOIN is refused as BATTLE & TRADE's, and the room stays open");
  RP.reset(); rWire();
  RP.host(900, "RIVAL");
  RP.setCard(cardOf(900, "RIVAL", 4));
  gToKnown = false;
  rSlot[0] = PartyMon(); rSlot[0].dex = 64; rSlot[0].level = 33; rSlot[0].moves[0] = 1;   // KADABRA
  rSlot[1] = PartyMon(); rSlot[1].dex = 7; rSlot[1].level = 10; rSlot[1].moves[0] = 1;
  netHostSeen("RIVAL", "127.0.0.1", rPort);
  step(400);   // 20 s
  ck(gPvp.state == PVP_WAITING, "it waits past the pairing timeout while choosing");
  { int x, y, w, h; uiLanActionRect(&x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(gAsked == 1, "TYPE AN ADDRESS asks the phone's dialog");
  shot("pvp_browse");
  { int x, y, w, h; ck(uiLanHostRect(0, &x, &y, &w, &h), "the host has a row"); tapMid(x, y, w, h); }
  for (int i = 0; i < 100 && !(gPvp.state == PVP_LOBBY && RP.state == PVP_LOBBY); i++) step();
  ck(gPvp.state == PVP_LOBBY && RP.state == PVP_LOBBY, "tapping the host joins its room");
  ck(!strcmp(gPvp.peer.name, "RIVAL") && !strcmp(RP.peer.name, "JUNI"), "each phone shows the other's name");
  step(10);
  ck(gPvp.me.teamN > 0 && RP.peer.teamN == gPvp.me.teamN, "arriving chooses the default team, and says so");
  ck(pvpViewNow() == 0 && !strcmp(pvpStatusText(), FT(FS_RAID_WAIT_HOST)), "a guest waits for the host");
  ck(gPvp.peer.card.tid == 900 && !strcmp(gPvp.peer.card.name, "RIVAL"), "the rival's trainer card is here");
  ck(RP.peer.card.tid == forkRaidPlayer() && gPvp.me.card.valid(), "and this phone's card reached the rival");
  shot("pvp_lobby_guest");
  {
    int x, y, w, h; uiPvpCardRect(1, &x, &y, &w, &h); tapMid(x, y, w, h);
    ck(tcardOpen, "tapping the rival's card opens it whole");
    shot("pvp_rival_card");
    onTap(233, 500);
    ck(!tcardOpen && lanOpen && pvpViewNow() == 0, "and a tap closes it, back in the lobby");
  }
  tapLobby(2);
  step(10);
  ck(!lan.live() && !battleOpen, "a guest's bottom row starts nothing");

  // CHOOSE TEAM: the picker, then back to the lobby with the new team
  tapLobby(0);
  ck(pickOpen && !lanOpen, "CHOOSE TEAM opens the team picker");
  step(5);
  ck(RP.peer.busy, "while it is open the host sees this phone as busy");
  { int x, y, w, h; uiPickButtonRect(true, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(lanOpen && !pickOpen && pvpViewNow() == 0, "OK goes back to the lobby, not into a fight");
  ck(!lan.live(), "and opens no Link");
  step(10);
  ck(!RP.peer.busy, "the host sees it ready again");

  // the host starts
  RP.setTeam(1);
  step(5);
  ck(RP.canStart() && RP.start(), "the host may start");
  rFight(true);
  // ---- the VS splash: both cards while the Link pairs ----
  {
    int vsFrames = 0;
    bool readyOnSplash = false;
    for (int i = 0; i < 200 && !battleOpen; i++) {
      step();
      if (!uiPvpVsShowing()) continue;
      vsFrames++;
      if (lan.ready()) readyOnSplash = true;
      if (vsFrames == 2) {
        ck(flushes(), "the splash flushes");
        shot("pvp_vs");
        // both cards, a different trainer on each half
        int x0, y0, w0, h0, x1, y1, w1, h1;
        uiPvpVsCardRect(0, &x0, &y0, &w0, &h0);
        uiPvpVsCardRect(1, &x1, &y1, &w1, &h1);
        ck(y1 + h1 <= y0 && y1 >= gInsetTop && y0 + h0 <= H - gInsetBot,
           "the rival's card above, this phone's below, neither off the panel");
        const uint16_t *fb = gfx->getFramebuffer();
        const uint16_t bg = fb[(H - gInsetBot - 8) * 466 + 4];
        int inside = 0;
        for (int yy = y1 + 10; yy < y1 + h1 - 10; yy += 7)
          for (int xx = x1 + 10; xx < x1 + w1 - 10; xx += 7)
            if (fb[yy * 466 + xx] != bg) inside++;
        ck(inside > 500, "the rival's card is drawn on it");
        pvpBack();
        onTap((int16_t)(x1 + w1 / 2), (int16_t)(y1 + h1 / 2));
        ck(uiPvpVsShowing() && !tcardOpen && lanOpen, "back and taps leave the splash alone");
        ck(!uiBackArrowOn(), "and it draws no back arrow, there being no back");
      }
    }
    ck(vsFrames >= 2500 / 50 - 2, "the splash holds for its time even when pairing is quick");
    ck(readyOnSplash, "and the Link was ready while it still showed");
  }
  ck(battleOpen && btlLink, "both phones pair a Link and the fight opens by itself");
  ck(!uiPvpVsShowing(), "the splash is gone once the fight opens");
  // ---- mid-fight, a plate opens its trainer's card ----
  {
    int x, y, w, h;
    ck(uiBtlPlateRect(1, &x, &y, &w, &h), "the phone's fight has plates");
    tapMid(x, y, w, h);
    ck(tcardOpen && !strcmp(uiTcardName(), "RIVAL"), "tapping the foe's plate opens the rival's card");
    shot("pvp_fight_card");
    onTap(233, 500);
    ck(!tcardOpen && battleOpen, "a tap closes it, back in the fight");
    uiBtlPlateRect(0, &x, &y, &w, &h);
    tapMid(x, y, w, h);
    ck(tcardOpen && !strcmp(uiTcardName(), gPvp.me.card.name), "and your own plate opens your card");
    onTap(233, 500);
  }
  ck(lan.theirsN == 1 && lan.theirs[0].dex == 7 && !lan.isHost, "with the host's team, this phone the guest");
  ck(RL.ready() && RL.theirsN == gPvp.me.teamN, "and the host has this phone's chosen team");
  // the fight ends (a RUN, as battleTap's does)
  extern void btlRun();
  battleOpen = false; btlLink = false; lanOpen = true;
  void lanLeave(); lanLeave();
  step(10);
  ck(forkPvpActive() && netUp() && gPvp.state == PVP_LOBBY, "after the fight the room is still open");
  ck(!lan.live(), "and the fight's Link is closed");

  // ---- a trade through the screens -----------------------------------------------
  tapLobby(1);
  ck(pvpViewNow() == 1, "TRADE opens the trade");
  shot("pvp_trade_empty");
  { int x, y, w, h; uiPvpOfferRect(0, &x, &y, &w, &h); tapMid(x, y, w, h); }
  // On the phone the offer is chosen in the BOX (fork_boxui.h), picking: it
  // opens on the party, and the arrow steps on to BOX 1.
  ck(boxShowing() && forkBoxTrading() && forkBoxCurrent() == -1,
     "tapping my offer opens the box, picking, on the party");
  shot("pvp_pick");
  { int x, y, w, h; uiFbStripBtn(0, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(!gPvp.me.offerNonce && boxShowing(), "OFFER with nothing chosen offers nothing");
  { int x, y, w, h; uiFbArrowRect(1, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(forkBoxCurrent() == 0, "the arrow goes on to BOX 1");
  { int x, y, w, h; uiFbCellRect(3, &x, &y, &w, &h); tapMid(x, y, w, h); }   // the box's BULBASAUR
  { uint16_t sel = 0; ck(forkBoxSelected(&sel) && sel == 3, "tapping it chooses it"); }
  ck(!gPvp.me.offerNonce, "but does not offer it yet");
  { int x, y, w, h; uiFbStripBtn(0, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(pvpViewNow() == 1 && !boxShowing() && lanOpen && gPvp.me.offerNonce && gPvp.me.offer.dex == 1 &&
     gPvp.mySlot.inBox && gPvp.mySlot.slot == 3, "OFFER offers the box's creature and goes back to the trade");
  {
    PvpSlot a; a.inBox = false; a.slot = 0;
    RP.offer(a, rSlot[0], 0, cardOf(777, "PROF", 6));   // raised by somebody else
  }
  for (int i = 0; i < 40 && !gPvp.peerOffering(); i++) step();
  ck(gPvp.peerOffering() && gPvp.peer.offer.dex == 64, "the rival's KADABRA is on screen");
  for (int i = 0; i < 40 && !gPvp.peerOtHeld(); i++) step();
  ck(gPvp.peerOtHeld() && !strcmp(gPvp.peer.offerOt.name, "PROF"), "with its original trainer's card");
  shot("pvp_trade_offers");
  tapBtn(0, -1);
  ck(gPvp.confirmed(), "CONFIRM accepts the pair");
  for (int i = 0; i < 40 && !RP.peerConfirmed(); i++) step();
  RP.confirm();
  for (int i = 0; i < 40 && party.box[3].dex == 1; i++) step();
  ck(party.box[3].dex == 65, "the KADABRA arrives where the BULBASAUR was, as an ALAKAZAM");
  ck(rApplies == 1 && rSlot[0].dex == 1, "and the rival has the BULBASAUR");
  ck(pet.inDex(DEXV_CAUGHT, false, 65), "ALAKAZAM is in the Pokedex");
  {
    TrainerCard ot; uint8_t fl = 0;
    ck(forkCardOtOf(monKey(party.box[3]), 65, ot, &fl, nullptr) && ot.tid == 777 && !(fl & CARD_OT_RETURNED),
       "the card book names PROF as the ALAKAZAM's original trainer, through its evolution");
    ck(rOt.tid == forkRaidPlayer(), "and the rival got this phone's card with the BULBASAUR it raised");
  }
  step(5);
  shot("pvp_trade_done");
  {
    Party reread; reread.begin();
    ck(reread.box[3].dex == 65, "the trade is saved");
  }
  ck(!gPvp.me.offerNonce && !gPvp.peerOffering(), "and the table is clear for another");
  {
    // ORIGIN on the creature's sheet: a chip that opens PROF's card
    const bool wasLan = lanOpen;
    lanOpen = false; partyOpen = true; boxOpen = true; boxDetail = 4;
    while (pet.hasLearnOffer()) pet.declineLearn();   // the pet aged meanwhile; its offer is modal
    int x, y, w, h;
    ck(uiSheetOtRect(party.box[3], &x, &y, &w, &h), "its sheet has an ORIGIN chip");
    shot("pvp_sheet_origin");
    tapMid(x, y, w, h);
    ck(tcardOpen && boxDetail == 4, "tapping it opens the original trainer's card over the sheet");
    shot("pvp_sheet_ot_card");
    onTap(233, 500);
    ck(!tcardOpen && boxDetail == 4, "and a tap goes back to the sheet");
    int other = -1;
    for (uint8_t i = 0; i < PARTY_SLOTS && other < 0; i++) if (!party.slots[i].empty()) other = i;
    ck(other >= 0 && !uiSheetOtRect(party.slots[other], &x, &y, &w, &h),
       "a creature never traded has no chip");
    boxDetail = 0; boxOpen = false; partyOpen = false; lanOpen = wasLan;
  }

  // ---- back, one level at a time --------------------------------------------------
  lanBack();
  ck(pvpViewNow() == 0 && forkPvpActive(), "back from the trade is the lobby");
  lanBack();
  ck(!forkPvpActive() && !netUp() && lanOpen, "back from the lobby leaves the room and frees the socket");
  for (int i = 0; i < 20 && RP.state != PVP_LOST; i++) step();
  ck(RP.state == PVP_LOST, "and the rival is told");
  lanBack();
  ck(!lanOpen, "one more back leaves the screen");

  // ---- this phone hosts ---------------------------------------------------------------
  lanOpen = true;
  { int x, y, w, h; uiLanButtonRect(0, &x, &y, &w, &h); tapMid(x, y, w, h); }
  ck(forkPvpActive() && gPvp.isHost && gPvp.state == PVP_WAITING, "HOST opens a waiting room");
  ck(!strcmp(pvpStatusText(), FT(FS_NET_WAIT_GUEST)), "and says so");
  shot("pvp_host_wait");
  step(600);   // 30 s
  ck(gPvp.state == PVP_WAITING, "a host waits as long as its player does");
  openSock();
  gTo.sin_family = AF_INET; gTo.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  gTo.sin_port = htons(PORT); gToKnown = true; gSilent = false;
  RP.reset(); rWire();
  RP.join(901, "GUESTY");
  for (int i = 0; i < 100 && gPvp.state != PVP_LOBBY; i++) step();
  ck(gPvp.state == PVP_LOBBY && RP.state == PVP_LOBBY, "a guest arrives in the room");
  step(5);
  tapLobby(2);
  step(5);
  ck(!lan.live() && !strcmp(pvpStatusText(), FT(FS_PVP_NEED_TEAMS)), "no BATTLE while the guest has no team");
  RP.setTeam(1);
  step(10);
  shot("pvp_lobby_host");
  tapLobby(2);
  step(1);   // the start is acted on by the next loop, as on the guest
  ck(lan.live() && lan.isHost, "BATTLE begins the host's Link");
  for (int i = 0; i < 200 && !battleOpen; i++) step();
  ck(battleOpen && btlLink && lan.isHost, "and the fight opens on the host");
  battleOpen = false; btlLink = false; lanOpen = true; lanLeave();

  // ---- a silent rival -------------------------------------------------------------------
  gSilent = true;
  step(PVP_TIMEOUT_MS / 50 + 20);
  ck(gPvp.state == PVP_LOST && !strcmp(pvpStatusText(), T(S_LAN_GONE)), "a silent rival ends the room");
  shot("pvp_lost");
  tapBtn(1, -1);
  ck(!forkPvpActive() && !netUp(), "OK closes it");
  ck(flushes(), "and HOST / JOIN draws again");

  close(gSock);
  printf("%s\n", bad ? "pvpscreen_test FAILED" : "pvpscreen_test OK");
  return bad ? 1 : 0;
}
