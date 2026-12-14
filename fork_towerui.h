// ANDROID FORK: the Battle Tower's screen and the gym rematches on screen
// (android/COMMUNITY_PLAN.md, Phase B, step 2). The rules are fork_tower.h's;
// this file shows them and starts the fights. Included at the end of the
// sketch, after fork_heldui.h.
//
// Ported from vunguyen2712/TamaPoke's ui_tower.ino (MIT): the screen's content,
// the gym pill's third mode and the picker's header. The layout is the phone's.
//
//   THE TOWER is reached from the gym chooser: THE TOWER sits beside LAN BATTLE
//   (rpickTowerRect()), always, greyed and saying why until a champion falls.
//   Its screen shows the floor, the streak, the next prize and the three foes
//   waiting; START opens the ordinary team picker capped at three, and the
//   fight comes back to this screen.
//
//   REMATCHES are the gym list's third mode: its pill cycles EASY, HARD and,
//   once this region's champion fell on easy, REMATCH. The rows, their
//   levels and their stars then answer for the rematches. The three answers
//   (gymRowOpen/Done/Top) are what the list draws AND what its tap asks.
//
// Nothing here shows on the board: rpickTowerShown() and rematchUnlocked()
// are false with forkFeatures() off, so the chooser, the pill and the rows
// draw exactly what upstream draws.

// ---- what the last fight left to say on the tower screen
enum : uint8_t { TWM_NONE = 0, TWM_CLEARED, TWM_REWARD, TWM_ENDED };
static uint8_t twMsg = TWM_NONE;
static TowerReward twReward = { { 0 }, { 0 }, { 0 }, 0 };
static uint16_t twEndedAt = 0;
static TowerReward rmReward = { { 0 }, { 0 }, { 0 }, 0 };

// The next floor's team, cached: generating it scans the dex, and the screen
// redraws every frame. Keyed on everything it depends on, the packs on the
// card included, so the fight is always exactly the team that was shown.
static TowerTeam twNext;
static uint16_t twNextFloor = 0, twNextArt = 0;
static uint32_t twNextSeed = 0;
static const TowerTeam &twTeam() {
  if (twNextFloor != towerFloor() || twNextSeed != towerSeed() || twNextArt != gRegionArt) {
    twNextFloor = towerFloor();
    twNextSeed = towerSeed();
    twNextArt = gRegionArt;
    if (!towerTeamFor(twNextFloor, twNextSeed, twNext)) twNext.count = 0;
  }
  return twNext;
}

// "1 ORAN BERRY, 2 ULTRA BALL"
static void twRewardText(const TowerReward &r, char *out, size_t n) {
  out[0] = 0;
  for (uint8_t i = 0; i < r.n; i++) {
    const size_t at = strlen(out);
    snprintf(out + at, n - at, "%s%u %s", i ? ", " : "", (unsigned)r.qty[i], towerRewardName(r, i));
  }
}

// ---------- the gym chooser's button ----------
bool rpickTowerShown() { return forkFeatures() && rpickTall(RPICK_FOR_GYMS); }

// The right half of LAN BATTLE's row (rpickLanRect() gives the left).
void rpickTowerRect(int *x, int *y, int *w, int *h) {
  int lx, ly, lw, lh;
  rpickLanRect(&lx, &ly, &lw, &lh);
  *x = lx + lw + 16; *y = ly; *w = TL_W - lw - 16; *h = lh;
}

void drawRpickTower() {
  int x, y, w, h;
  rpickLanRect(&x, &y, &w, &h);
  uiBoxDraw(x, y, w, h, 11, UI_BG_DAY);
  uiDrawTextCenter(x + w / 2, y, h, w - 12, UIT_SMALL, UIT_TINY, lanButtonText(), UI_INK);
  rpickTowerRect(&x, &y, &w, &h);
  const bool open = towerUnlocked(pet);
  uiBoxDraw(x, y, w, h, 11, open ? UI_BG_DAY : UI_TRACK);
  // a run in progress says which floor is waiting
  char l[24];
  if (open && towerRunActive()) snprintf(l, sizeof(l), FT(FS_TW_FLOOR_FMT), (unsigned)towerFloor());
  else snprintf(l, sizeof(l), "%s", FT(FS_TW_BUTTON));
  uiDrawTextCenter(x + w / 2, y, h, w - 12, UIT_SMALL, UIT_TINY, l, open ? UI_INK : UI_INK_SOFT);
}

