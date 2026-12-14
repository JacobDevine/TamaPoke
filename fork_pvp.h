#pragma once
#include <stdint.h>
#include "link.h"    // the resend and timeout constants, and the Link the battle runs on
#include "party.h"   // PartyMon: what a trade moves
#include "fork_card.h"   // TrainerCard: who is in the room, and who raised what is offered

// The phone's LINK ROOM: battle or trade with one other phone
// (android/FEATURES_PLAN.md, Phase 15). Fork-only: the board keeps upstream's
// LAN screen, where the team is chosen first and the radio pairs after.
//
// It works the way an adventure with other players does (fork_raidnet.h):
// HOST or JOIN first, with nothing chosen; JOIN lists hosts by trainer name;
// once the two phones are connected they share a LOBBY, where each chooses a
// team and the host starts the fight. The lobby is also where trades happen.
//
// THE BATTLE ITSELF IS UPSTREAM'S, UNCHANGED. When the host starts, both phones
// build a Link from the team they chose and pair over the same socket, exactly
// as the LAN screen does, and link.cpp runs the fight. After it the two land
// back in the lobby, still connected, to fight again or trade. This protocol
// only carries what link.cpp has no word for: who is in the room, who has
// chosen a team, the trade, and "start".
//
// The same rules as link.cpp and the raid, for the same radio:
//
//   1. ABSOLUTE STATE. Each side sends its whole view (name, team chosen,
//      offer, confirmation) every LINK_RESEND_MS and at once on a change.
//      A lost packet costs a delay, never a wrong lobby.
//   2. THE HOST DECIDES. It starts the fight and it commits a trade; the guest
//      follows what the host's state says happened.
//   3. Every wait has a deadline: silence for LINK_BATTLE_TIMEOUT_MS ends the
//      room as LOST, and a guest that never hears its host gives up after
//      LINK_PAIR_TIMEOUT_MS.
//
// A TRADE IS ONE-FOR-ONE. Each side offers one banked creature (the party or
// the box -- never the live pet), sees the other's, and confirms THAT PAIR. An
// offer is named by a nonce, so a confirmation is for exactly the two creatures
// on screen: changing either offer voids both confirmations. When the host
// holds both confirmations for the same pair it commits: its own side is
// applied there and then (the received creature takes the given one's slot),
// and its state names the pair as traded. The guest applies its side when it
// sees that. The guest keeps the pair it confirmed even if it withdraws a
// moment later, because the host may already have committed it -- a trade the
// host made must happen on both phones.
//
// What cannot be closed over a radio: if the guest vanishes in the instant
// between the host's commit and the guest hearing of it, the host has traded
// and the guest has not. Two phones cannot both be sure of anything (the two
// generals); the window is one packet, and the host says so on screen only if
// the room is lost with a commit unacknowledged.
//
// TRAINER CARDS (fork_card.h). Each STATE carries the sender's own card, so
// the lobby shows who is there. A creature on offer carries its ORIGINAL
// TRAINER's card in a PV_OT beside every STATE (both will not fit one
// datagram), named by the offer's nonce, so it can never be read as another
// offer's. Nobody may confirm a pair before holding the OT card for the
// creature they would receive: the card is part of what is traded, and a
// creature must never arrive without its history.
//
// Packets are [type][len][payload], link.cpp's frame on link.cpp's socket. The
// types are not link.cpp's (1..8) nor the raid's (0x51..), so one can never
// parse as another; phone_net.cpp routes them by the first byte.

#define PVP_PROTO 3          // bump on ANY wire change; a mismatch is refused (3: the held item)
#define PVP_HDR 2
#define PVP_NAME_LEN 12
#define PVP_RESEND_MS LINK_RESEND_MS
#define PVP_JITTER_MS LINK_JITTER_MS
#define PVP_JOIN_TIMEOUT_MS LINK_PAIR_TIMEOUT_MS
#define PVP_TIMEOUT_MS LINK_BATTLE_TIMEOUT_MS

enum PvpMsg : uint8_t {
  PV_STATE = 0x61,   // either way: my whole view of the room
  PV_BYE,            // either way: leaving on purpose
  PV_OT,             // either way: the original trainer of what I offer
};
#define PV_FIRST PV_STATE
#define PV_LAST PV_OT

enum PvpState : uint8_t {
  PVP_OFF = 0,
  PVP_WAITING,   // host: nobody yet; guest: no host chosen, or not heard yet
  PVP_LOBBY,     // both here
  PVP_REFUSED,   // another protocol or other tables
  PVP_LOST,      // the other side went quiet, or said goodbye
};

// One side of the room, as it was last said.
struct PvpSide {
  char name[PVP_NAME_LEN] = "";
  uint8_t teamN = 0;          // creatures chosen for a fight; 0 = not chosen yet
  bool busy = false;          // in a fight or the team picker: not startable
  uint32_t offerNonce = 0;    // 0 = offering nothing
  uint32_t confirmFor = 0;    // the OTHER side's offer nonce this side accepts
  PartyMon offer;
  uint8_t offerForm = 0;      // a kept form travelling with it (fork_adv.h), or 0
  uint8_t offerHeld = 0;      // the item it holds, travelling with it (fork_held.h), or 0
  TrainerCard card;           // the trainer's own card (tid 0 = none heard yet)
  TrainerCard offerOt;        // the offer's original trainer
  uint32_t otFor = 0;         // the offer nonce offerOt belongs to; 0 = none held
};

