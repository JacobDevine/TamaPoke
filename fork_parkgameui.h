#pragma once
// ANDROID FORK: the park's two games, FISHING and RHYTHM (community plan,
// phase D; android/COMMUNITY_PLAN.md section 6). Included near the end of
// TamaPoke.ino, after fork_townui.h, like the Town's other screens.
//
// Opened from two rows the training sheet shows only over the park
// (trainRowCount()). A game is a minigame like the four upstream ones: it sets
// parkGameOpen, which every "is a game open" test in the sketch asks beside
// theirs, so it draws full screen, takes its hits at touch-down
// (parkGamePress(), from gamePress()) and leaves on Back (parkGameLeave()),
// banking what was earned as every minigame does.
//
// The rules are pure headers ported from johanvanhelden's fork
// (fork_fishing.h, fork_rhythm.h); what a round pays is townGamePay(), one
// function the screen and the tests share. The difficulty and the pay both
// follow forkTrainTier(), so a harder game always pays more (owner,
// 2026-12-03).
#include "fork_fishing.h"
#include "fork_rhythm.h"
#include "music_ids.h"

// Ellipses, a row at a time (the emulator's canvas has no ellipse of its own).
static void pgFillEllipse(int cx, int cy, int rx, int ry, uint16_t c) {
  if (rx <= 0 || ry <= 0) return;
  for (int dy = -ry; dy <= ry; dy++) {
    const int hw = (int)(rx * sqrtf(1.0f - (float)(dy * dy) / (float)(ry * ry)));
    gfx->drawFastHLine(cx - hw, cy + dy, 2 * hw + 1, c);
  }
}
static void pgDrawEllipse(int cx, int cy, int rx, int ry, uint16_t c) {
  if (rx <= 0 || ry <= 0) return;
  int px = rx, py = 0;
  for (int a = 1; a <= 64; a++) {
    const float th = a * 6.2831853f / 64;
    const int x = (int)lroundf(rx * cosf(th)), y = (int)lroundf(ry * sinf(th));
    gfx->drawLine(cx + px, cy + py, cx + x, cy + y, c);
    px = x; py = y;
  }
}

static uint8_t pgGame = TOWN_GAME_FISH;
static uint8_t pgTier = 0;
static FishState pgFish;
static RhythmState pgRhy;
static uint32_t pgStartAt = 0;      // millis() at the round's start (rhythm: the tune's t = 0)
static uint32_t pgStepAt = 0;       // millis() of the last step (fishing)
static uint32_t pgBiteAt = 0;       // millis() the float last went under: the splash
static uint32_t pgOverAt = 0;       // millis() the result screen opened; 0 while playing
static TownGame pgPaid;
static uint16_t pgScore = 0;        // the score that was paid
static uint8_t pgPrevTrack = 0xFF;  // the jukebox's tune before rhythm took the speaker
#define PG_OVER_MS 3500             // the result screen, as the reaction test's
#define PG_RHY_OVER_MS 7000         // rhythm's result card has more to read
#define PG_JUDGE_MS 520             // a PERFECT / GOOD / MISS stays up this long
#define PG_FX_MS 420                // a hit's burst

// The tunes a rhythm round may play, one picked at random each round. All
// three are in the jukebox and keep a steady Game Boy tempo (eighths of 226,
// 239 and 251 ms), which is what lets rhythmInitFromTracks() put every note on
// their grid; the battle themes do not, and are left out. The tier no longer
// picks the tune: it picks how much of the melody is played (RHY_MIN_UNITS).
// parkgame_test counts each tune's notes at every tier.
static const uint8_t PG_TUNES[] = { TUNE_ROUTE1, TUNE_PALLET, TUNE_CENTER };
#define PG_TUNE_COUNT (sizeof(PG_TUNES) / sizeof(PG_TUNES[0]))
const uint8_t *uiParkTunes() { return PG_TUNES; }
uint8_t uiParkTuneCount() { return PG_TUNE_COUNT; }
static uint8_t pgTune = TUNE_ROUTE1;
uint8_t uiParkTune() { return pgTune; }

// THE CLOCK. The round's time is millis() - pgStartAt, and pgStartAt is pulled
// onto the SPEAKER every frame (audioMusicPosMs()): the audio task starts the
// tune a frame or two after it is asked to, and a phone plays it a tenth of a
// second after that. A round timed from the wall clock alone had every note
// land early against what was heard -- "the beat doesn't match". The first
// position snaps; after that the anchor eases, since SDL's queue drains in
// 32 ms gulps and a snapping clock would judder the notes. With no tune
// sounding (sound off, the emulator) the wall clock simply runs on.
static bool pgLocked = false;      // pgStartAt has been set from the speaker
// For the round's log line: is the speaker keeping real time?
static uint32_t pgWall0 = 0;       // millis() the round started
static uint16_t pgSnaps = 0;       // times the anchor jumped (>200 ms) rather than eased
static uint32_t pgLatSum = 0, pgLatN = 0;
static int16_t pgCalMs = 0;        // the player's learned tap offset (rhythmLearnCal())

// What made the screen move, in round time.
struct PgFx { uint32_t at; uint8_t lane, kind; };   // kind: RHY_J_*
#define PG_FX_SLOTS 8
static PgFx pgFx[PG_FX_SLOTS];
static uint8_t pgFxNext = 0;
static uint32_t pgPressAt[RHY_LANES];   // the last press in each lane (+1, 0 = none)
static uint8_t pgMissShown[(RHY_MAX_NOTES + 7) / 8];   // notes whose MISS has had its burst
static uint32_t pgComboAt = 0;          // the combo last went up (+1, 0 = never)
static uint32_t pgMilestoneAt = 0;      // the multiplier last went up (+1, 0 = never)
static uint8_t pgMilestoneMul = 1;

