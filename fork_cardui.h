// ANDROID FORK: TRAINER CARDS ON THE PHONE -- drawing a trainer and a card,
// the card studio that edits the player's own, and the card sheet that shows
// anybody's. The rules and the data are fork_card.h; this is only the screen.
//
// Included by TamaPoke.ino at its very end (like fork_boxui.h), so it sees every
// helper it draws with. Nothing here runs on the board: the studio and the
// sheet only open with forkFeatures(), and the PLAYER tab only draws a card in
// its phone ID-card layout.
//
// Every tappable thing is placed by one layout function (cardLayout(),
// studioLayout()), which the drawing, the tap handlers and card_test all read.

#include "fork_card.h"

static_assert(CARD_STK_COUNT - 1 == sizeof(CARD_STICKER_ART) / sizeof(CARD_STICKER_ART[0]),
              "a sticker id has its art");

// --- a trainer -------------------------------------------------------------------

static uint16_t trainerPx(const TrainerCard &c, char ch) {
  const uint16_t *hair = TR_HAIR[c.col[TP_HAIR] % TR_HAIR_N];
  const uint16_t *skin = TR_SKIN[c.col[TP_SKIN] % TR_SKIN_N];
  const uint16_t *top = TR_CLOTH[c.col[TP_TOP] % TR_CLOTH_N];
  const uint16_t *bot = TR_CLOTH[c.col[TP_BOTTOM] % TR_CLOTH_N];
  const uint16_t *acc = TR_CLOTH[c.col[TP_ACCENT] % TR_CLOTH_N];
  const uint16_t *sho = TR_CLOTH[c.col[TP_SHOES] % TR_CLOTH_N];
  switch (ch) {
    case 'H': return hair[0];  case 'h': return hair[1];
    case 'S': return skin[0];  case 's': return skin[1];
    case 'R': return skin[2];  case 'm': return skin[3];
    case 'T': return top[0];   case 't': return top[1];
    case 'B': return bot[0];   case 'b': return bot[1];
    case 'A': return acc[0];   case 'a': return acc[1];
    case 'F': return sho[0];   case 'f': return sho[1];
    case 'W': return TR_WHITE;
    default:  return TR_INK;   // K, E
  }
}

// The card's trainer, TRAINER_W x TRAINER_H pixels at scale s, top-left (x, y).
void drawCardTrainer(const TrainerCard &c, int x, int y, int s) {
  const TrainerBody &b = TRAINER_BODY[c.body % TRAINER_BODIES];
  for (int r = 0; r < TRAINER_H; r++) {
    const char *row = b.rows[r];
    int c0 = 0;
    while (c0 < TRAINER_W) {
      const char ch = row[c0];
      int c1 = c0 + 1;
      while (c1 < TRAINER_W && row[c1] == ch) c1++;
      if (ch != '.') gfx->fillRect(x + c0 * s, y + r * s, (c1 - c0) * s, s, trainerPx(c, ch));
      c0 = c1;
    }
  }
}

// A sticker, CARD_STK_PX square at scale s. Nothing for NONE.
void drawCardSticker(uint8_t id, int x, int y, int s) {
  if (id == CARD_STK_NONE || id >= CARD_STK_COUNT) return;
  const CardStickerArt &a = CARD_STICKER_ART[id - 1];
  for (int r = 0; r < CARD_STK_PX; r++)
    for (int k = 0; k < CARD_STK_PX; k++) {
      const char ch = a.rows[r][k];
      if (ch == '.') continue;
      const uint16_t col = ch == '1' ? a.c1 : ch == '2' ? a.c2 : ch == '3' ? TR_WHITE : ch == '4' ? a.c4 : TR_INK;
      gfx->fillRect(x + k * s, y + r * s, s, s, col);
    }
}

// A padlock, w wide, for anything not earned yet.
static void cardLock(int cx, int cy, uint16_t c) {
  gfx->fillRoundRect(cx - 8, cy - 2, 16, 12, 3, c);
  for (int k = 0; k < 3; k++) gfx->drawCircle(cx, cy - 4, 6 - k, c);
  gfx->fillRect(cx - 8, cy - 2, 16, 3, c);
}

// --- the card ----------------------------------------------------------------------

const char *cardTitleName(uint8_t t) { return FT((FStrId)(FS_TC_T_ROOKIE + (t < CARD_TITLES ? t : 0))); }
const char *cardPatternName(uint8_t p) { return FT((FStrId)(FS_TC_P_PLAIN + (p < CARD_PATTERNS ? p : 0))); }

// What a locked item asks for, as the line under it reads.
static void cardGoalText(const CardGoal &g, char *out, size_t n) {
  switch (g.kind) {
    case CARD_GOAL_DEX: snprintf(out, n, FT(FS_TC_G_DEX), (unsigned)g.need); break;
    case CARD_GOAL_SHINY: snprintf(out, n, FT(FS_TC_G_SHINY), (unsigned)g.need); break;
    case CARD_GOAL_BADGES: snprintf(out, n, FT(FS_TC_G_BADGES), (unsigned)g.need); break;
    case CARD_GOAL_REGION: snprintf(out, n, "%s", FT(FS_TC_G_REGION)); break;
    case CARD_GOAL_HARD: snprintf(out, n, "%s", FT(FS_TC_G_HARD)); break;
    case CARD_GOAL_MEDALS: snprintf(out, n, FT(FS_TC_G_MEDALS), (unsigned)g.need); break;
    case CARD_GOAL_STREAK: snprintf(out, n, FT(FS_TC_G_STREAK), (unsigned)g.need); break;
    case CARD_GOAL_DEN: snprintf(out, n, FT(FS_TC_G_DEN), (unsigned)g.need); break;
    case CARD_GOAL_TRADERS: snprintf(out, n, FT(FS_TC_G_TRADERS), (unsigned)g.need); break;
    default: out[0] = 0; break;
  }
}

