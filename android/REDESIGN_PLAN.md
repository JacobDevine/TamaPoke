# TamaPoke Android: the "chunky" redesign

Started 2026-12-05. The mockups are a Claude Design canvas, "TamaPoke — modern
redesign concepts" (https://claude.ai/artifact/WG9W3bD6TxMFAtiTAk8P7G, private
to the owner). This file is the working state, so a new session can continue
without that conversation.

## The look, in one paragraph

Pokemon-flavoured but original: a dark ink outline and a solid shadow under
every button, row and card (`uiChunkyBox()`), white surfaces, Pokeball red for
the tab bar, and type colours used as information (moves, typings). Pixel
sprites stay crisp. Care bars carry no numbers.

## Rules this work must keep (from CLAUDE.md, restated for this job)

- **Phone only.** Every change is gated (`forkFeatures()` plus a tall-screen
  check). The 466x466 board shots must stay byte-identical: capture
  `--shot` for every name in `tools/make_screens.sh` before and after, and
  compare. `main`, `dance`, `steps`, `game` and `battleanim` are timing-flaky
  (two runs of the SAME build differ), so check those by running twice.
- **Outlined boxes go through `uiBoxDraw()` / `uiBoxDrawL()`.** They draw the
  old flat fill+outline on the board and square screens, chunky on a tall phone
  screen. Do not hand-write `fillRoundRect` + `drawRoundRect` pairs in new
  phone code; call the helper.
- **New UI strings** are the 7-language, positional edit in `i18n.h` /
  `i18n.cpp` (or `fork_i18n` for fork-only text). ASCII only.
- Tests: `TAMA_SKIP_FIRMWARE=1 TAMA_TEST_BACKEND=host bash tools/emu/tests/run.sh`.
  `polish_test` (pressed states, the sliding tab disc) and `smaller_test`
  (nothing above the tab bar changes on a tap) are the ones the look touches.
- After any phone layout change: `bash tools/make_phone_screens.sh`.
- On the S24: `./gradlew assembleDebug -Ptamapoke.regions=all`, then
  `adb install -r` (keeps the save).

## Done (PR "Phone redesign, part 1")

- Tab bar: red, icons on dark discs, the current tab lifted onto a white disc
  and named; the disc slides (`uiDrawTabBar`, the old one kept as
  `uiDrawTabBarCream` for non-fork).
- Home: name + mood on a white plate (`uiPetPlate()`, `PT_PLATE_*`), white
  outlined sheet, chunky care bars with a colour key (`drawBarsTall`), tinted
  raised buttons (`drawButtonPhone`), the "!" nudge (`uiButtonNudge()`).
- Battle: chunky cells (`btlCellBg`), moves filled with their type colour with
  power and an x2/x4/x0 tag (`btlPhoneMoveCell`), chunky BACK bar.
- Every outlined box on tall phone screens via `uiBoxDraw()`; difficulty pills
  via `uiPillDraw()`.

## Done (part 2: the creature card as tabs)

- A type-tinted header (the creature on a pale disc, name, a level pill and
  type chips, temperament, nature and SICK, the berry, RENAME) over four tabs:
  STATS, MOVES, GROWTH, STYLE (`drawCardHead()`, `cardHead()`).
- **No tab variable.** The tab is the one holding `cardPage`
  (`CARD_TAB_FIRST[]`, `uiCardTab()`), so the menu's STATS row and anything
  else setting `cardPage` lands on the right tab. Under the tabs the stacked
  column carries on, cut to the tab's pages (`stackSub()`), so measuring,
  scrolling and tap location are unchanged.