// Where the rhythm game's lanes are, for the draw and the press alike.
struct PgLanes { int top, hitY, laneW; };
static PgLanes pgLanes() {
  PgLanes L;
  L.top = gameY(GAME_HUD_BOTTOM) + 40;
  L.hitY = gPanelH - gInsetBot - 200;
  L.laneW = 466 / RHY_LANES;
  return L;
}
// Fishing: the pond, and where the float rests on it.
struct PgPond { int cx, cy, rx, ry, floatX, floatY, bankY; };
static PgPond pgPond() {
  PgPond P;
  P.bankY = gameY(GAME_HUD_BOTTOM) + 150;
  P.cx = 466 / 2 + 30;
  P.rx = 200;
  P.cy = (P.bankY + gPanelH - gInsetBot) / 2 - 20;
  P.ry = (gPanelH - gInsetBot - P.bankY) / 2 - 70;
  if (P.ry > P.rx * 5 / 8) P.ry = P.rx * 5 / 8;   // a pond lies flat, seen from the bank
  if (P.ry < 60) P.ry = 60;
  P.floatX = P.cx + 40;
  P.floatY = P.cy - P.ry / 4;
  return P;
}

// For tests.
bool uiParkGameOpen() { return parkGameOpen; }
uint8_t uiParkGame() { return pgGame; }
bool uiParkGameOver() { return pgOverAt != 0; }
const TownGame &uiParkGamePaid() { return pgPaid; }
uint16_t uiParkGameScore() { return pgScore; }
const FishState &uiParkFish() { return pgFish; }
const RhythmState &uiParkRhythm() { return pgRhy; }
// The round's time at millis() `now`: never before the tune's first note.
static uint32_t pgT(uint32_t now) {
  const int32_t t = (int32_t)(now - pgStartAt);
  return t > 0 ? (uint32_t)t : 0;
}
// Once a frame: pull pgStartAt onto what the speaker is playing (see THE CLOCK).
static void pgFollowSpeaker(uint32_t now) {
  const int32_t pos = audioMusicPosMs();
  if (pos == AUDIO_POS_NONE) return;            // nothing sounding: the wall clock runs on
  if (pos == AUDIO_POS_STARTING) {              // asked, not yet heard: hold the round at 0
    if (!pgLocked) pgStartAt = now;
    return;
  }
  const uint32_t target = now - (uint32_t)pos;
  const int32_t d = (int32_t)(target - pgStartAt);
  pgLatSum += audioOutLatencyMs();
  pgLatN++;
  if (!pgLocked || d > 200 || d < -200) {       // the first fix, or the speaker stalled
    if (pgLocked) pgSnaps++;
    pgStartAt = target;
    pgLocked = true;
    return;
  }
  pgStartAt += d / 16 + (d > 0) - (d < 0);      // ease, and always close the last ms
}
uint32_t uiParkRhythmNow() { return pgT(millis()); }
int16_t uiParkRhythmCal() { return pgCalMs; }
void uiParkFollowSpeaker() { pgFollowSpeaker(millis()); }
// For the emulator's shots: a burst at round time `at`, as a tap or a miss makes.
void uiParkShotFx(uint8_t lane, uint8_t kind, uint32_t at) {
  pgFx[pgFxNext] = { at, lane, kind };
  pgFxNext = (uint8_t)((pgFxNext + 1) % PG_FX_SLOTS);
  if (kind != RHY_J_MISS) pgComboAt = at + 1;
}
// For the emulator's shots: set a moment of a round directly.
FishState &uiParkFishRef() { return pgFish; }
RhythmState &uiParkRhythmRef() { return pgRhy; }
void uiParkRewind(uint32_t ms) { pgStartAt -= ms; }
// The canvas point a press at lane `lane` lands on (the hit line's centre).
void uiParkLanePoint(uint8_t lane, int *x, int *y) {
  const PgLanes L = pgLanes();
  *x = L.laneW * lane + L.laneW / 2;
  *y = L.hitY;
}
void uiParkPondPoint(int *x, int *y) { const PgPond P = pgPond(); *x = P.floatX; *y = P.floatY; }

void parkGameStart(uint8_t game) {
  if (game >= TOWN_GAMES || townCanPlay(pet) != TOWN_OK) {
    sfxPlay(SFX_DENY);
    uiHaptic(HAPTIC_DENY);
    return;
  }
  sfxPlay(SFX_TAP);
  trainOpen = false;
  parkGameOpen = true;
  pgGame = game;
  pgTier = forkTrainTier(pet.level());
  pgOverAt = 0;
  pgBiteAt = 0;
  pgPaid = TownGame();
  pgScore = 0;
  pgStartAt = pgStepAt = millis();
  const uint32_t seed = (uint32_t)random(1, 0x7fffffff);
  if (game == TOWN_GAME_FISH) {
    fishInit(pgFish, seed, pgTier);
    return;
  }
  pgTune = PG_TUNES[seed % PG_TUNE_COUNT];
  RhyChannel ch[2];
  uint8_t nch = 0;
  for (uint8_t c = 0; c < 2; c++)
    if (audioTrackChannel(pgTune, c, &ch[nch].freq, &ch[nch].ms, &ch[nch].n, &ch[nch].loop, &ch[nch].stride)) nch++;
  if (nch) rhythmInitFromTracks(pgRhy, seed, pgTier, ch, nch);
  else rhythmInitRandom(pgRhy, seed, pgTier);
  pgPrevTrack = audioCurrentTrack();
  pgLocked = false;
  pgWall0 = millis();
  pgSnaps = 0;
  pgLatSum = pgLatN = 0;
  pgCalMs = (int16_t)(2 * forkData.st.rhyCal);
  memset(pgFx, 0, sizeof(pgFx));
  memset(pgPressAt, 0, sizeof(pgPressAt));
  pgFxNext = 0;
  memset(pgMissShown, 0, sizeof(pgMissShown));
  pgComboAt = pgMilestoneAt = 0;
  pgMilestoneMul = 1;
  audioRestartTrack(pgTune);   // from its first note, even if the park was already playing it
  audioTickMode(true);
}

// The score so far, and the rare fish landed.
static uint16_t pgScoreNow() { return pgGame == TOWN_GAME_FISH ? pgFish.score : pgRhy.score; }