// A pattern over (x, y, w, h) in a tone of the base colour.
static void cardPattern(int x, int y, int w, int h, uint8_t base, uint8_t pat) {
  const uint16_t bc = CARD_COLOR[base % CARD_COLORS];
  const uint16_t pc = cardColorDark(base) ? lerp565(bc, UI_WHITE, 1, 6) : lerp565(bc, UI_INK, 1, 9);
  switch (pat) {
    case CARD_PAT_DOTS:
      for (int yy = 10, row = 0; yy < h - 4; yy += 22, row++)
        for (int xx = (row & 1) ? 22 : 10; xx < w - 4; xx += 24) gfx->fillCircle(x + xx, y + yy, 3, pc);
      break;
    case CARD_PAT_STRIPES:
      for (int k = -h; k < w; k += 26)
        for (int t = 0; t < 9; t++) {
          int x0 = k + t, y0 = 0, x1 = k + t + h, y1 = h;
          if (x0 < 0) { y0 = -x0; x0 = 0; }
          if (x1 > w - 1) { y1 -= x1 - (w - 1); x1 = w - 1; }
          if (y0 < y1) gfx->drawLine(x + x0, y + y0, x + x1, y + y1, pc);
        }
      break;
    case CARD_PAT_CHECKER:
      for (int yy = 0, r = 0; yy < h; yy += 22, r++)
        for (int xx = (r & 1) ? 22 : 0; xx < w; xx += 44)
          gfx->fillRect(x + xx, y + yy, (xx + 22 > w ? w - xx : 22), (yy + 22 > h ? h - yy : 22), pc);
      break;
    case CARD_PAT_DIAMOND:
      for (int yy = 12, r = 0; yy < h; yy += 24, r++)
        for (int xx = (r & 1) ? 24 : 12; xx < w - 6; xx += 48) {
          gfx->fillTriangle(x + xx, y + yy - 8, x + xx + 8, y + yy, x + xx, y + yy + 8, pc);
          gfx->fillTriangle(x + xx, y + yy - 8, x + xx - 8, y + yy, x + xx, y + yy + 8, pc);
        }
      break;
    default: break;
  }
}

void forkFrameRingAt(uint8_t f, int x, int y, int w, int h);   // the sketch, section 16

// The whole card at (x, y), w wide (CARD_W on the phone). OWN draws the three
// lines the PLAYER tab always had (streak, Pokedex, party: its birthday chip
// sits on the last); OTHER draws what a card carries (Pokedex, badges, id).
void drawTrainerCard(const TrainerCard &c, int x, int y, int w, uint8_t view) {
  const CardLayout L = cardLayout(x, y, w);
  const uint16_t band = CARD_COLOR[c.banner % CARD_COLORS];
  const uint16_t base = CARD_COLOR[c.base % CARD_COLORS];
  const bool bandDark = cardColorDark(c.banner), baseDark = cardColorDark(c.base);
  const int in = UI_CHUNK_LINE, r = 22 - UI_CHUNK_LINE;
  uiChunkyBox(x, y, w, L.h, 22, base, false);
  // the pattern, inside the outline and clear of the rounded corners
  cardPattern(x + in + 6, y + L.bandH + 3, w - 2 * in - 12, L.h - L.bandH - 3 - in - 10, c.base, c.pattern);

  // the banner
  const int bx = x + in, bw = w - 2 * in;
  switch (c.bannerStyle) {
    case CARD_BANNER_RIBBON: {
      // the card colour behind a ribbon with a swallowtail end
      gfx->fillRoundRect(bx, y + in, bw, L.bandH - in, r, base);
      gfx->fillRect(bx, y + L.bandH - r, bw, r, base);
      const int ry = y + 12, rh = L.bandH - 22, re = x + w - 70;
      gfx->fillRect(bx, ry, re - bx, rh, band);
      gfx->fillTriangle(re, ry, re + 34, ry, re, ry + rh / 2, band);
      gfx->fillTriangle(re, ry + rh, re + 34, ry + rh, re, ry + rh / 2, band);
      gfx->fillRect(bx, ry + rh, re - bx, 3, lerp565(band, UI_INK, 1, 2));
      break;
    }
    case CARD_BANNER_SPLIT: {
      // the darker shade on the right, cut on a slant
      const uint16_t dk = lerp565(band, UI_INK, 1, 3);
      gfx->fillRoundRect(bx, y + in, bw, L.bandH - in, r, dk);
      gfx->fillRect(bx, y + L.bandH - r, bw, r, dk);
      const int sx = x + w * 3 / 5, top = y + in, bot = y + L.bandH;
      gfx->fillRoundRect(bx, top, 2 * r, bot - top, r, band);
      gfx->fillRect(bx, bot - r, r, r, band);
      gfx->fillRect(bx + r, top, sx - bx - r, bot - top, band);
      gfx->fillTriangle(sx, top, sx + 40, top, sx, bot - 1, band);
      break;
    }
    default:
      gfx->fillRoundRect(bx, y + in, bw, L.bandH - in, r, band);
      gfx->fillRect(bx, y + L.bandH - r, bw, r, band);
      break;
  }
  gfx->fillRect(bx, y + L.bandH, bw, 3, UI_INK);

  // name and title
  const char *tn = c.name[0] ? c.name : T(S_TRAINER);
  const bool nameDark = bandDark;
  gfx->setTextColor(nameDark ? UI_WHITE : UI_INK);
  btlTextAt(L.nameX, L.nameY, uiTextW(3, tn) <= w - 150 ? 3 : 2, tn);
  gfx->setTextColor(nameDark ? lerp565(band, UI_WHITE, 3, 4) : lerp565(band, UI_INK, 3, 4));
  uiTinyAt(L.nameX, L.titleY, cardTitleName(c.title));

  // the trainer on its tile
  uiChunkyBox(L.tileX, L.tileY, L.tileW, L.tileH, 16, C565(0xfd, 0xf5, 0xd2), false);
  drawCardTrainer(c, L.trX, L.trY, L.trS);

  // three lines
  const uint16_t ink = baseDark ? UI_WHITE : UI_INK;
  char l[40];
  gfx->setTextColor(ink);
  gfx->setTextSize(2);
  if (view == CARD_VIEW_OWN) {
    snprintf(l, sizeof(l), T(S_STREAK_FMT), pet.streak, pet.bestStreak);
    btlTextAt(L.statsX, L.statsY, 2, l);
    snprintf(l, sizeof(l), T(S_POKEDEX_FMT), (unsigned)c.dexCount, (unsigned)DEX_COUNT);
    btlTextAt(L.statsX, L.statsY + 24, 2, l);
    snprintf(l, sizeof(l), T(S_PARTY_FMT), party.count());
    btlTextAt(L.statsX, L.statsY + 48, 2, l);
  } else {
    snprintf(l, sizeof(l), T(S_POKEDEX_FMT), (unsigned)c.dexCount, (unsigned)DEX_COUNT);
    btlTextAt(L.statsX, L.statsY, 2, l);
    snprintf(l, sizeof(l), FT(FS_TC_BADGES_FMT), (unsigned)c.badges);
    btlTextAt(L.statsX, L.statsY + 24, 2, l);
    snprintf(l, sizeof(l), FT(FS_TC_ID_FMT), (unsigned long)(c.tid % 100000UL));
    btlTextAt(L.statsX, L.statsY + 48, 2, l);
  }

  // the motto, quoted
  if (c.motto[0]) {
    snprintf(l, sizeof(l), "\"%s\"", c.motto);
    gfx->setTextColor(ink);
    btlTextAt(L.tileX + 4, L.mottoY, uiTextW(2, l) <= w - 40 ? 2 : 1, l);
  } else if (view == CARD_VIEW_OWN) {
    // A new card has nothing here yet: say where the editor is, in its place.
    const char *h = FT(FS_TC_EDIT_HINT);
    gfx->setTextColor(lerp565(ink, base, 1, 2));
    uiTinyAt(L.tileX + 4, L.mottoY + 4, h);
  }

  // the six favourites
  {
    PortraitScope portraitIcons;
    for (int i = 0; i < CARD_FAVS; i++) {
      const int fx = L.favX + i * (L.favW + L.favGap);
      const int16_t d = c.fav[i];
      gfx->fillRoundRect(fx, L.favY, L.favW, L.favH, 12, d ? UI_WHITE : lerp565(base, UI_INK, 1, 8));
      gfx->drawRoundRect(fx, L.favY, L.favW, L.favH, 12, UI_INK);
      if (!d) continue;
      const uint8_t *t = thumbs.get(d);
      if (t && t[0]) drawThumbCentred(t, fx + L.favW / 2, L.favY + L.favH / 2, 1);
      if ((c.favShiny >> i) & 1) {   // a small star in the corner
        const int sx = fx + L.favW - 12, sy = L.favY + 10;
        gfx->fillTriangle(sx, sy - 7, sx - 6, sy + 4, sx + 6, sy + 4, UI_BAR_WARN);
        gfx->fillTriangle(sx, sy + 7, sx - 6, sy - 4, sx + 6, sy - 4, UI_BAR_WARN);
      }
    }
  }

  // stickers last, over everything
  for (uint8_t i = 0; i < CARD_STICKERS; i++) {
    if (!c.sticker[i]) continue;
    int sx, sy;
    cardSpotXY(L, c.spot[i], &sx, &sy);
    drawCardSticker(c.sticker[i], sx, sy, CARD_STK_SCALE);
  }
}

