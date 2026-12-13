#pragma once
#include <stdint.h>
#include <stddef.h>
#include "fork_card.h"

// ANDROID FORK: FRIENDS YOU HAVE MET (android/TOWN_PLAN.md, phase 8). The
// game has no server, so a friend is a SNAPSHOT: whenever the link room or a
// Den raid puts another trainer's card in front of you, that card is kept, with
// the pet they had then (TrainerCard::lead). Nothing is sent in the background;
// meeting them again updates the snapshot.
//
// Their pet comes to visit your park on some days, chosen from the date and
// nothing else, so it needs no network and every screen agrees on who is
// there. Playing with a visitor raises your FRIENDSHIP with its trainer, once
// a day, shown as hearts.
//
// Four rules:
//
//  1. ITS OWN RECORD, `frnA` / `frnB` ("TPFR"), beside the card book on the
//     "tamapoke" namespace. Not the town record: that one is rewritten on
//     every outing, and this one only when a friend is met or played with.
//     Each entry carries its card's size, so a later, longer card still reads.
//  2. NOTHING READ IS TRUSTED. A card is cleaned by cardDecode() whether it
//     came off the wire or out of the save; a visitor whose species cannot be
//     drawn here (no art, or its region's pack is missing) does not visit.
//  3. A FULL LIST DROPS THE FRIEND YOU HAVE DONE LEAST WITH: someone never
//     played with before anyone who has been, and of those the one last seen
//     longest ago. A friend with hearts is never dropped for a stranger while
//     a stranger is on the list. Nobody seen TODAY is dropped: on a full list
//     of today's company a newcomer is turned away instead (friendMeet() -1),
//     or two of them in one raid would replace each other on every frame.
//  4. THE VISITOR IS A PURE FUNCTION of the list and the day (friendVisitor()).
//     Which friend is chosen by rendezvous hashing on their trainer id, so it
//     does not depend on the order of the list or move when a friend is added
//     -- only a friend who would win that day changes the answer.

#define FRIENDS_MAX 24
#define FRIEND_VISIT_PCT 60       // days with a visitor, when one can come
#define FRIEND_POINTS_MAX 999
#define FRIEND_HEARTS 5

struct Friend {
  TrainerCard card;               // their card as last seen (rule 1)
  uint16_t points = 0;            // days played with their pet
  uint16_t meets = 0;             // days you met them
  uint32_t metDay = 0;            // the day you first met
  uint32_t seenDay = 0;           // the day you last met
  uint32_t playDay = 0;           // the day you last played with their pet; 0 = never
  uint32_t liveDay = 0;           // the day you last played together LIVE (phase 9); 0 = never
};

// Hearts, 0..FRIEND_HEARTS, from points: 1, 3, 7, 14 and 30 days of play.
uint8_t friendHearts(uint16_t points);

// The list, in no particular order; friendsOrder() gives the display order.
uint8_t friendsCount();
const Friend *friendAt(uint8_t i);
int16_t friendFind(uint32_t tid);
// Indices, most recently met first (ties: more hearts first). Returns the count.
uint8_t friendsOrder(uint8_t out[FRIENDS_MAX]);

// A trainer's card was in front of you on `day`. `me` is this player's id:
// your own card is never a friend. Adds, or refreshes the snapshot, and saves
// only when something changed. Returns the friend's index, or -1.
int16_t friendMeet(const TrainerCard &c, uint32_t me, uint32_t day);

// The species a friend's pet visits as (its lead, else its first favourite),
// and whether that one is shiny. 0 when it has none.
int16_t friendPet(const Friend &f, bool *shiny = nullptr);
// Can that species visit THIS phone: it has art and its region's pack is in.
bool friendPetCanVisit(int16_t dex);
// Rule 4: who visits the park on `day`, or -1.
int16_t friendVisitor(uint32_t day);

// Played with friend i's pet on `day`: one point, once a day. False (and
// nothing changes) if already played with today, or no such friend.
bool friendPlay(uint8_t i, uint32_t day);
// Played with friend i LIVE on `day` (a visit, fork_visit.h): the friendship
// rises faster than with a snapshot -- FRIEND_LIVE_POINTS for the day, once a
// day, counting a snapshot point already given that day. Returns the points
// added (0 when today's live play was already counted, or no such friend).
#define FRIEND_LIVE_POINTS 2
uint8_t friendPlayLive(uint8_t i, uint32_t day);
bool friendPlayedOn(uint8_t i, uint32_t day);

// The record. Nothing without forkFeatures().
void friendsBegin();
bool friendsSave();
// For tests: the codec without the store, and a reset.
#define FRIENDS_MAGIC 0x52465054u   // "TPFR"
#define FRIENDS_VERSION 1
#define FRIENDS_HDR 4               // u8 count, u8 card size, u8 tail size, 1 reserved
#define FRIEND_TAIL 20              // points, meets, metDay, seenDay, playDay, liveDay
#define FRIEND_TAIL_V1 16           // phase 8's tail, without liveDay: still read
#define FRIENDS_CAP 4096
uint16_t friendsEncode(uint8_t *buf, size_t cap, uint32_t generation);
bool friendsDecode(const uint8_t *buf, uint16_t n);
void friendsClear();
// The serial console's FRIENDS.
void friendsPrint();