// ---------- the tower screen's layout ----------
// One answer for the draw, the tap and the tests.
struct TowerLayout { int titleY, floorY, streakY, nextY, foeY, foeH, classY, rulesY, msgY, btnX, btnY, btnW, btnH; };
static TowerLayout towerLayout() {
  TowerLayout L;
  int navY, dotY;
  uiBottomNav(&navY, &dotY);
  L.titleY = gInsetTop + 22;
  L.floorY = L.titleY + 64;
  L.streakY = L.floorY + 54;
  L.nextY = L.streakY + 30;
  L.foeY = L.nextY + 44;
  L.foeH = 196;
  L.classY = L.foeY + L.foeH + 14;
  L.rulesY = L.classY + 28;
  L.btnW = 300;
  L.btnH = UI_TAP_FINGER;
  L.btnX = 233 - L.btnW / 2;
  L.btnY = dotY - 24 - L.btnH;
  L.msgY = (L.rulesY + 28 + L.btnY) / 2 - 16;
  return L;
}
void uiTowerStartRect(int *x, int *y, int *w, int *h) {
  const TowerLayout L = towerLayout();
  *x = L.btnX; *y = L.btnY; *w = L.btnW; *h = L.btnH;
}
// For the tests: the team the screen shows, which must be the team fought.
uint8_t uiTowerShownTeam(TrainerMon *out) {
  const TowerTeam &t = twTeam();
  for (uint8_t i = 0; i < t.count; i++) out[i] = t.mon[i];
  return t.count;
}
uint8_t uiTowerMsg() { return twMsg; }