// The card in one row: the trainer on the banner's colour, the name, the title
// and a line of the caller's. h is MINI_CARD_H (fork_card.h).
void drawMiniCard(const TrainerCard &c, int x, int y, int w, const char *line) {
  const uint16_t band = CARD_COLOR[c.banner % CARD_COLORS];
  const uint16_t base = CARD_COLOR[c.base % CARD_COLORS];
  uiChunkyBox(x, y, w, MINI_CARD_H, 18, base, false);
  const int in = UI_CHUNK_LINE;
  gfx->fillRoundRect(x + in, y + in, 84, MINI_CARD_H - 2 * in, 15, band);
  gfx->fillRect(x + in + 60, y + in, 24, MINI_CARD_H - 2 * in, band);
  gfx->fillRect(x + in + 84, y + in, 3, MINI_CARD_H - 2 * in, UI_INK);
  drawCardTrainer(c, x + in + (84 - TRAINER_W * 3) / 2, y + (MINI_CARD_H - TRAINER_H * 3) / 2, 3);
  const uint16_t ink = cardColorDark(c.base) ? UI_WHITE : UI_INK;
  const int tx = x + in + 100;
  const char *tn = c.name[0] ? c.name : T(S_TRAINER);
  gfx->setTextColor(ink);
  btlTextAt(tx, y + 14, uiTextW(3, tn) <= w - 120 ? 3 : 2, tn);
  gfx->setTextColor(cardColorDark(c.base) ? lerp565(base, UI_WHITE, 3, 4) : UI_INK_SOFT);
  uiTinyAt(tx, y + 48, cardTitleName(c.title));
  if (line && line[0]) uiTinyAt(tx, y + 66, line);
}

// --- the card sheet: anybody's card, over everything ------------------------------

bool tcardOpen = false;
static TrainerCard gTcard;
static char gTcardCaption[40] = "";
static char gTcardFoot[48] = "";

// Opens the sheet on card c, with a caption over it and a line under it (either
// may be empty). Nothing without forkFeatures().
void openCardSheet(const TrainerCard &c, const char *caption, const char *foot) {
  if (!forkFeatures() || !c.valid()) return;
  gTcard = c;
  snprintf(gTcardCaption, sizeof(gTcardCaption), "%s", caption ? caption : "");
  snprintf(gTcardFoot, sizeof(gTcardFoot), "%s", foot ? foot : "");
  tcardOpen = true;
}
void closeCardSheet() { tcardOpen = false; }
const char *uiTcardName() { return gTcard.name; }   // whose card the sheet shows (tests)

static int tcardTop() {
  const int H = trainerCardH(CARD_W);
  const int room = gPanelH - gInsetTop - gInsetBot;
  int y = gInsetTop + (room - H) / 2 - 20;
  return y < gInsetTop + 60 ? gInsetTop + 60 : y;
}

void renderCardSheet() {
  uiPanelBg();
  const int y = tcardTop();
  if (gTcardCaption[0]) {
    gfx->setTextColor(UI_INK);
    btlTextAt(CX - uiTextW(3, gTcardCaption) / 2, y - 44, 3, gTcardCaption);
  }
  forkFrameRingAt(gTcard.frame, (466 - CARD_W) / 2 - 6, y - 6, CARD_W + 12,
                  trainerCardH(CARD_W) + UI_CHUNK_SHADOW + 12);
  drawTrainerCard(gTcard, (466 - CARD_W) / 2, y, CARD_W, CARD_VIEW_OTHER);
  int fy = y + trainerCardH(CARD_W) + UI_CHUNK_SHADOW + 26;
  gfx->setTextColor(UI_INK_SOFT);
  if (gTcardFoot[0]) {
    btlTextAt(CX - uiTextW(2, gTcardFoot) / 2, fy, 2, gTcardFoot);
    fy += 34;
  }
  const char *cl = FT(FS_TC_TAP_CLOSE);
  uiTinyAt(CX - uiTinyW(cl) / 2, fy, cl);
  uiChrome();
  gfx->flush();
}

// --- the studio ----------------------------------------------------------------------

bool studioOpen = false;
static uint8_t studioTab = 0;      // STUDIO_TAB_*
static uint8_t studioPart = TP_HAIR;
static uint8_t studioFavSlot = 0;
static uint16_t studioFavPage = 0;
static char studioHint[48] = "";   // what the last locked tap asks for
// Leaving with a title the save has not earned asks first: the card would
// show ROOKIE, and the studio's preview gives no hint of that (rule 4).
static bool studioTitleAsk = false;
enum : uint8_t { STUDIO_TAB_LOOK = 0, STUDIO_TAB_CARD, STUDIO_TAB_FAVS, STUDIO_TAB_EXTRA, STUDIO_TABS };

