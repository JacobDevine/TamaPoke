# Credits

## The original project

TamaPoke was created by **Quique Tortosa** — [socquique/TamaPoke](https://github.com/socquique/TamaPoke),
MIT licensed, © 2026. The firmware, the PMD sprite pipeline, the six-language
UI, the ES8311 audio bring-up and the browser installer are all his work, and
this repository is a fork that builds on them.

Everything added in this fork — the move-based battle system, the gym ladders,
the party and box, the peer-to-peer link, the save backup, the Game Boy synth
and the expansion to 386 species — sits on top of that foundation and would not
exist without it.

## Code from other forks (Android app)

- **Move effects in battle** (`fork_movefx.h`): the type sprites, colour
  ramps, move shapes and their timing are ported from `ui_movefx.ino` in
  [vunguyen2712/TamaPoke](https://github.com/vunguyen2712/TamaPoke), MIT
  licensed (© 2026 Quique Tortosa and that fork's contributors). The
  geometry was reworked so the gym fight, the Den and raids share it.

- **Fishing and Rhythm in the park** (`fork_fishing.h`, `fork_rhythm.h`): the
  rules of both games and their test cases are ported from `fishing.h`,
  `rhythm.h` and `tests/minigame_tests.cpp` in
  [johanvanhelden/TamaPoke](https://github.com/johanvanhelden/TamaPoke), MIT
  licensed (© 2026 Quique Tortosa and that fork's contributors). Level tiers
  and notes taken from the jukebox's tunes were added here; the screens are
  this fork's own.

- **The Battle Tower and gym rematches** (`fork_tower.cpp`, `fork_towerui.h`,
  and the battle owning its foe team in `TamaPoke.ino`): the floors, the
  species pool, the rematch teams, the rewards' shape and the test cases are
  ported from `tower.cpp`, `ui_tower.ino` and `tools/emu/tests/tower_test.cpp`,
  `tower_ui_test.cpp` and `rematch_ui_test.cpp` in
  [vunguyen2712/TamaPoke](https://github.com/vunguyen2712/TamaPoke), MIT
  licensed (© 2026 Quique Tortosa and that fork's contributors). The record,
  the rewards' items and the screens are this fork's own.


TamaPoke is a **non-commercial, personal-use** project. It does not sell or
commercially redistribute any copyrighted material. Pokémon and all related
names, designs and characters are trademarks and © of **Nintendo / Game Freak /
The Pokémon Company**.

This project is not affiliated with or endorsed by any of those companies.

## Sprites and data

| Resource | Source | Use in the project |
|---|---|---|
| **All sprites** (idle, walk, sleep, eat, hurt, attack…) | [PMD Sprite Collaboration (PMDCollab/SpriteCollab)](https://github.com/PMDCollab/SpriteCollab) | Mystery-Dungeon-style animated sprites used everywhere: main screen, stat card, minigame, and the Pokédex grid + detail view |
| **Portraits** (Android app) | [PMD Sprite Collaboration (PMDCollab/SpriteCollab)](https://github.com/PMDCollab/SpriteCollab) | The 40x40 portraits in the app's card and list icons (party, box, Pokédex cards, adventure loans), packed by `tools/pack_portraits.py` into `android/packs/portraits.pak` |
| **Base stats and learnsets** | [PokéAPI](https://pokeapi.co) | Real stats and level-up moves for all 386 |
| **Gym badges** (all three regions) | [SteGriff/pokemon-badges](https://github.com/SteGriff/pokemon-badges) | `badges.h`, via `tools/gen_badges.py` — Stephen Griffiths 2011, **CC BY 3.0**, traced from Bulbapedia |
| **Gym leader teams** (Johto, Hoenn) | [pret/pokecrystal](https://github.com/pret/pokecrystal), [pret/pokeemerald](https://github.com/pret/pokeemerald) | Verified against the games' own trainer tables by `tools/verify_rosters.py` — no art is taken, only the team data |

The **SpriteCollab** sprites and portraits are the work of its community of artists under their
own terms (Creative Commons Attribution-NonCommercial 4.0). Per-species/per-author
credit is in the original repository's
[tracker.json](https://github.com/PMDCollab/SpriteCollab/blob/master/tracker.json).
Huge thanks to that whole community for an enormous amount of work.

> **Important if you reuse this repo:** the packaged sprite files
> (`tools/sdcard/mons/*.bin`) are derived from the sources above. Don't
> redistribute them commercially. If you publish the project, the clean approach
> is to distribute **only the code and scripts**, and have each user download and
> package the sprites from the original sources with `tools/pack_*.py` (or the web
> installer).

## Software / hardware

| Component | Author / source |
|---|---|
| GFX Library for Arduino | [moononournation](https://github.com/moononournation/Arduino_GFX) |
| SensorLib (CST9217 touch, PCF85063 RTC) | [Lewis He / lewisxhe](https://github.com/lewisxhe/SensorLib) |
| XPowersLib (AXP2101 PMU) | [Lewis He / lewisxhe](https://github.com/lewisxhe/XPowersLib) |
| Board and pinout | [Waveshare ESP32-S3-Touch-AMOLED-1.75](https://www.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75) |
| Web installer | [ESP Web Tools](https://esphome.github.io/esp-web-tools/) (Nabu Casa), Apache-2.0, vendored in `web/vendor/` with its licence |
| Installer fonts | [DM Sans](https://github.com/googlefonts/dm-fonts) and [Azeret Mono](https://github.com/displaay/azeret), SIL Open Font License 1.1, in `web/fonts/` with their licences |
| Firmware UI font | [Fredoka](https://github.com/google/fonts/tree/main/ofl/fredoka) (`tools/fonts/Fredoka.ttf`), SIL Open Font License 1.1 (Hafontia / Google Fonts), licence in `tools/fonts/OFL.txt` |
| 5x7 bitmap font in `tools/emu/font.cpp` | [Adafruit_GFX](https://github.com/adafruit/Adafruit-GFX-Library) © 2012 Adafruit Industries, BSD licence |

TamaPoke's own code (firmware and tools) is original work by Quique Tortosa and
the contributors to this fork, MIT licensed — with community fixes adapted under
the MIT licence from [crenberries428/TamaPoke](https://github.com/crenberries428/TamaPoke)
(LAN battle `LM_PING` keepalive) and [JacobDevine/TamaPoke](https://github.com/JacobDevine/TamaPoke)
(64-bit `millis()` deadlines, Phione/Manaphy & Meltan/Melmetal Pokédex entries,
farewell dialog dismissal, and Linux test-runner core detection). It contains no
decompiled or extracted game code.

## Player avatars

`avatars.h` — eight 16x16 overworld sprites, generated by `tools/gen_avatars.py`
from [pret/pokered](https://github.com/pret/pokered) (`gfx/sprites/*.png`), the
Pokémon Red/Blue disassembly. Only the first frame of each sheet is used, recoloured
onto a four-entry palette.

**These are Nintendo / Game Freak / Creatures artwork and are _not_ licensed for
redistribution**, unlike the PMD sprites (CC BY-NC) or the badges (CC BY 3.0).
The disassembly publishes them for research and preservation; that is not a
licence grant, and this project has no rights over them.

They are here because the project owner asked for the real sprites, and this
entry exists so that the choice is documented rather than quietly made. If the
repo is published, the clean approach is the same one already recommended for
the PMD sprites above: **ship `tools/gen_avatars.py` and not `avatars.h`**, so
each user fetches the art themselves — the script needs only `curl` and takes a
second to run.

## Item icons (Android app only)

The item icons in the Android app's bag and in the Deep Den's spoils and mart
are [PokeAPI's item sprites](https://github.com/PokeAPI/sprites)
(`sprites/items/*.png`), 65 of them, listed in `fork_items.h`.

**They are Nintendo / Game Freak / Creatures artwork and are _not_ licensed for
redistribution**, the same standing as the player avatars above. The owner
chose to use them (android/ROGUELIKE_PLAN.md, section 15), in the arrangement
recommended there: **the art is not in this repository.** `tools/gen_item_icons.py`
fetches it with `curl` and packs it into `android/packs/items.pak`, which is
gitignored, as is its cache in `tools/sdcard/items/`. The APK carries the pack
when it was built after the script ran (`tools/release_android.sh` runs it).
Without it the app draws no icons and is otherwise unchanged; the board never
uses them.

## Battle backgrounds

`tools/backs/*.png` — twelve 240x112 scenes, one day and one night per biome,
packed into `backs.h` by `tools/gen_backs.py`.

**Provenance not established.** These were supplied for the project rather than
sourced by it. Before this repo goes public, confirm where they came from and
under what licence, the same way the PMD sprites are accounted for above — and
replace them if that cannot be answered.

## Gym badge artwork

Two sources, because no single one covers every region.

### Kanto through Unova

**https://github.com/SteGriff/pokemon-badges** -- SVG recreations of the first 40
league badges, Kanto through Unova, traced from Bulbapedia. Stephen Griffiths,
2011, **CC BY 3.0** (attribution required, commercial use permitted).

`svg/Kanto.svg` holds the eight badges, and `tools/gen_badges.py` renders it
with `rsvg-convert`, isolates each and packs them into `badges.h` at 32x32.

**CC BY requires this attribution to travel with anything built from it** --
firmware binaries included, not just the source.

### Kalos

**MarillTachiquin** -- "Simple Kalos Region Badges (Pokemon X Y)", vectors drawn
in Inkscape from in-game references.

  https://www.deviantart.com/marilltachiquin/art/Simple-Kalos-Region-Badges-Pokemon-X-Y-410369360

That set exists because the SteGriff collection stops at Unova; there is no
Kalos sheet in it, and no other openly licensed one was found.

**THE ARTIST'S OWN TERMS**, quoted from the deviation's description so the
condition travels with the file rather than being paraphrased away:

> "Vector made with Inkscape. Please credit me if you're going to use them
> somewhere. Badges originally made by Nintendo, Game Freak, The Pokemon Co.,
> etc. etc."

So: **credit is the condition, and this section is that credit.** It has to ship
with anything built from `badges.h`, exactly as the CC BY attribution above
does. The page also carries a CC BY-NC-ND 3.0 tag; this project is
non-commercial and attributes, and the artist's written request to be credited
when using the badges is the permission being relied on here.

The sheet is committed as `tools/kalos_badges.png` so `gen_badges.py` stays
reproducible -- the DeviantArt image URL is signed and expires, so a build that
re-fetched it would break. `gen_badges.py` isolates the eight badges from that
raster by connected component (the sheet is a 4x2 grid whose rows overlap, so
the column splitter used for the SVG sheets cannot cut it) and packs them at
32x32 like the rest.

**If this project is ever published in a form that would trouble either artist,
the honest fix is the one already recommended for the player avatars: ship
`tools/gen_badges.py` and let each user fetch the art themselves.**
