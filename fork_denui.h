// ANDROID FORK: the Deep Den's SCREENS (android/ROGUELIKE_PLAN.md section 3,
// build-order phase 8). Included by TamaPoke.ino in the middle of the
// adventure's own code, so it is part of the sketch: it draws with the
// adventure's helpers (advText, advPill, the den's cave) and sees its statics.
// A separate file only so upstream's sketch and the fork's screens merge
// apart. Phone-only: nothing here draws unless advDen() (forkFeatures() on a
// full-height Explore screen), so the board and the square fork layout never
// see it, and the board's shots stay byte-identical.
//
// The run's rules are all in fork_denrun.h; this file only shows them and
// turns taps into its calls. Three rules keep the two from disagreeing:
//
//  - EVERY TAPPABLE THING IS REGISTERED WHILE IT IS DRAWN (dnHit()), and a tap
//    is resolved against what the last frame drew. There is no second copy of
//    any layout for the tap handler (or a test) to drift from: a test aims
//    with uiDenHit(), which reads the same table.
//  - A BUTTON IS LIT ONLY IF THE RUN WOULD TAKE IT: denCanMove(), denCanGuard(),
//    denCanSwap(), denWareUsable(), denOptionOpen() are the rules the actions
//    themselves check.
//  - A TURN IS PLAYED BACK FROM A COPY of the fight as it was before the turn
//    (dnPlay), event by event, while the run has already moved on. A killed
//    app loses nothing but the animation.

#define DN_BAR_H      56     // the run bar
#define DN_PLAY_MS    900    // one event of a turn, played back
#define DN_END_MS     1100   // FIGHT WON / THE TEAM FELL, before the next screen
#define DN_NOTE_MS    2600   // a line about what just happened
#define DN_HITS_MAX   48

// --- the tap table ---------------------------------------------------------------

#include "fork_denhit.h"
struct DnHit { int16_t x, y, w, h; uint8_t id, arg; bool on; };
static DnHit dnHits[DN_HITS_MAX];
static uint8_t dnHitN = 0;
static void dnHit(int x, int y, int w, int h, uint8_t id, uint8_t arg = 0, bool on = true) {
  if (dnHitN >= DN_HITS_MAX) return;
  dnHits[dnHitN++] = { (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, id, arg, on };
}
// The topmost thing drawn under (x, y), or null.
static const DnHit *dnHitAt(int16_t x, int16_t y) {
  for (int i = dnHitN - 1; i >= 0; i--) {
    const DnHit &h = dnHits[i];
    if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) return &h;
  }
  return nullptr;
}

// --- the screen's own state (none of it is the run's) ------------------------------

bool denLobbyRaid = false;         // the lobby shows the raid (START / HOST / JOIN)
static uint8_t dnHeat = 0;         // the Heat the lobby will start at
static uint64_t dnSureUntil = 0;   // a paid START, or GIVE UP: the second tap within this
static uint8_t dnSureFor = 0;      // ...for which (DNH_START, DNH_DAILY, DNH_GIVEUP)
static int8_t dnPartnerSel = -1;
static int8_t dnCardSel = -1;
static int8_t dnKeepSel = -1;
static bool dnStatsOpen = false;
static uint8_t dnCharmSel = 0;   // the charm the STATS sheet explains
static bool dnSwapOpen = false;
static bool dnStealOn = false;
static char dnNote[64] = "";       // a line about what just happened
static uint64_t dnNoteUntil = 0;
static char dnKeepMsg[40] = "";    // OVER: why the creature could not be banked

// What the last fight began with, for the spoils' "what changed" line.
static uint16_t dnFightNoSeen = 0;
static uint8_t dnLvlBefore[DEN_TEAM] = { 0, 0, 0, 0 };
static uint16_t dnDustBefore = 0;

// A PICKER over the page: who learns a move, which slot it takes, which
// evolution, which charm a bath washes away. Each step lists rows; picking
// one moves to the next step or does the thing.
enum : uint8_t {
  DNP_NONE,
  DNP_CARD_MOVE_WHO, DNP_CARD_MOVE_SLOT, DNP_CARD_RECRUIT_WHO,
  DNP_WARE_WHO, DNP_WARE_SLOT,
  DNP_EVO_WHO, DNP_EVO_OPT, DNP_TUTOR_WHO, DNP_TUTOR_OPT, DNP_TUTOR_SLOT,
  DNP_BATHE,
};
static uint8_t dnPk = DNP_NONE;
static uint8_t dnPkA = 0, dnPkB = 0, dnPkC = 0;   // what the earlier steps chose
static bool dnPkSteal = false;                     // DNP_WARE_*: a theft, not a purchase

static void dnSay(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(dnNote, sizeof(dnNote), fmt, ap);
  va_end(ap);
  dnNoteUntil = deadlineIn(DN_NOTE_MS);
}

static const char *dnName(int16_t dex) { return dex > 0 && dex <= DEX_COUNT ? DEX_TBL[dex].name : "?"; }
static const char *dnMonName(const Combatant &c) { return c.name[0] ? c.name : dnName(c.dex); }

// --- drawing ---------------------------------------------------------------------

static void dnTxt(int x, int y, int ts, const char *t, uint16_t c) { gfx->setTextColor(c); advText(x, y, ts, t); }
static void dnTxtC(int cx, int y, int ts, const char *t, int maxW, uint16_t c) { gfx->setTextColor(c); advTextC(cx, y, ts, t, maxW); }
// Right-aligned at x.
static void dnTxtR(int x, int y, int ts, const char *t, uint16_t c) { gfx->setTextColor(c); advText(x - uiTextW(ts, t), y, ts, t); }
// Fits `t` into w at the largest size from ts down: returns the size used.
static int dnFit(int ts, const char *t, int w) { while (ts > 1 && uiTextW(ts, t) > w) ts--; return ts; }

// Words wrapped into width w from (x, y), up to maxLines (the last ends in
// "..." if the text runs on). Returns the lines drawn.
static int dnWrap(int x, int y, int w, int ts, const char *t, uint16_t c, int maxLines, int lineH, bool centre = false) {
  gfx->setTextColor(c);
  char line[96];
  int n = 0;
  const char *p = t;
  while (*p && n < maxLines) {
    while (*p == ' ') p++;
    size_t len = 0, fit = 0;
    const char *q = p;
    while (*q) {   // grow word by word while it fits
      const char *e = q;
      while (*e && *e != ' ') e++;
      const size_t want = (size_t)(e - p);
      if (want >= sizeof(line) - 4) break;
      memcpy(line, p, want);
      line[want] = 0;
      if (uiTextW(ts, line) > w && fit) break;
      fit = want;
      q = e;
      while (*q == ' ') q++;
      if (uiTextW(ts, line) > w) break;   // one word wider than the line: it goes alone
    }
    len = fit ? fit : strlen(p);
    if (len >= sizeof(line) - 4) len = sizeof(line) - 4;
    memcpy(line, p, len);
    line[len] = 0;
    p += len;
    while (*p == ' ') p++;
    if (n == maxLines - 1 && *p) {   // the last line, and more to come
      size_t l = strlen(line);
      while (l > 1 && uiTextW(ts, line) + uiTextW(ts, "...") > w) line[--l] = 0;
      strcat(line, "...");
    }
    if (centre) advText(x + (w - uiTextW(ts, line)) / 2, y + n * lineH, ts, line);
    else advText(x, y + n * lineH, ts, line);
    n++;
  }
  return n;
}

// A second type worth showing: there is one, and it is not the first again.
static bool dnType2(uint8_t t1, uint8_t t2) { return t2 != T_NONE && t2 != t1; }

// A chunky button with a centred label (and an optional second line).
static void dnButton(int x, int y, int w, int h, uint16_t fill, const char *t, const char *sub, bool on,
                     uint8_t id, uint8_t arg = 0) {
  const uint16_t f = on ? fill : UI_TRACK;
  if (on) uiChunkyBox(x, y, w, h - UI_CHUNK_SHADOW, 16, f, false);
  else uiBoxDrawL(x, y, w, h - UI_CHUNK_SHADOW, 16, f, UI_INK_SOFT);
  const bool dark = f == UI_INK || f == UI_PHONE_NAVY || f == UI_BAR_BAD || f == UI_BAR_OK || f == UI_DEX_RED;
  const uint16_t fg = !on ? UI_INK_SOFT : dark ? UI_WHITE : UI_INK;
  const int bh = h - UI_CHUNK_SHADOW;
  if (sub && *sub) {
    dnTxtC(x + w / 2, y + bh / 2 - 22, dnFit(3, t, w - 20), t, w - 20, fg);
    dnTxtC(x + w / 2, y + bh / 2 + 6, 2, sub, w - 20, fg);
  } else {
    const int ts = dnFit(3, t, w - 20);
    dnTxtC(x + w / 2, y + (bh - 8 * ts) / 2, ts, t, w - 20, fg);
  }
  dnHit(x, y, w, h, id, arg, on);
}

// A white card: the den's surface for anything that is read.
static void dnCard(int x, int y, int w, int h, uint16_t fill = UI_WHITE, bool sel = false) {
  if (sel) gfx->fillRoundRect(x - 5, y - 5, w + 10, h + 10 + UI_CHUNK_SHADOW, 20, ADV_DEN_TEAL);
  uiChunkyBox(x, y, w, h - UI_CHUNK_SHADOW, 16, fill, false);
}

// A small pill whose width follows its label: returns its width.
static int dnTag(int x, int y, const char *t, uint16_t fill, uint16_t fg, int ts = 2) {
  const int h = 8 * ts + 8, w = uiTextW(ts, t) + 16;
  advPill(x, y, w, h, fill, fg, t, ts);
  return w;
}

// The dust mark: a four-pointed star.
static void dnDustIcon(int cx, int cy, int r) {
  const uint16_t c = C565(181, 156, 255);
  gfx->fillTriangle(cx, cy - r, cx - r / 3, cy, cx + r / 3, cy, c);
  gfx->fillTriangle(cx, cy + r, cx - r / 3, cy, cx + r / 3, cy, c);
  gfx->fillTriangle(cx - r, cy, cx, cy - r / 3, cx, cy + r / 3, c);
  gfx->fillTriangle(cx + r, cy, cx, cy - r / 3, cx, cy + r / 3, c);
}

static void dnHpBar(int x, int y, int w, int h, uint16_t hp, uint16_t maxHp) {
  const float p = maxHp ? (float)hp / maxHp : 0;
  // uiChunkyBar() takes a PERCENT (0-100), not a fraction
  uiChunkyBar(x, y, w, h, p * 100.0f, p > 0.5f ? UI_BAR_OK : p > 0.2f ? UI_BAR_WARN : UI_BAR_BAD);
}

// A creature's portrait: its thumbnail, or its silhouette.
static void dnThumb(int16_t dex, int cx, int cy, int box, bool sil = false) {
  const uint8_t *th = thumbs.get(dex);
  if (th) drawThumbFit(th, cx, cy, box, sil ? (int32_t)UI_INK : -1);
}

// An effect's line, in the current language.
static void dnFxText(uint8_t fx, uint8_t param, char *b, size_t n) {
  b[0] = 0;
  if (fx < FX_TYPE || fx > FX_CAMP) return;   // FX_LUM on: held items only
  const char *f = FT((FStrId)(FS_DN_FX_TYPE + (fx - FX_TYPE)));
  if (fx == FX_TYPE) snprintf(b, n, f, param < TYPE_COUNT ? typeName(param) : "?", (unsigned)DEN_TYPE_BOOST);
  else snprintf(b, n, f, (unsigned)param);
}
static_assert(FS_DN_FX_CAMP - FS_DN_FX_TYPE == FX_CAMP - FX_TYPE, "FS_DN_FX_* must follow FX_* order");

// The team as four chips: portrait, level, HP; an empty slot says so.
static void dnTeamStrip(int y, int h) {
  const AdvLayout L = advLayout();
  const int gap = 8, w = (L.w - 3 * gap) / DEN_TEAM;
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    const DenMember &t = gDen.team[i];
    const int x = L.x + i * (w + gap);
    if (!t.present()) {
      gfx->fillRoundRect(x, y, w, h - UI_CHUNK_SHADOW, 12, ADV_DEN_WALL1);
      gfx->drawRoundRect(x, y, w, h - UI_CHUNK_SHADOW, 12, ADV_DEN_SOFT);
      dnTxtC(x + w / 2, y + (h - UI_CHUNK_SHADOW - 16) / 2, 2, FT(FS_DN_EMPTY), w - 10, ADV_DEN_SOFT);
      continue;
    }
    const bool down = !t.c.hp;
    uiChunkyBox(x, y, w, h - UI_CHUNK_SHADOW, 12, down ? UI_TRACK : UI_WHITE, false);
    const int box = h - 30;
    dnThumb(t.m.dex, x + 6 + box / 2, y + 4 + box / 2, box, down);
    char b[8];
    snprintf(b, sizeof(b), "%u", (unsigned)t.c.level);
    dnTxtR(x + w - 8, y + 8, 2, b, UI_INK);
    dnHpBar(x + 6, y + h - UI_CHUNK_SHADOW - 18, w - 12, 12, t.c.hp, t.c.maxHp);
  }
}

// --- the run bar: hearts, where, dust ------------------------------------------------

static int dnRunBar() {
  const AdvLayout L = advLayout();
  const DenRun &r = gDen;
  const int y = L.top, h = DN_BAR_H;
  uiChunkyBox(L.x, y, L.w, h - UI_CHUNK_SHADOW, 14, UI_WHITE, false);
  const uint8_t hm = denHeartsMax(r);
  // A radius-7 heart (the raid header's) is 26 wide, so on a 31 px pitch they
  // stand apart; radius 9 is 32 wide and ran each into the next.
  for (uint8_t i = 0; i < hm; i++) advHeart(L.x + 24 + i * 31, y + 23, 7, i < r.hearts ? UI_BAR_BAD : UI_TRACK);
  char b[40];
  if (r.floor == DEN_AT_ENTRANCE) snprintf(b, sizeof(b), FT(FS_DN_ENTRY_FMT), (unsigned)(r.layer + 1));
  else if (r.floor >= DEN_FLOORS) snprintf(b, sizeof(b), FT(FS_DN_BOSSROW_FMT), (unsigned)(r.layer + 1));
  else snprintf(b, sizeof(b), FT(FS_DN_FLOOR_FMT), (unsigned)(r.layer + 1), (unsigned)(r.floor + 1));
  const int left = L.x + 24 + (hm ? hm - 1 : 0) * 31 + 17, right = L.x + L.w - 86;
  dnTxtC((left + right) / 2, y + 17, dnFit(2, b, right - left - 8), b, right - left - 8, UI_INK);
  snprintf(b, sizeof(b), "%u", (unsigned)r.dust);
  dnDustIcon(L.x + L.w - 70, y + 25, 11);
  dnTxt(L.x + L.w - 54, y + 17, 2, b, UI_INK);
  return y + h;
}

// --- the lobby ---------------------------------------------------------------------

// The mode switch at the top of the idle page: the Deep Den or the raid.
static void dnModeSwitch() {
  const AdvLayout L = advLayout();
  const int y = L.top, h = 52, half = L.w / 2;
  gfx->fillRoundRect(L.x, y, L.w, h, h / 2, ADV_DEN_ROOF);
  gfx->fillRoundRect(L.x + (denLobbyRaid ? half : 0), y, half, h, h / 2, UI_WHITE);
  for (uint8_t i = 0; i < 2; i++) {
    const char *t = FT(i ? FS_DN_MODE_RAID : FS_DN_MODE_DEN);
    const bool on = (i == 1) == denLobbyRaid;
    dnTxtC(L.x + i * half + half / 2, y + (h - 16) / 2, 2, t, half - 16, on ? UI_INK : ADV_DEN_SOFT);
    dnHit(L.x + i * half, y, half, h, DNH_MODE, i);
  }
}
// The rank's unlock, as the lobby names it.
static void dnUnlockText(uint8_t rank, char *b, size_t n) {
  const DenRankRow &u = DEN_RANK_TBL[rank];
  switch (u.kind) {
    case DU_STORY:    snprintf(b, n, "%s", FT(FS_DN_UL_STORY)); break;
    case DU_PARTNERS: snprintf(b, n, "%s", FT(FS_DN_UL_PARTNERS)); break;
    case DU_CHARM:    snprintf(b, n, "%s", u.arg < DEN_CHARM_COUNT ? DEN_CHARMS[u.arg].name : "?"); break;
    case DU_DUST:     snprintf(b, n, FT(FS_DN_UL_DUST_FMT), (unsigned)u.arg); break;
    case DU_REROLL:   snprintf(b, n, "%s", FT(FS_DN_UL_REROLL)); break;
    default:          b[0] = 0;
  }
}