#define STUDIO_FAV_COLS 6
#define STUDIO_FAV_ROWS 3
#define STUDIO_FAV_PER (STUDIO_FAV_COLS * STUDIO_FAV_ROWS)

struct StudioLayout {
  int doneX, doneY, doneW, doneH;
  int cardX, cardY;
  int tabY, tabW, tabH;
  int panelY, panelB;   // the panel's top and bottom
};
StudioLayout studioLayout() {
  StudioLayout L;
  const int y0 = gInsetTop + 10;
  L.doneW = 130; L.doneH = 52; L.doneX = 466 - 16 - L.doneW; L.doneY = y0;
  L.cardX = (466 - CARD_W) / 2; L.cardY = y0 + 70;
  L.tabY = L.cardY + trainerCardH(CARD_W) + UI_CHUNK_SHADOW + 16;
  L.tabH = 52; L.tabW = (CARD_W - 3 * 8) / 4;
  L.panelY = L.tabY + L.tabH + UI_CHUNK_SHADOW + 18;
  L.panelB = gPanelH - gInsetBot - 12;
  return L;
}

void openCardStudio() {
  if (!forkFeatures()) return;
  studioOpen = true;
  studioTab = STUDIO_TAB_LOOK;
  studioHint[0] = 0;
  studioTitleAsk = false;
}
void closeCardStudio() {
  studioOpen = false;
  studioTitleAsk = false;
  forkCardSave();
}
// DONE and Back both leave through here, so neither skips the question.
// Back while it is asked only puts the question away.
void leaveCardStudio() {
  if (studioTitleAsk) { studioTitleAsk = false; return; }
  if (!cardGoalMet(cardTitleGoal(forkCardEdit().title), forkCardProgress(pet))) {
    studioTitleAsk = true;
    sfxPlay(SFX_DENY);
    return;
  }
  closeCardStudio();
}
bool cardStudioAsking() { return studioOpen && studioTitleAsk; }

// The question's box and its two buttons: CHANGE IT (left), KEEP IT (right).
static void titleAskRect(int *x, int *y, int *w, int *h) {
  *w = 410; *h = 250; *x = (466 - *w) / 2; *y = (gPanelH - *h) / 2;
}
void uiStudioAskButton(int i, int *x, int *y, int *w, int *h) {
  int bx, by, bw, bh;
  titleAskRect(&bx, &by, &bw, &bh);
  *w = (bw - 3 * 18) / 2; *h = UI_TAP_FINGER - 24;
  *x = bx + 18 + i * (*w + 18); *y = by + bh - 18 - *h - UI_CHUNK_SHADOW;
}
// The keyboard's OK for the motto.
void forkCardMottoDone(const char *text) {
  TrainerCard &c = forkCardEdit();
  snprintf(c.motto, sizeof(c.motto), "%s", text ? text : "");
  // trailing spaces are not part of a motto
  for (int n = (int)strlen(c.motto); n > 0 && c.motto[n - 1] == ' '; n--) c.motto[n - 1] = 0;
  cardCleanText(c.motto, sizeof(c.motto));
  forkCardSave();
}

// Registered species, in dex order: how many, and the n-th.
static uint16_t studioFavCount() {
  uint16_t n = 0;
  for (int16_t d = 1; d <= DEX_COUNT; d++) n += pet.isRegistered(d) ? 1 : 0;
  return n;
}
static int16_t studioFavAt(uint16_t n) {
  for (int16_t d = 1; d <= DEX_COUNT; d++)
    if (pet.isRegistered(d) && n-- == 0) return d;
  return 0;
}

// ---- each tab's controls, as rectangles ----

// LOOK: the bodies, the six parts, the swatches, RESET.
static void lookBodyRect(int i, int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = (CARD_W - 7 * 6) / 8; *h = 68;
  *x = L.cardX + i * (*w + 6); *y = L.panelY;
}
static void lookPartRect(int i, int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = (CARD_W - 2 * 8) / 3; *h = 46;
  *x = L.cardX + (i % 3) * (*w + 8); *y = L.panelY + 80 + (i / 3) * (*h + 8);
}
static void swatchRect(int i, int perRow, int y0, int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = (CARD_W - (perRow - 1) * 6) / perRow; *h = 44;
  *x = L.cardX + (i % perRow) * (*w + 6); *y = y0 + (i / perRow) * (*h + 8);
}
static int lookSwatchY(const StudioLayout &L) { return L.panelY + 80 + 2 * 54 + 10; }
static void lookResetRect(int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = 200; *h = 46; *x = L.cardX; *y = lookSwatchY(L) + 2 * 52 + 8;
}

// CARD: banner colours, banner style, card colours, patterns.
static int cardBannerY(const StudioLayout &L) { return L.panelY + 22; }
static int cardStyleY(const StudioLayout &L) { return cardBannerY(L) + 2 * 50; }
static int cardBaseY(const StudioLayout &L) { return cardStyleY(L) + 48 + 30; }
static int cardPatY(const StudioLayout &L) { return cardBaseY(L) + 2 * 50 + 24; }
static void cardStyleRect(int i, int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = (CARD_W - 2 * 8) / 3; *h = 44; *x = L.cardX + i * (*w + 8); *y = cardStyleY(L);
}
static void cardPatRect(int i, int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = (CARD_W - 4 * 6) / 5; *h = 58; *x = L.cardX + i * (*w + 6); *y = cardPatY(L);
}

// FAVS: the six slots, the species grid, the pager.
static void favSlotRect(int i, int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = (CARD_W - 5 * 8) / 6; *h = 64; *x = L.cardX + i * (*w + 8); *y = L.panelY;
}
static void favCellRect(int i, int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = (CARD_W - (STUDIO_FAV_COLS - 1) * 6) / STUDIO_FAV_COLS; *h = 62;
  *x = L.cardX + (i % STUDIO_FAV_COLS) * (*w + 6); *y = L.panelY + 100 + (i / STUDIO_FAV_COLS) * (*h + 6);
}
static void favPagerRect(int dir, int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = 96; *h = 46; *y = L.panelY + 100 + STUDIO_FAV_ROWS * 68 + 6;
  *x = dir < 0 ? L.cardX : L.cardX + CARD_W - *w;
}