void renderTower() {
  uiPanelBg();
  const TowerLayout L = towerLayout();
  uiDrawTextCenter(CX, L.titleY, 30, 400, UIT_MID, UIT_SMALL, FT(FS_TW_TITLE), UI_INK);
  if (!towerUnlocked(pet)) {
    // locked says WHY: a greyed button with no reason reads as a broken one
    const int y = (L.titleY + L.btnY) / 2 - 40;
    uiDrawTextCenter(CX, y, 26, 420, UIT_SMALL, UIT_TINY, FT(FS_TW_LOCKED_1), UI_INK);
    uiDrawTextCenter(CX, y + 32, 26, 420, UIT_SMALL, UIT_TINY, FT(FS_TW_LOCKED_2), UI_INK);
    uiDrawTextCenter(CX, y + 80, 22, 420, UIT_SMALL, UIT_TINY, FT(FS_TW_RULES), UI_INK_SOFT);
    uiChrome();
    gfx->flush();
    return;
  }
  char l[64];
  snprintf(l, sizeof(l), FT(FS_TW_FLOOR_FMT), (unsigned)towerFloor());
  uiDrawTextCenter(CX, L.floorY, 44, 420, UIT_HUGE, UIT_MID, l, UI_INK);
  snprintf(l, sizeof(l), FT(FS_TW_STREAK_FMT), (unsigned)towerStreak(), (unsigned)towerBest());
  uiDrawTextCenter(CX, L.streakY, 24, 420, UIT_SMALL, UIT_TINY, l, UI_INK);
  const uint16_t nextRw = (uint16_t)((towerStreak() / TOWER_REWARD_EVERY + 1) * TOWER_REWARD_EVERY);
  snprintf(l, sizeof(l), FT(FS_TW_NEXT_FMT), (unsigned)nextRw);
  uiDrawTextCenter(CX, L.nextY, 22, 420, UIT_SMALL, UIT_TINY, l, UI_INK_SOFT);

  // who is waiting on this floor
  const TowerTeam &tm = twTeam();
  const int gap = 12, cw = (TL_W - 2 * gap) / 3;
  for (uint8_t i = 0; i < tm.count; i++) {
    const int x = TL_X + i * (cw + gap);
    const int16_t d = (int16_t)tm.mon[i].dex;
    uiBoxDraw(x, L.foeY, cw, L.foeH, 12, UI_WHITE);
    const uint8_t *th = thumbs.get(d);
    if (th) drawThumbCentred(th, x + cw / 2, L.foeY + 72, 3);
    uiDrawTextCenter(x + cw / 2, L.foeY + 140, 20, cw - 10, UIT_SMALL, UIT_MICRO, DEX_TBL[d].name, UI_INK);
    snprintf(l, sizeof(l), "Lv.%u", (unsigned)tm.mon[i].level);
    uiDrawTextCenter(x + cw / 2, L.foeY + 166, 16, cw - 10, UIT_TINY, UIT_MICRO, l, UI_INK_SOFT);
  }
  snprintf(l, sizeof(l), "%s  IV %u%s%s", towerFoeName(towerFloor()), (unsigned)tm.iv,
           tm.smart ? "  " : "", tm.smart ? FT(FS_TW_SMART) : "");
  uiDrawTextCenter(CX, L.classY, 22, 420, UIT_SMALL, UIT_TINY, l, tm.smart ? UI_BAR_BAD : UI_INK);
  uiDrawTextCenter(CX, L.rulesY, 22, 420, UIT_SMALL, UIT_TINY, FT(FS_TW_RULES), UI_INK_SOFT);

  // what the last floor did
  if (twMsg == TWM_REWARD) {
    twRewardText(twReward, l, sizeof(l));
    uiDrawTextCenter(CX, L.msgY, 26, 420, UIT_SMALL, UIT_MICRO, l, UI_BAR_OK);
  } else if (twMsg == TWM_CLEARED) {
    snprintf(l, sizeof(l), FT(FS_TW_CLEARED_FMT), (unsigned)towerStreak());
    uiDrawTextCenter(CX, L.msgY, 26, 420, UIT_SMALL, UIT_TINY, l, UI_BAR_OK);
  } else if (twMsg == TWM_ENDED) {
    snprintf(l, sizeof(l), FT(FS_TW_ENDED_FMT), (unsigned)twEndedAt);
    uiDrawTextCenter(CX, L.msgY, 26, 420, UIT_SMALL, UIT_TINY, l, UI_BAR_BAD);
  }

  const bool can = tm.count > 0;
  uiChunkyBox(L.btnX, L.btnY, L.btnW, L.btnH - UI_CHUNK_SHADOW, 16, can ? UI_BAR_OK : UI_TRACK, false);
  uiDrawTextCenter(CX, L.btnY, L.btnH - UI_CHUNK_SHADOW, L.btnW - 20, UIT_MID, UIT_SMALL,
                   FT(towerRunActive() ? FS_TW_CONT : FS_TW_START), can ? UI_WHITE : UI_INK_SOFT);
  uiChrome();
  gfx->flush();
}

void towerTap(int16_t x, int16_t y) {
  if (!towerUnlocked(pet)) return;
  int bx, by, bw, bh;
  uiTowerStartRect(&bx, &by, &bw, &bh);
  if (x < bx || x > bx + bw || y < by || y > by + bh) return;
  if (!twTeam().count || pet.isEgg()) { sfxPlay(SFX_DENY); return; }
  sfxPlay(SFX_TAP);
  pickTrainer = PICK_TOWER;
  pickRematch = false;
  pickHard = false;
  pickRegion = gymRegion;
  pickPage = 0;
  pickDefault(squadCap(PICK_TOWER, false));
  pickOpen = true;   // the tower screen stays up underneath, for the fight to come back to
}