// The round is over (or left): pay it once, and give the speaker back.
static void pgFinish() {
  pgScore = pgScoreNow();
  townGamePay(pet, pgGame, pgScore, pgGame == TOWN_GAME_FISH ? pgFish.rares : 0, pgTier, &pgPaid);
  if (pgGame == TOWN_GAME_RHYTHM) {
    audioTickMode(false);
    if (pgPrevTrack != 0xFF) audioPlayTrack(pgPrevTrack);
    else audioMusic(MUS_NONE);
    const int8_t cal = (int8_t)(rhythmLearnCal(pgCalMs, pgRhy) / 2);
    // where this round's taps landed, so a report of "off the beat" can be
    // read back from the log rather than guessed at
    printf("rhythm: %s tier %u, %u/%u/%u perfect/good/miss, taps %+ld ms on average over %u, offset %d -> %d ms\n",
           audioTrackName(pgTune), pgTier, pgRhy.perfects, pgRhy.goods, pgRhy.misses,
           pgRhy.offsetN ? (long)(pgRhy.offsetSum / pgRhy.offsetN) : 0L, pgRhy.offsetN, pgCalMs, 2 * cal);
    // and whether the music kept real time: the round's clock against the wall
    const uint32_t wall = millis() - pgWall0, t = pgT(millis());
    printf("rhythm: clock %lu ms over %lu ms of wall (%ld%%), %s, %u jumps, %lu notes, out latency %lu ms\n",
           (unsigned long)t, (unsigned long)wall, wall ? (long)(100 * (int64_t)t / wall) : 0L,
           pgLocked ? "on the speaker" : "on the wall clock (no music position)", pgSnaps,
           (unsigned long)pgRhy.count, (unsigned long)(pgLatN ? pgLatSum / pgLatN : 0));
    if (cal != forkData.st.rhyCal) {
      forkData.st.rhyCal = cal;
      forkData.markDirty();
    }
  }
}

void parkGameLeave() {
  if (!parkGameOpen) return;
  if (!pgOverAt) pgFinish();   // left early: banked, as every minigame does
  parkGameOpen = false;
  pgOverAt = 0;
}

// For the emulator's shots: how long ago the result screen should seem to
// have opened, so a still shows it settled rather than its first frame.
uint32_t gParkShotOverAge = 0;
static void pgOver() {
  pgFinish();
  pgOverAt = millis() - gParkShotOverAge;
  if (!pgOverAt) pgOverAt = 1;
  sfxPlay(pgPaid.record ? SFX_MEDAL : SFX_PLAY);
  if (pgPaid.record || pgPaid.item) uiHaptic(HAPTIC_CONFIRM);
}

bool parkGamePress(int16_t x, int16_t y) {
  if (!parkGameOpen) return false;
  if (pgOverAt) {   // the result screen: a tap after a moment closes it
    if (millis() - pgOverAt > 800) { parkGameOpen = false; pgOverAt = 0; return true; }
    return false;
  }
  if (y < gameY(GAME_HUD_BOTTOM)) return false;   // the HUD is not the game
  if (pgGame == TOWN_GAME_FISH) {
    // the clock first, so a press decides against the time it was made
    const uint32_t now = millis();
    if (fishStep(pgFish, now - pgStepAt)) pgBiteAt = now;
    pgStepAt = now;
    const uint8_t before = pgFish.phase;
    fishTap(pgFish);
    if (before == FISH_IDLE && pgFish.phase == FISH_WAIT) { sfxPlay(SFX_TAP); return true; }
    if (before == FISH_WAIT || before == FISH_BITE) {
      const bool got = fishPoints(pgFish.result) > 0;
      sfxPlay(got ? (pgFish.result == FISHRES_RARE ? SFX_MEDAL : SFX_PLAY) : SFX_DENY);
      uiHaptic(got ? HAPTIC_HIT : HAPTIC_DENY);
      return true;
    }
    return false;
  }
  const uint8_t lane = (uint8_t)(x * RHY_LANES / 466 < RHY_LANES ? x * RHY_LANES / 466 : RHY_LANES - 1);
  const uint32_t t = pgT(millis());
  pgPressAt[lane] = t + 1;
  // judged where this player's taps land on this phone (pgCalMs), never before 0
  const uint32_t judged = (int32_t)t > pgCalMs ? (uint32_t)((int32_t)t - pgCalMs) : 0;
  const uint8_t mulBefore = rhythmMultiplier(pgRhy.combo);
  const uint8_t j = rhythmTap(pgRhy, lane, judged);
  if (j == RHY_NONE) return false;
  pgFx[pgFxNext] = { t, lane, j };
  pgFxNext = (uint8_t)((pgFxNext + 1) % PG_FX_SLOTS);
  pgComboAt = t + 1;
  // a soft blip at the note's own pitch, over the music rather than instead of it
  audioHitTick(pgRhy.notes[pgRhy.lastNote].freq, j == RHY_J_PERFECT);
  if (rhythmMultiplier(pgRhy.combo) > mulBefore) {
    pgMilestoneAt = t + 1;
    pgMilestoneMul = rhythmMultiplier(pgRhy.combo);
  }
  uiHaptic(HAPTIC_HIT);
  return true;
}

// The live pet at (x, feet), about `tall` pixels high, as the games draw it.
static void pgDrawPet(int x, int feet, int tall, uint8_t act = PMD_IDLE) {
  if (pmd.loaded) {
    drawPmdAct(act, x, feet, millis(), true, false, tall >= 120 ? gameR(3) : gameR(2));
    return;
  }
  if (!mon.loaded || !mon.h) return;
  int s = tall / mon.h;
  if (s < 2) s = 2;
  const int w = mon.w * s, h = mon.h * s;
  const uint16_t fm = mon.frameMs ? mon.frameMs : 100;
  const uint16_t fi = (millis() / fm) % mon.frames;
  const uint8_t *fr = mon.data + (uint32_t)fi * mon.w * mon.h;
  const int px = x - w / 2, py = feet - h;
  for (int r = 0; r < mon.h; r++) {
    const uint8_t *row = fr + r * mon.w;
    forRuns(mon.w, [&](int c) { return indexedKey(row[c], false); },
            [&](int c0, int len, int k) { gfx->fillRect(px + c0 * s, py + r * s, len * s, s, mon.pal[k]); });
  }
}

// A fish leaping from the water: bigger for a better catch.
static void pgDrawFish(int x, int y, uint8_t result) {
  const int len = result == FISHRES_RARE ? 90 : result == FISHRES_MEDIUM ? 64 : 42;
  const uint16_t body = result == FISHRES_RARE ? C565(238, 186, 52) : result == FISHRES_MEDIUM ? C565(226, 108, 84) : C565(120, 164, 196);
  gfx->fillTriangle(x + len / 2 - 4, y, x + len / 2 + len / 3, y - len / 4, x + len / 2 + len / 3, y + len / 4, body);
  pgFillEllipse(x, y, len / 2, len / 4, body);
  pgDrawEllipse(x, y, len / 2, len / 4, UI_INK);
  gfx->fillCircle(x - len / 4, y - len / 16, 4, UI_INK);
}