// EXTRAS: title arrows, stickers, motto.
static void extraTitleArrow(int dir, int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = 64; *h = 48; *y = L.panelY + 20;
  *x = dir < 0 ? L.cardX : L.cardX + CARD_W - *w;
}
static void extraStickerRect(int i, int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = (CARD_W - 5 * 8) / 6; *h = 62;
  *x = L.cardX + (i % 6) * (*w + 8); *y = L.panelY + 120 + (i / 6) * (*h + 8);
}
static void extraMottoRect(int *x, int *y, int *w, int *h, const StudioLayout &L) {
  *w = CARD_W; *h = 52; *x = L.cardX; *y = L.panelY + 120 + 2 * 70 + 36;
}

static bool inRect(int px, int py, int x, int y, int w, int h) {
  return px >= x && px < x + w && py >= y && py < y + h;
}

// ---- drawing ----

static void studioChip(int x, int y, int w, int h, const char *label, bool on, bool locked) {
  uiChunkyBox(x, y, w, h, 14, on ? UI_PHONE_RED : locked ? UI_TRACK : UI_WHITE, false);
  gfx->setTextColor(on ? UI_WHITE : locked ? UI_INK_SOFT : UI_INK);
  const int ts = uiTextW(2, label) <= w - 16 ? 2 : 1;
  btlTextAt(x + (w - uiTextW(ts, label)) / 2, y + (h - 8 * ts) / 2, ts, label);
}
static void studioSwatch(int x, int y, int w, int h, uint16_t col, bool on) {
  gfx->fillRoundRect(x, y, w, h, 10, UI_INK);
  gfx->fillRoundRect(x + 3, y + 3, w - 6, h - 6, 8, col);
  if (on) {
    gfx->drawRoundRect(x - 4, y - 4, w + 8, h + 8, 13, UI_PHONE_RED);
    gfx->drawRoundRect(x - 3, y - 3, w + 6, h + 6, 12, UI_PHONE_RED);
  }
}
static void studioLabel(int x, int y, const char *t) {
  gfx->setTextColor(UI_INK_SOFT);
  uiTinyAt(x, y, t);
}

static uint16_t partColour(uint8_t part, uint8_t i) {
  if (part == TP_HAIR) return TR_HAIR[i % TR_HAIR_N][0];
  if (part == TP_SKIN) return TR_SKIN[i % TR_SKIN_N][0];
  return TR_CLOTH[i % TR_CLOTH_N][0];
}

static void studioDrawLook(const StudioLayout &L, const TrainerCard &c) {
  int x, y, w, h;
  for (int i = 0; i < TRAINER_BODIES; i++) {
    lookBodyRect(i, &x, &y, &w, &h, L);
    const bool on = c.body == i;
    gfx->fillRoundRect(x, y, w, h, 10, on ? C565(0xff, 0xf3, 0xc4) : UI_WHITE);
    gfx->drawRoundRect(x, y, w, h, 10, on ? UI_PHONE_RED : UI_INK);
    if (on) gfx->drawRoundRect(x + 1, y + 1, w - 2, h - 2, 9, UI_PHONE_RED);
    TrainerCard t = c;
    t.body = (uint8_t)i;
    if (!on) cardDefaultLook(t, (uint8_t)i);   // the others in their own colours
    drawCardTrainer(t, x + (w - TRAINER_W * 2) / 2, y + (h - TRAINER_H * 2) / 2, 2);
  }
  static const FStrId PART[TRAINER_PARTS] = { FS_TC_HAIR, FS_TC_SKIN, FS_TC_TOP,
                                              FS_TC_BOTTOM, FS_TC_ACCENT, FS_TC_SHOES };
  for (int i = 0; i < TRAINER_PARTS; i++) {
    lookPartRect(i, &x, &y, &w, &h, L);
    studioChip(x, y, w, h, FT(PART[i]), studioPart == i, false);
  }
  const uint8_t n = cardPartColors(studioPart);
  for (int i = 0; i < n; i++) {
    swatchRect(i, 8, lookSwatchY(L), &x, &y, &w, &h, L);
    studioSwatch(x, y, w, h, partColour(studioPart, (uint8_t)i), c.col[studioPart] == i);
  }
  lookResetRect(&x, &y, &w, &h, L);
  studioChip(x, y, w, h, FT(FS_TC_RESET), false, false);
}

static void studioDrawCard(const StudioLayout &L, const TrainerCard &c, const CardProgress &p) {
  int x, y, w, h;
  studioLabel(L.cardX, cardBannerY(L) - 20, FT(FS_TC_BANNER));
  for (int i = 0; i < CARD_COLORS; i++) {
    swatchRect(i, 6, cardBannerY(L), &x, &y, &w, &h, L);
    h = 42;
    studioSwatch(x, y, w, h, CARD_COLOR[i], c.banner == i);
  }
  static const FStrId STY[CARD_BANNER_STYLES] = { FS_TC_S_CLASSIC, FS_TC_S_RIBBON, FS_TC_S_SPLIT };
  for (int i = 0; i < CARD_BANNER_STYLES; i++) {
    cardStyleRect(i, &x, &y, &w, &h, L);
    studioChip(x, y, w, h, FT(STY[i]), c.bannerStyle == i, false);
  }
  studioLabel(L.cardX, cardBaseY(L) - 20, FT(FS_TC_COLOUR));
  for (int i = 0; i < CARD_COLORS; i++) {
    swatchRect(i, 6, cardBaseY(L), &x, &y, &w, &h, L);
    h = 42;
    studioSwatch(x, y, w, h, CARD_COLOR[i], c.base == i);
  }
  studioLabel(L.cardX, cardPatY(L) - 20, FT(FS_TC_PATTERN));
  for (int i = 0; i < CARD_PATTERNS; i++) {
    cardPatRect(i, &x, &y, &w, &h, L);
    const bool open = cardGoalMet(cardPatternGoal((uint8_t)i), p);
    const bool on = c.pattern == i;
    gfx->fillRoundRect(x, y, w, h, 10, UI_INK);
    gfx->fillRoundRect(x + 3, y + 3, w - 6, h - 6, 8, CARD_COLOR[c.base % CARD_COLORS]);
    cardPattern(x + 5, y + 5, w - 10, h - 10, c.base, (uint8_t)i);
    if (!open) {
      gfx->fillRoundRect(x + w / 2 - 16, y + h / 2 - 14, 32, 28, 6, UI_WHITE);
      cardLock(x + w / 2, y + h / 2 + 2, UI_INK_SOFT);
    }
    if (on) {
      gfx->drawRoundRect(x - 4, y - 4, w + 8, h + 8, 13, UI_PHONE_RED);
      gfx->drawRoundRect(x - 3, y - 3, w + 6, h + 6, 12, UI_PHONE_RED);
    }
  }
}