static void renderDenLobby() {
  const AdvLayout L = advLayout();
  const DenMeta &m = gDenMeta;
  dnModeSwitch();
  int y = L.top + 66;
  dnTxtC(CX, y, 2, FT(FS_DN_BLURB), L.w, ADV_DEN_SOFT);
  y += 30;
  // the explorer rank, its XP and what the next one opens
  {
    const int h = 104;
    dnCard(L.x, y, L.w, h);
    const uint8_t rk = denRankFor(m.xp);
    char b[48];
    const bool top = rk + 1 >= DEN_RANKS;
    char xp[32];
    if (top) snprintf(xp, sizeof(xp), "%s", FT(FS_DN_XP_TOP));
    else snprintf(xp, sizeof(xp), FT(FS_DN_XP_FMT), (unsigned long)m.xp, (unsigned long)DEN_RANK_TBL[rk + 1].xp);
    dnTxtR(L.x + L.w - 16, y + 16, 2, xp, UI_INK_SOFT);
    snprintf(b, sizeof(b), FT(FS_DN_RANK_FMT), (unsigned)(rk + 1));
    const int rts = dnFit(3, b, L.w - 32 - uiTextW(2, xp) - 12);
    dnTxt(L.x + 16, y + 12 + (24 - 8 * rts) / 2, rts, b, UI_INK);
    const uint32_t lo = DEN_RANK_TBL[rk].xp, hi = top ? lo + 1 : DEN_RANK_TBL[rk + 1].xp;
    uiChunkyBar(L.x + 16, y + 46, L.w - 32, 16, top ? 100.0f : 100.0f * (m.xp - lo) / (float)(hi - lo), C565(181, 156, 255));
    if (!top) {
      char u[40];
      dnUnlockText(rk + 1, u, sizeof(u));
      snprintf(b, sizeof(b), FT(FS_DN_NEXT_FMT), u);
      dnTxt(L.x + 16, y + 72, dnFit(2, b, L.w - 32), b, UI_INK);
    }
    y += h + 14;
  }
  // the Heat: - n +, its rule, the reward
  {
    const uint8_t open = denHeatOpen(m);
    if (dnHeat > open) dnHeat = open;
    const int h = 142;
    dnCard(L.x, y, L.w, h, C565(255, 236, 226));
    dnTxt(L.x + 16, y + 12, 2, FT(FS_DN_HEAT), C565(168, 50, 28));
    const int bw = 64, by = y + 36;
    dnButton(L.x + 16, by, bw, 60, UI_WHITE, "-", nullptr, dnHeat > 0, DNH_HEAT_DN);
    dnButton(L.x + L.w - 16 - bw, by, bw, 60, UI_WHITE, "+", nullptr, dnHeat < open, DNH_HEAT_UP);
    char b[48];
    snprintf(b, sizeof(b), "%u", (unsigned)dnHeat);
    dnTxtC(L.x + 16 + bw + 40, by + 12, 4, b, 60, UI_INK);
    const int tx = L.x + 16 + bw + 80, tw = L.x + L.w - 16 - bw - 12 - tx;
    dnWrap(tx, by + 8, tw, 2, FT((FStrId)(FS_DN_H0 + dnHeat)), UI_INK, 2, 22);
    const uint16_t pct = denHeatRewardPct(dnHeat);
    snprintf(b, sizeof(b), FT(FS_DN_REWARD_FMT), (unsigned)(pct / 100), (unsigned)(pct % 100 / 10));
    const int ry = y + h - UI_CHUNK_SHADOW - 28;
    dnTxt(L.x + 16, ry, 2, b, C565(168, 50, 28));
    const int used = uiTextW(2, b);
    if (dnHeat == open && open < DEN_HEAT_MAX) {
      snprintf(b, sizeof(b), FT(FS_DN_HEAT_NEXT_FMT), (unsigned)open);
      const int ts = dnFit(2, b, L.w - 48 - used);
      dnTxtR(L.x + L.w - 16, ry + (16 - 8 * ts) / 2, ts, b, UI_INK_SOFT);
    }
    y += h + 14;
  }
  const uint32_t today = advToday(), cost = denStartCost(today);
  const bool afford = forkData.st.coins >= cost;
  const bool asking = deadlinePending(dnSureUntil);
  // START at the bottom, its price over it, the Daily Dive over that
  const int startH = 96, startY = L.bot - startH;
  const int payH = 48, payY = startY - 12 - payH;
  const int dayH = 92, dayY = payY - 14 - dayH;
  {
    const bool open = denDailyOpen(m, today);
    char b[48];
    const bool sure = asking && dnSureFor == DNH_DAILY;
    if (open) snprintf(b, sizeof(b), "%s", sure ? FT(FS_ADV_SURE) : FT(FS_DN_DAILY_SUB));
    else snprintf(b, sizeof(b), FT(FS_DN_DAILY_DONE_FMT), (unsigned)m.diveDepth);
    dnButton(L.x, dayY, L.w, dayH, C565(73, 214, 200), FT(FS_DN_DAILY), b, open && afford, DNH_DAILY);
  }
  // the portal between the cards and the dive, where it fits
  {
    const int r = (dayY - 12 - y) / 2;
    if (r > 30) advDenPortal(CX, y + r, r > 90 ? 90 : r);
  }
  {
    char b[48];
    if (cost) snprintf(b, sizeof(b), FT(FS_ADV_COST_FMT), (unsigned)cost, (unsigned long)forkData.st.coins);
    else snprintf(b, sizeof(b), "%s", FT(FS_ADV_FREE));
    uiPillDraw(L.x + 30, payY, L.w - 60, payH, 12, cost ? UI_TRACK : UI_BAR_OK);
    dnTxtC(CX, payY + (payH - UI_CHUNK_SHADOW - 16) / 2, 2, b, L.w - 80, cost ? UI_INK : UI_WHITE);
  }
  const char *go = !afford ? FT(FS_NO_COINS) : asking && dnSureFor == DNH_START ? FT(FS_ADV_SURE) : FT(FS_ADV_START);
  dnButton(L.x, startY, L.w, startH, UI_BAR_OK, go, nullptr, afford, DNH_START);
}

static void dnLobbyTap(const DnHit &h) {
  const uint32_t today = advToday(), cost = denStartCost(today);
  switch (h.id) {
    case DNH_HEAT_DN: if (dnHeat) dnHeat--; sfxPlay(SFX_TAP); return;
    case DNH_HEAT_UP: if (dnHeat < denHeatOpen(gDenMeta)) dnHeat++; sfxPlay(SFX_TAP); return;
    case DNH_START:
    case DNH_DAILY: {
      if (forkData.st.coins < cost) { sfxPlay(SFX_DENY); return; }
      if (cost && !(deadlinePending(dnSureUntil) && dnSureFor == h.id)) {   // the first tap only asks
        dnSureUntil = deadlineIn(3000);
        dnSureFor = h.id;
        sfxPlay(SFX_TAP);
        return;
      }
      dnSureUntil = 0;
      const uint32_t seed = (uint32_t)random(1, 0x7FFFFFFF) ^ forkExpNow();
      const bool ok = h.id == DNH_DAILY ? denStartDaily(today) : denStart(today, seed, dnHeat);
      if (!ok) { sfxPlay(SFX_DENY); return; }
      // The run is saved before the coins go: a cut in between gives a free
      // run rather than taking coins for nothing (as the raid's START).
      if (cost) {
        forkData.st.coins -= cost;
        forkData.markDirty();
        forkFlush();
      }
      dnPartnerSel = -1;
      sfxPlay(SFX_TAP);
      return;
    }
    default: return;
  }
}

// --- PARTNER ---------------------------------------------------------------------

static void renderDenPartner() {
  const AdvLayout L = advLayout();
  const DenRun &r = gDen;
  dnTxtC(CX, L.top + 8, 3, FT(FS_DN_PICK), L.w, UI_WHITE);
  dnTxtC(CX, L.top + 42, 2, FT(FS_DN_PICK_SUB), L.w, ADV_DEN_SOFT);
  const int goH = 92, goY = L.bot - goH;
  const int top = L.top + 76, gap = 16;
  const int h = (goY - 18 - top - 2 * gap) / DEN_PARTNERS;
  for (uint8_t i = 0; i < DEN_PARTNERS; i++) {
    const AdvMon &p = r.partner[i];
    const int y = top + i * (h + gap);
    dnCard(L.x, y, L.w, h, UI_WHITE, dnPartnerSel == (int8_t)i);
    dnHit(L.x, y, L.w, h, DNH_PARTNER, i, p.dex != 0);
    if (!p.dex) continue;
    const int box = h - 30;
    dnThumb(p.dex, L.x + 14 + box / 2, y + (h - UI_CHUNK_SHADOW) / 2, box);
    const int tx = L.x + 28 + box, tw = L.x + L.w - 14 - tx;
    const int nw = uiTextW(3, DEX_TBL[p.dex].name);
    dnTxt(tx, y + 12, 3, DEX_TBL[p.dex].name, UI_INK);
    char b[64];
    snprintf(b, sizeof(b), FT(FS_DN_LV_FMT), (unsigned)DEN_START_LEVEL);
    dnTxt(tx + nw + 10, y + 18, 2, b, UI_INK_SOFT);
    int cx = tx;
    cx += advChip(cx, y + 44, DEX_TBL[p.dex].type1, 2) + 6;
    if (dnType2(DEX_TBL[p.dex].type1, DEX_TBL[p.dex].type2)) advChip(cx, y + 44, DEX_TBL[p.dex].type2, 2);
    const uint8_t t = denTraitFor(p.dex);
    if (t && t <= TYPE_COUNT) {
      const DenTrait &tr = DEN_TRAITS[t - 1];
      snprintf(b, sizeof(b), FT(FS_DN_TRAIT_FMT), tr.name);
      dnTxt(tx, y + 80, dnFit(2, b, tw), b, C565(168, 50, 28));
      char d[64];
      dnFxText(tr.fx, tr.param, d, sizeof(d));
      dnWrap(tx, y + 104, tw, 2, d, UI_INK, h - 104 - 14 >= 40 ? 2 : 1, 20);
    }
  }
  char b[48];
  const bool on = dnPartnerSel >= 0 && r.partner[dnPartnerSel].dex;
  snprintf(b, sizeof(b), FT(FS_DN_GO_FMT), on ? DEX_TBL[r.partner[dnPartnerSel].dex].name : "...");
  dnButton(L.x, goY, L.w, goH, UI_BAR_OK, b, nullptr, on, DNH_PARTNER_GO);
}

// --- MAP -------------------------------------------------------------------------

static uint16_t dnNodeColor(uint8_t kind) {
  switch (kind) {
    case DN_ALPHA: return C565(150, 28, 64);
    case DN_CAMP:  return C565(232, 162, 60);
    case DN_MART:  return C565(47, 168, 90);
    case DN_EVENT: return C565(122, 69, 184);
    default:       return C565(227, 53, 13);
  }
}
static const char *dnNodeGlyph(uint8_t kind) {
  switch (kind) {
    case DN_ALPHA: return "!";
    case DN_CAMP:  return "+";
    case DN_MART:  return "$";
    case DN_EVENT: return "?";
    default:       return "";
  }
}
// A node: its disc, its mark, and how it stands to you.
static void dnNode(int cx, int cy, int r, uint8_t kind, bool past, bool here, bool choice) {
  const uint16_t c = past ? lerp565(dnNodeColor(kind), ADV_DEN_BASE, 3, 5) : dnNodeColor(kind);
  if (choice) {   // a pulsing ring round what you may walk to
    const int g = 3 + (int)(2.5f * (1 + sinf(millis() * 0.006f)));
    gfx->fillCircle(cx, cy, r + 4 + g, ADV_DEN_TEAL);
  }
  if (here) gfx->fillCircle(cx, cy, r + 6, UI_WHITE);
  gfx->fillCircle(cx, cy, r + 2, UI_INK);
  gfx->fillCircle(cx, cy, r, c);
  if (kind == DN_FIGHT) {   // two crossed blades
    const uint16_t w = past ? ADV_DEN_SOFT : UI_WHITE;
    for (int o = -1; o <= 1; o++) {
      gfx->drawLine(cx - 9 + o, cy - 9, cx + 9 + o, cy + 9, w);
      gfx->drawLine(cx + 9 + o, cy - 9, cx - 9 + o, cy + 9, w);
    }
  } else {
    const char *g = dnNodeGlyph(kind);
    gfx->setTextColor(past ? ADV_DEN_SOFT : UI_WHITE);
    btlTextAt(cx - uiTextW(3, g) / 2, cy - 12, 3, g);
  }
}
static uint16_t dnWxColor(uint8_t wx) {
  switch (wx) {
    case DEN_WX_RAIN: return C565(60, 92, 170);
    case DEN_WX_SUN:  return C565(176, 104, 40);
    case DEN_WX_SAND: return C565(150, 120, 70);
    case DEN_WX_HAIL: return C565(110, 150, 170);
    default:          return ADV_DEN_BASE;
  }
}
static const char *dnWxName(uint8_t wx) { return wx && wx < DEN_WX_KINDS ? FT((FStrId)(FS_DEN_WX_RAIN + wx - 1)) : ""; }

// The key under the map: a small disc and its word for each kind of node that
// is lit right now (FIGHT, CAMP...), so the marks explain themselves where the
// choice is made. It used to say only TAP A LIT NODE, and the five marks were
// learned by walking into them -- a node commits on the first tap. Only the
// kinds on offer, so it stays short; the old line if even that cannot fit.
static void dnMapKey(int x, int y, int w, int h, uint8_t kinds, bool boss) {
  const int r = 12, gap = 14;
  const char *words[DN_KINDS + 1] = {};
  uint8_t ks[DN_KINDS + 1], n = 0;
  for (uint8_t k = DN_FIGHT; k < DN_KINDS; k++)
    if (kinds >> k & 1) { ks[n] = k; words[n++] = FT((FStrId)(FS_DN_N_FIGHT + (k - DN_FIGHT))); }
  if (boss) { ks[n] = DN_NONE; words[n++] = FT(FS_ADV_BOSS); }
  int ts = 2, total = 0;
  for (; ts >= 1; ts--) {
    total = 0;
    for (uint8_t i = 0; i < n; i++) total += 2 * r + 6 + uiTextW(ts, words[i]) + (i ? gap : 0);
    if (total <= w - 20) break;
  }
  const int cy = y + h / 2;
  if (!n || ts < 1) {
    dnTxtC(x + w / 2, cy - 8, 2, FT(FS_DN_TAP_NODE), w - 20, UI_WHITE);
    return;
  }
  int cx = x + (w - total) / 2;
  for (uint8_t i = 0; i < n; i++) {
    const int dx = cx + r;
    if (ks[i] == DN_NONE) {   // the boss: its red square
      gfx->fillRoundRect(dx - r, cy - r, 2 * r, 2 * r, 5, UI_BAR_BAD);
    } else {
      gfx->fillCircle(dx, cy, r, dnNodeColor(ks[i]));
      if (ks[i] == DN_FIGHT) {
        gfx->drawLine(dx - 5, cy - 5, dx + 5, cy + 5, UI_WHITE);
        gfx->drawLine(dx + 5, cy - 5, dx - 5, cy + 5, UI_WHITE);
        gfx->drawLine(dx - 4, cy - 5, dx + 6, cy + 5, UI_WHITE);
        gfx->drawLine(dx + 6, cy - 5, dx - 4, cy + 5, UI_WHITE);
      } else {
        const char *g = dnNodeGlyph(ks[i]);
        gfx->setTextColor(UI_WHITE);
        btlTextAt(dx - uiTextW(2, g) / 2, cy - 8, 2, g);
      }
    }
    cx += 2 * r + 6;
    dnTxt(cx, cy - (ts == 2 ? 8 : 4), ts, words[i], UI_WHITE);
    cx += uiTextW(ts, words[i]) + gap;
  }
}

static_assert(FS_DN_N_EVENT - FS_DN_N_FIGHT == DN_EVENT - DN_FIGHT, "FS_DN_N_* must follow DN_* order");

