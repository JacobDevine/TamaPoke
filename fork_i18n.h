#pragma once
#include "i18n.h"

// The fork's own UI strings, in the same six languages as STRINGS.
//
// A SEPARATE TABLE ON PURPOSE (fork.h, rule 3). STRINGS is positional and
// upstream appends to it; if we appended too, the next merge would either
// conflict or, worse, merge cleanly with one language row a string short --
// shifting every later string in that language only. Keeping ours here means
// upstream's table and ours can never shift each other.
//
// Same rules as i18n.h, though: append a FStrId, then add its text at the SAME
// index in all six rows of FORK_STRINGS. ASCII only, in every language -- the
// bitmap font has no accents. fork_test checks both.

enum FStrId : uint16_t {   // uint16_t: the fork has passed 255 strings once merged
  FS_NEEDS_BOND,     // evolution is ready apart from bond (Phase 2)
  // The natures, in NATURE_* order (fork.h). natureName() indexes from here.
  FS_NAT_EASYGOING,
  FS_NAT_GLUTTON,
  FS_NAT_PLAYFUL,
  FS_NAT_TIDY,
  FS_NAT_LAZY,
  // Evolution rules (Phase 2): why a ready creature waits, and the card's labels.
  FS_EVO_WAIT_DAY,
  FS_EVO_WAIT_NIGHT,
  FS_EVO_DAY,
  FS_EVO_NIGHT,
  // Sickness, medicine and coins (Phase 3).
  FS_SICK,           // the card's status, after the nature
  FS_FEELS_SICK,     // the header's line while sick (statusMsg())
  FS_MEDICINE,       // the bag row
  FS_BUY_MEDICINE,   // the bag's shop row
  FS_COINS_FMT,      // the bag's purse, "%lu"
  FS_CURED,          // after medicine
  FS_NOT_SICK,       // medicine with nothing to cure
  FS_NO_COINS,       // the shop, short of coins
  FS_BOUGHT,         // the shop, after buying
  FS_GOT_COINS,      // a battle win, "%lu"
  FS_REMIND_SICK,    // the phone's sick reminder
  // Phase 4: the step counter
  FS_STEPS_TITLE,    // the steps page
  FS_STEPS_FMT,      // "%lu STEPS": the milestone rows
  FS_STEPS_TOTAL_FMT,// "TOTAL %lu"
  FS_STEPS_GAIN_FMT, // "JOY +%u  BOND +%u", what today's walk gave
  FS_STEPS_WILD_FMT, // "WILD LUCK %u%%": how much of the walking bonus today has earned
  FS_STEPS_NONE,     // no sensor on this phone
  FS_STEPS_OFF,      // not allowed yet: the tap target
  FS_STEPS_BANNER,   // "%lu STEPS!": a milestone's banner
  FS_BAG_FULL,       // ...when the item did not fit
  FS_RANK_BANNER,    // a new trail rank
  FS_RANK_0,         // the trail ranks, FS_RANK_0 + rank
  FS_RANK_1,
  FS_RANK_2,
  FS_RANK_3,
  FS_RANK_4,
  // Phase 5: expeditions
  FS_EXP_TITLE,      // explore's second tab
  FS_EXP_COAST,      // the sites, FS_EXP_COAST + FORK_EXP_* (forkExpSiteName())
  FS_EXP_VOLCANO,
  FS_EXP_FOREST,
  FS_EXP_MIN_FMT,    // "%u MIN": the length pill
  FS_EXP_SEND,       // the button
  FS_EXP_AWAY,       // the header's line while it is out (statusMsg())
  FS_EXP_BACK_IN_FMT,// "BACK IN %u:%02u"
  FS_EXP_BACK,       // a find's banner (size 3: at most 17 characters)
  FS_EXP_BONUS,      // the walking bonus's banner (17)
  FS_EXP_EARLY,      // called back empty-handed (17)
  FS_EXP_NOTHING,    // ...its second line
  FS_EXP_TIRED,      // why it cannot go
  FS_EXP_ASLEEP,
  FS_EXP_SICKNO,
  FS_EXP_ENERGY_FMT, // "ENERGY -%u": what the trip costs
  FS_EXP_WALK_FMT,   // "WALK %u STEPS: +1": the walking bonus
  FS_REMIND_EXP,     // the phone's "it is back" notification
  FS_EXP_AWAY_BAG,   // the bag, a training item while it is out
  // Phase 7: the pet acting on its own
  FS_SELFMED,        // banner: it took its own medicine (size 3: at most 17)
  FS_SELFCARE_ON,    // the settings switch, on and off
  FS_SELFCARE_OFF,
  // The bubbles, in FORK_SAY_* order from SICK (fork.h section 10). At most 24.
  FS_SAY_SICK,
  FS_SAY_HUNGRY,
  FS_SAY_TIRED,
  FS_SAY_DIRTY,
  FS_SAY_BORED,
  FS_SAY_MESS,
  FS_SAY_MORNING,
  FS_SAY_SELFCARE,
  FS_SAY_WALKED_FMT, // "%lu": yesterday's steps
  // The phone's retire confirm: what retiring EARLY costs, in plain words.
  FS_RETIRE_GONE,    // the creature is not kept anywhere
  FS_RETIRE_LATE,    // the next creature's evolutions wait a day
  // Polish Tier 2 (android/README.md): the settings' haptics switch, and what
  // a tap on a home button says while the creature sleeps (at most 24).
  FS_BUZZ_ON,
  FS_BUZZ_OFF,
  FS_ASLEEP_TAP,
  // Phase 8a: the world from the clock (fork.h section 11).
  // Holiday banner titles, in FORK_HOL_* order from NEWYEAR (at most 17).
  FS_HOL_NEWYEAR, FS_HOL_VALENTINE, FS_HOL_EASTER, FS_HOL_HALLOWEEN,
  FS_HOL_CHRISTMAS, FS_HOL_BIRTHDAY, FS_HOL_HATCHDAY,
  // ...and the creature's greeting bubble, same order (at most 24).
  FS_HOLSAY_NEWYEAR, FS_HOLSAY_VALENTINE, FS_HOLSAY_EASTER, FS_HOLSAY_HALLOWEEN,
  FS_HOLSAY_CHRISTMAS, FS_HOLSAY_BIRTHDAY, FS_HOLSAY_HATCHDAY,
  FS_GIFT_FMT,       // "GIFT: %s", a gift's banner
  // The standby clock's date, short: Sunday first, then January first.
  FS_WD_SUN, FS_WD_MON, FS_WD_TUE, FS_WD_WED, FS_WD_THU, FS_WD_FRI, FS_WD_SAT,
  FS_MON_JAN, FS_MON_FEB, FS_MON_MAR, FS_MON_APR, FS_MON_MAY, FS_MON_JUN,
  FS_MON_JUL, FS_MON_AUG, FS_MON_SEP, FS_MON_OCT, FS_MON_NOV, FS_MON_DEC,
  FS_BDAY_ASK,       // the player card's birthday chip, before one is set
  // The settings' charging row, split in two halves (at most 13 each), and
  // the caption above it.
  FS_SELFCARE_SHORT_ON, FS_SELFCARE_SHORT_OFF, FS_STANDBY_ON, FS_STANDBY_OFF,
  FS_ON_CHARGE,
  // Phase 8b: the weather (fork.h section 12). The settings switch, the
  // language row's right half (at most 13 each).
  FS_WEATHER_ON, FS_WEATHER_OFF,
  // The kinds' names for the standby clock, FORK_WX_* order from CLEAR (at most 7).
  FS_WX_CLEAR, FS_WX_CLOUDY, FS_WX_FOG, FS_WX_RAIN, FS_WX_SNOW, FS_WX_STORM,
  // The bubbles (at most 24): liking it, disliking it, and per kind from CLEAR
  // when it does not mind either way.
  FS_WXSAY_LIKE, FS_WXSAY_DISLIKE,
  FS_WXSAY_CLEAR, FS_WXSAY_CLOUDY, FS_WXSAY_FOG, FS_WXSAY_RAIN, FS_WXSAY_SNOW, FS_WXSAY_STORM,
  // Phase 9: the farm and the album (fork.h section 13).
  FS_FARM_TAB,          // the party screen's second tab (at most 9)
  FS_FARM_COUNT_FMT,    // "%u ON THE FARM", everybody shown (at most 24)
  FS_FARM_SHOWN_FMT,    // "%u OF %u OUT TODAY", a day's turn (at most 24)
  FS_FARM_EMPTY,        // nobody banked yet (at most 24)
  FS_ALBUM_TITLE,       // the medals screen's album pages (at most 9)
  FS_ALBUM_EMPTY,       // (at most 24)
  // The endings, FORK_END_* order from FAREWELL (at most 12).
  FS_END_FAREWELL, FS_END_RETIRED, FS_END_RUNAWAY, FS_END_RELEASED,
  FS_ALBUM_MEDALS_FMT,  // "%u MEDALS" (at most 14)
  // Phase 10: accessories (fork.h section 14).
  FS_ACC_NEW,           // the banner's first line (at most 23)
  FS_WARDROBE,          // the card page's title (at most 16)
  FS_ACC_TAP,           // the page's line with nothing chosen (at most 24)
  FS_ACC_WEARING_FMT,   // "WEARING %s" (at most 24 with the longest name)
  // Names, FORK_ACC_* order from BOW (at most 16), then how to get each (at most 24).
  FS_ACC_BOW, FS_ACC_FLOWER, FS_ACC_CAP, FS_ACC_WITCH, FS_ACC_TOPHAT, FS_ACC_CROWN,
  FS_ACC_GOGGLES, FS_ACC_SANTA,
  FS_ACCHINT_BOW, FS_ACCHINT_FLOWER, FS_ACCHINT_CAP, FS_ACCHINT_WITCH, FS_ACCHINT_TOPHAT,
  FS_ACCHINT_CROWN, FS_ACCHINT_GOGGLES, FS_ACCHINT_SANTA,
  // Phase 12c: adventures (fork_adv.h). Explore's third tab and its run.
  FS_ADV_TITLE,         // the tab (shrinks to fit a third of the bar)
  FS_ADV_EASY, FS_ADV_NORMAL, FS_ADV_HARD,   // RAID_* order
  FS_ADV_START,
  FS_ADV_FREE,          // the day's free run is still there
  FS_ADV_COST_FMT,      // "%u COINS (YOU HAVE %lu)"
  FS_ADV_BLURB1, FS_ADV_BLURB2,
  FS_ADV_LOAN, FS_ADV_DOOR,
  FS_ADV_STAGE_FMT,     // "STAGE %u/%u"
  FS_ADV_BOSS,
  FS_ADV_CAUGHT_FMT,    // "CAUGHT %s!"
  FS_ADV_SWAP, FS_ADV_STAY,
  FS_ADV_KEEP, FS_ADV_NONE, FS_ADV_DONE,
  FS_ADV_WON, FS_ADV_LOST,
  FS_ADV_GIVEUP, FS_ADV_SURE,
  // The fight's narration (at most 35 with a name filled in).
  FS_ADV_BECAME_FMT,    // "%s became %s!" -- the name, then the form's label
  FS_ADV_REVIVED_FMT, FS_ADV_HURT_FMT,
  FS_ADV_SHIELDS_HIT_FMT,   // "Shields -%u"
  FS_ADV_STAGGER, FS_ADV_SHIELDS_UP, FS_ADV_HEART,
  FS_ADV_KEPT_FMT,      // after the keep, "%s JOINED YOU!"
  // Phone to phone (plan step 12e): the LAN screen's host list and address.
  FS_NET_LOOKING, FS_NET_NONE,
  FS_NET_TYPE,          // the button, and the address dialog's title
  FS_NET_ADDR_FMT,      // "ADDRESS %s", under a waiting host's status
  FS_NET_WAIT_GUEST,
  // Adventures with other players (plan step 12e part 3).
  FS_RAID_FRIENDS, FS_RAID_HOST, FS_RAID_JOIN,
  FS_RAID_FIND,         // the host list's title
  FS_RAID_JOINING,
  FS_RAID_WAIT,         // this phone has chosen; somebody else has not
  FS_RAID_WAIT_HOST,    // a guest's lobby, until the host starts
  FS_RAID_AI, FS_RAID_YOU,   // whose seat: a companion, or this phone's
  FS_RAID_AWAY,         // a guest's run with no host to talk to
  FS_RAID_REJOIN,
  FS_RAID_NO_NET,
  // Why a host said no (RNR_*), or never answered.
  FS_RAID_R_VERSION, FS_RAID_R_FULL, FS_RAID_R_STARTED, FS_RAID_R_GONE, FS_RAID_R_SILENT,
  FS_RAID_OK,
  FS_ADV_ENDED,         // the KEEP's heading after a GIVE UP (yours or the host's)
  // Phase 11: card frames (fork.h section 16).
  FS_FRAME_NEW,         // the banner's first line (at most 23)
  FS_FRAME,             // the player card chip's label (at most 10)
  // Names, FORK_FRAME_* order from NONE (at most 12).
  FS_FRAME_NONE, FS_FRAME_BRONZE, FS_FRAME_SILVER, FS_FRAME_GOLD, FS_FRAME_CRYSTAL,
  FS_FRAME_MASTER,
  FS_FRAME_NEXT_FMT,    // "NEXT AT %u", the next frame's Pokedex count (at most 20)
  // Phase 11: the scrub (section 17).
  FS_SCRUB_SAY,         // the pet screen's status line while scrubbing (at most 24)
  // Phase 11: the help (section 18).
  FS_HELP,              // the menu's button (at most 10)
  FS_HELP_GESTURES,     // the first page's title (at most 16)
  // FORK_HELP_PAGES pages of FORK_HELP_LINES lines (each at most 30), page by
  // page: the gestures, then the tiles in axis order.
  FS_HELP_0_0, FS_HELP_0_1, FS_HELP_0_2, FS_HELP_0_3, FS_HELP_0_4,
  FS_HELP_1_0, FS_HELP_1_1, FS_HELP_1_2, FS_HELP_1_3, FS_HELP_1_4,
  FS_HELP_2_0, FS_HELP_2_1, FS_HELP_2_2, FS_HELP_2_3, FS_HELP_2_4,
  FS_HELP_3_0, FS_HELP_3_1, FS_HELP_3_2, FS_HELP_3_3, FS_HELP_3_4,
  FS_HELP_4_0, FS_HELP_4_1, FS_HELP_4_2, FS_HELP_4_3, FS_HELP_4_4,
  FS_HELP_5_0, FS_HELP_5_1, FS_HELP_5_2, FS_HELP_5_3, FS_HELP_5_4,
  FS_HELP_6_0, FS_HELP_6_1, FS_HELP_6_2, FS_HELP_6_3, FS_HELP_6_4,
  FS_HELP_7_0, FS_HELP_7_1, FS_HELP_7_2, FS_HELP_7_3, FS_HELP_7_4,
  // The type ritual (fork_ritual.h, section 19) and its charms (section 14).
  FS_ACC_CHARM_FMT,     // "%s CHARM", a type name in it (at most 16 filled)
  FS_ACCHINT_CHARM,     // how a charm is earned (at most 24)
  FS_CHARMS,            // the charms page's title (at most 16)
  FS_RIT_DONE,          // the banner's first line (at most 23)
  FS_RIT_GLOW,          // ...and its second (at most 23)
  FS_RIT_STREAK_FMT,    // "STREAK: %u DAYS!", a gift's banner (at most 23 filled)
  FS_RIT_TIMEOUT,       // the time ran out (at most 23)
  FS_RIT_AGAIN,         // ...it can be tried again (at most 23)
  FS_RIT_CARD_FMT,      // "STREAK %u  BEST %u" on the charms page (at most 24 filled)
  FS_RIT_DONE_TODAY,    // the charms page: done today (at most 24)
  FS_RIT_TODO,          // ...not yet (at most 24)
  // The rituals' names, PkType order (at most 16), then what each asks (at most 24).
  FS_RIT_NAME_0, FS_RIT_NAME_1, FS_RIT_NAME_2, FS_RIT_NAME_3, FS_RIT_NAME_4, FS_RIT_NAME_5,
  FS_RIT_NAME_6, FS_RIT_NAME_7, FS_RIT_NAME_8, FS_RIT_NAME_9, FS_RIT_NAME_10, FS_RIT_NAME_11,
  FS_RIT_NAME_12, FS_RIT_NAME_13, FS_RIT_NAME_14, FS_RIT_NAME_15, FS_RIT_NAME_16, FS_RIT_NAME_17,
  FS_RIT_SAY_0, FS_RIT_SAY_1, FS_RIT_SAY_2, FS_RIT_SAY_3, FS_RIT_SAY_4, FS_RIT_SAY_5,
  FS_RIT_SAY_6, FS_RIT_SAY_7, FS_RIT_SAY_8, FS_RIT_SAY_9, FS_RIT_SAY_10, FS_RIT_SAY_11,
  FS_RIT_SAY_12, FS_RIT_SAY_13, FS_RIT_SAY_14, FS_RIT_SAY_15, FS_RIT_SAY_16, FS_RIT_SAY_17,
  // fork.h section 21: mythicals
  FS_MYTH_MET,          // battle narration after "a wild X appeared"
  FS_MYTH_HINT_REGION,  // the Pokedex, an unearned mythical: "%s" is the region
  FS_MYTH_HINT_ALL,     // ...ARCEUS: the whole dex
  FS_MYTH_HINT_ROAM,    // ...earned, not yet caught
  FS_MYTH_HINT_RAID,    // ...one only a Hard adventure boss gives
  FS_MYTH_HINT_NIGHT,   // ...DARKRAI: only in the night window
  FS_MYTH_HINT_RITUAL,  // ...a type's ritual run: type, days, of days
  FS_MYTH_HINT_STEPS,   // ...a step total: walked, of
  FS_MYTH_HINT_EVOLVE,  // ...MELMETAL: "%s" is what evolves into it
  FS_MYTH_HINT_CHAMP,   // ...a region's Champion on Hard: "%s" is the region
  FS_MYTH_HINT_COOP,    // ...an adventure won with another player
  FS_MYTH_HINT_COOP_HARD, // ...a Hard one
  FS_MYTH_HINT_EGG,     // ...PHIONE: "%s" is the creature whose farewell brings the egg
  FS_EVO_WAIT_WALK,     // section 5: the level is there, the walk is not
  FS_EVO_STEPS_FMT,     // the card's condition: walked, of
  // The phone's tabbed creature card (android/REDESIGN_PLAN.md step 1). The four
  // tab names are at most 8 characters: four share a 466 px row at size 2.
  FS_CARD_TAB_STATS, FS_CARD_TAB_MOVES, FS_CARD_TAB_GROWTH, FS_CARD_TAB_STYLE,
  FS_CARD_RENAME,       // the header's button (at most 10)
  FS_CARD_NATURAL,      // the stat bars' key: the part from the IVs and level (at most 10)
  FS_CARD_TRAINED,      // ...and the part from training (at most 10)
  FS_CARD_POTENTIAL,    // ...and what the stars mean (at most 10)
  FS_CARD_STREAK,       // a fact tile's label (at most 9)
  FS_CARD_AGE,          // ...its age, in real days (at most 9)
  FS_CARD_DAYS_FMT,     // "%lu DAYS" (at most 12 filled)
  FS_CARD_BEST_FMT,     // "BEST %u", under the streak (at most 12 filled)
  FS_CARD_NEXT_LVL,     // the growth tab's first box (at most 16)
  // The phone's menu (REDESIGN_PLAN.md step 2). Wrapped to the menu's width.
  FS_MENU_SWIPE_UP,     // under the card shortcut: the gesture that does the same (at most 26)
  FS_MENU_RET_FREE,     // above RETIRE when it is free: the creature is banked
  FS_MENU_RET_EARLY,    // ...when it is early: gone for good, and the next one waits a day
  // The phone's five tabs (REDESIGN_PLAN.md step 4): the second pill of the
  // two merged tabs. At most 12, two share a 466 px row at size 2.
  FS_SUB_MEDALS,        // Trainer tab: the medals screen
  FS_SUB_WILD,          // Explore tab: explore / expedition / adventure, beside GYMS
  // The home buttons' labels (REDESIGN_PLAN.md step 5), inside an 88 px tile at
  // size 2: at most 6 or 7 characters, fivetab_test measures them. The light
  // button says what a tap will do: SLEEP while awake, WAKE asleep.
  FS_BTN_FEED, FS_BTN_SLEEP, FS_BTN_WAKE, FS_BTN_BATH, FS_BTN_TRAIN,
  // Above the phone's battle grid (REDESIGN_PLAN.md step 6): "%s" is the
  // creature out, up to 11 characters; the whole line fits 426 px at size 2.
  FS_BTL_PROMPT,
  // The phone's party list (REDESIGN_PLAN.md step 7), on its first empty row:
  // the count of free slots ("%u"), then what fills them. The second line is
  // drawn at size 2 when it fits the 422 px row, size 1 when not.
  FS_PARTY_FREE, FS_PARTY_FREE_WHY,
  // The trainer card's badge case (REDESIGN_PLAN.md step 8). NEXT sits inside
  // the next leader's empty 52 px disc in the tiny font: at most 5 letters.
  // The key under the case explains the gold ring, at size 2 when it fits the
  // 418 px case, size 1 when not.
  FS_BADGE_NEXT, FS_BADGE_HARD_KEY,
  // The phone's FRAME RATE row in settings (REDESIGN_PLAN.md part 10d): the
  // caption above it and the line under it, both in the size-1 font across a
  // 380 px row (at most 63 characters); AUTO sits in a segment a third of the
  // row wide, at size 2 (at most 9). The 60 and 120 beside it are numbers.
  FS_FPS_LABEL, FS_FPS_AUTO, FS_FPS_NOTE,
  // The adventure's doors on a phone (REDESIGN_PLAN.md part 12c): under each
  // door, how many of the team its type hits super-effectively ("%u", 1-4),
  // or that none; at size 2 in a 199 px door when it fits, size 1 when not.
  // The tag is on each team chip at risk, size 1 in an ~95 px chip.
  FS_ADV_WEAK_FMT, FS_ADV_NONE_WEAK, FS_ADV_WEAK_TAG,
  // Section 22, the shop and where items come from. SHOP is the menu tile, the
  // bag's row and the shop's title (at most 10). FULL is the shop's toast (at
  // most 26). The two EARN lines sit under the shop's rows (at most 30).
  FS_SHOP, FS_SHOP_FULL, FS_SHOP_EARN_1, FS_SHOP_EARN_2,
  // In the phone's battle prompt strip during a wild fight, instead of "What
  // will X do?": how to throw, until the first throw; and where to get balls,
  // whenever there are none (each at most 30).
  FS_TIP_THROW, FS_TIP_NOBALLS_BTL,
  // One-time banners: line 1 at size 3 (at most 17), line 2 at size 2 (26).
  FS_TIP_NOBALLS_1, FS_TIP_NOBALLS_2, FS_TIP_COINS_1, FS_TIP_COINS_2,
  // The help's items page: its title (at most 17) and FORK_HELP_LINES lines
  // (each at most 30). After the rest because the table is positional.
  FS_HELP_ITEMS, FS_HELP_8_0, FS_HELP_8_1, FS_HELP_8_2, FS_HELP_8_3, FS_HELP_8_4,
  // Phase 15: the link room (fork_pvp.h) -- battle and trade with another
  // phone. Lobby rows and buttons are 426 px wide at size 2 (35 characters);
  // the title is size 3 and drops to 2 when wider than 426 px.
  // TEAM_FMT takes the team size ("%u"); GOT_FMT and EVOLVED_FMT a species
  // name ("%s", at most 11). The trade cards are ~200 px wide: their lines
  // drop to size 1 there when too wide for size 2.
  FS_PVP_TITLE,
  FS_PVP_BLURB,
  FS_PVP_FIND,
  FS_PVP_TEAM_FMT,
  FS_PVP_NO_TEAM,
  FS_PVP_BUSY,
  FS_PVP_CHOOSE_TEAM,
  FS_PVP_TRADE,
  FS_PVP_BATTLE,
  FS_PVP_NEED_TEAMS,
  FS_PVP_STARTING,
  FS_PVP_YOU_OFFER,
  FS_PVP_THEY_OFFER,
  FS_PVP_TAP_PICK,
  FS_PVP_NOTHING,
  FS_PVP_CONFIRM,
  FS_PVP_CONFIRMED,
  FS_PVP_THEY_OK,
  FS_PVP_THEY_THINK,
  FS_PVP_GOT_FMT,
  FS_PVP_EVOLVED_FMT,
  FS_PVP_TRADE_FAIL,
  FS_PVP_WITHDRAW,
  FS_PVP_PICK_TITLE,
  FS_PVP_NONE_BANKED,
  FS_PVP_UNSURE,
  FS_PVP_BOX,
  FS_PVP_PARTY,
  FS_NET_ADV_OPEN,    // HOST/JOIN refused: an adventure run holds the link
  FS_NET_PVP_OPEN,    // ... and the other way round
  FS_NET_NO_START,    // the phone would not open the connection
  // The Den's fight rules (fork_adv.h 12m), all at size 2, shrinking to 1:
  // the boss's threat word on its intent row (a ~90 px pill, at most 8);
  // an intent that is no move (at most 12); the narration when a BREAK costs
  // it an action ("%s" its name, at most 35 filled in); a cooling move's
  // button ("%u" turns, in a ~200 px cell); and the STALE tag over a button
  // (at most 6, the "-20%" follows it).
  FS_THREAT_LIGHT, FS_THREAT_HEAVY, FS_THREAT_KO,
  FS_INTENT_STUNNED, FS_INTENT_RECHARGE,
  FS_ADV_STUNNED_FMT, FS_ADV_READY_FMT, FS_ADV_STALE,
  // The Deep Den's events (fork_denevent.h). The four tags sit in a pill on
  // an option's button (at most 11). A story is its title, its body (about
  // 120 characters at most), and per option a LABEL (a format, %s = the team
  // member a TEAM ONLY option names) and a DESCRIPTION (a format, %s = the
  // charm it gives). No bare '%' in either: denevent_test checks.
  FS_DT_FIGHT, FS_DT_RISKY, FS_DT_SAFE, FS_DT_TEAM,
  FS_EVS_TITLE, FS_EVS_BODY, FS_EVS_O1, FS_EVS_D1, FS_EVS_O2, FS_EVS_D2, FS_EVS_O3, FS_EVS_D3, FS_EVS_O4, FS_EVS_D4,
  FS_EVM_TITLE, FS_EVM_BODY, FS_EVM_O1, FS_EVM_D1, FS_EVM_O2, FS_EVM_D2, FS_EVM_O3, FS_EVM_D3, FS_EVM_O4, FS_EVM_D4,
  FS_EVH_TITLE, FS_EVH_BODY, FS_EVH_O1, FS_EVH_D1, FS_EVH_O2, FS_EVH_D2, FS_EVH_O3, FS_EVH_D3,
  FS_EVW_TITLE, FS_EVW_BODY, FS_EVW_O1, FS_EVW_D1, FS_EVW_O2, FS_EVW_D2, FS_EVW_O3, FS_EVW_D3,
  // The Deep Den's layers and bosses (phase 6): the three layer names (a map
  // header, at most 18), the weathers in DEN_WX_* order (a pill, at most 15),
  // a boss powering up (an intent, at most 12), its MAX move ("%s" the move,
  // at most 18 filled in) and what the MAX does (one line, at most 26).
  FS_DEN_LAYER1, FS_DEN_LAYER2, FS_DEN_LAYER3,
  FS_DEN_WX_RAIN, FS_DEN_WX_SUN, FS_DEN_WX_SAND, FS_DEN_WX_HAIL,
  FS_DEN_WINDUP, FS_DEN_MAX_FMT, FS_DEN_MAX_ALL,
  // The Deep Den's screens (phase 8): the lobby, the run bar, the map, the
  // fight, the STATS sheet, the spoils, the camp, the mart, events and the
  // end of a run. Charm and trait effects are FS_DN_FX_*, in FX_* order from
  // FX_TYPE (FX_TYPE takes a %s, every other one a %u).
  FS_DN_TITLE, FS_DN_BLURB, FS_DN_RANK_FMT, FS_DN_XP_FMT, FS_DN_XP_TOP, FS_DN_NEXT_FMT,
  FS_DN_UL_STORY, FS_DN_UL_PARTNERS, FS_DN_UL_DUST_FMT, FS_DN_UL_REROLL, FS_DN_HEAT,
  FS_DN_H0, FS_DN_H1, FS_DN_H2, FS_DN_H3, FS_DN_H4, FS_DN_H5, FS_DN_H6, FS_DN_H7,
  FS_DN_H8, FS_DN_H9, FS_DN_H10, FS_DN_REWARD_FMT, FS_DN_HEAT_NEXT_FMT, FS_DN_DAILY,
  FS_DN_DAILY_SUB, FS_DN_DAILY_DONE_FMT, FS_DN_BEST_FMT, FS_DN_PICK, FS_DN_PICK_SUB,
  FS_DN_TRAIT_FMT, FS_DN_GO_FMT, FS_DN_FX_TYPE, FS_DN_FX_PHYS, FS_DN_FX_SPEC,
  FS_DN_FX_SE, FS_DN_FX_ORB, FS_DN_FX_BELL, FS_DN_FX_LEFTOVERS, FS_DN_FX_QUICK,
  FS_DN_FX_SASH, FS_DN_FX_HELMET, FS_DN_FX_EVIOLITE, FS_DN_FX_SPEC_TAKEN,
  FS_DN_FX_SE_TAKEN, FS_DN_FX_TAKEN, FS_DN_FX_GUARD, FS_DN_FX_SITRUS, FS_DN_FX_KO_HEAL,
  FS_DN_FX_DUST, FS_DN_FX_CAMP, FS_DN_FLOOR_FMT, FS_DN_BOSSROW_FMT, FS_DN_ENTRY_FMT,
  FS_DN_LAYER_BOSS, FS_DN_TYPE2_FMT, FS_DN_TAP_NODE, FS_DN_N_FIGHT, FS_DN_N_CAMP,
  FS_DN_N_ALPHA, FS_DN_N_MART, FS_DN_N_EVENT, FS_DN_EMPTY, FS_DN_NEXT, FS_DN_ON_FMT,
  FS_DN_THEN_FMT, FS_DN_WHAT_FMT, FS_DN_GUARD, FS_DN_LEFT_FMT, FS_DN_STATS,
  FS_DN_CHANGES_FMT, FS_DN_WHO_IN, FS_DN_CANCEL, FS_DN_EXPOSED, FS_DN_PHASE_FMT,
  FS_DN_BRACES_FMT, FS_DN_POWERS_FMT, FS_DN_MAXHIT_FMT, FS_DN_WXHURT_FMT,
  FS_DN_CHIP_FMT, FS_DN_BREAK, FS_DN_CANCELLED, FS_DN_NEWPHASE, FS_DN_GUARDED,
  FS_DN_SASH_FMT, FS_DN_WINDS_FMT, FS_DN_CANT_FMT, FS_DN_WON, FS_DN_LOST,
  FS_DN_DMG_FMT, FS_DN_ST_TITLE, FS_DN_SPA, FS_DN_SPD, FS_DN_ST_STATUS, FS_DN_ST_COOL,
  FS_DN_ST_SHIELDS_FMT, FS_DN_ST_CHARMS, FS_DN_ST_NOTE, FS_DN_NONE, FS_DN_CLOSE,
  FS_DN_TAKE_ONE, FS_DN_RECRUIT, FS_DN_NEWMOVE, FS_DN_CHARM, FS_DN_RARE,
  FS_DN_JOINS_FMT, FS_DN_REROLL, FS_DN_SKIP, FS_DN_DUST_FMT, FS_DN_PLUS_DUST_FMT,
  FS_DN_FREE, FS_DN_TAKE_FMT, FS_DN_FOR_WHO, FS_DN_SLOT, FS_DN_REPLACE_WHO,
  FS_DN_FOR_WHOM, FS_DN_KNOWS, FS_DN_CAMP_SUB, FS_DN_REST, FS_DN_REST_FMT,
  FS_DN_EVOLVE, FS_DN_EVOLVE_D, FS_DN_EVOLVE_NO, FS_DN_TUTOR, FS_DN_TUTOR_D, FS_DN_DIG,
  FS_DN_DIG_FMT, FS_DN_INTO, FS_DN_WHICH_MOVE, FS_DN_MART, FS_DN_MART_SAY,
  FS_DN_W_HERB, FS_DN_W_DISC_FMT, FS_DN_W_CANDY_FMT, FS_DN_W_POTION_FMT,
  FS_DN_W_MYSTERY, FS_DN_STEAL, FS_DN_STEAL_D, FS_DN_STEAL_ON, FS_DN_LEAVE, FS_DN_SOLD,
  FS_DN_WHICH_CHARM, FS_DN_OUT_GOT_FMT, FS_DN_OUT_LOST_FMT, FS_DN_OUT_DUST_FMT,
  FS_DN_OUT_HURT, FS_DN_OUT_CALM, FS_DN_OUT_HEAL, FS_DN_CONTINUE, FS_DN_CLEARED,
  FS_DN_OVER, FS_DN_DEPTH_FMT, FS_DN_XP_GAIN_FMT, FS_DN_RANKUP_FMT, FS_DN_KEEP_SUB,
  FS_DN_KEEP_NONE, FS_DN_BANK_FMT, FS_DN_FULL, FS_DN_LV_FMT, FS_DN_HP_FMT,
  FS_DN_MODE_DEN, FS_DN_MODE_RAID, FS_DN_RAID_SUB,
  // ANDROID FORK: the phone's box (fork_boxui.h)
  FS_BX_BOXES, FS_BX_ALL, FS_BX_SEARCH, FS_BX_CLEAR,
  FS_BX_TYPE, FS_BX_LEGEND, FS_BX_LEVEL, FS_BX_LVRANGE_FMT,
  FS_BX_FOUND_FMT, FS_BX_NONE, FS_BX_MOVE, FS_BX_INFO,
  FS_BX_SORT, FS_BX_FIRST_FREE, FS_BX_MOVE_TO_FMT, FS_BX_MOVE_SUB,
  FS_BX_FULL, FS_BX_HERE, FS_BX_WALL, FS_BX_RESET,
  FS_BX_DONE, FS_BX_W_MEADOW, FS_BX_W_OCEAN, FS_BX_W_FIRE,
  FS_BX_W_CAVE, FS_BX_W_SNOW, FS_BX_W_NIGHT, FS_BX_W_DESERT,
  FS_BX_W_PLAIN, FS_BX_OFFER, FS_BX_TAP_HINT, FS_BX_EMPTY_HINT,
  FS_BX_LIST_HINT, FS_BX_FIND_ANY, FS_BX_MOVED_FMT,
  // Tapping the sick mark on the pet screen asks before giving a medicine.
  // The question is size 3 over at most two lines (22 characters each); the
  // line under it ("%u", how many are carried) is size 2; the two buttons are
  // size 3 (at most 21). With none carried it says so and offers the shop.
  FS_MED_Q, FS_MED_LEFT_FMT, FS_MED_GIVE, FS_MED_NONE_Q, FS_MED_NONE_SUB, FS_MED_LATER,
  // ANDROID FORK: the Town (fork_town.h, android/TOWN_PLAN.md). The pill is size 2
  // in a third of the width (10 characters); place names sit on signs.
  FS_TOWN, FS_TOWN_HINT, FS_TOWN_MART, FS_TOWN_CAFE, FS_TOWN_PARK, FS_TOWN_CENTER, FS_TOWN_LIKES, FS_TOWN_NOTFAN, FS_TOWN_WHY_EGG, FS_TOWN_WHY_ASLEEP, FS_TOWN_WHY_AWAY, FS_TOWN_WHY_TIRED, FS_TOWN_WHY_BUSY, FS_TOWN_SAY_LIKE, FS_TOWN_SAY_MEH, FS_TOWN_SAY_DISLIKE, FS_TOWN_SAY_SICK, FS_TOWN_SAY_DONE, FS_TOWN_JOY_FMT, FS_TOWN_BOND_FMT, FS_TOWN_LEAVE, FS_TOWN_CAPPED,
  // The Mart (phase 2): the deal card's title (size 2, at most 26 characters),
  // and the shopkeeper's bubble, one per townClerkLine(), "%s" the pet's name.
  // Two lines of the bubble hold 46 characters with an 11-letter name in.
  FS_TOWN_DEAL, FS_TOWN_CLERK_SICK, FS_TOWN_CLERK_HUNGRY, FS_TOWN_CLERK_DIRTY, FS_TOWN_CLERK_SLEEPY, FS_TOWN_CLERK_SAD, FS_TOWN_CLERK_FINE,
  // The cafe (phase 3). ORDER is size 3 on a half-width button (at most 15
  // characters); the menu's title is size 3 and its hint size 2 over the
  // menu's width; the five flavours, in FLAVOR_* order, are size 3 on a row
  // (at most 12). The pet's bubble is one of four lines (at most 46). The card
  // says LOVES %s (a flavour) or the neutral line beside the berry.
  FS_CAFE_ORDER, FS_CAFE_MENU, FS_CAFE_HINT, FS_FLAV_SPICY, FS_FLAV_DRY, FS_FLAV_SWEET, FS_FLAV_BITTER, FS_FLAV_SOUR,
  FS_CAFE_SAY_LOVE, FS_CAFE_SAY_MEH, FS_CAFE_SAY_YUCK, FS_CAFE_SAY_FULL, FS_CAFE_FOOD_FMT, FS_CAFE_NOCOINS,
  FS_TASTE_LOVES_FMT, FS_TASTE_ANY,
  // The park (phase 4). TRAIN is size 3 on a half-width button (at most 15);
  // the hint is size 2 on a chip in the park's sky (at most 30). The pet's
  // bubble (at most 34 with a 12-letter species name in): after a fetch, too
  // tired to run, and greeting a wanderer ("%s" its species), warmly when the
  // two share a type. MET is a chip on the plate, "%u" how many species.
  FS_PARK_TRAIN, FS_PARK_HINT, FS_PARK_SAY_AGAIN, FS_PARK_SAY_TIRED, FS_PARK_SAY_HI_FMT, FS_PARK_SAY_PAL_FMT, FS_PARK_MET_FMT,
  // the Pokemon Center (town phase 5)
  FS_CENTER_CURE, FS_CENTER_FREE, FS_CENTER_CHECKUP, FS_CENTER_LOW_FMT, FS_CENTER_NEED_FOOD, FS_CENTER_NEED_JOY, FS_CENTER_NEED_ENERGY, FS_CENTER_NEED_CLEAN,
  FS_NURSE_SICK_FREE, FS_NURSE_SICK_PAY, FS_NURSE_CURED, FS_NURSE_HUNGRY, FS_NURSE_DIRTY, FS_NURSE_SLEEPY, FS_NURSE_SAD, FS_NURSE_FINE, FS_NURSE_NOCOINS,
  // The stamp card (town phase 6). STAMPS is the PLAYER tab's third pill (10
  // characters). The title is size 3; the hint, the tap line and a stamp's
  // line are size 2 across the canvas (at most 36). A banner holds 23 over
  // 27: NEW STAMP over what it asks for. The four hats and how to get them
  // are the wardrobe's (fork.h section 14), as its other names and hints.
  FS_SUB_STAMPS, FS_STAMPS_TITLE, FS_STAMPS_HINT, FS_STAMPS_TAP, FS_STAMP_NEW, FS_STAMPS_NEW_FMT, FS_STAMP_FULL, FS_STAMP_MEDAL, FS_STAMP_VISIT, FS_STAMP_VISITS_FMT, FS_STAMP_BUY, FS_STAMP_DEAL, FS_STAMP_TREAT, FS_STAMP_TREATS_FMT, FS_STAMP_FLAVORS, FS_STAMP_FETCHES_FMT, FS_STAMP_MET_FMT, FS_STAMP_CURE, FS_STAMP_CURES_FMT, FS_ACC_VISOR, FS_ACC_CHEF, FS_ACC_SUNHAT, FS_ACC_NURSE, FS_ACCHINT_VISOR, FS_ACCHINT_CHEF, FS_ACCHINT_SUNHAT, FS_ACCHINT_NURSE,
  // ANDROID FORK: trainer cards (fork_card.h, fork_cardui.h)
  FS_TC_STUDIO,
  FS_TC_DONE,
  FS_TC_TAB_LOOK,
  FS_TC_TAB_CARD,
  FS_TC_TAB_FAVS,
  FS_TC_TAB_EXTRA,
  FS_TC_HAIR,
  FS_TC_SKIN,
  FS_TC_TOP,
  FS_TC_BOTTOM,
  FS_TC_ACCENT,
  FS_TC_SHOES,
  FS_TC_RESET,
  FS_TC_BANNER,
  FS_TC_S_CLASSIC,
  FS_TC_S_RIBBON,
  FS_TC_S_SPLIT,
  FS_TC_COLOUR,
  FS_TC_PATTERN,
  FS_TC_P_PLAIN,
  FS_TC_P_DOTS,
  FS_TC_P_STRIPES,
  FS_TC_P_CHECKER,
  FS_TC_P_DIAMOND,
  FS_TC_TITLE,
  FS_TC_T_ROOKIE,
  FS_TC_T_BADGE,
  FS_TC_T_GYM,
  FS_TC_T_HARD,
  FS_TC_T_COLLECTOR,
  FS_TC_T_RESEARCHER,
  FS_TC_T_SHINY,
  FS_TC_T_DEN,
  FS_TC_T_TRADER,
  FS_TC_T_DEVOTED,
  FS_TC_STICKERS,
  FS_TC_STICKER_HINT,
  FS_TC_STICKERS_FULL,
  FS_TC_MOTTO,
  FS_TC_WRITE_MOTTO,
  FS_TC_FAV_HINT,
  FS_TC_G_DEX,
  FS_TC_G_SHINY,
  FS_TC_G_BADGES,
  FS_TC_G_REGION,
  FS_TC_G_HARD,
  FS_TC_G_MEDALS,
  FS_TC_G_STREAK,
  FS_TC_G_DEN,
  FS_TC_G_TRADERS,
  FS_TC_BADGES_FMT,
  FS_TC_ID_FMT,
  FS_TC_TAP_CLOSE,
  FS_TC_EDIT_HINT,
  FS_TC_OT,
  FS_TC_OT_RECEIVED_FMT,
  FS_TC_OT_RETURNED,
  FS_TC_RIVAL,
  FS_TC_THEIR_CARD,
  FS_TC_TAP_CARD,
  FS_TC_PARTNER,
  FS_TC_WAIT_CARD,
  FS_VS_TITLE_FMT,
  FS_VS_HINT,
  // ANDROID FORK: the Town's friends (fork_friends.h). FRIENDS is size 3 on a
  // place's plate; the two EMPTY lines size 2 across the list (at most 34);
  // the visitor's lines are the pet's bubble, "%s" a species (at most 34 with
  // an 11-letter name in); FOOT is the card sheet's line under a friend's card.
  FS_FRIENDS, FS_FRIENDS_EMPTY1, FS_FRIENDS_EMPTY2,
  FS_FRIEND_VISIT_FMT, FS_FRIEND_AGAIN_FMT, FS_FRIEND_FUN_FMT, FS_FRIEND_DONE, FS_FRIEND_FOOT,
  // ANDROID FORK: the Town's live visits (fork_visit.h, phase 9). VISIT, ADDRESS,
  // RETRY and GIFT are size 3 buttons and plates; the lobby's lines size 2
  // across it (at most 34, a trainer name of 11 in the FMTs); the gift's
  // lines are the pet's bubble, "%s" a species or a trainer (at most 34);
  // WITH is a size 2 chip; NET_VISIT_OPEN is HOST/JOIN refused while a visit
  // holds the link, as NET_ADV_OPEN.
  FS_VISIT, FS_VISIT_LOOKING, FS_VISIT_ASK, FS_VISIT_PICK, FS_VISIT_CALLING_FMT, FS_VISIT_NOANSWER_FMT,
  FS_VISIT_GONE_FMT, FS_VISIT_REFUSED, FS_VISIT_ADDR, FS_VISIT_RETRY, FS_VISIT_ME_FMT, FS_VISIT_GIFT,
  FS_VISIT_GIFT_HINT_FMT, FS_VISIT_LOVED_FMT, FS_VISIT_ATE_FMT, FS_VISIT_YUCK_FMT, FS_VISIT_CANT_FMT,
  FS_VISIT_FROM_FMT, FS_VISIT_WITH_FMT, FS_NET_VISIT_OPEN,
  // The help's TOWN page, titled FS_TOWN: FORK_HELP_LINES lines (each at
  // most 30). After the rest because the table is positional.
  FS_HELP_9_0, FS_HELP_9_1, FS_HELP_9_2, FS_HELP_9_3, FS_HELP_9_4,
  // Settings' CHECK FOR UPDATES button on the phone, the width of RESET GAME:
  // size 3 when it fits (at most 21 characters), size 2 otherwise (at most 31).
  FS_UPDATE_CHECK,
  FS_TC_LOCKED_TITLE,
  FS_TC_LOCKED_SHOWS_FMT,
  FS_TC_CHANGE_TITLE,
  FS_TC_KEEP_TITLE,
  // ANDROID FORK: the Den's move picker: a member who cannot learn the move (size 2, like KNOWS IT)
  FS_DN_CANT_LEARN,
  // A creature whose next form has no sprite never evolves: the card and the
  // EVOLUTION page say so (size 3 when it fits the card, else 2; at most 28
  // characters), and a Den recruit card tags it beside RECRUIT (size 2, at most 16).
  FS_EVO_NO_ART, FS_DN_NO_EVO,
  // Flick to throw (community plan, phase E): the phone's settings switch, the
  // full width of the row upstream's STEPS switch has on the board (size 2, at
  // most 20); and the battle prompt while the wild BAG has a ball ready, "%s"
  // the ball's name (size 2 in the prompt strip; at most 21 before the name).
  FS_FLICK_ON, FS_FLICK_OFF, FS_FLICK_HINT_FMT,
  // The park games (community plan, phase D). FISH/RHYTHM are rows of the
  // training sheet (size 3, at most 12) and the games' titles; the rest are
  // lines over a game (size 3 when they fit, else 2; at most 30). FOUND_FMT's
  // %s is an item's name (at most 12).
  FS_PG_FISH, FS_PG_RHYTHM, FS_PG_CAST, FS_PG_WAIT, FS_PG_BITE, FS_PG_EARLY, FS_PG_AWAY,
  FS_PG_SMALL, FS_PG_MEDIUM, FS_PG_RARE, FS_PG_CASTS_FMT, FS_PG_PERFECT, FS_PG_GOOD, FS_PG_MISS,
  FS_PG_COMBO_FMT, FS_PG_FOUND_FMT, FS_PG_RHY_HINT,
  // Settings' SEND FEEDBACK button on the phone, under CHECK FOR UPDATES and
  // sized the same way (size 3 at most 21 characters, else 2, at most 31).
  FS_FEEDBACK,
  // Held items (fork_heldui.h). HELD is the sheet chip's tiny label and the
  // card row's size 2 label (at most 7); GIVE the card row's size 3 name when
  // nothing is held (at most 17); TITLE the picker's size 3 title (at most 24);
  // HOLDS, HOLDS_NONE (a name of 11 and an item of 13), EMPTY_1/2 and SHOP size
  // 2 lines (at most 36, SHOP 28); TAKE a size 3 row (at most 22); FX_CLAW and
  // FX_LUM tiny lines. HEAL/SASH/CURE/CLAW are battle lines, a name of 11 and an
  // item of 13: at most 39 all told.
  FS_HELD, FS_HELD_GIVE, FS_HELD_TITLE, FS_HELD_HOLDS_FMT, FS_HELD_HOLDS_NONE_FMT,
  FS_HELD_TAKE, FS_HELD_EMPTY_1, FS_HELD_EMPTY_2, FS_HELD_SHOP_FMT, FS_HELD_FX_CLAW,
  FS_HELD_FX_LUM, FS_HELD_HEAL_FMT, FS_HELD_SASH_FMT, FS_HELD_CURE_FMT, FS_HELD_CLAW_FMT,
  // The Battle Tower and rematches (fork_towerui.h). TITLE the screen's size 3
  // title (at most 24); BUTTON the gym chooser's half-width button (size 2, at
  // most 14, as is FLOOR_FMT there); LOCKED_1/2, STREAK_FMT, NEXT_FMT, RULES
  // and SMART size 2 lines (at most 34); START/CONT the size 3 button (at most
  // 16); CLEARED/GOT/ENDED battle lines (at most 39 with a name of 13);
  // RM_PILL the gym pill (at most 12) and the win screen's size 4 word;
  // RM_COUNT_FMT a size 2 win-screen line.
  FS_TW_TITLE, FS_TW_BUTTON, FS_TW_LOCKED_1, FS_TW_LOCKED_2, FS_TW_FLOOR_FMT, FS_TW_STREAK_FMT,
  FS_TW_NEXT_FMT, FS_TW_RULES, FS_TW_SMART, FS_TW_START, FS_TW_CONT, FS_TW_CLEARED_FMT,
  FS_TW_GOT_FMT, FS_TW_ENDED_FMT, FS_RM_PILL, FS_RM_COUNT_FMT,
  // The park's rhythm game, reworked: EARLY/LATE the size 2 word under a GOOD
  // (at most 9), MAXCOMBO_FMT a size 2 line of the result card (at most 18
  // with a number of 2).
  FS_PG_EARLY_HIT, FS_PG_LATE_HIT, FS_PG_MAXCOMBO_FMT,
  FS_COUNT
};

// In the current language (gLang), never null.
const char *FT(FStrId id);