- STATS: bars split natural / trained, scaled to the creature's best stat, three
  stars for the IV, then bond, weight, streak and age tiles. MOVES: the move
  picker's big rows. GROWTH: next level as a bar, the evolution line
  (`cardEvoStatus()`, shared with the board's progress page) and slip-ups,
  then the fork's evolution page (hidden for a final form). STYLE: the wardrobe
  and charms pages as they were.
- A sideways swipe moves between tabs and bumps at both ends; it used to close
  the card. A tap on the header or a miss below the content never closes it.
- Switch off, the phone keeps the old stacked column, which `tall_test` still
  checks; `cardtab_test` covers the tabbed card.

## Done (part 3: the menu and the name plate)

- **Menu (step 2).** Still the pull-down shade -- swipe up is the card, so a
  bottom sheet would have needed a new gesture -- with the mockup's content:
  the card as a full-width row (the creature, "or swipe up", a chevron), BAG /
  POKEDEX / JUKEBOX / SETTINGS / HELP as tiles with their icons on tinted
  discs, and RETIRE apart at the bottom, red-outlined, under a line saying
  what it will do. That line asks `Pet::retireIsFree()`, the rule
  `startRetire()` uses: red "it leaves for good, and the next one evolves a
  day later" while early, "it joins your team" once the farewell is earned or
  spent. The mockup's single line ("joins your team") was wrong for an early
  retire. Short phones (16:9) get a compact sheet that still clears the tab
  bar. `menuLayout().sheet`, `drawMenuSheet()`.
- **Name plate (step 3).** Taller: name and type chips with a menu button
  (three bars) top right, the mood, a level pill and the bar to the next
  level, then the minutes to it (hidden for a companion or at 100). The whole
  plate is the band that opens the menu; `uiMenuChevronRect()` is the button
  while the plate is up. `drawPetPlate()`, `uiPlateBarRect()`.
- `menuplate_test` covers both, switch off unchanged.

## Done (part 4: five tabs)

- The owner chose the merge (2026-12-05): **PLAYER, PARTY, HOME, EXPLORE,
  POKEDEX**. MEDALS shares the PLAYER tab and GYMS the EXPLORE tab, each the
  second of two chunky pills at the top of its screen (`uiDrawSubTabs()`,
  `uiSubTabRect()`, `uiSubTabsBot()`): PLAYER | MEDALS, WILD | GYMS. On the
  gym chooser the lit GYMS pill replaces the title; a gym ladder is a level
  deeper and keeps its back arrow, no pills.
- **`TILE[]` and the swipe are untouched.** The bar maps the seven stops onto
  five cells (`tabHome()`, `tabCellTile()`, `tabTileCell()`), so a sideways
  swipe still walks all seven, `uiTabCellRect(tile)` still takes a stop (the
  cell it lives in), and nothing upstream's axis touches needs merging by
  hand. The lifted disc follows the tab, so it stays put between two stops of
  one tab. Tapping the current tab goes to its first stop.
- Still only the current tab is named: five names do not fit at size 2
  (EXPLORE ran into POKEDEX; German is longer still).
- The stacked trainer and medals columns start under the pills
  (`stackBandRows()`); explore's own three-way row and the chooser's rows move
  down. A test aiming at a rect on the trainer card's overview adds
  `uiStackPageOy(0)`: that page no longer sits at canvas offset 0.
- `fivetab_test` covers it, switch off unchanged (upstream's seven cells).

## Done (part 5: labels on the home buttons)

- FEED / SLEEP / BATH / TRAIN inside each tile, under the icon (moved up 10 px),
  so the row's height and hit areas are unchanged. The light button names what
  a tap does: SLEEP while awake, WAKE asleep. Labelled in the raised, asleep
  and away states; switch off, no labels (`uiButtonLabel()` is null).
- Seven languages in `fork_i18n` (`FS_BTN_*`). UIF_SMALL is ~15 px a letter,
  so five letters is the budget: several translations are deliberately short
  (ES PESAS, DE ESSEN / RUHE / WACH, IT DESTA, PT DE PE, NL SLAAP / WEK).
  `fivetab_test` measures every label against its tile (80 px) in every
  language, both sleep states.

## Done (part 6: battle plates and the prompt)

- **Plates** (`btlPhonePlate()`): a white chunky card each, the name with
  "Lv.N" beside it in a softer ink, the foe's typing as pills, an HP bar with
  no ink outline (the hit's ghost still drawn into it), and under yours "HP"
  and the numbers. A status is a red pill (in place of "HP" on yours, a row
  of its own on the foe's). The board's plates (`btlSide()`) are untouched.
- **Prompt** (`btlPhonePrompt()`): "What will X do?" on a dark strip between
  the scene and the grid while the grid waits for you; it gives way to the
  narration and to a LAN wait. `btlLayout().sceneBot` moves up 46 px to make
  the band, with the switch on only. `FS_BTL_PROMPT` in seven languages.
- **Care bars**: no ink outline and no dark line where the fill stops (the
  owner's call). Only the home bars: `uiChunkyBar()` elsewhere is unchanged.
- `fivetab_test` checks the strip is drawn, fits an 11-letter name in every
  language, and that switch off there is none and the scene is as before.

## Done (part 7: the party as a list)

- Six full-width rows in place of the 2x3 grid (`drawPartyRow()`): the
  creature on a tile tinted by its first type, the name with a gold sparkle
  for a shiny, the species beside the type pills under a nickname (dropped
  when it does not fit), and "Lv" over the level, big, on the right. The
  typing is the one it fights with (`combatantFromParty()` +
  `forkSquadForm()`), so a kept fusion shows its own.
- **No LEAD mark**, unlike the mockup: the live pet leads a squad
  (`buildSquad()` puts it first), and it is not on this list, so a LEAD on
  slot 1 would be false whenever the pet fights.
- The first empty row says how many slots are free and what fills them
  (`FS_PARTY_FREE`, `FS_PARTY_FREE_WHY`); the others are only outlined. Each
  stays its own target, since a box creature waiting for a slot lands there.
- BOX and CLOSE share one row under the list, which is what buys the rows
  their height (`PT_ROW_MIN` 96, over the finger floor). Where no hub is
  drawn (a newcomer waiting, the farm) CLOSE / LET GO takes the whole row. A
  phone too short for six such rows keeps the grid. `partyTall().list`.
- `fivetab_test` covers it; `farm_test` finds the hub anywhere across now.
  Switch off: the grid, unchanged.

## Next steps, roughly in order

8. **Pokedex cards** tinted by type with the dex number; **Trainer card** as an
   ID card with one region's badge case at a time and a NEXT marker.

Each step: build, phone shots, board compare, host tests, then install on the
S24 and look at it there.
