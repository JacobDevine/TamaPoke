#pragma once
#include <stdint.h>
#include "link.h"        // the resend and timeout constants, shared with the link and the raid
#include "fork_card.h"   // TrainerCard: who is visiting

// ANDROID FORK: LIVE VISITS (android/TOWN_PLAN.md, phase 9). Two friends on
// the same Wi-Fi meet in the park: both pets on both phones, a ball either
// player can throw that either pet may fetch, and gifts -- a cafe treat bought
// for the friend's pet, which eats it by ITS OWN taste, on ITS OWN phone.
//
// THERE IS NO HOST. Both phones tap VISIT on their friend list; each then
// listens on NET_PORT, advertises itself and looks for the other. Either one
// may call the other (from the list of friends found nearby, or by typing an
// address), and if both call at once they simply meet. Nothing in a visit
// needs one phone to decide for both: every stat that moves is the moving
// pet's own, changed on its own phone by its own rules and caps.
//
// The same rules as link.cpp and the raid, for the same network:
//
//   1. ABSOLUTE STATE. Each side sends its whole view every LINK_RESEND_MS
//      and at once on a change: its card, whether its pet can play, its
//      latest throw, its gift on offer, and the gift it last ate. A lost
//      packet costs a delay, never a wrong park.
//   2. EVERY EVENT IS NUMBERED, in the sender's session. A throw and a gift
//      each carry a sequence number, and only a NEWER one counts, so neither
//      a resent state nor one overtaken by a later packet ever throws twice
//      or feeds twice. A gift is
//      repeated until the friend's state says it was eaten, and the giver
//      pays then, once -- the price is never taken for a gift that did not
//      arrive. (If the friend vanishes in the instant between eating and
//      saying so, the treat was free: the failure favours the players.)
//   3. EVERY WAIT HAS A DEADLINE. A call nobody answers ends after
//      LINK_PAIR_TIMEOUT_MS; silence during a visit ends it after
//      LINK_BATTLE_TIMEOUT_MS. A phone that is only looking waits as long as
//      its player does.
//
// NOTHING READ IS TRUSTED. The card goes through cardDecode(); a throw is
// clamped into the park; a gift's flavour must be one of the five; a reaction
// is clamped to the three the cafe has. Only a FRIEND is let in -- a trainer
// on this phone's list -- unless this phone called them (it chose them).
//
// Packets are [type][len][payload], link.cpp's frame. The types are not the
// link's (1..8), the raid's (0x51..) or the link room's (0x61..), so one can
// never parse as another. The protocol number and the player id sit at fixed
// offsets in every version, so a phone can always tell an old friend why it
// cannot meet them.

#define VISIT_PROTO 1          // bump on ANY wire change; a mismatch is refused
#define VISIT_HDR 2
#define VISIT_RESEND_MS LINK_RESEND_MS
#define VISIT_JITTER_MS LINK_JITTER_MS
#define VISIT_CALL_TIMEOUT_MS LINK_PAIR_TIMEOUT_MS
#define VISIT_TIMEOUT_MS LINK_BATTLE_TIMEOUT_MS
#define VISIT_X_MAX 1000       // a throw's spot across the park, per mille of its width
#define VISIT_Y_MAX 40         // ...and how far below the grass line it lands, in pixels
// The NSD name a visiting phone advertises: "V-" and its trainer id in hex.
#define VISIT_NAME_LEN 11

enum VisitMsg : uint8_t {
  VS_STATE = 0x71,   // either way: my whole view of the visit
  VS_BYE,            // either way: going home
};

enum VisitState : uint8_t {
  VISIT_OFF = 0,
  VISIT_LOOKING,     // the socket is open: waiting to be called, or to call
  VISIT_CALLING,     // called a friend, waiting for an answer
  VISIT_ON,          // both pets in the park
  VISIT_REFUSED,     // another protocol or other tables: update both phones
  VISIT_LOST,        // no answer, the friend went quiet, or went home
};

// Who a throw is for: the thrower's own pet, or the other one.
enum : uint8_t { VISIT_FETCH_THROWER = 0, VISIT_FETCH_OTHER = 1 };
// A gift's reaction (the cafe's TOWN_LIKE / TOWN_MEH / TOWN_DISLIKE), or that
// the pet could not eat it now (asleep, say): then it is not paid for.
#define VISIT_GIFT_REFUSED 0xFF

struct VisitThrow {
  uint16_t seq = 0;      // 0 = none yet
  uint16_t x = 0;        // per mille of the park's width
  uint8_t y = 0;         // pixels below the grass line, 0..VISIT_Y_MAX
  uint8_t arc = 80;
  uint8_t fetch = VISIT_FETCH_THROWER;
};

struct VisitNet {
  uint8_t state = VISIT_OFF;
  uint32_t player = 0, session = 0;
  uint32_t target = 0;          // the friend called; 0 = whoever answers the typed address
  TrainerCard myCard;           // survives reset(): it is this phone's
  bool myCanPlay = false;