static void renderDenMap() {
  const AdvLayout L = advLayout();
  const DenRun &r = gDen;
  int y = dnRunBar() + 10;
  // the boss card: who waits at the bottom of this layer
  {
    const int h = 104;
    dnCard(L.x, y, L.w, h);
    const int box = 72;
    gfx->fillRoundRect(L.x + 12, y + 10, box + 8, box + 8, 12, ADV_DEN_BASE);
    dnThumb(r.boss.dex, L.x + 16 + box / 2, y + 14 + box / 2, box, true);
    const int tx = L.x + 100;
    dnTxt(tx, y + 10, 2, FT(FS_DN_LAYER_BOSS), C565(168, 50, 28));
    int cx = tx;
    const uint8_t shown = denBossTypesShown(r);
    const int16_t bd = r.boss.dex;
    const bool two = bd > 0 && dnType2(DEX_TBL[bd].type1, DEX_TBL[bd].type2);
    if (bd > 0) {
      cx += advChip(cx, y + 36, DEX_TBL[bd].type1, 2) + 6;
      if (two && shown >= 2) cx += advChip(cx, y + 36, DEX_TBL[bd].type2, 2) + 6;
      else if (two) cx += dnTag(cx, y + 36, "?", UI_TRACK, UI_INK) + 6;
    }
    if (two && shown < 2) {
      char b[40];
      snprintf(b, sizeof(b), FT(FS_DN_TYPE2_FMT), (unsigned)(DEN_BOSS_TYPE2_FLOOR + 2));
      dnTxt(tx, y + 72, dnFit(2, b, L.x + L.w - 14 - tx), b, UI_INK_SOFT);
    }
    const DenLayer &ly = DEN_LAYER_TBL[r.layer % DEN_LAYERS];
    const char *ln = FT((FStrId)ly.name);
    const int lw = uiTextW(2, ln);
    if (tx + uiTextW(2, FT(FS_DN_LAYER_BOSS)) + 12 < L.x + L.w - 14 - lw) dnTxtR(L.x + L.w - 14, y + 10, 2, ln, UI_INK);
    y += h + 10;
  }
  // GIVE UP and the hint, under the team
  const int quitH = 48, quitY = L.bot - quitH;
  const int stripH = 78, stripY = quitY - 10 - stripH;
  // the map: floors bottom up, the boss on top
  const int top = y + 4, bot = stripY - 12, rows = DEN_FLOORS + 1;
  const int rowH = (bot - top) / rows, nr = rowH / 2 - 8 > 20 ? 20 : rowH / 2 - 8;
  auto rowY = [&](int f) { return bot - rowH / 2 - f * rowH; };   // f = DEN_FLOORS: the boss
  auto colX = [&](int f, int c) {
    const int w = r.width[f] ? r.width[f] : 1;
    return L.x + 30 + (L.w - 60) * (2 * c + 1) / (2 * w);
  };
  // weather bands first, then links, then the nodes over them
  for (uint8_t f = 0; f < DEN_FLOORS; f++) {
    const uint8_t wx = denFloorWeather(r.seed, r.layer, f);
    if (!wx) continue;
    gfx->fillRoundRect(L.x - 8, rowY(f) - rowH / 2 + 2, L.w + 16, rowH - 4, 10, dnWxColor(wx));
    const char *wn = dnWxName(wx);
    gfx->setTextColor(UI_WHITE);
    btlTextAt(L.x - 4, rowY(f) - rowH / 2 + 4, 1, wn);
  }
  const uint8_t here = r.floor, choices = denChoices(r);
  uint8_t kinds = 0;        // what the lit nodes are, for the key under the map
  bool bossNext = false;
  for (uint8_t f = 0; f < DEN_FLOORS; f++)
    for (uint8_t c = 0; c < r.width[f]; c++) {
      const DenNode &n = r.map[f][c];
      for (uint8_t k = 0; k < DEN_COLS; k++) {
        if (!(n.next >> k & 1)) continue;
        const int x0 = colX(f, c), y0 = rowY(f);
        const int x1 = f + 1 < DEN_FLOORS ? colX(f + 1, k) : CX, y1 = rowY(f + 1);
        const bool walked = here != DEN_AT_ENTRANCE && f < here;
        const uint16_t lc = walked ? lerp565(ADV_DEN_SOFT, ADV_DEN_BASE, 2, 5) : ADV_DEN_SOFT;
        for (int o = -1; o <= 1; o++) gfx->drawLine(x0 + o, y0, x1 + o, y1, lc);
      }
    }
  for (uint8_t f = 0; f < DEN_FLOORS; f++)
    for (uint8_t c = 0; c < r.width[f]; c++) {
      const bool past = here != DEN_AT_ENTRANCE && here < DEN_FLOORS && f < here;
      const bool at = here == f && r.col == c;
      const bool next = (here == DEN_AT_ENTRANCE ? f == 0 : here + 1 == f) && (choices >> c & 1);
      dnNode(colX(f, c), rowY(f), nr, r.map[f][c].kind, past || (here != DEN_AT_ENTRANCE && f == here && !at), at, next);
      if (next) {
        dnHit(colX(f, c) - rowH / 2, rowY(f) - rowH / 2, rowH, rowH, DNH_NODE, c);
        if (r.map[f][c].kind < DN_KINDS) kinds |= (uint8_t)(1u << r.map[f][c].kind);
      }
    }
  {   // the boss: a crowned red square
    const int bx = CX, by = rowY(DEN_FLOORS), s = nr + 6;
    const bool next = here + 1 >= DEN_FLOORS && here != DEN_AT_ENTRANCE && choices;
    if (next) {
      bossNext = true;
      const int g = 3 + (int)(2.5f * (1 + sinf(millis() * 0.006f)));
      gfx->fillRoundRect(bx - s - 4 - g, by - s - 4 - g, 2 * (s + 4 + g), 2 * (s + 4 + g), 12, ADV_DEN_TEAL);
      dnHit(bx - rowH / 2 - 10, by - rowH / 2, rowH + 20, rowH, DNH_NODE, 0);
    }
    gfx->fillRoundRect(bx - s - 2, by - s - 2, 2 * s + 4, 2 * s + 4, 10, UI_INK);
    gfx->fillRoundRect(bx - s, by - s, 2 * s, 2 * s, 8, UI_BAR_BAD);
    gfx->fillRect(bx - 10, by + 2, 20, 6, UI_BAR_WARN);
    gfx->fillTriangle(bx - 10, by + 2, bx - 10, by - 10, bx - 4, by + 2, UI_BAR_WARN);
    gfx->fillTriangle(bx - 4, by + 2, bx, by - 12, bx + 4, by + 2, UI_BAR_WARN);
    gfx->fillTriangle(bx + 4, by + 2, bx + 10, by - 10, bx + 10, by + 2, UI_BAR_WARN);
  }
  // the team
  dnTeamStrip(stripY, stripH);
  // GIVE UP (asks twice) and the hint
  const bool sure = deadlinePending(dnSureUntil) && dnSureFor == DNH_GIVEUP;
  const int qw = 170;
  dnButton(L.x, quitY, qw, quitH, sure ? UI_BAR_BAD : UI_TRACK, sure ? FT(FS_ADV_SURE) : FT(FS_ADV_GIVEUP),
           nullptr, true, DNH_GIVEUP);
  uiPillDraw(L.x + qw + 10, quitY, L.w - qw - 10, quitH - UI_CHUNK_SHADOW, 14, UI_PHONE_NAVY);
  dnMapKey(L.x + qw + 10, quitY, L.w - qw - 10, quitH - UI_CHUNK_SHADOW, kinds, bossNext);
}

// --- item icons (fork_items.h) --------------------------------------------------------

static uint8_t dnCharmIcon(uint8_t id) {
  return id >= 1 && id < DEN_CHARM_COUNT ? (uint8_t)(ICON_CHARM1 + id - 1) : ICON_NONE;
}
static uint8_t dnTmIcon(uint8_t mv) {
  return mv && mv < MOVE_COUNT && MOVE_TBL[mv].type < FORK_ICON_TMS ? (uint8_t)(ICON_TM + MOVE_TBL[mv].type) : ICON_NONE;
}
// A ware's icon; none for a MYSTERY ITEM, whose point is that it is hidden.
static uint8_t dnWareIcon(const DenWare &w) {
  if (w.hidden) return ICON_NONE;
  switch (w.kind) {
    case DW_CHARM:  return dnCharmIcon(w.id);
    case DW_HERB:   return ICON_HERB;
    case DW_DISC:   return dnTmIcon(w.id);
    case DW_CANDY:  return ICON_CANDY;
    case DW_POTION: return ICON_POTION;
    default:        return ICON_NONE;
  }
}

// --- FIGHT -------------------------------------------------------------------------

// A turn being played back: the fight as it was before the turn, and what
// happened. `at` is the event on screen; past the last one the fight's end
// (if it ended) is said for DN_END_MS.
struct DnPlay {
  bool on = false;
  DenFight f;                     // before the turn
  DenTurn t;
  uint8_t at = 0;
  uint64_t from = 0;              // when event `at` began
  uint16_t hp[DEN_TEAM] = {};     // each of yours as the playback stands
  uint16_t foeHp = 0;
  uint8_t shields = 0;
  uint8_t active = 0;
  uint8_t end = 0;                // 0 still fighting, 1 won, 2 lost
};
static DnPlay dnPlay;
static char dnLast[2][64] = { "", "" };   // the last turn, under the buttons

static uint32_t dnPlayMs() { return adv2x ? DN_PLAY_MS / 2 : DN_PLAY_MS; }

// One event as a line.
static void dnEventLine(const DenFight &f, const DenEvent &e, char *b, size_t n) {
  const char *foe = dnMonName(f.foe.mon);
  const char *mine = e.who < DEN_TEAM ? dnMonName(f.team[e.who].mon) : "?";
  const char *who = e.mine ? mine : foe;
  b[0] = 0;
  if (e.swapIn) { snprintf(b, n, T(S_BTL_GO), e.to < DEN_TEAM ? dnMonName(f.team[e.to].mon) : "?"); return; }
  if (e.guard) { snprintf(b, n, FT(FS_DN_BRACES_FMT), who); return; }
  if (e.stunned) { snprintf(b, n, FT(FS_ADV_STUNNED_FMT), foe); return; }
  if (e.windup) { snprintf(b, n, FT(FS_DN_POWERS_FMT), foe); return; }
  if (e.maxHit) {
    char mv[24];
    snprintf(mv, sizeof(mv), "%s", moveName(e.log.move));
    snprintf(b, n, FT(FS_DN_MAXHIT_FMT), mv, mine);
    return;
  }
  if (e.weatherHurt) { snprintf(b, n, FT(FS_DN_WXHURT_FMT), who); return; }
  if (e.endTurn) { snprintf(b, n, FT(FS_DN_CHIP_FMT), who); return; }
  if (e.log.charged) { snprintf(b, n, FT(FS_DN_WINDS_FMT), who); return; }
  if (e.log.skipped) { snprintf(b, n, FT(FS_DN_CANT_FMT), who); return; }
  if (e.log.hurtSelf) { snprintf(b, n, T(S_BTL_HURTSELF), who); return; }
  if (e.broke) { snprintf(b, n, "%s", FT(FS_DN_BREAK)); return; }
  if (e.cancelled) { snprintf(b, n, "%s", FT(FS_DN_CANCELLED)); return; }
  if (e.phase) { snprintf(b, n, "%s", FT(FS_DN_NEWPHASE)); return; }
  snprintf(b, n, T(S_BTL_USED), who, moveName(e.log.move));
}
// What it did, a second line (or nothing).
static void dnEventSub(const DenEvent &e, char *b, size_t n) {
  b[0] = 0;
  if (e.swapIn || e.guard || e.stunned || e.windup || e.log.charged || e.log.skipped) return;
  if (e.log.missed) { snprintf(b, n, "%s", T(S_BTL_MISS)); return; }
  if (e.log.immune) { snprintf(b, n, "%s", T(S_BTL_IMMUNE)); return; }
  if (e.shielded) { snprintf(b, n, FT(FS_ADV_SHIELDS_HIT_FMT), (unsigned)e.shieldsBroken); return; }
  if (e.barrier) { snprintf(b, n, "%s", FT(FS_ADV_SHIELDS_UP)); return; }
  if (e.sash) { snprintf(b, n, "%s", FT(FS_DN_GUARDED)); }
  if (e.log.damage) {
    char d[32];
    snprintf(d, sizeof(d), FT(FS_DN_DMG_FMT), (unsigned)e.log.damage);
    if (e.log.effPct > 100) snprintf(b, n, "%s  %s", d, T(S_BTL_SUPER));
    else if (e.log.effPct && e.log.effPct < 100) snprintf(b, n, "%s  %s", d, T(S_BTL_WEAK));
    else if (e.guarded) snprintf(b, n, "%s  %s", d, FT(FS_DN_GUARDED));
    else snprintf(b, n, "%s", d);
  }
}

static void dnPlayBegin(const DenFight &before, const DenTurn &t) {
  dnPlay.on = true;
  dnPlay.f = before;
  dnPlay.t = t;
  dnPlay.at = 0;
  dnPlay.from = millis();
  for (uint8_t i = 0; i < DEN_TEAM; i++) dnPlay.hp[i] = before.team[i].mon.hp;
  dnPlay.foeHp = before.foe.mon.hp;
  dnPlay.shields = before.foe.shields;
  dnPlay.active = before.active;
  dnPlay.end = gDen.phase == DR_FIGHT ? 0 : (gDen.fight.state == DEN_LOST ? 2 : 1);
  // the last turn, for the line under the buttons once it is over
  dnLast[0][0] = dnLast[1][0] = 0;
  uint8_t k = 0;
  for (uint8_t i = 0; i < t.n && k < 2; i++) {
    const DenEvent &e = t.ev[i];
    if (!e.log.move && !e.swapIn && !e.guard) continue;
    dnEventLine(before, e, dnLast[k], sizeof(dnLast[k]));
    char s[40];
    dnEventSub(e, s, sizeof(s));
    if (s[0] && strlen(dnLast[k]) + strlen(s) + 3 < sizeof(dnLast[k])) { strcat(dnLast[k], ": "); strcat(dnLast[k], s); }
    k++;
  }
}
// Applies event `i`'s outcome to what is shown.
static void dnPlayApply(uint8_t i) {
  const DenEvent &e = dnPlay.t.ev[i];
  if (e.swapIn && e.to < DEN_TEAM) dnPlay.active = e.to;
  if (e.maxHit && e.who < DEN_TEAM) dnPlay.hp[e.who] = e.myHp;
  else dnPlay.hp[dnPlay.active] = e.myHp;
  dnPlay.foeHp = e.foeHp;
  dnPlay.shields = e.shieldsAfter;
}
static void dnPlayTick() {
  if (!dnPlay.on) return;
  const uint32_t step = dnPlayMs();
  while (dnPlay.at < dnPlay.t.n && millis() - dnPlay.from >= step) {
    dnPlayApply(dnPlay.at);
    dnPlay.at++;
    dnPlay.from += step;
    if (dnPlay.at < dnPlay.t.n) {
      const DenEvent &e = dnPlay.t.ev[dnPlay.at];
      sfxPlay(e.broke ? SFX_SUPER : e.maxHit ? SFX_BEAM : e.log.damage ? SFX_HIT : SFX_TAP);
    }
  }
  if (dnPlay.at >= dnPlay.t.n) {
    const uint32_t hold = dnPlay.end ? DN_END_MS : 0;
    if (millis() - dnPlay.from >= hold) dnPlay.on = false;
  }
}
static void dnPlaySkip() {
  while (dnPlay.at < dnPlay.t.n) dnPlayApply(dnPlay.at++);
  dnPlay.on = false;
}

// The sprites of the fight: yours and the foe's, streamed as the raid's are.
static PmdMon dnPmd[2];
static uint32_t dnPmdKey[2] = { 0, 0 };
static void dnPmdFree() {
  for (uint8_t i = 0; i < 2; i++) { dnPmd[i].unload(); dnPmdKey[i] = 0; }
}
static void dnSprite(uint8_t which, const Combatant &c, int cx, int groundY, int fitH, int maxW, bool faint) {
  const uint32_t key = (uint32_t)c.dex | (c.shiny ? 1u << 24 : 0) | 1u << 26;
  if (dnPmdKey[which] != key) {
    dnPmd[which].unload();
    dnPmd[which].load(c.dex, c.shiny);
    dnPmdKey[which] = key;
  }
  PmdMon &m = dnPmd[which];
  if (m.loaded && m.has(PMD_IDLE) && !faint) {
    const uint8_t s = advBossScale(m, fitH, maxW);
    const bool was = gFitLine;
    gFitLine = false;
    drawPmdActFit(m, PMD_IDLE, cx, groundY, millis(), true, false, s, s * m.acts[PMD_IDLE].h, 255 * s);
    gFitLine = was;
    return;
  }
  dnThumb(c.dex, cx, groundY - fitH / 2, fitH, faint);
}