// The cursor x that centres `s` on cx. The UI font centres its proportional
// glyphs inside the old monospace box, so it is that box (6 px a character a
// size) that must be centred, not the narrower width uiTextW() measures: that
// put every line here a few px right of centre on the phone (more, the longer
// the line). gameTextC() centres the same way.
static int pgCentreX(int cx, int size, const char *s) { return cx - (int)strlen(s) * 3 * size; }

// A line of text centred at canvas row y, dropping from size 3 to 2 to fit.
static void pgText(const char *s, int y, uint16_t color, int size = 3) {
  while (size > 2 && uiTextW(size, s) > 466 - 40) size--;
  gfx->setTextColor(color);
  gfx->setTextSize(size);
  gfx->setCursor(pgCentreX(466 / 2, size, s), y);
  gfx->print(s);
}

static void pgRenderOverRhythm(uint16_t ink);
static void pgRenderOver(uint16_t ink) {
  if (millis() - pgOverAt >= (pgGame == TOWN_GAME_RHYTHM ? PG_RHY_OVER_MS : PG_OVER_MS)) {
    parkGameOpen = false;
    pgOverAt = 0;
    return;
  }
  if (pgGame == TOWN_GAME_RHYTHM) { pgRenderOverRhythm(ink); return; }
  char b[40];
  snprintf(b, sizeof(b), T(S_SCORE_FMT), pgScore);
  gfx->setTextColor(ink);
  gameTextC(b, 150, 4);
  if (pgPaid.record && pgScore > 0) {
    gfx->setTextColor(UI_BAR_WARN);
    gameTextC(T(S_NEW_RECORD), 206, 2);
  } else {
    snprintf(b, sizeof(b), T(S_RECORD_FMT), townGameBest(pgGame));
    gfx->setTextColor(ink);
    gameTextC(b, 206, 2);
  }
  // what it paid, as the park's chips
  int y = gameY(250);
  char c[3][32];
  uint16_t col[3];
  int n = 0;
  if (pgPaid.joy) { snprintf(c[n], sizeof(c[n]), FT(FS_TOWN_JOY_FMT), pgPaid.joy); col[n++] = C565(224, 86, 154); }
  if (pgPaid.bond) { snprintf(c[n], sizeof(c[n]), FT(FS_TOWN_BOND_FMT), pgPaid.bond); col[n++] = UI_PHONE_NAVY; }
  if (pgPaid.item) { snprintf(c[n], sizeof(c[n]), FT(FS_PG_FOUND_FMT), itemEntry(pgPaid.item).name); col[n++] = UI_BAR_OK; }
  for (int i = 0; i < n; i++, y += 60) {
    const int w = uiTextW(2, c[i]) + 24;
    twChip(466 / 2 - w / 2, y, col[i], UI_WHITE, c[i]);
  }
  if (!pgPaid.joy && pgScore && pgPaid.capped) pgText(FT(FS_TOWN_CAPPED), y + 10, UI_INK_SOFT, 2);
}

static void pgRenderFish(uint32_t now, uint16_t ink) {
  if (fishStep(pgFish, now - pgStepAt)) {
    pgBiteAt = now;
    sfxPlay(SFX_STATUS);
    uiHaptic(HAPTIC_CONFIRM);   // the float dips: feel it as well as see it
  }
  pgStepAt = now;
  if (pgFish.phase == FISH_DONE) { pgOver(); pgRenderOver(ink); return; }
  const bool night = sceneNight();
  const PgPond P = pgPond();
  // grass from the bank down, the pond on it
  gfx->fillRect(0, P.bankY, 466, gPanelH - P.bankY, night ? C565(40, 84, 52) : C565(118, 190, 96));
  pgFillEllipse(P.cx, P.cy, P.rx + 10, P.ry + 10, night ? C565(70, 72, 60) : C565(196, 176, 128));
  pgFillEllipse(P.cx, P.cy, P.rx, P.ry, night ? C565(26, 52, 96) : C565(96, 172, 226));
  pgFillEllipse(P.cx - P.rx / 3, P.cy - P.ry / 3, P.rx / 3, P.ry / 8, night ? C565(46, 76, 124) : C565(160, 210, 240));
  // the pet on the bank, the rod over the water
  const int petX = 70, feet = P.cy + P.ry - 10;
  pgDrawPet(petX, feet, 150);
  const int tipX = petX + 110, tipY = feet - 190;
  gfx->drawLine(petX + 20, feet - 60, tipX, tipY, C565(120, 80, 40));
  gfx->drawLine(petX + 21, feet - 60, tipX + 1, tipY, C565(120, 80, 40));
  // the float: out on the water once cast, bobbing, under on a bite
  const bool out = pgFish.phase == FISH_WAIT || pgFish.phase == FISH_BITE ||
                   (pgFish.phase == FISH_RESULT && pgFish.result == FISHRES_EARLY);
  if (out) {
    int fy = P.floatY + (int)(4 * sinf(now / 260.0f));
    if (pgFish.phase == FISH_BITE) fy += 14 + (int)(5 * sinf(now / 45.0f));
    gfx->drawLine(tipX, tipY, P.floatX, fy - 12, C565(240, 240, 240));
    if (pgFish.phase == FISH_BITE) {
      const uint32_t a = now - pgBiteAt;
      pgDrawEllipse(P.floatX, P.floatY + 8, 26 + a / 12, 9 + a / 40, UI_WHITE);
      pgDrawEllipse(P.floatX, P.floatY + 8, 46 + a / 9, 15 + a / 30, UI_WHITE);
    } else {
      pgDrawEllipse(P.floatX, P.floatY + 8, 26, 8, night ? C565(90, 120, 170) : C565(200, 230, 248));
    }
    gfx->fillCircle(P.floatX, fy - 10, 12, UI_BAR_BAD);
    gfx->fillRect(P.floatX - 12, fy - 10, 25, 12, UI_WHITE);
    gfx->drawCircle(P.floatX, fy - 10, 12, UI_INK);
  } else {
    gfx->drawLine(tipX, tipY, tipX, tipY + 60, C565(240, 240, 240));
  }
  if (pgFish.phase == FISH_RESULT && fishPoints(pgFish.result))
    pgDrawFish(P.floatX - 10, P.floatY - 40 - (int)(pgFish.phaseMs / 20), pgFish.result);

  // the line that says what to do, or what happened
  FStrId say = FS_PG_CAST;
  uint16_t sc = ink;
  if (pgFish.phase == FISH_WAIT) say = FS_PG_WAIT;
  else if (pgFish.phase == FISH_BITE) { say = FS_PG_BITE; sc = UI_BAR_BAD; }
  else if (pgFish.phase == FISH_RESULT) {
    switch (pgFish.result) {
      case FISHRES_EARLY: say = FS_PG_EARLY; sc = UI_INK_SOFT; break;
      case FISHRES_AWAY: say = FS_PG_AWAY; sc = UI_INK_SOFT; break;
      case FISHRES_SMALL: say = FS_PG_SMALL; break;
      case FISHRES_MEDIUM: say = FS_PG_MEDIUM; sc = UI_BAR_WARN; break;
      default: say = FS_PG_RARE; sc = UI_BAR_WARN; break;
    }
  }
  pgText(FT(say), gameY(GAME_HUD_BOTTOM) + 30, sc, say == FS_PG_BITE ? 5 : 3);
  char b[24];
  snprintf(b, sizeof(b), FT(FS_PG_CASTS_FMT), (unsigned)(pgFish.casts ? pgFish.casts : 1), (unsigned)FISH_CASTS);
  pgText(b, gameY(GAME_HUD_BOTTOM) + 90, UI_INK_SOFT, 2);
  drawGameHud(pgFish.score, townGameBest(TOWN_GAME_FISH), -1,
              (uint32_t)(FISH_CASTS - pgFish.casts) + (pgFish.phase == FISH_WAIT || pgFish.phase == FISH_BITE),
              FISH_CASTS);
  drawTrainPay(pgTier);
}

