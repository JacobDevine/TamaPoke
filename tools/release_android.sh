#!/usr/bin/env bash
# Publishes the Android app as a GitHub Release that installed copies update
# themselves from (android/app/src/main/java/org/tamapoke/app/Updater.java).
#
#   bash tools/release_android.sh <N>
#
# N is the new versionCode. Before running it, on a branch merged to main:
#   - android/gradle.properties says tamapoke.versionCode=<N>
#   - android/release-notes/android-<N>.md exists, written for PLAYERS
#
# Run on the machine holding the signing key. Android installs an update only
# when it is signed by the same certificate as the installed app, so the
# certificate is pinned in android/release-cert.sha256 and a build signed by
# anything else is refused here rather than failing on every phone.
#
# The tag android-<N> is the updater's whole contract: it reads N from the tag
# and takes the release's single .apk, checked against GitHub's SHA-256 digest.
set -euo pipefail

REPO=JacobDevine/TamaPoke
cd "$(dirname "$0")/.."
ROOT=$(pwd)

N=${1:-}
[[ "$N" =~ ^[0-9]+$ ]] || { echo "usage: $0 <versionCode>"; exit 2; }
TAG="android-$N"
NOTES="android/release-notes/$TAG.md"
die() { echo "release: $*" >&2; exit 1; }

# --- the tree: main, clean, pushed ---
[ "$(git rev-parse --abbrev-ref HEAD)" = main ] || die "not on main (tag releases off main, see CLAUDE.md § Git)"
[ -z "$(git status --porcelain --untracked-files=no)" ] || die "uncommitted changes"
git fetch -q origin main --tags
[ "$(git rev-parse HEAD)" = "$(git rev-parse origin/main)" ] || die "main is not the same as origin/main; push or pull first"
git rev-parse -q --verify "refs/tags/$TAG" >/dev/null && die "$TAG already exists"

# --- the number ---
CODE=$(sed -n 's/^tamapoke\.versionCode=\([0-9]*\)$/\1/p' android/gradle.properties)
[ "$CODE" = "$N" ] || die "android/gradle.properties has tamapoke.versionCode=$CODE, not $N"
PREV=$(git tag -l 'android-*' | sed 's/^android-//' | grep -E '^[0-9]+$' | sort -n | tail -1 || true)
[ -z "$PREV" ] || [ "$N" -gt "$PREV" ] || die "$N is not above the last release, android-$PREV"
[ -s "$NOTES" ] || die "no release notes at $NOTES"

# --- the tools ---
BT=$(ls -d "${ANDROID_HOME:-$HOME/Android/Sdk}"/build-tools/* 2>/dev/null | sort -V | tail -1)
[ -x "$BT/apksigner" ] && [ -x "$BT/aapt2" ] || die "no apksigner/aapt2 under the Android SDK's build-tools"
[ -s android/release-cert.sha256 ] || die "android/release-cert.sha256 is missing"
PIN=$(tr -d ' \n' < android/release-cert.sha256 | tr 'A-F' 'a-f')

# --- the tests (host suites; no board tooling in this fork) ---
if [ "${SKIP_TESTS:-0}" != 1 ]; then
  TAMA_SKIP_FIRMWARE=1 TAMA_TEST_BACKEND=host bash tools/emu/tests/run.sh || die "host tests failed"
fi

# --- the item icons: fetched, never committed (CREDITS.md), so built here ---
python3 tools/gen_item_icons.py || die "could not build the item icons (tools/gen_item_icons.py)"

# --- the build: every region, as the phone needs ---
(cd android && ./gradlew -q clean assembleRelease -Ptamapoke.regions=all)
APK=android/app/build/outputs/apk/release/app-release.apk
[ -s "$APK" ] || die "no APK at $APK"

GOT=$("$BT/aapt2" dump badging "$APK" | sed -n "s/.*versionCode='\([0-9]*\)'.*/\1/p" | head -1)
[ "$GOT" = "$N" ] || die "the APK says versionCode $GOT, not $N"
"$BT/apksigner" verify "$APK" >/dev/null || die "the APK's signature does not verify"
CERT=$("$BT/apksigner" verify --print-certs "$APK" | sed -n 's/.*certificate SHA-256 digest: //p' | head -1)
[ "$CERT" = "$PIN" ] || die "signed by $CERT, not the pinned $PIN: phones would refuse this update"
WANT=$(ls web/sprites-*.pak | wc -l)
HAVE=$(unzip -l "$APK" | grep -c 'assets/sprites-[a-z]*\.pak$' || true)
# every region plus the forms pack
[ "$HAVE" -ge "$WANT" ] || die "the APK has $HAVE sprite packs, expected at least $WANT"
# grep -c, not -q: -q stops reading at the first match, unzip then dies of
# SIGPIPE, and under pipefail a present pack read as missing.
[ "$(unzip -l "$APK" | grep -c 'assets/items\.pak$')" -ge 1 ] || die "the APK has no items.pak: the bag and the Den would draw no icons"
[ "$(unzip -l "$APK" | grep -c 'assets/portraits\.pak$')" -ge 1 ] || die "the APK has no portraits.pak: the cards would show sprite icons"

VNAME=$("$BT/aapt2" dump badging "$APK" | sed -n "s/.*versionName='\([^']*\)'.*/\1/p" | head -1)
OUT="$ROOT/android/build/release/TamaPoke-$N.apk"
mkdir -p "$(dirname "$OUT")"
cp "$APK" "$OUT"
SHA=$(sha256sum "$OUT" | cut -d' ' -f1)
echo "release: $TAG, versionName $VNAME, $(du -h "$OUT" | cut -f1), sha256 $SHA"

# --- publish ---
git tag -a "$TAG" -m "TamaPoke version $N ($VNAME)"
git push -q origin "$TAG"
gh release create "$TAG" --repo "$REPO" --verify-tag \
  --title "TamaPoke version $N" --notes-file "$NOTES" "$OUT"

# The updater refuses a release without a digest to check against, so make
# sure GitHub published one and that it is ours.
DIG=$(gh api "repos/$REPO/releases/tags/$TAG" --jq '.assets[] | select(.name|endswith(".apk")) | .digest')
[ "$DIG" = "sha256:$SHA" ] || die "GitHub's digest for the APK is '$DIG', not sha256:$SHA -- phones will not take this release"
echo "release: published $TAG"