// The ailment's word, or null.
static const char *dnAilName(uint8_t a) { return a >= AIL_PARA && a <= AIL_CONFUSE ? T((StrId)(S_AIL_PARA + a - AIL_PARA)) : nullptr; }
static const char *dnStatName(uint8_t s) {
  switch (s) {
    case SI_ATK: return T(S_STAT_ATK);
    case SI_DEF: return T(S_STAT_DEF);
    case SI_SPA: return FT(FS_DN_SPA);
    case SI_SPD: return FT(FS_DN_SPD);
    default:     return T(S_STAT_SPE);
  }
}
// The stat chips (plan 5.8) from x, right to left when `rtl`: returns the x
// beyond the last.
static int dnChips(const Combatant &c, int x, int y) {
  DenChip ch[2];
  const uint8_t n = denStatChips(c, ch);
  for (uint8_t i = 0; i < n; i++) {
    char b[24];
    snprintf(b, sizeof(b), "%s %c%d", dnStatName(ch[i].stat), ch[i].stage > 0 ? '+' : '-', abs(ch[i].stage));
    const bool up = ch[i].stage > 0;
    x += dnTag(x, y, b, up ? C565(255, 225, 216) : C565(220, 230, 255), up ? C565(168, 50, 28) : C565(27, 63, 143)) + 6;
  }
  return x;
}

// The intent bubble: what the foe will do next, on whom, how hard.
static void dnIntent(const DenFight &f, int x, int y, int w) {
  const DenFoe &k = f.foe;
  const RaidIntent &in = k.intent[0];
  if (in.kind == INTENT_NONE) return;
  char mv[32], line2[48];
  line2[0] = 0;
  uint8_t threat = 0xFF;
  if (in.kind == INTENT_STUNNED) snprintf(mv, sizeof(mv), "%s", FT(FS_INTENT_STUNNED));
  else if (in.kind == INTENT_RECHARGE) snprintf(mv, sizeof(mv), "%s", FT(FS_INTENT_RECHARGE));
  else if (in.kind == INTENT_WINDUP) snprintf(mv, sizeof(mv), "%s", FT(FS_DEN_WINDUP));
  else if (in.kind == INTENT_MAX) {
    snprintf(mv, sizeof(mv), FT(FS_DEN_MAX_FMT), moveName(in.mv));
    snprintf(line2, sizeof(line2), "%s", FT(FS_DEN_MAX_ALL));
    threat = denMaxThreatFor(f, f.active);
  } else {
    snprintf(mv, sizeof(mv), "%s", moveName(in.mv));
    if (MOVE_TBL[in.mv].cat != MC_STATUS) {
      snprintf(line2, sizeof(line2), FT(FS_DN_ON_FMT), dnMonName(f.team[f.active].mon));
      threat = denThreatFor(f, f.active);
    }
  }
  char then[48];
  then[0] = 0;
  if (k.alpha && k.intent[1].kind != INTENT_NONE) {
    const RaidIntent &n2 = k.intent[1];
    char m2[28];
    if (n2.kind == INTENT_MAX) snprintf(m2, sizeof(m2), FT(FS_DEN_MAX_FMT), moveName(n2.mv));
    else if (n2.kind == INTENT_WINDUP) snprintf(m2, sizeof(m2), "%s", FT(FS_DEN_WINDUP));
    else if (n2.kind == INTENT_RECHARGE) snprintf(m2, sizeof(m2), "%s", FT(FS_INTENT_RECHARGE));
    else snprintf(m2, sizeof(m2), "%s", moveName(n2.mv));
    snprintf(then, sizeof(then), FT(FS_DN_THEN_FMT), m2);
  }
  const int h = 30 + 30 + (line2[0] ? 28 : 0) + (then[0] ? 24 : 0) + 8;
  const bool stun = in.kind == INTENT_STUNNED;
  gfx->fillRoundRect(x, y, w, h, 14, UI_INK);
  gfx->fillRoundRect(x + 3, y + 3, w - 6, h - 6, 12, stun ? C565(255, 216, 77) : UI_WHITE);
  gfx->fillTriangle(x + w - 3, y + 26, x + w + 14, y + 36, x + w - 3, y + 46, UI_INK);
  gfx->fillTriangle(x + w - 6, y + 29, x + w + 8, y + 36, x + w - 6, y + 43, stun ? C565(255, 216, 77) : UI_WHITE);
  dnTxt(x + 12, y + 10, dnFit(2, FT(FS_DN_NEXT), w - 24), FT(FS_DN_NEXT), C565(194, 45, 10));
  int ty = y + 34;
  dnTxt(x + 12, ty, dnFit(3, mv, w - 24), mv, UI_INK);
  ty += 30;
  if (line2[0]) {
    int right = x + w - 10;
    if (threat != 0xFF) {
      static const FStrId W[3] = { FS_THREAT_LIGHT, FS_THREAT_HEAVY, FS_THREAT_KO };
      const char *tw = FT(W[threat]);
      const uint16_t fill = threat == THREAT_KO ? UI_BAR_BAD : threat == THREAT_HEAVY ? UI_BAR_WARN : UI_TRACK;
      const int pw = uiTextW(2, tw) + 16;
      advPill(right - pw, ty - 2, pw, 24, fill, threat == THREAT_KO ? UI_WHITE : UI_INK, tw, 2);
      right -= pw + 6;
    }
    if (uiTextW(2, line2) <= right - x - 14) dnTxt(x + 12, ty, 2, line2, UI_INK);
    ty += 28;
  }
  if (then[0]) dnTxt(x + 12, ty, dnFit(2, then, w - 24), then, UI_INK_SOFT);
}

// The foe's plate: tags, name, level, types, shields, HP, chips. Tall
// enough that the chip row (y + 60, 30 high) ends inside the box: at 96 it
// sat on the bottom border.
#define DN_FOE_H 102
static void dnFoePlate(const DenFight &f, int y, uint16_t hp, uint8_t shields) {
  const AdvLayout L = advLayout();
  const DenFoe &k = f.foe;
  const int h = DN_FOE_H;
  dnCard(L.x, y, L.w, h);
  int x = L.x + 14;
  if (k.boss) x += dnTag(x, y + 10, FT(FS_ADV_BOSS), UI_BAR_BAD, UI_WHITE) + 8;
  else if (k.alpha) x += dnTag(x, y + 10, FT(FS_DN_N_ALPHA), C565(150, 28, 64), UI_WHITE) + 8;
  // shields at the right, as diamonds
  int right = L.x + L.w - 14;
  for (int i = (int)k.shieldsMax - 1; i >= 0; i--) {
    const int cx = right - 9;
    advDiamond(cx, y + 22, 9, i < shields ? C565(79, 127, 232) : UI_TRACK, true);
    right -= 22;
  }
  if (k.boss) {
    char b[16];
    snprintf(b, sizeof(b), FT(FS_DN_PHASE_FMT), (unsigned)(k.phase() + 1), (unsigned)(k.shieldsMax ? k.barrier + 1 : 1));
    // the phases a boss has: one more than its barriers
    uint8_t ph = 1;
    for (uint8_t i = 0; i < RAID_BARRIERS_MAX; i++) if (k.barrierPct[i]) ph++;
    snprintf(b, sizeof(b), FT(FS_DN_PHASE_FMT), (unsigned)(k.phase() + 1), (unsigned)ph);
    const int pw = uiTextW(1, b) + 12;
    right -= pw + 6;
    advPill(right, y + 14, pw, 16, UI_INK, UI_WHITE, b, 1);
  }
  const char *nm = dnMonName(k.mon);
  char lv[12];
  snprintf(lv, sizeof(lv), FT(FS_DN_LV_FMT), (unsigned)k.mon.level);
  const int room = right - 8 - x - uiTextW(2, lv) - 10;
  const int nts = dnFit(3, nm, room);
  dnTxt(x, y + 10 + (24 - 8 * nts) / 2, nts, nm, UI_INK);
  dnTxt(x + uiTextW(nts, nm) + 10, y + 14, 2, lv, UI_INK_SOFT);
  // HP with the barriers marked, then types and chips
  const int by = y + 44, bx = L.x + 14, bw = L.w - 28;
  dnHpBar(bx, by, bw, 14, hp, k.mon.maxHp);
  for (uint8_t i = 0; i < RAID_BARRIERS_MAX; i++)
    if (k.barrierPct[i]) gfx->fillRect(bx + bw * k.barrierPct[i] / 100, by - 3, 3, 20, UI_INK);
  int cx = bx;
  const uint8_t t1 = k.mon.typed ? k.mon.type1 : DEX_TBL[k.mon.dex].type1;
  const uint8_t t2 = k.mon.typed ? k.mon.type2 : DEX_TBL[k.mon.dex].type2;
  cx += advChip(cx, y + 60, t1, 2) + 4;
  if (dnType2(t1, t2)) cx += advChip(cx, y + 60, t2, 2) + 4;
  const char *ail = dnAilName(k.mon.ailment);
  if (ail) cx += dnTag(cx, y + 62, ail, C565(122, 69, 184), UI_WHITE, 2) + 4;
  if (k.exposed) cx += dnTag(cx, y + 62, FT(FS_DN_EXPOSED), UI_BAR_WARN, UI_INK, 2) + 4;
  DenChip ch[2];
  const uint8_t n = denStatChips(k.mon, ch);
  for (uint8_t i = 0; i < n; i++) {
    char b[24];
    snprintf(b, sizeof(b), "%s %c%d", dnStatName(ch[i].stat), ch[i].stage > 0 ? '+' : '-', abs(ch[i].stage));
    const bool up = ch[i].stage > 0;
    if (cx + uiTextW(2, b) + 16 > L.x + L.w - 14) break;
    cx += dnTag(cx, y + 62, b, up ? C565(255, 225, 216) : C565(220, 230, 255), up ? C565(168, 50, 28) : C565(27, 63, 143), 2) + 4;
  }
}

// The navy bar: whose turn, its chips, its HP.
static void dnMyBar(const DenFight &f, uint8_t active, uint16_t hp, int y) {
  const AdvLayout L = advLayout();
  const Combatant &c = f.team[active].mon;
  const int h = 46;
  gfx->fillRoundRect(L.x, y, L.w, h, 14, UI_PHONE_NAVY);
  char b[48], hpS[24];
  snprintf(hpS, sizeof(hpS), FT(FS_DN_HP_FMT), (unsigned)hp, (unsigned)c.maxHp);
  const int hw = uiTextW(2, hpS);
  dnTxt(L.x + L.w - 14 - hw, y + 15, 2, hpS, UI_WHITE);
  snprintf(b, sizeof(b), FT(FS_DN_WHAT_FMT), dnMonName(c));
  int x = L.x + 14;
  const int room = L.w - 28 - hw - 12;
  const int ts = dnFit(2, b, room);
  dnTxt(x, y + (h - 8 * ts) / 2, ts, b, UI_WHITE);
  x += uiTextW(ts, b) + 8;
  DenChip ch[2];
  const uint8_t n = denStatChips(c, ch);
  for (uint8_t i = 0; i < n; i++) {
    char t[24];
    snprintf(t, sizeof(t), "%s %c%d", dnStatName(ch[i].stat), ch[i].stage > 0 ? '+' : '-', abs(ch[i].stage));
    const int w = uiTextW(1, t) + 12;
    if (x + w > L.x + L.w - 14 - hw - 8) break;
    const bool up = ch[i].stage > 0;
    x += dnTag(x, y + 15, t, up ? C565(255, 225, 216) : C565(220, 230, 255), up ? C565(168, 50, 28) : C565(27, 63, 143), 1) + 4;
  }
  const char *ail = dnAilName(c.ailment);
  if (ail && x + uiTextW(1, ail) + 12 < L.x + L.w - 14 - hw - 8) dnTag(x, y + 15, ail, C565(122, 69, 184), UI_WHITE, 1);
}

// A move cell: its type's colour, a STALE / READY IN / x2 tag, lit only if it can be used.
static void dnMoveCell(const DenFight &f, uint8_t i, int x, int y, int w, int h, bool live) {
  const DenMon &m = f.team[f.active];
  const uint8_t mv = m.mon.moves[i];
  if (!mv || mv >= MOVE_COUNT) { uiChunkyBox(x, y, w, h - UI_CHUNK_SHADOW, 16, UI_TRACK, false); return; }
  if (m.cool[i]) {
    char said[24];
    advCoolCell(x, y, w, h, mv, m.cool[i], true, said);
    return;
  }
  const bool can = live && denCanMove(f, i);
  char tag[24];
  tag[0] = 0;
  uint16_t tagFill = UI_WHITE;
  const uint8_t st = denStalePct(f, i);
  int eff = -1;
  if (MOVE_TBL[mv].cat != MC_STATUS) {
    const int e = battleEffVs(MOVE_TBL[mv].type, f.foe.mon);
    if (e != 100) eff = e;
  }
  char said[6];
  advEffText(eff, said);
  if (st < 100) {
    snprintf(tag, sizeof(tag), "%s -%u%%", FT(FS_ADV_STALE), (unsigned)(100 - st));
    tagFill = C565(255, 160, 80);
  } else if (said[0]) {
    snprintf(tag, sizeof(tag), "%s", said);
    tagFill = eff == 0 ? UI_TRACK : eff > 100 ? C565(255, 216, 77) : UI_WHITE;
  }
  phoneMoveCell(x, y, w, h - UI_CHUNK_SHADOW, mv, tag[0] ? tag : nullptr, tagFill);
  if (!can) {   // a veil over what cannot be pressed now
    for (int yy = y; yy < y + h - UI_CHUNK_SHADOW; yy += 2) gfx->drawFastHLine(x, yy, w, UI_TRACK);
  }
  dnHit(x, y - 10, w, h + 10, DNH_MOVE, i, can);
}

// The bench as rows: who it is, its HP, how the foe's next move would land
// on it. In DEN_REPLACE it is the only thing to do; otherwise SWAP opened it.
static void dnBench(const DenFight &f, int top, int bot, bool replace) {
  const AdvLayout L = advLayout();
  dnCard(L.x, top, L.w, bot - top);
  dnTxtC(CX, top + 12, 2, replace ? FT(FS_DN_WHO_IN) : FT(FS_ADV_SWAP), L.w - 20, UI_INK);
  int y = top + 40;
  const int cancelH = replace ? 0 : 56;
  // Every bench creature gets a row: the rows shrink to fit rather than the
  // list stopping short, which hid the fourth of a full team behind CANCEL.
  uint8_t rows = 0;
  for (uint8_t i = 0; i < DEN_TEAM; i++) if (i != f.active && f.team[i].present()) rows++;
  int rowH = 64;
  if (rows && (bot - cancelH - 12 - y) / rows < rowH) rowH = (bot - cancelH - 12 - y) / rows;
  if (rowH < 52) rowH = 52;
  const int boxH = rowH - 8, thumb = boxH - 4 < 48 ? boxH - 4 : 48;
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    if (i == f.active || !f.team[i].present()) continue;
    const Combatant &c = f.team[i].mon;
    const bool can = denCanSwap(f, i);
    uiBoxDrawL(L.x + 12, y, L.w - 24, boxH, 12, can ? UI_BG_DAY : UI_TRACK, can ? UI_INK : UI_INK_SOFT);
    dnThumb(c.dex, L.x + 12 + 30, y + boxH / 2, thumb, !c.hp);
    dnTxt(L.x + 82, y + boxH / 2 - 20, 2, dnMonName(c), can ? UI_INK : UI_INK_SOFT);
    dnHpBar(L.x + 82, y + boxH / 2 + 4, 140, 12, c.hp, c.maxHp);
    if (c.hp) {
      const uint8_t th = denThreatFor(f, i);
      static const FStrId W[3] = { FS_THREAT_LIGHT, FS_THREAT_HEAVY, FS_THREAT_KO };
      const char *tw = FT(W[th < 3 ? th : 0]);
      const uint16_t fill = th == THREAT_KO ? UI_BAR_BAD : th == THREAT_HEAVY ? UI_BAR_WARN : UI_BAR_OK;
      const int pw = uiTextW(2, tw) + 16;
      advPill(L.x + L.w - 24 - pw, y + (boxH - 26) / 2, pw, 26, fill, UI_WHITE, tw, 2);
    }
    dnHit(L.x + 12, y, L.w - 24, boxH, DNH_BENCH, i, can);
    y += rowH;
  }
  if (!replace) dnButton(L.x + 60, bot - cancelH - 6, L.w - 120, cancelH, UI_WHITE, FT(FS_DN_CANCEL), nullptr, true, DNH_CANCEL);
}

