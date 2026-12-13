# Ideas from other forks: what to bring in, and how

**Status (2026-12-13): approved, not started.** The owner answered section
9 the same day and took every recommendation; the answers are recorded there.
Nothing is built yet.

This comes from a survey of the whole fork network on 2026-12-13: 193 forks
of the original `socquique/TamaPoke`. Each fork's commits were compared
against this one, with duplicates removed, so a change shared by twenty forks
was counted once. The upstream half of the survey went straight into a merge
(PR #99, v5.1.1 and v5.1.2). This file is the other half: features that live
only in other people's forks and would suit a phone.

## 1. What was chosen, and what was not

Chosen, because the fork does not have it, it suits a phone, and the code is
MIT so it can actually be ported:

| Phase | What | From (licence) | Size |
|---|---|---|---|
| A | Move animations in battle: a shape and a sprite per type, one timeline per turn | vunguyen2712 `ui_movefx.ino` (MIT) | M |
| B | Battle Tower and gym rematches | vunguyen2712 `tower.cpp`, `ui_tower.ino` (MIT) | L |
| C | Held items outside the Den | Boutsss/TamaPokeLANExp (MIT); the effects are the Den's own | L |
| D | Two minigames: Fishing and Rhythm tap | johanvanhelden (MIT) | M |
| E | Flick the phone to throw a ball | nzlov (MIT), as an idea; the code would be new | S |

Looked at and left out:

- **Already here.** Cries, the jukebox, weather and sunrise, holidays,
  natures, the quiz, the wardrobe, Mega/G-Max forms, friends and visits,
  trading. Several forks have their own versions; none is better enough to
  replace a working one.
- **Licence.** Mu-Muu's life-sim fork (mail to faraway friends, sleepovers,
  the farm) and enoliglesias ("raise a Pokemon again from the Pokedex") are
  CC BY-NC-SA. This repo is MIT, so their code cannot come in. The ideas are
  in section 8 for anyone who wants to build them from scratch. The original
  repo also moved to CC BY-NC-SA on 2026-11-21, so nothing it wrote after that
  date can be copied either.
- **Board hardware.** Pokemon GO Plus emulation (kriogenic: BLE on the
  ESP32), board ports (2.16, 1.75C, Guition, M5Stick), OTA from GitHub.
- **Too big a change in direction.** Erdest's Gen 9 rework (abilities, PP,
  180 moves behind build flags) and playertwo1's 3v3 idle battler. Each
  replaces a system this fork depends on instead of adding to it.

## 2. Rules every phase follows

The same rules as the Town and the Den, plus one about borrowed code:

- **The board's screens stay upstream's.** Everything is gated on
  `forkFeatures()` or a phone layout, and the 466x466 `--shot` images must
  stay byte-identical to upstream's (PHONE_LAYOUT_PLAN.md, Phase 1). A phase
  that changes a board shot is not done.
- **Credit what is ported.** Each phase that copies code adds a line to
  `CREDITS.md` naming the fork, the author and the licence, and a comment at
  the top of the ported file. MIT asks for the notice; it costs one line.
- **Port the idea and the tests, not the surrounding fork.** These forks have
  drifted a long way from ours (vunguyen2712 is about 120 commits apart).
  Copy the self-contained parts (sprite tables, rules), write the glue
  against our code, and bring their test cases with them where they still
  apply.
- **Saves are append-only.** New items go at the END of the `ItemKey` enum.
  New player-wide state goes in a new key or at the end of a checkpoint body,
  and into `SAVE_FIELDS` so `EXPORT` carries it. `save_test` must see it.
