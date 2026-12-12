#!/bin/bash
# ANDROID FORK: regenerates the phone screenshots in docs/screens/phone/ that the
# README's top half shows.
#
#   bash tools/make_phone_screens.sh
#
# The board's set is tools/make_screens.sh and stays upstream's. These come out
# of the same headless --shot mode, on the phone's canvas (--tall 1010, a
# 1440x3120 screen, with its camera inset) and with the fork's features on
# (--fork), so they are what the app draws -- not mockups. Re-run after changing
# a phone layout. --grid 1440 draws them at that screen's own resolution, as
# the app does (android/REDESIGN_PLAN.md, part 9), so they come out 1440 wide.
set -e
cd "$(dirname "$0")/.."

OUT=docs/screens/phone
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$OUT"

# Keep this list in step with the phone tables in README.md.
SHOTS="main menu profile moves progress explore expedition adventure advfight town town1 den denmap denfight denspoils party bxbox bxlist bxfind bxtrade player gallery btlmenu gympick standby"

# The same trap as make_screens.sh: a checkout without the loose sprites draws
# every creature as a dex number.
if [ ! -d tools/sdcard/mons ] || [ -z "$(ls tools/sdcard/mons/*.bin 2>/dev/null)" ]; then
  echo "No sprites in tools/sdcard/mons. Run: python3 tools/unpack_bundle.py" >&2
  exit 1
fi

echo "Building the emulator..."
bash tools/emu/build.sh >/dev/null

# Pikachu at level 4: a fresh save hands a level 5+ or fully evolved creature a
# medal, and the MEDAL! banner would cover it in the home shots.
failed=""
for s in $SHOTS; do
  args=(--fork --tall 1010 --inset 42 0 --hour 16 --grid 1440)
  case "$s" in
    main|menu) args+=(--dex 25 --lvl 4) ;;
    *)         args+=(--lvl 30) ;;
  esac
  SDL_VIDEODRIVER=dummy tools/emu/tamapoke-emu --save "$TMP/$s.nvs" --wipe "${args[@]}" \
      --shot "$s" --out "$TMP/$s.ppm" >/dev/null 2>&1 || {
    echo "  $s: FAILED (is it still a --shot name in main_sdl.cpp?)"
    failed="$failed $s"
    continue; }
  if command -v magick >/dev/null; then
    magick "$TMP/$s.ppm" "$OUT/$s.png"
  elif command -v sips >/dev/null; then
    sips -s format png "$TMP/$s.ppm" --out "$OUT/$s.png" >/dev/null
  elif command -v convert >/dev/null; then
    convert "$TMP/$s.ppm" "$OUT/$s.png"
  else
    echo "need ImageMagick or sips to convert"; exit 1
  fi
  printf '  %-12s %s KB\n' "$s" "$(( $(wc -c < "$OUT/$s.png") / 1024 ))"
done

if [ -n "$failed" ]; then
  echo
  echo "FAILED:$failed"
  echo "Those screenshots are now STALE, not missing -- the old files are still there."
  exit 1
fi

echo "wrote $(ls "$OUT" | wc -l | tr -d ' ') screenshots to $OUT"
