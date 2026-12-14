# TamaPoke for Android (proof of concept)

Runs the **real firmware** on an Android phone. It is the desktop emulator's
arrangement (`tools/emu/`), pointed at a phone: `TamaPoke.ino`, `pet.cpp`,
`battle.cpp` and the rest compile **unmodified** against the same stubs, and
only the platform edge is new -- `app/src/main/cpp/android_main.cpp`.

Personal sideload only. The sprites are CC BY-NC and the trainer avatars are
unlicensed (see `CREDITS.md`); this is not something to put on a store.

## Build

Needs the Android SDK with NDK `26.3.11579264` and CMake `3.22.1`, JDK 17, and
`python3` (for `genproto.py`). Then:

```bash
bash android/fetch_sdl.sh              # pinned SDL2 2.32.10, hash-checked, gitignored
echo "sdk.dir=$HOME/Android/Sdk" > android/local.properties
cd android && ./gradlew assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

Which regions ship is a build property, default Kanto (~52 MB APK):

```bash
./gradlew assembleDebug -Ptamapoke.regions=kanto,johto
./gradlew assembleDebug -Ptamapoke.regions=all      # ~300 MB of sprites
```

A region not shipped is **locked** in game (NEEDS PACK), on exactly the rule a
board applies to its SD card -- the same `regionArtProbe()` decides.

The item icons (the bag, the Deep Den's spoils and mart) are not in the repo:
they are Nintendo's art, fetched and packed by one command, and the APK ships
them only if it has been run (`tools/release_android.sh` always runs it).
Without them the app draws no icons and is otherwise the same.

```bash
python3 tools/gen_item_icons.py          # curl, ~65 small PNGs -> android/packs/items.pak
```

Serial output goes to logcat: `adb logcat -s TamaPoke`.

## How it maps

| Board | Here |
|---|---|
| 466x466 AMOLED | an RGB565 canvas 466 wide and as tall as the phone's shape (466x1010 on a 1440x3120 screen); see "Phone layout" below |
| CST9217 touch + INT | SDL finger events, one finger, through a timed queue (below) |
| NVS | the emulator's file-backed store, `files/tamapoke.nvs`, replaced atomically |
| SD card sprites | the committed `web/sprites-*.pak`, stored uncompressed in the APK and read in place |
| PCF85063 RTC | the phone's clock, as **local** wall-clock seconds (the board's convention), in the zone the save was written in (below) |
| PMU battery gauge | the phone's battery, via `SDL_GetPowerInfo` |
| PWR off / power cut | the app going to the background, or being killed |
| serial console | logcat, output only |

The firmware's source list is **read out of `tools/emu/build.sh`** by CMake, not
restated, so a new `.cpp` added for the desktop build is picked up here too.

## Phone layout

The canvas is taller than the board's and rectangular (`gPanelH`,
`gPanelRound` in `TamaPoke.ino`, set before `setup()`). Screens are converted
one at a time; `uiScreenTall()` is the one table of which:

- **The pet screen is full height.** The scene is the square layout's,
  translated down so its ground meets a lower panel laid out for the height:
  the name and mood on a raised white plate below the camera cutout, four
  labelled care bars, a straight row of big named buttons (FEED, SLEEP or
  WAKE, BATH, TRAIN), and the tab bar along
  the bottom edge. A red "!" sits on the button that answers the lowest of
  food, rest and cleanliness once it is under 40 (`uiButtonNudge()`).
- **The look (2026-12).** Buttons, rows and cards on a full-height screen are
  "chunky": a dark outline and a solid shadow under them (`uiChunkyBox()`).
  Every outlined box goes through `uiBoxDraw()`, which draws exactly the old
  flat fill and outline on the board and on square screens, so board shots do
  not change. A move button in a fight is filled with its type's colour, with
  its power and an x2 / x4 / x0 tag against the creature in front of you.
- **A tab bar** replaces the board's tile dots on every screen of the
  tile axis: five tabs, PLAYER, PARTY, HOME, EXPLORE, POKEDEX, each with an
  icon (your avatar, the creature you are raising) on a dark disc across a red
  bar, the current one lifted onto a white disc and named. The seven stops
  are still there: MEDALS shares the PLAYER tab and GYMS the EXPLORE tab, each
  the second of two pills at the top of its screen (`uiDrawSubTabs()`; a gym
  ladder, a level deeper, keeps its back arrow instead). `TILE[]` and the
  swipe are upstream's, so a sideways swipe still walks all seven. A tap goes
  to the tab's first screen, and tapping the one you are on goes back to it
  (a gym ladder back to explore). With the fork's switch off the bar is
  upstream's seven cells. It is refused under a confirm, an evolution or a party-replacement
  choice, and absent under a creature's sheet or a Pokedex entry.
- **The minigames** spread the board's layout down the canvas (`gameY()`),
  bigger, with the physics and their timing unchanged. A hit lands at
  touch-down and buzzes (`MainActivity.haptic()`, the vibrator's CLICK; not
  `performHapticFeedback`, which is silent when the phone's touch vibration is
  off); a miss does nothing, and the back arrow or the system Back leaves. A
  swipe does NOT: a missed tap that slid toward the next target lifted as one
  and closed the game mid-session, which read as a crash.
- **Any screen not converted** draws in a 466 square centred on the canvas
  (none is, today; this is the fallback for one upstream adds). Menu
  screens fill the whole canvas with their page colour (`uiPanelBg()`); the
  bands around anything else take the commonest colour of the square's edge
  row. Touches are shifted by the firmware (`uiTouchOy()`), so their tap
  handlers are unchanged.
- **Scrolling**: a paged screen scrolls like a phone list. It follows the
  finger, coasts after a flick, and stops at both ends; it can rest between
  two views. Each screen's rows scroll inside a band while its title, page
  number and buttons stay put. Down at the very top is still BACK. The
  scrollbar at the right edge shows where you are; it is not a control. How
  it works is in the comment above `scrollBand()` in `TamaPoke.ino`.
- **Back** leaves the screen, whatever view is showing (`uiBackKey()`).
- **A back arrow** at the top left of every screen one level deep (a gym
  ladder, the Pokedex grid and an entry, the box, a creature's sheet, the
  card, the bag, settings, the move picker, team select, the LAN screen) does
  the same as Back. Not on a tile's root, in a fight, or on the keyboard, which
  ignores Back on purpose. The board's "tap: back" hints are not drawn on the
  phone, and buttons that carried them say BACK.
- The camera cutout's inset comes from `MainActivity` (`DisplayCutout`).

On the board every one of these is 0 or a no-op. To see a phone layout on a
desktop: `tools/emu/tamapoke-emu --tall 1010 --inset 42 0` (add
`--shot main --hour 13` for a headless capture). `tall_test` drives the real
touch path at that size.

## The pull-down menu

On the phone the menu is a shade hanging from the top edge: STATS, BAG,
POKEDEX and SETTINGS as tiles with an icon and a live detail (level, items
held, how many registered, the time), RETIRE across the width, and a handle
along the bottom edge that closes it. A drag down from anywhere on the pet
screen except the creature (where a drag is a stroke) pulls it down under the
finger; it opens past a third of its height or on a flick, and otherwise goes
back up. A tap on the header still opens it, and a chevron under the status
line says it is there. Pushing it back up, by the handle or anywhere on it, carries it with the
finger: it closes past a third of the way or on a flick up, and settles back
open otherwise. A tap on the handle, a tap below it or Back also put it away.
Behind it the pet screen is darkened, not striped (`uiDimRows()`), and the tab
bar stays on top and keeps working; a tab leaves the menu for that screen. The board keeps its centred panel: `menuLayout()` answers `shade` only on
a tall canvas, and every board shot is byte-identical. `tall_test` drives the
pull through the real touch path.

## Screen transitions

A change of screen animates on the phone instead of cutting
(`phone_motion.h`, drawn in `android_main.cpp`). The firmware is not involved:
the host keeps the previous frame as a texture and composites it with the new
one at the display's rate, so no render path or board shot changes.

- **A neighbouring tab** slides sideways, both frames joined, with the tab bar
  still. **A tab further away** fades, so six screens do not fly past.
- **A level in** (a card, a ladder, a sheet) rises and fades in over the old
  frame; **back out** drops into place the same way.
- **The menu** drops from the top edge as the pet screen dims, and goes back
  up; **the training sheet** slides up from the bottom, and back down.
- **Anything else** (a fight, a minigame, first boot, a screen the table does
  not know) fades. A new upstream screen lands there by default.
- Launch and each return from the background fade up from black.

Taps are not held back during a transition; they already go to the new screen.
The first frame of a new screen is drawn at once rather than at the next 100 ms
render tick, so the motion starts under the finger. `motion_test` reads which
transition joins two screens from the real sketch at 466x1010.

The board's own `audio.cpp` runs unchanged: the same task, the same synth, the
same music and cries. `audio_host/ESP_I2S.h` gives it what it expects from the
board -- a FreeRTOS queue and task (a mutex queue and a `std::thread`) and an
I2S `write()` -- and that write goes to `hostAudioWrite()` in
`android_main.cpp`, which queues it on an SDL audio device at 16 kHz stereo.
It blocks while 60 ms is already queued, which paces the task the way the
codec's DMA does on the board, and keeps an effect cutting into the music
within about that long. Backgrounding pauses the device and drops what was
queued. The sound switch and volume in settings are the board's own.

`phoneaudio_test` runs `audio.cpp` over that same header on real threads and
checks that the boot jingle, an effect sent from the game thread and a cry are
heard; that music runs at the device's rate; that volume 0 is silent but keeps
time; that sound off writes nothing; and that an idle task sleeps rather than
spinning. Whether it sounds right on a phone speaker is still ears-only.

## Motion and feel

Within a screen, too, things move rather than jump. This part is firmware, at
the end of `TamaPoke.ino`, and every piece of it asks `uiPolishOn()`, which is
false on the round board, so every board shot stays byte-identical.

- **60 fps while active.** The game draws at 16 ms while a finger is down,
  through a fight, while a bar or the tab pill is moving, and on the pet
  screen for 4 s after a touch or while the creature walks, eats, bathes or
  reacts. Otherwise it keeps the board's 10 fps, so a pet left open on a desk
  costs no more than before (`uiPhonePeriod()`).
- **A FRAME RATE setting** in the phone's block of settings: AUTO (the line
  above), 60 or 120. 60 and 120 draw every 16 or 8 ms whenever the screen is
  lit; dimmed, dark, standby and transfer mode still fall back in every mode.
  120 is offered only on a display faster than 60 Hz, and while it is chosen
  the window asks Android for its fastest mode (Samsung otherwise holds an app
  at 60). A u8 at the end of the fork record (`forkFrameRate()`); a save that
  chose 120, restored onto a 60 Hz phone, runs at 60. On the S24, 120 holds
  about 95 fps: a frame costs ~9.5 ms against the 8.3 ms budget
  (`android/REDESIGN_PLAN.md` part 10).
- **Time, not frames.** The board moved two things by a fixed step each
  frame: the creature's walk (3 px) and the battle's HP drain (a fifth of the
  gap). At 60 fps both would run six times as fast, so on the phone both move
  by the clock at the board's speed (`uiWalkStep()`, `uiBtlEaseSmooth()`).
  Anything else added to a render path has to follow the same rule.
- **Bars and the tab pill slide.** The care bars ease to a new value over
  about a third of a second, and the tab bar's lifted disc slides from the stop
  you left. Both snap instead after half a second off screen, so a screen you
  come back to shows where things are rather than replaying.
- **Pressed states.** A home button sinks into a darker well under the
  finger, and another tab's place greys, until the finger moves (then it is
  a swipe or a scroll) or lifts (then the tap lands as before).
- **Asleep, the buttons keep their icons**, faded, with a "Zz" in the corner,
  rather than the board's empty outlines, which read as broken. A tap on one
  shakes it, buzzes twice, and says "Shh, it's asleep" above the panel.
- **Haptics.** A light tick on a tab change, a home button, opening the menu;
  a double buzz on a refused tap; a firmer click on a decision with weight
  (evolve, retire, farewell, release). A minigame hit buzzes as before. All
  of it obeys one switch, **BUZZ**, beside the sound switch in settings
  (`forkHapticsOn()`, a flag in the fork record).
- **No page dots beside a scrollbar** on the stacked views and the team
  picker: the bar at the edge already shows where you are and how much there is.
- **The player card names who to beat next** on each region's ladder, in the
  colour of their type, beside the badge count: a gym leader, then the Elite 4
  and the champion, and nothing once the champion has fallen.

`polish_test` drives all of it through the real sketch at 466x1010 with the
clock paused: it renders the same half second at 60 and at 10 fps and checks
the walk and the HP drain cover the same ground.

## The fight, played back

The gym, wild and LAN fights on the phone play each turn back instead of
jumping to its end. Firmware, at the battle code in `TamaPoke.ino`, all of it
behind `btlPlayOn()` (the phone's tall canvas), so the board keeps its
tap-a-line queue and every board shot stays byte-identical.

**Why.** A turn resolves in one call (`btlResolve()`), so everything the
screen read was already the end of it: both creatures lunged together, both
flinched together, both bars drained together, and then the story followed
as a tap a line about a turn already over. A gym's winning blow was never
seen: the badge screen replaced the fight on the same call. The adventure's
fight had the same fault and was fixed the same way (FEATURES_PLAN 12g).

**How.** Every line `btlSay()` adds carries an event beside it
(`btlLineEv[]`). `btlNarrate()` opens one per action (`BtlEvScope`) holding
the `TurnLog` and the HP and ailments it left behind; any other line is a
caption of its own with the state when it was said. `btlPlayTick()` shows one
event at a time from the fight as last drawn: its lines together as one
caption (size 3 when they fit), the state landing at the hit, 0.3 s in, then
the next event by itself. The bars ease toward that shown state
(`btlShowHpOf()`), not the real one. The board's queue holds 6 lines; the
phone's 12, since a whole turn is queued at once.

- **Timing.** An action 1.2 s, a burn or poison chip 0.9 s, a plain line
  1.1 s; 0.35 s more for each extra line. An event that knocks a creature out
  lasts until it has sunk (0.6 s for the bar, 0.7 s to sink).
- **A tap** finishes the event on screen (its state lands) and starts the
  next. The fight's last line (a loss, a run, a catch, a wild win's drops)
  waits for a tap and says so; that tap leaves, as on the board.
- **The end waits for the turn.** A gym win sets the badge screen only once
  the winning turn has played (`btlEvDeferWin()`); the victory music and
  fanfare likewise (`btlEvDeferEnd()`). A replacement steps in by itself once
  the knockout has played, rather than on the tap that dismissed it.
- **Sound** plays at each hit, not on the tap: `btlNarrate()` hands its cue to
  the event, and the same `btlSfxFor()` picks it.

What it looks like (`btlPhoneScene()`):

- **The scene.** The backdrop at 4x from the top of the canvas, its bottom row
  continued as ground. It used to be 3x and centred, with its top row's colour
  above it: a flat band of treeline green or cave brown, never sky, since the
  art is cropped scenery.
- **The creatures** are sized by their line as on the pet screen (`gFitLine`),
  the foe in a 170 px box past the middle of the scene, you in a 210 px box at
  the front. They slide in from their own sides when a fight starts.
- **An action:** the attacker lunges and lands at the hit, in its PMD attack
  frames, anchored by what each frame paints (`advBossFrame()`, as the boss
  needed). The one hit flashes white and shakes in its hurt frames; a burst in
  the move's type colour opens where it lands, and a special move fires a beam
  across first. A super-effective hit or a critical shakes the whole scene. A
  miss is sidestepped. A status move sparkles round whoever it changes; burn
  and poison bubble off the creature they chip.
- **A knockout** goes dark and sinks away; its replacement slides in.
- **The plates** read the shown state, and the HP bar keeps a pale ghost of
  what a hit took, which holds 0.45 s and then follows.
- **The trainer's team** shows as balls under the foe's plate, dark once down.
  Your squad under the grid is the creatures themselves, dark once down, the
  one fighting on a lit tile (the dots it replaces read as a stray button).

A LAN guest receives only the turn's end state (`LinkResult`), so its lines
play as captions with that state rather than action by action.

`btlplay_test` drives it through the real sketch at 466x1010 with the clock
paused: nothing lands before its hit, the second action waits for the first,
the sound comes at the hit, it moves on without a tap, a tap finishes one
event, the knockout sinks before the replacement steps in, the winning turn
plays before the badge, a super-effective hit shakes and a neutral one does
not, a loss waits for its tap, and at 466x466 the board still shows one line a
tap with the real HP. Each check was negative-checked by breaking the code.

## Save backup

Settings has two phone-only buttons under RESET GAME: **BACK UP** and
**RESTORE**. The board backs up over its serial console (`EXPORT`) and the web
installer keeps that as a `.tpsave` file; a phone has no console, so the app
writes the same file itself. It is the console's `EXPORT` block byte for byte,
so a phone backup restores on a board through the installer, and a board's on
the phone.

- **BACK UP** exports the live save, verifies the text it is about to hand over
  (the same check a restore runs, as the installer does), and opens the share
  sheet with `tamapoke-<trainer>-<date>.tpsave`. `SaveProvider` serves that one
  file read-only, to the app the player picks; it is a dozen lines because the
  app has no androidx.
- **RESTORE** opens the file picker. The file is verified **before** anything is
  asked: lines, commit, the declared byte count (a short read still ends with a
  plausible commit line), magic, version and checksum. Only then does a dialog
  ask. A yes copies the current save to `Downloads/TamaPoke/` first, and **does
  not go ahead if that copy failed**; `saveImport()` validates the whole blob
  again before touching the store, and the app relaunches as the board reboots.
- The firmware only draws the buttons when the host sets `gHostSaveBackup` and
  `gHostSaveRestore`, so the board's settings screen is unchanged. Dialogs and
  toasts are Android's, in the **game's** language (`res/values-*`, accents
  allowed there: they are not the bitmap font).
- `ESP.restart()` now relaunches the app instead of closing it, so RESET GAME
  and WIPE come back on a new game rather than at the launcher.

`phone_test` holds `phone_save.cpp` to the firmware: the phone's file equals
the console's `EXPORT` output, decodes to `saveExport()`'s bytes, the golden
file the real firmware wrote verifies and imports, and every damaged copy is
refused (a missing line by its declared length, a changed digit by its
checksum, a blob that is not ours by its magic). The CRC is pinned to the
published check value. `tall_test` covers the buttons' placement, their
corners, the gap, and that they do not answer under the reset confirm.

## Care reminder

Going to the background is switching the board off, and the absence is applied
on return by `Pet::syncClock()`: awake, food falls 2 a minute and hygiene,
energy and joy 1, all to a floor of 15; asleep they fall slowly to floors of
30, 35 and 45 while energy recovers. So when the app leaves, `phone_remind.cpp`
works out the first minute at which the creature will need anything
(`statusMsg()`'s threshold, 25, for each of the four), and `Reminder.java`
schedules one notification for it; coming back cancels it. Its words are the
game's: the creature's name and the line `statusMsg()` would show for that
need ("It's hungry!", "Needs a bath!" and so on), in the game's language. When
two run out in the same minute it names the one the game would, in
`statusMsg()`'s order: hunger, bath, energy, joy.

- Not before 5 minutes (`REMIND_MIN_MINUTES`), so putting the phone down does
  not ping at once. For testing, `./gradlew assembleDebug -Ptamapoke.remindNow=true`
  builds an app that posts it 5 seconds after leaving whenever one is due.
- Not at night: due inside the night window (`NIGHT_START`..`NIGHT_END`), it
  waits for the window's end.
- None while asleep (every floor is over the line), for an egg, or in a
  farewell. Asleep, low energy is not a need at all: sleep is restoring it, 6
  a minute, and counting it sent "Worn out..." about a creature put to bed
  tired, delivered once it had already rested.
- The alarm is exact (`setExactAndAllowWhileIdle`, `USE_EXACT_ALARM`, granted
  at install on Android 13+). The first build used an inexact one, which Android
  may deliver ~15 minutes late; with the old 20-minute floor a hungry creature's
  reminder came up to 35 minutes after leaving. A reboot clears alarms, so the pending one is kept in `SharedPreferences` and
  `BOOT_COMPLETED` re-arms it (or posts it, if its time passed while off).
- Android 13+ asks for notification permission once, on the first launch.
- The notification channel is named "Care reminders" in Settings. Its id is
  still `hunger`, from when it reminded of hunger alone, so a choice already
  made for it is kept.

The drain is restated there, so `phone_test` checks it against the real thing:
for 9604 starting states (seven values of each of the four stats, awake or
asleep, odd or even age) the forecast is the first minute at which
`syncClock()` itself leaves the creature in need, the need named is the one
`statusMsg()` then shows, and the minute before it shows none; where it
forecasts nothing, `syncClock()` over up to two weeks never gets there. Change
the drain in `pet.cpp` and that fails.

## Fork rules

The game numbers this fork changes. Upstream's manual (the README's "Game
manual") stays upstream's; these apply only in the Android app, because
`forkFeatures()` is off on the board, in the desktop emulator and in `--shot`.
The constants are in `fork.h`; `fork_test` checks the natures,
`evorules_test` the evolution rules, `sick_test` sickness, medicine and coins,
`steps_test` the step counter, and `world_test` the world from the clock.

### Natures

Every hatched creature has one of five natures. It is shown on its card next to
its trait, and on a banked creature's sheet after its typing.

| Nature | Need | Drains faster while awake | Bonds more from |
|---|---|---|---|
| EASYGOING | none | nothing | nothing |
| GLUTTON | food | +1 every 2 min (2/min becomes 2.5) | berries and candy |
| PLAYFUL | joy | +1 every 4 min (1/min becomes 1.25) | play, the ball game, the memory game |
| TIDY | hygiene | +1 every 4 min | cleaning |
| LAZY | energy | +1 every 4 min | being put to bed (not being woken) |

- **The bonus is +1 bond**, through the same daily cap of 20 as every other bond
  gain, so it changes how fast a day's bond fills, not how much it can hold.
  Stroking the creature is not counted: it costs nothing to do.
- **Asleep, a nature does nothing.** Offline catch-up applies the extra drain
  too, and stops at the same floor of 15 as everything else in it.
- **Care only.** A nature never changes a battle stat, so gym balance and a LAN
  fight against a board are upstream's.
- **It is not stored.** It is a hash of the four IVs and the shiny flag, which
  are fixed at hatch and travel with the creature into the party, the box and
  back. So every creature has one, including those raised before this existed,
  and the copies can never disagree. It is a hash rather than a reading of the
  IVs so that it is independent of the trait (BOLD, STURDY, ...), which does read
  them: for every trait, each of the five natures comes up 15-25% of the time.
- **The mapping is fixed.** Changing the hash changes the nature of every
  creature already raised, so `fork_test` pins it.
- The nature also picks the evolution branches the games leave to chance,
  trade, gender or version (below).

### Evolution rules

`evo_rules.h`, generated by `tools/gen_evo_rules.py` from PokeAPI's evolution
chains; `evorules_test` checks it. The LEVEL never changes: a rule applies at the
species' usual evolution level, plus one per care mistake, plus the retire debt,
exactly as upstream. What the rules add is which form, and for some, whether.

| Who | Condition | Where it comes from |
|---|---|---|
| Pichu, Cleffa, Igglybuff, Togepi, Azurill, Golbat, Chansey, Buneary, Munchlax, Woobat, Swadloon, Type: Null | bond 30 | the games' friendship |
| Budew, Riolu | bond 30, by day | the games |
| Chingling, Snom | bond 30, at night | the games |
| Tyrogue | Hitmonlee if ATK training > DEF, Hitmonchan if <, Hitmontop if = | the games |
| Eevee | Sylveon at bond 60; else Espeon at bond 30 by day, Umbreon by night; else by nature: TIDY Vaporeon, PLAYFUL Jolteon, GLUTTON Flareon, EASYGOING Leafeon, LAZY Glaceon | games, nature |
| Wurmple | PLAYFUL/TIDY Silcoon, others Cascoon | nature |
| Slowpoke | PLAYFUL/TIDY Slowking, others Slowbro | nature |
| Kirlia | GLUTTON/PLAYFUL Gallade, others Gardevoir | nature |
| Snorunt | PLAYFUL/TIDY Froslass, others Glalie | nature |
| Burmy | GLUTTON/PLAYFUL Mothim, others Wormadam | nature |
| Cosmoem | TIDY/LAZY Lunala, others Solgaleo | nature |

- **Day is 06:00-19:59**, the scene's own day, not the 00-06 sleep window.
- **Sylveon is bond 60**, because the games' Fairy-move condition cannot be met:
  Eevee learns no Fairy move in this game's move table. The games also ask
  affection, more than friendship, which is what the higher bond stands for.
- **The bond hint.** A creature held back only by its rule says so on the
  progress page ("NEEDS MORE BOND", "EVOLVES BY DAY") rather than "Ready".
- **The EVOLUTION page**, after progress on the creature's card, lists every
  next form with its condition and the creature's own numbers, marks what
  already holds in green, and frames the form it is heading for. A form not yet
  in the Pokedex is a silhouette named "???".
- **Only forms that can be drawn.** A form whose region pack is missing is not
  offered, as upstream does for Eevee. If that leaves a nature with no form, the
  first nature form that can be drawn stands in.
- **Branch targets do not hatch** (Hitmonchan, Hitmontop, Slowking, Cascoon,
  Gallade, Froslass, Mothim, Lunala): they are reached by evolving. Single bond
  targets such as Pikachu and Snorlax keep upstream's rarity.
- **Waiting for stones (Phase 5):** Gloom to Bellossom, Poliwhirl to Politoed,
  Scyther to Kleavor, Applin, Charcadet and Clamperl still evolve as upstream
  does. Regional-form branches (Meowth, Wooper, Yamask, Sneasel) and Shedinja are
  left alone.

### Sickness, medicine and coins

| What | Number |
|---|---|
| Can fall sick when | 2+ poops, weight over 50, or any need at 20 or below |
| Chance, while one holds | 2% per awake minute (about 50 minutes on average) |
| While sick | every need -1 more every 3 awake minutes; a care mistake every 2 awake hours; battle stats 90% (not HP) |
| Medicine | cures it; 3 to start, 30 coins each in the shop |
| Shop | POKE BALL 10, GREAT BALL 30, ULTRA BALL 60, medicine 30; never a MASTER BALL |
| Coins | wild win 5 (hard 10); gym win 10 + 2 per leader deeper (hard double); purse holds 9999 |
| Sick reminder | its own notification, 30 minutes after leaving the app sick, never in the night window |

- **Only awake minutes in the app count.** Asleep, or with the app closed (the
  board switched off), a sick creature stays sick but nothing else happens: no
  extra drain, no minutes toward a mistake, and it cannot fall sick. So a long
  absence can never stack days of mistakes, and the care reminder's forecast of
  the offline drain stays exact.
- **The header says "It feels sick..."** and a violet bubble with a cross sits
  opposite the poops; the card adds SICK after the nature.
- **Medicine and the shop are the first two rows of the bag**, above upstream's items. MEDICINE is lit
  only while something is sick, and does nothing (and is not used up) otherwise.
  SHOP opens the shop, whose back returns to the bag. The purse is under the title.
- **The shop** (fork.h section 22) also has its own tile in the menu, beside
  HELP; from there, back goes home. It is the bag screen in another mode: one
  row per thing sold, with what you carry and the price, greyed when the purse
  cannot pay. A tap buys one; short of coins or with a full stack (99) it says
  so and spends nothing. Ball prices are Gen 1's over 20, the scale the
  medicine was already on (a FULL HEAL's 600 to 30).
- **The town's Mart** (android/TOWN_PLAN.md, phase 2) has the same shop
  behind its SHOP button, and back from it is the Mart. Only there, one row a
  day is `FORK_DEAL_PCT` (30%) off: 7, 21, 42 or 21 coins. The row comes from
  the date and is never stored; each block of four days deals every row once,
  in a shuffled order, and never the same row two days running. A card on the
  Mart's floor shows it, and the shop's row shows the list price struck out.
  The shopkeeper says one line about the pet: sick, hungry, dirty, sleepy or
  sad, in that order, at the pet's own bubble threshold (`FORK_SAY_LOW`, 25),
  or a compliment.
- **The town's cafe** (android/TOWN_PLAN.md, phase 3, `fork_town.h`) sells five
  treats, one per flavour (spicy, dry, sweet, bitter, sour), at
  `TOWN_TREAT_PRICE` (15 coins), eaten there. Every creature has a hidden
  TASTE, laid out as the games' 25 natures: 20 like one flavour and dislike
  another, 5 have no preference. It comes from the same hatch bits as the
  nature through a different hash, so it is never stored and does not follow
  the nature. Any treat fills 15 hunger; the liked one gives 20 joy and 2 bond,
  a neutral one 10 and 1, the disliked one 4 and none. Sick halves the joy.
  Only the first `TOWN_TREATS_DAY` (3) treats a day give joy and bond; later
  ones only feed. The menu marks what the creature has shown about each
  flavour (a heart, a cross, a tick, or ? for untried), and the first time it
  eats its favourite the card says LOVES <flavour> beside the berry (a neutral
  creature: once all five are tried). What it has tried is kept in the town
  record stamped with the creature's key, so the next creature starts from
  nothing. Upstream's three berries are a separate, older taste and unchanged.
- **The town's park** (android/TOWN_PLAN.md, phase 4, `fork_town.h`) is
  for play. Flick the ball (or tap the grass) and the pet runs for it and
  brings it back: each fetch gives `TOWN_PLAY_JOY` (5) joy and nothing else,
  up to `TOWN_PLAY_DAY` (20) a day, halved when sick; past that it still
  fetches. Below `TOWN_PLAY_ENERGY` (5) energy it will not run. A finger that
  goes down in the park's scene belongs to the ball until it lifts, so a
  flick there is never a swipe along the tabs. One to three wild creatures of
  the pet's region wander about, chosen from the date, the hour and the
  conditions, never stored: rain, a storm, snow and fog decide by themselves,
  otherwise the sky (sunny, day, dawn, dusk, night). Each condition favours
  three types, 70% of the time (fire, grass and ground in the sun; water, bug
  and grass in the rain; ghost, psychic and fairy at dusk; dark, poison and
  ghost at night; and so on). They come only from installed packs, always have
  art, and are never legendary or mythical. Tapping one is a hello: no fight,
  no catch. Every species seen joins the player's MET list, kept in the town
  record and shown on the park's sign. TRAIN opens the training menu over the
  park, and its games come back to the park.
- **The park's games** (community plan, phase D; `fork_parkgameui.h`, rules in
  `fork_fishing.h` and `fork_rhythm.h`, ported from johanvanhelden's fork):
  over the park the training menu lists FISHING and RHYTHM under the four
  trainers, each with its record; from HOME it is still the four. FISHING is
  five casts: tap to cast, wait for the float to dip (1.5-4 s), tap again.
  Within 380 ms is a big fish (4 points), 650 ms a good one (2), later a small
  one (1); a tap before the bite wastes the cast and after 1 s the fish is
  gone. RHYTHM is a 30 s round of notes falling down three lanes onto the
  notes of a jukebox tune that plays meanwhile (each note's lane is its pitch:
  low, middle, high); a tap within 90 ms of a note is PERFECT (2 points),
  170 ms GOOD (1), times the combo (x2 from 10 in a row, x3 from 25). Both
  harden by the training tier: fishing's windows shrink to 300 / 500 / 700 ms
  at tier 3, rhythm's to 60 / 120 ms, and its notes come closer (the tune
  moves from Route 1 to Pallet Town to the Pokemon Center). A round pays
  `TOWN_GAME_JOY` (10) joy for a full one (12 fishing points, 60 rhythm), less
  pro rata, times the tier's pay (x1.25-1.75), out of the same
  `TOWN_PLAY_DAY` (20) as the fetch; halved when sick. Rhythm adds bond, 1 +
  joy / 4. The first fishing round each day that lands a big fish also finds
  an item (the wild drop table). A round costs `TOWN_GAME_ENERGY` (4), never
  below the fetch's floor of 5, and needs what a fetch needs to start. BACK
  banks what was scored. The records, the find's day and the round count are
  a block at the end of the town record.
- **The town's Pokemon Center** (android/TOWN_PLAN.md, phase 5, `fork_town.h`)
  cures and reads. CURE appears beside LEAVE only while the pet is sick. It
  never uses a medicine from the bag: the first cure each day is free, and
  later ones that day cost `TOWN_CURE_PRICE` (`FORK_MED_PRICE`, 30 coins).
  The free one belongs to the player, not the creature, and its day is kept
  in the town record. So a sick creature with no medicine and no coins is
  never stuck for more than a day. `forkHeal()` clears the sickness through
  the same code as `forkCure()`. The nurse's bubble names the first problem
  the Mart's shopkeeper would notice (`townClerkLine()`). Her CHECK-UP card on
  the floor shows the lowest need (`townLowestNeed()`), the care mistakes and
  the card's own evolution line (`cardEvoStatus()`).
- **The town's stamp card** (android/TOWN_PLAN.md, phase 6, `fork_town.h`,
  `fork_stampui.h`) is the PLAYER tab's third pill, PLAYER | MEDALS | STAMPS,
  and the stamp count on the town map's plate opens it too. Sixteen stamps,
  a row of four per place (`TOWN_STAMP_DEF`): Mart = first visit, 10 visits,
  a purchase there, the day's deal; cafe = first visit, a treat, 10 treats, all
  5 flavours; park = first visit, 10 fetches, 10 and 25 species met; Center =
  first visit, 10 visits, a cure, 3 cures. A stamp is DERIVED from the town
  record's counters (`townStampOf()`), so a save from before the card already
  holds what it earned, announced by one banner at the next 30 s poll. Only
  `stampSeen` (announced) and `stampPaid` (rewards given) are stored, so
  nothing is announced or paid twice. A full row gives its hat
  (`FORK_ACC_VISOR`/`CHEF`/`SUNHAT`/`NURSE`, appended after the charms and
  shown in the wardrobe's third row); the full card adds one to the player's
  medal total, once ever. Purchases count only when made at the Mart
  (`townMartBought()`, from the shop in `bagShop` 3). The town record grew a
  12-byte block (`TOWN_VERSION` 5); an older record loads with nothing
  announced or paid.
- **The town's friends** (android/TOWN_PLAN.md, phase 8, `fork_friends.h`,
  the list in `fork_townui.h`): every card the link room's lobby or a Den
  raid's table holds is kept, once per trainer id, by the loop's poll
  (`friendMeet()`), never the player's own. Meeting again refreshes the
  snapshot; a card now carries its trainer's live pet in its two spare bytes
  (`TrainerCard::lead`, derived in `forkCardMine()`, never stored). The list
  holds `FRIENDS_MAX` (24); a newcomer on a full list replaces a friend never
  played with before any with hearts, the one last seen longest ago first.
  On `FRIEND_VISIT_PCT` (60%) of days one friend's pet visits the park, chosen
  from the date alone by rendezvous hashing on the trainer id
  (`friendVisitor()`), never a species without art or a missing region pack.
  Tapping it gives one friendship point, once a day per friend
  (`friendPlay()`); hearts at 1, 3, 7, 14 and 30 points. It changes no pet
  stat. The list is its own record, `frnA`/`frnB` ("TPFR"), beside the card
  book, so the town record is not rewritten for it. The heart count on the
  town map's plate opens the list; a row opens the card sheet; the rim pages
  it. The console's `FRIENDS` prints it.
- **Live visits** (android/TOWN_PLAN.md, phase 9, `fork_visit.h`, the lobby
  and the shared park in `fork_townui.h`): VISIT on the friend list opens a
  LOBBY. There is no host: each phone listens on `NET_PORT`, advertises
  itself as `_tamavisit._udp` under "V-" and its trainer id, and looks for
  the others, and only trainers on its own friend list are offered or let in
  (a typed address lets in whoever answers there). Either phone calls the
  other; both calling at once simply meet. The socket locks onto the friend
  only once the visit has let them in (`netVisitPoll()`), and falls back to any
  port when `NET_PORT` is taken (two desktop emulators). In the park the
  friend's live pet stands where a snapshot visitor would; a throw goes to
  one pet or the other, alternating while both can play, and each pet's
  fetch counts only on its own phone (`townPlay()`, its own caps). GIFT
  offers the cafe's five treats for `TOWN_TREAT_PRICE` (15): the friend's
  phone eats it by its pet's own taste under the cafe's daily cap
  (`townTreatGift()`, nothing paid there), and the giver pays only when the
  answer says it was eaten. Throws and gifts carry sequence numbers and only
  a newer one counts, so a resend or an overtaken packet never acts twice.
  Playing together live gives `FRIEND_LIVE_POINTS` (2) friendship points for
  the day, once, counting a snapshot point already given (`friendPlayLive()`;
  the friend entry's tail grew a `liveDay`, and a phase-8 tail still reads).
  The visit lives while the Town shows the lobby or the park; any other screen
  ends it with a goodbye. A visit refuses while a raid or the link room holds
  the socket, and they refuse while it does (`NETFAIL_VISIT`).
- **Tips that say where items come from**, each shown once and kept in the
  record: in a wild fight the prompt strip reads "Tap BAG to throw a ball!"
  until the first throw; throwing the last ball queues an OUT OF BALLS banner;
  the first coins won queue one saying the shop takes them. Separately, the
  wild prompt says where to get balls *every* time the bag has none. The help
  gained a ninth page, ITEMS.
- **Sickness belongs to the creature**, by the same IV bits as the nature. A sick
  creature banked and brought back is still sick, and a new one is not. Only one
  sick creature is tracked: if a second falls sick, the first is forgotten.
- **Not in `items.h`.** Medicine and coins live in the fork's own record, because
  upstream appends to the item catalogue and our key would collide with theirs.
- **It takes its own medicine** after ten awake minutes sick, if there is one
  in the bag (see "The pet acting on its own").

### Steps

| What | Number |
|---|---|
| Joy | +1 per 250 steps today, up to 20 a day |
| Bond | +1 per 1,000 steps today, up to 3 a day, inside the game's own 20-a-day bond cap |
| Daily milestones | 500: POKE BALL. 2,000: POTION or GREAT BALL. 5,000: PROTEIN, IRON, CARBOS or ULTRA BALL. Each once a day |
| Trail ranks (steps ever) | ROOKIE, then WALKER 10,000, HIKER 50,000, TREKKER 100,000, RANGER 250,000 |
| Wild bonus (today's steps, full at 5,000) | shiny odds up to double the base (1/4096 to 2/4096); a ball's catch chance up to a tenth more (30% to 33%), never past 95% |
| Training | none: the gym ladder's balance stays upstream's |
| Streak | walking is not care: it never keeps the daily streak going |

- **Steps count while the game is closed.** The phone's step sensor keeps its
  own count; the game reads it when it opens, every 5 seconds while open, and
  at 23:59 by an alarm, so each day keeps its own steps. If that midnight
  reading does not come, those steps go to the next day instead.
- **Yesterday's last steps still count for yesterday.** They can arrive the next
  morning; they pay yesterday's milestones, but no joy or bond, since the
  creature was not walked today.
- **A reboot of the phone** loses the steps between the game's last reading and
  the reboot, at most a day's.
- **Nothing walked before you allowed it is counted.** The first reading is the
  starting point.
- **The permission is asked the first time the steps page is opened** (the
  third page of the creature's medals screen), not at launch. Refused, the page
  shows a button to ask again, which opens the app's settings once Android has
  stopped showing the dialog.
- **Where it shows:** today's count top right on the main screen, opposite the
  streak; a banner on the main screen for each milestone and rank; the page
  with the three milestones, what today's walk gave, how much of the wild
  bonus it has earned (WILD LUCK, 100% at 5,000 steps), the total and the rank.
- **An egg walks too.** Its milestones pay; its joy and bond wait for the
  creature, if it hatches the same day.
- The wild shiny bonus is not upstream's shiny bonus points: one of those is a
  whole percentage point, 40 times the base odds.

### Expeditions

| What | Number |
|---|---|
| Lengths | 15, 30 or 60 minutes |
| Energy | 10, 20 or 35, paid when it leaves; it cannot go without enough |
| Finds | 1, 2 or 3 |
| Walking bonus | one more find for 300, 600 or 1,200 steps walked while it was out |
| COAST | potions (60%), FULL HEAL (20%), POKE BALL, GREAT BALL |
| VOLCANO | PROTEIN, IRON, CARBOS (60%), POTION, SUPER POTION, GREAT BALL, ULTRA BALL |
| FOREST | medicine (30%), POKE BALL (30%), POTION, FULL HEAL, GREAT BALL |

- **Sent from Explore.** The title has two tabs, EXPLORE and EXPEDITION. On
  the second, the row picks the site, the pill the length, and SEND sends it.
  The scene behind shows the site.
- **Never asleep or sick, and it never comes back hurt.** Its needs stand still
  while it is out: nothing drains, nothing gets dirty, it cannot fall sick,
  fall asleep or make a care mistake. It still ages.
- **It finishes with the app closed.** The trip is in the fork's save, and the
  closed-app catch-up leaves the minutes it was out undrained. A notification
  says when it is back (its own channel), moved out of the night like the
  others.
- **While it is out**, the pet screen shows a sign with where it went and the
  countdown. The care buttons are greyed, it cannot join a battle (the party
  still can), take a training item, or be offered an evolution or a farewell.
  The menu and the other tiles all work.
- **Swapped out, released or replaced while out**, it is called back with
  nothing found.
- **A full bag** keeps what fits; a find that does not fit says BAG IS FULL.
- Evolution stones are not among the finds. Eevee's stone forms stay chosen by
  nature, as in Phase 2.

### Touching the pet

| Gesture | How | What it does |
|---|---|---|
| Stroke | back and forth across it, three legs of 30 px or more | +3 joy, +1 bond, music notes |
| Tickle | a quick wiggle in place, four short legs or more | +2 joy and a giggle; the 4th inside a minute annoys it: -3 joy |
| Double tap | a second tap within 350 ms | it hops, +2 joy (the first tap is the usual caress) |
| Poke | a tap on its head or its belly | a different reaction each; pays the usual caress, nothing more |
| Shake | three hard jolts within 0.9 s | dizzy for 4 s, -3 joy. Shaking again sways it again, but the joy is taken at most once per 30 s |
| Face down | held face down for 1.5 s | the screen goes off, as the board's power button; face up turns it on |
| Flick | one sharp flick of the phone, in a wild battle's BAG | throws the ringed ball, exactly as tapping it would: the same catch odds, no bonus |

- **Flick to throw** only counts while the wild battle's BAG is on screen and
  waiting for you, and only a flick from that moment: one made earlier is not
  saved up. The ringed ball is the one thrown last, or else the first ball on
  the page; the prompt above the bag names it. A shake throws one ball, not
  three. SETTINGS' FLICK THROW switch (the row the board uses for its step
  counter) turns it off, and a phone with no accelerometer never offers it.

- **At most 20 joy a day** from strokes, tickles and hops together, kept in the
  fork's save so closing the app does not reset it. Their bond goes through the
  game's own daily bond cap. Losses (annoyed, dizzy) are never capped.
- **Only on the pet screen, on the creature, awake and present** (not an egg,
  not asleep, not out on an expedition). A stroke over a sleeping creature does
  nothing, and still does not change screen.
- **It never takes a gesture the game already uses.** A swipe goes one way; a
  stroke has turned back twice, so it is told apart before the swipe checks. A
  finger still wiggling after 3 s is not the hold that offers to release it.
- **Face down puts it to bed only at night**, because it is the board's power
  button: the screen off with the hour in 00:00-06:00 is what sends it to sleep.
  At noon the screen just goes dark.

### The pet acting on its own

| What | When | What it does |
|---|---|---|
| Self-medication | sick for 10 awake minutes, medicine in the bag | uses one medicine and is cured, with a banner. No medicine, no cure |
| Self-care | on charge and untouched for 10 minutes | every need under 40 goes up to 50 |
| A nap | content and tired: energy under 35, 35 in 100 of its choices (LAZY 50); under 60, 8 (LAZY 23); a rested LAZY one still 8 | sleeps where it stands for 9 s |
| A hop | content, joy 70 or more (15 in 100; a PLAYFUL one 25, from joy 50) | hops |
| A visit to the mess | content, poops on screen (15 in 100; a TIDY one 35) | walks over to them |
| A speech bubble | a reason (below), on the pet screen | one short line above its head for 4.5 s |

- **Self-care is not care.** No bond, no streak, no heart, and care mistakes
  stay as they are. It is on by default; settings has a switch under RESET
  GAME to turn it off.
- **The phone's screen timing out pauses the app**, so self-care runs in two
  places: live, with the app open, and on coming back, when the phone was on
  charge both when the app went to the background and when it returns, at
  least 10 minutes later. When the app left is kept in the save, so a process
  Android killed meanwhile still counts. Unplugged in between cannot be seen
  and is forgiven; plugged in only after leaving does not count. It runs after
  the offline catch-up, so that catch-up's floors still apply first.
- **The bubbles say something only with a reason**, by priority: sick,
  hungry, tired, dirty, bored (each under 25), a mess (two poops or more),
  just woken up, having looked after itself, and yesterday's walk (1,000 steps
  or more, once a day). Never in its first 15 s on the pet screen, never two
  within 3 minutes, the same reason not again within 15, and never asleep,
  away, as an egg or over a touch reaction.
- **The planner adds to upstream's**, which still runs every time it picks
  nothing (at least 20 in 100), so the creature still wanders and gestures as
  before. Sitting stays out for upstream's reason (the sprite faces away), and
  the weather has its own bubble (see "The weather").

### The world from the clock

The scene follows the real day, the season and the calendar. **Only the look
changes**: sleep keeps the fixed 00:00-06:00 window, and the evolutions that
want day or night keep 06:00-20:00. The exceptions are the holiday gifts and
the standby clock below.

**Where the phone is comes from its time zone, not its location.** The IANA
time zone database records each zone's main city ("Europe/Madrid" is Madrid),
so the app looks the zone up in a table (`zone_coords.h`, written by
`tools/gen_zone_coords.py`). It needs no permission and sends nothing anywhere.
A zone with no city ("UTC") draws the old fixed hours and no seasons.

| What | Rule |
|---|---|
| The sky | night, dawn, day and dusk from today's sunrise and sunset (NOAA's equations, within two minutes of the almanac). Dawn runs from 30 min before sunrise to an hour after; dusk is the mirror. Where the sun never sets it is day all day; where it never rises, night |
| The moon | drawn in its real phase, lit on the side it is lit from where you are |
| Seasons | by month and hemisphere (Dec-Feb is winter in the north, summer in the south); none in the tropics. Spring: petals and flowers. Summer nights: fireflies. Autumn: falling leaves, rust-coloured ground. Winter: frost, snow on the hills, light snowfall |
| Holidays | New Year (1 Jan), Valentine's (14 Feb), Easter Sunday, Halloween (31 Oct), Christmas (24 and 25 Dec), the player's birthday, the creature's hatch day. Each decorates the scene and the creature greets the player once that day (after "I'm sick", before everything else) |

**Gifts**, once a year each, the first time the app is open on the day:

| Holiday | Gift |
|---|---|
| New Year | 100 coins |
| Valentine's | a Hyper Potion |
| Easter | 3 Great Balls |
| Halloween | 2 Ultra Balls |
| Christmas | a Protein, an Iron and a Carbos |
| Your birthday | a Master Ball |
| Its hatch day | 50 coins |

- **The birthday is set on the player card**: the cake chip on the PARTY line
  opens the phone's date picker. Only the month and day are kept. A 29 February
  birthday is kept on the 28th in other years.
- **The hatch day** is stamped the first time the app sees a creature, as
  today less its age. A creature brought back from the party carries an age
  that matches its level rather than its life, so its date is an estimate.
  Only an anniversary counts, never the day itself.

**The standby clock.** Plugged in and left on the pet screen for 90 s, the
screen becomes a large dim clock: the date, today's sunrise and sunset, any
holiday, the battery, and the creature small at the bottom. It moves a few
pixels every minute, so an OLED never shows the same image all night. A touch
brings the game back and does nothing else. On charge the app keeps the screen
awake so the clock can show. **While it shows, the creature is treated as if
the screen were off**, like the board's PWR button: at night it falls asleep,
and coming back wakes it. Without that, a night on the charger would keep it
awake and draining. The settings row under RESET GAME is split: SELF-CARE on
the left, CLOCK on the right; turning CLOCK off also stops the screen being
kept on.

`world_test` checks all of it: the sun against the almanac for four cities
and both poles, Easter against seven published dates, the moon against known
new and full moons, the gifts once a year through a restart, the standby clock
through the real sketch, and the settings and the birthday chip. The
emulator takes `--place LAT LON ZONE_HOURS`, `--date YYYY-MM-DD` and
`--bday M-D` with `--fork`, a `standby` shot, and `BDAY M D` on its console.

### Updates, and how a release is made

The app updates itself from this fork's GitHub Releases (`Updater.java`).

**The check.** At most once a day, when the app comes to the front, it makes
one GET of `api.github.com/repos/JacobDevine/TamaPoke/releases`, with a generic
user agent and nothing about the player or the save. It is the app's one
network call that is not switched on in settings, and it sends nothing GitHub
could tie to a person beyond the IP any request has. A failure is silent.

**The update.** A release tagged `android-<N>`, with N above the installed
`versionCode`, is offered in a dialog with its size. "Not now" skips that
version until a newer one appears. The APK goes to the cache, its length and
SHA-256 are checked against what GitHub publishes for the asset, and it is
handed to `PackageInstaller`. Android then shows its own install prompt, which
a sideloaded app cannot skip. The first time, the app opens Android's page to
allow TamaPoke to install apps BEFORE downloading, and carries on when the
player comes back: granting it from inside an install aborts that install
(`INSTALL_FAILED_ABORTED: User rejected permissions`), which is how the first
release lost its update on the S24. The save is kept: an update keeps the app's data, and the
install prompt sends the game to the background, which flushes it.

**Making a release.** On a branch: raise `tamapoke.versionCode` in
`android/gradle.properties` and write `android/release-notes/android-<N>.md`
for players. Merge to `main`, push it, then on `main`:

```bash
bash tools/release_android.sh <N>
```

It refuses a dirty tree, anything but `main` level with `origin/main`, a number
not above the last release or not matching `gradle.properties`, and missing
notes. It runs the host suites, builds `assembleRelease` with every region,
checks the APK's versionCode, its sprite packs and its signing certificate
against `android/release-cert.sha256`, tags, publishes, and checks GitHub's
digest for the uploaded APK. **The certificate is the debug key on the owner's
machine** (`~/.android/debug.keystore`): Android takes an update only from the
same certificate, so releases are built there, and losing that keystore means
every phone has to uninstall once (back up the save first).

A release build is not debuggable, so `adb run-as` cannot reach its save.
Installing a debug build of the same or a higher `versionCode` over it (same
key) brings that back.

### The weather

**Off until you turn it on.** It waits for the WEATHER switch in settings (the right half of the language row).
While it is off the app sends nothing anywhere, and turning it off forgets the
last report.

**What is sent, and to whom.** Once a switch is on, the app asks
[Open-Meteo](https://open-meteo.com) (free, no key, no account) for the current
weather at the time zone's city -- the same place the sun and the seasons use,
rounded to a tenth of a degree (about 11 km). Nothing else goes with it: no
identifier, no account, no location from the phone's GPS, and no location
permission is asked for. The request is
`api.open-meteo.com/v1/forecast?latitude=-27.5&longitude=153.0&current=weather_code,temperature_2m`.
Fahrenheit is asked for in the US and the few other countries that use it.

It is fetched only while the app is open: on opening it if the last report is
over an hour old, then every hour. A failed fetch is retried after 30 s,
1 min and 1.5 min, then every 10 minutes. A report over 3 hours old is not shown, so a phone that has been
offline draws no weather rather than this morning's.

| Weather (WMO code) | The scene | The creature |
|---|---|---|
| Clear (0-1) | as without weather | a sunny day: everybody +1 joy; a clear night: nothing |
| Cloudy (2-3) | grey sky, broken cloud, no sun or moon | nothing |
| Fog (45, 48) | pale sky, banks over the hills | Ghost and Dark like it |
| Rain (51-67, 80-82) | overcast, rain | Water and Grass like it; Fire, Rock and Ground do not |
| Snow (71-77, 85-86) | overcast, snowfall | Ice likes it; Fire does not |
| Storm (95-99) | dark overcast, heavy rain, lightning every 7 s | Electric and Water like it; thunder frightens the rest |

- **Joy, by the hour.** Once per hour on the clock, awake and at home, a
  creature that likes the weather gains 1 joy and one that does not loses 1.
  At most 4 up and 4 down a day, so the weather cannot stand in for care or
  run a creature down. A creature with one type that likes it and one that
  does not (a Fire/Water one in the rain) does not mind.
- **The bubble.** When the weather changes the creature says so once (and
  once more if the app was closed and reopened): "I love this weather!",
  "I don't like this...", or what it is ("It's raining!"). Not about a clear
  night.
- **The standby clock** shows it with the temperature: `RAIN  14C`.
- **Winter's light snowfall** (section 11's season) gives way to the report:
  with the weather on, it snows when it is snowing.
- Sleep, the drains and the evolutions do not change.

`weather_test` checks the WMO table code by code, each type against each
weather, the nudge and its caps through a restart, that a report is ignored and
the phone told to forget it while the setting is off, the rounding of what is
sent, the bubble, that the scene with the setting off is pixel-for-pixel the
scene without it, the sun going behind cloud, the lightning, the standby line
and the settings switch. The emulator takes `--weather WMO TEMP` with `--fork`,
and `WX WMO TEMP` / `WX OFF` on its console.

### The farm and the album

**The farm is the box made visible.** Banked creatures (the party and the box)
stay frozen exactly as upstream keeps them: nothing here ages, levels, trains
or feeds one, so the gym ladder's balance is upstream's. What changes is that
they can be seen.

- **The FARM tab.** The party screen's title is two tabs, PARTY and FARM. The
  farm is a field with up to 8 banked creatures wandering in it, the party
  first, then the box in slot order. With more than 8, the next 8 come out
  each day, wrapping, so everybody is out at least once every ceil(n/8) days.
  A tap on one makes it hop and shows its name, level and nature. Nothing on
  the tab changes anything. It does not show while a newcomer is waiting for
  a party slot.
- **Visitors.** On the pet screen, 40 s after arriving and then every 4
  minutes, one banked creature (any of them, at random) walks across behind
  the live one in 16 s, smaller and further back, with its name over it. Not
  while the creature sleeps, not for an egg or during a ceremony, and leaving
  the screen sends it home. With nothing banked, nobody comes.

**The album** remembers every creature whose life ended, newest first, three to
a page on the medals screen after the steps page: its name, the level it
reached, how it ended (FAREWELL, RETIRED for an early or repeated retire,
RAN AWAY, RELEASED), its medals, and the days it hatched and left. A runaway
and a release leave nothing else behind, so this is the only trace of them.
The newest 64 are kept; the count of lives ended keeps counting past that.
The hatch day is the one section 11 stamps, so a creature that hatched before
this build reads `?`.

It is its own save record, `albA` / `albB`, apart from the fork record (it is
about 2 KB and changes only when a life ends), and rides in every backup.
Each entry is written when the ceremony ends, before the party handover; a
ceremony replayed after a power cut is not entered twice.

`farm_test` drives all four endings through the real ceremony and checks the
dates, the dedupe, the cap, a restart, a later build's bigger entries and an
unknown species in them, the album pages, the daily turns, the FARM tab's taps
(a creature where it is drawn; the party's hidden BOX hub not answering; CLOSE),
the visitor's timing and drawing, and that none of it changes a banked
creature.

### Accessories

Eight small hats and ornaments, original pixel art (`fork_acc_art.h`). Looks
only: an accessory changes no stat, no drain and no battle.

| Accessory | Where it comes from |
|---|---|
| BOW | a coast expedition: 5 / 10 / 20% a trip (15 / 30 / 60 min) until found |
| GOGGLES | a volcano expedition, the same odds |
| FLOWER | a forest expedition, the same odds |
| CAP | the first trail rank, 10,000 steps |
| CROWN | 100 species registered in the Pokedex |
| WITCH HAT | Halloween's gift |
| TOP HAT | New Year's gift |
| SANTA HAT | Christmas's gift |

Each comes once ever, with a NEW ACCESSORY! banner; a holiday still gives its
usual gift beside it. The cap and the crown are checked every 30 s and on
coming back to the app, so a save that had already walked 10,000 steps or
registered 100 species gets them at once.

**The player owns them**, like the badges: the wardrobe outlives every
creature. What is worn belongs to one creature (stamped with its key, like an
expedition), so a creature that is banked, swapped out, released or replaced
stops wearing it and the next one starts bare. Banked creatures never wear
anything, and no upstream party or box code was touched for it.

**The WARDROBE** is a card page after EVOLUTION: two rows of four tiles. An
owned tile puts it on, or takes it off if it is on; a locked one shows its
silhouette and says how to get it; a tap anywhere else closes the card.

**Where the head is.** The sprites have no head anchor, so while a frame is
drawn the game notes the first row at least a quarter as wide as the frame's
widest, and the span of the band just below it (a tenth of the frame). A thin
crest, an antenna or two ear tips poke above that row and are skipped: the
first version sat on them, and on the S24 a sleeping Blaziken's crown floated
on its crest. Hats sit centred on the band, the bow and the flower on its
right end, the goggles across the brow. It follows every frame of every
animation, on the pet screen and in the card's portrait. Odd shapes can still
put it in the wrong place. Nothing is drawn on the board, where the switch is
off.

The fork record grew by 7 bytes at its end (`FORK_OFF_ACC_*`): a record from
before this reads as an empty wardrobe, and one naming an accessory it does
not own (or one a later build added) reads as wearing nothing.

`acc_test` covers the art and the strings in all seven languages, the record
and its prefix rule, every source, wearing across creatures and a reload, the
head anchor, the drawing on the pet screen (only on the head, and exactly the
bare picture again once taken off) and the wardrobe's taps. Each guard was
negative-checked by breaking the code.

### Card frames

A border round the player card's header (the avatar, the name and the three
lines under it), unlocked by the Pokedex count. Looks only.

| Frame | Registered |
|---|---|
| NONE | always |
| BRONZE | 25 |
| SILVER | 100 |
| GOLD | 250 |
| CRYSTAL | 500 |
| MASTER | every species (`DEX_COUNT`, 1025) |

**The FRAME chip** sits under the header, across the card's width, with a
swatch and what the next frame needs ("NEXT AT 250"). A tap moves to the next
open frame, wrapping through NONE; a locked one is never offered. The badge
rows moved down by the chip's height to make room.

**Unlocked is derived, not stored**: a frame is open while the count reaches
it, so there is nothing to migrate or get out of step. Only the choice is
stored, and 0 (never chosen) shows the best open frame, so a player who never
touches the chip always shows their best. A choice that is no longer open (an
older save restored) shows the best open one instead. The best frame newly
open is announced once with a NEW CARD FRAME! banner, checked every 30 s and
on coming back to the app: a save that already has 300 registered hears about
GOLD once, not BRONZE, SILVER and GOLD.

The fork record grew by 2 bytes at its end (`FORK_OFF_FRAME`,
`FORK_OFF_FRAME_SEEN`); a record from before this reads as "the best open" and
nothing announced.

### The scrub

The BATH button starts a scrub instead of washing at once: 3 to 9 dirt spots
(more the dirtier the creature) sit on its own pixels, and rubbing a finger
across them wipes them off, one point of dirt for each pixel the finger moves
within 34 px of a spot (100 a spot). A TAP on a spot wipes 50 of it, so two
taps clear one: playtesters tapped the dirt and saw nothing happen, and the
obvious attempt should work, just slower than rubbing. Each spot has a thin
pulsing ring so a small one still reads as a target. The creature stands still
meanwhile, and the status line says "Rub off the dirt!".

**The ghost finger.** After 1.5 s with no finger on the glass, a hand appears
and rubs the first spot that still has dirt. It goes the moment a finger
touches and comes back after the next idle, so it never gets in the way of
somebody who already knows. The same hand teaches the type ritual (below);
both read their gesture from `fork_hint.h`.

- **Every spot gone** runs upstream's bath exactly: the bubbles, the pose,
  hygiene to 100, the poops cleared and its bond point. On top of that, 4 joy,
  inside the same daily cap as strokes and tickles.
- **Stopped early**, by a tap off the creature, 20 s passing or leaving the pet
  screen: hygiene rises by the share wiped of what it lacked (half the dirt
  from hygiene 40 gives 70). No bond, and the poops stay.

While a scrub runs it takes every finger on the pet screen, so a wide rub is
never read as a swipe to the next tab or as a stroke. A finger that began on
the scrub stays the scrub's until it lifts, even if the last spot goes under
it; the first version handed the rest of that rub to the gesture code, which
read it as a swipe up and opened the card. The one exception is a TAP on the
evolve, farewell or runaway button, which is drawn over the creature: it stops
the scrub (paying what was wiped) and is answered. Swallowing it let a player
scrub on "behind" an evolve button that did nothing. The board keeps its
instant bath.

### The help

One page per tab on the tile axis, saying what each gesture does there, after
a first page on the gestures that work everywhere: eight pages, five lines
each, in all seven languages. It is a paged screen like the others: a tap or a
swipe up turns the page, a swipe down on the first page or Back closes it, and
a tap on the last page closes it.

- **From the menu:** a HELP tile beside RETIRE in the pull-down shade (RETIRE
  takes the left half). It opens on the pet's page, which is where the shade
  is pulled from.
- **Once by itself** when a new save picks its starter, on the gestures page.
  An existing save is never shown it unasked: the trigger is choosing the
  starter, which it has already done. Seen is a flag in the fork record
  (`FORK_FLAG_HELP_SEEN`).

The pages use the tabs' own names, and `smaller_test` fails if the help's
order of tiles ever disagrees with the tab bar's, so a tile always opens on
its own page. The square board never shows it: its menu has no room for the
tile and its first run is upstream's.

`smaller_test` covers all three: the strings in seven languages, the frame
rules, the record and its prefix rule, the chip's tap, real fingers winning a
scrub (with rubs wider than a tab swipe) and abandoning one, the time limit,
leaving the screen, the creature standing still, the board's instant bath,
the help opened by a starter tap and by the menu tile, paging, closing, and
RETIRE still being RETIRE. Nine guards were broken on purpose and each failed
it. The type minigame the plan listed was already upstream's: the training
sheet's type quiz.

### Training by level

The two stat trainers get harder as the creature levels, and pay more in step:
a harder game paying the same would only punish levelling (owner,
2026-12-03). One tier, from the live creature's level when the game starts,
answers both, so the difficulty and the pay can never disagree:

| level | tier | the bag (ATK) | the reaction test (SPE) | pay |
|---|---|---|---|---|
| 1-24 | 0 | hangs still, any tap is a hit | first window 1100 ms, floor 380, target 46 px | x1 |
| 25-49 | 1 | swings 40 px, one swing in 2.6 s | 980 ms, floor 350, 42 px | x1.25 |
| 50-74 | 2 | swings 70 px, 2.0 s | 860 ms, floor 320, 38 px | x1.5 |
| 75-100 | 3 | swings 100 px, 1.5 s | 740 ms, floor 290, 34 px | x1.75 |

(Pixels are the board's scale; the phone draws them larger.)

- **The bag**: from tier 1 only a tap on the swinging bag (chain to bottom,
  with a 16 px margin) is a hit. A miss does nothing. It runs along a rail
  under the HUD, its rope straight down: a rope slanting from a fixed hook
  only 30 px above it read as a flat line on the phone.
- **The reaction test**: each window still shortens by 32 ms a hit, down to
  its tier's floor. 290 ms stays above a reaction plus a reach across the
  screen.
- **The pay**: the stat gain (hits / 4 on the bag, hits / 2 on the reaction
  test) AND the per-session cap of 18 are both scaled, so a full tier-3
  session can give 31. Rounded down. The IV-bound ceiling (`trMaxFor()`) is
  unchanged, so the creature's ceiling is never higher, only the road to it
  shorter. Bond follows the gain as before, inside its daily cap.
- **The HUD** shows the multiplier ("x1.75") in amber where the ball game
  shows its lives. Nothing at tier 0. It has no words, so no strings to
  translate.

Neither the type quiz nor the ball game changed: they pay joy and bond, not a
stat. Gym rewards (`rewardTraining()`) are not a minigame and are unchanged.
With the switch off every tier is 0, so the board's games are its own.

`trainlevel_test` covers it: the tiers, the pay through the real `Pet` (with
the switch off as well), the bag refusing a tap off it and counting every tap
on it, a whole bag session paying x1.75, the reaction test's window and target
and a tap that hits at level 10 and misses at 80, and the HUD. Six guards were
broken on purpose and each failed it.

### The type ritual

Once a day the creature wants a little ritual that belongs to its type. A
sparkle in its type's colour waits at its left, half way up; tapping it starts
the day's ritual. The creature steps to the middle and stands still, the
header says what to do, and the ritual's name, its progress and a 45 s clock
sit under the header. Each type has its own:

| Type | Ritual | What you do |
|---|---|---|
| Normal | Play fetch | flick the ball away; it is brought back, four times |
| Fire | Stoke the flame | flick up to stoke; keep the heat in the green band 5 s, past 100 it flares and loses ground |
| Water | Bubble bath | pop 10 rising bubbles |
| Electric | Charge up | rub it fast (slow rubbing charges nothing) until the battery is full; it leaks meanwhile |
| Grass | Water it | hold the can over its head 4 s; a flower grows there |
| Ice | Snow friend | pat the snow pile 12 times into a snowman |
| Fighting | Sparring | hit the pad that lights, 8 times; the dark one or a slow hit is a miss |
| Poison | Stir the brew | three laps round the cauldron (wiping across it is not stirring) |
| Ground | Dig for treasure | drag down from the mound until the treasure glints |
| Flying | Breeze | flick side to side to keep the pinwheel spinning |
| Psychic | Mind link | repeat the orbs' order, 3 then 4 then 5; a wrong orb shows it again |
| Bug | Fireflies | join them 1 to 5 in one stroke; letting go starts again from 1 |
| Rock | Stack stones | drag three stones onto the pile |
| Ghost | Lantern | the scene goes dark; hold the light on each of three wisps |
| Dragon | Roar | hold, and let go while the gauge is in the green, three times |
| Dark | Hide and seek | watch which shadow it hides under, three rounds, faster each time |
| Steel | Polish | rub in little circles (back and forth does nothing) until it shines |
| Fairy | Stardust | paint a sparkle trail across the sky above its head |

**The ghost finger** (`fork_hint.h`, as in the scrub): after 1.5 s with no
finger, a hand performs the ritual's gesture on its real props: it flicks the
fire three times in a row, taps the pad that is lit, strokes through the
fireflies in order, drags a loose stone to the pile, holds the roar and lets go
in the green. Near the ground it points down from above, so the lower panel
does not cover it. The two memory games are never answered: in MIND LINK and
HIDE AND SEEK the hand only points from one orb or shadow to the next without
pressing, and is off while the order or the shuffle is shown. `ritual_test`
FOLLOWS the hand (it reads one loop ahead, then plays it as a real finger) and
fails any ritual where doing what the hand does makes no progress. That is how
the fire got its three flicks: one flick a loop adds less heat than a loop
loses.

A two-typed creature alternates: its first type on even days, its second on
odd ones. Each ritual is played with a finger, on the scene, around the creature;
while it runs it takes every finger that starts on the scene, so a flick is never
a tab swipe, a stroke or the hold.

**Finishing it** pays, once a day for the player (whoever does it):

- 20 joy and 3 bond, the bond inside upstream's daily cap. As the day's first
  care it is also upstream's daily care, with that bond too.
- **The glow** for the rest of the day: the creature that did it has its type's
  twinkles circling it, and every 3 awake minutes a point of each need comes
  back, so it drains about a third slower. Care only, like natures: no battle
  stat. Stamped by its key, so another creature swapped in does not glow.
- **The streak**: days in a row, kept with the best on the card's CHARMS page.
  Missing a day starts it again at 1. On each week's 3rd day it gives 25 coins,
  on the 5th a medicine, and on the 7th the **charm** of the type that day's
  ritual was for, or 60 coins once that charm is owned.

**Running out of time pays nothing and spends nothing**: a banner says so and
the sparkle comes back. The close button at the end of the progress bar, a tap
off the scene (the header, the lower panel, the tab bar), Back and leaving the
pet screen all stop it the same way. There is no back arrow on the pet screen:
its top-left corner holds the care streak's badge.

**The charms** are 18 accessories, one per type (a party hat, a flame crown, a
droplet, a bolt, a leaf crown, a snowflake, a headband, a mushroom cap, a miner's
helmet, a feather, a gem circlet, antennae, a stone helm, a wisp, horns, a mask,
a gear and a star tiara), worn like the others. They have their own card page
after the wardrobe, six across and three down, each tile underlined in its
type's colour. Their bits go in a second word of the record (the first sixteen
accessories fill `accOwned`), so no existing accessory moves.

Kept in the fork record: the day it was last done, the streak, the best and the
glowing creature's key, and the charms' word. A record from before reads as
never done.

`ritual_test` covers it: the strings in seven languages; all 18 rituals finished
by a player following each rule and NOT by one who does nothing (each runs out
and pays nothing); a rule broken on purpose for every one of them (a flare, a
wrong orb, a wrong shadow, letting the fireflies go, a slow rub, back-and-forth
polishing...); what finishing pays, once a day; the glow measured through the
real tick; the streak's reset and each weekly gift; the record and its prefix
rule; and real fingers through the sketch: the sparkle, wide swipes that stay
with the ritual, Back, the close button, a tap on the care buttons, one ritual
played to the end, every ritual drawing its scene, and the charms page.
Eight guards were broken on purpose (the glow, the streak's reset, once a day, the finger routing, the charm's type, the record's second word, ELECTRIC finishing, Back) and each failed it.

### Mythicals

Upstream's dex puts the 23 mythicals (`MYTHICAL_DEX` in `fork_forms.h`) in the
legendary tier (and had PHIONE evolve into MANAPHY at 30, the wrong way round:
in the games MANAPHY breeds PHIONE, which never evolves -- `dex_data.py` drops
it, so both are plain legendary-tier mythicals), so Explore offered one in roughly every 200-800 encounters and
a legendary egg could be one. The fork takes them out of **every random pool**:
the wild picker, the egg roll and the egg's region swap all ask the one
`forkMythicalBarred()` (`fork.h` section 21). Legendary eggs and wild
legendaries still come; only the mythicals are gone from them.

Each is earned instead, by a way of its own. One table in `fork.cpp`
(`FORK_MYTH_EARN`) holds them all, and the Explore encounter, the Pokedex hint
and the egg all read it through the same "is it met" function:

| How | Mythical |
|---|---|
| complete Kanto's Pokedex | MEW |
| ...Johto's | CELEBI |
| ...Hoenn's | JIRACHI, then DEOXYS |
| ...Sinnoh's | MANAPHY |
| ...Unova's | GENESECT |
| ...Kalos's | DIANCIE |
| ...Alola's | MAGEARNA |
| ...Paldea's | PECHARUNT |
| ...the whole dex | ARCEUS |
| be out between 00:00 and 06:00 | DARKRAI |
| 7 days running of rituals done by a GRASS creature | SHAYMIN |
| ...a FIRE creature | VICTINI |
| ...a GHOST creature | MARSHADOW |
| ...an ELECTRIC creature | ZERAORA |
| walk 50,000 steps in all | MELTAN |
| walk 25,000 steps with a MELTAN as your pet, at level 30+ | MELMETAL (it evolves) |
| beat Unova's Champion on Hard | KELDEO |
| beat Kalos's Champion on Hard | VOLCANION |
| win an adventure with another player in it | MELOETTA |
| ...a Hard one | HOOPA |
| say farewell to a MANAPHY | PHIONE (the next egg) |

"Complete" means every species in the region that can be drawn, apart from the
mythicals themselves, is in the Pokedex's ALL view. So Kanto asks for 150, not
151. Every one of those can be met in Explore, and `mythical_test` proves it
against the real wild picker. ZARUDE has no art and so no way.

**DARKRAI is a window, not a latch**: it is due only while the clock reads the
night window (`isNightHour()`, the auto-sleep hours). Everything else, once met,
stays met:

- **A ritual run counts the creature, not the ritual.** Each type has its own
  run: a day's ritual, whichever one it was, adds a day to the run of each of
  the creature's types and ends the others. A GRASS/POISON creature's ritual
  alternates between its two types but both runs grow. A missed day ends every
  run, as it ends the streak. Reaching 7 latches that type for good, so a run
  broken later never takes back a mythical already due.
- **MELTAN's walk** counts steps that arrive while it is the live pet, stamped
  by the creature (`FORK_OFF_MELTAN_*`): swapping it out and back keeps its
  count, and another MELTAN starts its own. It is a fork evolution rule
  (`EVC_STEPS`, from `gen_evo_rules.py`'s `OVERRIDE`), so the card shows
  WALK n/25000 and the hint says it is the walk that is missing. MELTAN's
  dex.h row now evolves at 30, changed in `dex_data.py` like PHIONE's.
- **A co-op win** is any adventure won that someone else played in: a guest's
  run, or a host's with a seat a person owns (AI companions do not count). It
  is latched when the run ends, on every phone in it.
- **PHIONE** replaces the egg after a MANAPHY's earned farewell. Releasing it
  or retiring it early does not count.

An earned mythical takes the **next Explore encounter in any region**, with
three perfect IVs (as a legendary hatches) and a line saying what it is. If it
gets away, or you run, nothing is lost: it comes back in 25% of encounters
(`FORK_MYTH_AGAIN_PCT`) until it is caught, so Explore stays usable while you
gather balls. Catching it puts it in the Pokedex, which is what ends it. The
"certain first time" is RAM only, so a restart makes the next one certain
again. The catch rate is the legendary tier's as before.

**Hard adventure bosses include a mythical only once you have it**
(`forkMythicalBossOk()`), so the first meeting is always its own way. The
record keeps only what nothing else in the save holds: the runs per type, the
types latched, the two co-op latches and the walking MELTAN.

On the phone, a mythical's Pokedex entry that you don't have yet shows how to
get it, with your progress where there is a count: COMPLETE THE KANTO POKEDEX,
GRASS RITUALS 3/7 DAYS, WALK 12345/50000 STEPS, BEAT UNOVA CHAMPION ON HARD,
and IT ROAMS IN EXPLORE once earned.

`mythical_test` covers the gate for all ten regions at every tier, eggs and the
region swap, each with a companion proving the pool did reach a mythical with
the switch off; completion with and without the last species, and without the
region's pack; a whole Pokedex earning each dex mythical once; every drawable
mythical having exactly one way; the 25%; and the real `startWildBattle()`.
Part 2 adds, each through the real state: DARKRAI on both sides of 06:00 and
00:00; seven real rituals by a GRASS/POISON creature, a missed day, and a FIRE
creature's day; the 49,999th and 50,000th step; a MELTAN that has not walked,
another MELTAN's count, and `Pet::evolve()` into MELMETAL; the Champion on easy,
the last Elite 4 on Hard and the Champion on Hard; solo, AI-only, lost, hosted
and guest runs through `advFinish()`; release, another creature's farewell and
MANAPHY's, hatching PHIONE, and the next MANAPHY once it is had; the boss pool;
the record's prefix rule; and every hint in all seven languages at 30
characters or fewer. Every one of those guards was broken on purpose and failed
it.

### LAN battle, phone to phone

Upstream's LAN BATTLE (the button on the gym chooser) pairs two boards over
ESP-NOW. The phone has no ESP-NOW, so it pairs over **UDP on the same Wi-Fi**
(plan step 12e). `link.cpp`, the protocol, is unchanged apart from one fix
below; only the transport and the pairing differ. A board and a phone cannot
fight each other.

- **HOST** opens a UDP socket on port 47474 and advertises itself over NSD
  (`_tamapoke._udp`) under the trainer name. The screen says it is waiting and
  shows the phone's own address. It waits as long as the player does: the
  link's 20 s pairing timeout starts only once a guest has arrived.
- **JOIN** lists the hosts NSD finds, one row each. Nothing is sent until one is
  tapped. **TYPE AN ADDRESS** opens the phone's own text dialog (the game's
  keyboard has no digits) for a network that blocks multicast, or for the
  Android emulator, which can reach a phone through its NAT but cannot be
  found by one. So the emulator can only ever be the guest.
- The host locks onto the first guest that reaches it and ignores everyone
  else, as the board locks onto a MAC, so two pairs on one network do not
  join each other's fights.
- Discovery is `Net.java` (with a multicast lock, only while pairing). The
  socket is `phone_net.cpp`, plain POSIX, so the desktop emulator runs it too:
  `tools/emu/tamapoke-emu --net`, then `JOIN <address>` on its console.

**Fixed upstream on the way:** the hello carried `peerName` as the sender's
name, but that field holds the PEER's name as soon as their hello arrives, so
every resent hello told the peer its own name. A phone host only speaks once
it has heard the guest, so there the guest always saw itself as the rival.
`Link` keeps its own name now (`myName`), and `lossy_test` checks the names
after resent hellos.

**And a second one, which a board pair would hit too:** once both sides were
READY, or the host was thinking over its move, nothing was outstanding, so
nothing was sent -- and each side gives up on silence after 12 s. Reading the
READY screen for 12 s ended the fight as "the rival left" on both phones, the
first time it was tried. `tick()` sends an empty `LM_PING` whenever it has
nothing else to resend (`LINK_PROTO` 2 -> 3), and `lossy_test` sits a minute
on READY and a minute mid-turn over the lossy channel.

`net_test` drives the socket over localhost (the waiting host, the lock, the
stranger dropped, the address parsing, the host list). `netlan_test` drives
the real LAN screen with the real socket against a second "phone" in the test,
as both guest and host, and checks that with no phone transport the board's
screen is unchanged.

### Battle and trade, phone to phone (the link room)

On the phone the gym chooser's button reads **BATTLE & TRADE**, and it opens a
room that works the way an adventure with friends does (plan Phase 15). The
board keeps upstream's LAN screen, where the team is picked before pairing.

- **HOST or JOIN first**, with nothing chosen. HOST waits and shows the phone's
  address; JOIN lists hosts by trainer name, with TYPE AN ADDRESS as before.
  It is the same socket, port and NSD service as the LAN battle above.
- **The lobby.** Once the two phones meet, each sees both trainers and their
  teams. Arriving picks the team the picker would default to, so the host can
  press **BATTLE!** straight away; CHOOSE TEAM opens upstream's picker to
  change it (OK goes back to the lobby, and the other phone sees "busy" while
  it is open). Only the host starts, and only when both have a team, nobody is
  busy and no trade is on the table.
- **The fight is upstream's**, unchanged: both phones build a `Link` from the
  chosen team and pair over the room's socket, and the battle opens by itself.
  Afterwards both land back in the lobby, still connected.
- **TRADE.** Each side offers one creature from the party or the box (never the
  live pet), sees the other's (sprite, name, level), and confirms that pair.
  Changing either offer voids both confirmations. The received creature takes
  the given one's slot, the party and box are saved as one record, and it is
  registered in the CAUGHT Pokedex. A kept form travels with it.
- **Trade evolutions.** KADABRA, MACHOKE, GRAVELER, HAUNTER, ONIX, SCYTHER and
  17 others evolve on arrival, as in the games, when the target's region pack is
  installed. The list is `fork_trade_evo.h`, generated by
  `tools/gen_trade_evos.py`: a species is in it only if the games evolve it by
  trade AND its single `evolvesTo` in `dex.h` is that target.
- **The host commits a trade.** It applies its half when it holds both
  confirmations, then tells the guest, which applies its half; the guest keeps
  the pair it confirmed even if it withdraws a moment later, because the host
  may already have committed. The one gap no radio can close: if the guest
  vanishes in the instant after the host commits, only the host has traded. The
  host's screen then says the last trade may not have arrived.
- Back steps out one level: the trade list, the trade, the lobby (which closes
  the room and tells the other phone), then the screen.

`fork_pvp.h/.cpp` is the room's protocol (absolute state resent every 400 ms,
its own packet types `0x61..` routed by `phone_net.cpp` beside the Link's).
`pvpnet_test` drives two rooms over a bus that drops, duplicates and reorders,
including 20 trades in a row under 30% loss, each applied exactly once on each
side. `pvpscreen_test` drives the real screens and socket against a second
phone over localhost, as guest and as host.

### Adventures with other players

Plan step 12e parts 2 and 3. An adventure can have one host and up to three
guests on the same run, on the same Wi-Fi. `fork_raidnet.cpp` is the protocol
and, at its end, the game's side of it; `phone_net.cpp`'s raid mode carries it.

**Playing it.** The adventure tab shows HOST and JOIN under "WITH FRIENDS"
when the phone has a network to play over (never on the board).
- HOST starts a run at the chosen difficulty, priced as START is, and opens
  it. The lobby is the loan screen: each player picks one of their own three
  loans, a dot lights beside each seat as it picks, and the host's START lights
  once everyone has. Seats nobody joined are AI companions. The host's address
  is under the title, for a guest whose network hides it.
- JOIN lists the adventure hosts on the network by trainer name, or TYPE AN
  ADDRESS. It needs the price in coins (or the day's free run) but takes them
  only once the host's run starts for you.
- The host picks the doors. In a fight, a player who has chosen sees "WAITING
  FOR THE OTHERS", and each seat shows whose it is and whether they have
  chosen. Somebody who has not chosen 45 s into a turn, with everybody else
  ready, has the AI play that one turn for them.
- Catches and the keep are per player, as in the protocol below. The host's
  DONE waits until every connected guest has reached its own KEEP.
- A guest who loses the host sees LOST THE HOST with REJOIN (free) and GIVE UP
  (keeps what it caught). A host killed mid-run hosts the run again by itself
  when the app comes back; its guests REJOIN.

**Who you are.** A random number per device, in the app's storage next to the
save but not in it (`device.id`), so a save restored on a second phone does not
take the first phone's seat.

**The protocol:**

- **The host resolves everything.** Its `gAdv` is the run. A guest's `gAdv` is
  a MIRROR of it, drawn by the same adventure screens, and REMAPPED so the
  guest's own seat is seat 0 there: "seat 0 is mine" holds on every phone. A
  guest sends choices (a loan, a move, a catch) and never an outcome. Every
  call that would move a run refuses on a mirror.
- **The host sends absolute state**: the run as its own save record
  (`advEncode()`), plus who has chosen, the guest's own three loans and the
  last turn's narration, in one ~1 KB datagram. A guest that missed packets
  lands on the right run from the next one. Choices are stamped with the
  stage and battle turn, and resent until the host's state shows them taken.
  The host resends its state until each guest acknowledges that generation.
- **The lobby is the LOAN phase.** The host starts a run as a solo one starts
  (choosing the difficulty and paying), then hosts it. Each guest that joins
  gets a seat and three loans rolled for it. The host can start once everyone
  has picked. A seat nobody joined keeps its AI companion.
- **Each player pays for their own run.** A guest's first state marks that
  day's free run taken in the guest's own record, by the guest's own day.
  `chargeDue` asks the screen to take the coins after the mirror is saved.
- **Dropped and back.** A guest silent for 12 s is dropped: in the lobby its
  seat goes back to an AI companion, mid-run an AI plays it (the 12d team
  rules) and the seat stays the player's. The same player rejoins with the
  run id from its mirror, from any address, and gets the seat back. A killed
  guest's mirror is saved, so it knows whose run it was in. A killed host
  resumes its run with nobody connected, and its guests rejoin it. A guest
  that gives up keeps what it caught (as GIVE UP does) and says goodbye, so an
  AI takes the seat at once.
- **The catch and the keep are per player.** Every player gets a copy of each
  creature caught. The host waits for every connected player's swap decision.
  At the KEEP each phone keeps from its own mirror, and a KEEP state arriving
  after that keep was paid is not applied again (two separate guards, each
  enough on its own). `allSeen()` tells the host that every guest has the KEEP
  before it finishes.
- **The record grew a seat block** (`AdvNet`, appended): the role, the guest's
  seat, the run id, who owns each seat and their names. A record from before
  it reads as a solo run, and one cut off partway into it is refused.

**Found on the way: DITTO was a loan.** It is in the stage pool (fully evolved,
not legendary) but has no move in this game's table, so a DITTO seat counted
as decided every turn and never acted, in solo runs too. Stage foes and loans
now need an attacking move by the easiest difficulty's level, through the same
`moveUnlockLevel()` gate the moveset is built with; `advrun_test` checks every
species in the pool.

`raidscreen_test` drives the real screens with the real UDP socket against a
second phone in the test, once as the host and once as the guest: the lobby,
doors, turns, the turn deadline, a dropped guest, a killed host coming back,
REJOIN, a refused rejoin, the host's DONE waiting for its guest, and the price.

`raidnet_test` runs a host and up to four guest phones in one process, each
with its own run record and store swapped in while it runs, over a bus that
drops and duplicates packets. It covers the lobby, turns, catches, drops,
rejoins, both kinds of kill, refusals, corrupt states and a whole run with a
third of the packets lost.

### Held items

A creature can hold one item into a gym, wild or link fight (`fork_held.h`).
Each one is a Deep Den charm effect, built through the same `denModsApply()`
and applied through the same arithmetic as the Den's fight, so a held LEFTOVERS
and a Den LEFTOVERS heal the same amount. The Den ignores held items; its
charms are the run's version.

| Item | Effect | Price |
|---|---|---|
| LEFTOVERS | heals 6% of max HP at the end of each turn | 100 |
| FOCUS SASH | a knockout from full HP leaves 1 HP, once a fight | 90 |
| SITRUS BERRY | under half HP after a hit or a chip: heals 25%, once | 50 |
| ORAN BERRY | the same, 10% | 20 |
| LUM BERRY | cures an ailment or confusion, once | 40 |
| QUICK CLAW | goes first on its first action of the fight | 70 |
| MUSCLE BAND / WISE GLASSES | physical / special moves +10% | 70 |
| 18 type boosters (CHARCOAL...) | that type's moves +20% | 50 |

An item is not used up: the once-a-fight ones reset the next fight. The Mart
sells one a day (`heldOfDay()`, every item in turn over 26 days; never the
same two days running) from its fifth row, at list price. They are given and
taken from the HELD row under the live pet's moves on its card, or the HELD
chip on a party or box creature's sheet; a taken item goes back in the bag.

**Leaders hold items too.** The last creature of a trainer's team holds an
ORAN BERRY on easy and a SITRUS BERRY on hard; on hard the rest hold their
first type's booster. Measured by `helditem_test` on the hard Kanto ladder (a
team of starters at each leader's top level, both sides choosing smartly):
80% of fights won without the trainers' items, 73% with them, 82% with them
when your team holds LEFTOVERS.

**Stored apart from the creature.** `PartyMon` does not grow: the record
`hldA`/`hldB` maps a creature's key (its IVs and shiny bit) and its family's
first species to an item, so an evolution keeps it, plus the bag of held items.
An id this build does not know loads as nothing held. A link squad carries the
item in what was `LinkMon`'s padding (`linkBuildTag()` includes `HELD_COUNT`,
so builds with different items refuse each other); a trade carries it in the
lobby state (`PVP_PROTO` 3), and the given creature's item leaves with it.

## Things that were wrong the first time, and why

- **Taps vanished.** `handleTouch()` polls at most every 20 ms; the loop runs at
  vsync (~16 ms); `adb shell input tap` holds for ~17 ms. A press could fall
  between two polls. Every touch now goes through one queue in which a press
  change is held `TOUCH_HOLD_MS` (45) before the next may replace it.
- **The Back button** first shipped as its own per-frame scripted drag and
  failed for the same reason, then went through the touch queue as a real
  downward drag. Once a down-swipe paged back first, that drag would have
  turned Back into "previous page", so it calls `uiBackKey()` now: the
  down-swipe's back path with the finger's wake rules. On the main screen it
  sends the app to the background, as Back does in any app.
- **It was midnight at noon.** The board's RTC holds local time and the firmware
  reads the hour as `epoch % 86400`; the first build returned UTC.
- **It was a small disc in a tall black screen.** The first build masked the
  square to the round glass and scaled it to 96% of the width, nearest
  neighbour at x3.09 -- so every third pixel column was wider and text
  wobbled. Now the frame is shown square and edge to edge; menus, which clear
  to black and fill a disc, get their corners filled in the disc's colour;
  the bands above and below stretch the first and last rows (sky up, ground
  down); and scaling is nearest to the next whole multiple, then linear down
  the remainder. None of this touches the firmware.
- **Backgrounding is switching the board off.** The save is flushed, and on
  return the absence goes through `Pet::syncClock()` -- the offline catch-up with
  its floors. `emuClockSkipGap()` stops the same gap also reaching `millis()`,
  where `Pet::update()` would replay it as awake ticks with no floor.
- **Changing time zone aged the creature.** Local wall-clock seconds are what
  the firmware measures an absence in, so flying 10 hours east read as 10 hours
  away, flying west was refused as the clock going backwards, and daylight
  saving did either by an hour. The phone now keeps the zone the save was last
  written in (`phone_clock.cpp`, in its own NVS namespace in the same file),
  measures each absence in it, and only then adopts the new zone, moving the
  last-seen time with it so the jump is never counted. It checks on start, on
  return from the background and every 30 s while open. `phone_test` flies
  east and west and checks the age gained is the time really away.

## Verified

On an Android 15 (API 35) x86_64 emulator: first boot -> region -> starter ->
egg -> hatch; horizontal swipe to a tile; Back out of it; Back to background;
process killed while backgrounded and the save intact; clock moved forward
2 h, relaunch: level 1 -> 3, stats at the switched-off floors.

On a Galaxy S24 Ultra (arm64, camera cutout): every converted screen of the
phone layout, by finger and with adb taps, as recorded screen by screen in
`PHONE_LAYOUT_PLAN.md`, and scrolling. Time zones changed under the app with
`cmd alarm set-timezone`: Brisbane -> Tokyo and Tokyo -> Auckland while
backgrounded, Auckland -> Brisbane across a force-stop; each return measured
the absence in the zone it left in, and none aged the creature. The care
reminder with `-Ptamapoke.remindNow=true`: none while asleep; after droppings
had run hygiene down with food still high, "TORCHIC / Needs a bath!" (due in 11
minutes), cancelled on return, and opening the app 11 minutes later the
creature did read "Needs a bath!". The channel shows as "Care reminders".

Sound and the save backup, on the S24 (2026-11-11). Sound: `dumpsys
media.audio_flinger` shows the app's track at 16 kHz stereo, usage MEDIA, gain
0 dB and active in the foreground, frames advancing with zero underruns. While
the app is backgrounded the track is paused and its gain reads `-inf`. BACK UP:
the share sheet offers `tamapoke-save-<date>.tpsave` ("save" because no trainer
name was set). The file pulled from the app's cache passes the web installer's
own `verifyBackup()` (3097 bytes, as declared), which refuses it with one digit
changed. RESTORE of that file through the system picker: the dialog, the current
save copied to `Downloads/TamaPoke/` first, a relaunch, and the same creature.

**Not verified on the phone:** whether the sound is right to the ear, the
background -> foreground path with the process still alive over a real wait,
and anything longer than a few hours.

## Not done

- **No serial input.** The console commands (`STATS`, `PARTY`...) have no way
  in. `EXPORT`/`IMPORT` are covered by the save backup above.
- **No LAN battles.** ESP-NOW does not exist on a phone. `link.cpp` takes its
  transport as a function pointer, so Bluetooth or Wi-Fi Direct could be
  plugged in; a phone could not fight a board without more work.