- **Never grow `PartyMon` casually.** Its size is load-bearing in four
  places (the party, the box, `save.cpp`'s backup ceiling and `SAVE_FIELDS`).
  Phase C says how to avoid it.
- **ASCII strings, all seven languages,** added at the same index in every
  row of the string table (`fork_i18n` for fork strings).
- **One rule, one function.** Where a rule already exists (a Den charm's
  effect, the training payout), the new caller asks that function instead of
  keeping its own copy (trap 1).
- **Every phase ships with its own test suite,** and each guard in it is
  checked by breaking the code on purpose and watching the test fail.

## 3. Phase A: move animations

**What a player sees.** Today an attack is a lunge, a flinch and a falling HP
bar. After this, EMBER throws a small flame, SURF sends a wave, THUNDERBOLT
drops a bolt, a bite snaps shut, and the hit lands with a burst in the move's
type colours. The HP bar starts draining when the effect lands, not when the
turn resolves. That also fixes the current oddity where both hits in a turn
land on the same frame.

**What vunguyen2712 built** (`ui_movefx.ino`, 875 lines):

- Twelve-by-twelve pixel sprites (flame, drop, leaf, shard, rock, bolt, star,
  spark, orb, feather and more) drawn over a five-colour ramp. One sprite can
  be recoloured to any type, so a flame drawn in dragon colours is dragon fire.
- A shape for each move (projectile, beam, strike, slash, bite, quake...),
  chosen from the move's type and category.
- One timeline per turn: the second move starts once the first has played.
- It is purely cosmetic and only touches animation timers. A fight resolves
  identically whether or not a frame is drawn, and their `movefx_ui_test`
  pins both that and "every move has an effect".

**How it fits here.**

- The phone battle draws its own creatures (`btlPhoneMon`, `btlPlayOn()`).
  The effect layer goes there and into the Den's fight screen (`fork_denui.h`),
  so gyms, wild battles, raids and the Den all get it.
- The board's battle screen is untouched: the layer is off unless
  `btlPlayOn()` or the Den is drawing.
- Sprites are drawn at the phone's grid scale, like the creatures, so they
  stay crisp at 1440 wide.
- The turn timeline reuses the existing lunge, flinch and HP-hold timers
  rather than adding a second clock.

**Tests.** `movefx_test`: every move in `MOVE_TBL` maps to an effect; a
seeded fight gives the same result with and without rendering; within one
turn the second hit's impact comes after the first's. Visually:
`denfight` and `btlmenu` shots taken mid-animation.

**Effort:** medium, mostly glue and timing. **Risk:** frame cost on older
phones. Measure with the existing perf counters (REDESIGN_PLAN 10a-10i)
before calling it done.

## 4. Phase B: Battle Tower and gym rematches

**What a player sees.** Once a region's champion is beaten, two things open:

- **Rematches.** A beaten leader can be fought again with a stronger,
  regenerated team. A rematch pays items and training but never a badge.
- **The Battle Tower.** An endless ladder of generated trainers at a fixed
  level, keeping a win streak and a best streak. Rewards grow with the streak.

**What vunguyen2712 built** (`tower.cpp` 384 lines, `ui_tower.ino`,
`docs/adventure-tower.md`):

- All the rules are plain C++: unlocking, floors, team generation, streak,
  rewards, and the rematch teams and mask. The state is player-wide, kept
  under the keys `twStrk`, `twBest`, `twSeed` and `rmWin`.
- **The refactor that makes it possible:** "the battle owns its foe team".
  A trainer fight used to re-read the roster for every replacement and for
  the win check. Now `btlOpenTeamFight(team, n, iv, name)` copies the team
  into the battle once, and every later question asks that copy. Without
  this change a generated team cannot be fought.
- A `btlKind` (`BK_GYM`, `BK_REMATCH`, `BK_TOWER`) decides what a win may
  touch. Only `BK_GYM` awards a badge. Their notes explain why the old guard
  (`btlTrainer >= 0`) would have handed out badges on rematches without any
  test noticing.

**How it fits here.**

- **Check for overlap with the Den first** (section 9, question 1). The Den
  is already this fork's endless mode. The Tower is different in kind
  (trainer battles with your own team, no map, no charms, a streak to
  protect), but it competes for the same evenings.
- It goes on the GYMS pill: a TOWER row under the region chooser, and a
  REMATCH control on a beaten leader's row. No new tab.
- The battle-owns-its-team refactor comes first, as its own commit with no
  behaviour change. `gym_test`, `badge_region_test` and the raid suites must
  pass unchanged, which proves the ladder did not move.
- Tower teams draw only from species with art (`noart.h`) and from installed
  regions (`regionAvailable()`), like eggs.

**Saves.** Four player-wide keys, the same ones vunguyen2712 used, added to
`SAVE_FIELDS`. `rmWin` holds one mask per ladder as bytes, so a new region
grows it additively, the same way the badges grow.

**Tests.** Port `tower_test` and `rematch_ui_test`, including the case that
unlocks rematches with the champion's badge alone. That case is what makes
the badge guard fail if someone reverts it.

**Effort:** large. **Risk:** the refactor touches the battle every mode
shares, so it goes first and alone.

## 5. Phase C: held items outside the Den

**What a player sees.** A creature can hold one item into gyms, rematches,
the Tower, LAN fights and raids. A LEFTOVERS holder heals a little each
turn; a FOCUS SASH holder survives one knockout from full HP; a type booster
strengthens that type's moves. Items are given and taken from the creature's
sheet (party, box or the live pet).

**What exists.** The Den already has these effects as charms
(`fork_denloot.cpp`: LEFTOVERS, MUSCLE BAND, FOCUS SASH and others, each an
`FX_` rule). Boutsss built held items for the whole game: an appended
`ItemKey` range covering Gens 1-7 battle items, ownership and transfer, use in
battle, and checks that a loaded record's item is valid.

**How it fits here.**

- **One effect table.** A held LEFTOVERS and a Den LEFTOVERS charm go
  through the same `FX_` function. The Den keeps its charms as run-only
  state; held items are the permanent version.
- **Start small.** About ten items that matter in a short fight (LEFTOVERS,
  FOCUS SASH, SITRUS and ORAN BERRY, LUM BERRY, QUICK CLAW, MUSCLE BAND, WISE
  GLASSES, one type booster per type), not Boutsss's whole Gen 1-7 list.
  Append more later.
- **Storage that does not grow `PartyMon`.** Keep a separate record mapping
  a creature to its item, with its own key and checkpoint. Boutsss grew the
  record instead; here that would mean the four-place migration (section 2) for
  one byte. Section 9, question 2 asks the owner to choose.
- **Where items come from.** The Mart sells a rotating one; Tower streaks and
  rematches pay them; a Den run could also let one charm leave with you as
  the held version. (The Den's exit keeps one creature, not a charm, so this
  would be a new choice on the results screen.)
- **LAN and trading.** The squad packet carries the held item, so
  `LINK_PROTO` goes up, and a traded creature brings its item along. Two app
  versions with different protocols refuse each other, as designed.

**Tests.** `helditem_test`: each item's effect through the real battle
engine; the Den and held paths give the same number for the same effect; an
unknown stored key loads as "nothing held"; give, take and trade keep the bag
count right; a save round-trips through `EXPORT`/`IMPORT`.

**Effort:** large. **Risk:** balance. Gyms and raids were tuned without
items, so the AI should hold items too (or the hard ladder gets easier).
Measure win rates with `ai_test` before and after.

## 6. Phase D: Fishing and Rhythm tap

**What a player sees.** Two more games next to the training ones:

- **Fishing:** cast, wait for a bite, then reel in with timed taps while the
  line's tension stays in a band. A catch pays joy and sometimes an item.
- **Rhythm tap:** tap notes as they reach a line, in time with a jukebox
  tune. Pays joy and bond, with a combo multiplier.

**What johanvanhelden built.** A paginated minigame picker with Lanes,
Fishing, Tilt balance and Rhythm tap, plus a visible close control and
`minigame_tests.cpp`.

**How it fits here.**

- They go into the Park (`fork_town.cpp`), the town's place for play, which
  already lists the training minigames, so the HOME screen's four buttons
  stay as they are. They share the town's daily caps.
- Payouts follow the training-difficulty decision (games get harder with
  level and pay x1.25 to x1.75) and use the same payout function, so the
  numbers have one source.
- Haptics on each hit (`hostHaptic`), and rhythm uses the existing jukebox
  tunes, so no new audio.
- Both bank what was earned when the player leaves early, like every
  minigame since the ball-game bugs.
- Tilt balance is left out for now: the phone reads its accelerometer only
  for shake and face-down, and phase E tries a motion control first.

**Tests.** `fishing_test` and `rhythm_test`: scoring from synthetic taps at
known times, the day cap, and early exit paying what was earned. The flush
test covers the two new screens.

**Effort:** medium.

## 7. Phase E: flick to throw

**What a player sees.** In a wild battle, after BAG and a ball, a flick of
the phone throws it. A harder flick is a straighter throw, and a slight bonus
for a clean one makes it worth trying. Tapping THROW still works, and a
setting turns the motion off.

**Where the idea comes from.** nzlov added motion-assisted throws on the
board's IMU. Their code is from August and far from ours, so this is a fresh
implementation, not a port.

**How it fits here.**

- `android_main.cpp` already opens the accelerometer (for shake and face
  down). It reports a flick event (peak, direction) to the sketch through the
  same hook the shake uses.
- The catch chance stays exactly as it is unless the "clean throw" bonus is
  approved (section 9, question 4). By default the motion is only a nicer way
  to press the button.
- The emulator gets a `FLICK <strength>` console command so tests can drive
  it.

**Tests.** `flick_test`: a flick throws, a weak one does not, the setting
turns it off, and with the bonus off a flick and a tap give the same catch
odds.

**Effort:** small. **Risk:** throws by accident while walking. The flick
only counts while the ball is ready on screen.

## 8. Ideas only (no code to port)

For later. Each would be built from scratch, and some need a decision first:

- **One-a-day mode** (botero50, MIT): a new creature every morning, with
  evolutions at fixed times. Could be a GAME-page setting next to the
  existing speed controls.
- **Wear OS companion** (Loaram/TamaPoke_ko ships an Android and a Wear OS
  build with saves moving between phone, watch and board; their app source
  is not in the repo). The watch would show the pet and quick care, with the
  phone as the source of truth. A separate project in size.
- **Faraway friends by mail** (Mu-Muu, idea only because of the licence).
  The phone has internet, which the board does not, but it needs a server or
  a mailbox service, and that means holding other people's data. The web
  installer deliberately has no remote storage for the same reason.
- **Raise one again from the Pokedex** (enoliglesias, idea only): start an
  egg of a species already registered. Would need a rule so it cannot farm
  shinies or perfect IVs.

## 9. Questions for the owner

**Answered 2026-12-13. The owner took every recommendation:**

1. Build Phase B in full: rematches AND the Tower.
2. Held items live in a separate keyed record; `PartyMon` does not grow.
3. Leaders and Tower trainers hold items too.
4. No flick bonus: the flick only replaces the THROW button.
5. Order A, E, D, C, B, as in section 10.

The questions as they were asked:


1. **The Tower and the Den.** Build Phase B as described, only the
   rematches (smaller), or skip it because the Den covers endless play?
2. **Where a held item is stored.** A separate keyed record (recommended:
   no change to the creature record, no migration), or a field on the
   creature record (simpler to read, but a four-place migration)?
3. **Who holds items in gyms.** Should leaders and Tower trainers hold items
   too (fairer, keeps hard mode hard), or only the player?
4. **Flick bonus.** Should a clean flick add a small catch bonus, or should
   the flick only replace the button?
5. **Order.** Recommended: A, E, D, C, B. The visible win and the cheap one
   come first; the battle refactor last, once the effects are settled on
   top of it.

## 10. Build order (recommended)

| Step | Phase | Depends on | Branch |
|---|---|---|---|
| 1 | A: move animations | nothing | `feat/move-fx` |
| 2 | E: flick to throw | nothing | `feat/flick-throw` |
| 3 | D: Fishing and Rhythm | the Park (merged) | `feat/park-games` |
| 4 | C: held items | answers 2 and 3 | `feat/held-items` |
| 5 | B: battle owns its team (refactor only) | nothing | `refactor/battle-foe-team` |
| 6 | B: rematches, then the Tower | step 5, answer 1 | `feat/tower` |

Each step is its own PR on `main`, checked on the S24 before the next
starts, with the board-shot comparison and the full host suite run before
every PR.