// The STATS sheet: both sides' stages as pips, status, cooldowns, STALE,
// shields and the charms. The pips and multipliers ask denStagePct().
static int dnStatsSide(const DenFight &f, bool mine, int x, int y, int w) {
  const Combatant &c = mine ? f.team[f.active].mon : f.foe.mon;
  char b[64];
  snprintf(b, sizeof(b), "%s  %s", dnMonName(c), mine ? "" : (f.foe.boss ? FT(FS_ADV_BOSS) : f.foe.alpha ? FT(FS_DN_N_ALPHA) : ""));
  dnTxt(x, y, 2, b, mine ? C565(27, 63, 143) : C565(168, 50, 28));
  y += 26;
  for (uint8_t s = 0; s < SI_COUNT; s++) {
    const int8_t st = c.stage[s];
    dnTxt(x, y + 2, 2, dnStatName(s), UI_INK);
    const int px = x + 112;
    for (int p = 0; p < 6; p++) {
      const bool lit = st > 0 ? p < st : p < -st;
      const uint16_t col = !lit ? UI_TRACK : st > 0 ? UI_BAR_BAD : C565(79, 127, 232);
      gfx->fillRoundRect(px + p * 22, y + 3, 18, 14, 4, col);
    }
    if (st) {
      const uint16_t pct = denStagePct(st);
      snprintf(b, sizeof(b), "%c%d  x%u.%02u", st > 0 ? '+' : '-', abs(st), (unsigned)(pct / 100), (unsigned)(pct % 100));
      dnTxt(px + 6 * 22 + 8, y + 2, 2, b, UI_INK);
    }
    y += 24;
  }
  const char *ail = dnAilName(c.ailment);
  snprintf(b, sizeof(b), "%s: %s", FT(FS_DN_ST_STATUS), ail ? ail : FT(FS_DN_NONE));
  dnTxt(x, y + 4, 2, b, UI_INK_SOFT);
  y += 26;
  if (mine) {
    const DenMon &m = f.team[f.active];
    char cool[64] = "";
    for (uint8_t i = 0; i < MOVE_SLOTS; i++) {
      if (!m.cool[i] || !m.mon.moves[i]) continue;
      char one[32];
      snprintf(one, sizeof(one), "%s%s %u", cool[0] ? ", " : "", moveName(m.mon.moves[i]), (unsigned)m.cool[i]);
      if (strlen(cool) + strlen(one) < sizeof(cool)) strcat(cool, one);
    }
    snprintf(b, sizeof(b), "%s: %s", FT(FS_DN_ST_COOL), cool[0] ? cool : FT(FS_DN_NONE));
    dnTxt(x, y + 4, dnFit(2, b, w), b, UI_INK_SOFT);
    y += 26;
    char stale[40] = "";
    for (uint8_t i = 0; i < MOVE_SLOTS; i++)
      if (m.mon.moves[i] && denStalePct(f, i) < 100) {
        snprintf(stale, sizeof(stale), "%s -%u%%", moveName(m.mon.moves[i]), (unsigned)(100 - denStalePct(f, i)));
        break;
      }
    snprintf(b, sizeof(b), "%s: %s", FT(FS_ADV_STALE), stale[0] ? stale : FT(FS_DN_NONE));
    dnTxt(x, y + 4, dnFit(2, b, w), b, UI_INK_SOFT);
    y += 26;
  } else if (f.foe.shieldsMax) {
    snprintf(b, sizeof(b), FT(FS_DN_ST_SHIELDS_FMT), (unsigned)f.foe.shields, (unsigned)f.foe.shieldsMax);
    dnTxt(x, y + 4, 2, b, UI_INK_SOFT);
    y += 26;
  }
  return y;
}
static void dnStatsSheet(const DenFight &f, int top, int bot) {
  const AdvLayout L = advLayout();
  dnCard(L.x, top, L.w, bot - top);
  dnTxt(L.x + 16, top + 14, 3, FT(FS_DN_ST_TITLE), UI_INK);
  int y = top + 52;
  y = dnStatsSide(f, true, L.x + 16, y, L.w - 32) + 8;
  gfx->drawFastHLine(L.x + 16, y, L.w - 32, UI_TRACK);
  y = dnStatsSide(f, false, L.x + 16, y + 10, L.w - 32) + 4;
  // the charms on your side: their icons in a row (fork_items.h), each a tap
  // target, and under them what the ringed one DOES. A row of bare names was
  // all this said before, and a charm picked three fights ago is only a name by
  // now -- playtesters could not tell what they held. One line, not eight: the
  // sheet has no room for a row each, and the ring shows there are others.
  const uint8_t n = denCharmCount(gDen);
  if (dnCharmSel >= n) dnCharmSel = 0;
  const int closeH = 56;
  if (n) {
    int ix = L.x + 16;
    // 44 px icons, not 48: at 48 the description's second line came 4 px from
    // CLOSE on the S24.
    for (uint8_t i = 0; i < n && ix + 44 <= L.x + L.w - 16; i++) {
      if (i == dnCharmSel) gfx->fillRoundRect(ix - 3, y + 1, 50, 50, 12, UI_TRACK);
      const uint8_t id = gDen.charms[i];
      if (!forkDrawIcon(dnCharmIcon(id), ix + 22, y + 26, 44)) {
        // no icon pack: its initial, so there is still something to tap
        const char ini[2] = { id < DEN_CHARM_COUNT ? DEN_CHARMS[id].name[0] : '?', 0 };
        gfx->drawRoundRect(ix + 4, y + 8, 36, 36, 10, UI_INK_SOFT);
        dnTxtC(ix + 22, y + 18, 2, ini, 36, UI_INK);
      }
      if (i == dnCharmSel) gfx->drawRoundRect(ix - 3, y + 1, 50, 50, 12, UI_INK);
      dnHit(ix - 3, y, 50, 52, DNH_CHARM_SEL, i);
      ix += 52;
    }
    y += 52;
    const uint8_t id = gDen.charms[dnCharmSel];
    char fx[64] = "", b[112];
    if (id < DEN_CHARM_COUNT) dnFxText(DEN_CHARMS[id].fx, DEN_CHARMS[id].param, fx, sizeof(fx));
    snprintf(b, sizeof(b), "%s: %s", id < DEN_CHARM_COUNT ? DEN_CHARMS[id].name : "?", fx);
    // Two lines where they clear CLOSE; a shorter phone than the S24 gets one,
    // a size down if need be, rather than text over the button.
    if (y + 4 + 21 + 19 <= bot - closeH - 10 - 6) dnWrap(L.x + 16, y + 4, L.w - 32, 2, b, UI_INK, 2, 21);
    else dnTxt(L.x + 16, y + 4, dnFit(2, b, L.w - 32), b, UI_INK);
  } else {
    char b[48];
    snprintf(b, sizeof(b), "%s: %s", FT(FS_DN_ST_CHARMS), FT(FS_DN_NONE));
    dnWrap(L.x + 16, y + 4, L.w - 32, 2, b, UI_INK, 2, 22);
  }
  y += 52;
  if (y + 44 <= bot - closeH - 14) dnWrap(L.x + 16, y, L.w - 32, 2, FT(FS_DN_ST_NOTE), UI_INK_SOFT, 2, 22);
  dnButton(L.x + 60, bot - closeH - 10, L.w - 120, closeH, UI_PHONE_NAVY, FT(FS_DN_CLOSE), nullptr, true, DNH_CLOSE);
}

static void renderDenFight() {
  const AdvLayout L = advLayout();
  dnPlayTick();
  const bool play = dnPlay.on;
  const DenFight &f = play ? dnPlay.f : gDen.fight;
  const uint8_t active = play ? dnPlay.active : f.active;
  const uint16_t myHp = play ? dnPlay.hp[active] : f.team[active].mon.hp;
  const uint16_t foeHp = play ? dnPlay.foeHp : f.foe.mon.hp;
  const uint8_t shields = play ? dnPlay.shields : f.foe.shields;
  // what the fight began with, for the spoils' line
  if (!play && dnFightNoSeen != gDen.fightNo) {
    dnFightNoSeen = gDen.fightNo;
    for (uint8_t i = 0; i < DEN_TEAM; i++) dnLvlBefore[i] = gDen.team[i].c.level;
    dnDustBefore = gDen.dust;
  }
  int y = dnRunBar();
  if (dnStatsOpen && !play) { dnStatsSheet(f, y + 6, L.bot); return; }   // the sheet hides the fight
  // the stage: the foe large at the right, yours small at the left
  const int stageTop = y + 6, stageBot = stageTop + 218 - (DN_FOE_H - 96);   // the plate grew into it
  if (f.weather) {
    const char *wn = dnWxName(f.weather);
    const int pw = uiTextW(2, wn) + 20;
    advPill(L.x + L.w - pw, stageTop, pw, 26, dnWxColor(f.weather), UI_WHITE, wn, 2);
  }
  {
    Combatant foe = f.foe.mon;
    foe.hp = foeHp;
    const int fit = f.foe.boss ? 190 : 160;
    if (foeHp) dnSprite(1, foe, L.x + L.w - 120, stageBot - 6, fit, 220, false);
    Combatant me = f.team[active].mon;
    dnSprite(0, me, L.x + 58, stageBot - 6, 92, 116, myHp == 0);
    // the move on screen (fork_movefx.h), squeezed into the event if it is longer
    if (play && dnPlay.at < dnPlay.t.n) {
      const DenEvent &e = dnPlay.t.ev[dnPlay.at];
      if (!e.swapIn && !e.guard && !e.endTurn && !e.weatherHurt && !e.windup && !e.stunned) {
        const MoveFx fx = moveFxFor(e.log);
        const uint32_t step = dnPlayMs(), el = millis() - dnPlay.from;
        const int t = (int)(fx.dur > step ? el * fx.dur / step : el);
        const int youCy = stageBot - 6 - 46, foeCy = stageBot - 6 - fit * 45 / 100;
        FxStage S;
        S.acx = e.mine ? L.x + 58 : L.x + L.w - 120;   S.acy = e.mine ? youCy : foeCy;
        S.tcx = e.mine ? L.x + L.w - 120 : L.x + 58;   S.tcy = e.mine ? foeCy : youCy;
        S.afeet = S.tfeet = stageBot - 6;
        S.x0 = L.x; S.x1 = L.x + L.w; S.y0 = stageTop; S.y1 = stageBot;
        moveFxDraw(fx, t, S);
      }
    }
  }
  if (!play) dnIntent(f, L.x, stageTop + 4, 250);
  y = stageBot + 6;
  dnFoePlate(f, y, foeHp, shields);
  y += DN_FOE_H + 8;
  dnMyBar(f, active, myHp, y);
  y += 46 + 14;
  // the four moves, or the bench, or the turn playing
  const int gridTop = y + 6, gap = 14;
  const int cellH = 86, cellW = (L.w - gap) / 2;
  const int gridBot = gridTop + 2 * cellH + gap;
  const int actY = gridBot + 12, actH = 64;
  const int lastY = actY + actH + 10;
  if (play) {
    dnCard(L.x, gridTop - 6, L.w, gridBot - gridTop + 6);
    if (dnPlay.at < dnPlay.t.n) {
      char a[64], s[48];
      dnEventLine(dnPlay.f, dnPlay.t.ev[dnPlay.at], a, sizeof(a));
      dnEventSub(dnPlay.t.ev[dnPlay.at], s, sizeof(s));
      const int cy = gridTop + (gridBot - gridTop) / 2 - (s[0] ? 30 : 14);
      dnWrap(L.x + 16, cy, L.w - 32, 3, a, UI_INK, 2, 30, true);
      if (s[0]) dnTxtC(CX, cy + 64, 2, s, L.w - 32, UI_INK_SOFT);
    } else {
      const bool won = dnPlay.end == 1;
      dnTxtC(CX, gridTop + (gridBot - gridTop) / 2 - 16, 4, won ? FT(FS_DN_WON) : FT(FS_DN_LOST), L.w - 32,
             won ? UI_BAR_OK : UI_BAR_BAD);
    }
    dnHit(0, uiCanvasTop(), 466, uiCanvasBot() - uiCanvasTop(), DNH_PLAY);
  } else if (f.state == DEN_REPLACE) {
    dnBench(f, gridTop - 6, L.bot, true);
  } else if (dnSwapOpen) {
    dnBench(f, gridTop - 6, L.bot, false);
  } else {
    for (uint8_t i = 0; i < MOVE_SLOTS; i++) {
      const int x = L.x + (i % 2) * (cellW + gap), cy = gridTop + (i / 2) * (cellH + gap);
      dnMoveCell(f, i, x, cy, cellW, cellH, f.state == DEN_ON);
    }
    // GUARD, SWAP, STATS
    const int aw = (L.w - 2 * 10) / 3;
    char b[24];
    const DenMon &m = f.team[active];
    snprintf(b, sizeof(b), FT(FS_DN_LEFT_FMT), (unsigned)m.guards);
    dnButton(L.x, actY, aw, actH, C565(239, 231, 218), FT(FS_DN_GUARD), b, denCanGuard(f), DNH_GUARD);
    bool anySwap = false;
    for (uint8_t i = 0; i < DEN_TEAM; i++) if (denCanSwap(f, i)) anySwap = true;
    dnButton(L.x + aw + 10, actY, aw, actH, UI_WHITE, FT(FS_ADV_SWAP), nullptr, anySwap, DNH_SWAP);
    uint8_t changes = 0;
    for (uint8_t s = 0; s < SI_COUNT; s++) changes += (m.mon.stage[s] != 0) + (f.foe.mon.stage[s] != 0);
    snprintf(b, sizeof(b), FT(FS_DN_CHANGES_FMT), (unsigned)changes);
    dnButton(L.x + 2 * (aw + 10), actY, aw, actH, UI_WHITE, FT(FS_DN_STATS), changes ? b : nullptr, true, DNH_STATS);
    // the last turn, in a dashed box
    if (dnLast[0][0] && lastY + 30 < L.bot) {
      gfx->drawRoundRect(L.x, lastY, L.w, L.bot - lastY, 12, ADV_DEN_SOFT);
      dnWrap(L.x + 12, lastY + 8, L.w - 24, 2, dnLast[0], ADV_DEN_SOFT, 1, 20);
      if (dnLast[1][0] && lastY + 52 < L.bot) dnWrap(L.x + 12, lastY + 30, L.w - 24, 2, dnLast[1], ADV_DEN_SOFT, 1, 20);
    }
  }

}

static void dnFightTap(const DnHit &h) {
  if (h.id == DNH_PLAY) { dnPlaySkip(); return; }
  if (h.id == DNH_STATS) { dnStatsOpen = true; sfxPlay(SFX_TAP); return; }
  if (h.id == DNH_CLOSE) { dnStatsOpen = false; sfxPlay(SFX_TAP); return; }
  if (h.id == DNH_CHARM_SEL) { dnCharmSel = h.arg; sfxPlay(SFX_TAP); return; }
  if (h.id == DNH_SWAP) { dnSwapOpen = true; sfxPlay(SFX_TAP); return; }
  if (h.id == DNH_CANCEL) { dnSwapOpen = false; sfxPlay(SFX_TAP); return; }
  uint8_t kind, arg = h.arg;
  if (h.id == DNH_MOVE) kind = DEN_ACT_MOVE;
  else if (h.id == DNH_GUARD) kind = DEN_ACT_GUARD;
  else if (h.id == DNH_BENCH) kind = DEN_ACT_SWAP;
  else return;
  const DenFight before = gDen.fight;
  DenTurn t;
  if (!denRunAct(kind, arg, t)) { sfxPlay(SFX_DENY); return; }
  dnSwapOpen = false;
  sfxPlay(SFX_TAP);
  if (t.n) dnPlayBegin(before, t);
}

// --- the PICKER over a page ----------------------------------------------------------

struct DnRow { char a[40]; char b[48]; int16_t dex; uint8_t mv; bool on; };
#define DN_ROWS_MAX 16
// Who may take move `mv`: a member that knows it or cannot learn it is
// listed dim, saying which.
template <class F>
static void dnTeachRows(uint8_t mv, F &member, DnRow *rows, uint8_t &n) {
  const DenRun &r = gDen;
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    if (!r.team[i].present()) continue;
    bool knows = false;
    for (uint8_t s = 0; s < MOVE_SLOTS; s++) knows |= r.team[i].c.moves[s] == mv;
    member(i, denCanTeach(r, i, mv));
    if (knows) snprintf(rows[n - 1].b, sizeof(rows[n - 1].b), "%s", FT(FS_DN_KNOWS));
    else if (!denCanLearn(r.team[i], mv)) snprintf(rows[n - 1].b, sizeof(rows[n - 1].b), "%s", FT(FS_DN_CANT_LEARN));
  }
}