// The picker's FIGHT for the Tower. Everyone at TOWER_LEVEL: the squad is built
// from copies (buildSquad's fixLvl), the foes at TOWER_LEVEL by construction, so
// nothing stored is touched.
void towerPickFight() {
  if (pet.isEgg() || pet.ceremony != CER_NONE || !towerUnlocked(pet)) return;
  const TowerTeam &tm = twTeam();
  if (!tm.count) return;
  buildSquad(0, TOWER_TEAM, squadMask, true, TOWER_LEVEL);
  if (!btlSquadN) return;
  btlKind = BK_TOWER;
  btlTrainer = -1;           // no badge, no win screen, no training, no drop
  btlRegion = gymRegion % GYM_REGIONS;
  btlHard = tm.smart;        // the AI tier, and the trainers' held items
  twMsg = TWM_NONE;
  btlOpenTeamFight(tm.mon, tm.count, tm.iv, towerFoeName(towerFloor()));
  btlBeginTeamFight();
}

// A Tower floor's end, from btlResolve() (and RUN, as a loss). It narrates;
// the screen under the fight shows the result once the fight closes.
void towerBattleEnded(bool won) {
  if (won) {
    towerWin(&twReward);
    twMsg = twReward.n ? TWM_REWARD : TWM_CLEARED;
    btlSay(FT(FS_TW_CLEARED_FMT), (unsigned)towerStreak());
    for (uint8_t i = 0; i < twReward.n; i++)
      btlSay(FT(FS_TW_GOT_FMT), (unsigned)twReward.qty[i], towerRewardName(twReward, i));
  } else {
    twEndedAt = towerStreak();
    towerLoss();
    twMsg = TWM_ENDED;
    btlSay(FT(FS_TW_ENDED_FMT), (unsigned)twEndedAt);
  }
}

// ---------- gym rematches: the gym list's third mode ----------
bool gymRematchOn() {
  return gymRematch && !gymHard && rematchUnlocked(pet, gymRegion % GYM_REGIONS);
}

// EASY -> HARD -> REMATCH -> EASY, REMATCH skipped until this region's
// champion has fallen on easy. Locked never shows as a mode you can enter, so
// on the board this is the EASY/HARD toggle it always was.
void gymCycleDifficulty() {
  if (gymRematchOn()) { gymRematch = false; gymHard = false; }
  else if (gymHard) { gymHard = false; gymRematch = rematchUnlocked(pet, gymRegion % GYM_REGIONS); }
  else { gymHard = true; gymRematch = false; }
}

// The ONE answer the gym list's draw and its tap both ask.
bool gymRowOpen(uint8_t idx) {
  if (gymRematchOn()) return rematchOpen(pet, gymRegion % GYM_REGIONS, idx);
  return gymUnlocked(idx, gymHard);
}
bool gymRowDone(uint8_t idx) {
  if (gymRematchOn()) return rematchWon(gymRegion % GYM_REGIONS, idx);
  return pet.hasBadge(gymRegion, idx, gymHard);
}

// Rematch teams scan the dex to fill, so the list caches them per ladder; the
// cache is dropped when the packs on the card change.
static uint8_t rmTopC[GYM_REGIONS][TRAINER_COUNT], rmCntC[GYM_REGIONS][TRAINER_COUNT];
static bool rmCacheOk[GYM_REGIONS] = { false };
static uint16_t rmCacheArt = 0;
static uint8_t rmCachedTop(uint8_t rg, uint8_t idx, uint8_t *count) {
  rg %= GYM_REGIONS;
  if (idx >= TRAINER_COUNT) { if (count) *count = 0; return 0; }
  if (rmCacheArt != gRegionArt) {
    for (uint8_t r = 0; r < GYM_REGIONS; r++) rmCacheOk[r] = false;
    rmCacheArt = gRegionArt;
  }
  if (!rmCacheOk[rg]) {
    for (uint8_t i = 0; i < TRAINER_COUNT; i++) rmTopC[rg][i] = rematchTop(rg, i, &rmCntC[rg][i]);
    rmCacheOk[rg] = true;
  }
  if (count) *count = rmCntC[rg][idx];
  return rmTopC[rg][idx];
}
uint8_t gymRowTop(uint8_t idx, uint8_t *count) {
  const uint8_t rg = gymRegion % GYM_REGIONS;
  if (idx >= TRAINER_COUNT) { if (count) *count = 0; return 0; }
  if (gymRematchOn()) return rmCachedTop(rg, idx, count);
  const Trainer &t = TRAINER_SETS[rg].list[idx];
  uint8_t top = 0;
  for (int k = 0; k < t.count; k++) if (t.team[k].level > top) top = t.team[k].level;
  if (count) *count = t.count;
  return top;
}