  // the friend, once heard
  uint32_t peerPlayer = 0, peerSession = 0;
  TrainerCard peerCard;
  bool peerCanPlay = false;
  bool peerLeft = false;        // VISIT_LOST because they said goodbye

  // throws: mine as sent, and the friend's latest as seen
  VisitThrow myThrow;
  uint16_t peerThrowSeq = 0;
  bool throwDue = false;        // a new throw of theirs, for the screen to take
  VisitThrow dueThrow;

  // gifts: mine on offer, and the last of theirs this phone ate
  uint32_t giftNonce = 0;       // the sequence number of mine on offer; 0 = nothing
  uint32_t giftCount = 0;       // mine so far this session
  uint8_t giftFlavor = 0;
  uint32_t ateNonce = 0;        // the friend's gift handled last (its sequence number)
  uint8_t ateReaction = 0;
  bool giftDone = false;        // my gift was answered: see giftReaction, for the screen once
  uint8_t giftReaction = 0;
  uint8_t giftDoneFlavor = 0;

  // the clock
  uint32_t lastRx = 0, txAt = 0;
  bool sawRx = false, armed = false, sendNow = false;
  uint8_t resendSeq = 0;

  // The transport, set by whoever owns the socket (phone_net.cpp, a test's bus).
  void (*send)(void *ctx, const uint8_t *buf, uint8_t len) = nullptr;
  void *ctx = nullptr;
  // The game's side, set by forkVisit*() or a test. known(): is this trainer
  // on the friend list. eat(): the friend's gift of `flavor` for THIS phone's
  // pet; returns its reaction, or VISIT_GIFT_REFUSED. paid(): my gift was
  // eaten, with `reaction`: take its price now.
  bool (*known)(void *ctx, uint32_t tid) = nullptr;
  uint8_t (*eat)(void *ctx, uint8_t flavor, const TrainerCard &from) = nullptr;
  void (*paid)(void *ctx, uint8_t flavor, uint8_t reaction) = nullptr;
  void *gameCtx = nullptr;

  // Open for visits: listen, and wait to be called or to call.
  void look(uint32_t player, uint32_t session);
  // Call a friend (`tid`), or whoever answers the address typed (`tid` 0).
  // The transport must already be aimed at them.
  void call(uint32_t tid);
  void leave();          // goodbye
  void reset();          // forget the visit, keep the transport, the hooks and my card

  void onPacket(const uint8_t *buf, uint8_t len);
  void tick(uint32_t now);

  // My side.
  void setCard(const TrainerCard &c);
  void setCanPlay(bool b);
  // A throw of mine, to (x, y) in park units; `fetch` says whose pet runs.
  bool throwBall(uint16_t x, uint8_t y, uint8_t arc, uint8_t fetch);
  // Offer a gift of `flavor` to the friend's pet. False while one is on offer.
  bool gift(uint8_t flavor);
  bool giftPending() const { return giftNonce != 0; }
  // The screen takes the friend's newest throw once.
  bool takeThrow(VisitThrow *out);
  // ...and the answer to my gift once.
  bool takeGiftDone(uint8_t *flavor, uint8_t *reaction);

  bool live() const { return state == VISIT_LOOKING || state == VISIT_CALLING || state == VISIT_ON; }
};

// Everything two builds must agree on to share a park: link.cpp's tag (the
// species table among it) and the flavours a gift can name.
uint16_t visitBuildTag();

// The NSD name for trainer `tid` ("V-0012abcd"), and back. False when `name`
// is not one.
void visitNameFor(uint32_t tid, char out[VISIT_NAME_LEN + 1]);
bool visitNameTid(const char *name, uint32_t *tid);

// --- the game's side: one VisitNet, on the phone's socket ------------------------
//
// The sketch never touches the socket; it calls these and draws from gVisit.
// Nothing here happens without forkFeatures() and the phone's transport, so
// the board never sees it. The socket is shared with the link room and the
// adventures: a visit is refused while either holds it, and they are refused
// while a visit does (gForkNetFail says which).
extern VisitNet gVisit;

bool forkVisitOn();
// VISIT: open the socket and the visit. False with nothing open when there is
// no network or another game holds the socket.
bool forkVisitOpen();
bool forkVisitIsOpen();
void forkVisitStop();               // goodbye, close the socket, forget the visit
// Friends found nearby, by friend-list index: fills out[], returns how many.
uint8_t forkVisitNearby(uint8_t *out, uint8_t max);
// Call friend `i` (a friend-list index) found nearby. False if not found.
bool forkVisitCall(uint8_t i);
// Ask for an address to call (the phone's dialog); the call starts when it arrives.
void forkVisitAskAddress();
// Once a frame on every screen: drains the socket, resends, times out.
void forkVisitPoll(uint32_t now);