// The rows of the current step, and its title.
static uint8_t dnPickRows(DnRow *rows, const char **title) {
  const DenRun &r = gDen;
  uint8_t n = 0;
  *title = "";
  auto member = [&](uint8_t i, bool on) {
    const DenMember &t = r.team[i];
    DnRow &w = rows[n++];
    snprintf(w.a, sizeof(w.a), "%s", dnName(t.m.dex));
    snprintf(w.b, sizeof(w.b), FT(FS_DN_LV_FMT), (unsigned)t.c.level);
    w.dex = t.m.dex; w.mv = 0; w.on = on;
  };
  auto slots = [&](uint8_t who, uint8_t newMv) {
    const DenMember &t = r.team[who];
    for (uint8_t s = 0; s < MOVE_SLOTS; s++) {
      DnRow &w = rows[n++];
      const uint8_t mv = t.c.moves[s];
      snprintf(w.a, sizeof(w.a), "%s", mv ? moveName(mv) : FT(FS_DN_EMPTY));
      w.b[0] = 0;
      w.dex = 0; w.mv = mv; w.on = true;
      (void)newMv;
    }
  };
  switch (dnPk) {
    case DNP_CARD_MOVE_WHO: {
      *title = FT(FS_DN_FOR_WHO);
      dnTeachRows((uint8_t)r.card[dnPkA].id, member, rows, n);
      break;
    }
    case DNP_CARD_MOVE_SLOT: *title = FT(FS_DN_SLOT); slots(dnPkB, 0); break;
    case DNP_CARD_RECRUIT_WHO:
      *title = FT(FS_DN_REPLACE_WHO);
      for (uint8_t i = 0; i < DEN_TEAM; i++) if (r.team[i].present()) member(i, i != 0 || true);
      break;
    case DNP_WARE_WHO:
      *title = FT(FS_DN_FOR_WHOM);
      if (r.ware[dnPkA].kind == DW_DISC) dnTeachRows((uint8_t)r.ware[dnPkA].id, member, rows, n);
      else
        for (uint8_t i = 0; i < DEN_TEAM; i++)
          if (r.team[i].present()) member(i, denWareUsable(r, dnPkA, i, 0));
      break;
    case DNP_WARE_SLOT:
      *title = FT(FS_DN_SLOT);
      slots(dnPkB, 0);
      for (uint8_t s = 0; s < n; s++) rows[s].on = denWareUsable(r, dnPkA, dnPkB, s);
      break;
    case DNP_EVO_WHO:
      *title = FT(FS_DN_EVOLVE);
      for (uint8_t i = 0; i < DEN_TEAM; i++) if (r.team[i].present()) member(i, denCanEvolve(r.team[i]));
      break;
    case DNP_EVO_OPT: {
      *title = FT(FS_DN_INTO);
      int16_t to[DEN_EVO_MAX];
      const uint8_t k = denEvoOptions(r.team[dnPkB].m.dex, to, DEN_EVO_MAX);
      for (uint8_t i = 0; i < k && n < DN_ROWS_MAX; i++) {
        DnRow &w = rows[n++];
        snprintf(w.a, sizeof(w.a), "%s", dnName(to[i]));
        w.b[0] = 0; w.dex = to[i]; w.mv = 0; w.on = true;
      }
      break;
    }
    case DNP_TUTOR_WHO:
      *title = FT(FS_DN_TUTOR);
      for (uint8_t i = 0; i < DEN_TEAM; i++)
        if (r.team[i].present()) member(i, denTutorOptions(r.team[i], nullptr, 0) > 0);
      break;
    case DNP_TUTOR_OPT: {
      *title = FT(FS_DN_WHICH_MOVE);
      uint8_t mv[DEN_TUTOR_MAX];
      const uint8_t k = denTutorOptions(r.team[dnPkB], mv, DEN_TUTOR_MAX);
      for (uint8_t i = 0; i < k && n < DN_ROWS_MAX; i++) {
        DnRow &w = rows[n++];
        snprintf(w.a, sizeof(w.a), "%s", moveName(mv[i]));
        w.b[0] = 0; w.dex = 0; w.mv = mv[i]; w.on = true;
      }
      break;
    }
    case DNP_TUTOR_SLOT: *title = FT(FS_DN_SLOT); slots(dnPkB, 0); break;
    case DNP_BATHE:
      *title = FT(FS_DN_WHICH_CHARM);
      for (uint8_t i = 0; i < denCharmCount(r) && n < DN_ROWS_MAX; i++) {
        DnRow &w = rows[n++];
        const uint8_t id = r.charms[i];
        snprintf(w.a, sizeof(w.a), "%s", id < DEN_CHARM_COUNT ? DEN_CHARMS[id].name : "?");
        if (id < DEN_CHARM_COUNT) dnFxText(DEN_CHARMS[id].fx, DEN_CHARMS[id].param, w.b, sizeof(w.b));
        else w.b[0] = 0;
        w.dex = 0; w.mv = 0; w.on = true;
      }
      break;
    default: break;
  }
  return n;
}
static void dnPicker() {
  const AdvLayout L = advLayout();
  DnRow rows[DN_ROWS_MAX];
  const char *title;
  const uint8_t n = dnPickRows(rows, &title);
  const int top = L.top + DN_BAR_H + 8, bot = L.bot;
  dnCard(L.x, top, L.w, bot - top);
  dnTxtC(CX, top + 14, 3, title, L.w - 24, UI_INK);
  const int cancelH = 56, y0 = top + 52;
  const bool two = n > 6;
  const int cols = two ? 2 : 1, perCol = (n + cols - 1) / cols;
  int rowH = perCol ? (bot - cancelH - 20 - y0) / perCol : 70;
  if (rowH > 84) rowH = 84;
  const int cw = (L.w - 24 - (cols - 1) * 8) / cols;
  for (uint8_t i = 0; i < n; i++) {
    const int c = i / perCol, k = i % perCol;
    const int x = L.x + 12 + c * (cw + 8), y = y0 + k * rowH, h = rowH - 8;
    const DnRow &w = rows[i];
    if (w.mv && !w.dex && w.on) {
      uiChunkyBox(x, y, cw, h - UI_CHUNK_SHADOW, 12, typeColor(MOVE_TBL[w.mv].type), false);
      const uint16_t fg = typeColorIsLight(MOVE_TBL[w.mv].type) ? UI_INK : UI_WHITE;
      dnTxt(x + 12, y + (h - UI_CHUNK_SHADOW - 16) / 2, dnFit(2, w.a, cw - 24), w.a, fg);
    } else {
      uiBoxDrawL(x, y, cw, h, 12, w.on ? UI_BG_DAY : UI_TRACK, w.on ? UI_INK : UI_INK_SOFT);
      int tx = x + 12;
      if (w.dex) { dnThumb(w.dex, x + 8 + (h - 12) / 2, y + h / 2, h - 12); tx = x + h + 4; }
      const uint16_t fg = w.on ? UI_INK : UI_INK_SOFT;
      if (w.b[0] && h >= 50) {
        dnTxt(tx, y + 8, dnFit(2, w.a, x + cw - 10 - tx), w.a, fg);
        dnTxt(tx, y + h - 26, dnFit(2, w.b, x + cw - 10 - tx), w.b, UI_INK_SOFT);
      } else {
        dnTxt(tx, y + (h - 16) / 2, dnFit(2, w.a, x + cw - 10 - tx), w.a, fg);
      }
    }
    dnHit(x, y, cw, h, DNH_ROW, i, w.on);
  }
  dnButton(L.x + 60, bot - cancelH - 10, L.w - 120, cancelH, UI_WHITE, FT(FS_DN_CANCEL), nullptr, true, DNH_CANCEL);
}

static void dnPickClose() { dnPk = DNP_NONE; dnPkSteal = false; }
static void dnOutcomeSay(const DenOutcome &o);

// A row picked: the next step, or the thing itself.
static void dnPickTap(uint8_t row) {
  DenRun &r = gDen;
  bool ok = true, done = true;
  switch (dnPk) {
    case DNP_CARD_MOVE_WHO: {
      uint8_t who = 0, k = 0;
      for (uint8_t i = 0; i < DEN_TEAM; i++) if (r.team[i].present()) { if (k++ == row) { who = i; break; } }
      dnPkB = who;
      // an empty slot takes it at once; otherwise choose which move goes
      int8_t empty = -1;
      for (uint8_t s = 0; s < MOVE_SLOTS; s++) if (!r.team[who].c.moves[s]) { empty = (int8_t)s; break; }
      if (empty >= 0) ok = denTake(dnPkA, who, (uint8_t)empty);
      else { dnPk = DNP_CARD_MOVE_SLOT; done = false; }
      break;
    }
    case DNP_CARD_MOVE_SLOT: ok = denTake(dnPkA, dnPkB, row); break;
    case DNP_CARD_RECRUIT_WHO: {
      uint8_t who = 0, k = 0;
      for (uint8_t i = 0; i < DEN_TEAM; i++) if (r.team[i].present()) { if (k++ == row) { who = i; break; } }
      ok = denTake(dnPkA, who);
      break;
    }
    case DNP_WARE_WHO: {
      uint8_t who = 0, k = 0;
      for (uint8_t i = 0; i < DEN_TEAM; i++) if (r.team[i].present()) { if (k++ == row) { who = i; break; } }
      dnPkB = who;
      if (r.ware[dnPkA].kind == DW_DISC) {
        int8_t empty = -1;
        for (uint8_t s = 0; s < MOVE_SLOTS; s++) if (!r.team[who].c.moves[s]) { empty = (int8_t)s; break; }
        if (empty < 0) { dnPk = DNP_WARE_SLOT; done = false; break; }
        ok = dnPkSteal ? denSteal(dnPkA, who, (uint8_t)empty) : denBuy(dnPkA, who, (uint8_t)empty);
      } else {
        ok = dnPkSteal ? denSteal(dnPkA, who) : denBuy(dnPkA, who);
      }
      break;
    }
    case DNP_WARE_SLOT: ok = dnPkSteal ? denSteal(dnPkA, dnPkB, row) : denBuy(dnPkA, dnPkB, row); break;
    case DNP_EVO_WHO: {
      uint8_t who = 0, k = 0;
      for (uint8_t i = 0; i < DEN_TEAM; i++) if (r.team[i].present()) { if (k++ == row) { who = i; break; } }
      dnPkB = who;
      if (denEvoOptions(r.team[who].m.dex, nullptr, 0) > 1) { dnPk = DNP_EVO_OPT; done = false; break; }
      ok = denCamp(DEN_CAMP_EVOLVE, who, 0);
      break;
    }
    case DNP_EVO_OPT: ok = denCamp(DEN_CAMP_EVOLVE, dnPkB, row); break;
    case DNP_TUTOR_WHO: {
      uint8_t who = 0, k = 0;
      for (uint8_t i = 0; i < DEN_TEAM; i++) if (r.team[i].present()) { if (k++ == row) { who = i; break; } }
      dnPkB = who;
      dnPk = DNP_TUTOR_OPT;
      done = false;
      break;
    }
    case DNP_TUTOR_OPT: {
      dnPkC = row;
      int8_t empty = -1;
      for (uint8_t s = 0; s < MOVE_SLOTS; s++) if (!r.team[dnPkB].c.moves[s]) { empty = (int8_t)s; break; }
      if (empty >= 0) ok = denCamp(DEN_CAMP_TUTOR, dnPkB, dnPkC, (uint8_t)empty);
      else { dnPk = DNP_TUTOR_SLOT; done = false; }
      break;
    }
    case DNP_TUTOR_SLOT: ok = denCamp(DEN_CAMP_TUTOR, dnPkB, dnPkC, row); break;
    case DNP_BATHE: {
      DenOutcome o;
      ok = denChoose(dnPkA, row, &o);
      if (ok) dnOutcomeSay(o);
      break;
    }
    default: break;
  }
  sfxPlay(ok ? SFX_TAP : SFX_DENY);
  if (done || !ok) dnPickClose();
  if (ok && done) dnCardSel = -1;
}

// --- SPOILS: one of three ------------------------------------------------------------

// A card's three lines: the kind, the name, what it does.
// Each buffer comes with its own size: one size shared by all three wrote
// past the 32-byte kind, which the phone's release build stops the app for.
static void dnCardText(const DenCard &c, char *kind, size_t kn, char *name, size_t nn,
                       char *desc, size_t dn, bool *rare) {
  const DenRun &r = gDen;
  *rare = false;
  kind[0] = name[0] = desc[0] = 0;
  switch (c.kind) {
    case DC_RECRUIT:
      snprintf(kind, kn, "%s", FT(FS_DN_RECRUIT));
      snprintf(name, nn, FT(FS_DN_JOINS_FMT), dnName((int16_t)c.id), (unsigned)denRecruitLevel(r));
      if (c.id && c.id <= DEX_COUNT) {
        const DexEntry &d = DEX_TBL[c.id];
        if (dnType2(d.type1, d.type2)) snprintf(desc, dn, "%s / %s", typeName(d.type1), typeName(d.type2));
        else snprintf(desc, dn, "%s", typeName(d.type1));
      }
      break;
    case DC_MOVE: {
      snprintf(kind, kn, "%s", FT(FS_DN_NEWMOVE));
      snprintf(name, nn, "%s", moveName((uint8_t)c.id));
      const MoveEntry &m = MOVE_TBL[c.id < MOVE_COUNT ? c.id : 0];
      if (m.cat == MC_STATUS) snprintf(desc, dn, "%s  %s", typeName(m.type), T(S_MOVE_STATUS));
      else {
        char p[16];
        snprintf(p, sizeof(p), T(S_MOVE_PWR), m.power);
        snprintf(desc, dn, "%s  %s", typeName(m.type), p);
      }
      break;
    }
    case DC_CHARM:
      snprintf(kind, kn, "%s", FT(FS_DN_CHARM));
      if (c.id < DEN_CHARM_COUNT) {
        snprintf(name, nn, "%s", DEN_CHARMS[c.id].name);
        dnFxText(DEN_CHARMS[c.id].fx, DEN_CHARMS[c.id].param, desc, dn);
        *rare = DEN_CHARMS[c.id].rare;
      }
      break;
    default: break;
  }
}
// The colour each kind of card wears.
static uint16_t dnCardColor(uint8_t kind) {
  return kind == DC_RECRUIT ? C565(73, 214, 200) : kind == DC_MOVE ? C565(242, 194, 48) : C565(181, 156, 255);
}

