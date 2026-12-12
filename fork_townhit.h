#pragma once
#include <stdint.h>
// ANDROID FORK: what a tap on the Town can land on (fork_townui.h). A test
// aims with uiTownHit(id, arg, ...), which reads the same table the frame drew.
enum : uint8_t {
  TWH_PLACE = 1,   // a building on the map; arg = TOWN_MART..TOWN_CENTER
  TWH_BACK,        // the back arrow inside a place
  TWH_LEAVE,       // LEAVE inside a place
  TWH_SHOP,        // the Mart's SHOP button (arg 0) and deal card (arg 1): the shop, at Mart prices
  TWH_ORDER,       // the cafe's ORDER button: opens (or closes) the menu
  TWH_TREAT,       // a row of the cafe's menu; arg = FLAVOR_SPICY..FLAVOR_SOUR
  TWH_TRAIN,       // the park's TRAIN button: upstream's training menu, over the park
  TWH_WANDER,      // a wanderer in the park; arg = its slot, 0..TOWN_WANDER_MAX-1
  TWH_CURE,        // the Center's CURE button, shown while the pet is sick
  TWH_STAMPS,      // the stamp count on the map's plate: opens the stamp card
  TWH_STAMP,       // a stamp on the stamp card; arg = 0..TOWN_STAMPS-1
  TWH_STAMPHAT,    // a row's hat on the stamp card; arg = TOWN_MART..TOWN_CENTER
  TWH_FRIENDS,     // the friend count on the map's plate: opens the friend list
  TWH_FRIEND,      // a friend's row on the list; arg = its index in the list (friendAt())
  TWH_VISITOR,     // a friend's pet visiting the park
};