static const uint16_t PG_LANE_COLOR[RHY_LANES] = { C565(236, 84, 92), C565(80, 196, 112), C565(84, 140, 240) };
#define PG_GOLD C565(255, 206, 64)
#define PG_MISS_RED C565(226, 70, 70)

// Where 0..1 of the way through the current beat the round is, for everything
// that moves with the music. 0 without a beat (never, in practice).
static float pgBeatPhase(uint32_t t) {
  if (!pgRhy.beatMs) return 0;
  int32_t d = ((int32_t)t - (int32_t)pgRhy.beat0Ms) % (int32_t)pgRhy.beatMs;
  if (d < 0) d += pgRhy.beatMs;
  return (float)d / pgRhy.beatMs;
}

// Text with an ink outline, centred on cx: it has to read over the stage, the
// sky and the notes alike. Drops a size until it fits `maxW`.
static void pgOutlined(const char *s, int cx, int y, int size, uint16_t color, int maxW = 440) {
  while (size > 2 && (int)strlen(s) * 6 * size > maxW) size--;
  const int x = pgCentreX(cx, size, s);
  const int o = size >= 5 ? 3 : 2;
  gfx->setTextSize(size);
  gfx->setTextColor(UI_INK);
  for (int dy = -o; dy <= o; dy += o)
    for (int dx = -o; dx <= o; dx += o) {
      if (!dx && !dy) continue;
      gfx->setCursor(x + dx, y + dy);
      gfx->print(s);
    }
  gfx->setTextColor(color);
  gfx->setCursor(x, y);
  gfx->print(s);
}

// A thick ring: what a burst is drawn with.
static void pgRing(int cx, int cy, int r, int th, uint16_t c) {
  for (int i = 0; i < th && r - i > 0; i++) gfx->drawCircle(cx, cy, r - i, c);
}

// A falling note: a lane-coloured orb with a shaded underside, a shine and a
// short trail, so it reads as moving even between frames.
static void pgDrawNote(int cx, int y, uint16_t col, uint16_t laneBg, bool near) {
  for (int k = 3; k >= 1; k--)
    gfx->fillCircle(cx, y - k * 15, 30 - k * 6, gridMix(laneBg, col, 150 - k * 35));
  gfx->fillCircle(cx, y, 31, UI_INK);
  gfx->fillCircle(cx, y, 28, gridMix(col, UI_INK, 70));
  gfx->fillCircle(cx, y - 4, 25, col);
  gfx->fillCircle(cx - 9, y - 12, 7, gridMix(col, UI_WHITE, 190));
  if (near) pgRing(cx, y, 37, 2, UI_WHITE);
}

// A small quaver, floating off the dancing pet.
static void pgDrawQuaver(int x, int y, uint16_t c) {
  gfx->fillCircle(x, y, 7, c);
  gfx->fillRect(x + 4, y - 24, 4, 24, c);
  gfx->fillTriangle(x + 7, y - 24, x + 18, y - 16, x + 7, y - 14, c);
}