static void renderDenSpoils() {
  const AdvLayout L = advLayout();
  const DenRun &r = gDen;
  int y = dnRunBar() + 12;
  // what the fight changed: levels and dust
  dnTxtC(CX, y, 3, FT(FS_DN_WON), L.w, UI_WHITE);
  y += 32;
  char b[96] = "";
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    const DenMember &t = r.team[i];
    if (!t.present() || !dnLvlBefore[i] || t.c.level == dnLvlBefore[i]) continue;
    char one[32];
    snprintf(one, sizeof(one), "%s%s %u>%u", b[0] ? "  " : "", dnName(t.m.dex), (unsigned)dnLvlBefore[i], (unsigned)t.c.level);
    if (strlen(b) + strlen(one) < sizeof(b) - 16) strcat(b, one);
  }
  if (r.dust > dnDustBefore) {
    char one[24];
    snprintf(one, sizeof(one), "%s", b[0] ? "  " : "");
    strcat(b, one);
    snprintf(one, sizeof(one), FT(FS_DN_PLUS_DUST_FMT), (unsigned)(r.dust - dnDustBefore));
    if (strlen(b) + strlen(one) < sizeof(b)) strcat(b, one);
  }
  if (b[0]) dnTxtC(CX, y, 2, b, L.w, ADV_DEN_SOFT);
  y += 30;
  dnTxt(L.x + 4, y, 2, FT(FS_DN_TAKE_ONE), UI_WHITE);
  y += 28;
  const int takeH = 88, takeY = L.bot - takeH;
  const int rowH = 62, rowY = takeY - 12 - rowH;
  const int gap = 12, ch = (rowY - 14 - y - 2 * gap) / DEN_CARDS;
  for (uint8_t i = 0; i < DEN_CARDS; i++) {
    const DenCard &c = r.card[i];
    const int cy = y + i * (ch + gap);
    dnCard(L.x, cy, L.w, ch, UI_WHITE, dnCardSel == (int8_t)i);
    dnHit(L.x, cy, L.w, ch, DNH_CARD, i, c.kind != DC_NONE);
    if (c.kind == DC_NONE) continue;
    char kind[32], name[48], desc[64];
    bool rare;
    dnCardText(c, kind, sizeof(kind), name, sizeof(name), desc, sizeof(desc), &rare);
    // a colour band at the left with the kind's mark
    const int band = 86;
    gfx->fillRoundRect(L.x + 3, cy + 3, band, ch - UI_CHUNK_SHADOW - 6, 13, dnCardColor(c.kind));
    if (c.kind == DC_RECRUIT) dnThumb((int16_t)c.id, L.x + 3 + band / 2, cy + (ch - UI_CHUNK_SHADOW) / 2, band - 16);
    else if (c.kind == DC_MOVE && c.id < MOVE_COUNT) {
      const uint8_t ty = MOVE_TBL[c.id].type;
      if (!forkDrawIcon(dnTmIcon((uint8_t)c.id), L.x + 3 + band / 2, cy + (ch - UI_CHUNK_SHADOW) / 2, 64)) {
        gfx->fillCircle(L.x + 3 + band / 2, cy + (ch - UI_CHUNK_SHADOW) / 2, 22, typeColor(ty));
        gfx->drawCircle(L.x + 3 + band / 2, cy + (ch - UI_CHUNK_SHADOW) / 2, 22, UI_INK);
      }
    } else {
      gfx->fillCircle(L.x + 3 + band / 2, cy + (ch - UI_CHUNK_SHADOW) / 2, 26, UI_WHITE);
      gfx->drawCircle(L.x + 3 + band / 2, cy + (ch - UI_CHUNK_SHADOW) / 2, 26, UI_INK);
      if (!forkDrawIcon(dnCharmIcon((uint8_t)c.id), L.x + 3 + band / 2, cy + (ch - UI_CHUNK_SHADOW) / 2, 44))
        dnDustIcon(L.x + 3 + band / 2, cy + (ch - UI_CHUNK_SHADOW) / 2, 20);
    }
    const int tx = L.x + band + 16, tw = L.x + L.w - 14 - tx;
    int kx = tx;
    kx += dnTag(kx, cy + 8, kind, UI_INK, UI_WHITE, 2) + 6;
    if (rare) dnTag(kx, cy + 8, FT(FS_DN_RARE), UI_BAR_WARN, UI_INK, 2);
    // A recruit that will never evolve says so beside RECRUIT: size 2 where it
    // fits the card, else size 1 (a long translation must not run off it).
    if (c.kind == DC_RECRUIT && denEvoDeadEnd((int16_t)c.id)) {
      const char *ne = FT(FS_DN_NO_EVO);
      dnTag(kx, cy + 8, ne, UI_INK_SOFT, UI_WHITE, kx + uiTextW(2, ne) + 16 <= tx + tw ? 2 : 1);
    }
    dnTxt(tx, cy + 38, dnFit(3, name, tw), name, UI_INK);
    dnWrap(tx, cy + 68, tw, 2, desc, UI_INK_SOFT, ch - 66 - 10 >= 40 ? 2 : 1, 20);
  }
  // REROLL and SKIP
  const int hw = (L.w - 12) / 2;
  char rr[24];
  const uint16_t cost = r.freeRerolls ? 0 : denRerollCost(r);
  if (cost) snprintf(rr, sizeof(rr), FT(FS_DN_DUST_FMT), (unsigned)cost);
  else snprintf(rr, sizeof(rr), "%s", FT(FS_DN_FREE));
  dnButton(L.x, rowY, hw, rowH, UI_WHITE, FT(FS_DN_REROLL), rr, r.dust >= cost, DNH_REROLL);
  char sk[24];
  snprintf(sk, sizeof(sk), FT(FS_DN_PLUS_DUST_FMT), (unsigned)denDustFor(r, DEN_SKIP_DUST));
  dnButton(L.x + hw + 12, rowY, hw, rowH, UI_WHITE, FT(FS_DN_SKIP), sk, true, DNH_SKIP);
  char tk[48];
  const bool on = dnCardSel >= 0 && r.card[dnCardSel].kind != DC_NONE;
  if (on) {
    const DenCard &c = r.card[dnCardSel];
    const char *what = c.kind == DC_RECRUIT ? dnName((int16_t)c.id) : c.kind == DC_MOVE ? moveName((uint8_t)c.id)
                     : c.id < DEN_CHARM_COUNT ? DEN_CHARMS[c.id].name : "?";
    snprintf(tk, sizeof(tk), FT(FS_DN_TAKE_FMT), what);
  } else {
    snprintf(tk, sizeof(tk), FT(FS_DN_TAKE_FMT), "...");
  }
  dnButton(L.x, takeY, L.w, takeH, UI_BAR_OK, tk, nullptr, on, DNH_TAKE);
}

static void dnSpoilsTap(const DnHit &h) {
  DenRun &r = gDen;
  switch (h.id) {
    case DNH_CARD: dnCardSel = (int8_t)h.arg; sfxPlay(SFX_TAP); return;
    case DNH_REROLL: sfxPlay(denReroll() ? SFX_TAP : SFX_DENY); dnCardSel = -1; return;
    case DNH_SKIP: sfxPlay(denSkip() ? SFX_TAP : SFX_DENY); dnCardSel = -1; return;
    case DNH_TAKE: {
      if (dnCardSel < 0) return;
      const DenCard &c = r.card[dnCardSel];
      dnPkA = (uint8_t)dnCardSel;
      if (c.kind == DC_MOVE) { dnPk = DNP_CARD_MOVE_WHO; sfxPlay(SFX_TAP); return; }
      if (c.kind == DC_RECRUIT && denTeamCount(r) >= DEN_TEAM) { dnPk = DNP_CARD_RECRUIT_WHO; sfxPlay(SFX_TAP); return; }
      const bool ok = denTake(dnPkA, c.kind == DC_RECRUIT ? denTeamCount(r) : 0);
      sfxPlay(ok ? SFX_TAP : SFX_DENY);
      if (ok) dnCardSel = -1;
      return;
    }
    default: return;
  }
}

// --- CAMP ------------------------------------------------------------------------

static void renderDenCamp() {
  const AdvLayout L = advLayout();
  const DenRun &r = gDen;
  int y = dnRunBar() + 12;
  dnTxtC(CX, y, 3, FT(FS_DN_N_CAMP), L.w, UI_WHITE);
  dnTxtC(CX, y + 32, 2, FT(FS_DN_CAMP_SUB), L.w, ADV_DEN_SOFT);
  y += 64;
  const int stripH = 78, stripY = L.bot - stripH;
  const int gap = 12, h = (stripY - 16 - y - 3 * gap) / 4;
  bool canEvo = false, canTutor = false;
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    if (!r.team[i].present()) continue;
    canEvo |= denCanEvolve(r.team[i]);
    canTutor |= denTutorOptions(r.team[i], nullptr, 0) > 0;
  }
  uint16_t restPct = denRestPct(r);
  const uint16_t campFx = denFxSum(r.charms, denCharmCount(r), r.trait, FX_CAMP);
  if (campFx > restPct) restPct = campFx;
  for (uint8_t k = 0; k < 4; k++) {
    const int cy = y + k * (h + gap);
    char d[64];
    const char *t = "";
    bool on = true;
    uint16_t col = UI_WHITE;
    switch (k) {
      case DEN_CAMP_REST: t = FT(FS_DN_REST); snprintf(d, sizeof(d), FT(FS_DN_REST_FMT), (unsigned)restPct); col = C565(255, 225, 216); break;
      case DEN_CAMP_EVOLVE: t = FT(FS_DN_EVOLVE); snprintf(d, sizeof(d), "%s", canEvo ? FT(FS_DN_EVOLVE_D) : FT(FS_DN_EVOLVE_NO)); on = canEvo; col = C565(220, 230, 255); break;
      case DEN_CAMP_TUTOR: t = FT(FS_DN_TUTOR); snprintf(d, sizeof(d), "%s", FT(FS_DN_TUTOR_D)); on = canTutor; col = C565(255, 243, 200); break;
      default: t = FT(FS_DN_DIG); snprintf(d, sizeof(d), FT(FS_DN_DIG_FMT), (unsigned)denDustFor(r, DEN_DIG_DUST + 10 * r.layer)); col = C565(232, 222, 255); break;
    }
    if (on) dnCard(L.x, cy, L.w, h, col);
    else uiBoxDrawL(L.x, cy, L.w, h - UI_CHUNK_SHADOW, 16, UI_TRACK, UI_INK_SOFT);
    dnTxt(L.x + 18, cy + 12, 3, t, on ? UI_INK : UI_INK_SOFT);
    dnWrap(L.x + 18, cy + 44, L.w - 36, 2, d, on ? UI_INK : UI_INK_SOFT, h - 44 - 12 >= 40 ? 2 : 1, 20);
    dnHit(L.x, cy, L.w, h, DNH_CAMP, k, on);
  }
  dnTeamStrip(stripY, stripH);
}

static void dnCampTap(const DnHit &h) {
  if (h.id != DNH_CAMP) return;
  switch (h.arg) {
    case DEN_CAMP_REST: sfxPlay(denCamp(DEN_CAMP_REST) ? SFX_TAP : SFX_DENY); return;
    case DEN_CAMP_DIG:  sfxPlay(denCamp(DEN_CAMP_DIG) ? SFX_TAP : SFX_DENY); return;
    case DEN_CAMP_EVOLVE: dnPk = DNP_EVO_WHO; sfxPlay(SFX_TAP); return;
    case DEN_CAMP_TUTOR:  dnPk = DNP_TUTOR_WHO; sfxPlay(SFX_TAP); return;
  }
}

// --- MART ------------------------------------------------------------------------

static void dnWareText(const DenWare &w, char *d, size_t n) {
  d[0] = 0;
  if (w.hidden) { snprintf(d, n, "%s", FT(FS_DN_W_MYSTERY)); return; }
  switch (w.kind) {
    case DW_CHARM: if (w.id < DEN_CHARM_COUNT) dnFxText(DEN_CHARMS[w.id].fx, DEN_CHARMS[w.id].param, d, n); break;
    case DW_HERB:  snprintf(d, n, "%s", FT(FS_DN_W_HERB)); break;
    case DW_DISC:  snprintf(d, n, FT(FS_DN_W_DISC_FMT), w.id < MOVE_COUNT ? typeName(MOVE_TBL[w.id].type) : "?"); break;
    case DW_CANDY: snprintf(d, n, FT(FS_DN_W_CANDY_FMT), (unsigned)DEN_CANDY_LVLS); break;
    case DW_POTION: snprintf(d, n, FT(FS_DN_W_POTION_FMT), (unsigned)DEN_POTION_PCT); break;
    default: break;
  }
}
// A ware could go to someone (or to nobody in particular): what a row asks.
static bool dnWareAny(const DenRun &r, uint8_t i) {
  for (uint8_t who = 0; who < DEN_TEAM; who++) {
    if (!r.team[who].present()) continue;
    for (uint8_t s = 0; s < MOVE_SLOTS; s++) if (denWareUsable(r, i, who, s)) return true;
  }
  return false;
}

static void renderDenMart() {
  const AdvLayout L = advLayout();
  const DenRun &r = gDen;
  int y = dnRunBar() + 10;
  dnThumb(DEN_KECLEON, L.x + 30, y + 30, 56);
  dnTxt(L.x + 70, y + 4, 3, FT(FS_DN_MART), UI_WHITE);
  dnTxt(L.x + 70, y + 34, dnFit(2, dnStealOn ? FT(FS_DN_STEAL_ON) : FT(FS_DN_MART_SAY), L.w - 74),
        dnStealOn ? FT(FS_DN_STEAL_ON) : FT(FS_DN_MART_SAY), dnStealOn ? UI_BAR_WARN : ADV_DEN_SOFT);
  y += 66;
  const int btnH = 70, btnY = L.bot - btnH;
  const int gap = 8, h = (btnY - 12 - y - (DEN_WARES - 1) * gap) / DEN_WARES;
  for (uint8_t i = 0; i < DEN_WARES; i++) {
    const DenWare &w = r.ware[i];
    const int wy = y + i * (h + gap);
    if (w.kind == DW_NONE) continue;
    const uint16_t cost = denWareCost(r, i);
    const bool usable = dnWareAny(r, i);
    const bool on = !w.sold && usable && (dnStealOn || r.dust >= cost);
    if (on) dnCard(L.x, wy, L.w, h, dnStealOn ? C565(255, 236, 200) : UI_WHITE);
    else uiBoxDrawL(L.x, wy, L.w, h - UI_CHUNK_SHADOW, 14, UI_TRACK, UI_INK_SOFT);
    const uint16_t fg = on ? UI_INK : UI_INK_SOFT;
    // the price at the right, or SOLD
    char p[16];
    if (w.sold) snprintf(p, sizeof(p), "%s", FT(FS_DN_SOLD));
    else snprintf(p, sizeof(p), "%u", (unsigned)cost);
    const int pw = uiTextW(3, p);
    dnTxt(L.x + L.w - 16 - pw, wy + (h - UI_CHUNK_SHADOW - 24) / 2, 3, p, fg);
    if (!w.sold) dnDustIcon(L.x + L.w - 30 - pw, wy + (h - UI_CHUNK_SHADOW) / 2, 9);
    const int ib = h - UI_CHUNK_SHADOW - 16 > 44 ? 44 : h - UI_CHUNK_SHADOW - 16;
    const bool icon = ib >= 24 && forkDrawIcon(dnWareIcon(w), L.x + 14 + ib / 2, wy + (h - UI_CHUNK_SHADOW) / 2, ib);
    const int tx = L.x + 16 + (icon ? ib + 8 : 0), tw = L.x + L.w - 46 - pw - tx;
    const char *nm = denWareName(w);
    dnTxt(tx, wy + 8, dnFit(2, nm, tw), nm, fg);
    char d[64];
    dnWareText(w, d, sizeof(d));
    dnWrap(tx, wy + 30, tw, 2, d, UI_INK_SOFT, (h - UI_CHUNK_SHADOW - 30 - 4) / 18 > 1 ? 2 : 1, 18);
    dnHit(L.x, wy, L.w, h, DNH_WARE, i, on);
  }
  const int hw = (L.w - 12) / 2;
  dnButton(L.x, btnY, hw, btnH, dnStealOn ? UI_BAR_BAD : UI_WHITE, dnStealOn ? FT(FS_DN_CANCEL) : FT(FS_DN_STEAL),
           dnStealOn ? nullptr : FT(FS_DN_STEAL_D), true, DNH_STEAL);
  dnButton(L.x + hw + 12, btnY, hw, btnH, UI_PHONE_NAVY, FT(FS_DN_LEAVE), nullptr, true, DNH_LEAVE);
}

static void dnMartTap(const DnHit &h) {
  DenRun &r = gDen;
  switch (h.id) {
    case DNH_STEAL: dnStealOn = !dnStealOn; sfxPlay(SFX_TAP); return;
    case DNH_LEAVE: dnStealOn = false; sfxPlay(denLeave() ? SFX_TAP : SFX_DENY); return;
    case DNH_WARE: {
      const DenWare &w = r.ware[h.arg];
      dnPkA = h.arg;
      dnPkSteal = dnStealOn;
      if (w.kind == DW_DISC || w.kind == DW_CANDY || w.kind == DW_POTION) { dnPk = DNP_WARE_WHO; sfxPlay(SFX_TAP); return; }
      const bool ok = dnStealOn ? denSteal(h.arg) : denBuy(h.arg);
      sfxPlay(ok ? SFX_TAP : SFX_DENY);
      dnPkSteal = false;
      return;
    }
    default: return;
  }
}

// --- EVENT -----------------------------------------------------------------------

static void dnOutcomeSay(const DenOutcome &o) {
  if (o.got && o.got < DEN_CHARM_COUNT) dnSay(FT(FS_DN_OUT_GOT_FMT), DEN_CHARMS[o.got].name);
  else if (o.lost && o.lost < DEN_CHARM_COUNT) dnSay(FT(FS_DN_OUT_LOST_FMT), DEN_CHARMS[o.lost].name);
  else if (o.dust) dnSay(FT(FS_DN_OUT_DUST_FMT), (long)o.dust);
  else if (o.hurt) dnSay("%s", FT(FS_DN_OUT_HURT));
  else if (!o.fight) dnSay("%s", FT(FS_DN_OUT_CALM));
}

