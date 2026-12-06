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

## Done (part 8: Pokedex cards and the ID card)

- **Pokedex cards** (`drawGalleryCard()`): three a row, 125x122 with a gap, in
  place of bare thumbnails. A filled-in entry is raised and tinted by its first
  type, with "#001" top left, the gold star for a shiny, the creature and its
  name. One not filled in is flat and grey with its silhouette and "???", the
  line the entry's detail already draws. 15 a view (Kanto is 11 views, not 6):
  four a row left a name about 80 px, too narrow to read. `GalLayout` gained
  `cards`, `cellH` and the pitches; a tap divides by the pitch, so a tap in a
  gap counts for the card before it. Board and switch off: the grid as it was.
- **Text in the tiny font** (`uiTinyAt()`, `uiTinyW()`): card labels use
  `UIF_TINY`, which the canvas otherwise reaches only by stepping down from the
  small font. `gUiTextMaxW` caps that step for one print, and the board never
  sets it. 11 Gen 7-9 names (CRABOMINABLE, BRAMBLEGHAST...) are too wide even
  then and fall back to the 6 px font.
- **ID card** (`renderPlayerIdCard()`): a white card with a red band, holding
  "TRAINER" (when a name is set) and the name. The band is the rename target.
  Below it, the avatar on a cream tile (tap to change) beside streak, Pokedex
  and party, plus the birthday chip. The frame ring (fork.h section 16) goes
  round the card, with the frame chip under it.
- **Badge case**: one region at a time, behind a selector with an arrow pill at
  each end (wrapping), and the region's name and BADGES n/8 between them. Eight
  discs sit on a navy case with each leader named under theirs, and the hard
  halo is kept. The next leader's disc gets a gold ring with NEXT inside it.
  The case's region (`uiCaseRegion()`) is its own variable rather than
  `playerPage`, because the column resets that page on every scroll. It
  starts on the first region whose easy ladder is not cleared. A key under the
  case explains the gold ring. `FS_BADGE_NEXT` and `FS_BADGE_HARD_KEY` are in
  seven languages; NEXT is at most 4 letters to fit inside the ring (ES TOCA,
  DE DRAN).
- `fivetab_test` covers both: three cards a row, all four corners of a card,
  the tint, every name fitting, NEXT on the right disc only, the arrows both
  ways, the band as the rename target, NEXT fitting in every language.
  Negative-checked: the old tap division and a missing ring each fail it.

## Done (part 9: draw at the phone's own resolution)

- **The grid.** On the phone the host canvas (`tools/emu/Arduino_GFX_Library.h`)
  fills a grid the screen's width across (`setScale(outW)`: 1440x3121 on the
  S24, x3.09) while every caller keeps 466-wide canvas coordinates. At scale 1
  each primitive runs exactly its old code, so the board, the emulator and
  every test are unchanged; the 466 board shots and the old phone shots
  compare byte-identical (flaky ones by majority over five runs).
- **Shapes.** Rectangles land on whole grid pixels, so sprites (runs of
  `fillRect`) stay nearest-neighbour pixel art. Rounded boxes, circles,
  slopes, triangles and `uiArc()` are antialiased by coverage. A canvas
  circle of radius r is drawn as the disc of r + 0.5 around its centre
  pixel's middle, the area those pixels covered; a box corner is clamped to
  half the box, so `r == h / 2` stays a pill.
- **The sketch's own pixel writers** (the glyph loop, `uiArc`, the stack
  probe, `uiDimRows`, `ritDarken`, the scroll splice, `blitSmooth`) map
  through `toGrid()` / `gGridW` (globals in `TamaPoke.ino` beside `gPanelH`,
  set by the host canvas). `blitSmooth` resamples the HD icons straight to
  grid size. `grid_test` fails if a `getFramebuffer()` user appears in a
  function that never mentions the grid.
- **Text** (9c): `tools/gen_font.py --hi 3` bakes the five sizes x3 into
  `uifont_hi.h` (host only, ~1 MB), plus `UIFH_MICRO`, a Fredoka stand-in for
  the 5x7 size-1 font set in its 6 px cells. `tools/emu/hitext.cpp` resamples
  each glyph to the grid's factor once (area-weighted) and draws it with the
  pen advancing by `uifont.h`'s own widths, so no layout moves. The sketch
  reaches it through `gHiText`, null on the board. `tools/fonts/Fredoka.ttf`
  comes from upstream's `fix/consistent-ui-typography` branch (same advances
  as the committed `uifont.h`).
- **Host** (`android_main.cpp`): uploads the grid 1:1 (RGB565 to ARGB by a
  table), the square-frame bands and disc corners work in grid rows, and
  transitions composite grid-sized textures. Taps are unchanged.