static void pgRenderRhythm(uint32_t now, uint16_t ink) {
  pgFollowSpeaker(now);
  const uint32_t t = pgT(now);
  const uint8_t missesBefore = pgRhy.misses;
  if (rhythmStep(pgRhy, t)) uiHaptic(HAPTIC_DENY);
  if (pgRhy.misses != missesBefore)   // each new miss gets its own burst, in its own lane
    for (uint8_t i = 0; i < pgRhy.count; i++)
      if (pgRhy.notes[i].state == RHY_MISS && !(pgMissShown[i / 8] >> (i % 8) & 1)) {
        pgMissShown[i / 8] |= (uint8_t)(1u << (i % 8));
        pgFx[pgFxNext] = { t, pgRhy.notes[i].lane, RHY_J_MISS };
        pgFxNext = (uint8_t)((pgFxNext + 1) % PG_FX_SLOTS);
      }
  if (pgRhy.done) { pgOver(); pgRenderOver(ink); return; }
  const PgLanes L = pgLanes();
  const bool night = sceneNight();
  const float ph = pgBeatPhase(t);
  const float pulse = ph < 0.25f ? 1.0f - ph * 4 : 0.0f;   // a flash on each beat, gone by its quarter
  const bool milestone = pgMilestoneAt && t + 1 - pgMilestoneAt < 700;

  // THE STAGE: a dark panel the lanes run down, its rim lit on a multiplier
  const int sx = 6, sw = 466 - 12, sy = L.top - 14, sh = L.hitY + 66 - sy;
  const uint16_t stage = night ? C565(14, 16, 34) : C565(28, 32, 64);
  gfx->fillRoundRect(sx, sy, sw, sh, 26, stage);
  uint16_t laneBg[RHY_LANES];
  for (uint8_t l = 0; l < RHY_LANES; l++) {
    const int x = l * L.laneW + 12, w = L.laneW - 24;
    laneBg[l] = gridMix(stage, PG_LANE_COLOR[l], 26);
    uint16_t c = laneBg[l];
    // a press lights its lane; a miss reddens it
    if (pgPressAt[l] && t + 1 - pgPressAt[l] < 160)
      c = gridMix(c, PG_LANE_COLOR[l], 110 - (int)(t + 1 - pgPressAt[l]) * 110 / 160);
    gfx->fillRoundRect(x, sy + 10, w, sh - 20, 18, c);
  }
  // the beat, scrolling down with the notes: one line per beat
  if (pgRhy.beatMs) {
    const int span = L.hitY - L.top - 30;
    int32_t first = ((int32_t)t - (int32_t)pgRhy.beat0Ms) / (int32_t)pgRhy.beatMs;
    for (int32_t k = first; k < first + 8; k++) {
      const int32_t tb = (int32_t)pgRhy.beat0Ms + k * (int32_t)pgRhy.beatMs;
      if (tb < (int32_t)t || tb > (int32_t)(t + RHY_FALL_MS)) continue;
      const int y = L.hitY - (int)((tb - (int32_t)t) * span / RHY_FALL_MS);
      if (y < sy + 14) continue;
      gfx->drawFastHLine(sx + 16, y, sw - 32, gridMix(stage, UI_WHITE, 34));
    }
  }
  const uint16_t rimBase = night ? gridMix(stage, UI_WHITE, 70) : UI_INK;   // the night sky is as dark as ink
  const uint16_t rim = milestone ? PG_GOLD : gridMix(rimBase, PG_GOLD, (int)(pulse * 90));
  for (int i = 0; i < 3; i++) gfx->drawRoundRect(sx + i, sy + i, sw - 2 * i, sh - 2 * i, 26 - i, rim);

  // the combo, big and dim behind the notes; bright for a moment as it rises
  if (pgRhy.combo >= 2) {
    char b[24];
    snprintf(b, sizeof(b), FT(FS_PG_COMBO_FMT), pgRhy.combo);
    const bool pop = pgComboAt && t + 1 - pgComboAt < 110;
    const uint16_t c = rhythmMultiplier(pgRhy.combo) > 1 ? PG_GOLD : UI_WHITE;
    const int size = pop ? 6 : 5;
    gfx->setTextSize(size);
    gfx->setTextColor(pop ? c : gridMix(stage, c, 95));
    gfx->setCursor(pgCentreX(466 / 2, size, b), L.top + (L.hitY - L.top) / 4 - size * 4);
    gfx->print(b);
  }

  // the targets: a ring per lane on the hit line, breathing with the beat
  for (uint8_t l = 0; l < RHY_LANES; l++) {
    const int cx = l * L.laneW + L.laneW / 2;
    const bool pressed = pgPressAt[l] && t + 1 - pgPressAt[l] < 100;
    gfx->fillCircle(cx, L.hitY, 42, pressed ? gridMix(stage, PG_LANE_COLOR[l], 150) : gridMix(stage, UI_INK, 120));
    pgRing(cx, L.hitY, 46 + (int)(pulse * 5), 5, PG_LANE_COLOR[l]);
    gfx->drawCircle(cx, L.hitY, 30, gridMix(stage, UI_WHITE, 70));
  }

  // the notes falling toward them
  for (uint8_t i = 0; i < pgRhy.count; i++) {
    const RhyNote &n = pgRhy.notes[i];
    if (n.state != RHY_PENDING) continue;
    if (n.dueMs > t + RHY_FALL_MS) break;   // in time order: the rest are higher still
    const int32_t ahead = (int32_t)n.dueMs - (int32_t)t;
    const int y = L.hitY - (int)(ahead * (L.hitY - L.top - 30) / RHY_FALL_MS);
    if (y - 30 < sy + 10 - 40) continue;
    pgDrawNote(n.lane * L.laneW + L.laneW / 2, y, PG_LANE_COLOR[n.lane], laneBg[n.lane], ahead < 140 && ahead > -60);
  }

  // the bursts: a ring and sparks for a hit (gold for PERFECT), a cross for a miss
  const PgFx *latest = nullptr;
  for (uint8_t k = 0; k < PG_FX_SLOTS; k++) {
    const PgFx &f = pgFx[k];
    if (f.kind == RHY_NONE || t < f.at) continue;
    const uint32_t age = t - f.at;
    if (age < PG_JUDGE_MS && (!latest || f.at >= latest->at)) latest = &f;
    if (age >= PG_FX_MS) continue;
    const float a = (float)age / PG_FX_MS;
    const int cx = f.lane * L.laneW + L.laneW / 2;
    if (f.kind == RHY_J_MISS) {
      const int r = 20 - (int)(a * 6);
      const uint16_t c = gridMix(PG_MISS_RED, stage, (int)(a * 200));
      for (int w = -3; w <= 3; w++) {
        gfx->drawLine(cx - r + w, L.hitY - r, cx + r + w, L.hitY + r, c);
        gfx->drawLine(cx + r + w, L.hitY - r, cx - r + w, L.hitY + r, c);
      }
      continue;
    }
    const bool perfect = f.kind == RHY_J_PERFECT;
    const uint16_t col = perfect ? PG_GOLD : PG_LANE_COLOR[f.lane];
    if (a < 0.3f) gfx->fillCircle(cx, L.hitY, 40 - (int)(a * 100), gridMix(col, UI_WHITE, 200));
    pgRing(cx, L.hitY, 48 + (int)(a * (perfect ? 64 : 42)), 1 + (int)((1 - a) * 7), gridMix(col, stage, (int)(a * 160)));
    const int sparks = perfect ? 10 : 6;
    for (int i = 0; i < sparks; i++) {
      const float th = i * 6.2831853f / sparks + f.lane * 0.4f;
      const float d = 46 + a * (perfect ? 90 : 60);
      gfx->fillCircle(cx + (int)(cosf(th) * d), L.hitY + (int)(sinf(th) * d), 2 + (int)((1 - a) * 5),
                      i % 2 ? UI_WHITE : col);
    }
  }

  // the word for the latest judgement: it pops, then drifts up
  if (latest) {
    const uint32_t age = t - latest->at;
    const FStrId j = latest->kind == RHY_J_PERFECT ? FS_PG_PERFECT : latest->kind == RHY_J_GOOD ? FS_PG_GOOD : FS_PG_MISS;
    const uint16_t c = latest->kind == RHY_J_PERFECT ? PG_GOLD : latest->kind == RHY_J_GOOD ? PG_LANE_COLOR[1] : PG_MISS_RED;
    int x = 466 / 2;
    if (latest->kind == RHY_J_MISS && age < 180) x += (age / 30) % 2 ? 7 : -7;
    const int y = L.top + (L.hitY - L.top) * 55 / 100 - (int)(age * 26 / PG_JUDGE_MS);
    pgOutlined(FT(j), x, y, age < 90 ? 7 : 6, c);
    // a GOOD says which way it was off, so the player can fix it
    if (latest->kind == RHY_J_GOOD && latest == &pgFx[(pgFxNext + PG_FX_SLOTS - 1) % PG_FX_SLOTS])
      pgOutlined(FT(pgRhy.lastOffsetMs < 0 ? FS_PG_EARLY_HIT : FS_PG_LATE_HIT), 466 / 2, y + 58, 3, UI_WHITE);
  }

  // a new multiplier: x2! x3!
  if (milestone) {
    char b[8];
    snprintf(b, sizeof(b), "x%u!", (unsigned)pgMilestoneMul);
    const uint32_t age = t + 1 - pgMilestoneAt;
    pgOutlined(b, 466 / 2, L.top + (L.hitY - L.top) * 30 / 100, age < 120 ? 10 : 9, PG_GOLD);
  }

  // the count-in: the last three beats before the first note
  if (pgRhy.count && pgRhy.beatMs && t < pgRhy.notes[0].dueMs) {
    const uint32_t left = pgRhy.notes[0].dueMs - t;
    const uint32_t beats = (left + pgRhy.beatMs - 1) / pgRhy.beatMs;
    if (beats >= 1 && beats <= 3) {
      char b[4];
      snprintf(b, sizeof(b), "%u", (unsigned)beats);
      const uint32_t into = pgRhy.beatMs - (left - (beats - 1) * pgRhy.beatMs);
      pgOutlined(b, 466 / 2, L.top + (L.hitY - L.top) * 32 / 100, into < 120 ? 13 : 11, UI_WHITE);
    }
  }

  // over the stage: what to do, then the multiplier
  const uint8_t mul = rhythmMultiplier(pgRhy.combo);
  if (t < RHY_LEADIN_MS + 500 && pgRhy.combo == 0) {
    pgText(FT(FS_PG_RHY_HINT), L.top - 44, ink, 2);
  } else if (mul > 1) {
    char b[8];
    snprintf(b, sizeof(b), "x%u", (unsigned)mul);
    const int w = 76;
    gfx->fillRoundRect(466 / 2 - w / 2, L.top - 52, w, 34, 17, mul > 2 ? PG_GOLD : UI_PHONE_NAVY);
    gfx->setTextSize(3);
    gfx->setTextColor(mul > 2 ? UI_INK : UI_WHITE);
    gfx->setCursor(pgCentreX(466 / 2, 3, b), L.top - 46);
    gfx->print(b);
  }

  // the pet, dancing under the stage: it hops between beats and lands on them,
  // strikes a pose for a PERFECT and flinches at a miss
  const int petFeet = gPanelH - gInsetBot - 12 - (int)(4 * ph * (1 - ph) * 22);
  uint8_t act = PMD_IDLE;
  if (latest && t - latest->at < 360) {
    if (latest->kind == RHY_J_MISS) act = PMD_HURT;
    else if (latest->kind == RHY_J_PERFECT && pmd.has(PMD_POSE)) act = PMD_POSE;
    else if (pmd.has(PMD_HOP)) act = PMD_HOP;
  }
  if (!pmd.has(act)) act = PMD_IDLE;
  // and a quaver off it on each of the last few beats, alternating sides
  if (pgRhy.beatMs && t >= pgRhy.beat0Ms) {
    const uint32_t b = (t - pgRhy.beat0Ms) / pgRhy.beatMs;
    for (uint32_t k = 0; k < 3 && k <= b; k++) {
      const uint32_t age = t - (pgRhy.beat0Ms + (b - k) * pgRhy.beatMs);
      if (age > 1000) continue;
      const int side = (b - k) % 2 ? 1 : -1;
      const int x = 466 / 2 + side * (70 + (int)(age * 40 / 1000));
      const int y = petFeet - 50 - (int)(age * 50 / 1000);
      pgDrawQuaver(x, y, gridMix(PG_LANE_COLOR[(b - k) % RHY_LANES], UI_WHITE, (int)(age * 200 / 1000)));
    }
  }
  pgDrawPet(466 / 2, petFeet, 110, act);
  drawGameHud(pgRhy.score, townGameBest(TOWN_GAME_RHYTHM), -1,
              t < pgRhy.endMs ? pgRhy.endMs - t : 0, pgRhy.endMs ? pgRhy.endMs : 1);
  drawTrainPay(pgTier);
}