static void studioDrawFavs(const StudioLayout &L, const TrainerCard &c) {
  int x, y, w, h;
  PortraitScope portraitIcons;
  for (int i = 0; i < CARD_FAVS; i++) {
    favSlotRect(i, &x, &y, &w, &h, L);
    const bool on = studioFavSlot == i;
    gfx->fillRoundRect(x, y, w, h, 12, c.fav[i] ? UI_WHITE : UI_TRACK);
    gfx->drawRoundRect(x, y, w, h, 12, on ? UI_PHONE_RED : UI_INK);
    if (on) {
      gfx->drawRoundRect(x - 3, y - 3, w + 6, h + 6, 14, UI_PHONE_RED);
      gfx->drawRoundRect(x - 2, y - 2, w + 4, h + 4, 13, UI_PHONE_RED);
    }
    if (c.fav[i]) {
      const uint8_t *t = thumbs.get(c.fav[i]);
      if (t && t[0]) drawThumbCentred(t, x + w / 2, y + h / 2, 1);
    } else {
      char b[4];
      snprintf(b, sizeof(b), "%d", i + 1);
      gfx->setTextColor(UI_INK_SOFT);
      btlTextAt(x + w / 2 - 6, y + h / 2 - 8, 2, b);
    }
  }
  studioLabel(L.cardX, L.panelY + 76, FT(FS_TC_FAV_HINT));
  const uint16_t total = studioFavCount();
  const uint16_t pages = total ? (uint16_t)((total + STUDIO_FAV_PER - 1) / STUDIO_FAV_PER) : 1;
  if (studioFavPage >= pages) studioFavPage = (uint16_t)(pages - 1);
  for (int i = 0; i < STUDIO_FAV_PER; i++) {
    const uint16_t n = (uint16_t)(studioFavPage * STUDIO_FAV_PER + i);
    if (n >= total) break;
    const int16_t d = studioFavAt(n);
    favCellRect(i, &x, &y, &w, &h, L);
    bool used = false;
    for (int k = 0; k < CARD_FAVS; k++) used |= c.fav[k] == d;
    gfx->fillRoundRect(x, y, w, h, 10, used ? C565(0xff, 0xf3, 0xc4) : UI_WHITE);
    gfx->drawRoundRect(x, y, w, h, 10, UI_INK);
    const uint8_t *t = thumbs.get(d);
    if (t && t[0]) drawThumbCentred(t, x + w / 2, y + h / 2, 1);
  }
  for (int dir = -1; dir <= 1; dir += 2) {
    favPagerRect(dir, &x, &y, &w, &h, L);
    studioChip(x, y, w, h, dir < 0 ? "<" : ">", false, pages <= 1);
  }
  char b[16];
  snprintf(b, sizeof(b), "%u/%u", (unsigned)(studioFavPage + 1), (unsigned)pages);
  gfx->setTextColor(UI_INK_SOFT);
  btlTextAt(CX - uiTextW(2, b) / 2, y + 14, 2, b);
}

static void studioDrawExtra(const StudioLayout &L, const TrainerCard &c, const CardProgress &p) {
  int x, y, w, h;
  studioLabel(L.cardX, L.panelY, FT(FS_TC_TITLE));
  for (int dir = -1; dir <= 1; dir += 2) {
    extraTitleArrow(dir, &x, &y, &w, &h, L);
    studioChip(x, y, w, h, dir < 0 ? "<" : ">", false, false);
  }
  const bool open = cardGoalMet(cardTitleGoal(c.title), p);
  const char *tn = cardTitleName(c.title);
  gfx->setTextColor(open ? UI_INK : UI_INK_SOFT);
  const int tw = uiTextW(2, tn);
  btlTextAt(CX - tw / 2, y + 8, 2, tn);
  if (!open) cardLock(CX - tw / 2 - 16, y + 14, UI_INK_SOFT);   // not yours yet
  if (!open) {
    char g[40];
    cardGoalText(cardTitleGoal(c.title), g, sizeof(g));
    uiTinyAt(CX - uiTinyW(g) / 2, y + 30, g);
  }

  studioLabel(L.cardX, L.panelY + 98, FT(FS_TC_STICKERS));
  for (int i = 0; i < CARD_STK_COUNT - 1; i++) {
    extraStickerRect(i, &x, &y, &w, &h, L);
    const uint8_t id = (uint8_t)(i + 1);
    bool on = false;
    for (int k = 0; k < CARD_STICKERS; k++) on |= c.sticker[k] == id;
    const bool got = cardGoalMet(cardStickerGoal(id), p);
    gfx->fillRoundRect(x, y, w, h, 12, on ? C565(0xff, 0xf3, 0xc4) : got ? UI_WHITE : UI_TRACK);
    gfx->drawRoundRect(x, y, w, h, 12, on ? UI_PHONE_RED : UI_INK);
    if (on) gfx->drawRoundRect(x + 1, y + 1, w - 2, h - 2, 11, UI_PHONE_RED);
    if (got) drawCardSticker(id, x + (w - 36) / 2, y + (h - 36) / 2, 3);
    else cardLock(x + w / 2, y + h / 2, UI_INK_SOFT);
  }
  gfx->setTextColor(UI_INK_SOFT);
  const char *hint = studioHint[0] ? studioHint : FT(FS_TC_STICKER_HINT);
  uiTinyAt(CX - uiTinyW(hint) / 2, L.panelY + 120 + 2 * 70 + 4, hint);

  extraMottoRect(&x, &y, &w, &h, L);
  char m[48];
  if (c.motto[0]) snprintf(m, sizeof(m), "\"%s\"", c.motto);
  else snprintf(m, sizeof(m), "%s", FT(FS_TC_WRITE_MOTTO));
  studioChip(x, y, w, h, m, false, false);
}

