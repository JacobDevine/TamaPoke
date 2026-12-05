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

## Next steps, roughly in order

1. **Creature card as tabs** (mockups "Card · Stats / Moves / Growth").
   Today the card is the board's pages stacked into one scrolling column
   (`renderStackColumn()`, `renderCardPage()`). The mockup is a type-tinted
   header (big sprite, name, Lv, type, personality, nature, favourite berry,
   Rename, close) over four tabs: Stats (ATK/DEF/SPE/HP bars split natural vs
   trained, 1-3 potential stars, bond/weight/streak tiles), Moves (type stripe,
   category, power, STAB, "Change moves"), Growth (next level timer, evolution
   chain with progress, the 40% rule, care mistakes), Style (wardrobe +
   charms). Keep the board's pages as they are; this is a new phone renderer
   beside them. `tall_test` checks the stacked column -- decide whether tabs
   replace it on the phone and move those checks, do not delete them.
2. **Menu as a bottom sheet** (mockup "Menu"). Today it is a pull-down shade
   (`drawMenuShade`). Mockup: 2x2 tiles (Bag, Jukebox, Settings, Help) with a
   one-line description each, a shortcut to the card, and RETIRE moved apart at
   the bottom as a red outlined button with a line saying what it does. Check
   what RETIRE actually does before writing that line. Pokedex leaves the menu
   only if step 4 happens.
3. **Name plate extras**: a type pill and a "next level in N min" bar on the
   plate (mockup "Home"), and a visible menu button. Needs the plate taller or
   the status line moved; mind the streak and step chips above it.
4. **Five tabs instead of seven** (Trainer, Team, Home, Explore, Dex: Medals
   into Trainer, Gyms into Explore). This changes the tile axis (`TILE[]`),
   swipes and several tests -- a design decision for the owner first. Until
   then only the active tab is labelled: seven labels do not fit legibly.
5. **Labels on the home buttons** (FEED / SLEEP / BATH / TRAIN): new strings
   in all seven languages, and the buttons are 88 px, so check the row height.
6. **Battle HP plates** in the chunky style, and the prompt strip ("What will
   X do?") above the grid.
7. **Team screen as a list** (mockup "Team"): nickname, species, type pills,
   level, LEAD and shiny marks, an empty-slot explanation.
8. **Pokedex cards** tinted by type with the dex number; **Trainer card** as an
   ID card with one region's badge case at a time and a NEXT marker.

Each step: build, phone shots, board compare, host tests, then install on the
S24 and look at it there.