// Rhythm's result: a grade that stamps in, the score, and the round counted up
// -- PERFECT, GOOD, MISS and the longest combo -- then what it paid.
static void pgRenderOverRhythm(uint16_t ink) {
  const uint32_t age = millis() - pgOverAt;
  const char g = rhythmGrade(pgRhy);
  const uint16_t gc = g == 'S' ? PG_GOLD : g == 'A' ? PG_LANE_COLOR[1] : g == 'B' ? PG_LANE_COLOR[2]
                    : g == 'C' ? C565(240, 150, 60) : C565(150, 150, 160);
  const int cy = gInsetTop + gameY(GAME_HUD_BOTTOM) / 2 + 40;
  // the grade's disc grows in, overshoots and settles
  const float a = age < 300 ? age / 300.0f : 1.0f;
  const int r = (int)(84 * (a < 0.8f ? a * 1.25f * 1.12f : 1.12f - (a - 0.8f) * 0.6f));
  if (r > 4) {
    gfx->fillCircle(466 / 2, cy, r + 5, UI_INK);
    gfx->fillCircle(466 / 2, cy, r, gc);
    gfx->fillCircle(466 / 2 - r / 3, cy - r / 3, r / 5, gridMix(gc, UI_WHITE, 150));
  }
  if (age >= 180) {
    char gs[2] = { g, 0 };
    pgOutlined(gs, 466 / 2, cy - 42, age < 280 ? 15 : 14, UI_WHITE);
  }
  // rays behind an S, turning
  if (g == 'S' && age >= 300)
    for (int i = 0; i < 12; i++) {
      const float th = i * 0.5235988f + age / 1400.0f;
      const int r0 = 100, r1 = 100 + 18 + (i % 2) * 12;
      gfx->drawLine(466 / 2 + (int)(cosf(th) * r0), cy + (int)(sinf(th) * r0),
                    466 / 2 + (int)(cosf(th) * r1), cy + (int)(sinf(th) * r1), PG_GOLD);
    }
  char b[40];
  int y = cy + 112;
  snprintf(b, sizeof(b), "%u%%", (unsigned)rhythmAccuracy(pgRhy));
  pgText(b, y, ink, 3);
  y += 44;
  snprintf(b, sizeof(b), T(S_SCORE_FMT), pgScore);
  gfx->setTextColor(ink);
  pgText(b, y, ink, 5);
  y += 52;
  if (pgPaid.record && pgScore > 0) {
    pgText(T(S_NEW_RECORD), y, UI_BAR_WARN, 3);
  } else {
    snprintf(b, sizeof(b), T(S_RECORD_FMT), townGameBest(pgGame));
    pgText(b, y, ink, 2);
  }
  y += 50;
  // the round, counted up over most of a second
  const float up = age < 900 ? age / 900.0f : 1.0f;
  const struct { FStrId label; uint16_t n; uint16_t c; } rows[3] = {
    { FS_PG_PERFECT, pgRhy.perfects, PG_GOLD },
    { FS_PG_GOOD, pgRhy.goods, PG_LANE_COLOR[1] },
    { FS_PG_MISS, pgRhy.misses, PG_MISS_RED },
  };
  const int px = 60, pw = 466 - 120;
  gfx->fillRoundRect(px, y - 14, pw, 3 * 40 + 52, 20, UI_INK);
  gfx->fillRoundRect(px + 3, y - 11, pw - 6, 3 * 40 + 46, 18, sceneNight() ? C565(28, 32, 64) : C565(250, 247, 238));
  const uint16_t rowInk = sceneNight() ? UI_WHITE : UI_INK;
  for (int i = 0; i < 3; i++, y += 40) {
    gfx->fillCircle(px + 30, y + 10, 9, rows[i].c);
    // the font centres its glyphs in the old monospace box (pgCentreX()), so
    // a left or right edge is placed from the measured width inside that box
    const char *lab = FT(rows[i].label);
    gfx->setTextSize(3);
    gfx->setTextColor(rowInk);
    gfx->setCursor(px + 50 - ((int)strlen(lab) * 18 - uiTextW(3, lab)) / 2, y);
    gfx->print(lab);
    snprintf(b, sizeof(b), "%u", (unsigned)(rows[i].n * up + 0.5f));
    gfx->setCursor(px + pw - 24 - ((int)strlen(b) * 18 + uiTextW(3, b)) / 2, y);
    gfx->print(b);
  }
  snprintf(b, sizeof(b), FT(FS_PG_MAXCOMBO_FMT), (unsigned)(pgRhy.bestCombo * up + 0.5f));
  gfx->setTextSize(2);
  gfx->setTextColor(sceneNight() ? UI_WHITE : UI_INK_SOFT);
  gfx->setCursor(pgCentreX(466 / 2, 2, b), y + 2);
  gfx->print(b);
  y += 62;
  // what it paid, as the park's chips, once the count is done
  if (age < 900) return;
  char c[3][32];
  uint16_t col[3];
  int n = 0;
  if (pgPaid.joy) { snprintf(c[n], sizeof(c[n]), FT(FS_TOWN_JOY_FMT), pgPaid.joy); col[n++] = C565(224, 86, 154); }
  if (pgPaid.bond) { snprintf(c[n], sizeof(c[n]), FT(FS_TOWN_BOND_FMT), pgPaid.bond); col[n++] = UI_PHONE_NAVY; }
  if (pgPaid.item) { snprintf(c[n], sizeof(c[n]), FT(FS_PG_FOUND_FMT), itemEntry(pgPaid.item).name); col[n++] = UI_BAR_OK; }
  int w[3], total = 0;
  for (int i = 0; i < n; i++) { w[i] = uiTextW(2, c[i]) + 24; total += w[i] + (i ? 12 : 0); }
  int x = 466 / 2 - total / 2;
  if (total > 440) {   // too wide for a row: stack them
    for (int i = 0; i < n; i++, y += 50) twChip(466 / 2 - w[i] / 2, y, col[i], UI_WHITE, c[i]);
  } else {
    for (int i = 0; i < n; i++) { twChip(x, y, col[i], UI_WHITE, c[i]); x += w[i] + 12; }
    if (n) y += 50;
  }
  if (!pgPaid.joy && pgScore && pgPaid.capped) pgText(FT(FS_TOWN_CAPPED), y + 4, UI_INK_SOFT, 2);
}

void renderParkGame() {
  const uint32_t now = millis();
  drawGameScene();
  const uint16_t ink = sceneNight() ? UI_INK_NIGHT : UI_INK;
  if (pgOverAt) pgRenderOver(ink);
  else if (pgGame == TOWN_GAME_FISH) pgRenderFish(now, ink);
  else pgRenderRhythm(now, ink);
  gfx->flush();   // without this the panel never updates and the screen freezes
}