// Where a trade happens on this phone: the slot the given creature leaves and
// the received one takes.
struct PvpSlot {
  bool inBox = false;
  uint16_t slot = 0;
};

// What the last trade did here, for the screen to say once.
struct PvpTradeNews {
  bool fresh = false;
  PartyMon gave, got;         // got: as it arrived, after any trade evolution
  TrainerCard ot;             // got's original trainer
  int16_t evolvedFrom = 0;    // the species it was sent as, when it evolved
};

struct PvpNet {
  uint8_t state = PVP_OFF;
  bool isHost = false;
  uint32_t player = 0, peerPlayer = 0;
  PvpSide me, peer;
  PvpSlot mySlot;                 // where my offer lives (only meaningful with an offer)

  // the fight: the host counts starts, a guest follows the count
  uint8_t battleNo = 0;           // host: the last start; guest: the host's last start, as seen
  bool battleDue = false;         // set on a new start, cleared by whoever begins the Link

  // the trade
  uint32_t tradeId = 0;           // host: the last commit; guest: the last one applied
  uint32_t tradeHostNonce = 0, tradeGuestNonce = 0;   // host: the pair it committed
  bool tradeAcked = true;         // host: the guest has said it holds the last commit
  // guest: the pair it confirmed, kept until the host commits it or replaces it
  bool pendOk = false;
  uint32_t pendMine = 0, pendTheirs = 0;
  PvpSlot pendSlot;
  PartyMon pendGive, pendGet;
  uint8_t pendGetForm = 0;
  uint8_t pendGetHeld = 0;
  TrainerCard pendGetOt;
  PvpTradeNews news;
  bool tradeFailed = false;       // the last apply could not be stored

  // the clock
  uint32_t lastRx = 0, txAt = 0;
  bool sawRx = false, armed = false, sendNow = false, heard = false;
  uint8_t resendSeq = 0;

  // The transport: set by whoever owns the socket (phone_net.cpp's link socket,
  // or a test's bus).
  void (*send)(void *ctx, const uint8_t *buf, uint8_t len) = nullptr;
  void *ctx = nullptr;
  // Applies this phone's half of a trade: `give` leaves `at`, `get` (already
  // evolved if it does) takes its place and is stored, with its kept form.
  // False when it could not be stored, and then nothing may have changed.
  // Set by the game (forkPvpGame()) or a test.
  // `getOt` is the received creature's original trainer, `getHeld` the item
  // it holds (fork_held.h; the given creature's goes with it).
  bool (*apply)(void *ctx, const PvpSlot &at, const PartyMon &give, const PartyMon &get,
                uint8_t getForm, uint8_t getHeld, const TrainerCard &getOt) = nullptr;
  void *applyCtx = nullptr;

  void host(uint32_t player, const char *name);
  void join(uint32_t player, const char *name);   // a guest: waits for a host to be chosen
  void leave();          // goodbye
  void reset();          // forget everything but the transport and apply hooks

  void onPacket(const uint8_t *buf, uint8_t len);
  void tick(uint32_t now, bool targeted = true);   // a guest is silent until targeted

  // My side. Each takes effect here at once and is sent.
  void setTeam(uint8_t n);
  void setBusy(bool b);
  void setCard(const TrainerCard &c);  // this phone's card, as shown now
  // `ot`: the creature's original trainer (forkCardOutgoing()).
  // `held`: the item it holds (heldOfMon()), which goes with it.
  bool offer(const PvpSlot &at, const PartyMon &m, uint8_t form, const TrainerCard &ot, uint8_t held = 0);
  void withdraw();
  bool confirm();                      // accept the pair on screen
  bool confirmed() const;              // my acceptance still stands
  bool peerConfirmed() const;          // theirs does, for my current offer
  bool peerOffering() const { return peer.offerNonce != 0; }
  // The OT card for the peer's current offer has arrived: confirming may happen.
  bool peerOtHeld() const { return peer.offerNonce && peer.otFor == peer.offerNonce; }
  // Host: both have chosen a team, neither is busy, and no trade is on the table.
  bool canStart() const;
  bool start();

  bool live() const { return state == PVP_WAITING || state == PVP_LOBBY; }
};

// Everything two builds must agree on to read each other's lobby: link.cpp's
// tag, plus the creature record a trade copies byte for byte.
uint16_t pvpBuildTag();

// A traded creature's evolution, the games' way (fork_trade_evo.h): the species
// it becomes, or its own when it does not evolve by trade (or the target's
// region pack or art is missing, as Eevee's branches are filtered).
int16_t pvpTradeEvolve(int16_t dex);

// --- the game's side: one PvpNet, on the phone's link socket -----------------
//
// The sketch never touches the socket; it calls these and draws from gPvp.
// Nothing here happens without forkFeatures() and the phone's transport, so
// the board's LAN screen stays upstream's.
extern PvpNet gPvp;

bool forkPvpOn();
// HOST / JOIN: open the link socket for `lan` and start the room. False with
// nothing open when there is no network (or an adventure holds the socket).
bool forkPvpHost(Link &lan, const char *name);
bool forkPvpBrowse(Link &lan, const char *name);
void forkPvpStop(Link &lan);   // goodbye, close the socket, forget the room
// Once a frame, on every screen: drains the socket while no fight is running,
// starts the guest's hello once a host is chosen, resends and times out.
void forkPvpPoll(Link &lan, uint32_t now);
// The room is showing on the LAN screen (host waiting, choosing a host, or in
// the lobby): the screen draws the room instead of upstream's buttons.
bool forkPvpActive();
