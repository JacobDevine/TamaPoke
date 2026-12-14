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
#define PG_JUDGE_MS 500             // a PERFECT / GOOD / MISS stays up this long

// The tune a rhythm round plays, by tier. Each is in the jukebox, and the
// notes fall on its melody (rhythmInitFromTune()). Chosen so a round never
// thins out as the tier rises: Route 1 gives 28 notes at tier 0, Pallet Town
// 46 at tier 1, the Pokemon Center 56 at tiers 2 and 3 (tier 3 is harder by
// its windows). parkgame_test measures this rather than trusting the comment.
static const uint8_t PG_TUNES[RHY_TIERS] = { TUNE_ROUTE1, TUNE_PALLET, TUNE_CENTER, TUNE_CENTER };
const uint8_t *uiParkTunes() { return PG_TUNES; }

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
uint32_t uiParkRhythmNow() { return millis() - pgStartAt; }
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
  const uint8_t tune = PG_TUNES[rhythmTier(pgTier)];
  const uint16_t *f = nullptr, *ms = nullptr;
  uint16_t n = 0, loop = 0, stride = 0;
  if (audioTrackMelody(tune, &f, &ms, &n, &loop, &stride)) rhythmInitFromTune(pgRhy, seed, pgTier, f, ms, n, loop, stride);
  else rhythmInitRandom(pgRhy, seed, pgTier);
  pgPrevTrack = audioCurrentTrack();
  audioPlayTrack(tune);   // t = 0 is now: the first note of the tune
}

// The score so far, and the rare fish landed.
static uint16_t pgScoreNow() { return pgGame == TOWN_GAME_FISH ? pgFish.score : pgRhy.score; }

// The round is over (or left): pay it once, and give the speaker back.
static void pgFinish() {
  pgScore = pgScoreNow();
  townGamePay(pet, pgGame, pgScore, pgGame == TOWN_GAME_FISH ? pgFish.rares : 0, pgTier, &pgPaid);
  if (pgGame == TOWN_GAME_RHYTHM) {
    if (pgPrevTrack != 0xFF) audioPlayTrack(pgPrevTrack);
    else audioMusic(MUS_NONE);
  }
}

void parkGameLeave() {
  if (!parkGameOpen) return;
  if (!pgOverAt) pgFinish();   // left early: banked, as every minigame does
  parkGameOpen = false;
  pgOverAt = 0;
}

static void pgOver() {
  pgFinish();
  pgOverAt = millis();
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
  const uint8_t j = rhythmTap(pgRhy, lane, millis() - pgStartAt);
  if (j == RHY_NONE) return false;
  uiHaptic(HAPTIC_HIT);
  return true;
}

// The live pet at (x, feet), about `tall` pixels high, as the games draw it.
static void pgDrawPet(int x, int feet, int tall) {
  if (pmd.loaded) {
    drawPmdAct(PMD_IDLE, x, feet, millis(), true, false, tall >= 120 ? gameR(3) : gameR(2));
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

static void pgRenderOver(uint16_t ink) {
  if (millis() - pgOverAt >= PG_OVER_MS) { parkGameOpen = false; pgOverAt = 0; return; }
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

static const uint16_t PG_LANE_COLOR[RHY_LANES] = { C565(226, 92, 84), C565(92, 178, 96), C565(84, 132, 226) };

static void pgRenderRhythm(uint32_t now, uint16_t ink) {
  const uint32_t t = now - pgStartAt;
  if (rhythmStep(pgRhy, t)) uiHaptic(HAPTIC_DENY);
  if (pgRhy.done) { pgOver(); pgRenderOver(ink); return; }
  const PgLanes L = pgLanes();
  const bool night = sceneNight();
  // the lanes, a strip each, with the hit line's rings
  for (uint8_t l = 0; l < RHY_LANES; l++) {
    const int x = l * L.laneW + 10, w = L.laneW - 20;
    gfx->fillRoundRect(x, L.top, w, L.hitY + 70 - L.top, 18, night ? C565(30, 36, 60) : C565(248, 244, 236));
    gfx->drawRoundRect(x, L.top, w, L.hitY + 70 - L.top, 18, UI_INK);
    const int cx = x + w / 2;
    const bool lit = pgRhy.lastJudge != RHY_J_MISS && pgRhy.lastLane == l && t - pgRhy.lastJudgeMs < 150;
    if (lit) gfx->fillCircle(cx, L.hitY, 46, PG_LANE_COLOR[l]);
    gfx->drawCircle(cx, L.hitY, 44, PG_LANE_COLOR[l]);
    gfx->drawCircle(cx, L.hitY, 45, PG_LANE_COLOR[l]);
    gfx->drawCircle(cx, L.hitY, 46, PG_LANE_COLOR[l]);
  }
  // the notes falling toward it
  for (uint8_t i = 0; i < pgRhy.count; i++) {
    const RhyNote &n = pgRhy.notes[i];
    if (n.state != RHY_PENDING) continue;
    if (n.dueMs > t + RHY_FALL_MS) break;   // in time order: the rest are higher still
    const int y = L.hitY - (int)((int32_t)(n.dueMs - t) * (L.hitY - L.top - 30) / RHY_FALL_MS);
    const int cx = n.lane * L.laneW + L.laneW / 2;
    gfx->fillCircle(cx, y, 34, PG_LANE_COLOR[n.lane]);
    gfx->drawCircle(cx, y, 34, UI_INK);
    gfx->fillCircle(cx, y, 12, UI_WHITE);
  }
  // the last judgement over its lane, and the combo
  if (pgRhy.lastJudge != RHY_NONE && t - pgRhy.lastJudgeMs < PG_JUDGE_MS) {
    const FStrId j = pgRhy.lastJudge == RHY_J_PERFECT ? FS_PG_PERFECT : pgRhy.lastJudge == RHY_J_GOOD ? FS_PG_GOOD : FS_PG_MISS;
    const char *s = FT(j);
    int sz = 3;
    while (sz > 2 && uiTextW(sz, s) > L.laneW - 8) sz--;
    gfx->setTextSize(sz);
    gfx->setTextColor(pgRhy.lastJudge == RHY_J_MISS ? UI_INK_SOFT : pgRhy.lastJudge == RHY_J_PERFECT ? UI_BAR_WARN : ink);
    gfx->setCursor(pgCentreX(pgRhy.lastLane * L.laneW + L.laneW / 2, sz, s), L.hitY - 100);
    gfx->print(s);
  }
  if (pgRhy.combo >= 2) {
    char b[24];
    snprintf(b, sizeof(b), FT(FS_PG_COMBO_FMT), pgRhy.combo);
    pgText(b, L.top - 32, rhythmMultiplier(pgRhy.combo) > 1 ? UI_BAR_WARN : ink, 2);
  } else if (t < RHY_LEADIN_MS + 500) {
    pgText(FT(FS_PG_RHY_HINT), L.top - 32, ink, 2);
  }
  // the pet, dancing under the lanes
  const int bounce = (int)(8 * fabsf(sinf(t / 240.0f)));
  pgDrawPet(466 / 2, gPanelH - gInsetBot - 16 - bounce, 110);
  drawGameHud(pgRhy.score, townGameBest(TOWN_GAME_RHYTHM), -1,
              t < pgRhy.endMs ? pgRhy.endMs - t : 0, pgRhy.endMs ? pgRhy.endMs : 1);
  drawTrainPay(pgTier);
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
