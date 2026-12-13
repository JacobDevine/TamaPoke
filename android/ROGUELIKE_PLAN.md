# The Deep Den: Adventure as a roguelike

**Status: phases 1-8 built (2026-12-10)**, on stacked branches; see section
13. The mockups (11 phone
screens in the approved "Den" look) are private to the owner.

### Settled with the owner (2026-12-07, first round)

- **Replaces the solo Adventure.** The multiplayer raid stays: friends have
  found it fun (section 12).
- **Three layers**, on condition that a run can be left at any point and
  resumed later, exactly where it was (section 9). The lobby shows the saved
  run and RESUME first.
- **One free run a day**, then coins (today's rule, kept).
- **Team of 4**, to be confirmed by playtesting (`den_sim` compares 3 and 4).
- **Cooldowns**, not PP.
- **Partners are first forms** (confirmed in the second round).
- **Intents stay, but without percentages** (section 5.1).
- **Repeated moves weaken in small steps**, and the word is STALE, not
  "adapted" (section 5.2).
- **Moves keep their drawbacks from the games** where the engine can express
  them (section 5.3).
- **Stat changes are visible**: chips on the plates, and a STATS button that
  opens a sheet, like the newer games (section 5.8).
- **Items get real icons** (section 15).

### Settled with the owner (2026-12-10, third round)

Every rule the simulations forced in phases 4-8 was put to the owner, and all
were approved as built:

- **Phase 4:** STALE only counts while another damaging move is ready; one
  heart at most per fight; partners need a base stat total of 270 (a filter
  on who is offered, not a change to anyone's stats); recruits join two
  levels below the team's best; walking a floor heals 15%; a layer boss gives
  a heart back.
- **Phase 6:** boss shields 3, the MAX charge hits for 75%, boss HP 100%;
  POISON in Mossy Hollow; Heat 3 adds a THIRD phase (bosses already have two).
- **Phase 7:** Heat 1 doubles alphas, Heat 4's harder AI reads as foes that
  choose better (they have no bench), Heat 10 bosses have four phases; LIFE
  ORB stays as it is and QUICK CLAW is the rank-gated charm; Heat 4-7 falling
  faster than section 8's targets is left until real play says otherwise.
- **Phase 8:** the README's spoils screenshot may show the real icons; the
  battle bag and the STATS sheet get icons too.
- **Open questions:** START hosts the raid on the phone (question 2); only the
  creature and its moves come home (question 1); the Den pays no coins; the
  team of 4 stays "to be confirmed by playtesting".

### Settled with the owner (2026-12-07, second round)

- **Daily Dive: yes.** The shared daily seed is the second way to spend the
  day's free run, with its own best-floor record.
- **Item icons are the games' own sprites**, fetched by a script, not
  committed (section 15), the same arrangement as the trainer avatars.
- **Partners are first forms for now**; revisit after playtesting.

Fork-only, behind `forkFeatures()`, like all of Phase 12. The board never sees
it and its shots stay byte-identical.

---

## 1. Why: what is wrong with Adventure today

Playtest feedback: **easy and normal are easy, hard is impossible, and every
fight is "slam the same attack until someone faints".** Reading the code, both
complaints have a concrete cause.

**The fight has one decision, and the game already makes it for you.**

- No PP, no cooldowns, no cost to a move (`moves.h` has no such field, by
  upstream design). The best move this turn is the best move every turn.
- A raid seat cannot switch. The 4-seat raid (`RaidSeat`) has a creature and a
  move pick, nothing else, so a bad matchup is a matchup you sit in.
- Shields break one per damaging hit (two if super effective) whatever the move
  was (`raidShieldBreak()`), so they reward the same thing damage does: your
  biggest super-effective move.
- The boss's next action is invisible, so there is nothing to react to.
- `raidFillAI()` already computes "highest damage, up to the next barrier" for
  the three companions. The player is choosing what the AI would have.

**Difficulty is a cliff, not a curve.** `RAID_RULES` (`fork_adv.cpp:253`):

| | level | boss HP | boss acts | boss shields | barriers | boss pool |
|---|---|---|---|---|---|---|
| easy | 30 | x3 | 2 | 3 | 50% | ordinary Megas |
| normal | 50 | x3 | 2 | 3 | 66/33 | Megas, G-Max, sub-legends |
| hard | 70 | **x5** | 1 | **4** | 66/33 | **box legends**, smart AI |

Everyone fights at the same level, so on hard a ~500-BST loan faces a ~680-BST
legendary with five times the HP and the hard-mode AI. Three AI companions carry
easy and normal; nothing carries hard. There is no step between.

**The run has few decisions.** Five stages, a choice of two doors that differ
only by a type, then catch-or-not. No economy, no build, nothing carried from
one stage to the next except HP.

## 2. The pitch

**The Deep Den** is a short roguelike dive (~25 minutes): three LAYERS of eight
floors, each ending in a boss. You start with one small PARTNER, pick a path
across a branching map, and grow a team of up to four through the run: levels,
drafted moves, recruits, evolutions and run-only CHARMS. Lose your four hearts
and the run ends. Either way you keep ONE creature, and your EXPLORER RANK goes
up, unlocking new partners, events and Heat levels.

The fight changes so that **reading the foe and varying your moves is how you
win**: foes telegraph their next move, a move you repeat goes STALE, big
moves have cooldowns, and you can GUARD or SWAP.

Difficulty stops being three fixed levels and becomes **Den Heat 0-10**, one
rule added per step, so there is always a next step that is a bit harder.

## 3. The screens (see the mockup)

| # | Screen | What it is for |
|---|---|---|
| 1 | Lobby | Explorer rank, Heat selector, Daily Dive, start |
| 2 | Pick a partner | 1 of 3 small creatures, each with a TRAIT; your pet's send-off charm |
| 3 | Layer map | Branching path, boss silhouette at the top, team strip |
| 4 | Fight | Intent bubble, shields, STALE and READY IN n badges, stat chips, GUARD / SWAP / STATS |
| 4b | Stat changes | The STATS sheet: stages for both sides, status, cooldowns, stale moves, moves seen |
| 5 | Spoils | Draft 1 of 3: new move, recruit, or charm; reroll or skip for dust |
| 6 | Event | A short story with 2-4 choices; some need a team member (ZOROARK) |
| 7 | Kecleon's Mart | Spend dust; steal at a risk |
| 8 | Camp | One of: rest, evolve, tutor, dig |
| 9 | Layer boss | Phases, a charged team-wide attack, break-to-interrupt |
| 10 | Run over | Rewards, rank up, keep one creature |

Inside a run the red tab bar is hidden: the run bar (hearts, floor, dust) takes
its place, and Back offers SUSPEND (the run is saved anyway, section 9).

## 4. The run

### Shape

- 3 layers x 8 floors + a boss per layer = 27 nodes on a path, about 25 min.
  Each layer has a theme that biases the foe pool by type (MOSSY HOLLOW:
  grass/bug; CRYSTAL VEIN: rock/steel/ice; EMBER CORE: fire/dragon/dark) and a
  WEATHER on some floors, shown on the map.
- The map is generated per layer: 8 rows of 2-4 nodes, each node linked to 1-2
  in the next row, every path reaching the boss (Slay the Spire's shape, which
  players already read). Rules: no CAMP twice in a row, a CAMP on floor 8
  before every boss, at least one MART per layer, ALPHAs not before floor 3.
- The boss's FIRST type is shown from the start, the second from floor 6, so
  the path is also a choice about what to prepare for.

### Node types

| Node | Share | What happens |
|---|---|---|
| FIGHT | ~45% | 1 or 2 wild foes, 1v1 with your bench. Spoils: 1 of 3 (common) |
| ALPHA | ~10% | A stronger foe with shields and a second move in its intent. Spoils: 1 of 3 (rare) + charm chance |
| EVENT | ~20% | A story card (section 7) |
| MART | ~10% | Kecleon (section 6) |
| CAMP | ~10% | Rest 40% / evolve / tutor / dig. ONE per camp |
| LOOT | ~5% | A free charm, or a locked chest (needs a key from an event) |

### The team

- **Partner:** one of three first forms (owner: for now) from an unlockable pool,
  each with a TRAIT (a run-long passive): INNER FOCUS (first move each fight
  never misses and crits), SOUL SIPHON (a KO heals the team 8%), ROUGH START
  (half damage until hit 3 times)... A trait belongs to the partner SPECIES in a
  table, so it is data, not code per creature.
- **Up to 4 on the team** (owner's call; playtest it against 3), recruited
  from spoils (the foe you just beat) or events. A fifth means releasing one.
- **Levels:** the team starts at Lv 12 and gains a level for every floor
  walked (settled in phase 5), two for a boss, reaching ~42 by the last boss.
  Foe level follows the FLOOR, not your team, from a curve table, so falling
  behind is felt and a strong build is rewarded.
- **Moves:** level-ups follow the normal learnset (`relearnFromLevel()`). A
  level-up move fills an empty slot, and with four known it asks which to
  replace (or to let it go), as the main game's level-up prompt does. The draft,
  a move disc and the tutor only ever teach what the creature can learn: its
  line's learnset at its level, TMs from 40 (`denCanLearn()`, the move
  picker's rule). Owner's call 2026-12-13: moves from outside the learnset were
  dropped.
- **Evolution:** at a CAMP, when the creature's normal evolution level is
  reached (or an evolution item from the mart/an event). Evolving heals it
  fully. Uses `evo_rules.h`, so branches (Eevee) offer a choice, filtered by
  `regionAvailable()` and art as everywhere else.
- **HP carries** between nodes. A creature at 0 HP costs a HEART and comes back
  at 25% at the next CAMP or REVIVAL HERB. All three down in one fight = the
  fight is lost and costs a heart; the run goes on while hearts remain.

### Economy: DUST

Run-only currency (lost at the end; coins are what you keep). From fights,
skipping a spoil, events and dig. Spent at the mart and on rerolls. A run
should afford ~3-4 mart purchases, so the mart is a real choice.

### Charms (run-only relics)

The build. Held by the team, not a creature, so there is no held-item UI.
About 20 to start, each one line. Examples:

| Charm | Effect |
|---|---|
| SHELL BELL | Heal 1/8 of damage dealt |
| LEFTOVERS | The active creature heals 6% after each turn |
| EXPERT BELT | Super-effective hits +25% |
| QUICK CLAW | You always move first on turn 1 |
| FOCUS SASH | Once per fight, a hit that would KO from full leaves 1 HP |
| MUSCLE BAND | Physical moves +15% |
| SCOPE LENS | Crit rate up a stage |
| LUCKY PUNCH | Every 3rd different move in a row crits |
| AMULET COIN | +50% dust |
| SOOTHE BELL | Camps heal 60% instead of 40% |
| ODD KEYSTONE | Reveals the boss's full moveset on the map |
| RED CARD | Your first GUARD each fight also forces the foe to swap |

Charms live in one table (`DEN_CHARMS[]`) with an effect enum. **Append-only**,
because a saved run stores charm ids raw (the `items.h` and move-index rule).

## 5. The fight

The biggest change, and the answer to "slam the same attack". Still the real
engine: `battleAct()`, the damage formula, the type chart and the AI are
upstream's and unchanged. Everything below is a LAYER on top, in a new
`fork_den.cpp`, so an upstream merge to `battle.cpp` still lands cleanly.

The format is **1v1 with a bench** (your active creature plus up to three to
swap to), like the gym battle, not the 4-seat raid. One reason: each decision
is yours. The raid's AI companions decided three quarters of every turn.

### 5.1 Intents: the foe shows its next move

Every foe shows what it will do NEXT turn: the move and the target, plus a
THREAT word instead of a number: **LIGHT**, **HEAVY** or **CAN KO**. Alphas and
bosses also show the move after ("then: NASTY PLOT").

**Is it too easy?** Showing the exact percentage would be: it turns each turn
into arithmetic. Showing the move is what makes the fight a decision (guard it,
swap a resister in, race it, or set up while it wastes a turn), and the threat
word keeps the judgement the % would remove. The difficulty then comes from
the foe, not from hiding things. The SWAP button shows the same kind of word
for the creature that would take the hit ("VAPOREON: LIGHT").

**Heat takes information away**, so the top of the ladder is harder in a way
a careful player feels:

| Heat | The intent shows |
|---|---|
| 0-3 | move, target, threat, and the next move for alphas and bosses |
| 4-6 | move and target only (no threat word) |
| 7+ | the move's TYPE only ("a DARK move") |

Information is also a reward: a PSYCHIC-type on the team, the ODD KEYSTONE
charm or a scouting event can bring a hidden part back for a layer.

**The intent must be the action taken.** The foe's choice is made ONE turn
ahead by `aiChooseMove()` and stored; the next turn plays the stored choice.
Never predict with one function and act with another (one rule, one function). The
only things that may change it: it is stunned by a BREAK, it faints, or you
swap (then it re-aims at the newcomer with the same move, and the threat word
updates). `intent_test` plays 500 fights and asserts every shown intent was
the move used.

The threat word is `battleDamage()` with the mean roll against the target's
current HP (under 35% LIGHT, under 100% HEAVY, else CAN KO): the formula the
hit uses, never an estimate of its own.

### 5.2 STALE: repeating a move gets weaker, a step at a time

Each time the same creature uses the same move again in a row, it hits
softer: **100% -> 80% -> 65% -> 50%**, and stays at 50%. Using any other move
(or swapping out) freshens it. The badge on the button shows the next hit's
penalty before you press it ("STALE -20%"). Fighting games call this
stale-move negation, which is where the word comes from.

Shields: a stale hit breaks at most ONE shield, never the super-effective two,
so the boss fight rewards variety as well.

Spamming still works a little; it is just not the best play, which is the
point. `den_sim`'s greedy bot measures exactly that.

### 5.3 Cooldowns, and the drawbacks moves already have

**Cooldowns** are derived, not hand-tagged: power >= 100 (or
`EF_RECHARGE`/`EF_CHARGE`) comes back after 2 turns, 80-99 after 1, below 80
is always ready. Status moves (SWORDS DANCE, RECOVER...) wait 2 turns so they
are a choice, not a loop. Read from `MoveEntry` at runtime, so there is no new
field in upstream's `moves.h`, and a new move gets a cooldown automatically.

**Drawbacks from the games: yes where the engine has them, and a few it does
not yet.** The move table is upstream's 130 moves with ONE effect slot each.
What exists today:

| Already in the engine | Moves |
|---|---|
| recoil | DOUBLE-EDGE, TAKE DOWN |
| recharge turn | HYPER BEAM, GIGA IMPACT |
| charge turn | SOLAR BEAM, FLY, DIG |
| poor accuracy | THUNDER, BLIZZARD, HYDRO PUMP, HI JUMP KICK, MEGAHORN |

Missing, and worth adding as a fork-side table keyed by move index (in
`fork_den.cpp`, so `moves.h` is untouched): **HI JUMP KICK** hurts the user
for half its HP on a miss; **OUTRAGE** locks in for 2 turns, then confuses;
**SUBMISSION** gets its recoil. The cooldown is on top, so a big move costs
twice.

**CLOSE COMBAT, OVERHEAT, DRACO METEOR, SUPERPOWER and LEAF STORM are not in
the game at all** (the first mockup used CLOSE COMBAT; it now uses HI JUMP
KICK). Adding moves is possible, but not in v1: move indices are stored raw in
every save, so the fork cannot append to upstream's table without colliding
with upstream's next append (the same trap as the save records), and a kept
creature carries its moves home. If wanted later: a fork move table with its
own reserved id range, whose moves are run-only and are swapped for a
learnset move when the creature is banked.

### 5.4 GUARD and SWAP

- **GUARD**: takes 25% of the next hit, once per fight per creature (a charm or
  trait can add more). Goes first.
- **SWAP**: the incoming creature takes the foe's intended move. The button
  shows the threat word for the incoming creature ("VAPOREON: LIGHT"),
  computed by the same `battleDamage()` the hit will use.

### 5.5 Shields and BREAK (alphas and bosses)

Kept from the raid, made into a decision:
- A super-effective hit breaks 2, any other damaging hit 1, a STALE hit at
  most 1.
- Breaking the last shield STUNS the foe: it loses its next action (its intent
  is crossed out) and takes +50% for a turn.
- A boss CHARGES a big team-wide move over 2 turns ("ROCK SLIDE, MAXED: hits your
  whole team", bench included). Breaking the shields before it lands cancels it. This is the
  boss's version of the intent, and the moment a fight becomes tense.

### 5.6 Boss phases

Each layer boss has 2 phases (3 at high Heat). At 50% HP it raises a weather
(SANDSTORM, RAIN...), restores its shields and starts charging. Bosses are
drawn Dynamax-style (scaled and tinted base sprite, as today). Final boss: a
box legendary on high Heat only, so the cliff from today's hard mode becomes
the top of a ladder instead of its middle step.

### 5.7 What it reuses

`battleAct()`, `battleEndTurn()`, `battleDamage()`, `battleMovesFirst()`,
`aiChooseMove()`, `combatantFromPet()` via `raidMon()`, forms
(`forkApplyForm()`), the type-coloured move grid and the raid's shield drawing.
The gym battle's switching (`btlSwitchTo()`) is the model for SWAP, but the
Den fight gets its own state struct rather than borrowing the gym's globals.

### 5.8 Seeing stat changes

`Combatant.stage[]` (-6..+6 for ATK, DEF, SP.ATK, SP.DEF, SPEED) exists and is
never shown today. Two places:

- **Chips** on each side's plate for whatever is not zero ("ATK +2" with an
  up arrow, "DEF -1" with a down arrow), the two largest if there are more.
- **A STATS button** beside GUARD and SWAP (its label counts the changes)
  opens a sheet for both sides: each stat as six pips with its multiplier,
  status, cooldowns, which move is stale, the foe's moves seen so far, and the
  team's charms. Mocked up as screen 4b.

The sheet and the chips read one function (the multiplier comes from
`stagedStat()`), never their own copy of the stage table.

## 6. Kecleon's Mart

Six items rolled on arrival from the Heat- and layer-weighted pool: a charm, a
revival herb (one heart back), a move disc, a rare candy (+2 levels), potions,
and one mystery item. **STEAL**: take one item free; 3 in 4 Kecleon notices and
you fight an ALPHA KECLEON (the in-joke players expect). Dust prices rise with
Heat 2.

## 7. Events

Short story cards, 2-4 choices, each with a visible risk tag (FIGHT, RISKY,
SAFE, TEAM ONLY). Some choices appear only if a team member qualifies (a
ZOROARK can disguise, a FLYING type can scout, a PSYCHIC can read the boss).
A starter set of ~12:

- **The sleeper**: a SNORLAX blocks the tunnel (mocked up).
- **Ditto's offer**: DITTO copies one of your team for the rest of the layer.
- **Smeargle's wall**: repaint a move's type for one creature.
- **Mimikyu's costume**: a "PIKACHU" asks for a friend. Accept and it joins;
  refuse and it is a hard fight. Unlocked by rank.
- **Lost egg**: carry an egg 3 floors and it hatches into a recruit.
- **Gambler MEOWTH**: double or nothing on your dust.
- **The hot spring**: full heal, but one charm washes away (you pick).
- **Unown wall**: a three-letter word puzzle; a charm if solved.
- **Wishing star**: trade a heart for a rare charm.
- **Your pet's echo**: a vision of your live pet cheers the team: +1 heart if
  its bond is high (the tamagotchi tie-in, section 10).

Events are the expensive part to localise: each is ~60-150 words in seven
languages, ASCII only (the font rule). `fork_i18n`'s `FStrId` is already
`uint16_t`, so the count is not a limit; the translation work is. Plan for 12
at launch and add more later; events are data rows, one `FS_*` per string.

## 8. Difficulty: Den Heat

**Built in phase 7**, with three rows reread (1, 3 and 4) and a fourth
phase at 10; see section 13, phase 7, for why. The table below is the plan.

Replaces easy/normal/hard. Heat 0 is the easiest; each level adds ONE rule on
top of the ones before, and is unlocked by clearing the one below. Rewards
scale with Heat (coins x1.0 at 0 up to x3.0 at 10).

| Heat | Adds |
|---|---|
| 0 | Base game: 4 hearts, intents always shown, foes at the base curve |
| 1 | Alphas can appear on every layer |
| 2 | Kecleon charges 25% more |
| 3 | Layer bosses get a second phase |
| 4 | Foes see YOUR intent and swap out of bad matchups |
| 5 | Foes +2 levels |
| 6 | Camps heal 25% instead of 40% |
| 7 | Bosses use the hard-mode AI (`aiChooseMove(.., true)`) |
| 8 | 3 hearts |
| 9 | Alphas have one more shield |
| 10 | The final boss is a box legendary, 3 phases |

**Target win rates, measured, not hoped for:** ~85% at Heat 0 for a new
player, ~50% at 3, ~20% at 7, low single digits at 10. A headless bot
(`den_sim`, in the spirit of `ai_test`'s 74%-vs-random measurement) plays 1000
runs per Heat with a greedy policy and with a "reads intents" policy. The
difference between the two IS the test that the new mechanics reward
thinking: if the greedy bot wins as often, the fight is still solved.

## 9. Saves, determinism and resuming

- **Its own record**, `denA`/`denB`, own magic and generation counter, never
  appended to `frkA` or `advA` (FEATURES_PLAN Phase 0.2). Added to
  `SAVE_FIELDS`. Body append-only, dimensions (team size, charm count, map
  size) in the header.
- **Saved after every node and every turn**, as `advA` is, because Android
  kills apps. Leaving is never a decision: Back, the home button or a killed
  app all leave the run where it is, and the lobby offers RESUME with a
  summary (layer, floor, hearts, team). A run started yesterday can be
  finished today; the free run is spent when a run STARTS.
- **Seeded.** A run has a seed; every roll (map, spoils, events, crits) comes
  from a generator derived from the seed and the node/turn index, using the
  `RaidRoll` hook the raid already takes. Two consequences: killing the app
  cannot reroll a bad spoil (no save-scumming), and the DAILY DIVE is simply
  "today's seed", the same map for every player.
- The meta record (explorer rank, unlocks, best clears, daily best) is a
  separate small record `dmtA`/`dmtB`, written only at run end.
- Size: team 3 x (AdvMon + Combatant) + 27 map nodes x 2 bytes + 12 charms +
  state: well under the 2 KB `ADV_BLOB_CAP` that the raid record uses.
- **One free run a day**, then `ADV_RUN_PRICE` coins, as today. The Daily
  Dive (a seeded map everyone shares) is the other way to spend the free
  run (settled).

## 10. Tamagotchi ties

- **Send-off:** your live pet's BOND decides a starting charm (low: none,
  mid: a potion, high: a charm). Caring for the pet helps the run, never the
  reverse, so the core loop stays care first.
- **Coming home:** one creature is kept, at the level the run reached, with
  its moves, through the same banking path as today (`advKeptMon`, party then
  box). A kept boss in a state form comes home with permission to transform
  (`forkKeepForm()`), exactly as today.
- **Energy:** a run costs the live pet some energy like a gym battle does, the
  project's existing rate-limit, instead of (or as well as) one free run a day.

## 11. Explorer rank (meta-progression)

XP from every run, won or lost (floors reached, alphas, bosses, Heat). Each
rank unlocks VARIETY, not power: a new partner, a new event, charms entering
the pool, the next Heat. A few small conveniences late (start with 30 dust,
one free reroll per run) but never stats, so Heat stays honest.

A DEN JOURNAL records firsts (first clear per partner, best hit, deepest daily)
and is the trophy shelf.

## 12. What happens to today's Adventure

**Settled:** the Deep Den replaces the SOLO adventure. The 4-seat raid
with other players (12e, `fork_raidnet`) stays as the co-op mode, renamed
"Den Raid", and gains intents and STALE (they are fight rules, so they work
in a raid unchanged). Co-op mythicals (MELOETTA, HOOPA, fork.h section 21) stay
earned there. A co-op DIVE (two players, one map, voting on nodes) is a later
phase, not launch. See open question 1.

The solo screens go; the raid keeps its lobby entry (HOST / JOIN). A run in
progress in `advA` when the update lands: it finishes as a raid run;
nothing is migrated.

## 13. Build order

Each phase is playable on its own, and each ends with the host suite green,
board shots byte-identical and an S24 check.

1. **Fight rules first, in the existing raid** (cheapest proof of the fun):
   intents, STALE, cooldowns, the new shield rule. Playtest it. If repeating
   one move still wins, stop and rethink before building anything else.
   Tests: `intent_test`, a STALE/cooldown rules test, negative-checked.

   **Built** on `feat/den-fight-rules` (fork_adv.h section 12m). What it
   taught, for the phases after it:
   - **The BREAK stun is the strongest rule by far.** Alone it took the bot's
     normal win rate from 60% to 89% and hard from 27% to 72%, because a foe
     that acts once a turn loses a whole turn to every break. `RAID_RULES` was
     retuned to land back on the old figures (normal: 4 shields and 4x HP on
     every foe; hard: the boss acts twice again), measured by `advrun_test`:
     easy 94%, normal 58%, hard 25%. The Den's own numbers must be measured
     the same way, with the stun in from the start.
   - **A paralysed, asleep, frozen or confused wind-up is lost** (as in the
     games). Without it a charge move fired a turn late, on top of the move
     the intent showed, and `intent_test` caught exactly that.
   - The boss's later actions are planned through its own charge and recharge
     state; a recharge whose move missed is a lost action, not a fresh choice.
   - Stat chips and the STATS sheet (5.8) moved to phase 2, with the 1v1 fight
     they were drawn for.
2. **The 1v1 Den fight with GUARD and SWAP** (`fork_den.cpp`), driven by a
   serial command (`DEN FIGHT <dex> <lvl>`) before any screen exists.

   **Built** on `feat/den-fight` (`fork_den.h`). What was settled while
   building it:
   - **The raid's rules, asked of the same functions.** STALE, cooldowns and
     the shield cap go through `raidStaleFor()`, `raidReadyFor()` and
     `raidUsedMove()`, split out of the raid's seat versions so the two fights
     cannot drift apart.
   - **An alpha's "then" is a promise.** It becomes next turn's intent
     unchanged; only a BREAK crosses it out (shown as STUNNED with the move it
     lost). `den_test` plays 500 fights and checks both promises.
   - **BREAK = stun + EXPOSED**: the foe loses its next action, and your hits
     do +50% until the end of the turn after the break. That works whether you
     broke it before or after it acted. No DEF drop as in the raid: the +50% is
     the reward.
   - **GUARD** lasts the turn it is used (every foe hit that turn deals 25%),
     once per creature per fight. **SWAP** and GUARD go first. A swapped-out
     creature loses its STALE streak, stat stages and confusion, as in the
     games.
   - **A knocked-out creature is replaced for free** (`DEN_REPLACE`): no turn
     passes, and an ordinary foe picks its move once it sees the newcomer.
   - **Locked turns:** a creature mid wind-up or recharging cannot GUARD or
     SWAP (as in the games); any move button fires the wind-up.
   - **A creature with no move from the table** (DITTO, the cocoons, SMEARGLE)
     fights with STRUGGLE instead of having no button.
   - Stat chips and the STATS sheet have their data functions
     (`denStatChips()`, `denStagePct()`); the screen that draws them is still
     to come.
   - Try it in the emulator: `DEN FIGHT 6 30` (or `... ALPHA`), then
     `DEN MOVE 1`, `DEN GUARD`, `DEN SWAP 2`. The team is the live pet and the
     party.
3. **The run skeleton:** map generation, nodes FIGHT/CAMP only, partner pick,
   levels, hearts, saved record, seeded rolls. `denmap_test` (every path
   reaches the boss, the placement rules hold), save/resume test.

   **Built** on `feat/den-run` (`fork_denrun.h`). What was settled while
   building it:
   - **Hearts: every knockout costs one, and a lost fight costs no more.**
     Section 4 read as both "a creature at 0 HP costs a heart" and "all down
     costs a heart"; charging both would make a team wipe cost five of four.
     A lost fight revives the team at 25% and the run moves past that node;
     a lost BOSS is fought again. The knockout that spends the last heart ends
     the run at once, even on the blow that won the fight (unless it was the
     last boss).
   - **Downed creatures stay down until a CAMP**, where they come back at 25%
     on arrival, before the camp's one action (REST +40% to everyone, or
     EVOLVE one creature, fully healing it).
   - **Every creature gains a level a won fight** (two for a boss), downed
     ones too. A level up keeps the moves; a newly unlocked move only fills an
     EMPTY slot. The replace prompt arrives with the move draft in phase 4.
   - **Until spoils exist, a won fight offers its foe as a RECRUIT**, at its
     own level and full HP (take, replace one, or skip). Phase 4's draft
     turns this into one of its three cards.
   - **Foes are a line's first form, evolved as far as the floor's level
     allows**, and capped by base stat total (300 + 8 a level; bosses 360 +
     8). The first console run drew a single-stage MARACTUS (461) against a
     level-12 partner on floor 1, which is why the cap exists. Bosses are
     final forms, no legendaries. Layer themes and weather are phase 6.
   - **Foe levels** run 10 on the first floor to 36 on the last, and the
     last boss is 40 (`denFoeLevel()`). The partner starts at 12.
   - **Seeded by PLACE, not by order.** Partners, maps, bosses and each
     node's foe come from the seed and where they are rolled. The dice inside
     a fight turn (`battleAct()`'s and the AI's own `random()`) are reseeded
     from the seed, the fight number and the turn around each action, then
     put back on a stream drawn from the old one. `denrun_test` kills a run
     after every step, scrambles `random()` in between, and checks that it
     ends byte for byte like one that was never interrupted.
   - **Its own record**, `denA`/`denB` ("TPDN"), in `SAVE_FIELDS`. It is
     653 bytes mid-fight against a 2 KB cap. The team, floor and column counts
     travel in the header and must match. Changing one means bumping the MAGIC.
   - **Its own free day**, separate from the raid's, kept through the end of
     a run as `advA` keeps it.
   - Partner TRAITS are not in yet; they come with the charms (phase 4).
   - Try it in the emulator (`--fork`): `DEN RUN START [seed]`, `DEN RUN
     PARTNER 1`, `DEN RUN GO 1`, `DEN RUN MOVE 1` / `GUARD` / `SWAP n`,
     `DEN RUN RECRUIT 2` / `SKIP`, `DEN RUN CAMP REST` / `CAMP EVOLVE 1`,
     `DEN RUN QUIT`, then `DEN RUN KEEP n` / `NONE`, which banks the creature
     at its run level with its moves.
4. **Spoils, charms, dust, mart.** `den_sim` arrives here: from now on every
   balance change is measured.

   **Built** on `feat/den-spoils` (`fork_denloot.h`, `fork_denrun.h`). What
   was settled while building it:
   - **The draft is always recruit / move / charm.** Card 1 is the foe you
     beat, card 2 a move, card 3 a charm (a second move when the bag of
     `DEN_CHARMS_MAX` = 8 is full). REROLL changes cards 2 and 3 for 15 dust,
     +10 each time in one draft; SKIP pays 20. Alphas, Kecleon and bosses
     draft from the rare shelf. A drafted move goes into any team member's
     slot it chooses, if that member can learn it (amended 2026-12-13: never
     from outside the learnset; a draft with no learnable move offers a
     second charm instead). Cards are seeded by the
     place and the reroll count, so quitting cannot reroll them.
   - **Moves on offer** come from three pools: the team's own types (most
     often), any type (coverage), and self-boosts or heals (setup, which
     STALE makes worth a turn), with a power band that rises by layer.
   - **33 charms**: 15 effects (SHELL BELL, LEFTOVERS, EXPERT BELT, MUSCLE
     BAND, WISE GLASSES, QUICK CLAW, FOCUS SASH, AMULET COIN, SOOTHE BELL,
     LIFE ORB, ROCKY HELMET, EVIOLITE, ASSAULT VEST, PROTECTOR, SITRUS BERRY)
     and the 18 type boosters (+20%). A type booster is only offered for a
     type the team attacks with. RED CARD, SCOPE LENS, LUCKY PUNCH and ODD
     KEYSTONE wait: the first needs foe benches, the crit ones a crit hook in
     `battleAct()` (upstream's), the last a map screen.
   - **Charms reach the fight as one `DenMods`**, applied in one place each;
     the move button (`denMovePct()`) and the threat word (`denThreatFor()`,
     via `raidThreatOf()`'s new `pct`) ask the same functions the hit uses.
     Boosts multiply and cap at 255% (`Combatant::dmgPct` is a byte).
   - **Partner TRAITS are per TYPE** (the partner's first type when picked):
     18 rows, each one of the charm effects (BLAZE, TORRENT, OVERGROW, STURDY,
     SOUL SIPHON...). A trait is a charm you start with and cannot lose.
   - **Kecleon's Mart**: a charm, a REVIVAL HERB (+1 heart), a move disc, a
     RARE CANDY (+2 levels), a POTION (+50%) and a MYSTERY CHARM (rare one
     time in two, name hidden until bought). A ware that would do nothing is
     refused (a herb at full hearts, a potion on a full or downed creature).
     STEAL takes one ware free; Kecleon notices 3 times in 4 and you fight it
     as an alpha 4 levels above the floor. Either way the mart then closes.
   - **Map**: MART about 10% of floors 2-7, never two in a row, at least one
     a layer; ALPHA about 12% of floors 3-7. An alpha is 2 levels up, has
     1.5x HP, 2 shields and its next move shown, and pays double dust.
   - **Camp** gained TUTOR (a move from the creature's own learnset up to its
     level, into a slot you choose: phase 3's missing replace prompt) and DIG
     (30 dust, +10 a layer).
   - The record grew a block (dust, trait, charms, draft, shelf, the
     once-a-fight charm flags); `DEN_VERSION` 2. A phase-3 record never left
     its branch, so it is not read.

   **What `den_sim` changed.** Its first run had a greedy bot winning 0% and
   an intent-reading one 2%, dying after about two won fights. Each fix below
   is a rule, not a number, and each was measured:
   - **STALE needs a choice.** A creature with no OTHER ready damaging move
     hits in full: a level-12 partner often knows one attack, and halving it
     taught nothing but losing.
   - **A fight costs at most ONE heart**, however many fall in it (they still
     stay down until a camp). Phase 3's "every knockout costs one" made a
     team of four a liability: one lost fight took all four hearts.
   - **Species decide early fights, not levels.** Stats here are base +
     level (`calcStat()`), so a level-12 TYROGUE lost to a level-6 FRIGIBAX.
     Partners need a base stat total of 270+; wild foes are capped at
     260 + 8 a level, bosses at 300 + 8.
   - **Foes start further down the curve** (floor 1 at level 6, the last
     floor 36), **recruits join 2 below the team's best** rather than at
     their floor's level, and a creature below the foe it beat gains an
     extra level.
   - **Every step heals the standing 15%**, and **a beaten boss gives a
     heart back**. Bosses are 1.5x HP with 2 shields.
   - **A fight won with nobody left standing** now gets the team up at 25%,
     as a loss does. It used to begin the next fight already lost with no
     legal action: a softlock since phase 3, found by `den_sim` and now
     asserted there ("no run ever reached a step with no legal action").

   Heat 0 now, 240 runs a policy (`densim_test`):

   | policy | wins | reach boss 1/2/3 | hearts lost |
   |---|---|---|---|
   | spam (ignores STALE) | 12% | 89 / 38 / 16% | 3.6 |
   | greedy (biggest hit, minds STALE) | 22% | 96 / 58 / 28% | 3.3 |
   | reader (intents, GUARD, SWAP, shields) | 62% | 98 / 78 / 65% | 1.8 |

   Reading the intents is worth 40 points; minding STALE 10. The suite fails
   if the reader's lead drops under 25 points or its rate leaves 40-85%.
   Plain fights still cost the reader most of its hearts (1.5 a run) and
   bosses little (0.3): boss phases and charges (phase 6) are where the
   tension should move.
5. **Events** (start with 4, English first, then the other six languages).

   **Built** on `feat/den-events` (`fork_denevent.h`, `fork_denrun.h`). What
   was settled while building it:
   - **Four stories, in all seven languages at once**: THE SLEEPER (the
     mockup's SNORLAX), MEOWTH'S COIN, THE HOT SPRING and A FALLEN STAR
     (JIRACHI). A story is a table row plus its `FS_EV*` strings; what an
     option DOES is one of ten outcomes (fight, snatch, lift, bet, sure bet,
     bathe, soak, wish, gift, leave), so the next story is usually data.
   - **Every story has a TEAM ONLY option, keyed to a TYPE, not a species**:
     a DARK type lifts SNORLAX's charm, a PSYCHIC reads MEOWTH's coin, a GRASS
     type nets the spring's outflow so no charm washes away, a FAIRY sings
     JIRACHI a lullaby for a free charm. The mockup's ZOROARK would almost
     never be on a team, so the option would almost never be seen. It needs a
     STANDING member; a closed one names the type it needs ("FAIRY: sing a
     lullaby"), so the player learns what to bring.
   - **Four tags, as planned.** A sure price (the bath's charm, the wish's
     heart) is tagged RISKY too: a fifth tag, COSTS, was tried and the owner
     folded it back in (2026-12-09).
   - **The prize is rolled on arrival and named on the button**: the story's
     own charm (SNORLAX's LEFTOVERS), or a rare one when the team already has
     it; a gift is a common charm. Winning a story's FIGHT gives the prize and
     then the usual draft from the rare shelf (with the creature as the
     recruit), and pays alpha dust. The SNATCH works 1 time in 2; otherwise
     everyone standing loses a quarter of their HP and the fight starts.
   - **An event never knocks anyone out** (1 HP stays 1) and **a wish never
     spends the last heart**, so no event can end a run by itself.
   - **No story repeats until every story has come once**, and the coin is
     seeded by the place and the option: a killed app cannot re-flip it.
   - **Map:** an EVENT is 18% of floors 2-7. CAMP went from 25% to **15%**
     (the plan said ~10%), so events take their share mostly from camps, not
     only from fights. The record gained an 8-byte block (story, prize, gift,
     stories met); `DEN_VERSION` 3. A record without it reads as one with no
     story met.
   - Try it in the emulator (`--fork`): walk onto an `E`, then
     `DEN RUN PICK <option> [charm]` (the charm is the one a bath washes away).
   - Not in yet: YOUR PET'S ECHO (it needs the live pet's bond, section 10),
     and the screen.

   **What `den_sim` says.** Heat 0, 240 runs a policy:

   | | wins (phase 4) | events at 18%, camps 25% | events 18%, camps 15% |
   |---|---|---|---|
   | spam | 12% | 9% | 6% |
   | greedy | 22% | 13% | 15% |
   | reader | 62% | 45% | **51%** |

   The drop is FEWER FIGHTS, not the events themselves: plain fights a run
   went from 15.4 to 12.3, and levels came from fights. A reader that never
   fights, snatches or wishes at an event wins 53%, so the options are close
   to fair.

   **Settled with the owner (2026-12-09): levels come from FLOORS.** Every
   floor walked onto is a level for every creature, whatever stands on it (as
   a Mystery Dungeon partner grows on the way down), so an event or a camp
   is as good for growth as a fight. A beaten boss still gives two, and a
   creature below a foe it beats still gets the catch-up level. Alone that
   overshot (reader 80%, spam 25%: the team reached ~42 against a last boss
   of 40), so the foe curve climbs 34 levels instead of 30 (6 to 38, last
   boss 42), which puts every policy back where phase 4 had it:

   | | phase 4 | events, levels per floor, ramp 34 |
   |---|---|---|
   | spam | 12% | 12.5% |
   | greedy | 22% | 20% |
   | reader | 62% | 63% |

   The owner also confirmed TEAM ONLY options keyed by type.
6. **Bosses with phases and charges; three layers.**

   **Built** on `feat/den-bosses` (`fork_den.h`'s "Phase 6", `fork_denrun.h`'s
   layers). What was settled while building it:
   - **A boss phase begins at each HP barrier** (2 phases at Heat 0, one
     barrier at 50%; `denBossBarriers()` gives 67/34 for the third phase Heat
     will add). It raises the shields, raises the boss's WEATHER and starts a
     CHARGE. The phase change overrides the alpha's promised "then": the boss
     roars and its plan changes, which the screen can say.
   - **The charge is two intents, shown at once:** POWERING UP, then MAX
     <move> ("hits your whole team"). The MAX move is the boss's strongest
     attack, STAB counted (`denMaxMove()`). A charge turn is ALWAYS the foe's
     last action, so you get exactly two actions to break the shields, however
     fast the boss is. A BREAK cancels the charge (the stun crosses out what
     was left of it, and the screen keeps the move's name). A MAX that lands
     hits every standing creature, bench included, never misses, has no side
     effects, and leaves the shields up; the active creature's GUARD holds.
   - **The threat word during a charge is the MAX's**, for every creature
     (`denMaxThreatFor()`), since swapping only changes who is in front.
   - **WEATHER lasts the whole fight.** RAIN: water +50%, fire -50%; SUN the
     other way round, both sides. SANDSTORM chips 1/16 a turn off anything not
     ROCK, GROUND or STEEL, HAIL anything not ICE (the foe only without
     shields, as a burn). The buttons, the threat words and the hits all ask
     the same two functions (`pctFor()`, `takenFor()`). A boss's weather comes
     from its first type that has one (FIRE sun, WATER rain, ROCK / GROUND /
     STEEL sand, ICE hail), else the layer's.
   - **Layers:** MOSSY HOLLOW (GRASS, BUG, POISON; RAIN), CRYSTAL VEIN (ROCK,
     STEEL, ICE; SANDSTORM), EMBER CORE (FIRE, DRAGON, DARK; SUN). POISON was
     added so every layer has three types. Wild foes start in the layer's
     types 60% of the time (about 68% of them end up themed); the boss always
     does. 30% of floors 2-8 have the layer's weather, from the seed alone so
     the map shows it before you walk there (the Daily Dive gets the same).
     The boss's second type shows from floor 6.
   - The record gained a 6-byte block (the fight's weather, the boss, its MAX
     move, its weather, the charge); `DEN_VERSION` 4. A record without it
     reads as a fight in clear weather against no boss.
   - Try it in the emulator (`--fork`): `DEN FIGHT 6 40 BOSS` (a CHARIZARD
     boss), or walk a run to its boss with `DEN RUN`.

   **What `den_sim` changed.** With 2 shields at the phase change the charge
   was a formality: the reader broke it 94% of the time, and the MAX landed
   0.08 times a run. **3 shields** need a super-effective hit to break in two
   actions, which is what showing the boss's types on the map is for. That
   alone took the reader from 63% to 43%, so the MAX hits for **75%** of a
   normal hit and a boss has **100%** HP (was 150%: the extra phase is its
   length now). Heat 0, 240 runs a policy:

   | | phase 5 | phase 6 |
   |---|---|---|
   | spam | 12.5% | 11.7% |
   | greedy | 20% | 19.6% |
   | reader | 63% | 56% |
   | reader's hearts lost to bosses | 1.12 | 1.58 |
   | MAX moves landed / broken a run (reader) | - | 1.89 / 0.70 |

   The tension moved to the bosses, as phase 4 asked: plain fights cost the
   reader about the same (1.28 hearts), bosses 40% more.
7. **Heat 0-10, explorer rank, unlocks, journal, Daily Dive.**

   **Built** on `feat/den-heat` (`fork_denmeta.h`, the Heat functions in
   `fork_denrun.h`). What was settled while building it:
   - **Every Heat rule is one function the run asks** (`denHeartsMax()`,
     `denRunFoeLevel()`, `denWareCost()`, `denRestPct()`, `denBossPhases()`,
     `denAlphaShields()`, `denMakeMapAt()`), so the price on a button and the
     price charged, or the hearts drawn and the hearts a boss gives back,
     cannot disagree. Three rows of section 8's table could not be built as
     written and were reread:
     - **Heat 1** said "alphas can appear on every layer", but they already
       could. It is now **alphas twice as common, from floor 2**.
     - **Heat 3** said "a second phase", but bosses have had two since phase
       6. It is a **third** (barriers at 67% and 34%).
     - **Heat 4** said "foes see YOUR intent and swap out", but a Den foe has
       no bench to swap to. It is now **wild foes and alphas choose with the
       hard-mode AI** (`aiChooseMove(.., true)`: they play the matchup
       against whoever is in front), and Heat 7 gives the bosses the same.
     - **Heat 10**'s legendary gets a **fourth** phase (75/50/25), since
       Heat 3 already gave every boss three.
   - **A Heat opens when the one below is WON**, not by rank.
   - **XP**: 2 a floor walked, 5 an alpha, 15 a boss, 30 a clear, times
     the Heat (x1.0 at 0 to x3.0 at 10). Won or lost, counted ONCE per run:
     the meta record logs a run by its number, so a crash between the run's
     record and the meta record can neither lose it nor count it twice
     (`denheat_test` cuts exactly there).
   - **Nine explorer ranks**, each opening one thing: A FALLEN STAR (60),
     QUICK CLAW (150), partners from Sinnoh to Kalos (270), ROCKY HELMET
     (420), partners from every generation (600), ASSAULT VEST (800), 30
     starting dust (1050), a free reroll a run (1350). A new player's
     partners come from Kanto to Hoenn. A run keeps the rank it started
     with, so nothing it rolls can change halfway.
   - **The journal** (`dmtA`/`dmtB`): runs, wins, Heats won, clears per
     partner TYPE (the trait's type, as events key on types), alphas and
     bosses beaten, the best hit (who, with what), the deepest run and the
     deepest Daily Dive.
   - **The Daily Dive** is today's seed, at Heat 0 and with every unlock
     whatever the player's rank, so every player dives the same run. It is
     one attempt a day and it spends the day's free run like any start (a
     plain run after it costs coins, as today). It keeps today's depth and
     the deepest dive ever.
   - **Coins are not paid by the Den yet.** Section 8's "coins x1.0 to x3.0"
     scales XP for now; `denHeatRewardPct()` is ready for coins if the owner
     wants a run to pay them (the old Adventure did).
   - The record gained a 16-byte block (Heat, Daily, rank, the run's
     number, alphas, bosses, free rerolls, the best hit); `DEN_VERSION` 5.
     A record without it reads as a Heat 0 run with every unlock, one the
     meta record never counts. A record cut off mid-block is refused.
   - Try it in the emulator (`--fork`): `DEN RUN START [seed] HEAT <n>`,
     `DEN RUN DAILY`, `DEN RUN META`.

   **What `den_sim` found: LIFE ORB is a trap.** The first rank table held
   LIFE ORB back until rank 3, and the reader's Heat 0 rate fell from 76% to
   55% the moment it opened. Every bot takes any charm, and at 10% of max HP
   a landed hit (HP carries between fights) the orb costs more than its +30%
   gives: at 5% it still costs 7 points, and only about 3% is neutral. It has
   been in every pool since phase 4, so phases 4-6 were tuned with it. It is
   NOT changed here (that would lift Heat 0 by ~20 points and undo the boss
   tuning); QUICK CLAW is held back instead, and the ranks now leave the
   rate flat (54-58%, rank 4 at 45% within noise). **Owner's call.**

   The reader up the ladder, 120 runs a Heat, every unlock:

   | Heat | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
   |---|---|---|---|---|---|---|---|---|---|---|---|
   | win % | 55 | 50 | 53 | 32 | 18 | 10 | 11 | 5 | 5 | 4 | 1.7 |

   Section 8's targets were a new PLAYER's (85 / 50 / 20 / single digits at
   0 / 3 / 7 / 10). Scaled to the reader's 55% at Heat 0 they are about 32 /
   13 / 2: Heat 3 and Heat 10 land on them, and 4-7 fall too fast (Heat 4's
   AI alone is -14). `densim_test` checks the shape, not the numbers: Heats
   4-6 clearly under 0-2, 8-10 under 4-6, Heat 10 under 10%, and a rank-1
   player within reach of Heat 0.
8. **Screens to the mockup's look** (if not done step by step), README's
   fork half, phone screenshots (`make_phone_screens.sh`).

   **Built** on `feat/den-screens`: `fork_denui.h`, included into the sketch
   (it needs the sketch's drawing helpers, as the raid's pages do). What it
   settled:
   - **Taps resolve against the last frame.** Every page registers what it
     draws in a tap table (`dnHit()`), and `denTap()` looks there, so a
     button can never be tappable where it is not drawn, or drawn lit while
     its handler refuses it. The ids are in `fork_denhit.h` so the tests aim
     with `uiDenHit()` and never with coordinates of their own.
   - **A turn plays back from a copy.** The fight before the turn is kept
     with its `DenTurn`, and each event is shown for 900 ms (a tap skips),
     so the bars move as the events say, not to the end state at once.
   - **A picker or the STATS sheet hides the page under it** (the run bar
     stays). Drawing them over the page left its labels underneath, which
     `denscreen_test`'s overlap check caught in every language.
   - **The lobby keeps a DEN RAID switch** with the raid's own lobby under
     it. There START hosts (section 12: the solo run is gone): the run opens
     to friends, and goes on alone if none join, as HOST always did. So there
     is no HOST button, only JOIN. Without a network START runs it alone.
   - **KEEP is one function**, `denKeepAndFinish()`, for the screen and the
     console's `DEN RUN KEEP`: bank, then end the run.
   - `denscreen_test` plays a whole run by taps, from the lobby to KEEP ONE,
     with every page checked for overlaps in all seven languages (the mart,
     STATS, SWAP and WHO GOES IN included), then gives a second run up.
     Negative-checked: with the banking removed it fails.
   - **Playtest follow-up (2026-12-11): say what things ARE where they are
     shown.** Playtesters could not tell what a charm did once picked, nor
     what the map's marks meant. The STATS sheet's charm icons are a tappable
     row, the ringed one explained underneath ("SHELL BELL: Heal 1/8 of the
     damage you deal"), the first before any tap; a bare list of names was all
     it said. The map's TAP A LIT NODE pill is a key now: a small disc and its
     word (FIGHT, CAMP, ALPHA, MART, EVENT, BOSS) for each kind lit right
     now, from the labels that already existed, falling back to the old line
     only if even that cannot fit. And a type charm says its number
     ("FIRE moves +20%"), the one effect line that had none.
9. Later: co-op dive.

## 14. Open questions for the owner

None. Both questions of the last round were settled on 2026-12-10 (see the
third round at the top): only the creature and its moves come home, and START
hosts the raid. The team of 4 is still to be confirmed by playtesting.

## 15. Item icons

The bag draws no item art today (`renderBag()` is text rows), and the first
mockup used `*`, `+` and `^` as placeholders. The mockup now uses the real
item sprites (the 30x30 icons PokeAPI serves) in the mart, the spoils, the
send-off charm and the event.

The licensing is the same trade-off as `avatars.h` (recorded in
`CREDITS.md`): unlicensed Nintendo art, unlike the CC BY-NC PMD sprites. **Settled: use
them**, in the same arrangement: a `tools/gen_item_icons.py` that fetches them with
`curl` and packs them into a fork pack, recorded in `CREDITS.md`, rather than
committing the art.

Whichever is chosen, the bag gets the icons too, behind `forkFeatures()`, so
the board's bag is unchanged.

**Built** on `feat/den-screens` (with phase 8):
- `fork_items.h` is the one list: an icon id per bag item (equal to its
  `IT_` key), the medicine, the 33 charms in `DEN_CHARMS` order, the
  REVIVAL HERB, RARE CANDY, and a TM per type. Static asserts tie it to
  `items.h`, `DEN_CHARMS` and `TYPE_COUNT`, so a new item or charm without
  an icon does not compile.
- `tools/gen_item_icons.py` reads the PokeAPI names from that header,
  fetches them with `curl` into `tools/sdcard/items/`, and writes
  `items.bin` (thumbs.bin's TPTH format) and `android/packs/items.pak`.
  Both are gitignored. It is kept out of `tools/sdcard/mons/` on purpose:
  `pack_bundle.py` puts every file there without a dex number into the
  committed Kanto pack.
- The sketch loads it as `<sprites>/../items/items.bin`, the cries' route,
  and draws at whole-number scales. Icons show in the bag (both medicine
  rows too), on the spoils' charm and NEW MOVE cards, and on the mart's
  rows, in the battle bag's tall cells, and as the STATS sheet's tappable
  charm row. The MYSTERY ITEM keeps no icon.
- `release_android.sh` runs the script and refuses an APK without the pack.
- `icon_test` writes its own `items.bin`, with every icon in a different
  colour, and checks each bag row, card and ware shows its own icon and no
  other. It also checks there are none without the file and none on the
  board. Negative-checked: an off-by-one in the charm or bag mapping, and the
  board guard removed, each fail it.