// The picker's title for the Tower and for a rematch. Returns the level shown
// on each cell (the cap; the Tower's cells show TOWER_LEVEL either way).
uint8_t pickFoeHeader(char *out, size_t n) {
  if (pickTrainer == PICK_TOWER) {
    char f[24];
    snprintf(f, sizeof(f), FT(FS_TW_FLOOR_FMT), (unsigned)towerFloor());
    snprintf(out, n, "%s  Lv.%u x%u", f, TOWER_LEVEL, TOWER_TEAM);
    return TOWER_LEVEL;
  }
  const uint8_t rg = pickRegion % GYM_REGIONS;
  uint8_t cnt = 0;
  const uint8_t top = rmCachedTop(rg, pickTrainer, &cnt);   // not a dex scan per frame
  snprintf(out, n, "%s  Lv.%u x%u", TRAINER_SETS[rg].list[pickTrainer % TRAINER_COUNT].name, top, cnt);
  return top;
}

// The picker's FIGHT for a rematch. The ladder's rule -- your level capped to
// the (rematch) leader's best -- on a team the battle owns, and BK_REMATCH so
// the ending can never touch a badge.
void rematchStartBattle(uint8_t idx) {
  if (idx >= TRAINER_COUNT || pet.isEgg() || pet.ceremony != CER_NONE) return;
  const uint8_t rg = gymRegion % GYM_REGIONS;
  if (!rematchOpen(pet, rg, idx)) return;
  TrainerMon tm[TRAINER_TEAM_MAX];
  const uint8_t n = rematchTeam(rg, idx, tm);
  if (!n) return;
  uint8_t top = 0;
  for (uint8_t k = 0; k < n; k++) if (tm[k].level > top) top = tm[k].level;
  buildSquad(top, TRAINER_TEAM_MAX, squadMask);
  if (!btlSquadN) return;
  btlRegion = rg;
  btlKind = BK_REMATCH;
  btlTrainer = (int8_t)idx;
  btlHard = false;
  rmReward.n = 0;
  btlOpenTeamFight(tm, n, REMATCH_IV, TRAINER_SETS[rg].list[idx].name);
  btlBeginTeamFight();
}

// A rematch won, from btlResolve(): the mask and the items, never a badge.
void rematchBattleWon() {
  rmReward.n = 0;
  if (btlTrainer >= 0) rematchWin(btlRegion % GYM_REGIONS, (uint8_t)btlTrainer, &rmReward);
}

// The middle of the win screen for a rematch: REMATCH where the badge goes,
// what it paid, and how many of the ladder's rematches are won. False (and
// nothing drawn) for any other fight.
bool rematchWinBody(int badgeY, int newY, int countY, int textS) {
  if (btlKind != BK_REMATCH) return false;
  const int s = 4;
  winText(FT(FS_RM_PILL), badgeY - s * 4, s, UI_BAR_WARN);
  char l[64];
  if (rmReward.n) {
    twRewardText(rmReward, l, sizeof(l));
    winText(l, newY, textS, UI_BAR_OK);
  }
  snprintf(l, sizeof(l), FT(FS_RM_COUNT_FMT), (unsigned)rematchWins(btlRegion % GYM_REGIONS), (unsigned)TRAINER_COUNT);
  winText(l, countY, textS, UI_INK);
  return true;
}