void renderCardStudio() {
  uiPanelBg();
  const StudioLayout L = studioLayout();
  const TrainerCard shown = forkCardMine(pet);
  const CardProgress p = forkCardProgress(pet);
  gfx->setTextColor(UI_INK);
  btlTextAt(L.cardX + 4, L.doneY + 12, 3, FT(FS_TC_STUDIO));
  uiChunkyBox(L.doneX, L.doneY, L.doneW, L.doneH, 16, UI_PHONE_RED, false);
  gfx->setTextColor(UI_WHITE);
  const char *dn = FT(FS_TC_DONE);
  btlTextAt(L.doneX + (L.doneW - uiTextW(2, dn)) / 2, L.doneY + 18, 2, dn);

  // The preview shows the edited choices as they would be SHOWN, plus a
  // pattern, title or sticker still locked, so the player sees what they picked.
  TrainerCard c = shown;
  const TrainerCard &e = forkCardEdit();
  c.title = e.title;
  c.pattern = e.pattern;
  memcpy(c.sticker, e.sticker, sizeof(c.sticker));
  memcpy(c.spot, e.spot, sizeof(c.spot));
  drawTrainerCard(c, L.cardX, L.cardY, CARD_W, CARD_VIEW_OTHER);

  static const FStrId TAB[STUDIO_TABS] = { FS_TC_TAB_LOOK, FS_TC_TAB_CARD, FS_TC_TAB_FAVS, FS_TC_TAB_EXTRA };
  for (int i = 0; i < STUDIO_TABS; i++)
    studioChip(L.cardX + i * (L.tabW + 8), L.tabY, L.tabW, L.tabH, FT(TAB[i]), studioTab == i, false);

  switch (studioTab) {
    case STUDIO_TAB_LOOK: studioDrawLook(L, e); break;
    case STUDIO_TAB_CARD: studioDrawCard(L, e, p); break;
    case STUDIO_TAB_FAVS: studioDrawFavs(L, e); break;
    default: studioDrawExtra(L, e, p); break;
  }
  if (studioTitleAsk) {
    int x, y, w, h;
    titleAskRect(&x, &y, &w, &h);
    uiChunkyBox(x, y, w, h, 20, UI_WHITE, false);
    gfx->setTextColor(UI_INK);
    const char *hd = FT(FS_TC_LOCKED_TITLE);
    btlTextAt(CX - uiTextW(2, hd) / 2, y + 22, 2, hd);
    const char *tn = cardTitleName(e.title);
    const int ts = uiTextW(3, tn) <= w - 80 ? 3 : 2;
    const int tw = uiTextW(ts, tn);
    btlTextAt(CX - tw / 2 + 12, y + 62 + (3 - ts) * 4, ts, tn);
    cardLock(CX - tw / 2 - 12, y + 72, UI_INK);
    char g[48];
    cardGoalText(cardTitleGoal(e.title), g, sizeof(g));
    gfx->setTextColor(UI_PHONE_RED);
    uiTinyAt(CX - uiTinyW(g) / 2, y + 108, g);
    char s[64];
    snprintf(s, sizeof(s), FT(FS_TC_LOCKED_SHOWS_FMT), cardTitleName(CARD_TITLE_ROOKIE));
    gfx->setTextColor(UI_INK_SOFT);
    uiTinyAt(CX - uiTinyW(s) / 2, y + 136, s);
    for (int i = 0; i < 2; i++) {
      int bx, by, bw, bh;
      uiStudioAskButton(i, &bx, &by, &bw, &bh);
      studioChip(bx, by, bw, bh, FT(i ? FS_TC_KEEP_TITLE : FS_TC_CHANGE_TITLE), i == 0, false);
    }
  }
  uiChrome();
  gfx->flush();
}

// ---- taps ----

static void studioChanged() {
  forkCardSave();
  sfxPlay(SFX_TAP);
}

static bool studioTapLook(int px, int py, const StudioLayout &L, TrainerCard &c) {
  int x, y, w, h;
  for (int i = 0; i < TRAINER_BODIES; i++) {
    lookBodyRect(i, &x, &y, &w, &h, L);
    if (inRect(px, py, x, y, w, h)) {
      if (c.body != i) {
        // a new body keeps the skin, and takes its own clothes and hair
        const uint8_t skin = c.col[TP_SKIN];
        cardDefaultLook(c, (uint8_t)i);
        c.col[TP_SKIN] = skin;
      }
      studioChanged();
      return true;
    }
  }
  for (int i = 0; i < TRAINER_PARTS; i++) {
    lookPartRect(i, &x, &y, &w, &h, L);
    if (inRect(px, py, x, y, w, h)) { studioPart = (uint8_t)i; sfxPlay(SFX_TAP); return true; }
  }
  const uint8_t n = cardPartColors(studioPart);
  for (int i = 0; i < n; i++) {
    swatchRect(i, 8, lookSwatchY(L), &x, &y, &w, &h, L);
    if (inRect(px, py, x - 3, y - 4, w + 6, h + 8)) { c.col[studioPart] = (uint8_t)i; studioChanged(); return true; }
  }
  lookResetRect(&x, &y, &w, &h, L);
  if (inRect(px, py, x, y, w, h)) { cardDefaultLook(c, c.body); studioChanged(); return true; }
  return false;
}

static bool studioTapCard(int px, int py, const StudioLayout &L, TrainerCard &c, const CardProgress &p) {
  int x, y, w, h;
  for (int i = 0; i < CARD_COLORS; i++) {
    swatchRect(i, 6, cardBannerY(L), &x, &y, &w, &h, L);
    if (inRect(px, py, x - 3, y - 4, w + 6, 50)) { c.banner = (uint8_t)i; studioChanged(); return true; }
    swatchRect(i, 6, cardBaseY(L), &x, &y, &w, &h, L);
    if (inRect(px, py, x - 3, y - 4, w + 6, 50)) { c.base = (uint8_t)i; studioChanged(); return true; }
  }
  for (int i = 0; i < CARD_BANNER_STYLES; i++) {
    cardStyleRect(i, &x, &y, &w, &h, L);
    if (inRect(px, py, x, y, w, h)) { c.bannerStyle = (uint8_t)i; studioChanged(); return true; }
  }
  for (int i = 0; i < CARD_PATTERNS; i++) {
    cardPatRect(i, &x, &y, &w, &h, L);
    if (!inRect(px, py, x, y, w, h)) continue;
    const CardGoal g = cardPatternGoal((uint8_t)i);
    if (!cardGoalMet(g, p)) { cardGoalText(g, studioHint, sizeof(studioHint)); sfxPlay(SFX_DENY); return true; }
    c.pattern = (uint8_t)i;
    studioChanged();
    return true;
  }
  return false;
}

