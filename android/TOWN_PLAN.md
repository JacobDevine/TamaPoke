# The Town: places the pet goes

**Status (2026-12-12): phase 0 (the mockup) approved; phase 1 merged
(PR #86); phase 2, the Mart, built** on `feat/town-mart` (see "What phase 2
settled" below); **phase 3, the berry cafe, built** on `feat/town-cafe`,
stacked on the Mart (see "What phase 3 settled"); **phase 4, the park,
built** on `feat/town-park`, stacked on the cafe (see "What phase 4 settled"). **Phase 5, the Center, built** on `feat/town-center`; **phase 6, the stamp
card, built** on `feat/town-stamps`, stacked on the Center (see "What phase
6 settled"). **Phase 8, friends, and phase 9, live visits, are built** on
`feat/town-friends` and `feat/town-visits` (section 6). Phase 1 is the TOWN pill (TOWN | WILD | GYMS), the map with all
four buildings, the instant outing with its walk, likes and dislikes, the
daily caps and the `twnA`/`twnB` record. The places inside are scenery only
so far: each place's own action comes in its phase (2 to 5).

What phase 1 settled while it was built:

- **TOWN is a pill, not a stop.** `TILE[]` and the sideways swipe are
  upstream's seven stops, untouched; the town counts as Explore's stop for
  the tab bar. A swipe from the pet lands on WILD, as before.
- **Bond shows what actually moved.** An outing is care, so the first one
  of a day also counts toward the care streak, and its bond chip includes
  that +4. The town's own bond cap (4 a day) counts only what the town gave.
- **A capped outing still happens and still tires the pet.** It says
  "Enough fun for today" and gives nothing. The cap limits what the town
  gives, not where the pet may go.
- **The tests are `town_test` (rules, record) and `townscreen_test`** (the
  screens through the real sketch, the three-pill fit in all seven
  languages). The plan's `subtab_test` became part of `townscreen_test`, and
  `fivetab_test` now aims pills by what they open instead of by position.

What phase 2 settled while it was built:

- **The Mart's SHOP opens the existing shop screen in a fourth mode**
  (`bagShop` 3). Back from it uncovers the Mart. The bag's SHOP row and the
  menu's SHOP tile are unchanged and charge the list price.
- **One price function.** The row draws its price and the tap pays it
  through `forkShopPrice(row, martDay)`; `martDay` is 0 anywhere but the
  Mart. `town_test` checks the deal against the numbers (7/21/42/21), not
  against the rule.
- **The deal never repeats two days running.** A plain hash of the day gave
  the same deal three days in a row. Days now come in blocks of four, each a
  shuffle of the four rows, with a swap where two blocks meet.
- **The shop over the Mart needed a tap fix.** The tap dispatcher asked
  `townOpen` before `bagOpen`, so the shop drew but its rows did not answer.
  The town now takes a tap only when `uiCurrentScreen()` says it is showing.
  `townscreen_test` buys the deal by tapping its row and caught this.
- **Text fit is checked on what was drawn.** Each Mart frame records the first
  text it could not fit (bubble lines, the deal card, the two buttons), and
  `townscreen_test` renders every shopkeeper line with an 11-letter name and
  every deal row in all seven languages.

What phase 3 settled while it was built:

- **The taste is not the nature.** This fork's five natures are about care,
  not the games' 25, so each creature has a hidden TASTE beside its nature
  (owner's choice, 2026-12-12): the games' 5 x 5 grid, 20 with a liked and a
  disliked flavour and 5 with none, derived from the same hatch bits through
  a different hash. `cafe_test` checks the grid against the games' nature
  table and that the favourite does not follow the nature.
- **Treats are eaten at the cafe only** (owner's choice, 2026-12-12). They
  are not bag items and the Mart does not sell them; carrying them can come
  with gifts in phase 9.
- **ORDER opens a menu over the scene**, five finger-sized rows. Each row
  shows what the creature has shown about that flavour: a heart, a cross, a
  tick, or ? for untried. Eating closes the menu so the reaction (a hop, a
  wince or eating) and the bubble can be seen.
- **The fourth treat of a day still feeds.** The cap stops joy and bond, not
  the food, as the outings' cap stops the gains and not the outing.
- **Not tired-gated.** A pet too tired to go out is already at the cafe, so
  `townCanTreat()` asks the outing's question minus the energy, plus coins.
- **What was tried is the town record's**, stamped with the creature's key;
  the record grew a cafe block after `outings` and a phase-2 record reads it
  as empty. A player-wide `flavorsEver` and `treats` count are kept for the
  stamp card.

What phase 4 settled while it was built:

- **A finger in the park's scene is the ball's.** The sketch's touch loop
  hands a finger that goes down there to the park until it lifts, the way
  the type ritual takes the pet screen's: a flick throws, a tap throws to
  that spot or greets a wanderer. A sideways flick would otherwise have left
  the town along the tabs.
- **The fetch counts when the ball is home**, not on the throw. The run is
  worked out from the time of the throw, so a dropped frame changes nothing.
  Play gives joy only (no bond, no energy cost), and below 5 energy the pet
  will not run. A fetch past the day's cap writes nothing.
- **Each condition's three types overlap any other's by one at most.** The
  first draft had fog and night sharing two, and in Kanto (almost no DARK)
  the two crowds came out the same. `park_test` checks that every condition
  shows more of its own types than any other condition does, in Kanto and in
  the mixed region.
- **TRAIN opens upstream's training menu over the park.** `uiCurrentScreen()`
  answers the menu and its games before the town, so their taps reach them,
  and leaving uncovers the park.
- **The MET list is a bitmap carrying its own size**, appended after the
  cafe's block; a phase-3 record reads it as empty.

### Settled with the owner (2026-12-12)

- **The town is a TOWN pill on the EXPLORE tab**, beside WILD and GYMS,
  **as long as it does not get crowded.** That is a rule with a test, not a
  hope: every pill label must fit at full size in all seven languages, and
  the pills must keep finger-sized targets (section 8.1).
- **Outings are instant.** The pet walks there and back, and nothing waits
  on a real-time clock.
- **Park wanderers are look only.** No fighting or catching in town.
- **No daycare for now.** It moves to "later" (section 4.6).
- **The stamp card sits beside MEDALS**: the PLAYER tab's pills become
  PLAYER | MEDALS | STAMPS, under the same crowding rule.
- **Prices:** café treats 15 coins, the Center's cure 30 (the medicine
  price).

The owner liked three directions and asked for all of them in one plan:

- **Care:** places that look after the pet (café, Pokemon Center, daycare).
- **Social:** friends, and pets that remember each other.
- **A town to explore:** a map of places, with a stamp card to fill.

These are one feature, not three: a town map, the pet going out to a place,
and each place doing one thing nothing else in the game does. The phases add
places one at a time, so each phase can be played on its own.

---

## 1. Why: what is missing today

Every "place" already in the game is about the trainer: gyms, wild fights,
the Den, the link room. Nothing is about the creature's day. The care loop is
four buttons on the home screen, and once the bars are full there is nothing
more to do with your pet but wait.

A tamagotchi outing fixes that: **the pet goes somewhere and comes back
changed.** It is happier, fed, cured or tired, and it has an opinion about
the place it went to.

Things this builds on, so they are not rebuilt:

| Already there | Where | Used by |
|---|---|---|
| Coins, and the shop (balls + medicine) | `fork.h` sections 6 and 22 | Mart, café, Pokemon Center |
| Sickness and medicine | `fork.h` section 6 | Pokemon Center |
| Natures, derived from the IVs, never stored | `fork.h` section 3 | café flavours, what the pet likes |
| Weather and the clock world (holidays, sunrise) | `fork.h` sections 11 and 12 | who is in the park, opening hours |
| Speech bubbles and the behaviour planner | `fork.h` section 10 | the pet's reactions |
| Trainer cards and the link room | PR #85, PR #72 | friends |
| Accessories and the album | `fork.h` sections 13 and 14 | stamp-card rewards |
| The ghost-finger hints | `fork.h` section 23 | showing the town on first visit |

---

## 2. Rules every phase follows

These are the fork's standing rules. They are restated here because every
phase touches all of them.

- **Fork-only, behind `forkFeatures()`.** The board keeps today's Explore
  screen. The 466x466 `--shot` output must stay byte-identical after every
  phase. It is the proof that upstream's screens still merge onto ours.
- **The town is not a new tile.** `TILE[]` and the swipe stay as they are.
  On the phone, the EXPLORE tab's pills grow from WILD | GYMS to
  **TOWN | WILD | GYMS** (settled). That is the same move that put
  GYMS on that tab in part 4 of the redesign.
- **State goes in a record of its own,** `twnA` / `twnB`, laid out by
  `ckpt.h`'s rules (the album already has its own record the same way). It
  is not appended to `frkA`: the friend list grows, and the main fork record
  should not be rewritten for every stamp. The body is append-only, and the
  friend array carries its own size.
- **Anything per creature needs an owner stamp** (`forkCreatureKey()`),
  checked against the live pet on load. This is `fork.h` rule 2.
- **Strings go in `fork_i18n`,** in all seven languages, ASCII only.
- **Every place is reachable by a tap, with a finger-sized target,** and a
  test drives it by taps in all seven languages. The overlap checks follow
  the shape of `denscreen_test`.
- **A daily cap on everything that raises a stat.** Steps and weather
  already do this with a per-day counter (`STEP_JOY`, `WX_UP`). Outings use
  the same idea, so the town cannot be farmed for bond.

---

## 3. The outing (the core loop, phase 1)

1. Tap a place on the town map.
2. The pet walks there (a short walk across the map, about 1.5 s, and
   skippable with a tap).
3. Inside, the place's own screen opens with the pet in it.
4. Leaving walks it home. The outing's result is shown as a banner on the
   home screen, the same way expedition results are.

Outings are **instant** (settled): the walk is an animation, not a timer.
Nothing about an outing survives a restart half-done, so there is no
"away" state to save.

**Who can go out:** one function, `townCanGo()`, says yes or no and gives
the reason. It names what is ALLOWED (an awake, hatched, live pet that is
not on an expedition). It is never a list of exclusions. A greyed place says
why: "Asleep", "Still an egg", "Away on an expedition".

**Sickness does not stop an outing.** The Pokemon Center is where a sick pet
should go, so being sick must not block it. Instead, every place but the
Center shows a "not feeling well" bubble and gives half the joy.

**Likes and dislikes** are derived, never stored, the same way as natures:

- Each place has a type. The café is NORMAL, the park GRASS, the Center
  FAIRY, the pond WATER, and so on.
- A creature likes places of its own type, plus one more chosen by its
  nature. It dislikes places of a type that is strong against it (taken
  from the type chart).
- A liked place gives more joy and a happy bubble. A disliked place gives a
  grumble and less joy, but the outing still works.

This gives every species a personality in town for free, and it is
something to discover.

**Energy:** each outing costs a little energy (about 5). That is the same
rate-limit idea as battles, which also cost the live pet energy. It means a
tired pet would rather nap than go out.

---

## 4. The places

Each place has to do at least one thing that only happens there. A place that
is only a button opening an existing screen is not allowed.

### 4.1 Mart (phase 2)

- The shop moves here. The bag's SHOP row stays, and opens the same screen,
  so nothing a player has learned stops working.
- **New and only-here:** a daily deal. One item a day is 30% cheaper, chosen
  from the date (derived, not stored). There is also a shopkeeper bubble that
  notices your pet ("Your Charmander looks hungry!").
- Café treats (4.2) are sold here too once that phase lands.

### 4.2 Berry café (phase 3)

The games tie flavours to natures, and this fork already has natures, so the
café uses them.

- **Five treats, one per flavour:** spicy, dry, sweet, bitter, sour. Each is
  bought and eaten at the café for coins.
- **Each nature likes one flavour and dislikes one,** as in the games. Neutral
  natures like all five equally. This is derived from the nature and never
  stored.
- A liked treat gives a large joy boost, a little bond and a happy bubble. A
  disliked one makes a funny face and gives a little joy. Any treat also
  fills some hunger.
- **Discovering the favourite flavour** works the way upstream's
  `berryKnown` does: the first time the pet reacts to its liked flavour, the
  card shows it. That flag is per creature, so it needs an owner stamp.
- **Upstream's three berries on the home screen stay untouched.** Their
  hidden favourite (`lovesBerry()`, by `speciesId % 3`) is upstream's rule,
  and changing it would turn every upstream edit there into a merge conflict.
  The café is a second, deeper taste system beside it, not a replacement.
- Daily cap: the joy and bond from treats stop growing after three treats a
  day, but the pet still enjoys them.

### 4.3 Park (phase 4)

- **Play:** a joy-only activity unique to the park. The pet chases a ball or
  leaf you flick with a finger. It is pure play: no score and no training.
- **The training minigames are listed here too**, as a convenience, but they
  open upstream's screens unchanged.
- **Wanderers:** one to three wild creatures of the current region walk
  around the park. Who appears depends on the time of day and the weather
  (fire types on sunny days, water types in the rain, ghosts at dusk), using
  `forkWeather()` and the clock world. The choice is seeded by the date and
  the hour, so it does not need saving.
- Tapping a wanderer makes the two pets react to each other (bubbles, a hop).
  **Look only** (settled): a wanderer cannot be fought or caught. WILD is
  one pill over for that.
- Each species seen in the park goes into a "met in town" list, which counts
  towards the stamp card (phase 6).
- Later, friends' pets visit here as well (phase 8).

### 4.4 Pokemon Center (phase 5)

- **Cure:** a sick pet is cured here for the medicine price, even when the
  bag has no medicine. This answers the "I'm sick and have no medicine and no
  coins" dead end with a small free check-up once a day.
- **Check-up:** the nurse reads the pet's state in words: which need is
  lowest, how many care mistakes it has, how close its next evolution is
  (using `canEvolveNow()`, the one function, never a copy of its rule). It
  answers "what should I do next" for a new player.
- The pet dislikes the Center unless it is a FAIRY or NORMAL type. That is a
  small, funny reaction, and it is free personality.

### 4.5 (Daycare: dropped for now)

The owner decided against it for now (2026-12-12). It overlaps the sleep
floors and the offline catch-up. It is listed under "later".

### 4.6 Later, not planned in detail

- **Daycare:** leave the pet for a weekend at slower drain, for a small
  bond cost. Not wanted for now.
- **Contest hall:** judged on care, bond, accessories and grooming, not
  battle stats. Raised pets with weak stats get something to win.
- **Theme park:** rides that are joy-only, open at weekends and on holidays.
- **One town per region:** reuse the region chooser. Each region has
  different shop stock, different park wanderers, and its own stamps.
- **Events by time of day:** a morning market, an evening festival, and
  holidays dressing the town up (the clock world already knows them).

---

## 5. The stamp card (phase 6)

What phase 6 settled while it was built:

- **A stamp is derived, never stored.** `townStampOf()` reads counters the
  record already kept (visits, treats, flavours, fetches, MET, cures); only
  two new counters were needed, purchases at the Mart and deals bought. A
  save from before the card holds every stamp its counters earned, and its
  first poll announces them in one banner.
- **The sixteen:** each row is the first visit and three of the place's own
  milestones (Mart: 10 visits, a purchase there, the deal; cafe: a treat,
  10 treats, all 5 flavours; park: 10 fetches, 10 and 25 species met; Center:
  10 visits, a cure, 3 cures). "Every type of wanderer met" from the list
  above became species counts, because which types can wander depends on the
  installed packs and the local weather, and a stamp nobody can reach is a
  broken card.
- **Rows give hats, not card frames.** The card frames on this branch are the
  Pokedex count's (derived from it), and the trainer-card frames are on
  PR #85, not yet merged. So each row gives its place's hat (visor, chef hat,
  sun hat, nurse cap), shown in the wardrobe's new third row.
- **The full card's medal** adds one to the player's medal total, once ever
  (upstream's medals are per creature, a bitmask this fork does not extend).
- **Rewards are paid once, not "while not owned"**: `stampPaid` records it,
  so a hat lost to a restore is not handed out again by the card.
- **Completing the card skips the "N NEW STAMPS" banner**: the queue holds
  four, and three hats plus the medal would push the count out anyway.
- **The town's tap table grew to 24**: the card registers 20 targets, and
  the old 16 dropped the Center's row without a word. `townscreen_test`
  caught it; a `static_assert` keeps it from coming back.

- Every place has a stamp. The first visit stamps it, and so do milestones
  (ten treats, every flavour tried, every type of wanderer met).
- It is a third pill on the PLAYER tab: **PLAYER | MEDALS | STAMPS**
  (settled). The town map has a small stamp count that opens it.
- Filling a row gives an accessory or a card frame, using the existing
  systems. Filling the card gives a medal.
- Stamps belong to the PLAYER and outlive every pet, like badges and the
  Pokedex. `newEgg()` must never clear them, and a test proves they survive
  all three endings plus a reload, in the shape of `persist_test`.

---

## 6. Friends (phases 8 and 9)

The game has no server, deliberately: there is nowhere to store anything, and
no accounts. So friendship has to work two ways:

### 6.1 Friends you have met (phase 8, offline)

- Every time the link room, a trade or a Den raid connects you to another
  trainer, **their trainer card is saved** to a "friends" list: name, avatar,
  card frame, and their lead creature's species and nickname. The cap is 24
  friends, and the oldest unvisited friend is dropped first.
- **Friends' pets visit your park** on some days, chosen from the date so it
  needs no network. That is the snapshot of what they had when you met.
- Playing with a visiting pet raises a **friendship level** with that trainer
  (once a day). The friend list shows it as hearts.
- Your pet **remembers pets it has played with**: a short bubble the next
  time ("Bulbasaur is here again!").
- Meeting again updates the snapshot (their pet may have evolved).

The snapshot is what you saw when you met. Nothing is sent in the background.

**Built (2026-12-13, branch `feat/town-friends`).** Two changes from the
text above: the list is its own record (`frnA`/`frnB`), not part of the town
record, so an outing does not rewrite 2 KB of friends; and a friend's pet is
carried as its species (and shine) in the card's two spare bytes, without its
nickname, so no link protocol had to change. The friend list opens from a
heart count on the town map's plate.

### 6.2 Live visits (phase 9, same Wi-Fi)

**Built (2026-12-13, branch `feat/town-visits`).** What changed from the text
below while it was built:

- **There is no host.** Both phones tap VISIT on the friend list; each then
  listens, advertises itself and looks for the others, and either may call.
  The link room's socket code is reused (`phone_net.cpp`), with its own NSD
  type so the visit list never offers a battle room. Only a friend on THIS
  phone's list is offered or let in.
- **Gifts are cafe treats only.** The owner settled in phase 3 that treats
  are eaten at the cafe and are not bag items; a gift is the same five treats
  bought for the friend's pet, which eats it on its own phone by its own
  taste. Bag berries are not offered.
- **Throws take turns.** While both pets can play, my throws alternate
  between the friend's pet and mine; if one is too tired the other runs.
- **"Friendship rises faster"** is `FRIEND_LIVE_POINTS` (2) for a day of live
  play, against 1 for a snapshot.
- **A visit ends when you leave the park** (or the Town): a pet never stays
  "in the park" on the friend's phone while its player is elsewhere.

- From a friend on the list, VISIT. This uses the link room's transport (the
  PvP room's sockets, `phone_net.cpp`) and is not a new protocol stack.
- Both pets appear in one park, on both phones. Each player sees their own pet
  and the friend's.
- **Things to do together:** a two-player version of park play (both flick,
  both pets chase), and **give a gift** (a café treat or a berry from your
  bag; the friend's pet reacts by its own taste).
- Friendship rises faster when live than with a visiting snapshot.
- Everything a guest says is checked before it indexes anything (species,
  treat ids), the same rule as `linkMonTo()`.
- The room refuses while a raid or PvP room holds the socket, and the other
  way round, as those two already do with each other.

---

## 7. Saves

`twnA` / `twnB`, its own magic and generation counter. The body is
append-only. Rough contents by phase:

| Phase | Fields | Owner |
|---|---|---|
| 1 | the day of the last outing, joy and bond given that day (daily caps) | player |
| 3 | flavour discovered, with `forkCreatureKey()` beside it | creature |
| 4 | species met in the park (a bitmap sized by `DEX_COUNT`, its size stored beside it) | player |
| 5 | the day of the last free check-up | player |
| 6 | stamps (a bitmap with its own count) | player |
| 8 | friends: a count, then fixed-size entries (card snapshot, friendship, last visit day) | player |

`SAVE_FIELDS` and the backup must include the new keys, and `save_test`
fails if they are forgotten. The record must fit the save transfer limit: work
it out from the struct sizes, never by restating a number.

---

## 8. Screens

- **The town map:** one phone screen, drawn in the chunky style with places
  as big buildings (each target `UI_TAP_FINGER` or larger), with the pet
  standing in the middle. Places that are not built yet are not drawn. A
  locked place is greyed and says why, not hidden.
- **Each place:** a screen of its own with the pet in it, a title plate, and
  at most three big actions.
- **First visit:** the ghost finger points at the café, the same way it
  points at things today.
- A mockup comes before phase 1's screen work, as the Den had one.

---

### 8.1 Three pills without crowding

Today `uiDrawSubTabs()` draws exactly two pills, and each pill is a stop on
the tile axis (`subTabStop()`). Both change:

- **The pill code takes a count**, not a hard-coded 2, so EXPLORE and
  PLAYER can have three. Tabs with two pills look exactly as they do now.
- **TOWN and STAMPS are not tile stops.** `TILE[]` and the swipe stay
  untouched. A sideways swipe still walks upstream's seven stops. The new
  pills are reached by tapping them, and down returns to the tab's first
  stop. So `subTabStop()` gains a "fork screen, not a stop" answer rather
  than new entries in upstream's axis.
- **Labels must fit at text size 2.** Today a label that does not fit
  quietly drops to size 1. That fallback is exactly how three pills would
  get crowded without anyone noticing. `subtab_test` fails if any label, in
  any of the seven languages, would fall back, and if any pill is narrower
  or shorter than the finger target. A long translation gets a shorter
  word, not a smaller font.
- **If three pills cannot fit cleanly,** the mockup in phase 0 is where we
  find out, before any code. The fallback is an icon pill (a small
  building icon instead of the word TOWN).

## 9. Tests (one suite per phase, at least)

- `subtab_test` (phase 1): three pills fit with no label shrinking, in
  all seven languages. Two-pill tabs are pixel-identical to before. Swiping
  sideways from TOWN or STAMPS goes where the tab's first stop would.
- `town_test` (phase 1): every built place is reachable by taps from the
  EXPLORE tab. `townCanGo()` refuses an egg, a sleeper and a pet away on an
  expedition, and allows a sick one. The daily cap holds across a midnight,
  and also across a two-week offline jump.
- `cafe_test` (phase 3): every nature's liked and disliked flavour matches
  the games' table. **Test the rule, not a value:** for each of the 25
  natures, the liked flavour gives more joy than the disliked one.
  Discovering it survives a reload, and does not carry over to the next
  creature (the owner stamp works).
- `park_test` (phase 4): the wanderers change with the hour and the weather,
  and they are the same for the same hour, seed and date. No wanderer lacks
  art (`speciesHasArt()`), and no wanderer comes from a region whose pack is
  missing.
- `stamp_test` (phase 6): stamps survive farewell, runaway, release and a
  reload.
- `friends_test` (phase 8): the friend list is full at its cap and drops the
  right entry. A snapshot with a bad species or name is clamped.
- `visitnet_test` (phase 9): two cross-wired rooms in one process, with
  dropped and duplicated packets, in the shape of `lossy_test`.
- Every guard is broken on purpose once to watch its test fail.
- Each phase: the board shots are byte-identical, and the phone shots are
  regenerated with `make_phone_screens.sh` with the README list matched.

---

## 10. Build order

Each phase can be played on its own and is merged before the next starts.

| Phase | What | Size |
|---|---|---|
| 0 | Mockup: the three-pill EXPLORE and PLAYER tabs, the town map, one place | small |
| 1 | Three-pill tabs, town map, the outing, `townCanGo()`, likes and dislikes, the record, daily caps | medium |
| 2 | Mart: shop moved in, daily deal, shopkeeper bubbles | small |
| 3 | Berry café: five flavours by nature, discovery | medium |
| 4 | Park: flick play, wanderers by time and weather, "met in town" | medium |
| 5 | Pokemon Center: cure, daily free check-up, the nurse's reading | small |
| 6 | Stamp card (the STAMPS pill) and its rewards | small |
| 8 | Friends you have met: saved cards, visiting snapshots, friendship | medium |
| 9 | Live visits on the same Wi-Fi: shared park, gifts | large |
| later | Daycare, contest hall, theme park, per-region towns, events | — |

Phases 2 to 5 are independent of each other after phase 1, and can be done
in any order. Phase 8 needs only phase 4 (the park). Phase 9 needs phase 8.

---

## 11. Open questions for the owner

None. All six were settled on 2026-12-12 (see the top of this file). The
phase numbers above keep a gap at 7, where the daycare was, so the friends
phases keep the numbers they were discussed under.