static void renderDenEvent() {
  const AdvLayout L = advLayout();
  const DenRun &r = gDen;
  int y = dnRunBar() + 10;
  const DenStory &s = DEN_STORIES[r.story < DEN_STORY_COUNT ? r.story : 0];
  // the story: who is in it, its title and its words
  const int head = 96;
  dnCard(L.x, y, L.w, head + 120);
  gfx->fillRoundRect(L.x + 12, y + 12, head - 12, head - 12, 14, ADV_DEN_WALL2);
  if (s.dex) dnThumb(s.dex, L.x + 6 + head / 2, y + 6 + head / 2, head - 24);
  else {   // a place, not a creature: a pool with its steam
    const int cx = L.x + 6 + head / 2, cy = y + 6 + head / 2;
    gfx->fillRoundRect(cx - 32, cy + 6, 64, 22, 11, ADV_DEN_TEAL);
    for (int k = -1; k <= 1; k++)
      for (int t = 0; t < 22; t++) {
        const int sx = cx + k * 14 + (t % 8 < 4 ? t % 4 : 4 - t % 4) - 2;
        gfx->fillRect(sx, cy + 4 - t, 3, 1, UI_WHITE);
      }
  }
  dnTag(L.x + head + 10, y + 14, FT(FS_DN_N_EVENT), C565(122, 69, 184), UI_WHITE, 1);
  dnWrap(L.x + head + 10, y + 36, L.w - head - 24, 3, FT(s.title), UI_INK, 2, 28);
  dnWrap(L.x + 16, y + head + 8, L.w - 32, 2, FT(s.body), UI_INK_SOFT, 5, 20);
  y += head + 120 + 12;
  const int gap = 10, oh = s.options ? (L.bot - y - (s.options - 1) * gap) / s.options : 0;
  const int h = oh > 112 ? 112 : oh;
  static const uint16_t TAGC[DT_TAGS] = { C565(227, 53, 13), C565(232, 162, 60), C565(47, 168, 90), C565(122, 69, 184) };
  for (uint8_t i = 0; i < s.options; i++) {
    const DenOption &o = s.opt[i];
    const int oy = y + i * (h + gap);
    const bool open = denOptionOpen(r, i);
    char lab[64], desc[128];
    denOptionText(r, i, lab, sizeof(lab), desc, sizeof(desc));
    if (open) dnCard(L.x, oy, L.w, h);
    else uiBoxDrawL(L.x, oy, L.w, h - UI_CHUNK_SHADOW, 14, UI_TRACK, UI_INK_SOFT);
    const char *tg = denTagWord(o.tag);
    const int tw = uiTextW(2, tg) + 16;
    advPill(L.x + L.w - 14 - tw, oy + 6, tw, 24, o.tag < DT_TAGS ? TAGC[o.tag] : UI_INK, UI_WHITE, tg, 2);
    dnTxt(L.x + 16, oy + 8, dnFit(2, lab, L.w - 50 - tw), lab, open ? UI_INK : UI_INK_SOFT);
    dnWrap(L.x + 16, oy + 32, L.w - 32, 2, desc, UI_INK_SOFT, (h - 32 - 10) / 20 > 0 ? (h - 32 - 10) / 20 : 1, 20);
    dnHit(L.x, oy, L.w, h, DNH_OPTION, i, open);
  }
}

static void dnEventTap(const DnHit &h) {
  if (h.id != DNH_OPTION) return;
  const DenRun &r = gDen;
  const DenStory &s = DEN_STORIES[r.story < DEN_STORY_COUNT ? r.story : 0];
  const DenOption &o = s.opt[h.arg];
  if (o.outcome == EO_BATHE && !o.param && denCharmCount(r)) {   // the bath takes a charm: which?
    dnPkA = h.arg;
    dnPk = DNP_BATHE;
    sfxPlay(SFX_TAP);
    return;
  }
  DenOutcome out;
  const bool ok = denChoose(h.arg, 0, &out);
  sfxPlay(ok ? SFX_TAP : SFX_DENY);
  if (ok) dnOutcomeSay(out);
}

// --- OVER: keep one ------------------------------------------------------------------

// Banks team member `pick` (DEN_KEEP_NONE: nobody) at its run level with its
// moves, THEN ends the run, so a cut between the two repeats nothing and
// loses nothing. The serial console's DEN RUN KEEP asks this too.
bool denKeepAndFinish(uint8_t pick) {
  if (gDen.phase != DR_OVER) return false;
  if (pick != DEN_KEEP_NONE) {
    if (pick >= DEN_TEAM || !gDen.team[pick].present()) return false;
    const DenMember &t = gDen.team[pick];
    if (!storeCaughtMon(caughtPartyMon(t.m.dex, t.c.level, t.m.iv, t.m.shiny, t.c.moves))) return false;
  }
  return denFinish();
}

static void renderDenOver() {
  const AdvLayout L = advLayout();
  const DenRun &r = gDen;
  int y = L.top + 8;
  dnTxtC(CX, y, 4, r.won ? FT(FS_DN_CLEARED) : FT(FS_DN_OVER), L.w, r.won ? C565(255, 216, 77) : UI_WHITE);
  y += 44;
  char b[64];
  snprintf(b, sizeof(b), FT(FS_DN_DEPTH_FMT), (unsigned)denDepth(r), (unsigned)r.alphas, (unsigned)r.bosses);
  dnTxtC(CX, y, 2, b, L.w, ADV_DEN_SOFT);
  y += 28;
  const uint32_t xp = r.runNo ? denRunXp(denSummary(r)) : 0;
  if (xp) {
    snprintf(b, sizeof(b), FT(FS_DN_XP_GAIN_FMT), (unsigned long)xp);
    dnTxtC(CX, y, 3, b, L.w, C565(181, 156, 255));
    y += 32;
    const uint8_t now = denRankFor(gDenMeta.xp), was = denRankFor(gDenMeta.xp >= xp ? gDenMeta.xp - xp : 0);
    if (now > was) {
      snprintf(b, sizeof(b), FT(FS_DN_RANKUP_FMT), (unsigned)(now + 1));
      dnTxtC(CX, y, 2, b, L.w, UI_BAR_WARN);
      y += 26;
    }
  }
  y += 6;
  dnTxt(L.x + 4, y, 3, FT(FS_ADV_KEEP), UI_WHITE);
  dnWrap(L.x + 4, y + 30, L.w - 8, 2, FT(FS_DN_KEEP_SUB), ADV_DEN_SOFT, 2, 20);
  y += 78;
  const int btnH = 84, btnY = L.bot - btnH;
  const int gap = 12, tw = (L.w - gap) / 2;
  const int th = (btnY - 16 - y - gap) / 2 > 150 ? 150 : (btnY - 16 - y - gap) / 2;
  for (uint8_t i = 0; i < DEN_TEAM; i++) {
    const DenMember &t = r.team[i];
    const int tx = L.x + (i % 2) * (tw + gap), ty = y + (i / 2) * (th + gap);
    if (!t.present()) continue;
    dnCard(tx, ty, tw, th, UI_WHITE, dnKeepSel == (int8_t)i);
    const int box = th - 64;
    dnThumb(t.m.dex, tx + tw / 2, ty + 8 + box / 2, box);
    dnTxtC(tx + tw / 2, ty + th - 54, 2, dnName(t.m.dex), tw - 12, UI_INK);
    snprintf(b, sizeof(b), FT(FS_DN_LV_FMT), (unsigned)t.c.level);
    dnTxtC(tx + tw / 2, ty + th - 32, 2, b, tw - 12, UI_INK_SOFT);
    dnHit(tx, ty, tw, th, DNH_KEEP_TILE, i);
  }
  if (dnKeepMsg[0]) dnTxtC(CX, btnY - 26, 2, dnKeepMsg, L.w, UI_BAR_BAD);
  const int nw = 150;
  dnButton(L.x, btnY, nw, btnH, UI_WHITE, FT(FS_DN_KEEP_NONE), nullptr, true, DNH_KEEP_NONE);
  const bool on = dnKeepSel >= 0 && r.team[dnKeepSel].present();
  snprintf(b, sizeof(b), FT(FS_DN_BANK_FMT), on ? dnName(r.team[dnKeepSel].m.dex) : "...");
  dnButton(L.x + nw + 12, btnY, L.w - nw - 12, btnH, UI_BAR_OK, b, nullptr, on, DNH_KEEP);
}

static void dnOverTap(const DnHit &h) {
  switch (h.id) {
    case DNH_KEEP_TILE: dnKeepSel = (int8_t)h.arg; dnKeepMsg[0] = 0; sfxPlay(SFX_TAP); return;
    case DNH_KEEP_NONE:
    case DNH_KEEP: {
      const uint8_t pick = h.id == DNH_KEEP ? (uint8_t)dnKeepSel : DEN_KEEP_NONE;
      if (h.id == DNH_KEEP && dnKeepSel < 0) return;
      if (denKeepAndFinish(pick)) {
        dnKeepSel = -1;
        dnKeepMsg[0] = 0;
        sfxPlay(SFX_TAP);
      } else {
        snprintf(dnKeepMsg, sizeof(dnKeepMsg), "%s", FT(FS_DN_FULL));
        sfxPlay(SFX_DENY);
      }
      return;
    }
    default: return;
  }
}

// --- a level up's new move, with four known: replace one or let it go ---------------

// The prompt shows over any page of a run once nothing is playing and no picker
// is open: the level up happened on the way here.
static const DenLearn *dnLearnShown() {
  if (dnPlay.on || dnPk != DNP_NONE || gDen.phase == DR_IDLE || gDen.phase == DR_PARTNER) return nullptr;
  return denLearnNext();
}

static void renderDenLearn(const DenLearn &q) {
  const AdvLayout L = advLayout();
  const DenMember &t = gDen.team[q.who];
  const int top = dnRunBar() + 8, bot = L.bot;
  dnCard(L.x, top, L.w, bot - top);
  char head[48];
  snprintf(head, sizeof(head), T(S_LEARN_Q), dnMonName(t.c));
  dnTxtC(CX, top + 16, dnFit(3, head, L.w - 32), head, L.w - 32, UI_INK);
  const int pad = 16, x = L.x + pad, w = L.w - 2 * pad;
  int y = top + 52;
  const int offerH = 96;
  phoneMoveCell(x, y, w, offerH - UI_CHUNK_SHADOW, q.mv, FT(FS_DN_NEWMOVE), C565(255, 216, 77));
  y += offerH + 10;
  const int skipH = 64, rowsBot = bot - skipH - 20;
  // a move cell needs ~84 px for its name over its type pill
  int rowH = (rowsBot - y) / MOVE_SLOTS;
  if (rowH > 104) rowH = 104;
  for (uint8_t s = 0; s < MOVE_SLOTS; s++) {
    const int ry = y + s * rowH;
    phoneMoveCell(x, ry, w, rowH - 8 - UI_CHUNK_SHADOW, t.c.moves[s], nullptr, UI_WHITE);
    dnHit(x, ry, w, rowH - 8, DNH_LEARN_SLOT, s, true);
  }
  dnButton(L.x + 60, bot - skipH - 10, L.w - 120, skipH, UI_TRACK, T(S_LEARN_SKIP), nullptr, true, DNH_LEARN_SKIP);
}

static void dnLearnTap(const DnHit &h) {
  if (h.id == DNH_LEARN_SLOT) sfxPlay(denLearnAnswer(h.arg) ? SFX_TAP : SFX_DENY);
  else if (h.id == DNH_LEARN_SKIP) sfxPlay(denLearnAnswer(DEN_LEARN_SKIP) ? SFX_TAP : SFX_DENY);
}

// --- the tab: which page, and taps -----------------------------------------------------

// The Den is on screen: a run is on, or the lobby is (the raid's own pages
// otherwise). Only on the phone's full-height Explore page.
static bool denUiOn() {
  if (!advDen()) return false;
  if (gDen.phase != DR_IDLE) return true;
  return gAdv.phase == ADV_IDLE && !denLobbyRaid;
}

static void renderDen() {
  dnHitN = 0;
  if (!dnPlay.on && gDen.phase != DR_FIGHT) { dnPmdFree(); dnStatsOpen = false; dnSwapOpen = false; }
  if (gDen.phase != DR_MART) dnStealOn = false;
  const DenLearn *learn = dnLearnShown();
  if (dnPk != DNP_NONE && !dnPlay.on) { dnRunBar(); dnPicker(); }   // a picker hides the page under it
  else if (learn) renderDenLearn(*learn);                           // so does a level up's new move
  else if (dnPlay.on) renderDenFight();
  else switch (gDen.phase) {
    case DR_PARTNER: renderDenPartner(); break;
    case DR_MAP:     renderDenMap(); break;
    case DR_FIGHT:   renderDenFight(); break;
    case DR_SPOILS:  renderDenSpoils(); break;
    case DR_CAMP:    renderDenCamp(); break;
    case DR_MART:    renderDenMart(); break;
    case DR_EVENT:   renderDenEvent(); break;
    case DR_OVER:    renderDenOver(); break;
    default:         renderDenLobby(); break;
  }
  // a line about what just happened, over the bottom
  if (dnNote[0] && deadlinePending(dnNoteUntil)) {
    const AdvLayout L = advLayout();
    const int h = 52, y = L.bot - h - 120;
    uiChunkyBox(L.x + 20, y, L.w - 40, h - UI_CHUNK_SHADOW, 14, UI_PHONE_NAVY, false);
    dnTxtC(CX, y + 14, 2, dnNote, L.w - 70, UI_WHITE);
  }
}

static bool denTap(int16_t x, int16_t y) {
  const DnHit *h = dnHitAt(x, y);
  if (dnPlay.on) { dnPlaySkip(); return true; }
  if (dnNote[0] && deadlinePending(dnNoteUntil)) dnNoteUntil = 0;
  if (!h) return true;
  if (h->id == DNH_MODE) { denLobbyRaid = h->arg == 1; sfxPlay(SFX_TAP); return true; }
  if (!h->on) { sfxPlay(SFX_DENY); return true; }
  if (dnPk != DNP_NONE) {
    if (h->id == DNH_CANCEL) { dnPickClose(); sfxPlay(SFX_TAP); }
    else if (h->id == DNH_ROW) dnPickTap(h->arg);
    return true;
  }
  if (dnLearnShown()) {
    if (h->id != DNH_GIVEUP) { dnLearnTap(*h); return true; }
  }
  if (h->id == DNH_GIVEUP) {
    if (deadlinePending(dnSureUntil) && dnSureFor == DNH_GIVEUP) {
      dnSureUntil = 0;
      sfxPlay(denForfeit() ? SFX_DENY : SFX_TAP);
    } else {
      dnSureUntil = deadlineIn(3000);
      dnSureFor = DNH_GIVEUP;
      sfxPlay(SFX_TAP);
    }
    return true;
  }
  switch (gDen.phase) {
    case DR_IDLE: dnLobbyTap(*h); break;
    case DR_PARTNER:
      if (h->id == DNH_PARTNER) { dnPartnerSel = (int8_t)h->arg; sfxPlay(SFX_TAP); }
      else if (h->id == DNH_PARTNER_GO && dnPartnerSel >= 0) sfxPlay(denPickPartner((uint8_t)dnPartnerSel) ? SFX_TAP : SFX_DENY);
      break;
    case DR_MAP:
      if (h->id == DNH_NODE) {
        const bool ok = denGo(h->arg);
        sfxPlay(ok ? SFX_TAP : SFX_DENY);
        dnCardSel = -1;
      }
      break;
    case DR_FIGHT:  dnFightTap(*h); break;
    case DR_SPOILS: dnSpoilsTap(*h); break;
    case DR_CAMP:   dnCampTap(*h); break;
    case DR_MART:   dnMartTap(*h); break;
    case DR_EVENT:  dnEventTap(*h); break;
    case DR_OVER:   dnOverTap(*h); break;
    default: break;
  }
  return true;
}

// For the tests: where the last frame drew a tappable thing (`id`, `arg`),
// and whether it was lit. False if it drew none.
bool uiDenHit(uint8_t id, uint8_t arg, int *x, int *y, int *w, int *h, bool *on) {
  for (uint8_t i = 0; i < dnHitN; i++) {
    const DnHit &d = dnHits[i];
    if (d.id != id || d.arg != arg) continue;
    *x = d.x; *y = d.y; *w = d.w; *h = d.h;
    if (on) *on = d.on;
    return true;
  }
  return false;
}
bool uiDenPlaying() { return dnPlay.on; }
// For the tests: which charm the STATS sheet is explaining.
uint8_t uiDenCharmShown() { return dnCharmSel; }
// For the shots: open the STATS sheet (1) or the SWAP list (2); and a turn
// already played, so its line shows under the buttons.
void uiDenOpen(uint8_t what) { dnStatsOpen = what == 1; dnSwapOpen = what == 2; }
void uiDenShowTurn(const DenTurn &t) { dnPlayBegin(gDen.fight, t); dnPlay.on = false; }
bool uiDenOn() { return denUiOn(); }
uint8_t uiDenPicker() { return dnPk; }
const char *uiDenNote() { return dnNote; }