static bool studioTapFavs(int px, int py, const StudioLayout &L, TrainerCard &c) {
  int x, y, w, h;
  for (int i = 0; i < CARD_FAVS; i++) {
    favSlotRect(i, &x, &y, &w, &h, L);
    if (!inRect(px, py, x, y, w, h)) continue;
    if (studioFavSlot == i && c.fav[i]) { c.fav[i] = 0; studioChanged(); }   // a second tap empties it
    else { studioFavSlot = (uint8_t)i; sfxPlay(SFX_TAP); }
    return true;
  }
  const uint16_t total = studioFavCount();
  const uint16_t pages = total ? (uint16_t)((total + STUDIO_FAV_PER - 1) / STUDIO_FAV_PER) : 1;
  for (int i = 0; i < STUDIO_FAV_PER; i++) {
    const uint16_t n = (uint16_t)(studioFavPage * STUDIO_FAV_PER + i);
    if (n >= total) break;
    favCellRect(i, &x, &y, &w, &h, L);
    if (!inRect(px, py, x, y, w, h)) continue;
    const int16_t d = studioFavAt(n);
    for (int k = 0; k < CARD_FAVS; k++)   // one species once: it moves here
      if (c.fav[k] == d) c.fav[k] = 0;
    c.fav[studioFavSlot] = d;
    c.favShiny |= (uint8_t)(1u << studioFavSlot);   // shown only if registered shiny (rule 4)
    if (studioFavSlot + 1 < CARD_FAVS) studioFavSlot++;
    studioChanged();
    return true;
  }
  for (int dir = -1; dir <= 1; dir += 2) {
    favPagerRect(dir, &x, &y, &w, &h, L);
    if (!inRect(px, py, x, y, w, h)) continue;
    if (pages > 1) {
      studioFavPage = (uint16_t)((studioFavPage + pages + dir) % pages);
      sfxPlay(SFX_TAP);
    }
    return true;
  }
  return false;
}

static bool studioTapExtra(int px, int py, const StudioLayout &L, TrainerCard &c, const CardProgress &p) {
  int x, y, w, h;
  for (int dir = -1; dir <= 1; dir += 2) {
    extraTitleArrow(dir, &x, &y, &w, &h, L);
    if (!inRect(px, py, x, y, w, h)) continue;
    c.title = (uint8_t)((c.title + CARD_TITLES + dir) % CARD_TITLES);
    studioHint[0] = 0;
    studioChanged();   // a locked title is stored, and shows as ROOKIE (rule 4)
    return true;
  }
  for (int i = 0; i < CARD_STK_COUNT - 1; i++) {
    extraStickerRect(i, &x, &y, &w, &h, L);
    if (!inRect(px, py, x, y, w, h)) continue;
    const uint8_t id = (uint8_t)(i + 1);
    const CardGoal g = cardStickerGoal(id);
    if (!cardGoalMet(g, p)) { cardGoalText(g, studioHint, sizeof(studioHint)); sfxPlay(SFX_DENY); return true; }
    studioHint[0] = 0;
    if (forkCardToggleSticker(id, p)) studioChanged();
    else { snprintf(studioHint, sizeof(studioHint), "%s", FT(FS_TC_STICKERS_FULL)); sfxPlay(SFX_DENY); }
    return true;
  }
  extraMottoRect(&x, &y, &w, &h, L);
  if (inRect(px, py, x, y, w, h)) { openKeyboardFor(KB_MOTTO); sfxPlay(SFX_TAP); return true; }
  return false;
}

// A sticker on the preview: the one under the finger moves to its next spot.
static bool studioTapPreview(int px, int py, const StudioLayout &L) {
  const CardLayout C = cardLayout(L.cardX, L.cardY, CARD_W);
  TrainerCard &c = forkCardEdit();
  for (int i = CARD_STICKERS - 1; i >= 0; i--) {   // the top-most first
    if (!c.sticker[i]) continue;
    int sx, sy;
    cardSpotXY(C, c.spot[i], &sx, &sy);
    if (inRect(px, py, sx - 4, sy - 4, CARD_STK_SIZE + 8, CARD_STK_SIZE + 8)) {
      forkCardMoveSticker((uint8_t)i);
      studioChanged();
      return true;
    }
  }
  return false;
}

void cardStudioTap(int px, int py) {
  const StudioLayout L = studioLayout();
  TrainerCard &c = forkCardEdit();
  const CardProgress p = forkCardProgress(pet);
  if (studioTitleAsk) {   // the question is modal: its two buttons, nothing under it
    int x, y, w, h;
    uiStudioAskButton(0, &x, &y, &w, &h);
    if (inRect(px, py, x, y, w, h)) {   // CHANGE IT: back to the title's arrows
      studioTitleAsk = false;
      studioTab = STUDIO_TAB_EXTRA;
      studioHint[0] = 0;
      sfxPlay(SFX_TAP);
      return;
    }
    uiStudioAskButton(1, &x, &y, &w, &h);
    if (inRect(px, py, x, y, w, h)) { closeCardStudio(); sfxPlay(SFX_TAP); }   // KEEP IT
    return;
  }
  if (inRect(px, py, L.doneX, L.doneY, L.doneW, L.doneH)) {
    sfxPlay(SFX_TAP);
    leaveCardStudio();
    return;
  }
  for (int i = 0; i < STUDIO_TABS; i++)
    if (inRect(px, py, L.cardX + i * (L.tabW + 8), L.tabY, L.tabW, L.tabH)) {
      studioTab = (uint8_t)i;
      studioHint[0] = 0;
      sfxPlay(SFX_TAP);
      return;
    }
  if (studioTapPreview(px, py, L)) return;
  switch (studioTab) {
    case STUDIO_TAB_LOOK: studioTapLook(px, py, L, c); break;
    case STUDIO_TAB_CARD: studioTapCard(px, py, L, c, p); break;
    case STUDIO_TAB_FAVS: studioTapFavs(px, py, L, c); break;
    default: studioTapExtra(px, py, L, c, p); break;
  }
}

// For tests: aim at things without a copy of the layout.
void uiStudioTabRect(int i, int *x, int *y, int *w, int *h) {
  const StudioLayout L = studioLayout();
  *x = L.cardX + i * (L.tabW + 8); *y = L.tabY; *w = L.tabW; *h = L.tabH;
}
void uiStudioBodyRect(int i, int *x, int *y, int *w, int *h) { lookBodyRect(i, x, y, w, h, studioLayout()); }
void uiStudioPartRect(int i, int *x, int *y, int *w, int *h) { lookPartRect(i, x, y, w, h, studioLayout()); }
void uiStudioSwatchRect(int i, int *x, int *y, int *w, int *h) {
  const StudioLayout L = studioLayout();
  swatchRect(i, 8, lookSwatchY(L), x, y, w, h, L);
}
void uiStudioStickerRect(int i, int *x, int *y, int *w, int *h) { extraStickerRect(i, x, y, w, h, studioLayout()); }
void uiStudioMottoRect(int *x, int *y, int *w, int *h) { extraMottoRect(x, y, w, h, studioLayout()); }
void uiStudioDoneRect(int *x, int *y, int *w, int *h) {
  const StudioLayout L = studioLayout();
  *x = L.doneX; *y = L.doneY; *w = L.doneW; *h = L.doneH;
}
uint8_t uiStudioTab() { return studioTab; }