- **Shots** (9d): `make_phone_screens.sh` passes `--grid 1440`, so
  `docs/screens/phone/` are 1440 wide, what the S24 shows. The emulator's
  `--grid W` works with `--shot` and `--tall` only.
- **Speed** (9e), measured on the S24 (logged every 10 s as "frames at"):
  draw ~7 ms, convert + upload ~5.4 ms a frame on the home screen and the
  card, worsts ~20 ms each, so 30-40 fps while touched. No layer split was
  needed for the 10 fps floor. Room left if 60 fps matters: upload RGB565
  directly, or redraw only what changed.
- A debug build over the self-updated release needs
  `-Ptamapoke.versionCode=<installed>`, or the install is a downgrade.

## Done (part 11: the Pokedex header band)

- `galDrawBand()`: red (`UI_DEX_RED`, the mockup's #E3350D) from the top of
  the canvas, under the status bar, to a rounded foot. POKEDEX left, the
  region's tally right, a white bar filled by the tally, and a pill per
  region: rows of equal count (5 + 4 for nine), each row across the list,
  `GAL_PILL_H` 44 (`UI_TAP_MIN`; nine finger-sized pills do not fit). The
  chosen pill is white with red text; one whose pack is missing is ghosted
  and refuses a tap.
- **The phone's Pokedex opens on the grid, not the chooser** (`uiGalleryBand()`):
  every region is on screen as a pill, so none can look absent, which is the
  reason the chooser exists. Back from the grid goes home, and the grid has
  no back arrow (it is the tile's root). `galleryFixRegion()` keeps the tab
  from reopening on a region whose pack is gone. The board, and the phone
  with the switch off, still open on the chooser.
- The band costs a row of cards on a 1010 canvas (15 -> 12 a view). What is
  left under the last row goes to the cards (up to 32 px taller each)
  instead of a hole above the page number.
- `fivetab_test`: every pill on the canvas, at least 44 tall, apart, above
  the views; each picks its region at its centre and corners through the real
  touch path; a locked pill refuses (negative-checked); the Back path; switch
  off opens the chooser.

## Done (part 12: the adventure, "the Den")

Built 2026-12-06 as planned below (12a-12e), behind `advDen()`. Notes on
what the build settled that the plan did not:

- **Where things are still comes from one function each.** The strip
  (`advStripRect()`), the den fight layout (`advFightLayout()`, built up from
  GIVE UP), the taller doors (`advDoorRect()`), the KEEP grid
  (`advKeepRect()`) and KEEP's DONE taking GIVE UP's row (`advTwoButtons()`)
  are all inside the functions the tap handler and `uiAdvRect()` already ask,
  so every existing adv test aims at the new places unchanged.
- **The moves are the battle's cell.** `btlPhoneMoveCell()` became
  `phoneMoveCell(x, y, w, h, mv, tag, tagFill)`; the adventure passes its
  x2 / x1/2 / x0 (still written to `advEffShown` for advmove_test). A name
  too long to clear the tag even at size 2 drops below the tag rather than
  running under it -- the overlap test's negative check is exactly that
  line put back (it fails three pages).
- **GIVE UP stayed at the bottom**, not in the run bar as the mockup drew
  it: the bar already holds four hearts, the stage, the trail and the
  silhouette / 2X / BOSS badge, and GIVE UP's rect is what the
  away-from-host panel and the tests aim at. START kept its name (the
  mockup's "ENTER THE DEN" was a placeholder), and the lobby's heading is
  the existing two blurb lines.
- **WEAK is per door**: a chip carries one WEAK pill in each door's colour
  whose type hits it super-effectively (the mockup showed one door's).
- **The host browser and the "away" panel stay cream.** They are lists of
  text drawn straight on the page; on the den they would need their own
  cards first.
- **The overlap registry** (`advLblAdd()`, `uiAdvOverlaps()`, `uiAdvLabels()`)
  records only on the den. `advden_test` walks lobby x3 difficulties, loans,
  doors (a seat down, GIVE UP asking), fights, the catch, the final fight
  with the BOSS badge, KEEP (five catches, picked, nothing, after giving
  up) in all seven languages; `raidscreen_test` adds the networked lobby
  and fight, `advmove_test` the TRANSFORM row.
- Board shots byte-identical (the 30 in `make_screens.sh`; `main` and
  `dance` matched on a rerun, as usual).

## Next steps

The mockup's screens are all done.

### Part 12: the adventure, "the Den"

**Why.** The adventure (Explore's ADVENTURE tab, `fork_adv.h`, the
`renderAdv*` functions) was never in the first mockup, so it kept the old
flat cream pages: plain white move tiles, four tall seat rows, and names that
the type chips ran into on the 44 px fight rows. The owner approved a second
canvas, "TamaPoke Adventure redesign"
(https://claude.ai/artifact/TKgVfCZCoVvPpayPBzXJ22, private to the owner):
five screens, a cave theme, and the battle's coloured moves.

**Gate.** `advDen()`: `forkFeatures()` and a tall Explore screen. The
adventure never runs on the board; the square fork layout (what most adv
tests drew before) keeps today's pages, and every rect the tests aim at
still comes from the one function the tap handler asks.

Steps:

- **12a. The den.** Behind every adventure page: banded cave walls,
  stalactites, crystals, all flat fills. The crystals are teal and pink in
  the lobby and take the TYPE's colour once a door is picked (the boss's
  first type, through the fight and the catch). Headings on it are light.
  The lobby draws a portal with the unknown boss as a "?" in place of the
  mountains. The header becomes the run bar: hearts, STAGE n/5, a five-dot
  trail, and the boss's silhouette (2X / the BOSS badge in a fight, which
  replace the trail where they need its room).
- **12b. The fight.** The four seat rows become a strip of four chips (the
  creature over an outlined HP bar; YOU ringed); the room it frees goes to the
  boss and to 96 px moves. Moves are filled with their type colour like the
  battle's (`phoneMoveCell()`, shared with `btlPhoneMoveCell()`), carrying the
  x2 / x1/2 / x0 chip against the boss.
- **12c. The doors.** Arched, in the type's colour, a dark doorway with
  crystals and the type's chip inside; under each, how many of the team the
  type hits super-effectively ("3 ARE WEAK" / "NONE WEAK"). The team strip
  below, a WEAK mark on each chip at risk.
- **12d. Loan, catch and keep.** Loan cards: the creature on a tinted tile,
  name and level, type chips, two moves as coloured chips. The catch on the
  den. KEEP ONE as a two-column grid of cards, NOTHING as the dashed last
  tile.
- **12e. No overlaps.** Every label and pill a den page draws is recorded
  for the frame; `advden_test` walks each phase (and a networked lobby and a
  final-stage fight, the crowded cases) and fails if any two intersect or one
  leaves the panel. Negative-check it by forcing a collision.

### Part 10: a cheaper frame, and a frame-rate setting

**Why.** Part 9 made every frame 1440x3121. On the S24 a frame costs about
7 ms to draw plus 5.4 ms to convert to ARGB and upload, with worsts around
20 ms each, so the app manages 30-40 fps while touched rather than the 60
`uiPhonePeriod()` asks for. The owner wants the option of a high frame rate
for players who care more about smoothness than battery.

**Budget.** 60 fps is 16.6 ms a frame, 120 fps is 8.3 ms. Today's draw time
alone (~7 ms) nearly uses up 120's budget, so 120 needs the draw made cheaper
too (10f), not only the upload. 60 is reachable with the upload work alone.

**What SDL can and cannot do.** SDL 2.32's GLES2 renderer lists only 32-bit
RGBA/RGB and YUV texture formats (`SDL_render_gles2.c`, `texture_formats`).
An `SDL_PIXELFORMAT_RGB565` texture is still accepted, but SDL converts it in
software on every update, which saves nothing. A real 16-bit upload has to
go around SDL (10c).

Steps, each landing on its own and measured on the S24:

- **10a. Measure first.** Split the "convert+upload" figure in the 10 s
  frame log into conversion (the LUT loop, the band fill) and
  `SDL_UpdateTexture`, and log the frames actually shown per second. Measure
  on the heaviest screens: home (scene and walking creature), battle,
  Pokedex while scrolling, the creature card. The numbers decide whether 10c
  is needed at all.

  **Done, measured on the S24 2026-12-06** (debug build, all regions). The
  log is now one line per screen every 10 s: frames and fps over the time
  spent on that screen, loop passes, draw / convert / upload averages and
  worsts, present on frame passes and on the passes between, the wall time
  of a frame pass, the longest gap between frames under a second, and a
  histogram of those gaps (<=20 / <=29 / <=40 / longer ms: one, two and
  three vsyncs at 120 Hz, then a fall back to the slow period). Read the
  histogram before the fps: a window that is half idle on the same screen
  averages its 10 fps into the figure. Averages in ms:

  | screen | state | fps | draw | convert | upload | frame pass |
  |---|---|---|---|---|---|---|
  | battle | idle at the prompt | 58-59 | 7.3 | 3.5 | 1.6 | 13.1 |
  | main | finger held, dragging (whole window) | 57 | 7.0 | 3.9 | 1.6 | 13.2 |
  | main | swipe to the card and back | 58 | 6.7 | 3.8 | 1.6 | 12.9 |
  | main | idle (10 fps by design) | 10 | 11.5 | 4.1 | 2.1 | 18.6 |
  | card | finger held (window part idle) | 45* | 8.5 | 3.3 | 1.6 | 14.2 |
  | gallery (Pokedex grid) | flinging up and down | 32 | **18.1** | 2.3 | 1.9 | 22.6 |
  | pick (team select) | idle | 10 | **17.3** | 3.5 | 1.9 | 23.5 |

  What it says:
  - **60 fps is already there when the period asks for it**: the battle
    holds 58-59 at a 13 ms frame. Convert + upload is ~5 ms of that, about
    40%; present on a frame pass is only 0.7 ms.
  - **Home while dragging is at 57 fps**, gaps 493 / 64 / 15 / 0: the
    period stays 16 ms for the whole drag (checked with a log of every
    period change), and about one frame in seven slips to 25-33 ms. A first
    reading of 45 fps (* above) was a window that also held a second of the
    idle 10 fps; the gap histogram was added to stop that misleading again.
  - **The Pokedex grid and team select are draw-bound** at 17-18 ms, more
    than a 60 fps frame on drawing alone. 10b cannot help them; 10f can.
    Those two are where profiling should start.
  - **The loop presents at the display's 120 Hz even when idle**: 120
    passes a second against 10 new frames, each one copying the full-size
    texture through the `up` target and presenting it. Present on the passes
    between frames is 4-8 ms, mostly vsync waiting, but the GPU copy is real
    battery spent showing an unchanged picture. Skipping present when no
    new frame and no transition is due is cheap and worth doing with 10b.
  - Idle draw (11.5 ms) is slower than active (7 ms) for the same screen:
    the CPU clocks down at 10 fps. Expected, and harmless.
  - **10c is not needed for 60.** At 120 (8.3 ms) even the battle's 7 ms
    draw is over budget, so 120 depends on 10f first; revisit 10c then.
- **10b. Upload only the rows that changed.** Keep a copy of the last
  uploaded framebuffer. Find the first and last rows that differ (a `memcmp`
  per 2880-byte row, ~1 ms for the whole frame), then convert and upload only
  that band with `SDL_UpdateTexture(tex, &rect, ...)`. A creature walking on
  the home screen changes perhaps a quarter of the rows, a blinking cursor a
  few. Upload the whole frame on the first frame, after
  `SDL_RENDER_TARGETS_RESET` / `DEVICE_RESET` (texture contents are lost),
  and whenever the square-frame band colours change. A frame with no changed
  rows skips the upload entirely. Portable and safe; do it before anything
  clever. Keep the band finder a pure function (alongside `phone_motion.cpp`)
  so a host test can drive it.

  **Done, measured on the S24 2026-12-06** (`phone_frame.cpp`,
  `frameband_test`). The log line gained the share of rows uploaded, the
  frames with nothing changed, and the passes that did not present.
  - **Home while dragging** (a 25 s drag, two whole windows): 56.3 / 56.4
    fps, against 57 before -- within the noise. About 31% of the rows go up
    each frame. Convert fell from 3.9 to 2.4 ms. **Upload did not move**
    (1.6 -> 1.7 ms) for a third of the bytes, so `SDL_UpdateTexture`'s cost
    there is mostly fixed (synchronisation, not copying). That is worth
    knowing before 10c: halving the bytes again may buy little.
  - **Idle at 10 fps**: 967 of 1063 passes in a window no longer present;
    only the frame passes do. The 10a waste is gone.
  - **Skipping present while frames flow was tried and dropped.** Resting
    the GPU on every pass between 60 fps frames (a flat 8 ms sleep, then a
    sleep to the estimated next vsync) cost 4-5 fps on home while dragging
    (52-53, gaps 298/232 instead of 497/58): without a present each pass the
    display's buffer queue no longer absorbs the frame passes' jitter, and
    one frame in two waited an extra vsync. So every pass presents while the
    last gap between frames was under 40 ms and for 150 ms after the last
    frame; otherwise only a new frame, a transition, the panel going dark or
    lit, or a window event presents.
  - The square frame (jukebox, evolution picker) uploads its band too; its
    corner colour and its two band colours are remembered, and a change to
    any of them sends the whole frame. Checked by eye on the jukebox.
- **10c. A 16-bit upload, only if 10a/10b leave it worth having.** Bind
  SDL's own texture with `SDL_GL_BindTexture()`, give it RGB565 storage
  once (`glTexImage2D(GL_RGB, GL_UNSIGNED_SHORT_5_6_5)`), then
  `glTexSubImage2D` the framebuffer directly: no conversion, half the bytes.
  SDL still draws it, transitions included. This leans on SDL internals, so:
  only when `SDL_GetRendererInfo()` names `opengles2`, redo it after a
  render-target or device reset, and fall back to today's ARGB path
  otherwise. The square-frame disc corners and bands, which now write into
  the ARGB buffer, move to a 16-bit copy. The alternative, drawing our own
  GLES2 quad and leaving SDL's renderer out of the frame, is more code for
  the same bytes; only take it if the bind trick misbehaves on a real device.

  **Done, measured on the S24 2026-12-06.** As planned, with one detail the
  plan missed: the frame texture is now `SDL_PIXELFORMAT_ABGR8888`, because
  that is the format SDL's GLES2 renderer samples with no swizzle. An ARGB
  texture is drawn through a shader that swaps red and blue, so RGB565
  storage under it would have shown every colour the wrong way round. The
  32-bit fallback's table writes the same byte order. A full-screen frame
  goes up straight from the canvas, with no copy; the square frame is
  composed in a 16-bit buffer. Any GL error on the storage or an upload
  drops to 32 bits for good, on a fresh texture; a device reset makes a new
  texture the same way. The app links `GLESv2` now. Checked by eye on the
  S24: home and the jukebox (corners and bands) on the 16-bit path, and
  home on a temporary build forced onto the fallback.

  Home, snow biome at night, against the 10f table:

  | mode | state | fps | draw | convert | upload | present | frame pass |
  |---|---|---|---|---|---|---|---|
  | AUTO | dragging | 56.3-57.0 | 4.7-5.6 | 1.2-1.3 | 2.9-3.1 | 1.3-1.7 | 10.5-11.3 |
  | 120 | idle and dragging | 97.0-99.5 | 3.8-3.9 | 1.0-1.1 | 2.1-2.2 | 1.4-1.5 | 8.5-8.6 |

  "Convert" is now only the band finder and the copy into `lastFb`: it
  halved (2.0 -> 1.0 ms at 120). **The upload hardly moved** (2.5 -> 2.2)
  for half the bytes, the same lesson as 10b: the driver's cost is mostly
  per call, not per byte. 120 went from ~94 to ~98 fps, gaps 940/32/0/0:
  about one frame in thirty now waits an extra vsync, against one in five.
  The frame pass is 8.5 ms against 8.3, so 120 is close but not held. Next,
  as 10f said: fold the band search into one pass (or drop it for a
  cheaper "dirty rows" signal from the canvas), which is now the larger
  share of what is left outside the draw.
- **10d. The setting.** A SETTINGS row, FRAME RATE: AUTO | 60 | 120.
  - AUTO is today: 60 fps while touched, through a fight or while
    something moves, and the board's 10 fps when idle.
  - 60 draws every 16 ms whenever the screen is lit.
  - 120 draws every 8 ms. It is offered only when the display has a mode
    above 60 Hz, and MainActivity asks Android for it
    (`Surface.setFrameRate()` / the window's `preferredDisplayModeId`):
    Samsung's adaptive refresh otherwise holds an app at 60 whatever it
    renders.
  - Dimmed, standby, screen off and transfer mode still fall back to the
    slow rate in every mode (the checks `uiPhonePeriod()` already makes
    first), so the setting cannot keep a phone awake on a desk.
  - A line under the row says it uses more battery.
  - Stored in the fork's record. Recommended: a new u8 appended to the
    record (append-only, defaulting to 0 = AUTO), rather than spending the
    last two `FORK_FLAG_*` bits (0x40, 0x80) on one setting. Strings in
    `fork_i18n`, seven languages, ASCII.
  - `uiPhonePeriod()` is the only place that reads it. The board never
    sees it.
  - Audit first: anything still moving by a fixed step PER FRAME runs twice
    as fast at 120 than at 60. The walk and the HP drain were moved onto the
    clock in polish tier 2. Grep for any others before turning 120 on.

  **Done 2026-12-06** (`fps_test`). As planned: the row sits under the
  charging switches in the phone's block of settings, the segments AUTO | 60
  | 120 with the caption above and "Higher uses more battery" under it; the
  record's byte is `FORK_OFF_FPS` (142); `gForkHost.maxHz` asks
  `MainActivity.maxRefreshHz()` once, and `setFrameRate()` sets the window's
  `preferredDisplayModeId` to the fastest mode at the current resolution
  while 120 is chosen, 0 otherwise. The audit found nothing still stepped per
  frame: the walk, the HP drain, the care bars, the tab pill, the scroll
  coast, the menu shade, sprite frames and the minigames' physics all run on
  the clock, and the type ritual steps per gesture. Six breaks were each
  caught by `fps_test`; 63 board shots compared, the only differences the
  clock-driven `main`, `dance`, `steps`, `stepsoff` and `battleanim`, which
  differ between two runs of the same build too.

  Measured on the S24 (home screen):

  | mode | state | fps | draw | convert | upload | frame pass |
  |---|---|---|---|---|---|---|
  | 120 | idle | 95.9 | 4.3 | 1.6 | 2.3 | 9.2 |
  | 120 | dragging | 95.5 / 94.7 | 4.6-4.9 | 1.6-1.7 | 2.6-2.7 | 9.7-9.9 |
  | 60 | idle | 57.5 | 8.2 | 2.6 | 0.8 | 12.4 |

  Drawing is faster at 120 than at 60 (4.5 against 8 ms) because the CPU
  clocks up. 120 does not hold: the frame pass is ~9.5 ms against 8.3, so
  about one frame in five waits an extra vsync. 10f decides whether it can.
- **10f. A cheaper draw, for 120.** Profile a frame on the S24 (simpleperf),
  then fix what it shows. Likely candidates: `gDisc()` and `fillTriangle()`
  evaluate every pixel of their bounding box with a sqrt or three edge
  tests; the scene background and its decorations are redrawn every frame.
  A frame where only the creature moved can redraw only that band, the same
  rows 10b finds, if the sketch's renderers allow clipping. Measure before
  and after each change. If 120 still cannot hold, offer AUTO and 60 only.

  **First pass done 2026-12-06** (`primitive_test`). The S24 has no
  software perf events for the shell; `simpleperf` from `/system/bin` with
  `--app org.tamapoke.app -e cpu-clock:u --call-graph fp` works on the debug
  build (which is `-O2`, so the profile is the real one). Home while
  dragging, before: `gRoundRect` 25% of the app's CPU, `fillTriangle` 13%,
  `memcmp` (10b's band finder) 7%, `gDisc` 7%, `fillRect` 6.5%. The boxes
  were the home screen's buttons and bars, not the scene: at x3.09 an 88 px
  button's corner is a 68x68 block, and every pixel of it went through
  `rrCov()` and a `sqrt`, about 18k per layer, three layers, four buttons.
  The triangles were the icebergs, every pixel of each facet's bounding box
  tested against three edges. (fp unwinding skips a leaf's own caller, so
  the report credits `drawScene` for what the buttons cost; a temporary log
  of each call's size found them.)

  The fix asks the per-pixel coverage only where a row can be partial. A
  filled box's row (`gRoundRow()`) is solid closer to each arc's centre
  column than `sqrt((rad-0.5)^2 - dy^2)` and empty past
  `sqrt((rad+0.5)^2 - dy^2)`; a triangle's row is one division per edge,
  since each edge's distance is linear along it. Everything between is one
  fill, everything past is skipped, with a pixel (boxes) or 0.02 of distance
  (triangles) of margin left on the per-pixel side. The picture is
  unchanged: `primitive_test` compares 1500 random boxes and 1500 random
  triangles per width, on random backgrounds, at five phone widths, against
  the brute-force definition, pixel for pixel; five deliberate breaks each
  failed it at every width. Rings (`drawRoundRect`) and discs were left as
  they were: rings are rare, and `gDisc` already filled its rows' middles.

  Host draw time at 1440 (`TAMA_SHOT_BENCH=20 tools/emu/tamapoke-emu
  --grid 1440 ... --shot X`, a new emulator switch): 20-50% off every screen,
  mountain home 8.4 -> 4.2 ms, adventure 8.0 -> 4.0, battle 6.1 -> 4.3,
  menu 13.0 -> 10.0. Every shot that is the same between two runs came out
  byte-identical; the board's 31 shots are unchanged (`main`, `dance`,
  `steps` and `egg` differ between runs of one build, as before).

  Measured on the S24 (home, snow biome at night, aurora and cloud):

  | mode | state | fps | draw | convert | upload | present | frame pass |
  |---|---|---|---|---|---|---|---|
  | AUTO | dragging | 55.6-57.7 | 3.7-4.8 | 2.2-2.7 | 2.6-3.7 | 1.1-1.6 | 10.2-12.2 |
  | 120 | idle and dragging | 92.5-94.8 | 3.6-3.7 | 2.0-2.1 | 2.5-2.6 | 1.0 | 9.3-9.4 |

  The draw fell from 7 ms (60) and 4.5 (120) to under 4, but **120 still
  does not hold**: the frame pass is 9.3 ms against 8.3, and now the draw is
  the smaller half of it. Profiled again at 120: the GPU driver's texture
  copy 15%, the RGB565 -> ARGB loop (inlined in `SDL_main`) 12%, the band
  finder's `memcmp` 9.5%, then `fillRect` 9%, the boxes 12%, `gDisc` 7.6%,
  glyphs 5%, triangles 2.6%. **Moving pixels now costs more than drawing
  them**, which reverses 10a's verdict on 10c: a 16-bit upload removes the
  2 ms conversion and halves the bytes the driver copies. Do 10c next,
  measured the same way. Folding the band search into the conversion (one
  pass over the frame, not a compare and then a convert) is a smaller
  second win; whatever 10c leaves, take that after it.

- **10g. The Pokedex grid, draw-bound.** Measured on the S24 at 120 with
  part 11's band: flinging the grid ran 90-95 fps with the draw at 8.9-9.2 ms,
  over 120's whole budget on drawing alone. simpleperf: `drawThumbHd` 44%
  (each card's smooth sprite), `gRoundRect` 22% (the cards' boxes).
  - `blitSmooth()` worked out each destination column's source columns and
    weights -- 64-bit divisions -- again for every pixel of every row. They
    depend only on the column, so they are computed once per blit now. In
    the bilinear path the four weights always sum to 65536, so the divisions
    by the total are shifts, which give the same integer for every
    non-negative sum. Every phone shot at 1440 matches the old build apart
    from the time-driven ones.
  - An outlined box (`drawRoundRect`, an unregistered card) still asked the
    per-pixel coverage twice, outer minus inner, across each corner's square
    zone. `gRingRow()` asks it only where either edge can be partial: the
    outer solid and the inner empty is one fill, both solid is nothing.
    `primitive_test` gained rings, brute force against the definition at
    five widths (negative-checked); a 125x132 card ring costs 29 us against
    the definition's 1065.

- **10h. The sketch on its own thread.** One pass of the host loop was the
  whole frame: the sketch's `loop()` drew it, then it was uploaded and
  presented, then vsync, all inside 8.3 ms at 120. Now the sketch (input,
  the game's tick, the drawing, the saves and polls, Back, going to and
  from the background) runs on a thread of its own, one pass for each
  display pass, and publishes each finished frame under a mutex; the main
  thread keeps SDL's events, the upload and the present. The next frame is
  drawn while this one is shown. The sketch stays single-threaded as on the
  board: the main thread only reads what is published (the frame, its
  square offset, its view, its screen, whether the panel is lit). Buffers
  rotate by swap, so 10b's `lastFb` copy is gone; the sketch copies its
  canvas once (~1 ms) on its own thread. Going to the background waits (up
  to 3 s) for the sketch to save before SDL pauses the main thread, and the
  sketch then gets no passes. Two details the first build needed:
  - The sketch's pass is woken by the display thread, and that wake-up's
    jitter put one pass in twenty under the render gate's 1 ms allowance.
    The allowance is a quarter of the period now (2 ms at 120, 4 at 60),
    still well short of half a refresh.
  - A present does not block for the same time every pass, so a short pass
    looked for the frame before the sketch had finished it: shown a refresh
    late while its successor replaced it, one frame in thirty. The main
    thread now waits for the previous pass (at most 4 ms; normally not at
    all) before taking the frame. A display-level thread priority (-8) was
    tried first and changed nothing; it is kept, as Android's own render
    threads use it.
  The log line gained "sketch N passes behind" (it was still busy when the
  next pass was asked for: 0 in every window measured) and "M undrawn"
  (passes where nothing changed, so the sketch drew nothing).
  Measured on the S24 at 120:
  | screen | state | fps | draw | frame pass | worst gap |
  |---|---|---|---|---|---|
  | main | finger held, dragging | 120.0-120.1 (was ~116) | 5.4-5.6 | 8.3 | 20 ms |
  | main | the shade pulled and pushed | 118-120 (was ~103) | 5.6-6.0 | 8.3 | 20-26 ms |
  | gallery | finger held, dragging | 119.2-119.5 (was 90-95) | 5.8-5.9 | 8.3 | 15-19 ms |
  | gallery | paging by scripted swipes | 115 | 5.6-6.0 | 8.2 | idle between swipes |
  The scripted paging's ~100 ms gaps are the grid not changing between one
  `adb input swipe` and the next (the sketch draws nothing new), not stalls:
  the main thread ran its full 1200 passes and the sketch was never behind.
- **10i. The sprites cached.** After 10g the HD creature sprites were still
  a quarter of the grid's frame: resampled from scratch every frame, though
  a card's sprite at a given size never changes. `smoothResample()` now
  works out each pixel's premultiplied colour and coverage once per (blob,
  size, flip, silhouette colour, palette) into a cache (least recently used
  past 24 MB), and a frame only blends that onto what is behind it, with the
  same integer arithmetic, so the picture is identical: every phone shot at
  1440 matched the 10g build, run one at a time (in parallel under load the
  tab bar's slide and the scenes' particles shift between runs of either
  build). Host bench: grid 5.95 -> 5.27 ms, party 5.25 -> 3.97. On the S24
  the grid's draw went 7 -> 5.6-6.0 ms. The board keeps nothing: it never
  draws HD sprites, and an unscaled grid resamples into a scratch entry.

**Tests.** The band finder: identical frames give no band; a one-pixel
change gives that one row; changes at the top and bottom give the span
between them. The setting: `uiPhonePeriod()` returns 16 or 8 in each mode
while lit and the slow rate when dimmed or in standby in every mode; it
survives a save and reload; the board's period is unchanged. Negative-check
each one. Board shots stay byte-identical: nothing here runs at scale 1.

### Part 9: draw at the phone's own resolution (DONE, see above; the plan as written)

**Why.** On the S24 the redesign looks blocky next to the mockups. The
mockups were HTML, so the browser drew every corner, curve and glyph at the
phone's 1440 px with smooth edges. The app draws into a 466 px wide canvas
(`gfx->resize(PANEL, canvasH)` in `android_main.cpp`), and `layout()` scales
that ~3.09x (nearest to x4, then linear down). Each canvas pixel becomes about
a 3x3 block, so every rounded box, disc and bar end is a staircase, and the
Fredoka glyphs (antialiased, but baked by `tools/gen_font.py` at canvas sizes)
are stretched with everything else. The scaling is already as clean as it can
be; what is missing is pixels.

**The idea.** On the phone, `gfx` draws at the screen's own size with a
scale factor `s = outW / 466`, while every caller keeps its 466-wide
coordinates. Layouts, hit tests, `uiSafeHalfWidth`, taps and every test stay
as they are. Only the canvas changes how it fills pixels.

What it must keep:
- **The board is untouched.** At `s == 1` the canvas takes today's code path,
  byte for byte. The 466x466 `--shot` compare must still come out identical,
  and the emulator keeps scale 1.
- **Pixel art stays pixel art.** PMD sprites, thumbnails, avatars, badges,
  biome backgrounds and icons scale nearest (snapped so each source pixel
  is a whole number of screen pixels where possible), never smoothed.
- Taps still arrive in canvas coordinates (`physical / s`).

Steps, each one landing on its own:

- **9a. The direct framebuffer writers, first.** It has to come first: once
  the framebuffer is full size, anything still writing it at 466 breaks. Eight places in `TamaPoke.ino` write
  `getFramebuffer()` themselves at 466 coordinates (sprite and thumbnail
  blits with coverage, the scene backgrounds, the glyph loop). Each becomes a
  canvas call (`blitNearest`, `blitCoverage`, ...) that the scaled canvas
  carries out at `s` and the board's canvas carries out exactly as today.
  Grep for `getFramebuffer` and `buffer()` again before starting; a writer
  missed here draws a postage stamp in the corner, which at least is loud.
  At scale 1 nothing changes on screen, so this lands and is checked (board
  compare, phone shots identical) before anything is scaled.
  The disc-corner fill in `android_main.cpp` (`discColour`, `offDisc`) reads
  the buffer as 466x466 and moves to canvas coordinates too.
- **9b. A scaled canvas, shapes at full size.** `UiCanvas` gains a scale. Its
  `fillRect`, `fillRoundRect`, `drawRoundRect`, `fillCircle`, `drawCircle`,
  `drawLine` and `fillTriangle` draw in screen pixels, antialiased by
  coverage at the edges (rounded corners and circles first: those are the
  staircases you notice). The framebuffer becomes `outW x outH`.
  `android_main.cpp` uploads it 1:1, so the x4-then-linear step and its
  `up`/`upPrev` sizes go. Transitions keep compositing two textures, at the
  new size.
- **9c. Text.** `tools/gen_font.py` bakes the five `UIF_*` sizes again at
  x3 and x4 (`uifont_hi.h`, phone build only), or the phone rasterises the
  same OFL Fredoka TTF at runtime with stb_truetype; choose by APK size
  against effort. Measuring (`measureUi`, `uiTextW`, `uiTinyW`) stays in
  canvas units so every layout keeps its widths; only the drawing uses the
  big glyphs. Size-1 text (the 5x7 font) gets a smoothed equivalent or steps
  up to `UIF_TINY`.
- **9d. Screenshots.** `--shot` on the phone path writes the full-size frame,
  so `docs/screens/phone/` show what the S24 shows; check the README's
  `<img>` widths still read well. The board's shots stay 466x466.
- **9e. Speed and memory.** 1440x3120 is ~9.6x the pixels of the canvas: about
  9 MB at 16 bits and 18 MB for the ARGB upload. Measure frame time on the S24
  for the heaviest screens (the scene, battle, Pokedex) before and after. If a
  full redraw cannot hold 10 fps, draw the scene background at 466 and scale
  it as one layer, keeping only UI and text at full size.

**Tests.** A canvas test: at `s == 1` every primitive gives the same pixels
as the old one, and at `s == 3` a rounded box's corner has intermediate
(blended) pixels while a sprite blit has none. A coverage test: no
`getFramebuffer()` user left outside the canvas, so a new direct writer fails
a test instead of drawing a stamp. Negative-check both.

**A cheaper fallback**, if 9c turns out too large: 9a and 9b alone. Shapes are
smooth at full size; text keeps today's glyphs, drawn scaled. That fixes the
boxes and discs and leaves the text as it is now.

Each step: build, phone shots, board compare, host tests, then install on the
S24 and look at it there.
