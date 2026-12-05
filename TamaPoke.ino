// TamaPoke - tamagotchi pixel art inspirado en la gen 1
// para Waveshare ESP32-S3-Touch-AMOLED-1.75
//
// Librerias (Library Manager o repo de Waveshare):
//   - "GFX Library for Arduino" (moononournation), con soporte CO5300 QSPI
//   - "SensorLib" (Lewis He), driver tactil CST9217
//
// Placa: ESP32S3 Dev Module | Flash 16MB | PSRAM: OPI PSRAM | USB CDC On Boot: Enabled
//
// Los sprites y la tabla de especies se generan con tools/sprites.py (emit).

#include <Arduino.h>
#include <Wire.h>
#include "Arduino_GFX_Library.h"
#include "TouchDrvCSTXXX.hpp"
#include "pin_config.h"
#include "species.h"
#include "dex.h"
#include "types.h"
#include "moves.h"
#include "battle.h"
#include "deadline.h"
#include "trainers.h"
#include "link.h"
#include "linknow.h"
#include "backs.h"
#include "badges.h"
#include "avatars.h"
#include <stdarg.h>
#include <algorithm>
#include "party.h"
#include "collection_store.h"
#include "save.h"
#include "pet.h"
#include "items.h"
#include "inventory.h"
#include "wild.h"
#include "sdmon.h"
#include "rtcbat.h"
#include "imu.h"
#include "steps.h"
#include "nvsinfo.h"
#include "i18n.h"
#include "uifont.h"
#include "audio.h"
#include "fork.h"   // the Android fork's own state; inert on the board
#include "fork_adv.h"   // the fork's adventures (android/FEATURES_PLAN.md, Phase 12)
#include "fork_raidnet.h"   // ...with other players (plan step 12e)
#include "evo_rules.h"   // the fork's evolution conditions (EVC_*)
#include "fork_i18n.h"   // the fork's strings
#include "fork_acc_art.h"   // the accessories' pixel art (fork.h section 14)
#include "fork_ritual.h"   // the type ritual (section 19)
#include "power.h"
#include "blit.h"

// Version del firmware. Subir este numero en cada release (y manifest.json para
// el instalador web). Se muestra en la pantalla de ajustes y por serie al arrancar.
#define FW_VERSION "5.1.0"

// Antialiased bold Fredoka UI font renderer (uifont.h, SIL OFL 1.1; adapted from
// crenberries428/TamaPoke, MIT). Overrides write(buf, len) on Arduino_Canvas so
// every gfx->print() / printf() at textSize >= 2 draws smooth 4-bit alpha-blended
// glyphs inside the caller's [cursor_x, cursor_x + len * 6 * textsize_x] box.
// ANDROID FORK: the phone's canvas (defined below). On the board they are the
// panel's own -- 466 rows, round, no origin -- so the glyphs land exactly where
// they always did; on a phone a page drawn at an origin (uiOrigin()) carries
// its text with it, rows past 466 exist, and there is no bezel chord to fit.
extern int16_t gPanelH, gGfxOriginY;
extern bool gPanelRound;
class UiCanvas : public Arduino_Canvas {
public:
  using Arduino_Canvas::Arduino_Canvas;

  static int measureUi(const UiFont &f, const uint8_t *s, size_t len) {
    int w = 0;
    for (size_t i = 0; i < len; i++)
      if (s[i] >= 32 && s[i] < 127) w += f.g[s[i] - 32].adv;
    return w;
  }

  size_t write(const uint8_t *buf, size_t len) override {
    if (!buf || !len) return 0;
    // Stay on the 5x7 bitmap path for size-1 micro-labels or non-ASCII bytes.
    if (textsize_x <= 1) {
      for (size_t i = 0; i < len; i++) Arduino_Canvas::write(buf[i]);
      return len;
    }
    for (size_t i = 0; i < len; i++) {
      if (buf[i] < 32 || buf[i] >= 127) {
        for (size_t j = 0; j < len; j++) Arduino_Canvas::write(buf[j]);
        return len;
      }
    }
    const int monoW = (int)len * 6 * textsize_x;
    const int monoH = 7 * textsize_y;
    // Choose the bold Fredoka size that matches textsize_x, stepping down only if
    // a long string would overflow its allocated box or the round panel chord.
    static const UiFont *const LADDER[] = { &UIF_TINY, &UIF_SMALL, &UIF_MID, &UIF_BIG, &UIF_HUGE };
    int idx = (textsize_x >= 5) ? 4 : (textsize_x == 4) ? 3 : (textsize_x == 3) ? 2 : 1;
    int cyMid = cursor_y + monoH / 2;
    int dy = cyMid - 233;
    int maxChord = (abs(dy) < 228) ? (int)(2.0f * sqrtf((float)(228 * 228 - dy * dy))) - 16 : 440;
    if (!gPanelRound) maxChord = LCD_WIDTH - 16;   // a rectangle's rows are all full width
    int maxW = (len >= 11) ? (monoW + 18) : (monoW + 32);
    if (maxW > maxChord) maxW = maxChord;
    while (idx > 0 && measureUi(*LADDER[idx], buf, len) > maxW) idx--;
    const UiFont &f = *LADDER[idx];
    const int propW = measureUi(f, buf, len);
    int x = cursor_x + (monoW - propW) / 2;
    int baseY = cursor_y + gGfxOriginY + (monoH + f.ascent) / 2;
    uint16_t *fb = getFramebuffer();
    const int fr = textcolor >> 11, fg = (textcolor >> 5) & 63, fb_ = textcolor & 31;
    for (size_t k = 0; k < len; k++) {
      const UiGlyph &g = f.g[buf[k] - 32];
      for (int j = 0; j < g.h; j++) {
        int py = baseY + g.yo + j;
        if (py < 0 || py >= gPanelH) continue;
        for (int i = 0; i < g.w; i++) {
          int n = j * g.w + i;
          uint8_t a = (f.bits[g.off + (n >> 1)] >> ((n & 1) ? 0 : 4)) & 15;
          if (!a) continue;
          int px = x + g.xo + i;
          if (px < 0 || px >= LCD_WIDTH) continue;
          uint16_t &dst = fb[(size_t)py * LCD_WIDTH + px];
          if (a == 15) dst = textcolor;
          else {
            uint16_t bg = dst;
            int r = (bg >> 11) + (fr - (bg >> 11)) * a / 15;
            int gg = ((bg >> 5) & 63) + (fg - ((bg >> 5) & 63)) * a / 15;
            int b = (bg & 31) + (fb_ - (bg & 31)) * a / 15;
            dst = (uint16_t)((r << 11) | (gg << 5) | b);
          }
        }
      }
      x += g.adv;
    }
    cursor_x += monoW;
    return len;
  }
};

Arduino_DataBus *bus = new Arduino_ESP32QSPI(
  LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
Arduino_CO5300 *panel = new Arduino_CO5300(
  bus, LCD_RESET, 0 /*rotation*/, LCD_WIDTH, LCD_HEIGHT, 6, 0, 0, 0);
// Framebuffer completo en PSRAM: dibujamos todo y hacemos flush() (sin parpadeo)
Arduino_Canvas *gfx = new UiCanvas(LCD_WIDTH, LCD_HEIGHT, panel);

TouchDrvCST92xx touch;
Pet pet;

// sprite animado de la SD para la especie actual (si existe el archivo)
SdMon mon;          // sprite B/N (respaldo y minijuego si no hay PMD)
PmdMon pmd;         // sprite PMD multi-accion (pantalla principal)
PmdMon evoPmd;      // forma anterior, solo durante el parpadeo de evolucion
int16_t monFor = -2;
bool monShinyFor = false;
uint8_t monFormFor = 0;   // ANDROID FORK (12f): the kept form pmd holds, 0 = the species
uint32_t monKey(const PartyMon &m);   // beside creatureThumb(), below; the FORM console command

// comportamiento del bicho en pantalla
struct PetBeh {
  uint8_t mode = 0;     // 0 idle, 1 paseo, 2 gesto one-shot
  uint8_t act = PMD_IDLE;
  uint32_t t0 = 0;      // inicio de la animacion en curso
  uint64_t until = 0;   // fin del estado actual
  float x = 233, targetX = 233;
} beh;
#define PET_GROUND 304  // linea de suelo de la mascota
PmdMon galleryPmd;  // sprite grande de la vista detalle de la galeria (PMD/TPK2, legal)

// galeria pokedex
bool galleryOpen = false;
bool galleryDirty = false;
// 16 to a page, and the Pokedex is browsed ONE REGION AT A TIME. Three
// generations flat is 25 pages of swiping to reach Hoenn, which is not a
// Pokedex, it is a scroll. A vertical swipe changes region and a horizontal one
// pages within it, so nothing is ever more than ten pages from the front.
// ALL is deliberately not offered here -- it is the thing being replaced.
#define GAL_PER_PAGE 16
#define GAL_REGIONS (REGION_COUNT - 1)          // the real regions, not ALL
#define GAL_LO (REGIONS[galleryRegion % GAL_REGIONS].lo)
#define GAL_HI (REGIONS[galleryRegion % GAL_REGIONS].hi)
#define GAL_SPAN (GAL_HI - GAL_LO + 1)
#define GAL_PAGES ((GAL_SPAN + GAL_PER_PAGE - 1) / GAL_PER_PAGE)
uint8_t galleryRegion = 0;
// Both the Pokedex and the gym ladder now open on a REGION CHOOSER rather than
// dropping you into whichever region was last viewed. The vertical swipe that
// changes region still works, but it is invisible, so on its own it meant the
// Johto and Hoenn content looked absent.
bool galleryPick = false;
bool gymPick = false;
uint8_t rpickPage = 0;      // the region chooser is paged; shared by all 3 modes
uint8_t galleryPage = 0;    // GAL_PAGES paginas de GAL_PER_PAGE
// ---------------------------------------------------------------------------
// POKEDEX FILTERS. A view setting, so RAM only -- deliberately NO save field:
// every one of these is derived from data the save already holds, and a filter
// somebody left on is not worth a migration or a line in the backup.
//
// RAISED and CAUGHT ARE GENUINELY DIFFERENT SETS HERE, which is what makes both
// worth offering rather than being two names for one bit. registerSpecies() only
// ever fires for the LIVE creature -- on hatch, on a focus swap, on revive -- so
// a wild capture that went straight into the box has never touched dexReg. The
// dex knows what you have RAISED; the party and box know what you HAVE.
// Separated Pokedex views: ALL (everything raised, hatched or caught), HATCHED
// (your eggs and what they became), CAUGHT (wild captures and what they became),
// and SHINY (shinies from any source). ALL / HATCHED / CAUGHT show the full
// region with silhouettes for missing entries; SHINY filters to shinies only.
enum : uint8_t { GFILT_ALL = 0, GFILT_HATCHED, GFILT_CAUGHT, GFILT_SHINY, GFILT_COUNT };
uint8_t galleryFilter = GFILT_ALL;
static inline uint8_t gvWhich() {
  return galleryFilter == GFILT_HATCHED ? DEXV_HATCHED
       : galleryFilter == GFILT_CAUGHT  ? DEXV_CAUGHT
                                        : DEXV_COMPLETE;
}
static inline bool gvShiny() { return galleryFilter == GFILT_SHINY; }
bool galleryMember(int16_t dex) { return pet.inDex(gvWhich(), gvShiny(), dex); }
// Published so view_test can walk every filter without keeping its own copy of
// how many there are -- a test that restates a count silently stops covering the
// mode somebody adds next.
uint8_t galleryFilterCount() { return GFILT_COUNT; }
#define GAL_VIEWS GFILT_COUNT
#define GAL_VBTN_Y 61
#define GAL_VBTN_H 21
#define GAL_VBTN_GAP 4
void galleryViewRect(uint8_t i, int *x, int *w);
int8_t galleryViewAt(int16_t x, int16_t y);
void uiGalleryFilterBand(int *top, int *bot);   // the view buttons' rows, both shapes
int16_t galleryDetail = 0;  // dex en vista detalle, 0 = rejilla

bool screenOff = false;       // pulsacion corta del boton PWR
// Cached from nvsLowOnSpace(), refreshed at boot and on the HEALTH heartbeat
// rather than every frame -- nvs_get_stats() is not free, and drawSaveWarning()
// runs on every render. See nvsinfo.cpp: a full partition is erased WHOLE on
// the next boot, so this is the only advance notice a player ever gets.
bool gNvsLow = false;
bool cardOpen = false;        // ficha del bicho (deslizar vertical)
bool kbOpen = false;
enum : uint8_t { KB_PET = 0, KB_TRAINER };
uint8_t kbTarget = KB_PET;          // teclado para renombrar al bicho
char nameBuf[12] = "";
uint8_t nameLen = 0;
#define CARD_PAGES 4   // profile, stats, moves, progress -- medals moved to
                       // the player card, where the totals already live
uint8_t cardPage = 0;         // 0 perfil, 1 stats+medallas
// ANDROID FORK: an EVOLUTION page after upstream's four (fork.h section 5),
// APPENDED so upstream's page numbers never move. Every place that counts the
// card's pages asks this, never CARD_PAGES.
// A WARDROBE page follows it (section 14), appended the same way.
static uint8_t cardPageCount() { return CARD_PAGES + (forkFeatures() ? 3 : 0); }   // ANDROID FORK: evolution, wardrobe, charms
// Menu overlay: opened by tapping the pet's name on the main screen. The
// horizontal swipe is already taken by the Pokedex (it pages through 10 pages
// internally), so a hub on that axis would be ambiguous; the header was inert
// and is the only free surface left.
bool menuOpen = false;
// ANDROID FORK: the help (fork.h section 18), opened from the phone's menu and
// once when a new save picks its starter. Never set on the board.
bool helpOpen = false;
uint8_t helpPage = 0;
// The menu's HELP tile: an index after CLOSE, so upstream's rows keep theirs.
#define MENU_HELP MENU_ROWS
#define MENU_W 280
// menuLayout() (an ANDROID FORK addition) reads MENU_X above where CX is
// defined; an identical redefinition there is allowed.
#define CX 233
#define MENU_X (CX - MENU_W / 2)
#define MENU_Y 56
#define MENU_H 354
#define MENU_ROW_H 44
#define MENU_ROW_GAP 4
// 7 rows by name: STATS / BAG / POKEDEX / JUKEBOX / SETTINGS / RETIRE / CLOSE.
// Panel spans (93..373) x (56..410), max corner radius ~226 <= 233 bezel.
enum : uint8_t { MENU_STATS = 0, MENU_BAG, MENU_DEX, MENU_JUKE, MENU_SETTINGS, MENU_RETIRE, MENU_CLOSE, MENU_ROWS };
#define MENU_DIM 128   // how dark the pet screen goes behind the open shade, /256
#define MENU_ROW_Y(i) (MENU_Y + 11 + (i) * (MENU_ROW_H + MENU_ROW_GAP))

// Jukebox modal, reached from MENU_JUKE. Active track comes from
// audioCurrentTrack() so a battle override never leaves a stale row lit.
bool jukeOpen = false;
uint8_t jukePage = 0;
#define JUKE_PER_PAGE 5
#define JUKE_PAGES ((TUNE_COUNT + JUKE_PER_PAGE - 1) / JUKE_PER_PAGE)
#define JUKE_ROW_H 48
#define JUKE_ROW_GAP 6
#define JUKE_ROW_Y(i) (90 + (i) * (JUKE_ROW_H + JUKE_ROW_GAP))
#define JUKE_NAV_Y 372
#define JUKE_NAV_H UI_TAP_MIN
#define JUKE_BEAT_MS 400.0f

// Party screen. partyPick != 0 means the newcomer needs a slot: the player
// either taps someone to replace or lets it go.
bool partyOpen = false;
bool partyPick = false;
bool handoverStored = false;  // collection committed; retry only the pet acknowledgement
bool focusBlocked = false;
uint8_t partyDetail = 0;   // 0 = the grid, else slot + 1
// The box, reached from the party screen. `boxSwapFrom` is the party slot
// waiting for something to trade with, 0 when nothing is pending.
bool boxOpen = false;
uint8_t boxPage = 0;
uint8_t boxSwapFrom = 0;   // party slot + 1, armed from the party side
uint16_t boxSel = 0;       // box slot + 1, armed from the box side
// How the box is ORDERED ON SCREEN. RAM only, like the Pokedex filter, and for a
// stronger reason: see boxSlotFor(). Sorting the array itself would rewrite half
// of a CRC'd checkpoint every time somebody glanced at the box.
enum : uint8_t { BSORT_SLOT = 0, BSORT_DEX, BSORT_LEVEL, BSORT_COUNT };
uint8_t boxSort = BSORT_SLOT;
uint8_t boxSortCount() { return BSORT_COUNT; }
// The box gets the same detail sheet the party has. Tapping a box slot used to
// yank the creature into the party immediately, which is a surprising amount to
// happen from one tap -- and left nowhere to put a RELEASE button.
uint16_t boxDetail = 0;       // box slot + 1 whose sheet is open
bool boxJumpOpen = false;
// The RELEASE confirm, on whichever sheet is up. One flag rather than two,
// because only one sheet can be open at a time and partyDetail/boxDetail
// already say which.
bool releaseConfirm = false;
#define BOX_PER_PAGE 6
uint64_t partyBannerUntil = 0;   // "<name> joined the party!"
char partyBannerName[14] = "";
// The party and box moved from a 2x3 grid to a RING; see partySlotPos(). A grid
// on a circle spends its corners on glass that is not there -- the old 150x70
// cells put the outer corners of the top and bottom rows within a few pixels of
// the bezel, and 70 px is 6.7 mm, under the finger floor, on a screen whose
// controls have been reported as hard to hit twice already. Six 104 px discs fit
// inside radius 181 with room to spare, and hand the middle of the panel to the
// hub instead of to two more cell corners.
#define PSLOT_CY 224       // the ring leaves a prompt band under the title and
#define PSLOT_RING 112     // clears the CLOSE bar below
#define PSLOT_R 50         // 100 px across -- 9.5 mm
// 94 px: the hub is the one control here that had room to reach the finger
// floor outright. The slots' inner edge is 62 px from the ring centre, so it
// can grow to 47 without touching them.
#define PSLOT_HUB_R 47
#define PSLOT_PROMPT_Y 68

bool clockOpen = false;       // pantalla de ajuste de hora (deslizar abajo)
int clockH = 12, clockM = 0;  // hora en edicion
// Settings is paged: 0 is the clock, 1 is sound/volume/brightness/language and
// the reset. Declared up here with the other screen state because openClock()
// resets both, and uiRimTarget() pages it -- both of which sit above the
// settings screen's own section.
#define CLOCK_PAGES 3   // the clock, the options, and GAME (speed, farewell, eggs)
uint8_t clockPage = 0;
// The reset confirm, on the settings screen. Its own flag rather than another
// choiceKind: that dialog is drawn over the MAIN screen, and this one is modal
// over settings.
bool resetConfirm = false;

// escena de bano: espuma sobre el bicho y limpieza al reventar
uint64_t bathUntil = 0;
bool gScrubPass = false;   // ANDROID FORK: run upstream's bath once a scrub is won (fork.h section 17)
bool bathPending = false;
struct { int16_t x, y; uint8_t r, ph; } bubbles[14];
uint64_t feedMenuUntil = 0;   // selector de comida abierto hasta este millis

// minijuego "toques": mantener la pokeball en el aire
bool gameOpen = false;
uint64_t gameOverUntil = 0;
// The ball game used to run until you missed three times or walked away, so a
// session had no length and the reward no shape. The bag is 10 s and the
// reaction test 15 s; this sits between them, and whichever comes first --
// the clock or three misses -- ends it.
#define GAME_MS 20000UL
uint64_t gameUntil = 0;
float ballX, ballY, ballVX, ballVY, gamePetX;
// On a phone the ball game draws every 16 ms while its physics still steps every
// GAME_TICK_MS, the board's frame period, which the gravity, bounce and chase
// constants are tuned to. The drawing sits between the last two steps (`P` is
// the step before) instead of jumping 85 ms at a time. On the board gameAlpha
// stays 1 and everything is drawn where it is, one step a frame, as ever.
#define GAME_TICK_MS 85
float ballPX, ballPY, gamePetPX;
uint32_t gameTickAt = 0;
float gameAlpha = 1.0f;
uint8_t gameScore, gameMisses;
float hitX, hitY;             // ultimo golpe (anillo de impacto)
uint32_t hitTime = 0;
bool gameNewHi = false;

// The type quiz. Declared here with the other minigame flags because loop()
// and uiCurrentScreen() read it thousands of lines before its own section.
bool memoOpen = false;

// saco de entrenamiento (entrena la fuerza)
bool sackOpen = false;
uint64_t sackUntil = 0, sackOverUntil = 0;
uint16_t sackHits = 0;
float sackShake = 0;
uint8_t sackGain = 0;
bool sackNewHi = false;
uint8_t sackTier = 0;   // ANDROID FORK: the bag's tier (forkTrainTier()), 0 on the board

// training submenu (the 5th icon): routes to the trainer for each stat.
// DEF has no minigame -- it rises on its own from good wellbeing -- so its row
// is informational and does not respond to a tap.
bool trainOpen = false;

// move picker, opened from the MOVES card page. Most learnsets are level 0, so
// a level-up "you learned a move" prompt would almost never fire -- the moveset
// is edited on demand instead.
bool movePickOpen = false;
uint8_t movePickSlot = 0;   // which of the 4 slots is being replaced
uint8_t movePickParty = 0;  // 0 = the live pet, else the party slot + 1
uint8_t movePickPage = 0;
bool evoPickOpen = false;
uint8_t evoPickPage = 0;
#define MOVE_ROW_Y(i) (96 + (i) * 58)
#define MOVE_PICK_PER_PAGE 5
#define MOVE_PICK_Y(i) (76 + (i) * 58)
#define EVO_PICK_PER_PAGE 3
#define EVO_PICK_ROW_H UI_TAP_FINGER
#define EVO_PICK_Y(i) (82 + (i) * (EVO_PICK_ROW_H + 4))
// level-up learn prompt: modal, and deliberately without a timeout -- it
// decides what the creature is for the rest of its life, and once banked into
// the party, forever.
#define LEARN_ROW_Y(i) (104 + (i) * 56)
#define LEARN_SKIP_Y 334

// ---------- battle ----------
// The move menu is a 2x2 grid rather than four stacked rows: the round panel
// has to fit both creatures, both HP bars and the menu, and four full-width
// rows do not leave room for the sprites.
bool battleOpen = false;

enum : uint8_t {
  SCR_STARTER = 0, SCR_REGION, SCR_GALLERY, SCR_DEXPICK, SCR_MOVEPICK, SCR_BOX,
  SCR_PARTY, SCR_KEYBOARD, SCR_CARD, SCR_PLAYER, SCR_CLOCK, SCR_GYM, SCR_GYMPICK,
  SCR_EXPLORE, SCR_LAN, SCR_PICK, SCR_BATTLE, SCR_WIN, SCR_LEARN, SCR_TRAIN, SCR_MENU,
  SCR_BAGSCR, SCR_GAME, SCR_JUKEBOX, SCR_MAIN, SCR_TRANSFER, SCR_MEDALS, SCR_EVOPICK,
  SCR_HELP,   // ANDROID FORK: the help (fork.h section 18); never on the board
  SCR_COUNT
};
extern const char *const SCREEN_NAME[SCR_COUNT];   // const is internal linkage in C++

// Declared HERE, above every use. tools/emu/build.sh generates a proto.h with
// every prototype at the top, so the emulator compiled these happily while
// arduino-cli -- which relies on the IDE's auto-prototyping and does not always
// produce one -- did not. A green emulator build is not proof the firmware
// builds; only arduino-cli is.
void bootReport();
uint8_t uiCurrentScreen();
// The gesture model, defined next to uiCurrentScreen() but used by handleTouch()
// ~1000 lines above it.
int uiTileIndex();
void uiTileGo(int i);
void onRim(int dir);
bool uiSwipePage(int dir);
bool uiPageDrag(int dx, int dy);
int uiSwipeAxis(int dx, int dy);
void uiBackKey();
// ANDROID FORK: set only while uiBackKey() runs -- the back arrow or the
// system Back, never a swipe. See uiGameSwipeHeld().
static bool gBackIntent = false;
// ANDROID FORK: on a phone a minigame is left by the back arrow or the system
// Back, never by a swipe. Its hits land at touch-down, so a fast tap that slid
// on the way to the next target lifted as a swipe and closed the game mid-
// session -- reported as the reaction test "crashing". False on the board,
// whose swipe exit is unchanged.
bool uiGameSwipeHeld();
// Smooth scrolling on a rectangle, defined at the end of the sketch where every
// screen's layout is in scope. All are no-ops on the round board.
void uiRimSetView(int v);
void uiScrollGrab(int16_t x, int16_t y, bool swallow);
void uiScrollMove(int16_t x, int16_t y);
bool uiScrollRelease();
void uiScrollTap(int16_t x, int16_t y);
void uiScrollStep();
// The phone's pull-down menu (see "the pull-down menu" below drawMenu()).
void uiMenuPullGrab(int x, int y, bool swallow);
void uiMenuPullMove(int dx, int dy);
bool uiMenuPullRelease(int dy, uint32_t dt);
void uiMenuPullStep();
bool uiMenuPullAnimating();
bool uiMenuPullBusy();
int uiMenuPullPx();
bool uiMenuCanPull();
void drawMenuShade(int dy, int dimStep);
bool uiScrollAnimating();
bool uiScrollRender();
float uiScrollFrac();
uint8_t uiRimPages();
uint8_t uiRimPage();
bool uiOnRim(int16_t x, int16_t y);
float uiRimAngle(int16_t x, int16_t y);
void uiDrawRimBar();
void uiChrome();

// ---------- the panel's shape ----------
//
// The board is a 466x466 circle and never changes any of this. A phone host
// (android/) makes the canvas TALLER and RECTANGULAR before setup() runs, and
// screens are converted to use that height one at a time:
//
//   a FULL-HEIGHT screen draws across the whole canvas;
//   every other screen draws in a 466 square centred on it, exactly as it
//   looks on the board, and the host continues that square's edge rows into
//   the bands above and below.
//
// RUNTIME values, not #ifdefs, for the reason gEmuDebug gives: the board build
// and the host build must compile the same code. On the board gPanelH is 466,
// so every offset below is 0 and every "tall" branch is dead.
int16_t gPanelH = LCD_HEIGHT;   // canvas height; a phone host raises it
bool gPanelRound = true;        // false: a rectangle, no bezel hides the corners
int16_t gInsetTop = 0;          // rows the host's system UI covers (camera cutout)
int16_t gInsetBot = 0;          // and at the bottom (gesture bar)
// A translation the host's canvas applies to every pixel drawn. The real
// Arduino_Canvas has no such thing and ignores it -- harmless, because on the
// board it is always 0. Set only through uiOrigin().
int16_t gGfxOriginY = 0;
// Set only while a full-height screen (the pet, a battle) draws a creature: it
// has room for a bigger one. Never set on the board.
bool gPetBoost = false;
// ANDROID FORK: set only while a phone screen draws a creature sized by what it
// paints and where it stands in its line (pmdLineScale()). Never set on the board.
bool gFitLine = false;
// ANDROID FORK (12k): a PMD silhouette's colour while set (a transform's white
// flicker); -1 keeps the board's INK_K. Never set on the board.
int32_t gPmdSilCol = -1;
// Where this frame's 466 square sits on the canvas, or -1 for a full-height
// frame. The host reads it to fill the bands around a square frame.
int16_t gFrameSquareY = 0;

// A rectangle has no rim. Paging there is a vertical drag along a strip at the
// right edge, the place a scrollbar lives on every phone, with the bar drawn in
// it over the same rows the arc covers on the board.
#define RIM_EDGE_W 44  // the strip's width
#define RIM_EDGE_PX 40 // px of drag per page
#define RIM_BAR_Y0 106 // the arc's vertical extent: CY - R*cos(55 deg)
#define RIM_BAR_Y1 415 //                          to CY + R*cos(35 deg)

// THE ONE TABLE of screens that use the full height. The drawing offset, the
// touch offset and the tests all ask this, never a list of their own (CLAUDE.md
// trap 1). A screen not listed keeps working, centred, exactly as before.
bool uiScreenTall(uint8_t scr) {
  switch (scr) {
    case SCR_MAIN: return true;
    case SCR_BATTLE: return true;
    case SCR_CARD: return true;     // board pages stacked, see uiStackColumn()
    case SCR_PLAYER: return true;
    case SCR_MEDALS: return true;   // board pages stacked, like the card
    // The grids, and a creature's sheet over them (monSheetLayout()).
    case SCR_PARTY: return true;    // a creature's sheet too, see monSheetLayout()
    case SCR_BOX: return true;
    // The lists: more rows a view (tallList()). The region chooser in all
    // three of its modes, and a Pokedex entry (dexEntryLayout()).
    case SCR_GYM: return true;
    case SCR_GYMPICK: return true;
    case SCR_DEXPICK: return true;
    case SCR_REGION: return true;
    case SCR_GALLERY: return true;
    case SCR_EXPLORE: return true;
    case SCR_BAGSCR: return true;
    case SCR_CLOCK: return true;    // both pages stacked, see uiClockTallOy()
    case SCR_KEYBOARD: return true; // bigger keys at the bottom, see kbLayout()
    case SCR_MENU: return true;     // a sheet at the bottom, see menuLayout()
    case SCR_PICK: return true;     // every candidate in one view, see pickTall()
    case SCR_MOVEPICK: return true; // a tallList() of bigger rows, see movePickTall()
    case SCR_LEARN: return true;    // the offer, your four, and SKIP, see learnTall()
    case SCR_WIN: return true;      // the battle's own shape, see winLayout()
    case SCR_TRAIN: return true;    // a sheet at the bottom, see trainLayout()
    case SCR_STARTER: return true;  // three big cards, see starterLayout()
    case SCR_LAN: return true;      // big buttons at the bottom, see lanLayout()
    case SCR_TRANSFER: return true; // the same three lines, larger, see transferLayout()
    // The minigames spread the board's layout down the canvas, see gameY().
    case SCR_GAME: return true;
    case SCR_HELP: return true;     // ANDROID FORK: a page of the canvas's height
    default: return false;
  }
}

// ---------- the minigames on a phone ----------
//
// The games are laid out on the board's 466 x 466 and their physics are tuned
// to it. On a phone that SAME layout is spread down the canvas: a board y maps
// to a canvas y (gameY), and what is drawn grows by half (gameR, gameTs), with
// every hit area asking the same functions as its drawing. x stays the board's
// -- the canvas is 466 wide -- so the ball's physics, and their timing, are
// untouched: it falls for as long as it always did, over a longer distance.
// On the board each of these is the identity, and its drawing is unchanged.
static bool gameTall() { return gPanelH > LCD_HEIGHT && uiScreenTall(SCR_GAME); }
int gameY(int y) {
  return gameTall() ? gInsetTop + y * (gPanelH - gInsetTop - gInsetBot) / LCD_HEIGHT : y;
}
float gameYf(float y) {
  return gameTall() ? gInsetTop + y * (float)(gPanelH - gInsetTop - gInsetBot) / LCD_HEIGHT : y;
}
int gameR(int n) { return gameTall() ? n * 3 / 2 : n; }
int gameTs(int n) { return gameTall() ? (n * 3 + 1) / 2 : n; }
// A horizontal offset from the centre, grown with everything else.
int gameXs(int x) { return gameTall() ? 466 / 2 + (x - 466 / 2) * 3 / 2 : x; }
// A centred line at board row y and board size ts. On a phone a line too wide
// for its grown size drops a size; never below the board's.
void gameTextC(const char *s, int y, int ts) {
  int t = gameTs(ts);
  while (t > ts && (int)strlen(s) * 6 * t > 466 - 32) t--;
  gfx->setTextSize(t);
  gfx->setCursor(466 / 2 - (int)strlen(s) * 3 * t, gameY(y));
  gfx->print(s);
}

// A short buzz on a hit, if the host has a vibrator (the phone). Nothing on the
// board. 0 is a hit, 1 a wrong answer.
void (*gHostHaptic)(uint8_t kind) = nullptr;
// ANDROID FORK: the kinds the phone knows (MainActivity.haptic()), and the one
// gate every buzz goes through: the settings switch (forkHapticsOn()). Nothing
// on the board, which has no host.
enum : uint8_t { HAPTIC_HIT = 0, HAPTIC_DENY = 1, HAPTIC_TICK = 2, HAPTIC_CONFIRM = 3 };
void uiHaptic(uint8_t kind) { if (gHostHaptic && forkHapticsOn()) gHostHaptic(kind); }
void gameBuzz(uint8_t kind) { uiHaptic(kind); }
// ANDROID FORK: polish Tier 2, defined at the end of this file (android/README.md
// § "Motion and feel"). Each answers the board's value, or does nothing, unless
// the canvas is the phone's.
bool uiPolishOn();
uint32_t uiPhonePeriod(uint32_t period, uint32_t now);
float uiWalkStep(uint32_t now);
bool uiBtlEaseSmooth();
void uiCareEase(const uint8_t real[4], float shown[4]);
int uiTabPillX(int tab, int targetX);
bool uiPressAt(int16_t *x, int16_t *y);
void uiButtonDenied(int i);
int uiButtonShakeDx(int i);
void drawAsleepNote(int y);
void drawButtonPhone(int i, bool off, bool away, int cx, int cy, int half, int is);
int uiButtonNudge();
void uiBoxDraw(int x, int y, int w, int h, int r, uint16_t fill);
void uiPillDraw(int x, int y, int w, int h, int r, uint16_t fill);
void uiBoxDrawL(int x, int y, int w, int h, int r, uint16_t fill, uint16_t line);
bool uiBuzzRect(int *x, int *y, int *w, int *h);
// ANDROID FORK: the world from the clock (fork.h section 11), defined at the end
// of this file. Each draws nothing, or answers the board's value, with the
// switch off.
bool forkDrawMoon(int cx, int cy, int r, uint16_t sky);
uint16_t forkSeasonSoil(uint16_t soil, uint8_t biome);
void forkDrawWorld(uint8_t biome, uint32_t now, bool night, uint16_t hill);
bool uiStandby();
void uiStandbyPoll(uint32_t now);
void renderStandby();
bool uiStandbyRect(int *x, int *y, int *w, int *h);
bool uiBdayChipRect(int *x, int *y, int *w, int *h);
void drawBdayChip();
// ANDROID FORK: the weather (fork.h section 12), likewise at the end.
void forkWeatherSky(uint16_t *top, uint16_t *bot, bool night, uint32_t now);
void forkDrawWeather(uint8_t biome, uint32_t now, bool night);
bool uiWeatherRect(int *x, int *y, int *w, int *h);
#define UI_SPLIT_GAP 12   // between the sound and buzz halves of one settings row
int8_t uiNextLeader(uint8_t region);
// Whether a given screen is drawn full height on THIS canvas. A layout asks
// this for its own screen rather than uiTall(), so a test (or a tap handler
// running before the screen has changed) gets the same answer as the draw.
static bool uiTallFor(uint8_t scr) { return gPanelH > LCD_HEIGHT && uiScreenTall(scr); }
bool uiTall() { return gPanelH > LCD_HEIGHT && uiScreenTall(uiCurrentScreen()); }
int uiSquareOy() { return (gPanelH - LCD_HEIGHT) / 2; }
// What a touch's y is shifted by, so a square screen's tap handlers see the
// coordinates they were written against.
int uiTouchOy() { return uiTall() ? 0 : uiSquareOy(); }
void uiOrigin(int oy) { gGfxOriginY = (int16_t)oy; }
// The canvas's own top and bottom rows in the CURRENT origin's coordinates.
// On the board 0 and 466. A background that must reach the edges of a taller
// canvas (the sky, a modal's dimming) asks these rather than assuming 466.
int uiCanvasTop() { return -gGfxOriginY; }
int uiCanvasBot() { return gPanelH - gGfxOriginY; }
// The page every menu-like screen starts from: the glass's disc on the board,
// the whole canvas on a rectangle -- where black corners would just be black
// wedges with nothing to hide them.
void uiPanelBg() {
  if (gPanelRound) {
    gfx->fillScreen(RGB565_BLACK);
    gfx->fillCircle(233, 233, 231, UI_BG_DAY);
  } else {
    gfx->fillScreen(UI_BG_DAY);
  }
}
// STACKED SCREENS. The creature card, the medals and the player card are the
// board's round pages laid one under another on a phone, every page's drawing
// and tap code unchanged. A page drawn for the disc leaves empty rows above and
// below its content -- the glass is narrow there -- so stacking whole 466 px
// squares, or fixed sections of them, put a wide gap between every two pages.
// The column (uiStackColumn() and below renderCardPage()) MEASURES the rows each
// page really draws and lays them end to end, STACK_GAP apart, as one list
// that scrolls by the pixel.
#define UI_FOOTER_H 64       // the board pages' dots row, which the overview keeps clear
#define STACK_GAP 28         // between two stacked pages, with a hairline in it
#define STACK_PAD 12         // above the first page and below the last
#define STACK_FOOT 12        // the column stops this far above the tab bar
// A screen on the tile axis keeps its axis dots at the bottom edge, so its
// footer sits above them. On a rectangle the dots are a tab bar instead
// (uiDrawTabBar), UI_TAB_H tall, and the footer sits above that.
int uiTileIndex();
#define UI_TAB_H 76
#define UI_NAV_RESERVE 56    // what the board's name-and-dot row keeps clear above the edge
bool uiTabBarOn();
static int uiStackNavH() {
  if (uiTileIndex() < 0) return 0;
  return uiTabBarOn() ? UI_TAB_H + 4 : UI_NAV_RESERVE - 20;
}
static int uiStackFooterH() { return UI_FOOTER_H + uiStackNavH(); }
bool uiStackColumn();
bool uiStackBand(int *top, int *bot);
float uiStackScrollPos();
void uiStackScrollSet(float pos);
bool uiStackSync();
uint8_t uiStackTopPage();
void uiStackForget();
bool uiStackBar(float *at, float *len);
int uiStackPageOy(uint8_t page);
int uiStackLocate(int y, int *ly);

// A LIST AT FULL HEIGHT: the gym ladder and the region chooser. n items share
// the rows between top and bot, in as few views as a pitch of at least
// TL_ROW_MIN allows, spread EVENLY across those views (13 leaders are 7 + 6,
// not 12 + 1). Both lists derive their page size from this; nothing types a
// row count. The rows stop short of the right-edge strip, which pages.
#define TL_X 24
#define TL_W (466 - TL_X - RIM_EDGE_W - 6)
#define TL_ROW_MIN 96
#define TL_ROW_GAP 14
struct TallList { int top, rows, pitch, h; };
static TallList tallList(int n, int top, int bot, int maxH) {
  TallList L;
  L.top = top;
  int fit = (bot - top) / TL_ROW_MIN;
  if (fit < 1) fit = 1;
  if (n < 1) n = 1;
  const int views = (n + fit - 1) / fit;
  L.rows = (n + views - 1) / views;
  L.pitch = (bot - top) / L.rows;
  if (L.pitch > maxH + TL_ROW_GAP) L.pitch = maxH + TL_ROW_GAP;
  L.h = L.pitch - TL_ROW_GAP;
  return L;
}

// THE PARTY AND BOX AT FULL HEIGHT. The board's ring is a circle's answer;
// on a rectangle the party is a 2x3 grid of big cards and the box a 3-wide
// grid showing several board pages at once. The hub becomes a pill (BOX on
// the party, the sort order in the box) and CLOSE sits above the tile dots.
// Draw and tap both come through partyTall(), via partySlotAt() and
// partyHubAt() -- the same two functions the ring answers through.
void uiBottomNav(int *navY, int *dotY);
struct PartyTallLayout {
  int titleY, promptY;
  int gridTop, cols, rows, cellW, cellH, gapX, gapY;
  int hubX, hubY, hubW, hubH;      // BOX on the party, sort in the box
  int closeX, closeY, closeW, closeH;  // party only
  int backY;                       // box only: the BACK hint
  int pagesPerView;                // box only: board pages per view
};
#define PT_GRID_X 22
#define PT_HUB_H 96   // over UI_TAP_FINGER, which tall_test holds it to
#define PT_BOX_ROW_MIN 112   // a box row's pitch never drops under this
static PartyTallLayout partyTall(bool box) {
  PartyTallLayout L = {};
  const int top = gInsetTop;
  L.titleY = top + 22;
  L.promptY = top + 60;
  L.gridTop = top + 86;
  L.gapX = 14;
  L.gapY = 14;
  L.cols = box ? 3 : 2;
  L.cellW = (466 - 2 * PT_GRID_X - (L.cols - 1) * L.gapX) / L.cols;
  L.hubW = 300;
  L.hubX = 233 - L.hubW / 2;   // CX, defined further down
  L.hubH = PT_HUB_H;
  int gridBot;
  if (!box) {
    int navY, dotY;
    uiBottomNav(&navY, &dotY);
    L.closeW = 300; L.closeX = 233 - L.closeW / 2;
    L.closeH = 64;
    L.closeY = dotY - 22 - L.closeH;
    L.hubY = L.closeY - 14 - L.hubH;
    gridBot = L.hubY - 20;
    L.rows = PARTY_SLOTS / L.cols;
    L.cellH = (gridBot - L.gridTop - (L.rows - 1) * L.gapY) / L.rows;
    if (L.cellH > 220) L.cellH = 220;
    L.pagesPerView = 1;
  } else {
    L.backY = gPanelH - gInsetBot - 34;
    L.hubY = L.backY - 16 - L.hubH;
    gridBot = L.hubY - 16;
    // as many whole board pages (two rows of three) as fit, never fewer than one
    const int pageRows = BOX_PER_PAGE / L.cols;
    const int avail = gridBot - L.gridTop + L.gapY;
    int ppv = avail / (pageRows * PT_BOX_ROW_MIN);
    if (ppv < 1) ppv = 1;
    while (ppv > 1 && (BOX_SLOTS / BOX_PER_PAGE) % ppv) ppv--;   // views tile the box
    L.pagesPerView = ppv;
    L.rows = ppv * pageRows;
    L.cellH = avail / L.rows - L.gapY;
    if (L.cellH > 150) L.cellH = 150;
  }
  return L;
}
static bool partyTallNow(bool *box) {
  const uint8_t s = uiCurrentScreen();
  if (box) *box = (s == SCR_BOX);
  return uiTall() && (s == SCR_PARTY || s == SCR_BOX);
}
// Cell i of the current grid, in canvas coordinates. False off the tall grid.
bool partyCellRect(int i, int *x, int *y, int *w, int *h) {
  bool box;
  if (!partyTallNow(&box)) return false;
  const PartyTallLayout L = partyTall(box);
  if (i < 0 || i >= L.cols * L.rows) return false;
  *x = PT_GRID_X + (i % L.cols) * (L.cellW + L.gapX);
  *y = L.gridTop + (i / L.cols) * (L.cellH + L.gapY);
  *w = L.cellW;
  *h = L.cellH;
  return true;
}
// How many box slots one view shows: a board page, or several on a phone.
uint8_t boxPerView() {
  bool box;
  if (!partyTallNow(&box) || !box) return BOX_PER_PAGE;
  return (uint8_t)(BOX_PER_PAGE * partyTall(true).pagesPerView);
}
// The first board page of the view boxPage is in. boxPage keeps its board
// meaning, like cardPage does, so it is aligned here rather than rescaled.
uint8_t boxViewPage() {
  const uint8_t ppv = boxPerView() / BOX_PER_PAGE;
  return (uint8_t)(boxPage / ppv * ppv);
}
uint8_t learnableList(uint8_t *out, uint8_t max);
uint8_t pickCandidates();
void renderEvoPick();
void evoPickTap(int16_t x, int16_t y);
bool evoPickRowRect(uint8_t row, int *x, int *y, int *w, int *h);
// Declared here because renderMonSheet() and the sheet's tap handlers use both
// ~4000 lines above where they are defined. The emulator generates a proto.h and
// would compile it either way; arduino-cli would not, and that has shipped once.
void uiConfirmRects(int *b1Top, int *b1Bot, int *b2Top, int *b2Bot);
void uiChoiceRect(int i, int *x, int *y, int *w, int *h);   // the choice dialog's buttons
bool uiChoiceTall();
void drawChoiceDialogTall();
// The phone's other confirm dialogs (drawPhoneDlg()), canvas coordinates.
void uiReleasePetRect(int i, int *x, int *y, int *w, int *h);
void drawReleasePetTall();
void uiSheetReleaseRect(bool fromBox, int i, int *x, int *y, int *w, int *h);
void uiResetRect(int i, int *x, int *y, int *w, int *h);
void drawSheetReleaseTall(const PartyMon &m);
void drawResetTall();
void renderParty();
void renderBox();
static void renderPartyTall();
bool forkPartyTap(int16_t x, int16_t y);   // ANDROID FORK: the farm tab (fork.h section 13)
static void renderBoxTall();
void renderMedals();
void drawSaveWarning();
// The bag and wild encounters are defined ~3000 lines below render() and the
// touch handler that reach them. arduino-cli does not always auto-prototype,
// and the emulator's generated proto.h would hide that -- see the note above.
// The phone's player overview hit tests, used by the tap handler ~3400 lines
// above their definition (same arduino-cli reason as above).
bool playerTallNameHit(int16_t x, int16_t y);
bool playerTallAvatarHit(int16_t x, int16_t y);
void renderBag();
void bagTap(int16_t x, int16_t y);
uint8_t bagPages();
uint8_t forkBagRows();   // ANDROID FORK: medicine and its shop, 0 on the board
void drawSickMark();     // ANDROID FORK: nothing on the board
void drawStepCount();    // ANDROID FORK: nothing on the board
int uiPetTopY();         // ANDROID FORK: the creature's head and middle (fork.h section 9)
int uiPetMidY();
void drawForkReact(int cx, int topY, uint32_t now);
void drawForkSay(int cx, int topY, uint32_t now);   // ANDROID FORK: a speech bubble (fork.h section 10)
void drawForkAcc(uint8_t a);   // ANDROID FORK: an accessory on the head last drawn (section 14)
void drawForkScrub();          // ANDROID FORK: the scrub's dirt (section 17)
void drawForkRitual(uint32_t now);   // ANDROID FORK: the type ritual (section 19)
static void ritZone(int *top, int *bot);   // ...where its fingers belong
static bool ritSparkTap(int x, int sy);   // ...its sparkle
static bool ritCloseHit(int x, int y);   // ...its close button
void ritualLoop(uint32_t now);            // ...and its clock
void onTap(int16_t x, int16_t y);   // ANDROID FORK: the scrub hands a CTA tap on (section 17)
void renderForkHelp();         // ANDROID FORK: the help (section 18)
void openForkHelp();
void closeForkHelp();
void startBath();
static bool wardrobeTap(int x, int y);   // ANDROID FORK: the card's wardrobe page (section 14)
static bool charmTap(int x, int y);     // ANDROID FORK: the card's charms page (fork_ritual.h)
bool forkStepsAskHit(int16_t x, int16_t y);   // ANDROID FORK: the steps page's button
// ANDROID FORK: expeditions (fork.h section 8), defined beside renderExplore().
// All of them are inert on the board.
bool forkExploreTap(int16_t x, int16_t y);
void renderForkExpedition();
void renderForkAdventure();   // ANDROID FORK: adventures (fork_adv.h), beside the expedition
bool forkAdvTap(int16_t x, int16_t y);
void drawForkExploreTabs();
void drawForkAway();
uint8_t btlBagPages();   // the battle bag, paged by the rim like every other list
bool startWildBattle(uint8_t region, bool hard);
PartyMon wildToPartyMon();
bool focusSwap(uint8_t slot);
bool clearHandover();
// Declared here because setup() calls it ~5000 lines above its definition, and
// arduino-cli does not always auto-prototype -- see the note at the top of this
// block. The emulator's generated proto.h would have hidden it.
void focusRecover();
// The GAME settings page (clockPage == 2) and random starters.
int gameStepAt(int r, int16_t x, int16_t y);
int uiGameRowY(int r);
int uiGameEggY();
int uiGameResetY();
bool gameEggAt(int16_t x, int16_t y);
bool gameResetAt(int16_t x, int16_t y);
void setStepCounter(bool on);
void drawStepPill();
bool mainPetHold(int16_t x, int16_t y);
int uiGameBtnX(int step);
void lifeSpanText(char *out, size_t cap);
void renderGameOptions();
void gameOptionsTap(int16_t x, int16_t y);
int16_t randomStarterIn(uint8_t region);
int16_t randomStarter();
// The Pokedex filter and the box's on-screen order. Both are reached by
// uiRimTarget(), ~4000 lines above where they are defined, because the number of
// PAGES now depends on them -- and both are non-static so a test can drive the
// firmware's own answer instead of recomputing it.
bool galleryPass(int16_t dex);
bool galleryMember(int16_t dex);
uint16_t galleryCount();
int16_t galleryAt(uint16_t visual);
uint8_t galleryPages();
const char *galleryFilterName();
void galleryClampPage();
void galleryViewRect(uint8_t i, int *x, int *w);
int8_t galleryViewAt(int16_t x, int16_t y);
void uiGalleryFilterBand(int *top, int *bot);   // the view buttons' rows, both shapes
// The type quiz. render() and onTap() reach these ~2000 lines above where they
// are defined, and arduino-cli does not always auto-prototype.
void startMemoGame();
void renderMemo();
bool memoTap(int16_t x, int16_t y);
void leaveMemo();
// The minigames' presses on a phone, where a hit lands at touch-down.
bool gamePress(int16_t x, int16_t y);
bool gameHit(int16_t x, int16_t y);
bool spdTap(int16_t x, int16_t y);
bool sackTap();
bool sackTapAt(int16_t x, int16_t y);
void quizOptRect(int i, int *x, int *y, int *w, int *h);
int quizOptAt(int16_t x, int16_t y);
uint16_t boxSlotFor(uint16_t visual);
bool boxHubHold(int16_t x, int16_t y);
void boxJumpRect(int dir, int *x, int *y, int *w, int *h);
const char *boxSortName();
uint8_t galleryFilterCount();
uint8_t boxSortCount();
// The derived personality's name, and today's checklist. Both are read by the
// card and the player screen, which sit either side of where they are defined.
const char *personalityName();
int uiGoalCount();
bool uiGoalMet(int i);
int uiGoalsMet();
void drawConfirmPanel(const char *q, const char *sub1, const char *sub2,
                      uint16_t subCol, const char *o1, uint16_t c1, uint16_t t1,
                      const char *o2, uint16_t c2, uint16_t t2);
void openJukebox();
bool jukeAudible();
void drawMusicNotes(uint32_t now);
void renderJukebox();
void jukeTap(int16_t x, int16_t y);
void jukeSwipe(int dir);
void jukeRowRect(int i, int *x, int *y, int *w, int *h);
void jukeNavRect(int which, int *x, int *y, int *w, int *h);
const char *tuneName(uint8_t t);
const char *const SCREEN_NAME[SCR_COUNT] = {
  "starter", "region", "gallery", "dexpick", "movepick", "box",
  "party", "keyboard", "card", "player", "clock", "gym", "gympick",
  "explore", "lan", "pick", "battle", "win", "learn", "train", "menu",
  "bag", "minigame", "jukebox", "main", "transfer", "medals", "evopick",
  "help"
};

// Badge art for a region, or nullptr when that region has none yet.
//
// NEVER `BADGES_ART[region % BADGE_REGIONS]`. The moment GYM_REGIONS outgrew
// BADGE_REGIONS -- which happened when Kalos landed and the upstream badge set
// stops at Unova -- 5 % 5 = 0 silently dressed Kalos in KANTO's badges, on both
// the win screen and the player card. A wrong badge is worse than an honest
// blank: it claims you won something you did not. The callers draw a
// placeholder instead, and static_assert below stops the array being indexed
// out of range whatever the two counts are.
static_assert(BADGE_REGIONS <= GYM_REGIONS,
              "more badge sheets than ladders -- BADGES_ART would be indexed by a region that does not exist");
static const BadgeArt *badgeArtFor(uint8_t region, uint8_t i) {
  if (region >= BADGE_REGIONS || i >= TRAINER_GYMS) return nullptr;
  return &BADGES_ART[region][i];
}

// Does this region have its own badge art? Split out with a primitive return
// type so the tests can ask: the emulator's genproto.py emits every prototype
// ABOVE the includes, where the BadgeArt struct does not exist yet.
bool badgeArtExists(uint8_t region, uint8_t i) { return badgeArtFor(region, i) != nullptr; }

Combatant btlYou, btlFoe;
bool btlOver = false;
bool btlWon = false;
bool btlNewBadge = false;
uint64_t btlWinUntil = 0;   // the win screen is up
// A trainer fight is a run of 1v1s: both sides queue their squad and the next
// one steps up when the current one faints. This is the whole difficulty curve
// -- no gating, just attrition, so one strong creature sweeps Brock and dies
// four deep into Lance.
// The ladder is now sequential: a leader opens once the previous one is beaten,
// tracked per difficulty so hard mode is its own run. This replaces the earlier
// "no gating, attrition is the gate" rule -- with both ladders level-capped,
// nothing stopped you opening with Lance and simply losing, which read as a
// dead end rather than a challenge.
// reaction test (trains SPEED)
bool spdOpen = false;
uint64_t spdUntil = 0, spdOverUntil = 0;
uint32_t spdBorn = 0;
int16_t spdX = 0, spdY = 0;
uint16_t spdHits = 0, spdMisses = 0;
uint8_t spdGain = 0;
uint8_t spdTier = 0;    // ANDROID FORK: the reaction test's tier (forkTrainTier()), 0 on the board
bool spdNewHi = false;

bool gymOpen = false;
bool gymHard = false;   // which ladder the list is showing

// LAN battle. `lanOpen` is the pairing screen; once both squads are known the
// normal battle screen takes over with btlLink set.
bool lanOpen = false;
Link lan;
// What the shared region chooser is being used FOR. It only changes the
// subtitle and whether there is a way back: at first boot every count would
// read zero, which tells the player nothing, and there is nowhere to go back to.
#define RPICK_FOR_GYMS  0
#define RPICK_FOR_DEX   1
#define RPICK_FOR_START 2
// Three rows is what the round panel fits above the BACK label. The dex now
// lists four regions and will list more, so the chooser PAGES rather than
// growing -- and every paged screen in this sketch has to be driven by
// swipe_test, which is why that test exists at all.
#define RPICK_PER_PAGE  3
extern uint8_t rpickPage;
static void renderRegionPick(uint8_t mode);   // the region chooser, defined below
// Not static: swipe_test drives these so it asks the FIRMWARE for the page
// count instead of recomputing it from its own copy of RPICK_PER_PAGE, which
// would prove the transcription rather than the screen.
uint8_t rpickRegions(uint8_t mode);           // rows this mode lists (gyms: 3)
uint8_t rpickPerPage(uint8_t mode);           // rows a view: 3, or more at full height
int rpickBackTop(uint8_t mode);               // a tap below this backs out
void rpickLanRect(int *x, int *y, int *w, int *h);   // tall_test taps it
uint8_t rpickPageCount(uint8_t mode);
uint8_t rpickModeNow();                       // which chooser is up, 0xFF for none
uint8_t rpickModeNow();                       // which chooser is up, or 0xFF
static bool rpickSwipe(int dir);              // true if it handled the gesture
// NOT static: explore_test drives it, because the sprite-pack gate it enforces
// now covers the gym ladders as well and a greyed row that still answered a tap
// is exactly the fault that change fixes.
int regionPickTap(int16_t x, int16_t y, uint8_t mode);
static void drawEggRegion();          // defined with the egg screen helpers
static int eggRegionTap(int16_t x, int16_t y);
static void drawBtlBack();
static void btlLinkPoll();   // defined with the battle code, called from render()
static void btlSwitchTo(uint8_t i);
static void btlResolve(uint8_t yourMove);
// The peer's whole team, kept live. A trainer's replacements are built fresh
// from TRAINERS[] because they only ever arrive once; a linked opponent can
// switch OUT and back IN, so its creatures have to remember how battered they
// are. Host side only -- the guest takes absolute health off the wire.
Combatant btlFoeSquad[TRAINER_TEAM_MAX];
uint8_t btlFoeSquadN = 0;
uint8_t btlMyAct = 0;        // host: our own action, latched until theirs lands
// Which ladder the gym screen and the current fight belong to. The battle keeps
// its own copy so that leaving the gym list mid-fight cannot retarget the badge.
// The BOX button on the party screen. It was 150x32 with a pixel-exact hit
// test, which is a small target on a round panel -- reported as hard to press,
// same complaint as the battle grid. Now bigger AND padded: the drawn size grew
// too, so the button looks like the size it actually is rather than hiding a
// generous hit area behind a small graphic.
// The smallest a button may be. Three separate "hard to hit" reports -- the
// battle grid's bottom row, the party screen's BOX, and the LAN button -- were
// all the same mistake: a control sized to fit its label rather than a finger.
//
// 44 is the number everyone quotes, but it is 44 POINTS. This panel is 466 px
// across 1.75 in = 266 ppi, so a pixel is 0.095 mm and 44 px is 4.2 mm, under
// half a fingertip. It survives as the HARD FLOOR because several laid-out
// screens cannot grow without being redesigned, but nothing new may use it.
#define UI_TAP_MIN 44
// 9 mm -- what watchOS and Wear OS both land on -- in this panel's pixels.
// Every control laid out from here on is held to THIS by hit_test.
#define UI_TAP_FINGER 94

// THE MENU, both shapes. On the board it is the panel the bezel allows
// (MENU_*). On a rectangle it is a sheet across the width, its rows at the
// list pitch and CLOSE last, nearest the thumb; the dimmed pet screen above it
// is the tap-outside way out, as it is on the board. Draw, tap and the tests
// all read this, so the rows cannot answer somewhere they are not drawn.
struct MenuLayout {
  int x, y, w, h, rowX, rowW, rowH, pitch, row0, textSize;
  // The phone's pull-down shade (shade == true): the tiles (every row above
  // RETIRE) in two columns, RETIRE across the width under them, and the handle strip (the CLOSE row)
  // along the shade's bottom edge.
  bool shade;
  int tileW, tileH, gap, retY, retH, hdlY, hdlH;
};
#define MENU_TALL_X 20
static MenuLayout menuLayout() {
  MenuLayout L;
  L.shade = false;
  L.tileW = L.tileH = L.gap = L.retY = L.retH = L.hdlY = L.hdlH = 0;
  if (!uiTallFor(SCR_MENU)) {
    L.x = MENU_X; L.y = MENU_Y; L.w = MENU_W; L.h = MENU_H;
    L.rowX = MENU_X + 12; L.rowW = MENU_W - 24; L.rowH = MENU_ROW_H;
    L.pitch = MENU_ROW_H + MENU_ROW_GAP; L.row0 = MENU_Y + 11; L.textSize = 2;
    return L;
  }
  // A shade hanging from the top edge, pulled down from the pet screen
  // (menuPull*) or dropped by a tap on the header. Its top corners are off
  // the canvas; the bottom ones are rounded. Tiles are finger-sized.
  L.shade = true;
  L.x = 0; L.y = 0; L.w = 466;
  L.gap = 12;
  L.rowX = MENU_TALL_X; L.rowW = 466 - 2 * MENU_TALL_X;
  L.tileW = (L.rowW - L.gap) / 2;
  L.tileH = 120;
  L.row0 = gInsetTop + 16;
  // MENU_RETIRE tiles, plus the fork's HELP tile beside the odd one out
  const int tiles = MENU_RETIRE + (forkFeatures() ? 1 : 0);
  L.retY = L.row0 + (tiles + 1) / 2 * (L.tileH + L.gap);
  L.retH = UI_TAP_FINGER;
  L.hdlY = L.retY + L.retH + 6;
  L.hdlH = 48;
  L.h = L.hdlY + L.hdlH;
  L.rowH = L.tileH; L.pitch = L.tileH + L.gap;
  L.textSize = 3;
  return L;
}
// How many rows the menu answers taps on: upstream's, and on the phone with
// the switch on the shade's HELP tile (ANDROID FORK, fork.h section 18).
int uiMenuRowCount() { return MENU_ROWS + (forkFeatures() && menuLayout().shade ? 1 : 0); }
// A row by name, for the tests: upstream inserts rows (JUKEBOX moved RETIRE
// and CLOSE down one), so a test that types an index aims at the wrong one.
int uiMenuRowNamed(const char *n) {
  static const char *const NAMES[] = { "stats", "bag", "dex", "jukebox", "settings", "retire", "close", "help" };
  static_assert(MENU_STATS == 0 && MENU_BAG == 1 && MENU_DEX == 2 && MENU_JUKE == 3 && MENU_SETTINGS == 4 &&
                MENU_RETIRE == 5 && MENU_CLOSE == 6 && MENU_HELP == 7, "NAMES follows the menu's order");
  for (int i = 0; i < (int)(sizeof(NAMES) / sizeof(NAMES[0])); i++)
    if (!strcmp(NAMES[i], n)) return i;
  return -1;
}
void uiMenuRowRect(int i, int *x, int *y, int *w, int *h) {
  const MenuLayout L = menuLayout();
  if (L.shade) {
    int rx = L.rowX, ry, rw = L.rowW, rh;
    // ANDROID FORK: HELP is the tile after the last one (fork.h section 18)
    const int t = i == MENU_HELP ? MENU_RETIRE : i;
    if (t < MENU_RETIRE || (i == MENU_HELP && forkFeatures())) {
      rx = L.rowX + (t % 2) * (L.tileW + L.gap);
      ry = L.row0 + (t / 2) * (L.tileH + L.gap);
      rw = L.tileW; rh = L.tileH;
      // a tile alone on its line takes the whole width
      if (t % 2 == 0 && t + 1 >= MENU_RETIRE + (forkFeatures() ? 1 : 0)) rw = L.rowW;
    } else if (i == MENU_RETIRE) {
      ry = L.retY; rh = L.retH;
    } else {   // CLOSE is the handle strip, the shade's whole width
      rx = 0; rw = 466; ry = L.hdlY; rh = L.hdlH;
    }
    if (x) *x = rx;
    if (y) *y = ry;
    if (w) *w = rw;
    if (h) *h = rh;
    return;
  }
  if (x) *x = L.rowX;
  if (y) *y = L.row0 + i * L.pitch;
  if (w) *w = L.rowW;
  if (h) *h = L.rowH;
}
void uiMenuPanelRect(int *x, int *y, int *w, int *h) {
  const MenuLayout L = menuLayout();
  *x = L.x; *y = L.y; *w = L.w; *h = L.h;
}

// THE MOVE PICKER AT FULL HEIGHT: the title at the top, the page number and
// BACK at the bottom, and the learnable moves as a tallList() between them.
// The list is sized for this creature's own learnset, which does not change
// while the picker is open, so the views come out even.
struct MovePickTallLayout { int titleY, pageY, backY; TallList rows; };
static MovePickTallLayout movePickTall() {
  MovePickTallLayout L;
  L.titleY = gInsetTop + 22;
  L.backY = gPanelH - gInsetBot - 40;
  L.pageY = L.backY - 40;
  uint8_t all[64];
  L.rows = tallList(learnableList(all, sizeof(all)), L.titleY + 50, L.pageY - 16, 104);
  return L;
}
uint8_t movePickPerPage() {
  return uiTallFor(SCR_MOVEPICK) ? (uint8_t)movePickTall().rows.rows : MOVE_PICK_PER_PAGE;
}
void uiMovePickRowRect(int i, int *x, int *y, int *w, int *h) {
  if (uiTallFor(SCR_MOVEPICK)) {
    const TallList R = movePickTall().rows;
    *x = TL_X; *y = R.top + i * R.pitch; *w = TL_W; *h = R.h;
    return;
  }
  *x = 70; *y = MOVE_PICK_Y(i); *w = 326; *h = 50;
}

// THE LEARN PROMPT AT FULL HEIGHT. The question at the top, then the move on
// offer drawn as a full row -- its type and power, which the board has no room
// for and which is what the decision turns on -- then the four you know, any
// of which it replaces, and SKIP at the bottom, nearest the thumb. Not paged,
// so the rows may use the whole width.
struct LearnTallLayout { int headY, offerY, offerH, skipY, skipH; TallList rows; };
#define LT_X 24
#define LT_W (466 - 2 * LT_X)
static LearnTallLayout learnTall() {
  LearnTallLayout L;
  L.headY = gInsetTop + 22;
  L.offerY = L.headY + 34;
  L.offerH = 96;
  L.skipH = 96;
  L.skipY = gPanelH - gInsetBot - 40 - L.skipH;
  L.rows = tallList(4, L.offerY + L.offerH + 40, L.skipY - 24, 104);
  // The four are the buttons, so they sit just above SKIP, by the thumb; any
  // spare height goes between them and the offer, which it separates.
  L.rows.top = L.skipY - 24 - (4 * L.rows.pitch - TL_ROW_GAP);
  return L;
}
void uiLearnRowRect(int i, int *x, int *y, int *w, int *h) {
  if (uiTallFor(SCR_LEARN)) {
    const TallList R = learnTall().rows;
    *x = LT_X; *y = R.top + i * R.pitch; *w = LT_W; *h = R.h;
    return;
  }
  *x = 70; *y = LEARN_ROW_Y(i); *w = 326; *h = 50;
}
void uiLearnSkipRect(int *x, int *y, int *w, int *h) {
  if (uiTallFor(SCR_LEARN)) {
    const LearnTallLayout L = learnTall();
    *x = LT_X; *y = L.skipY; *w = LT_W; *h = L.skipH;
    return;
  }
  *x = 70; *y = LEARN_SKIP_Y; *w = 326; *h = 44;
}

// The LAN battle button on the gym region chooser.
#define LANBTN_W 190
#define LANBTN_H UI_TAP_MIN
#define LANBTN_X (233 - LANBTN_W / 2)
#define LANBTN_Y 336

// The BOX button is the hub in the middle of the party ring now (PSLOT_HUB_R),
// so it has no rectangle of its own any more.
// CLOSE sits below BOX with a real gap between them. They used to touch at
// y=372, and BOX's padding then reached to 380 -- so the top of CLOSE was
// inside BOX's hit area and taps there opened the box instead of closing the
// screen. Padding one button into its neighbour just moves the problem along.
#define PARTYCLOSE_Y 376
#define PARTYCLOSE_H UI_TAP_MIN
#define PARTYCLOSE_X 133
#define PARTYCLOSE_W 200

// The confirm panel, in ONE place. Three callers draw it -- the evolve/farewell/
// retire dialog on the main screen, and letting a banked creature go from the
// party or box sheet -- and hit_test asserts against the same numbers through
// uiConfirmRects(). Copies of this geometry in the tap handler are exactly how
// a YES button ends up somewhere the drawing is not.
#define CONFIRM_X 73
#define CONFIRM_Y 156
#define CONFIRM_W 320
#define CONFIRM_H 188
#define CONFIRM_BTN_X 93
#define CONFIRM_BTN_W 280
#define CONFIRM_BTN_H 52
#define CONFIRM_B1_Y 206
#define CONFIRM_B2_Y 268

// The two buttons on the party/box detail sheet. The primary action owns the
// panel centre. Party: MAKE ACTIVE / TO BOX. Box: TO PARTY / RELEASE.
//
// THEY ARE NOT EQUAL HALVES, and that is the whole point. The first version
// centred the pair on 233 with a dead gap between them -- which put the gap at
// the CENTRE OF THE PANEL, the one place a thumb naturally lands, so BRING BACK
// "did not work" and was reported as broken. Worse, every build up to v3.5 drew
// BRING BACK as a FULL-WIDTH button centred exactly there, so muscle memory
// aimed straight at the dead zone.
//
// The primary action now owns the centre. RELEASE is narrower, offset right,
// and still over UI_TAP_MIN -- it is irreversible, so it should be reachable
// but never the thing you hit by aiming at the middle. The gap between them is
// wider than before, not narrower.
#define PDET_BTN_Y 326
#define PDET_BTN_H 64
#define PDET_L_X 64
#define PDET_L_W 200
#define PDET_R_X 282
#define PDET_R_W 120
static_assert(PDET_L_X < 233 && 233 < PDET_L_X + PDET_L_W,
              "the panel centre must land on the sheet's PRIMARY button, not between the two");
static_assert(PDET_R_X > PDET_L_X + PDET_L_W + 8,
              "the destructive button needs a real dead gap before it");

uint8_t gymRegion = 0;
uint8_t btlRegion = 0;
#define TRAINERS (TRAINER_SETS[gymRegion % GYM_REGIONS].list)
#define BTL_TRAINERS (TRAINER_SETS[btlRegion % GYM_REGIONS].list)
bool gShowAllAvatars = false;  // emulator screenshot aid, never set on hardware
// Emulator-only console commands. A RUNTIME FLAG, not a #ifdef, and deliberately:
// tests/run.sh compiles these same sources twice -- once with g++ for the
// emulator and once with arduino-cli for the board -- and treats any divergence
// between the two as the bug it is hunting. A -D would give the firmware build
// different code to compile, which is exactly what that check exists to catch.
// So the board COMPILES this and simply never sets the flag; main_sdl.cpp does.
// Same shape as gShowAllAvatars above, for the same reason.
bool gEmuDebug = false;
bool btlPetIn = false;       // was the live pet in the squad?
uint8_t btlTrainGain = 0;    // what the win trained, for the win screen
uint8_t btlTrainWhich = 0;
ItemKey btlWinItem = ITEM_NONE;  // item dropped on gym/E4 victory
bool btlLink = false;      // this fight is against another device
// ANDROID FORK (12f): one TRANSFORM a battle, and whether the move screen's
// TRANSFORM toggle is armed. Never set on the board (fork_adv.h).
bool btlFormUsed = false;
bool btlFormArmed = false;
bool btlLinkHost = false;
static bool gymUnlocked(uint8_t idx, bool hard) {
  return idx == 0 || pet.hasBadge(gymRegion, idx - 1, hard);
}

// Team select. Candidate 0 is the live pet, 1..PARTY_SLOTS are the banked
// members, so one bitmask covers the whole pool.
bool pickOpen = false;
// The team picker serves the gym ladder and the LAN screen both. PICK_LAN is
// not a trainer index: squadCap() already returns an uncapped six for anything
// past the roster, which is what a LAN battle wants -- two players who know
// each other can bring what they like.
#define PICK_LAN 0xFF
static void lanOffer(bool host);
uint8_t pickTrainer = 0;
bool pickHard = false;
// Which region the picker was opened FOR, snapshotted when it opens -- the same
// arrangement as btlRegion, and for the same reason. gymRegion belongs to the
// chooser and the player can move it; anything the picker decides has to keep
// pointing at the ladder it was opened from. Forgetting to fill in btlRegion is
// what sent Brock's Onix into every region's gym (issue #4), so the two reads
// this alias replaces are the same shape one screen earlier.
uint8_t pickRegion = 0;
#define PICK_TRAINERS (TRAINER_SETS[pickRegion % GYM_REGIONS].list)
bool lanWantHost = true;   // which button opened the picker
uint16_t squadMask = 0xFFFF;   // everything, until the player says otherwise
uint8_t pickPage = 0;
#define PICK_PER_PAGE 6
#define PICK_CELL_W 150
#define PICK_CELL_H 74
#define PICK_X(i) (78 + ((i) % 2) * (PICK_CELL_W + 10))
#define PICK_Y(i) (86 + ((i) / 2) * (PICK_CELL_H + 6))
#define PICK_GO_Y 350
// BACK beside FIGHT on the team-select screen. There was no way out of it but a
// swipe, which is invisible -- the same complaint as everywhere else.
#define PICK_BTN_W 155
#define PICK_BTN_H UI_TAP_MIN
#define PICK_BACK_X (233 - PICK_BTN_W - 7)
#define PICK_GO_X (233 + 7)
// TEAM SELECT AT FULL HEIGHT. A live pet and six banked members are seven
// candidates, so on a phone they all fit one view as a 2-column grid of big
// cards: the typing is the reason this screen exists, so it is drawn at a size
// you can read. BACK and FIGHT sit at the bottom, nearest the thumb. A shorter
// canvas keeps fewer rows and pages, with the page size derived, not typed.
struct PickTallLayout {
  int titleY, subY, gridTop, cols, rows, cellW, cellH, gapX, gapY;
  int btnY, btnH, backX, goX, btnW, dotY;
};
#define PKT_X 22
#define PKT_CELL_MIN 120
#define PKT_CELL_MAX 160
static PickTallLayout pickTall() {
  PickTallLayout L;
  L.titleY = gInsetTop + 22;
  L.subY = L.titleY + 36;
  L.gridTop = L.subY + 34;
  L.cols = 2;
  L.gapX = 14; L.gapY = 14;
  L.cellW = (466 - 2 * PKT_X - L.gapX) / 2;
  L.btnH = 96;
  L.btnY = gPanelH - gInsetBot - 40 - L.btnH;
  L.btnW = (466 - 2 * PKT_X - L.gapX) / 2;
  L.backX = PKT_X;
  L.goX = PKT_X + L.btnW + L.gapX;
  L.dotY = L.btnY - 22;
  const int avail = L.dotY - 22 - L.gridTop;
  const int need = (PARTY_SLOTS + 1 + L.cols - 1) / L.cols;   // every candidate
  int fit = (avail + L.gapY) / (PKT_CELL_MIN + L.gapY);
  if (fit < 1) fit = 1;
  L.rows = need < fit ? need : fit;
  L.cellH = (avail - (L.rows - 1) * L.gapY) / L.rows;
  if (L.cellH > PKT_CELL_MAX) L.cellH = PKT_CELL_MAX;
  return L;
}
uint8_t pickPerPage() {
  if (!uiTallFor(SCR_PICK)) return PICK_PER_PAGE;
  const PickTallLayout L = pickTall();
  return (uint8_t)(L.cols * L.rows);
}
// Where candidate cell i of the current view is, and BACK/FIGHT: both shapes.
void uiPickCellRect(int i, int *x, int *y, int *w, int *h) {
  if (!uiTallFor(SCR_PICK)) {
    *x = PICK_X(i); *y = PICK_Y(i); *w = PICK_CELL_W; *h = PICK_CELL_H;
    return;
  }
  const PickTallLayout L = pickTall();
  *x = PKT_X + (i % L.cols) * (L.cellW + L.gapX);
  *y = L.gridTop + (i / L.cols) * (L.cellH + L.gapY);
  *w = L.cellW; *h = L.cellH;
}
void uiPickButtonRect(bool go, int *x, int *y, int *w, int *h) {
  if (!uiTallFor(SCR_PICK)) {
    *x = go ? PICK_GO_X : PICK_BACK_X; *y = PICK_GO_Y; *w = PICK_BTN_W; *h = PICK_BTN_H;
    return;
  }
  const PickTallLayout L = pickTall();
  *x = go ? L.goX : L.backX; *y = L.btnY; *w = L.btnW; *h = L.btnH;
}
bool playerOpen = false;
// One badge page per gym region. Three ladders will not fit on one page, and
// the page you are on IS the region -- no extra control needed. Derived from
// GYM_REGIONS rather than written out, so adding a ladder adds its own page.
uint8_t playerPage = 0;
#define PLAYER_PAGES GYM_REGIONS
// The creature's own screen, between the trainer card and the team: TODAY's
// checklist first, the rim turns to its medals. Both are about the creature in
// front of you, where the trainer card is about you.
bool medalsOpen = false;
uint8_t medalsPage = 0;
#define MEDALS_PAGES 2
// ANDROID FORK: a third page, the step counter (fork.h section 7), appended so
// upstream's two keep their numbers. MEDALS_PAGES on the board.
static uint8_t medalsPageCount() { return MEDALS_PAGES + (forkFeatures() ? 1 + forkAlbumPages() : 0); }
#define playerBadgeRegion (playerPage % GYM_REGIONS)
uint8_t gymPage = 0;
#define GYM_ROWS 5
#define GYM_ROW_Y(i) (110 + (i) * 50)
#define GYM_ROW_H 44
#define GYM_ROW_INSET 18   // how far a row stops short of the glass, so the
                           // arc scrollbar at RIM_BAR_R has its own lane
void gymRowRect(int i, int *x, int *y, int *w, int *h);
// LAN remains attached to the trainer ladder; Explore is a peer destination on
// the tile axis and no longer hides behind GYMS.
#define GYMBTN_Y 380
#define GYMBTN_W 190
#define GYMBTN_H UI_TAP_MIN
#define GYMBTN_X (CX - GYMBTN_W / 2)
int8_t btlTrainer = -1;      // index into TRAINERS, -1 = a one-off fight
bool btlHard = false;
Combatant btlSquad[TRAINER_TEAM_MAX + 1];
uint8_t btlSquadN = 0, btlSquadAt = 0;
uint8_t btlFoeAt = 0;

// ---------------------------------------------------------------------------
// The bag, and wild encounters.
bool exploreOpen = false;
bool exploreHard = false;
// ANDROID FORK: explore's EXPEDITION tab is showing (fork.h section 8).
bool forkExpMode = false;
uint8_t forkExpSite = 0, forkExpLen = 1;   // what the tab has chosen, not saved
// ANDROID FORK: explore's ADVENTURE tab is showing (fork_adv.h, plan Phase 12c).
bool forkAdvMode = false;
uint8_t exploreRegion = 0xFF;
#define EXPLORE_REGION_X 78
#define EXPLORE_REGION_Y 170
#define EXPLORE_REGION_W 310
#define EXPLORE_REGION_H UI_TAP_FINGER
#define EXPLORE_REGION_ARROW_W UI_TAP_FINGER
#define EXPLORE_DIF_Y 272
#define EXPLORE_DIF_H UI_TAP_MIN
#define EXPLORE_BTN_X 78
#define EXPLORE_BTN_Y 326
#define EXPLORE_BTN_W 310
#define EXPLORE_BTN_H 72
#define EXPLORE_BTN_PAD 11
// Explore in both shapes. On the board, the constants above. At full height the
// scene fills the canvas the way the pet's does, the title stays at the top,
// and the three controls stack at the bottom where a thumb is: region, then
// difficulty, then EXPLORE nearest the hand. Draw and tap both read this.
struct ExploreLayout {
  int groundY;    // full height: the canvas row the scene's horizon lands on
  int titleX, titleY, titleW, titleH;
  int iconY, iconScale;
  int regX, regY, regW, regH;
  int difY, difH;
  int btnX, btnY, btnW, btnH;
};
static ExploreLayout exploreLayout() {
  ExploreLayout L;
  if (!uiTallFor(SCR_EXPLORE)) {
    L.groundY = -1;
    L.titleX = 78; L.titleY = 28; L.titleW = 310; L.titleH = 54;
    L.iconY = 88; L.iconScale = 5;
    L.regX = EXPLORE_REGION_X; L.regY = EXPLORE_REGION_Y;
    L.regW = EXPLORE_REGION_W; L.regH = EXPLORE_REGION_H;
    L.difY = EXPLORE_DIF_Y; L.difH = EXPLORE_DIF_H;
    L.btnX = EXPLORE_BTN_X; L.btnY = EXPLORE_BTN_Y;
    L.btnW = EXPLORE_BTN_W; L.btnH = EXPLORE_BTN_H;
    return L;
  }
  int navY, dotY;
  uiBottomNav(&navY, &dotY);
  const int x = 24, w = 466 - 2 * 24;
  L.titleX = x; L.titleW = w; L.titleH = 64; L.titleY = gInsetTop + 14;
  L.btnX = x; L.btnW = w; L.btnH = 100;
  L.btnY = navY - 30 - L.btnH;
  L.difH = 64;
  L.difY = L.btnY - 20 - L.difH;
  L.regX = x; L.regW = w; L.regH = 110;
  L.regY = L.difY - 20 - L.regH;
  // the horizon a little above the controls, so they sit on the ground
  L.groundY = L.regY - 60;
  L.iconScale = 8;
  L.iconY = (L.titleY + L.titleH + L.regY - 60) / 2 - 8 * L.iconScale;
  return L;
}
bool bagOpen = false;
uint8_t bagPage = 0;
#define BAG_PER_PAGE 5
#define BAG_ROW_Y(i) (112 + (i) * 58)

// A wild fight is a different fight, not a trainer fight with a flag: a ball
// works, the foe can run, and RUN is a roll rather than a certainty. Every one
// of those is asked through btlWild, so there is no second opinion about what
// kind of battle is on screen.
bool btlWild = false;
// The wild creature's durable state, kept BESIDE the Combatant because a
// Combatant carries no IVs and none of what a stored record needs. Without it a
// capture would have to re-roll the individual it just caught, and the creature
// you fought would not be the creature you kept.
int16_t wildDex = 0;
uint8_t wildLvl = 1;
uint8_t wildIv[4] = { 0, 0, 0, 0 };   // atk, def, spe, hp
bool wildShiny = false;
bool wildCaught = false;
// What a win handed over, for the settlement lines on the win screen.
ItemKey wildDrops[4] = { ITEM_NONE, ITEM_NONE, ITEM_NONE, ITEM_NONE };
uint8_t wildDropN = 0;
uint8_t btlBagPage = 0;
uint32_t btlCoinGain = 0;   // ANDROID FORK: what the last win paid, for the win screen

// Animation. Deliberately built on the thumbnails the screen already draws
// rather than on PmdMon: three PmdMon blobs are live already, and the battle
// has to stay graceful on a board with no SD at all (S_NO_SPRITES). Index 0 is
// you, 1 is the foe.
uint64_t btlLungeUntil[2] = { 0, 0 };   // acted: leans toward the opponent
uint64_t btlHitUntil[2] = { 0, 0 };     // was hit: jitters and flashes
uint16_t btlHpShown[2] = { 0, 0 };      // bars ease toward the real value
// Two streamed sprites, so the creatures can actually swing and flinch. They
// cost ~135 KB of PSRAM each on average and are freed when the fight ends. The
// player's side is NOT the global `pmd`: the active creature may be a banked
// party member rather than the live pet.
PmdMon btlPmd[2];
int16_t btlPmdDex[2] = { 0, 0 };
// A faint used to swap the next creature in instantly, inside the same call
// that resolved the turn -- which is why it felt like a jump cut. The swap is
// now deferred: the fainted one drops out of frame, and the replacement slides
// in only once the player dismisses that message.
uint64_t btlFaintUntil[2] = { 0, 0 };
uint64_t btlEnterUntil[2] = { 0, 0 };
int8_t btlSwapWho = -1;        // 0 = your side, 1 = the foe's, -1 = nothing due
#define BTL_FAINT_MS 700
#define BTL_ENTER_MS 420
// battle menu: 0 = FIGHT/POKEMON, 1 = the moves, 2 = the switch list
uint8_t btlMenu = 0;
#define BTL_LUNGE_MS 260
#define BTL_HIT_MS 420
// ANDROID FORK: room for a whole turn's lines on the phone, which plays them
// back; the board still stops at 6 (btlSay).
#define BTL_MSG_MAX 12
char btlMsg[BTL_MSG_MAX][40];
uint8_t btlMsgCount = 0;   // queued lines; a tap shows the next
// THE battle screen's geometry. The board's numbers are the square ones below;
// on a phone's full-height canvas the grid grows to finger size and sits near
// the bottom edge, within thumb reach, and the scene takes the height above it.
// Drawing, hit-testing and the tests all read this one struct, so the two
// shapes cannot disagree about where a cell is (CLAUDE.md trap 1).
struct BtlLayout {
  int cellW, cellH, gap, gridX, gridY;   // the 2x2 grid
  int backX, backY, backW, backH;        // the BACK bar under it
  int sceneBot;                          // where the flat lower band starts
};
bool uiBattleTall() { return gPanelH > LCD_HEIGHT && uiScreenTall(SCR_BATTLE); }
static BtlLayout btlLayout() {
  BtlLayout L;
  if (!uiBattleTall()) {
    L.cellW = 160; L.cellH = 54; L.gap = 8; L.gridX = 69; L.gridY = 270;
    L.backW = 190; L.backH = UI_TAP_MIN; L.backX = 233 - 190 / 2; L.backY = 396;
    L.sceneBot = 254;
    return L;
  }
  const int margin = 20, bottom = gPanelH - gInsetBot - margin;
  L.gap = 12;
  L.cellW = (466 - 2 * margin - L.gap) / 2;
  L.cellH = 96;                    // ~14 mm on a 6.8in phone, like the pet's buttons
  L.backW = 240; L.backH = 64;
  L.backX = 233 - L.backW / 2; L.backY = bottom - L.backH;
  L.gridX = margin;
  L.gridY = L.backY - margin - (2 * L.cellH + L.gap);
  L.sceneBot = L.gridY - 24;
  return L;
}
#define BTL_CELL_W (btlLayout().cellW)
#define BTL_CELL_H (btlLayout().cellH)
#define BTL_GRID_X (btlLayout().gridX)
#define BTL_GRID_Y (btlLayout().gridY)
#define BTL_GRID_GAP (btlLayout().gap)
#define BTL_GRID_W (BTL_CELL_W * 2 + BTL_GRID_GAP)
#define BTL_GRID_H (BTL_CELL_H * 2 + BTL_GRID_GAP)
#define BTL_CELL_X(i) (BTL_GRID_X + ((i) % 2) * (BTL_CELL_W + BTL_GRID_GAP))
#define BTL_CELL_Y(i) (BTL_GRID_Y + ((i) / 2) * (BTL_CELL_H + BTL_GRID_GAP))
// A cell's two-line contents (a name over a chip or a count) were laid out in
// the board's 54 px; in a taller cell they are centred instead.
#define BTL_CELL_PAD_Y ((BTL_CELL_H - 54) / 2)

// A cell's HIT area is bigger than the cell that is drawn. On the board the two
// bottom buttons were much harder to hit than the top two: the drawn cells are
// only 44 px tall, there was an 8 px dead gap between the rows, and everything
// below the bottom row was dead too -- so a finger landing low, or a touch panel
// reading a few pixels high, missed entirely. Nothing else is tappable in this
// area while the grid is open, so the slop costs nothing.
//
// The gap between the two rows and the two columns is split down the middle, and
// the bottom row additionally claims the empty space beneath it.
// Half the gap, so the hit boxes tile: 4 on the board.
#define BTL_HIT_PAD (BTL_GRID_GAP / 2)
// The bottom row keeps extra room downward, but not so much that it reaches the
// BACK bar below it -- the mistake made once already with BOX and CLOSE.
#define BTL_HIT_BOTTOM (BTL_HIT_PAD > 6 ? BTL_HIT_PAD : 6)
// BACK, under the grid: the move and switch screens had no way out except
// choosing something.
// The gym list's EASY/HARD pill. It was 24 px tall, which is half a fingertip.
// Sits between the title and the first leader row. At 72 with a 44 px height it
// ran to 116 and overlapped the first row, which begins at 110 -- introduced
// when the pill was enlarged to a real tap target.
#define GYMDIF_Y 60
#define GYMDIF_H UI_TAP_MIN
#define BTL_BACK_W (btlLayout().backW)
#define BTL_BACK_H (btlLayout().backH)
#define BTL_BACK_X (btlLayout().backX)
#define BTL_BACK_Y (btlLayout().backY)

// ANDROID FORK (12f): may the creature out now TRANSFORM? A kept Mega or G-Max
// (forkSquadForm()), once a battle, never against another device (the peer
// would not know it), and never in a HARD gym fight, where the level and team
// caps exist so a raised creature cannot simply overpower the leader. Always
// false on the board: canForm is only ever set with forkFeatures() on. Draw and
// tap both ask this, so a hidden button can never still be pressed.
bool btlCanTransform() {
  return forkFeatures() && btlYou.canForm && !btlYou.form && !btlYou.fainted() &&
         !btlFormUsed && !btlLink && !(btlTrainer >= 0 && btlHard) && !btlOver;
}
// The BACK bar, and beside it the TRANSFORM toggle when there is one. Only the
// move screen ever splits the bar, so every other screen -- and the board,
// always -- keeps it exactly where it was.
static bool btlFormShown() { return btlMenu == 1 && btlCanTransform(); }
static void btlBackRectNow(int *x, int *y, int *w, int *h) {
  *x = BTL_BACK_X; *y = BTL_BACK_Y; *w = BTL_BACK_W; *h = BTL_BACK_H;
  if (!btlFormShown()) return;
  // Tall: the grid's own width, halved. Square: 210 px, what the round glass
  // allows at the bar's bottom edge (half-chord 107 at y=440).
  const int total = uiBattleTall() ? BTL_GRID_W : 210, gap = 10;
  *x = 233 - total / 2;   // CX, defined further down
  *w = (total - gap) / 2;
}
void uiBtlFormRect(int *x, int *y, int *w, int *h) {
  btlBackRectNow(x, y, w, h);
  *x += *w + 10;
}
#define BTL_HIT_X0(i) (BTL_CELL_X(i) - BTL_HIT_PAD)
// The far edges stop one pixel short so the four boxes TILE: the gap between
// two cells is split down the middle with no pixel left over and none shared.
#define BTL_HIT_X1(i) (BTL_CELL_X(i) + BTL_CELL_W + BTL_HIT_PAD - 1)
#define BTL_HIT_Y0(i) (BTL_CELL_Y(i) - BTL_HIT_PAD)
#define BTL_HIT_Y1(i) (BTL_CELL_Y(i) + BTL_CELL_H - 1 + \
                       ((i) / 2 ? BTL_HIT_BOTTOM : BTL_HIT_PAD))

// Which cell a point falls in, or -1. Exposed (not static) so a test can sweep
// the panel and prove there are no dead pixels between the cells -- the bug that
// made the bottom row hard to press was a gap, not a wrong rectangle.
int btlCellIndexAt(int16_t x, int16_t y);

// Used by BOTH the move grid and the switch grid. They had a copy each of the
// same rectangle test, which is exactly how two halves of one control drift.
static inline bool btlCellHit(int i, int16_t x, int16_t y) {
  return x >= BTL_HIT_X0(i) && x <= BTL_HIT_X1(i) &&
         y >= BTL_HIT_Y0(i) && y <= BTL_HIT_Y1(i);
}
// The training menu, now FOUR rows: the type quiz joins the three stat
// trainers. Retuned rather than stretched -- at the old 56 px pitch a fourth row
// would end at y 442, and the panel is bounded by the glass, not by taste.
//
// The panel is 312 wide, so its corners sit 156 from the centre, and the BOTTOM
// pair is what binds: sqrt(233^2 - 156^2) = 173, so the panel cannot reach past
// y = 233 + 173 = 406. At 326 tall it ends at 404 and its worst corner is at
// radius 231 of 233. The first attempt at this was 332 tall and put those corners
// at 236 -- off the glass, which is the mistake the gym ladder made before
// uiSafeHalfWidthFor() existed, so the numbers above are checked rather than
// judged. Rows are UI_TAP_MIN tall with a 10 px gap.
#define TRAIN_X (CX - 156)
#define TRAIN_Y 78
#define TRAIN_W 312
#define TRAIN_H 326
#define TRAIN_ROW_H UI_TAP_MIN
#define TRAIN_ROW_GAP 10
#define TRAIN_ROW_Y(i) (TRAIN_Y + 46 + (i) * (TRAIN_ROW_H + TRAIN_ROW_GAP))
// FOUR, and referred to by name: the tap handler used to compare `i` against
// literals, which is how removing an icon once silently made BATH the wake button.
#define TRAIN_ROWS 4
#define TRAIN_ROW_ATK 0
#define TRAIN_ROW_SPE 1
#define TRAIN_ROW_DEF 2
#define TRAIN_ROW_MEMO 3

// Settings page 2's rows. See the essay above renderClockOptions().
#define SET_ROWS 5
#define SET_ROW_H UI_TAP_MIN
#define SET_ROW_GAP 10
#define SET_ROW_Y(i) (92 + (i) * (SET_ROW_H + SET_ROW_GAP))
#define SET_ROW_INSET 16
#define SET_SOUND 0
#define SET_VOL   1
#define SET_BRIGHT 2
#define SET_LANG  3
#define SET_STEPS 4
int uiSetStepsRow() { return SET_STEPS; }   // for tall_test, never a copied number

// The type quiz (it took the memory game's place). See the essay above startMemoGame().
#define QUIZ_MS 20000UL      // one clock for the whole game, like the ball game
#define QUIZ_LIVES 3         // ...or three mistakes, whichever comes first
#define QUIZ_OPTS 3          // three attacking types, exactly one super effective
#define QUIZ_FLASH_MS 450    // how long a right / wrong answer shows before the next
#define QUIZ_OPT_W 240
#define QUIZ_OPT_H 54
#define QUIZ_OPT_Y(i) (168 + (i) * (QUIZ_OPT_H + 10))

// Today's care checklist rows. See the essay above renderPlayerGoals().
#define GOAL_ROW_H UI_TAP_MIN
#define GOAL_ROW_GAP 8
#define GOAL_ROW_Y(i) (104 + (i) * (GOAL_ROW_H + GOAL_ROW_GAP))

// las 9 especies con sprite propio en flash (respaldo sin SD): dex -> indice
int flashIdxForDex(int16_t dex) {
  static const int8_t IDX[10] = { -1, 3, 4, 5, 0, 1, 2, 6, 7, 8 };
  return (dex >= 1 && dex <= 9) ? IDX[dex] : -1;
}

#define CX 233  // centro de la pantalla redonda
#define CY 233

// THE TRAINING SUBMENU, both shapes -- the menu's arrangement (menuLayout()).
// On the board it is the panel above. On a rectangle it is a sheet across the
// width at the bottom, nearest the thumb, its rows finger-sized with the label
// at size 3 and a thicker bar, and the dimmed pet screen above is the
// tap-outside way out. Draw, tap and the tests all read this.
struct TrainLayout {
  int x, y, w, h, rowX, rowW, rowH, pitch, row0;
  int titleY, titleSize, labelDy, barDy, barH, hintY, textSize;
};
static TrainLayout trainLayout() {
  TrainLayout L;
  if (!uiTallFor(SCR_TRAIN)) {
    L.x = TRAIN_X; L.y = TRAIN_Y; L.w = TRAIN_W; L.h = TRAIN_H;
    L.rowX = TRAIN_X + 18; L.rowW = TRAIN_W - 36; L.rowH = TRAIN_ROW_H;
    L.pitch = TRAIN_ROW_H + TRAIN_ROW_GAP; L.row0 = TRAIN_ROW_Y(0);
    L.titleY = TRAIN_Y + 20; L.titleSize = 2;
    L.labelDy = 8; L.barDy = 30; L.barH = 10;
    L.hintY = TRAIN_Y + TRAIN_H - 22; L.textSize = 1;
    return L;
  }
  L.x = MENU_TALL_X; L.w = 466 - 2 * MENU_TALL_X;
  L.rowX = L.x + 18; L.rowW = L.w - 36;
  L.titleSize = 3; L.textSize = 2;
  // 18 margin + the title + 22, the rows, then 16 + the hint + 18 margin
  const int head = 18 + 8 * L.titleSize + 22, foot = 16 + 8 * L.textSize + 18;
  const int bot = gPanelH - gInsetBot - 40;
  // Finger-sized rows unless the sheet would climb over the header band; a
  // short canvas shrinks them instead, never below the board's own.
  const int room = bot - (gInsetTop + 94 + 24) - head - foot + TL_ROW_GAP;
  L.rowH = room / TRAIN_ROWS - TL_ROW_GAP;
  if (L.rowH > UI_TAP_FINGER) L.rowH = UI_TAP_FINGER;
  if (L.rowH < TRAIN_ROW_H) L.rowH = TRAIN_ROW_H;
  L.pitch = L.rowH + TL_ROW_GAP;
  L.h = head + TRAIN_ROWS * L.pitch - TL_ROW_GAP + foot;
  L.y = bot - L.h;
  L.titleY = L.y + 18;
  L.row0 = L.y + head;
  // the label and the bar share the row's height: 3/16 above the label, the
  // bar a fifth of the row, sitting as far under the label as the label is down
  L.labelDy = L.rowH * 3 / 16;
  L.barH = L.rowH / 5;
  L.barDy = L.rowH - L.labelDy - L.barH;
  L.hintY = L.row0 + TRAIN_ROWS * L.pitch - TL_ROW_GAP + 16;
  return L;
}
void uiTrainRowRect(int i, int *x, int *y, int *w, int *h) {
  const TrainLayout L = trainLayout();
  if (x) *x = L.rowX;
  if (y) *y = L.row0 + i * L.pitch;
  if (w) *w = L.rowW;
  if (h) *h = L.rowH;
}
void uiTrainPanelRect(int *x, int *y, int *w, int *h) {
  const TrainLayout L = trainLayout();
  *x = L.x; *y = L.y; *w = L.w; *h = L.h;
}
#define UI_R 233   // the glass is a CIRCLE, and every full-width layout must ask
#define HEADER_NAME_Y 52
#define HEADER_NAME_H 24
#define PET_CY 202  // centro vertical del sprite

// Half the usable width at row y: the chord of the panel at that height.
//
// A layout that picks ONE width for every row is wrong twice -- it wastes the
// middle, where the full 466 px is available, and it hangs the corners of its
// top and bottom rows off the glass. Both had shipped: the gym ladder drew five
// identical 326 px rows over y 110..374, where the real chord runs 448 down to
// 372. Derive it, never restate it; this is the only place the circle is solved.
int uiSafeHalfWidth(int y) {
  // A rectangle is as wide at every row; keep clear of the page strip on the
  // right edge (RIM_EDGE_W), which is where paging lives there.
  if (!gPanelRound) return UI_R - RIM_EDGE_W;
  int dy = y - CY;
  if (dy <= -UI_R || dy >= UI_R) return 0;
  return (int)sqrtf((float)(UI_R * UI_R - dy * dy));
}

// The narrower of the two chords a box spanning y0..y1 must fit inside. A
// rounded row is widest at its vertical middle, but its CORNERS are what leave
// the circle, so it has to be sized by its worst edge rather than its centre.
int uiSafeHalfWidthFor(int y0, int y1) {
  int a = uiSafeHalfWidth(y0), b = uiSafeHalfWidth(y1);
  return a < b ? a : b;
}

// An arc segment: Arduino_GFX has no arc primitive, and building the band out
// of fillTriangle slices left 1 px diagonal seam cracks on ESP32 hardware.
// Rasterize the annular wedge + round endcaps directly into the canvas buffer
// over its tight bounding box so every arc is watertight on board and emulator.
// Angles are degrees clockwise from 12 o'clock.
void uiArc(int cx, int cy, int r, int a0, int a1, int w, uint16_t col) {
  if (a1 < a0) { int t = a0; a0 = a1; a1 = t; }
  int rad = w / 2;
  if (rad < 1) rad = 1;
  int ri = r - rad;
  if (ri < 0) ri = 0;
  int ro = r + rad;
  const int ri2 = ri * ri, ro2 = ro * ro;
  const int capLo2 = (ri > 1) ? (ri - 1) * (ri - 1) : 0;
  const int capHi2 = (ro + 1) * (ro + 1);
  const int32_t rad2_256 = (int32_t)rad * rad * 256;

  float e0 = ((float)a0 - 90.0f) * 0.01745329f;
  float e1 = ((float)a1 - 90.0f) * 0.01745329f;
  float c0 = cosf(e0), s0 = sinf(e0);
  float c1 = cosf(e1), s1 = sinf(e1);
  const int32_t ic0 = (int32_t)lroundf(c0 * 16384.0f), is0 = (int32_t)lroundf(s0 * 16384.0f);
  const int32_t ic1 = (int32_t)lroundf(c1 * 16384.0f), is1 = (int32_t)lroundf(s1 * 16384.0f);
  const int32_t cap0x16 = (int32_t)lroundf(c0 * (float)r * 16.0f);
  const int32_t cap0y16 = (int32_t)lroundf(s0 * (float)r * 16.0f);
  const int32_t cap1x16 = (int32_t)lroundf(c1 * (float)r * 16.0f);
  const int32_t cap1y16 = (int32_t)lroundf(s1 * (float)r * 16.0f);

  float minX = c0 * ri, maxX = minX, minY = s0 * ri, maxY = minY;
  auto expand = [&](float px, float py) {
    if (px < minX) minX = px;
    if (px > maxX) maxX = px;
    if (py < minY) minY = py;
    if (py > maxY) maxY = py;
  };
  expand(c0 * ro, s0 * ro);
  expand(c1 * ri, s1 * ri);
  expand(c1 * ro, s1 * ro);
  for (int k = -8; k <= 8; k++) {
    int ak = k * 90;
    if (a0 <= ak && ak <= a1) {
      float ek = ((float)ak - 90.0f) * 0.01745329f;
      expand(cosf(ek) * ro, sinf(ek) * ro);
    }
  }
  int bx0 = cx + (int)floorf(minX) - rad - 2;
  int bx1 = cx + (int)ceilf(maxX) + rad + 2;
  int by0 = cy + (int)floorf(minY) - rad - 2;
  int by1 = cy + (int)ceilf(maxY) + rad + 2;
  if (bx0 < 0) bx0 = 0;
  if (by0 < 0) by0 = 0;
  if (bx1 >= LCD_WIDTH) bx1 = LCD_WIDTH - 1;
  if (by1 >= LCD_HEIGHT) by1 = LCD_HEIGHT - 1;

  const int span = a1 - a0;
  const bool reflex = span > 180;
  const bool full = span >= 360;
  uint16_t *fb = gfx->getFramebuffer();
  for (int y = by0; y <= by1; y++) {
    const int32_t dy = y - cy;
    const int32_t dy16 = dy * 16;
    uint16_t *row = fb + (size_t)y * LCD_WIDTH;
    for (int x = bx0; x <= bx1; x++) {
      const int32_t dx = x - cx;
      const int d2 = (int)(dx * dx + dy * dy);
      bool hit = false;
      if (span > 0 && d2 >= ri2 && d2 <= ro2) {
        if (full) {
          hit = true;
        } else {
          bool ge0 = (ic0 * dy - is0 * dx) >= 0;
          bool le1 = (ic1 * dy - is1 * dx) <= 0;
          hit = reflex ? (ge0 || le1) : (ge0 && le1);
        }
      }
      if (!hit && d2 >= capLo2 && d2 <= capHi2) {
        int32_t dx0 = dx * 16 - cap0x16, dy0 = dy16 - cap0y16;
        if (dx0 * dx0 + dy0 * dy0 <= rad2_256) {
          hit = true;
        } else {
          int32_t dx1 = dx * 16 - cap1x16, dy1 = dy16 - cap1y16;
          if (dx1 * dx1 + dy1 * dy1 <= rad2_256) hit = true;
        }
      }
      if (hit) row[x] = col;
    }
  }
}

// The gesture model. Its tables and handlers live down beside uiCurrentScreen(),
// but handleTouch() and onSwipe() sit ~1000 lines above them.
#define TILE_COUNT 7   // PLAYER . MEDALS . PARTY . [PET] . EXPLORE . GYM . DEX
#define TILE_PET 3
#define RIM_R0 186     // a drag starting outside this radius pages, not swipes
#define RIM_STEP 20    // degrees of arc per page
#define RIM_BAR_R 222  // where the arc scrollbar is drawn
// 2 to 5 o'clock. Angles are clockwise from 12, so this is the right flank --
// the top is the title's and the bottom is the tile dots'.
#define RIM_BAR_A0 55
#define RIM_BAR_A1 145

// A gym row's rectangle -- as wide as the panel allows AT ITS OWN HEIGHT, so
// the ladder bulges in the middle instead of throwing away 66 px there and
// hanging its top and bottom corners off the glass. The draw path and the tap
// path both ask this; they used to share the literals 70 and 396.
// At full height: the title and the EASY/HARD pill at the top, LAN BATTLE
// above the tile dots, and the leaders between them as a tallList(). The pill,
// the LAN button and the rows are all answered from here for draw AND tap.
struct GymTallLayout {
  int titleY, difY, difH, lanX, lanY, lanW, lanH;
  TallList rows;
};
static GymTallLayout gymTall() {
  GymTallLayout L;
  const int top = gInsetTop;
  int navY, dotY;
  uiBottomNav(&navY, &dotY);
  L.titleY = top + 22;
  L.difY = top + 52;
  L.difH = 64;
  L.lanW = 300;
  L.lanH = 72;
  L.lanX = 233 - L.lanW / 2;
  // uiBottomNav() already keeps a gap above the tab bar, so the LAN button
  // needs less of its own: every 96 px decides whether 13 leaders take two
  // views or three.
  L.lanY = dotY - 14 - L.lanH;
  L.rows = tallList(TRAINER_COUNT, L.difY + L.difH + 16, L.lanY - 12, 104);
  return L;
}
// Leaders per view: the board's five, or as many as the canvas gives.
int gymRowsPerPage() {
  return uiTallFor(SCR_GYM) ? gymTall().rows.rows : GYM_ROWS;
}
// The difficulty pill and LAN BATTLE, both shapes. The board's pill answers
// across the whole width of its band, as it always has.
// Full height only: where the pill answers (published for tall_test).
void uiGymDifRect(int *x, int *y, int *w, int *h) {
  const GymTallLayout L = gymTall();
  *x = TL_X; *y = L.difY; *w = TL_W; *h = L.difH;
}
static bool gymDifHit(int16_t x, int16_t y) {
  if (!uiTallFor(SCR_GYM)) return y >= GYMDIF_Y && y <= GYMDIF_Y + GYMDIF_H;
  int dx, dy, dw, dh;
  uiGymDifRect(&dx, &dy, &dw, &dh);
  return y >= dy && y <= dy + dh && x >= dx && x <= dx + dw;
}
void gymLanRect(int *x, int *y, int *w, int *h) {
  if (!uiTallFor(SCR_GYM)) { *x = GYMBTN_X; *y = GYMBTN_Y; *w = GYMBTN_W; *h = GYMBTN_H; return; }
  const GymTallLayout L = gymTall();
  *x = L.lanX; *y = L.lanY; *w = L.lanW; *h = L.lanH;
}
void gymRowRect(int i, int *x, int *y, int *w, int *h) {
  if (uiTallFor(SCR_GYM)) {
    const TallList R = gymTall().rows;
    if (x) *x = TL_X;
    if (y) *y = R.top + i * R.pitch;
    if (w) *w = TL_W;
    if (h) *h = R.h;
    return;
  }
  int ry = GYM_ROW_Y(i);
  int half = uiSafeHalfWidthFor(ry, ry + GYM_ROW_H) - GYM_ROW_INSET;
  if (x) *x = CX - half;
  if (y) *y = ry;
  if (w) *w = half * 2;
  if (h) *h = GYM_ROW_H;
}

static const uint16_t INK_K = 0x18C4;  // spriteColor('k')

// botones de icono siguiendo el arco inferior de la pantalla redonda
// (los exteriores van mas altos para no salirse del circulo)
struct Btn {
  int16_t cx, cy;
  const char *const *icon;
};
// Five across the arc: spacing tightened 62 -> 54 so the outer pair stays far
// enough in to keep its old y. Lifting them instead would have run the row into
// the ENE/HYG bars, which end at y=361 -- the buttons are 52 tall, so any centre
// above 387 overlaps them.
// Four, not five. The ball had its own icon here until it became DEFENCE's
// trainer and moved into the training menu -- at which point tapping it just
// opened the same menu the dumbbell does, two icons for one destination.
//
// They sit on the panel's curve: y = 372 - dx^2/1100, the outer pair lifted so
// the row stays on glass. At 80 px and 88 px apart the outermost reaches radius
// 220 of 233 -- the row cannot grow again without losing an icon, because four
// UI_TAP_FINGER targets need 392 px of chord and reach radius 222.
// What the creature is eating, remembered from the food picker so the animation
// can draw it (0 apple, 1 blueberry, 2 pear, 3 candy). Not saved.
static uint8_t eatItem = 0;

#define BTN_COUNT 4
// Referred to by NAME, never by literal index. Removing the ball icon shifted
// every index by one and drawButtons() still had `i != 2` meaning LIGHT -- which
// silently made the BATH button the one that wakes the pet.
#define BTN_FOOD  0
#define BTN_LIGHT 1
#define BTN_BATH  2
#define BTN_TRAIN 3
Btn buttons[BTN_COUNT] = {
  {  92, 352, SPR_ICON_FOOD },   // comer
  { 186, 370, SPR_ICON_LIGHT },  // luz
  { 280, 370, SPR_ICON_CLEAN },  // bano
  { 374, 352, SPR_ICON_TRAIN },  // entrenar
};
// The GRAPHIC is 72 px and the HIT AREA is 94. They were the same 80 px, which
// looked heavy without actually reaching the finger floor -- the usual answer
// here is a target bigger than the thing it draws, which is what the battle
// grid and the egg pill already do. At a 94 px pitch the four hit discs are
// exactly tangent: no overlap to make a tap ambiguous, no gap to swallow one.
#define BTN_HALF 36
#define BTN_HIT 47

// grietas del huevo (pixeles 'k' sobre el sprite)
static const uint8_t CRACK1[][2] = { {15,8},{16,9},{15,10} };
static const uint8_t CRACK2[][2] = { {11,13},{12,14},{11,15},{20,12},{19,13},{20,14} };
// estrellas del modo noche
#define STAR_COUNT 40

bool wasPressed = false;
// eleccion de inicial (primera partida): Bulbasaur / Charmander / Squirtle, 3 filas
// The first-boot starter list is the FRONT of each region's starter array in
// dex.h -- not a copy of it. That array is also the pool a region's first egg
// is drawn from (pet.cpp rollInRegion), where Kanto's five deliberately include
// Pikachu and Eevee; the choice screen shows the canonical three and leaves the
// rest to the egg. starter_test pins the first three of every region, so
// reordering that array cannot silently change the first screen anyone sees.
#define STARTER_SHOWN 3
int16_t starterOf(uint8_t region, uint8_t i) {
  const RegionInfo &rg = REGIONS[region % REGION_COUNT];
  if (i >= rg.starterCount) i = 0;
  return rg.starters[i];
}
uint8_t starterCountShown(uint8_t region) {
  uint8_t n = REGIONS[region % REGION_COUNT].starterCount;
  return n < STARTER_SHOWN ? n : STARTER_SHOWN;
}

// First boot runs region -> starter. This is NOT persisted: a reset between the
// two lands back on the region, which is the harmless direction to fail in --
// nothing has been chosen yet, and pet.setRegion() is idempotent.
bool starterRegionDone = false;   // not static: starter_test drives both steps
#define STARTER_ROW_Y 110
#define STARTER_ROW_H 70
#define STARTER_ROW_GAP 8
// THE STARTER CHOICE, both shapes. On the board, three 326 x 70 rows from
// y 110 under a size 2 title at y 68. On a rectangle the title sits under the
// cutout at size 3 and the three become cards across the width, each with the
// creature's thumbnail at 4x, its name and its typing, spread over the space
// below. A short canvas shrinks the cards, never under the board's 70.
// Drawing, onTap() and tall_test all read this.
struct StarterLayout {
  bool tall;
  int titleY, titleSize;
  int rowX, rowW, rowH, pitch, row0;
  int thumbScale, nameX, nameSize;
};
static StarterLayout starterLayout() {
  StarterLayout L;
  L.tall = uiTallFor(SCR_STARTER);
  if (!L.tall) {
    L.titleY = 68; L.titleSize = 2;
    L.rowX = 70; L.rowW = 326; L.rowH = STARTER_ROW_H;
    L.pitch = STARTER_ROW_H + STARTER_ROW_GAP; L.row0 = STARTER_ROW_Y;
    L.thumbScale = 3; L.nameX = 178; L.nameSize = 3;
    return L;
  }
  L.titleSize = 3;
  L.titleY = gInsetTop + 40;
  L.rowX = 20; L.rowW = 466 - 40;
  const int top = L.titleY + 8 * L.titleSize + 40;
  const int bot = gPanelH - gInsetBot - 40;
  const int gap = 24;
  L.rowH = (bot - top - (STARTER_SHOWN - 1) * gap) / STARTER_SHOWN;
  if (L.rowH > 200) L.rowH = 200;
  if (L.rowH < STARTER_ROW_H) L.rowH = STARTER_ROW_H;
  L.pitch = L.rowH + gap;
  // the block of cards sits centred in the space it was sized from
  const int block = STARTER_SHOWN * L.pitch - gap;
  L.row0 = top + (bot - top - block) / 2;
  L.thumbScale = (L.rowH - 20) / 40;
  if (L.thumbScale > 4) L.thumbScale = 4;
  if (L.thumbScale < 2) L.thumbScale = 2;
  L.nameX = L.rowX + 20 + 40 * L.thumbScale + 20;
  L.nameSize = 3;
  return L;
}
void uiStarterRowRect(int i, int *x, int *y, int *w, int *h) {
  const StarterLayout L = starterLayout();
  *x = L.rowX; *y = L.row0 + i * L.pitch; *w = L.rowW; *h = L.rowH;
}
// Two random buttons, neither of which says which starter it chose: the egg
// hatches as a surprise, the same as every egg after it.
//  * Under the three rows of the starter screen: one of THAT region's three.
//  * On the region screen, where the gyms' LAN button sits elsewhere: one of the
//    canonical three of EVERY region whose sprites are on the card, all equally
//    likely. No region was chosen, so the eggs after it come from all of them.
#define STARTER_RAND_X 110
#define STARTER_RAND_W 246
#define STARTER_RAND_Y 350
#define STARTER_RAND_H 48
int16_t randomStarterIn(uint8_t region) {
  const uint8_t n = starterCountShown(region);
  return starterOf(region, n ? (uint8_t)random(n) : 0);
}
int16_t randomStarter() {
  int16_t pool[REGION_COUNT * STARTER_SHOWN];
  int n = 0;
  for (uint8_t r = 0; r < REGION_COUNT; r++) {
    if (r == REGION_ALL || !regionAvailable(r)) continue;
    for (uint8_t i = 0; i < starterCountShown(r); i++) pool[n++] = starterOf(r, i);
  }
  return n ? pool[random(n)] : starterOf(pet.region, 0);
}
// boton-CTA de evolucion (centrado, mitad de pantalla)
#define EVO_BTN_W 256
#define EVO_BTN_H 64
#define EVO_BTN_X (CX - EVO_BTN_W / 2)
#define EVO_BTN_Y 172
// boton-CTA de despedida (mas ancho: lleva el nombre + frase)
#define FAR_BTN_W 408
#define FAR_BTN_H 58
#define FAR_BTN_X (CX - FAR_BTN_W / 2)
#define FAR_BTN_Y 176

// Which call-to-action button a tap at (x, sy) -- sy in the scene's
// coordinates -- lands on. In the drawing's own order: only ONE of the three is
// ever drawn (evolve, else the runaway, else the farewell), so only that one
// answers. Asked by onTap() and by the scrub, which must let these through --
// one answer, so the two cannot disagree about where a button is.
enum : uint8_t { UI_CTA_NONE = 0, UI_CTA_EVOLVE, UI_CTA_RUNAWAY, UI_CTA_FAREWELL };
uint8_t uiCtaAt(int x, int sy) {
  if (pet.ceremony || pet.isEgg()) return UI_CTA_NONE;
  if (pet.wantEvolveButton())
    return x >= EVO_BTN_X && x <= EVO_BTN_X + EVO_BTN_W &&
           sy >= EVO_BTN_Y && sy <= EVO_BTN_Y + EVO_BTN_H ? UI_CTA_EVOLVE : UI_CTA_NONE;
  const bool inFar = x >= FAR_BTN_X && x <= FAR_BTN_X + FAR_BTN_W &&
                     sy >= FAR_BTN_Y && sy <= FAR_BTN_Y + FAR_BTN_H;
  if (!inFar) return UI_CTA_NONE;
  if (pet.canRunawayNow()) return UI_CTA_RUNAWAY;
  if (pet.wantFarewellButton()) return UI_CTA_FAREWELL;
  return UI_CTA_NONE;
}

// The food popup. It had its rectangle written out twice -- once where it is
// drawn and once in the tap handler -- which is the shape that drifts the
// moment either moves, and it had to move: the home row grew up into it.
#define FEED_MENU_X 101
#define FEED_MENU_Y 236
#define FEED_MENU_W 264
#define FEED_MENU_H 64

// ---------- the pet screen at full height (a phone; never the board) ----------
//
// The scene -- sky, ground, creature, poops, bath, ceremonies, the egg, every
// dialog -- is the square layout's, TRANSLATED down by sceneOy so its ground
// meets a lower panel laid out for the height. Only the header, the care bars,
// the button row and the tile nav are placed anew. That keeps one copy of the
// scene logic (CLAUDE.md trap 1) and changes only the placement.
//
// Everything anchors to the top inset, the bottom inset or the panel's top
// edge, never to a fixed y, so it flexes with the phone's shape.
#define PT_BTN_HALF 44     // drawn 88 px: ~11 mm on a phone
#define PT_BTN_PITCH 110   // hit areas are the full pitch wide: tangent, no gaps
#define PT_BAR_ROW 40      // label above, bar below
#define PT_BAR_GAP 12
#define PT_BAR_H 14
// ANDROID FORK (2026-12 redesign): the white plate behind the name, in header
// coordinates. It reaches down round the menu's chevron (uiMenuChevronRect()).
#define PT_PLATE_X 20
#define PT_PLATE_Y 40
#define PT_PLATE_H 100
bool gHdrPlate = false;   // drawHeader() is drawing onto the plate: ink, not the sky's colour
struct PetTallLayout {
  int hdrOy;     // translation of the square's header block (below the cutout)
  int sceneOy;   // translation of the square's scene
  int panelTop;  // the lower panel's top edge
  int barsY;     // top of the first care-bar row
  int btnCy;     // centre of the button row
  int navY;      // "< PARTY  EXPLORE >"
  int dotY;      // the tile dots
};
bool uiPetTall() { return gPanelH > LCD_HEIGHT && uiScreenTall(SCR_MAIN); }
// Whether the creature's name sits on the phone's plate (never the board, nor
// an egg or a ceremony, whose headers stay on the sky).
bool uiPetPlate() { return forkFeatures() && uiPetTall() && !pet.isEgg() && !pet.ceremony; }
// The tile nav's rows on any full-height screen: pinned above the gesture bar.
void uiBottomNav(int *navY, int *dotY) {
  int bottom = gPanelH - gInsetBot;
  // The tab bar is taller than the name-and-dot row it replaces. Every full-height
  // layout anchors on these two, so moving them up is the whole reservation.
  // Kept for any tall canvas, not only while the bar is drawn: the pet screen
  // under its menu must not move when the menu takes the bar away.
  if (gPanelH > LCD_HEIGHT) bottom -= UI_TAB_H - UI_NAV_RESERVE + 16;   // +16: a gap above the bar
  if (dotY) *dotY = bottom - 26;
  if (navY) *navY = bottom - 26 - 8;   // text centred on the dot row
}
static PetTallLayout petTall() {
  PetTallLayout L;
  uiBottomNav(&L.navY, &L.dotY);
  L.btnCy = L.navY - 30 - PT_BTN_HALF;
  int barsBot = L.btnCy - PT_BTN_HALF - 24;
  L.barsY = barsBot - 2 * PT_BAR_ROW - PT_BAR_GAP;
  L.panelTop = L.barsY - 26;
  L.sceneOy = L.panelTop - 312;   // 312 is where the square's lower panel starts
  L.hdrOy = gInsetTop;
  return L;
}
// Scene coordinates are the square's. On the board, and on every square
// screen, this is 0 and they are simply screen coordinates.
int uiSceneOy() { return uiPetTall() ? petTall().sceneOy : 0; }
// The food popup sits just above the button row it was opened from.
int uiFeedMenuY() {
  if (!uiPetTall()) return FEED_MENU_Y;
  return petTall().btnCy - PT_BTN_HALF - 16 - FEED_MENU_H;
}
// The name/status band that opens the menu, in main-screen coordinates.
void uiHeaderBand(int *top, int *bot) {
  int oy = uiPetTall() ? petTall().hdrOy : 0;
  if (top) *top = 28 + oy;
  if (bot) *bot = 94 + oy;
}
// ANDROID FORK: the phone's chevron under the header band, which says the
// shade pulls down from here. It is a button as well as a hint: the one place
// on the screen that looks like it opens the menu has to. Drawn and hit-tested
// from this rect, a finger wide and tall, hanging from the band's bottom edge.
// Only meaningful while uiMenuCanPull(); the board never draws or asks it.
void uiMenuChevronRect(int *x, int *y, int *w, int *h) {
  int bot;
  uiHeaderBand(nullptr, &bot);
  *w = UI_TAP_FINGER; *h = 52;
  *x = CX - *w / 2; *y = bot;
}
static bool uiMenuChevronHit(int x, int y) {
  if (!uiMenuCanPull()) return false;
  int rx, ry, rw, rh;
  uiMenuChevronRect(&rx, &ry, &rw, &rh);
  return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}
// el CST9217 avisa por el pin INT cuando hay datos tactiles; lo usamos para no
// leer el bus I2C mientras el chip esta dormido (esa lectura se colgaba ~1s)
volatile bool gTouchIrq = false;
void IRAM_ATTR touchIsr() { gTouchIrq = true; }
uint32_t lastRender = 0;
bool gFirstFrame = true;
// proteccion del AMOLED: atenuado por inactividad
uint32_t lastInteract = 0;
uint8_t dimStage = 0;        // 0 despierto, 1 atenuado (90s), 2 casi apagado (5min)
// Whether a touch now only wakes the screen and does nothing else. On the board
// a dimmed panel is visibly dim, so its first touch is spent waking it. The
// phone never draws the dim steps (android_main.cpp blanks only at brightness
// 0 and leaves dimming to the phone's own timeout), so swallowing there ate the
// first gesture after 90 s idle with nothing on screen to say why -- "the swipe
// up does not work sometimes". dimStage keeps running on the phone: it still
// times the idle autosave and the idle frame rate. Every touch path asks this.
bool touchOnlyWakes() { return screenOff || (gPanelRound && dimStage > 0); }

// ---------------------------------------------------------------------------
// BRIGHTNESS: the player's setting, and what the panel is actually showing.
//
// The setting is a CEILING on the automatic ladder, not a replacement for it.
// The dim stages and the sleep dimming are AMOLED protection rather than
// preferences -- a setting that overrode them would let somebody park a static
// screen at full brightness for a week -- so the level raises or lowers the
// attended brightness and the ladder still walks down from wherever that lands.
//
// gBrightLevel is persisted under "brt", exactly as the volume is under "vol",
// and BRIGHT_DEFAULT is chosen so that brightBase() returns the numbers this
// firmware has always used. An existing save has no "brt" key, reads the
// default, and behaves bit-identically -- which is the whole requirement: a
// missing setting must mean today's behaviour, never zero.
#define BRIGHT_LEVELS 10
#define BRIGHT_DEFAULT 7
uint8_t gBrightLevel = BRIGHT_DEFAULT;
// What the panel is set to RIGHT NOW. It used to be a function-local static
// inside updateBrightness(), which meant the one fact "the screen is dark" was
// unreachable from anywhere else -- and made the setting unable to take effect,
// since a level change that happened to compute the same target was cached away.
uint8_t gBrightNow = 255;

// The attended, undimmed brightness for a level. THE one place the setting turns
// into a number.
uint8_t brightBase(uint8_t level, bool usb) {
  if (level < 1) level = 1;
  if (level > BRIGHT_LEVELS) level = BRIGHT_LEVELS;
  const uint8_t v = usb ? 180 : 145;     // what it has always been at the default
  if (level >= BRIGHT_DEFAULT)
    return (uint8_t)(v + (uint16_t)(255 - v) * (level - BRIGHT_DEFAULT) /
                             (BRIGHT_LEVELS - BRIGHT_DEFAULT));
  // Below the default it scales down, with a floor: 0 belongs to the PWR button,
  // and a settings screen able to reach it could leave a player with a black
  // panel and no visible way back.
  const uint16_t lo = (uint16_t)v * level / BRIGHT_DEFAULT;
  return (uint8_t)(lo < 8 ? 8 : lo);
}

void brightLoad() {
  Preferences p;
  if (!p.begin("tamapoke", true)) return;
  uint8_t v = p.getUChar("brt", BRIGHT_DEFAULT);
  p.end();
  if (v < 1 || v > BRIGHT_LEVELS) v = BRIGHT_DEFAULT;   // junk reads as default
  gBrightLevel = v;
}

void brightSetLevel(uint8_t level) {
  if (level < 1) level = 1;
  if (level > BRIGHT_LEVELS) level = BRIGHT_LEVELS;
  gBrightLevel = level;
  gBrightNow = 255;      // force updateBrightness() to re-apply on the next pass
  Preferences p;
  if (!p.begin("tamapoke", false)) return;
  p.putUChar("brt", gBrightLevel);
  p.end();
}
bool swallowGesture = false; // el toque que despierta no acciona nada
uint32_t holdStart = 0;     // pulsacion larga sobre el bicho
uint64_t confirmUntil = 0;  // dialogo "soltar?" activo hasta este millis
uint8_t choiceKind = 0;     // dialogo de decision: 0 ninguno, 1 evolucion, 2 despedida
uint64_t choiceUntil = 0;   // se cierra solo a este millis
int16_t tX0, tY0, tXl, tYl; // gesto en curso (inicio y ultima posicion)
uint32_t tStart = 0;
bool holdFired = false;
// Rim-drag state. Decided at touch-down: a gesture that starts outside RIM_R0
// is a scroll for its whole life, and never also resolves as a swipe or a tap.
bool rimActive = false;
bool rimMoved = false;
float rimA0 = 0;
int rimSteps = 0;

// A factory reset has emptied NVS and we are waiting to restart into a new game.
// Nothing may write the in-RAM creature back over it in the meantime.
bool saveInhibited = false;

// Flush a pending save because power is about to go away: the PWR key on its way
// to the AXP2101's hardware cut, the battery's low warning, or a software
// restart. THE single answer for all three, so the one case where it must NOT
// happen cannot be forgotten by whoever adds the fourth -- see CLAUDE.md § "A
// rule enforced in one path but not in its twin", which is a list of what
// happens when three callers each keep their own copy of a guard.
//
// Deliberately ignores the dim/off gate that the periodic autosave in loop()
// obeys. That gate exists so a ~1 s flash write is never visible mid-animation;
// a visible stutter is a far smaller price than the last few minutes of a
// creature's life.
void flushBeforePowerLoss(const char *why) {
  if (saveInhibited || focusBlocked) return;
  if (!pet.savePending()) return;
  Serial.printf("save: flushing (%s)\n", why);
  pet.flushSave();
}

void setup() {
  Serial.setRxBufferSize(8192);  // la transferencia a SD llega en bloques de 2 KB
  Serial.begin(115200);
  // CRITICO: sin esto, Serial.print BLOQUEA el juego cuando no hay un
  // monitor serie abierto en el host (el bufer TX del USB CDC se llena
  // y nadie lo vacia) -> con timeout 0 los mensajes se descartan
  Serial.setTxTimeoutMs(0);
  Serial.printf("TamaPoke fw v%s\n", FW_VERSION);
  bootReport();   // why the last run ended, and what it was doing
  // BEFORE anything opens the game namespace or loads a creature into RAM. A
  // wipe asked for on the previous run finishes here, where there is no window
  // for the old creature to be written back over it. See save.h § RESET_NS.
  if ((resetArmed() && !resetRecover()) || !saveRecover()) {
    Serial.println("save: boot recovery failed; gameplay blocked. Keep your backup and retry after checking power.");
    while (true) delay(1000);
  }
  loadLang();  // idioma guardado (ES por defecto)
  brightLoad();  // brillo guardado (por defecto: el de siempre)
  levelSpeedLoad();     // minutos por nivel (por defecto: 60, el juego original)
  farewellLevelLoad();  // nivel de despedida (por defecto: 73, el juego original)
  eggPreferNewLoad();   // huevos: priorizar lineas nuevas (por defecto: si)
  stepCounterLoad();    // contador de pasos: activado por defecto ("stepen")
  Wire.begin(IIC_SDA, IIC_SCL);
  // CST9217 (tactil), AXP2101 (PMU) y PCF85063 (RTC) comparten este bus I2C.
  // Red de seguridad para PMU/RTC (SensorLib NO respeta este timeout en el
  // tactil; el cuelgue del tactil dormido se resuelve gateando por INT, ver
  // handleTouch).
  Wire.setTimeOut(50);

  // CRITICO: encender la alimentacion del panel (BLDO1=OLED VDD 3.3V) ANTES de
  // inicializar el display. Si el PMU se reseteo (drenaje total), este rail
  // queda OFF y la pantalla se ve negra aunque el resto de la placa funcione.
  pmuEnablePanel();

  // QSPI a 80MHz (por defecto 40): el flush del framebuffer es el cuello de
  // botella del fps (~56ms a 40MHz). Si el panel mostrara basura, bajar a 40M.
  if (!gfx->begin(80000000)) Serial.println("gfx->begin() fallo");
  // Keep the panel dark with a cleared black framebuffer until loop() renders
  // the first real frame. PSRAM holds uninitialized data on boot, and setup()
  // still has touch retries, SD mount, and RTC catch-up to run; lighting the
  // panel here flashes garbage before the first frame appears. Setting
  // gBrightNow = 0 ensures updateBrightness() applies the player's saved level
  // right after the first frame is flushed.
  gfx->fillScreen(RGB565_BLACK);
  gfx->flush();
  gBrightNow = 0;
  panel->setBrightness(0);
  gFirstFrame = true;

  touch.setPins(TP_RESET, TP_INT);
  bool touchOk = false;
  for (int i = 0; i < 3 && !touchOk; i++) {  // a veces falla al primer intento
    touchOk = touch.begin(Wire, 0x5A, IIC_SDA, IIC_SCL);
    if (!touchOk) delay(150);
  }
  if (!touchOk) Serial.println("CST9217 no detectado");
  // begin() deja el chip en modo comando (lee la identidad y no sale);
  // hace falta un reset por hardware para que vuelva a reportar toques
  touch.reset();
  touch.setMaxCoordinates(LCD_WIDTH, LCD_HEIGHT);
  touch.setMirrorXY(true, true);  // el panel esta montado girado 180 grados
  // INT activo-bajo: salta cuando hay datos. Gatea las lecturas I2C (ver loop)
  pinMode(TP_INT, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(TP_INT), touchIsr, FALLING);

  party.begin();
  if (!party.box.data()) {
    Serial.println("save: box allocation failed; gameplay blocked. Check OPI PSRAM configuration.");
    while (true) delay(1000);
  }
  bag.begin();
  pet.begin();
  forkData.begin();   // fork.h: does nothing unless the phone switched it on
  forkMythicalBind(&pet);   // fork.h section 21: whose Pokedex the boss pool asks
  forkKeptBegin();    // fork_adv.h: the adventures' kept forms; likewise phone-only
  advBegin();         // fork_adv.h: a run in progress resumes; likewise phone-only
  // AFTER pet.begin(), because it compares against the pet checkpoint's loaded
  // generation, and BEFORE syncClock() below, so offline progression is applied
  // to whichever creature the swap actually settled on.
  focusRecover();
  sdBegin();
  thumbs.load();

  // reloj real: aplica el tiempo que estuvo apagado
  rtcBegin();
  batBegin();
  pwrSetup();
  imuBegin();
  imuSetEnabled(gStepCounterEnabled);
  uint32_t e = rtcEpoch();
  if (e == 0) {
    // CLOCK_EPOCH_FLOOR, not a literal: the same number is what clockVerdict()
    // treats as the earliest real time, and two copies of it would let the seed
    // drift below the floor that judges it.
    rtcSetEpoch(CLOCK_EPOCH_FLOOR);  // RTC virgen: semilla (la hora absoluta da
    e = rtcEpoch();                  // igual, solo importan las diferencias)
    Serial.println("RTC sin hora: sembrado, sin progresion offline esta vez");
  }
  if (!focusBlocked) pet.syncClock(e);

  audioBegin();  // ES8311 + I2S + amplificador (suena un jingle de arranque)

  // After everything has loaded, so the figure reflects a real save rather than
  // an empty one. A full partition is erased WHOLE by the core on the next boot,
  // so this number trending down over a soak test is the only warning there is.
  nvsReport("boot");
  gNvsLow = nvsLowOnSpace();

  // Covers the SOFTWARE restarts -- ESP.restart() after an IMPORT, and the one
  // the serial console does. It does NOT cover the AXP2101's 4-second hardware
  // power-off, which tells the firmware nothing at all; that is what the
  // long-press flush in loop() is for.
  esp_register_shutdown_handler([]() { flushBeforePowerLoss("shutdown"); });

  lastInteract = millis();
}

// A sprite pack is streaming in over USB. The game stands aside -- no game frames,
// no taps, no per-file sprite reload or region rescan -- so the board spends its
// time on the card. Never over a fight or a minigame: their render paths pump the
// link and apply training, so those keep the old, slower behaviour.
bool transferMode() {
  return sdTransferAt && millis() - sdTransferAt < SD_TRANSFER_IDLE_MS &&
         !battleOpen && !lan.live() && !gameOpen && !sackOpen && !spdOpen && !memoOpen;
}

// carga/descarga el sprite de SD cuando cambia la especie
void ensureMon() {
  bool sdReload = sdDirty && !transferMode();
  // ANDROID FORK (12f): a kept fusion is drawn as itself, so swapping between
  // a plain Kyurem and a kept Kyurem-Black must reload. Always 0 on the board.
  const uint8_t form = pet.isEgg() ? 0 : forkDrawnForm(forkCreatureKey(pet), pet.speciesId);
  if (pet.speciesId == monFor && monShinyFor == pet.shiny && monFormFor == form && !sdReload) return;
  monFormFor = form;
  sdDirty = false;
  // A NEW CREATURE IS ON THE PANEL: let it speak. This one hook covers hatching,
  // evolving and swapping the focused creature, because all three arrive here --
  // which is better than three call sites that could drift apart.
  //
  // monFor starts at -2, the "nothing loaded yet" sentinel, and that case is
  // deliberately silent: a cry on every boot is a device that shouts when you turn
  // it on. -1 is an egg, which has no voice either.
  if (monFor != -2 && pet.speciesId >= 1 && pet.speciesId != monFor)
    audioCry(pet.speciesId);
  monFor = pet.speciesId;
  monShinyFor = pet.shiny;
  mon.unload();
  pmd.unload();
  beh.x = beh.targetX = 233;
  beh.mode = 0;
  beh.until = 0;
  if (pet.speciesId >= 1 && pet.speciesId <= DEX_COUNT) {
    // A form with no packed sprite falls back to the species, never to nothing.
    if (!form || !pmd.loadForm(pet.speciesId, FORM_TBL[form].sub, pet.shiny))
      pmd.load(pet.speciesId, pet.shiny);          // principal: PMD
    if (!pmd.loaded) mon.load(pet.speciesId, pet.shiny);  // respaldo: B/N
  }
}

void loop() {
  if (focusBlocked) {
    focusRecover();
    render();
    gFirstFrame = false;
    updateBrightness(millis());
    delay(20);
    return;
  }
  uint32_t now = millis();
  pet.update(now);

  // The link is pumped here rather than from the LAN screen, because it has to
  // keep running through the battle too: linkNowPoll() drains what the radio
  // parked on the WiFi task, and tick() is what resends a lost packet and gives
  // up on a peer that has gone quiet.
  if (lan.live()) {
    linkNowPoll();
    lan.tick(now);
    forkNetPoll(lan);   // ANDROID FORK (12e): a phone guest's host was just chosen
  }
  // ANDROID FORK (12e part 3): an adventure with other players, on every
  // screen, so a host feeding its pet still resolves its guests' turns.
  if (forkFeatures()) {
    const uint32_t e = rtcEpoch();
    forkRaidPoll(now, (e ? e : pet.lastSeenEpoch) / 86400,
                 pet.trainerName[0] ? pet.trainerName : "TRAINER");
  }

  // avisa con un sonido cuando el bicho pasa a estar listo para evolucionar
  // (incluye el caso de cumplir al despertar). canEvolveNow es false durmiendo.
  static bool wasEvoReady = false;
  bool evoReady = pet.wantEvolveButton();
  if (evoReady && !wasEvoReady) sfxPlay(SFX_MEDAL);
  wasEvoReady = evoReady;
  // aviso sombrio cuando el bicho esta a punto de escaparse por abandono
  static bool wasRunReady = false;
  bool runReady = pet.canRunawayNow();
  if (runReady && !wasRunReady) sfxPlay(SFX_DENY);
  wasRunReady = runReady;

  handleTouch();
  handleSerial();
  ensureMon();

  // A sprite pack can arrive long after the card was mounted: the web installer
  // streams it over PUT into the FIRMWARE THAT IS ALREADY RUNNING. gRegionArt was
  // computed once in sdBegin(), so without this the region a player just spent ten
  // minutes downloading stayed greyed out reading NEEDS PACK until they rebooted --
  // indistinguishable, from the player's side, from the download having failed.
  // Quietly, because the host is still parsing this serial stream -- and once per
  // transfer rather than after every file, which cost 27 lookups in /mons each time.
  if (sdArtDirty && !transferMode()) {
    sdArtDirty = false;
    sdScanRegionArt(false);
  }
  // The same, for the gallery: thumbs.bin is read in setup(), so a copy that arrived
  // over PUT drew nothing new until a restart.
  if (sdThumbsDirty && !transferMode()) {
    sdThumbsDirty = false;
    thumbs.load();
  }

  // A farewell or release just finished: the creature is waiting for a slot.
  // With room it simply joins; with a full party the player is taken straight
  // to the party screen to choose who it replaces, or to let it go.
  if (pet.endedKind != CER_NONE && !partyPick && party.writable()) {
    // party first, then the box; only a full box makes it your choice
    if (!handoverStored) {
      if (party.firstFree() >= 0) handoverStored = party.add(pet.endedMon);
      else if (party.boxFirstFree() >= 0) handoverStored = party.boxAdd(pet.endedMon);
    }
    if (handoverStored) {
      PartyMon ended = pet.endedMon;
      if (clearHandover()) {
        snprintf(partyBannerName, sizeof(partyBannerName), "%s",
                 ended.nick[0] ? ended.nick : DEX_TBL[ended.dex].name);
        partyBannerUntil = deadlineIn(3500);
        sfxPlay(SFX_MEDAL);
      }
    } else if (party.saveHealthy() && party.writable() &&
               party.isFull() && party.boxFirstFree() < 0) {
      partyPick = true;
      partyOpen = true;
      menuOpen = false;
    }
  }

  // El PMU late sus interrupciones: se leen TODAS de una vez (pwrPoll) y los
  // accesores de abajo consumen lo que vio. Ver rtcbat.cpp: dos sondeos
  // independientes se borrarian los bits el uno al otro.
  static uint32_t lastPwr = 0;
  if (now - lastPwr > 250) {
    lastPwr = now;
    pwrPoll();
    if (pwrShortPressed()) {
      screenOff = !screenOff;
      pet.setScreenOff(screenOff);   // asleep only if it is also night
      if (!screenOff) lastInteract = now;
    }
    // The hold is on its way to the AXP2101's own power-off, and the firmware
    // gets no second warning. Flush NOW, ignoring the dim/off gate below: that
    // gate exists so a ~1 s flash write is never visible mid-animation, and a
    // visible stutter is a much smaller price than the last few minutes of a
    // creature's life. Same for the battery's low warning.
    if (pwrLongPressed()) flushBeforePowerLoss("pwr long press");
    if (batLowWarning()) flushBeforePowerLoss("battery low");
  }
  // ANDROID FORK: the phone's accelerometer (fork.h section 9). Face down is the
  // PWR short press above; a shake makes the creature dizzy. Nothing on the board.
  {
    const int8_t faceDown = forkFaceDownChange();
    if (faceDown >= 0 && (faceDown == 1) != screenOff) {
      screenOff = faceDown == 1;
      pet.setScreenOff(screenOff);   // asleep only if it is also night
      if (!screenOff) lastInteract = now;
    }
    forkMotionPoll(pet, !screenOff && uiCurrentScreen() == SCR_MAIN, now);
    // ...and whether the creature has something to say (section 10).
    forkSayPoll(pet, !screenOff && uiCurrentScreen() == SCR_MAIN, now, pet.lastSeenEpoch);
    // ...and whether a banked creature wanders past (section 13).
    forkVisitPoll(pet, party, !screenOff && uiCurrentScreen() == SCR_MAIN, now);
    // the scrub: every spot gone runs upstream's bath (section 17)
    if (forkScrubPoll(pet, !screenOff && uiCurrentScreen() == SCR_MAIN, now) == FORK_SCRUB_DONE) {
      gScrubPass = true;
      startBath();
    }
    // ...and the type ritual (section 19): a sound for each beat, a pose at the end
    ritualLoop(now);
  }

  static StepDetector stepper;
  if (gStepCounterEnabled) {
    float ax, ay, az;
    if (imuReadAccel(ax, ay, az)) pet.addSteps(stepper.feed(ax, ay, az, now));
    uint8_t stepMs = pet.claimSteps(bagStepDrop);
    if (stepMs && !screenOff && !pet.sleeping)
      sfxPlay(stepMs >= STEP_MS_COUNT ? SFX_MEDAL : SFX_HEART);
  } else {
    stepper.reset();
  }

  // On the first pass after boot, flush the first real frame while the panel
  // is still dark so updateBrightness() lights straight onto rendered content.
  if (gFirstFrame) {
    gFirstFrame = false;
    lastRender = now;
    render();
  }

  updateBrightness(now);
  uiStandbyPoll(now);   // ANDROID FORK: the standby clock (fork.h section 11)

  // Stop any jukebox loop when the screen goes dark or the companion sleeps,
  // and mirror audible playback onto Pet so it dances and gains listening joy.
  if (audioCurrentTrack() != 0xFF && (screenOff || pet.sleeping)) audioMusic(MUS_NONE);
  pet.musicOn = jukeAudible();

  // Battery at the safe limit (no USB): save the pet and power the PMU off before the cell
  // drops further; the RTC keeps the time. See batcurve.h.
  if (batShouldShutdown() && !usbPresentNow()) {
    flushBeforePowerLoss("battery cutoff");
    panel->setBrightness(0);
    batPowerOff();
  }

  // vuelca el autoguardado periodico SOLO con la pantalla atenuada/apagada o
  // durmiendo: la escritura a NVS congela ~1s ambos cores (caché de flash off),
  // y aqui no hay animacion que se corte ni dedo esperando respuesta. Con 90s
  // de inactividad la pantalla ya atenua, asi que se vuelca enseguida; el uso
  // activo persiste igual por los guardados de cada accion (comer/jugar/...).
  if (pet.savePending() && (screenOff || dimStage >= 1 || pet.sleeping)) {
    pet.flushSave();
  }

  // anota la hora real cada 30 s (se persiste en cada save del juego)
  static uint32_t lastClock = 0;
  if (now - lastClock > 30000) {
    lastClock = now;
    uint32_t e = rtcEpoch();
    if (e) pet.lastSeenEpoch = e;
    // ANDROID FORK: the phone's steps (fork.h section 7), then an expedition
    // due back (section 8). Nothing on the board.
    forkStepsPoll(pet, pet.lastSeenEpoch);
    forkExpPoll(pet, pet.lastSeenEpoch);
    forkSelfCareLive(pet, now - lastInteract);   // on charge and left alone (section 10)
    forkHolidayPoll(pet, pet.lastSeenEpoch);      // a holiday's gift (section 11)
    forkAccPoll(pet);                             // an accessory already earned (section 14)
    forkFramePoll(pet);                           // a card frame newly open (section 16)
    forkWeatherPoll(pet, pet.lastSeenEpoch);      // the weather's hourly nudge (section 12)
  }

  // latido de salud cada 5 min (para el soak test; se descarta si no hay monitor)
  static uint32_t lastHealth = 0;
  if (now - lastHealth > 300000) {
    lastHealth = now;
    Serial.printf("HEALTH up=%lus heap=%u min=%u save=%s collection=%s pmu_err=%u\n",
                  (unsigned long)(now / 1000), ESP.getFreeHeap(),
                  ESP.getMinFreeHeap(), pet.saveHealthy() ? "ok" : "BROKEN",
                  party.saveHealthy() ? "ok" : "BROKEN",
                  (unsigned)pmuReadErrors());
    // NVS headroom rides the same heartbeat as the heap, and for the same
    // reason: the value on its own says little, the trend over a soak says
    // everything. See nvsinfo.cpp for what running out costs.
    nvsReport("health");
    gNvsLow = nvsLowOnSpace();
  }

  // 85 ms en juego/saco: margen seguro para que el redibujado no pise el envio
  // DMA del frame anterior (a 40-65 ms solapaba y causaba flashes negros; con
  // sprites grandes el dibujo tarda mas, asi que se deja colchon)
  //
  // WITH THE PANEL DARK THE CADENCE STRETCHES; IT DOES NOT STOP. Skipping
  // render() outright is the obvious optimisation and it is wrong, because this
  // sketch advances real state inside its render paths: renderBattle() pumps the
  // LAN turn (btlLinkPoll), renderGame/renderSack/renderSpeed are what APPLY a
  // finished session's training and close it, renderGallery consumes
  // galleryDirty, and four modal timers -- the food menu, the release confirm,
  // the choice dialog and the party banner -- only expire in render(). Returning
  // early would freeze a linked fight, silently discard a training session, and
  // strand a dialog open until something else redrew.
  //
  // So the frame still happens, just far less often, and anything with motion or
  // a peer waiting on it keeps its full rate.
  PowerCtx pc = {};
  pc.idleMs = idleSince(now, lastInteract);
  pc.screenOff = screenOff;
  pc.sleeping = pet.sleeping;
  pc.gameOpen = gameOpen || sackOpen || spdOpen || memoOpen || battleOpen;
  pc.usb = usbPresent();
  pc.charging = batCharging();
  pc.batPct = batPercent();
  pc.stepActive = gStepCounterEnabled && imuPresent();
  uint32_t period = frameIntervalMs(pc);
  if (screenOff && !battleOpen) period = 500;   // dark panel: the frame stretches, it does not stop (see above)
  if (period == 0) period = 500;
  // ANDROID FORK: on a phone the 85 ms is not needed -- there is no DMA to race,
  // flush() only marks the frame -- and 12 fps reads as stutter, so a game draws
  // every 16 ms. Its physics do not speed up with it: see GAME_TICK_MS.
  if ((gameOpen || sackOpen || spdOpen || memoOpen) && uiTallFor(SCR_GAME)) period = 16;
  // The one pause, and transferMode() already excludes the fights and minigames above.
  if (transferMode()) period = 1000;
  // A list moving under a finger, or coasting after one, needs every frame the
  // phone can show; 10 fps reads as stutter. Never on the board.
  uiScrollStep();
  if (uiScrollAnimating()) period = 16;
  uiMenuPullStep();
  if (uiMenuPullAnimating()) period = 16;   // the shade under a finger, or settling
  period = uiPhonePeriod(period, now);      // ANDROID FORK: 60 fps while active; the board's own value there
  if (uiStandby()) period = FORK_STANDBY_FRAME_MS;   // ANDROID FORK: a clock needs one frame a second
  batSetPollMs(powerCacheMs(pc));
  if (now - lastRender >= period) {
    lastRender = now;
    render();
  } else if (!transferMode() && !battleOpen && lightSleepAllowed(pc) && !usbPresentNow()) {
    // Battery only, screen dark or nearly: sleep the CPU between frames. A touch (TP_INT)
    // or the timer wakes it. Never on USB (the serial port would vanish) or mid-transfer.
    cpuLightSleep(lightSleepMs(pc));
  } else {
    delay(idleDelayMs(pc));
  }
}

void renderScreen();
void uiDrawBackArrowFrame();
void render() {
  if (uiStandby()) { renderStandby(); return; }   // ANDROID FORK: never on the board
  if (!uiScrollRender()) renderScreen();
  uiDrawBackArrowFrame();   // the phone's back arrow, over whatever was drawn
}

// brillo segun sueno + inactividad (proteccion del AMOLED)
void updateBrightness(uint32_t now) {
  // los eventos visibles despiertan la pantalla solos
  if (pet.evolving() || pet.ceremony || pet.eating() || pet.showHeart()) {
    lastInteract = now;
  }
  // `now` was captured at the top of loop(), before handleTouch() stamped
  // lastInteract with a fresh millis() after the CST9217 I2C read. Unsigned
  // subtraction wrapped a few negative ms into ~4.29e9 -> dimStage 2
  // (brightness 8) on every press and release. Clamp negative deltas to 0.
  uint32_t idle = (int32_t)(now - lastInteract) > 0 ? (now - lastInteract) : 0;
  dimStage = (idle > 300000) ? 2 : (idle > 90000) ? 1 : 0;
  const uint8_t base = brightBase(gBrightLevel, usbPresent());
  uint8_t target = pet.sleeping ? 25 : base;
  if (dimStage == 1) target = pet.sleeping ? 10 : 60;
  else if (dimStage == 2) target = 8;
  // The setting is a CEILING. Without this a low level would still be overridden
  // upwards by the dim ladder's own numbers -- at level 1 the base is ~20 and
  // dimStage 1's flat 60 would make an idle screen BRIGHTER than an attended one.
  if (target > base) target = base;
  {
    PowerCtx bc = {};
    bc.usb = usbPresent(); bc.charging = batCharging(); bc.batPct = batPercent();
    if (batteryCritical(bc) && target > 60) target = 60;
    else if (batteryLow(bc) && target > 100) target = 100;
  }
  if (screenOff) target = 0;
  if (target != gBrightNow) {
    gBrightNow = target;
    panel->setBrightness(target);
  }
}

// ---------- consola serie (provision de SD + depuracion) ----------

// The values are what dex.h stores in `DexEntry::biome`, plus BIOME_GRAVEYARD
// for Ghost-type species (from crenberries428/TamaPoke, MIT).
enum Biome : uint8_t {
  BIOME_MEADOW, BIOME_BEACH, BIOME_FOREST, BIOME_VOLCANO, BIOME_MOUNTAIN, BIOME_SNOW, BIOME_GRAVEYARD,
  BIOME_COUNT
};

// Debug override set by the BIOME console command; -1 = follow the species.
int8_t gBiomeOverride = -1;

void handleSerial() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  if (line.length() == 0) return;
  if (sdSerialCommand(line)) return;

  if (line == "HATCH") {
    pet.eggTap(); pet.eggTap(); pet.eggTap();
    Serial.println("DONE");
  } else if (line.startsWith("SPEC ")) {
    int n = line.substring(5).toInt();
    if (n >= 1 && n <= DEX_COUNT) {
      pet.prevSpeciesId = pet.speciesId;
      pet.speciesId = n;
      Serial.printf("especie #%d %s\n", n, DEX_TBL[n].name);
    }
    Serial.println("DONE");
  } else if (line.startsWith("BIOME ")) {
    int n = line.substring(6).toInt();
    if (n >= 0 && n < BIOME_COUNT) {
      gBiomeOverride = (int8_t)n;
      Serial.printf("biome %d\n", n);
    }
    Serial.println("DONE");
  } else if (line.startsWith("LVL ")) {
    // level() is 1 + age/rate, so the age for level N is (N-1) rates -- this
    // used to set N and hand back N+1, which is a poor thing for a command
    // named LVL to do when it is what every balance check is anchored on.
    long want = line.substring(4).toInt();
    if (want < 1) want = 1;
    if (want > MAX_LEVEL) want = MAX_LEVEL;
    pet.ageMinutes = (uint32_t)(want - 1) * MINUTES_PER_LEVEL;
    pet.saveNow();
    Serial.printf("lvl=%u\n", pet.level());
  } else if (line == "STEPS ON") {
    setStepCounter(true);
    Serial.println("steps_enabled=1");
  } else if (line == "STEPS OFF") {
    setStepCounter(false);
    Serial.println("steps_enabled=0");
  } else if (line.startsWith("STEPS ")) {
    long want = line.substring(6).toInt();
    if (want < 0) want = 0;
    if (want > STEP_MAX) want = STEP_MAX;
    pet.setStepsToday((uint32_t)want);
    pet.saveNow();
    Serial.printf("steps=%lu\n", (unsigned long)pet.stepsToday());
  } else if (line == "STEPS") {
    Serial.printf("steps=%lu enabled=%u claim=%u\n", (unsigned long)pet.stepsToday(),
                  gStepCounterEnabled ? 1 : 0, (unsigned)pet.stepClaim);
  } else if (line == "MAX" && gEmuDebug) {
    // MAX: the fully-raised creature, in one command. LVL 100 + IV 31 x4 + TR at
    // the ceiling + no care mistakes, which is otherwise four commands in the
    // right order -- TR has to come after IV, because trMaxFor() is what caps it.
    //
    // EMULATOR ONLY, gated on gEmuDebug. Not because it is dangerous but because
    // it is not earned: this is a game about raising something slowly, and a
    // one-word cheat on a board would be a way to skip the whole point of it by
    // accident. The board still compiles this; see the flag's note.
    //
    // Deliberately BEFORE any startsWith("MA...") branch would go, and an exact
    // match, so it cannot shadow a future command.
    pet.ivAtk = pet.ivDef = pet.ivSpe = pet.ivHp = 31;
    pet.trAtk = pet.trMaxAtk();
    pet.trDef = pet.trMaxDef();
    pet.trSpe = pet.trMaxSpe();
    pet.ageMinutes = (uint32_t)(MAX_LEVEL - 1) * MINUTES_PER_LEVEL;
    pet.careMistakes = 0;
    pet.relearnFromLevel();          // a level 100 creature knows level 100 moves
    pet.saveNow();
    Serial.printf("lvl=%u iv=31/31/31/31 tr=%u/%u/%u\n", pet.level(),
                  pet.trAtk, pet.trDef, pet.trSpe);
    Serial.println("DONE");
  } else if (line.startsWith("MISS ")) {
    // MISS <n>: sets the care mistakes -- "descuidos", the desc= on STATS.
    // Each one pushes every evolution threshold up a level, so a creature that
    // was neglected early evolves late; MISS 0 forgives that. Its sibling
    // commands are IV, TR and LVL.
    long m = line.substring(5).toInt();
    if (m < 0) m = 0;
    if (m > 255) m = 255;
    pet.careMistakes = (uint8_t)m;
    pet.saveNow();
    Serial.printf("desc=%u\n", pet.careMistakes);
  } else if (line.startsWith("TR ")) {
    // TR <atk> <def> <spe>: sets the TRAINING (this game's EVs), for testing a
    // fully-raised creature without playing the minigames for an hour. Each is
    // clamped to trMaxFor(iv), the same IV-bound ceiling the games enforce, so
    // this cannot produce a creature the player could not have raised.
    int v[3] = { 0, 0, 0 };
    int n = sscanf(line.c_str() + 3, "%d %d %d", &v[0], &v[1], &v[2]);
    if (n >= 1) {
      int a = v[0], d = (n >= 2) ? v[1] : v[0], e = (n >= 3) ? v[2] : v[0];
      pet.trAtk = (uint8_t)(a < 0 ? 0 : (a > pet.trMaxAtk() ? pet.trMaxAtk() : a));
      pet.trDef = (uint8_t)(d < 0 ? 0 : (d > pet.trMaxDef() ? pet.trMaxDef() : d));
      pet.trSpe = (uint8_t)(e < 0 ? 0 : (e > pet.trMaxSpe() ? pet.trMaxSpe() : e));
      pet.saveNow();
    }
    Serial.printf("tr=%u/%u/%u topes=%u/%u/%u\n", pet.trAtk, pet.trDef, pet.trSpe,
                  pet.trMaxAtk(), pet.trMaxDef(), pet.trMaxSpe());
  } else if (line.startsWith("IV ")) {
    // IV <fue> <def> <vel> <vit>: fija los valores individuales (pruebas).
    // Con "IV 31 31 31 31" se ve el techo; con "IV 8 8 8 8" el suelo.
    int v[4] = { 16, 16, 16, 16 };
    int n = sscanf(line.c_str() + 3, "%d %d %d %d", &v[0], &v[1], &v[2], &v[3]);
    if (n >= 1) {
      for (int i = 0; i < 4; i++) v[i] = v[i] < 0 ? 0 : (v[i] > 31 ? 31 : v[i]);
      pet.ivAtk = v[0];
      pet.ivDef = (n >= 2) ? v[1] : v[0];
      pet.ivSpe = (n >= 3) ? v[2] : v[0];
      pet.ivHp = (n >= 4) ? v[3] : v[0];
      if (pet.trAtk > pet.trMaxAtk()) pet.trAtk = pet.trMaxAtk();
      if (pet.trDef > pet.trMaxDef()) pet.trDef = pet.trMaxDef();
      if (pet.trSpe > pet.trMaxSpe()) pet.trSpe = pet.trMaxSpe();
    }
    pet.saveNow();   // IV used to change RAM only and never write
    Serial.printf("iv=%u/%u/%u/%u topes=%u/%u/%u\n", pet.ivAtk, pet.ivDef,
                  pet.ivSpe, pet.ivHp, pet.trMaxAtk(), pet.trMaxDef(), pet.trMaxSpe());
    Serial.println("DONE");
  } else if (line.startsWith("TIME ")) {
    uint32_t e = (uint32_t)line.substring(5).toInt();
    rtcSetEpoch(e);
    pet.setClock(e);
    Serial.printf("rtc=%u\n", rtcEpoch());
    Serial.println("DONE");
  } else if (line.startsWith("RTCSET ")) {  // solo RTC (simular apagados en pruebas)
    rtcSetEpoch((uint32_t)line.substring(7).toInt());
    Serial.printf("rtc=%u\n", rtcEpoch());
    Serial.println("DONE");
  } else if (line == "TIME") {
    Serial.printf("rtc=%u\n", rtcEpoch());
    Serial.println("DONE");
  } else if (line == "GAL") {
    galleryOpen = !galleryOpen;
    galleryDetail = 0;
    galleryDirty = true;
    if (!galleryOpen) galleryPmd.unload();
    Serial.println("DONE");
  } else if (line == "EGGS") {
    // simula 20 tiradas de huevo (no cambia el estado del juego)
    for (int i = 0; i < 20; i++) {
      int16_t d = pet.pickEggSpecies();
      Serial.printf("%d:%s(r%u) ", d, DEX_TBL[d].name, DEX_TBL[d].rarity);
    }
    Serial.println();
    Serial.println("DONE");
  } else if (line == "BAG") {
    for (uint8_t i = 0; i < bag.distinctCount(); i++) {
      ItemKey k = bag.keyAt(i);
      Serial.printf("%u:%s x%u\n", k, itemEntry(k).name, bag.count(k));
    }
    Serial.println("DONE");
  } else if (line.startsWith("GIVE ")) {
    // GIVE <key> [n]: stock the bag, so catching can be exercised without
    // grinding wild wins first.
    int key = 0, n = 1;
    if (sscanf(line.c_str() + 5, "%d %d", &key, &n) >= 1 &&
        itemValid((ItemKey)key)) {
      uint8_t got = bag.add((ItemKey)key, (uint8_t)(n > 0 ? n : 1));
      Serial.printf("%s x%u (+%u)\n", ITEM_TBL[key].name,
                    bag.count((ItemKey)key), got);
    } else {
      Serial.println("bad item");
    }
    Serial.println("DONE");
  } else if (line == "WILD" || line == "WILD HARD") {
    bool hard = (line == "WILD HARD");
    if (startWildBattle(currentExploreRegion(), hard))
      Serial.printf("wild %s Lv.%u%s iv=%u/%u/%u/%u\n", DEX_TBL[wildDex].name,
                    wildLvl, wildShiny ? " *SHINY*" : "",
                    wildIv[0], wildIv[1], wildIv[2], wildIv[3]);
    else
      Serial.println("no encounter (egg, ceremony, or no sprite pack)");
    Serial.println("DONE");
  } else if (line.startsWith("FOCUS ")) {
    // FOCUS <slot>: swap the creature on the main screen with a party slot,
    // which is the console half of the MAKE ACTIVE button.
    int s = -1;
    if (sscanf(line.c_str() + 6, "%d", &s) == 1 && s >= 0 && s < PARTY_SLOTS &&
        !party.slots[s].empty()) {
      if (focusSwap((uint8_t)s))
        Serial.printf("raising %s Lv.%u\n", DEX_TBL[pet.speciesId].name, pet.level());
      else Serial.println("FOCUS SAVE FAIL");
    } else {
      Serial.println("empty or out of range");
    }
    Serial.println("DONE");
  } else if (line.startsWith("EGG ")) {
    // EGG <dex> [shiny]: hatch a chosen species right now. The legendary and
    // shiny IV guarantees only apply at hatch time, so this is the only way to
    // exercise them on hardware (SHINY below just toggles the flag afterwards).
    int dex = 0, sh = 0;
    int n = sscanf(line.c_str() + 4, "%d %d", &dex, &sh);
    if (n >= 1 && dex >= 1 && dex <= DEX_COUNT) {
      pet.dbgHatchAs(dex, sh != 0);
      Serial.printf("%s%s iv=%u/%u/%u/%u\n", DEX_TBL[dex].name,
                    pet.shiny ? " *SHINY*" : "", pet.ivAtk, pet.ivDef,
                    pet.ivSpe, pet.ivHp);
    }
    Serial.println("DONE");
  } else if (line.startsWith("BATTLE")) {
    // BATTLE <dex> [level] -- the only way in until the trainer roster exists
    int dex = 0, lvl = 0;
    int n = sscanf(line.c_str() + 6, "%d %d", &dex, &lvl);
    if (n >= 1 && dex >= 1 && dex <= DEX_COUNT) {
      startBattle(dex, lvl > 0 ? (uint8_t)lvl : pet.level());
      Serial.printf("battle vs %s Lv.%u\n", DEX_TBL[dex].name, btlFoe.level);
    } else {
      Serial.println("uso: BATTLE <dex> [nivel]");
    }
    Serial.println("DONE");
  } else if (line == "SHINY") {  // alterna shiny del actual (pruebas)
    pet.shiny = !pet.shiny;
    Serial.printf("shiny=%d\n", pet.shiny);
    Serial.println("DONE");
  } else if (line.startsWith("NICK ")) {
    pet.rename(line.substring(5).c_str());
    Serial.printf("nick=%s\n", pet.nick);
    Serial.println("DONE");
  } else if (line == "CAREDAY") {  // simula un dia nuevo cuidado (pruebas)
    pet.setClock(pet.lastSeenEpoch + 86400);
    pet.caress();
    Serial.printf("streak=%u bond=%u medals=0x%X\n", pet.streak, pet.bond, pet.medals);
    Serial.println("DONE");
  } else if (line == "BYE") {
    pet.startFarewell();
    Serial.println("DONE");
  } else if (line == "RUN") {
    pet.startRunaway();
    Serial.println("DONE");
  } else if (line == "BEEP") {
    sfxPlay(SFX_HATCH);  // prueba de audio
    Serial.println("DONE");
  } else if (line == "MUSIC") {
    for (uint8_t i = 0; i < audioTrackCount(); i++)
      Serial.printf("%u %s\n", i, audioTrackName(i));
    Serial.println("DONE");
  } else if (line == "MUSIC OFF") {
    audioMusic(MUS_NONE);
    Serial.println("DONE");
  } else if (line.startsWith("MUSIC ")) {
    const char *arg = line.c_str() + 6;
    int t = atoi(arg);
    if (*arg < '0' || *arg > '9' || t >= audioTrackCount()) { Serial.println("MUSIC ?"); return; }
    if (!audioEnabled()) Serial.println("sound is OFF in settings");
    audioPlayTrack((uint8_t)t);
    Serial.printf("playing %s\n", audioTrackName((uint8_t)t));
  } else if (line == "TUNES" || line == "TUNES ALL") {
    if (line == "TUNES ALL") { pet.tunes = (uint16_t)((1u << TUNE_COUNT) - 1); pet.saveNow(); }
    for (uint8_t t = 0; t < TUNE_COUNT; t++)
      Serial.printf("%u %s %s\n", t, audioTrackName(t), pet.tuneUnlocked(t) ? "OPEN" : "locked");
    Serial.println("DONE");
  } else if (line == "ABANDON") {
    pet.dbgRunawayReady();  // fuerza el estado "lista para escaparse" (test del boton)
    Serial.println("DONE");
  } else if (line == "EXPORT") {
    // Prints the whole save as a block of IMPORT commands. Pasting that block
    // back is the restore -- there is no separate format to get wrong, and no
    // single 2000-character line for a terminal to mangle.
    //
    // saveExport() reads the checkpoints only (see save.cpp) -- those are what
    // save() and persist() write on every change, so nothing needs forcing
    // fresh here first.
    uint8_t *buf = static_cast<uint8_t *>(saveAlloc(SAVE_TRANSFER_MAX));
    if (!buf) { Serial.println("EXPORT FAIL"); return; }
    size_t n = saveExport(buf, SAVE_TRANSFER_MAX);
    if (!n) { free(buf); Serial.println("EXPORT FAIL"); return; }
    Serial.printf("# TamaPoke save, %u bytes. Paste this whole block back.\n",
                  (unsigned)n);
    for (size_t i = 0; i < n; i += 48) {
      Serial.print("IMPORT ");
      for (size_t j = i; j < i + 48 && j < n; j++) Serial.printf("%02X", buf[j]);
      Serial.println();
    }
    Serial.println("IMPORT");        // the empty one commits
    free(buf);
  } else if (line.startsWith("IMPORT")) {
    // IMPORT <hex>   append a chunk
    // IMPORT         commit what has been appended
    static uint8_t *in = nullptr;
    static size_t inN = 0;
    auto resetImport = [&]() { free(in); in = nullptr; inN = 0; };
    String hex = line.substring(6);
    hex.trim();
    if (hex.length()) {
      if (hex.length() & 1) { Serial.println("IMPORT ODD"); resetImport(); return; }
      if (!in) in = static_cast<uint8_t *>(saveAlloc(SAVE_TRANSFER_MAX));
      if (!in) { Serial.println("IMPORT FULL"); resetImport(); return; }
      for (size_t i = 0; i + 1 < (size_t)hex.length(); i += 2) {
        if (inN >= SAVE_TRANSFER_MAX) { Serial.println("IMPORT FULL"); resetImport(); return; }
        auto nyb = [](char c) -> int {
          if (c >= '0' && c <= '9') return c - '0';
          if (c >= 'A' && c <= 'F') return c - 'A' + 10;
          if (c >= 'a' && c <= 'f') return c - 'a' + 10;
          return -1;
        };
        const char *hs = hex.c_str();
        int hi = nyb(hs[i]), lo = nyb(hs[i + 1]);
        if (hi < 0 || lo < 0) { Serial.println("IMPORT BAD"); resetImport(); return; }
        in[inN++] = (uint8_t)((hi << 4) | lo);
      }
      Serial.println("IMPORT MORE");
      return;                        // wait for the next chunk or commit
    }
    if (!inN) { resetImport(); Serial.println("IMPORT EMPTY"); return; }
    bool ok = saveImport(in, inN);
    Serial.println(ok ? "IMPORT OK" : "IMPORT REJECTED");
    resetImport();
    if (!ok && saveRestorePending()) {
      saveInhibited = true;
      delay(100);
      ESP.restart();
      return;
    }
    if (ok) { Serial.println("DONE"); delay(100); ESP.restart(); }
  } else if (line == "WIPE") {
    // Set BEFORE the restart, because the restart runs the shutdown handler, and
    // that handler's whole job is to flush a pending save. Without this it would
    // write the creature that was just deleted straight back into the empty NVS.
    saveInhibited = true;
    if (!pet.factoryReset()) {
      Serial.println("WIPE FAIL");
      if (resetArmed()) { delay(100); ESP.restart(); }
      else saveInhibited = false;
      return;
    }
    Serial.println("DONE");
    delay(100);
    ESP.restart();
  } else if (line.startsWith("PARTY")) {
    // PARTY          list the party
    // PARTY <dex>    bank a level-50 specimen (fills slots up for testing)
    // PARTY CLEAR    empty it
    String arg = line.substring(5);
    arg.trim();
    if (arg == "CLEAR") {
      for (int i = 0; i < PARTY_SLOTS; i++)
        if (!party.releaseAt(i)) { Serial.println("PARTY SAVE FAIL"); return; }
    } else if (arg.length()) {
      int d = arg.toInt();
      if (d >= 1 && d <= DEX_COUNT) {
        PartyMon m;
        m.dex = d;
        m.level = 50;
        m.ivAtk = m.ivDef = m.ivSpe = m.ivHp = 20;
        m.trAtk = m.trDef = m.trSpe = 50;
        Serial.println(party.add(m) ? "added" :
                       (party.saveHealthy() && party.writable() ? "party full" : "PARTY SAVE FAIL"));
      }
    }
    Serial.printf("party %u/%u:", party.count(), PARTY_SLOTS);
    for (int i = 0; i < PARTY_SLOTS; i++) {
      const PartyMon &m = party.slots[i];
      if (m.empty()) Serial.print(" -");
      else Serial.printf(" %s%s(nv%u)", DEX_TBL[m.dex].name, m.shiny ? "*" : "", m.level);
    }
    Serial.println();
    Serial.println("DONE");
  } else if (forkFeatures() && line.startsWith("FORM")) {
    // ANDROID FORK (12f), for trying kept forms without an adventure:
    // FORM <slot 1-6> <form id>   keep that form on a party creature
    // FORM <slot> 0               nothing changes: a form id of 0 is refused
    int slot = 0, id = 0;
    if (sscanf(line.c_str() + 4, "%d %d", &slot, &id) == 2 && slot >= 1 && slot <= PARTY_SLOTS &&
        id >= 0 && id <= FORM_COUNT) {
      const PartyMon &m = party.slots[slot - 1];
      Serial.println(!m.empty() && forkKeepForm(monKey(m), m.dex, (uint8_t)id) ? "kept" : "FORM FAIL");
    } else {
      Serial.println("FORM <slot 1-6> <form id>");
    }
    Serial.println("DONE");
  } else if (line == "REG") {
    Serial.printf("pokedex %u/%u:", pet.registeredCount(), DEX_COUNT);
    for (int i = 1; i <= DEX_COUNT; i++)
      if (pet.isRegistered(i)) Serial.printf(" %d", i);
    Serial.println();
    Serial.println("DONE");
  } else if (line == "HEALTH") {
    Serial.printf("up=%lus heap=%u min=%u sd=%d mon=%d\n",
                  (unsigned long)(millis() / 1000), ESP.getFreeHeap(),
                  ESP.getMinFreeHeap(), sdReady, pmd.loaded || mon.loaded);
    // PSRAM is where the sprites and the framebuffer live, so a memory problem
    // shows up here long before it shows up in the heap figure above.
    Serial.printf("psram=%u screen=%s btlspr=%d/%d\n", (unsigned)ESP.getFreePsram(),
                  SCREEN_NAME[uiCurrentScreen() % SCR_COUNT],
                  btlPmd[0].loaded ? 1 : 0, btlPmd[1].loaded ? 1 : 0);
    // The same two lines the periodic heartbeat prints. Typed on a board is when
    // you actually want them, and a console HEALTH that reported LESS than the
    // automatic one is § "A rule enforced in one path but not in its twin".
    Serial.printf("save=%s collection=%s pending=%d pmu_err=%u\n",
                  pet.saveHealthy() ? "ok" : "BROKEN",
                  party.saveHealthy() ? "ok" : "BROKEN",
                  pet.savePending() ? 1 : 0,
                  (unsigned)pmuReadErrors());
    nvsReport("health");
    gNvsLow = nvsLowOnSpace();
    Serial.println("DONE");
  } else if (line == "STATS") {
    // A stable per-board label, for the web installer's backup history so two
    // devices' saves can be told apart. The efuse MAC is fixed in silicon and
    // needs no storage. It is NOT a secret and NOTHING is authorised by it --
    // which is why the installer keeps its history in the browser rather than
    // on a server keyed by this.
    Serial.printf("board=%012llX\n", ESP.getEfuseMac());
    // Its own line: the installer matches board= as a whole line, and older pages must still.
    Serial.printf("fw=%s\n", FW_VERSION);
    Serial.printf("spec=%d nv=%u com=%u fel=%u ene=%u lim=%u desc=%u sd=%d mon=%d bat=%d usb=%d rtc=%u\n",
                  pet.speciesId, pet.level(), pet.fullness, pet.joy, pet.energy,
                  pet.hygiene, pet.careMistakes, sdReady, mon.loaded,
                  batPercent(), usbPresent(), rtcEpoch());
    Serial.printf("peso=%u fue=%u def=%u vel=%u vit=%u baya=%d\n",
                  pet.weight, pet.atkStat(), pet.defStat(), pet.speStat(),
                  pet.vitStat(), pet.berryKnown);
    Serial.printf("iv=%u/%u/%u/%u tr=%u/%u/%u topes=%u/%u/%u\n",
                  pet.ivAtk, pet.ivDef, pet.ivSpe, pet.ivHp,
                  pet.trAtk, pet.trDef, pet.trSpe,
                  pet.trMaxAtk(), pet.trMaxDef(), pet.trMaxSpe());
    Serial.printf("shiny=%d streak=%u/%u bond=%u medals=0x%X(%u) nick=%s\n",
                  pet.shiny, pet.streak, pet.bestStreak, pet.bond, pet.medals,
                  pet.totalMedals, pet.nick);
    Serial.println("DONE");
  }
}

// ---------- entrada tactil ----------

bool inPetZone(int16_t x, int16_t y) {
  // Taller on a phone, where the creature is drawn bigger (gPetBoost).
  return x > 110 && x < 356 && y > (uiPetTall() ? 40 : 95) && y < 310;
}

// Holding on an awake, hatched companion on Home cuddles it (+joy/+bond),
// plays its species cry, and strikes a happy pose without ever opening a
// destructive confirmation dialog (issue #24).
bool mainPetHold(int16_t x, int16_t y) {
  if (uiCurrentScreen() != SCR_MAIN || feedMenuUntil || choiceKind ||
      confirmUntil || bathUntil || pet.isEgg() || pet.sleeping ||
      pet.ceremony != CER_NONE || pet.evolving() || !inPetZone(x, y))
    return false;
  pet.cuddle();
  audioCry(pet.speciesId);
  uint8_t flair = pmd.has(PMD_POSE) ? PMD_POSE
                  : (pmd.has(PMD_NOD) ? PMD_NOD : 0xFF);
  if (flair != 0xFF) {
    uint32_t now = millis();
    beh.mode = 2;
    beh.act = flair;
    beh.t0 = now;
    beh.until = deadlineIn(pmdActTotalMs(pmd.acts[flair]) * 2);
  }
  return true;
}

// el toque se resuelve al LEVANTAR el dedo para distinguir tap de deslizar
void handleTouch() {
  static uint32_t lastPoll = 0;
  if (millis() - lastPoll < 20) return;  // 50 Hz le sobra a un dedo
  lastPoll = millis();
  // solo tocamos el bus si el chip aviso por INT o si el dedo sigue abajo (hay
  // que detectar el levantamiento). Leer el CST9217 dormido se colgaba ~1s y
  // congelaba el loop entero; SensorLib no respeta el timeout de Wire.
  if (!gTouchIrq && !wasPressed) return;
  gTouchIrq = false;
  int16_t x, y;
  bool pressed = touch.getPoint(&x, &y, 1) > 0;
  // A square screen on a taller canvas is drawn centred; give its handlers the
  // coordinates they were written against. 0 on the board.
  if (pressed) y -= uiTouchOy();

  // The minigames on a phone. A hit lands when the finger goes DOWN, inside the
  // game's square, and that finger is then spent: it cannot also turn into a
  // swipe out of the game. Any other press is an ordinary gesture, so the back
  // arrow and Back still leave, keeping what was earned -- but no swipe does
  // (uiGameSwipeHeld()): a MISSED tap that slid lifted as one -- and a tap
  // that is neither does nothing (onTap()). Nothing outside the square ends
  // a game: the board's quit strip at the top (y < 72) used to extend over the
  // whole band above the square, so a stray tap there threw a session away.
  static bool gameFingerHit = false;
  if (uiTallFor(SCR_GAME) && uiCurrentScreen() == SCR_GAME) {
    if (pressed && !wasPressed && !touchOnlyWakes()) {
      gameFingerHit = gamePress(x, y);
      if (gameFingerHit) lastInteract = millis();
    }
    if (gameFingerHit) {
      if (!pressed) gameFingerHit = false;
      wasPressed = pressed;
      return;
    }
  } else {
    gameFingerHit = false;
  }

  // ANDROID FORK: the type ritual (fork_ritual.h, section 19) takes every
  // finger on the pet screen while it runs, the way the scrub below does: one
  // that goes down in the scene is the ritual's until it lifts, so a flick is
  // never read as a swipe, a stroke or the hold. One that goes down anywhere
  // else -- the header, the lower panel, the tab bar -- is swallowed, and if it
  // is a tap, it stops the ritual. Never on the board.
  {
    static bool ritFinger = false, ritOff = false;
    static int16_t ritX0 = 0, ritY0 = 0, ritXl = 0, ritYl = 0;
    const bool riting = forkRitualActive() && uiCurrentScreen() == SCR_MAIN && !touchOnlyWakes();
    if (riting || ritFinger || ritOff) {
      const int16_t rx = (int16_t)(x - (int)beh.x), ry = (int16_t)(y - uiSceneOy() - PET_GROUND);
      if (pressed) {
        if (!wasPressed && riting) {
          int zt, zb;
          ritZone(&zt, &zb);
          ritFinger = y >= zt && y < zb && !ritCloseHit(x, y);
          ritOff = !ritFinger;   // off the scene, or on the close button
          ritX0 = x; ritY0 = y;
          if (ritFinger) forkRitualDown(rx, ry, millis());
        } else if (ritFinger && riting) {
          forkRitualMove(rx, ry, millis());
        }
        ritXl = x; ritYl = y;
        lastInteract = millis();
      } else {
        const bool still = abs(ritXl - ritX0) < 30 && abs(ritYl - ritY0) < 30;
        if (ritFinger && riting)
          forkRitualUp((int16_t)(ritXl - (int)beh.x), (int16_t)(ritYl - uiSceneOy() - PET_GROUND), millis());
        if (ritOff && riting && still) {
          forkRitualCancel();
          sfxPlay(SFX_TAP);
        }
        ritFinger = ritOff = false;
      }
      wasPressed = pressed;
      return;
    }
  }

  // ANDROID FORK: the scrub (fork.h section 17) takes every finger on the pet
  // screen while it runs, so a rub is never read as a swipe or a stroke. A tap
  // off the creature stops it, keeping what was wiped. A finger that began on
  // the scrub stays the scrub's until it lifts, even if the last spot goes (or
  // the time runs out) under it: the rest of that rub would otherwise arrive as
  // a gesture with no beginning, and it opened the card. Never on the board.
  //
  // The one exception is a TAP on a call-to-action button (evolve, farewell,
  // runaway): those are drawn over the creature, on top of the dirt, and
  // swallowing their taps let a player scrub away "behind" an evolve button
  // that did nothing. Such a tap stops the scrub, keeping what was wiped, and
  // is then answered as an ordinary tap.
  static bool scrubFinger = false;
  static int16_t scrubX0 = 0, scrubY0 = 0, scrubXl = 0, scrubYl = 0;
  const bool scrubbing = forkScrubActive() && uiCurrentScreen() == SCR_MAIN && !touchOnlyWakes();
  if (scrubbing || scrubFinger) {
    if (pressed) {
      const int16_t sx = (int16_t)(x - (int)beh.x), sy = (int16_t)(y - uiSceneOy() - PET_GROUND);
      if (!wasPressed && scrubbing) { scrubFinger = true; scrubX0 = x; scrubY0 = y; }
      if (scrubFinger && scrubbing) forkScrubRub(sx, sy, !wasPressed);
      scrubXl = x; scrubYl = y;
      lastInteract = millis();
    } else if (scrubFinger) {
      scrubFinger = false;
      const bool still = abs(scrubXl - scrubX0) < 30 && abs(scrubYl - scrubY0) < 30;
      if (scrubbing && still && uiCtaAt(scrubX0, scrubY0 - uiSceneOy())) {
        forkScrubStop(pet);
        wasPressed = pressed;
        onTap(scrubX0, scrubY0);
        return;
      }
      if (scrubbing && still && !inPetZone(scrubX0, scrubY0 - uiSceneOy()))
        forkScrubStop(pet);
    }
    wasPressed = pressed;
    return;
  }

  // saco de entrenamiento: cada toque cuenta al instante (aporrear rapido)
  if (sackOpen && !uiTallFor(SCR_GAME)) {
    if (pressed && !wasPressed) {
      lastInteract = millis();
      if (y < 72) leaveSack();       // tocar arriba = salir, conservando lo ganado
      else sackTapAt(x, y);
    }
    wasPressed = pressed;
    return;
  }

  if (pressed && !wasPressed) {  // empieza el gesto
    tX0 = tXl = x;
    tY0 = tYl = y;
    tStart = millis();
    holdFired = false;
    // A drag that STARTS on the rim is a scroll, not a swipe. Deciding it at
    // touch-down rather than on release is what keeps it unambiguous: the
    // finger never has to be told afterwards what it meant.
    // On a rectangle there is no rim: a vertical swipe anywhere pages instead
    // (uiSwipePage), so the edge strip would only fight it.
    rimActive = gPanelRound && uiOnRim(x, y) && uiRimPages() > 1;
    rimA0 = uiRimAngle(x, y);
    rimSteps = 0;
    rimMoved = false;
    swallowGesture = touchOnlyWakes() || transferMode();  // waking or mid-transfer: no action
    uiScrollGrab(x, y, swallowGesture);           // a rectangle's list: catch a fling, maybe scroll
    uiMenuPullGrab(x, y, swallowGesture);         // the phone's pull-down menu, maybe
    forkStrokeBegin(x, y);   // ANDROID FORK: a stroke or a tickle (fork.h section 9); only tracks
    if (screenOff) pet.setScreenOff(false);        // waking the screen wakes it
    screenOff = false;
    lastInteract = millis();
  } else if (pressed) {  // sigue apoyado
    tXl = x;
    tYl = y;
    uiScrollMove(x, y);
    uiMenuPullMove(x - tX0, y - tY0);
    forkStrokeMove(x, y);   // ANDROID FORK
    if (rimActive && !swallowGesture) {
      float d = uiRimAngle(x, y) - rimA0;
      while (gPanelRound && d > 180.0f) d -= 360.0f;
      while (gPanelRound && d < -180.0f) d += 360.0f;
      if (d > 6.0f || d < -6.0f) rimMoved = true;
      int want = (int)(d / RIM_STEP);
      while (rimSteps < want) { onRim(1); rimSteps++; }
      while (rimSteps > want) { onRim(-1); rimSteps--; }
    }
    // pulsacion larga sin moverse sobre el bicho -> dialogo de soltar
    //
    // Gated on the MAIN screen, not on a hand-maintained list of screens to
    // exclude. That list had gallery/card/keyboard/clock on it and nothing
    // else, so the hold still fired on the party, box, gym, battle, player and
    // menu screens -- every one of which draws something inside inPetZone.
    // On the party screen it was genuinely dangerous: the grid overlaps the
    // zone, so holding a party slot opened "release the live pet?", and that
    // dialog's YES box sits on top of party slot 4. Hold a slot, tap where you
    // think a creature is, lose the creature you are actually raising.
    // One question with one answer, so a new screen cannot be forgotten.
    if (!holdFired && !swallowGesture && !rimActive && millis() - tStart >= 1000 &&
        abs(tXl - tX0) < 30 && abs(tYl - tY0) < 30 && boxHubHold(tX0, tY0))
      holdFired = true;
    if (!holdFired && !swallowGesture && !rimActive && millis() - tStart >= 900 &&
        abs(tXl - tX0) < 30 && abs(tYl - tY0) < 30 &&
        !forkAway(pet) && !forkStrokeBusy() &&   // ANDROID FORK: not while it is out, nor mid-tickle (false on the board)
        mainPetHold(tX0, tY0 - uiSceneOy()))     // the phone's scene sits lower; 0 on the board
      holdFired = true;
    // There used to be a 3 s hold on the creature here that opened the release
    // dialog. It is gone (issue #24): holding a pet you are petting is too easy
    // to do by accident, and the same action lives in MENU -> RETIRE.
  } else if (wasPressed) {  // levanta el dedo: resolver gesto
    lastInteract = millis();
    int dx = tXl - tX0, dy = tYl - tY0;
    uint32_t dt = millis() - tStart;
    if (rimMoved) { rimActive = false; wasPressed = pressed; return; }   // it was a scroll
    if (uiScrollRelease()) { wasPressed = pressed; return; }            // so was this
    if (uiMenuPullRelease(dy, dt)) { wasPressed = pressed; return; }    // and this, the menu
    if (!holdFired && !swallowGesture) {
      // A phone pages like a list scrolls: a short flick or a slow drag both
      // count, so paging takes any mostly-vertical move past the tap's 40 px,
      // with no time limit (uiPageDrag). The board's 80 px / 800 ms swipe is
      // for the deliberate gestures: the tile axis and BACK.
      // ANDROID FORK: a stroke or a tickle on the creature (fork.h section 9),
      // before the swipes: it has reversed twice, which no swipe does. False on
      // the board.
      // choiceKind, not choiceUntil: the dialog's timer is left set when it is
      // answered or expires, so it said "a dialog is open" forever after one.
      if (uiCurrentScreen() == SCR_MAIN && !confirmUntil && !choiceKind &&
          inPetZone(tX0, tY0 - uiSceneOy()) && forkPetStroke(pet, forkStrokeKind(), millis())) {}
      else if (uiPageDrag(dx, dy) && uiSwipePage(dy > 0 ? 1 : -1)) {}
      else if (uiSwipeAxis(dx, dy) == 1 && dt < 800) onSwipe(dx > 0 ? 1 : -1);
      else if (uiSwipeAxis(dx, dy) == 2 && dt < 800) {
        if (!uiSwipePage(dy > 0 ? 1 : -1)) onSwipeV(dy > 0 ? 1 : -1);
      }
      else if (dt < 1500 && abs(dx) < 40 && abs(dy) < 40) uiScrollTap(tX0, tY0);
    }
    rimActive = false;
  }
  wasPressed = pressed;
}

// deslizar vertical: DOWN is back, UP is deeper.
//
// One meaning per direction, on every screen. It used to be a per-screen
// grab-bag -- vertical closed some screens, changed region on others, and on
// the main screen down opened the player card while up opened the creature's.
// The player card is a tile now, so down is free to mean the one thing a round
// UI most needs and never had: a back gesture that works everywhere.

void openClock();  // prototipo

void onSwipeV(int dir) {
  if (pet.awaitingStarter()) {  // bloqueado durante la eleccion de inicial
    // ANDROID FORK: on the phone, Back from the starters returns to the region
    // chooser, where the starters were chosen from. Nothing has been chosen
    // yet, so there is nothing to undo. The region chooser stays the root.
    if (dir > 0 && starterRegionDone && uiTallFor(SCR_STARTER)) {
      starterRegionDone = false;
      sfxPlay(SFX_TAP);
    }
    return;
  }
  if (menuOpen) { menuOpen = false; return; }   // any swipe closes the menu
  // ANDROID FORK: a type ritual takes every finger in the scene, so only Back
  // and the arrow arrive here while one runs. Both stop it (section 19).
  if (forkRitualActive()) {
    if (dir > 0) forkRitualCancel();
    return;
  }
  if (battleOpen) return;   // no swiping out of a fight
  const bool back = dir > 0;
  if (helpOpen) { if (back) closeForkHelp(); return; }   // ANDROID FORK: a modal, like the others

  // Modals and sheets: down backs out, up has nowhere deeper to go.
  if (pickOpen)     { if (back) pickOpen = false; return; }
  if (lanOpen)      { if (back) { lanLeave(); lanOpen = false; } return; }
  if (trainOpen)    { if (back) trainOpen = false; return; }
  if (bagOpen)      { if (back) bagOpen = false; return; }
  if (evoPickOpen)  { if (back) evoPickOpen = false; return; }
  if (movePickOpen) { if (back) movePickOpen = false; return; }
  if (boxOpen) {
    if (back) {
      if (boxJumpOpen) boxJumpOpen = false;
      else if (boxDetail) { boxDetail = 0; releaseConfirm = false; }
      else { boxOpen = false; boxSel = 0; }
    }
    return;
  }
  // Either minigame exits on a swipe, keeping what was earned. A swipe cannot
  // be confused with a ball hit -- the gesture resolver separates them -- which
  // the header tap no longer could once the ball became hittable up there.
  if (uiGameSwipeHeld()) return;   // ANDROID FORK: Back only, on a phone
  if (gameOpen) { leaveGame(); return; }
  if (sackOpen) { leaveSack(); return; }
  if (spdOpen)  { leaveSpeed(); return; }
  if (memoOpen) { leaveMemo(); return; }
  if (jukeOpen) { if (back) jukeOpen = false; return; }
  if (kbOpen || pet.ceremony) return;
  if (clockOpen) {
    // The confirm is a level of depth: down dismisses it rather than leaving the
    // screen out from under it. A swipe must never be able to CONFIRM a wipe,
    // only decline one.
    if (resetConfirm) { if (back) resetConfirm = false; return; }
    if (back) clockOpen = false;
    return;
  }

  if (exploreOpen) { if (back) uiTileGo(TILE_PET); return; }

  // The two multi-region tiles are two levels deep: chooser, then ladder/grid.
  // DOWN walks back out of them one step at a time; UP keeps the region
  // shortcut, which is now a convenience rather than the only way in.
  if (gymOpen) {
    if (gymPick) { if (back) uiTileGo(TILE_PET); return; }
    if (back) { gymPick = true; rpickPage = 0; sfxPlay(SFX_TAP); return; }
    gymRegion = (uint8_t)((gymRegion + 1) % GYM_REGIONS);
    gymPage = 0;
    sfxPlay(SFX_TAP);
    return;
  }
  if (galleryOpen) {
    if (galleryDetail) {
      if (back) { galleryDetail = 0; galleryPmd.unload(); galleryDirty = true; }
      return;
    }
    if (galleryPick) { if (back) uiTileGo(TILE_PET); return; }
    if (back) {
      galleryPick = true; rpickPage = 0;
      galleryPmd.unload();
      galleryDirty = true;
      sfxPlay(SFX_TAP);
      return;
    }
    galleryRegion = (uint8_t)((galleryRegion + 1) % GAL_REGIONS);
    galleryPage = 0;
    galleryClampPage();
    galleryDirty = true;
    sfxPlay(SFX_TAP);
    return;
  }
  if (playerOpen) { if (back) uiTileGo(TILE_PET); return; }
  if (medalsOpen) { if (back) uiTileGo(TILE_PET); return; }
  if (partyOpen) {
    if (partyDetail) { if (back) partyDetail = 0; return; }
    if (back) {
      if (partyPick) {
        if (!clearHandover()) { sfxPlay(SFX_DENY); return; }
        partyPick = false;
      }
      uiTileGo(TILE_PET);
    }
    return;
  }
  if (cardOpen) { if (back) cardOpen = false; return; }

  // The pet tile itself. UP is its detail sheet; DOWN is already home.
  if (!back && !pet.isEgg() && !confirmUntil && !feedMenuUntil) {
    cardOpen = true;
    cardPage = 0;
  }
}

// party screen: pick a slot (when a newcomer is waiting) or just leave
// A banked creature's sheet: its moves above all, since typing alone does not
// tell you whether that Lapras still has ICE BEAM -- and in hard mode that is
// what decides the fight.
// The detail sheet, shared by the party and the box so the two cannot drift.
// `fromBox` picks which action the LEFT button offers; the right one is always
// RELEASE, which is irreversible and therefore always asks first.
// THE CREATURE SHEET, both shapes. On the board it is the PDET_* buttons and
// the rows at y 78..; on a rectangle the name and typing sit under the cutout,
// the creature's thumbnail as large as the space allows, its stats, the four
// moves as full-height rows, and the two actions above the BACK hint, nearest
// the thumb. The primary still owns the centre line, as PDET_* requires.
// Draw, both tap handlers and the tests all read this.
// Defined beside drawThumb(), ~6700 lines below (arduino-cli, see above).
void drawThumbCentred(const uint8_t *b, int cx, int cy, int s);
void drawForkVisitor();   // ANDROID FORK: fork.h section 13, beside forkDrawWeather()
void drawForkThumbFacing(const uint8_t *b, int cx, int cy, int s, bool flip);
// ANDROID FORK: smooth icons, beside drawForkThumbFacing(). False = no HD art
// (always, on the board), and the caller draws its own way.
bool drawThumbHd(const uint8_t *lo, int dx, int dy, int dw, int dh, bool flip, int32_t sil);
bool drawThumbHdAt(const uint8_t *b, int ox, int oy, int s, bool flip, int32_t sil);
int forkThumbFeet(const uint8_t *b);

// ANDROID FORK, step 12f: the ONE answer to "which thumbnail for this
// creature". A kept fusion (forkDrawnForm()) draws as itself; everything else,
// and everything on the board, is thumbs.get(dex) exactly as before. Every
// screen drawing the live pet or a party/box creature asks this, never
// thumbs.get() for them (CLAUDE.md trap 1). `key` is forkKeyOf()'s bits.
SdThumbs formThumbs;   // formthumbs.bin from the forms pack, indexed by form id
const uint8_t *creatureThumb(int16_t dex, uint32_t key) {
  const uint8_t f = forkDrawnForm(key, dex);
  if (f) {
    // Loaded the first time a kept fusion is drawn, so the board (where
    // forkDrawnForm() is always 0) never even looks for the file.
    static bool tried = false;
    if (!formThumbs.loaded && !tried) { tried = true; formThumbs.load("formthumbs.bin"); }
    const uint8_t *t = formThumbs.get(f);
    if (t && t[0] && t[1]) return t;   // an empty blob is a form with no art
  }
  return thumbs.get(dex);
}
uint32_t monKey(const PartyMon &m) {
  return m.empty() ? 0 : forkKeyOf(m.ivAtk, m.ivDef, m.ivSpe, m.ivHp, m.shiny);
}
const uint8_t *monThumb(const PartyMon &m) { return creatureThumb(m.dex, monKey(m)); }
const uint8_t *petThumb() {
  return pet.isEgg() ? nullptr : creatureThumb(pet.speciesId, forkCreatureKey(pet));
}

struct MonSheetLayout {
  bool tall;
  int headY, headSize, typeY, typeSize;
  int thumbCy, thumbScale;                  // 0: no thumbnail (the board)
  int statY, statSize;
  int rowX, rowW, rowH, pitch, row0;
  int btnY, btnH, lX, lW, rX, rW;
  int whyY, whySize, backY, backSize;
};
static MonSheetLayout monSheetLayout() {
  MonSheetLayout L;
  L.tall = uiTallFor(boxOpen ? SCR_BOX : SCR_PARTY);
  if (!L.tall) {
    L.headY = 40; L.headSize = 2; L.typeY = 64; L.typeSize = 1;
    L.thumbCy = 0; L.thumbScale = 0;
    L.statY = 300; L.statSize = 1;
    L.rowX = 70; L.rowW = 326; L.rowH = 50; L.pitch = 52; L.row0 = 78;
    L.btnY = PDET_BTN_Y; L.btnH = PDET_BTN_H;
    L.lX = PDET_L_X; L.lW = PDET_L_W; L.rX = PDET_R_X; L.rW = PDET_R_W;
    L.whyY = PDET_BTN_Y - 14; L.whySize = 1;
    L.backY = 404; L.backSize = 2;
    return L;
  }
  L.headSize = 3; L.typeSize = 2; L.statSize = 2; L.whySize = 2; L.backSize = 2;
  L.headY = gInsetTop + 22;
  L.typeY = L.headY + 8 * L.headSize + 12;
  L.backY = gPanelH - gInsetBot - 40;
  L.btnH = 100;
  L.btnY = L.backY - 24 - L.btnH;
  // the primary is wide and spans the centre line; the other sits right,
  // narrower, past a real gap -- the board's proportions at full width
  L.lX = 20; L.lW = 260; L.rX = L.lX + L.lW + 18; L.rW = 466 - 20 - L.rX;
  L.whyY = L.btnY - 28;
  L.rowX = 20; L.rowW = 466 - 40; L.rowH = 96; L.pitch = L.rowH + 10;
  L.row0 = L.whyY - 20 - (MOVE_SLOTS * L.pitch - 10);
  L.statY = L.row0 - 16 - 8 * L.statSize;
  // whatever is left between the typing and the stats holds the creature, at
  // the largest whole scale of its 40 px thumbnail that fits (at most 4x)
  const int top = L.typeY + 8 * L.typeSize + 10, bot = L.statY - 10;
  L.thumbScale = (bot - top) / 40;
  if (L.thumbScale > 4) L.thumbScale = 4;
  L.thumbCy = (top + bot) / 2;
  return L;
}
void uiSheetMoveRect(int i, int *x, int *y, int *w, int *h) {
  const MonSheetLayout L = monSheetLayout();
  if (x) *x = L.rowX;
  if (y) *y = L.row0 + i * L.pitch;
  if (w) *w = L.rowW;
  if (h) *h = L.rowH;
}
void uiSheetBtnRect(bool left, int *x, int *y, int *w, int *h) {
  const MonSheetLayout L = monSheetLayout();
  *x = left ? L.lX : L.rX; *w = left ? L.lW : L.rW;
  *y = L.btnY; *h = L.btnH;
}

void renderMonSheet(const PartyMon &m, bool fromBox) {
  const MonSheetLayout L = monSheetLayout();
  const DexEntry &d = DEX_TBL[m.dex];
  uiPanelBg();
  char head[36];
  snprintf(head, sizeof(head), "%s%s Lv.%u", m.shiny ? "*" : "",
           m.nick[0] ? m.nick : d.name, (unsigned)m.level);
  gfx->setTextColor(d.accent);
  int hs = L.headSize;
  while (hs > 2 && (int)strlen(head) * 6 * hs > 466 - 40) hs--;
  gfx->setTextSize(hs);
  gfx->setCursor(CX - (int)strlen(head) * 3 * hs, L.headY);
  gfx->print(head);
  // ANDROID FORK (12f): what it FIGHTS as -- a kept fusion's typing and stats,
  // through the same forkSquadForm() buildSquad() asks. Plain on the board.
  Combatant fv;
  combatantFromParty(fv, m);
  forkSquadForm(fv, monKey(m));
  const uint8_t ty1 = fv.typed ? fv.type1 : d.type1, ty2 = fv.typed ? fv.type2 : d.type2;
  char ty[24];
  if (ty2 == T_NONE) snprintf(ty, sizeof(ty), "%s", typeName(ty1));
  else snprintf(ty, sizeof(ty), "%s/%s", typeName(ty1), typeName(ty2));
  // ANDROID FORK: the banked creature's nature (fork.h) after its typing. It is
  // derived from what the record already holds, so a boxed one has it too.
  char tyNat[48];
  const char *tyLine = ty;
  if (forkFeatures() && monNature(m) != NATURE_NONE) {
    snprintf(tyNat, sizeof(tyNat), "%s  %s", ty, natureName(monNature(m)));
    tyLine = tyNat;
  }
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(L.typeSize);
  gfx->setCursor(CX - (int)strlen(tyLine) * 3 * L.typeSize, L.typeY);
  gfx->print(tyLine);

  if (L.thumbScale > 0) {
    const uint8_t *th = monThumb(m);
    if (th) drawThumbCentred(th, CX, L.thumbCy, L.thumbScale);
  }

  for (int i = 0; i < MOVE_SLOTS; i++)
    drawMoveRowAt(L.rowX, L.row0 + i * L.pitch, L.rowW, L.rowH, m.moves[i], false, m.dex, L.tall);

  char st[40];
  snprintf(st, sizeof(st), "ATK %u  DEF %u  SPD %u  HP %u",
           fv.base[SI_ATK], fv.base[SI_DEF], fv.base[SI_SPE], fv.maxHp);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(L.statSize);
  gfx->setCursor(CX - (int)strlen(st) * 3 * L.statSize, L.statY);
  gfx->print(st);

  // Which creature you are RAISING is now a choice you can make at any time.
  // It is a true exchange -- the one on the main screen takes the slot this one
  // vacates -- so unlike the old frozen BRING BACK it needs no free slot and no
  // "only while an egg waits" rule. Both keep their full care state, so nothing
  // is reset by swapping and swapping back.
  //
  // A box creature still goes to the party first: one rule per screen, and the
  // swap is then offered from the party sheet like any other member.
  bool leftOk = fromBox || (pet.ceremony == CER_NONE && !pet.awaitingStarter());
  const char *leftLbl = fromBox ? T(S_BOX_TAKE) : T(S_FOCUS);
  const char *rightLbl = fromBox ? T(S_RELEASE_BTN) : T(S_BOX_PUT);
  // a label too wide for its button drops a size: 2 or 1 on the board, from 3
  // at full height
  const int maxSize = L.tall ? 3 : 2;
  uiBoxDraw(L.lX, L.btnY, L.lW, L.btnH, 10, leftOk ? UI_BAR_OK : UI_TRACK);
  gfx->setTextColor(leftOk ? UI_BG_DAY : 0x8410);
  int leftSize = maxSize;
  while (leftSize > 1 && (int)strlen(leftLbl) * 6 * leftSize > L.lW - 8) leftSize--;
  gfx->setTextSize(leftSize);
  gfx->setCursor(L.lX + L.lW / 2 - (int)strlen(leftLbl) * 3 * leftSize,
                 L.btnY + L.btnH / 2 - 4 * leftSize);
  gfx->print(leftLbl);

  uiBoxDrawL(L.rX, L.btnY, L.rW, L.btnH, 10, UI_TRACK, fromBox ? UI_BAR_BAD : UI_INK);
  gfx->setTextColor(UI_INK);
  int rightSize = maxSize;
  while (rightSize > 1 && (int)strlen(rightLbl) * 6 * rightSize > L.rW - 8) rightSize--;
  gfx->setTextSize(rightSize);
  gfx->setCursor(L.rX + L.rW / 2 - (int)strlen(rightLbl) * 3 * rightSize,
                 L.btnY + L.btnH / 2 - 4 * rightSize);
  gfx->print(rightLbl);

  if (!leftOk) {
    const char *why = fromBox ? T(S_PARTY_FULL) : T(S_FOCUS_NOW);
    int ws = L.whySize;
    while (ws > 1 && (int)strlen(why) * 6 * ws > 466 - 40) ws--;
    gfx->setTextColor(UI_BAR_WARN);
    gfx->setTextSize(ws);
    gfx->setCursor(CX - (int)strlen(why) * 3 * ws, L.whyY);
    gfx->print(why);
  }
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(L.backSize);
  gfx->setCursor(CX - (int)strlen(T(S_BACK)) * 3 * L.backSize, L.backY);
  if (gPanelRound) gfx->print(T(S_BACK));   // the phone has its back arrow

  // Asked before it happens, because nothing gets this creature back: it is not
  // a farewell, it does not join anything, and there is no undo.
  // At full height it sits in the middle, as the board's square would, and
  // monSheetConfirmTap() moves taps into that square.
  if (releaseConfirm) {
    char q[40];
    snprintf(q, sizeof(q), T(S_RELEASE_FMT), m.nick[0] ? m.nick : d.name);
    if (L.tall) {
      drawSheetReleaseTall(m);
    } else {
      drawConfirmPanel(q, T(S_RELEASE_GONE), nullptr, UI_BAR_BAD,
                       T(S_RELEASE_BTN), UI_BAR_BAD, UI_WHITE,
                       T(S_NO), UI_TRACK, UI_INK);
    }
  }
  gfx->flush();
}

void renderPartyDetail() {
  // An empty slot means the creature was just let go. Fall through to the grid
  // rather than returning: a bare return draws nothing AND never flushes, which
  // leaves the previous frame frozen on the panel -- the exact failure
  // flush_test exists to catch, and invisible to any screenshot.
  if (party.slots[partyDetail - 1].empty()) {
    partyDetail = 0;
    releaseConfirm = false;
    renderParty();
    return;
  }
  renderMonSheet(party.slots[partyDetail - 1], false);
}

void renderBoxDetail() {
  if (!party.box.data() || boxDetail > BOX_SLOTS || party.box[boxDetail - 1].empty()) {
    boxDetail = 0;
    releaseConfirm = false;
    renderBox();
    return;
  }
  renderMonSheet(party.box[boxDetail - 1], true);
}

// The two buttons' hit areas, so a test can prove they do not overlap without
// copying the geometry -- a test that restates the numbers drifts from them.
// Every primary button's height, so a test can hold them all to UI_TAP_MIN
// instead of waiting for somebody to report the next one by hand.
void uiButtonHeights(int *out, int max, int *n) {
  // What a control is worth is what you can HIT, not what it draws: the home
  // icons are a 72 px graphic inside a 94 px disc.
  const int h[] = { PSLOT_HUB_R * 2, PSLOT_R * 2, PARTYCLOSE_H, LANBTN_H,
                    BTL_CELL_H + BTL_HIT_PAD * 2,
                    EXPLORE_BTN_H + EXPLORE_BTN_PAD * 2, BTN_HIT * 2 };
  int c = (int)(sizeof(h) / sizeof(h[0]));
  if (c > max) c = max;
  for (int i = 0; i < c; i++) out[i] = h[i];
  if (n) *n = c;
}

// FULL-WIDTH LIST ROWS, which are a different class from the discs and pills
// above and have to be judged differently.
//
// A row spans the whole panel, so at 44 px tall it is still a ~276 x 44 target --
// far easier to hit than a 44 px button, and nothing about it is ambiguous
// because there is nothing beside it to hit instead. They also CANNOT reach
// UI_TAP_FINGER where they live: five settings rows at 94 px would need 520 px on
// a 466 px panel, and four training rows would need 416 before the header. So
// they are held to the hard 44 px floor and not to the finger floor.
//
// Published so that floor is enforced rather than assumed -- the training menu's
// pitch was just retuned to fit a fourth row, which is exactly the change that
// could have quietly dropped it under.
void uiRowHeights(int *out, int max, int *n) {
  // The type quiz's three answers are rows too: 240 px wide, stacked, nothing
  // beside them to hit instead.
  const int h[] = { MENU_ROW_H, TRAIN_ROW_H, SET_ROW_H, GOAL_ROW_H, GYM_ROW_H, QUIZ_OPT_H, JUKE_ROW_H };
  int c = (int)(sizeof(h) / sizeof(h[0]));
  if (c > max) c = max;
  for (int i = 0; i < c; i++) out[i] = h[i];
  if (n) *n = c;
}

// The gym list's difficulty pill against its first leader row. Enlarging the
// pill to a real tap target once pushed it straight over that row -- the third
// overlap of this kind, after BOX/CLOSE and the battle grid against BACK.
// Which home icon is the only one live while the pet sleeps, and where it is.
// Exposed so a test can prove it is the LIGHT: removing an icon once shifted
// every index and quietly made the BATH button the wake-up button.
// Asleep, the LIGHT is the only live icon -- it is what wakes the pet. Both the
// draw path and the tap path ask THIS, so a greyed button can never still be
// tappable and the greying can never point at the wrong icon.
// ANDROID FORK: every one, while it is out on an expedition (fork.h section 8).
bool uiButtonDisabled(int i) { return (pet.sleeping && i != BTN_LIGHT) || forkAway(pet); }

// Where home icon i is. The ONE answer: drawButtons(), the tap handler and
// hit_test all ask it, on the board's arc and on a phone's straight row alike.
void uiButtonAt(int i, int *cx, int *cy, int *half) {
  if (i < 0 || i >= BTN_COUNT) return;
  if (uiPetTall()) {
    if (cx) *cx = CX + (2 * i - (BTN_COUNT - 1)) * PT_BTN_PITCH / 2;
    if (cy) *cy = petTall().btnCy;
    if (half) *half = PT_BTN_HALF;
    return;
  }
  if (cx) *cx = buttons[i].cx;
  if (cy) *cy = buttons[i].cy;
  if (half) *half = BTN_HALF;
}

int uiSleepButton(int *cx, int *cy) {
  uiButtonAt(BTN_LIGHT, cx, cy, nullptr);
  return BTN_LIGHT;
}

void gymHeaderRects(int *pillTop, int *pillBot, int *rowTop) {
  if (pillTop) *pillTop = GYMDIF_Y;
  if (pillBot) *pillBot = GYMDIF_Y + GYMDIF_H;
  if (rowTop) *rowTop = GYM_ROW_Y(0);
}

void partyButtonRects(int *boxTop, int *boxBot, int *closeTop, int *closeBot) {
  bool box;
  if (partyTallNow(&box) && !box) {
    const PartyTallLayout L = partyTall(false);
    if (boxTop) *boxTop = L.hubY;
    if (boxBot) *boxBot = L.hubY + L.hubH;
    if (closeTop) *closeTop = L.closeY;
    if (closeBot) *closeBot = L.closeY + L.closeH;
    return;
  }
  if (boxTop) *boxTop = PSLOT_CY - PSLOT_HUB_R;
  if (boxBot) *boxBot = PSLOT_CY + PSLOT_HUB_R;
  if (closeTop) *closeTop = PARTYCLOSE_Y;
  if (closeBot) *closeBot = PARTYCLOSE_Y + PARTYCLOSE_H;
}

// Which of the detail sheet's two buttons a tap landed on. One answer for the
// party and the box, off the same PDET_* constants the sheet is DRAWN with, so
// the graphic and the hit area cannot drift apart.
bool monSheetBtn(int16_t x, int16_t y, bool left) {
  int x0, y0, w, h;
  uiSheetBtnRect(left, &x0, &y0, &w, &h);
  if (y < y0 || y > y0 + h) return false;
  return x >= x0 && x <= x0 + w;
}

// YES / NO on the release confirm. Returns true when the tap was consumed. The
// caller swallows everything else while it is up: a modal that leaks a miss
// through to what is drawn underneath is precisely how an irreversible action
// gets triggered by a fumbled tap, which is the shape CLAUDE.md section 4 keeps
// warning about.
bool monSheetConfirmTap(int16_t x, int16_t y, bool fromBox) {
  int c1t, c1b, c2t, c2b;
  bool yesHit, noHit;
  if (monSheetLayout().tall) {   // the phone's dialog (drawPhoneDlg()), canvas coordinates
    int bx, by, bw, bh;
    uiSheetReleaseRect(fromBox, 0, &bx, &by, &bw, &bh);
    yesHit = x >= bx && x <= bx + bw && y >= by && y <= by + bh;
    uiSheetReleaseRect(fromBox, 1, &bx, &by, &bw, &bh);
    noHit = x >= bx && x <= bx + bw && y >= by && y <= by + bh;
  } else {
    uiConfirmRects(&c1t, &c1b, &c2t, &c2b);
    if (x < CONFIRM_BTN_X || x > CONFIRM_BTN_X + CONFIRM_BTN_W) return false;
    yesHit = y >= c1t && y <= c1b;
    noHit = y >= c2t && y <= c2b;
  }
  if (yesHit) {            // YES -- and it does not come back
    if (!(fromBox ? party.boxReleaseAt(boxDetail - 1) :
                   party.releaseAt(partyDetail - 1))) { sfxPlay(SFX_DENY); return true; }
    if (fromBox) boxDetail = 0;
    else partyDetail = 0;
    // A half-finished swap named a slot that may now be empty, so disarm both
    // sides rather than leaving one pointing at a creature that is gone.
    boxSwapFrom = 0;
    boxSel = 0;
    releaseConfirm = false;
    sfxPlay(SFX_BYE);
    return true;
  }
  if (noHit) {            // NO
    releaseConfirm = false;
    sfxPlay(SFX_TAP);
    return true;
  }
  return false;
}

// The six party/box slots on a RING rather than a 2x3 grid; the geometry is
// declared with the other party layout constants above.
void partySlotPos(int i, int *cx, int *cy) {
  int rx, ry, rw, rh;
  if (partyCellRect(i, &rx, &ry, &rw, &rh)) {   // the phone's grid
    if (cx) *cx = rx + rw / 2;
    if (cy) *cy = ry + rh / 2;
    return;
  }
  float a = (-120.0f + 60.0f * (float)i) * 0.01745329f;   // clockwise from top-left
  if (cx) *cx = CX + (int)(cosf(a) * PSLOT_RING);
  if (cy) *cy = PSLOT_CY + (int)(sinf(a) * PSLOT_RING);
}

// Which slot a tap landed in, or -1. The draw path and both tap paths ask this
// one function; the grid they replace had its rectangle written out in three
// places, which is how the party screen's controls drifted apart before.
int partySlotAt(int16_t x, int16_t y) {
  int rx, ry, rw, rh;
  if (partyCellRect(0, &rx, &ry, &rw, &rh)) {   // the phone's grid
    for (int i = 0; partyCellRect(i, &rx, &ry, &rw, &rh); i++)
      if (x >= rx && x < rx + rw && y >= ry && y < ry + rh) return i;
    return -1;
  }
  for (int i = 0; i < PARTY_SLOTS; i++) {
    int sx, sy;
    partySlotPos(i, &sx, &sy);
    int dx = x - sx, dy = y - sy;
    if (dx * dx + dy * dy <= PSLOT_R * PSLOT_R) return i;
  }
  return -1;
}

// CLOSE (or LET GO) on the party grid, wherever this shape draws it.
bool partyCloseAt(int16_t x, int16_t y) {
  bool box;
  if (partyTallNow(&box) && !box) {
    const PartyTallLayout L = partyTall(false);
    return x >= L.closeX && x <= L.closeX + L.closeW && y >= L.closeY && y <= L.closeY + L.closeH;
  }
  return y >= PARTYCLOSE_Y && y <= PARTYCLOSE_Y + PARTYCLOSE_H &&
         x >= PARTYCLOSE_X && x <= PARTYCLOSE_X + PARTYCLOSE_W;
}

bool partyHubAt(int16_t x, int16_t y) {
  bool box;
  if (partyTallNow(&box)) {
    const PartyTallLayout L = partyTall(box);
    return x >= L.hubX && x < L.hubX + L.hubW && y >= L.hubY && y < L.hubY + L.hubH;
  }
  int dx = x - CX, dy = y - PSLOT_CY;
  return dx * dx + dy * dy <= PSLOT_HUB_R * PSLOT_HUB_R;
}

// Exposed so hit_test can hold every control to the finger floor without
// keeping its own copy of the number it is enforcing.
int uiTapFinger() { return UI_TAP_FINGER; }

// The home icons' TAP radius, which is larger than the graphic they draw.
int uiButtonHitR() { return uiPetTall() ? PT_BTN_PITCH / 2 : BTN_HIT; }

bool clearHandover() {
  const PartyMon ended = pet.endedMon;
  const uint8_t kind = pet.endedKind;
  const uint32_t gen = pet.petGeneration();
  pet.clearEnded();
  if (kind != CER_NONE && pet.petGeneration() == gen) {
    pet.endedMon = ended;
    pet.endedKind = kind;
    return false;
  }
  handoverStored = false;
  return true;
}

void partyTap(int16_t x, int16_t y) {
  if (boxOpen) { boxTap(x, y); return; }
  if (forkPartyTap(x, y)) return;   // ANDROID FORK: the PARTY | FARM tabs, and the farm
  // The SHEET IS CHECKED FIRST, and that is not cosmetic ordering. It covers the
  // whole screen, and its action row overlaps the BOX button's hit area below.
  // BOX button's hit area (x138..328, y312..372) below -- so with BOX tested
  // first, tapping RELEASE opened the box instead. Nothing behind a full-screen
  // sheet may answer a tap.
  if (partyDetail) {
    // The confirm is modal: while it is up nothing else on the sheet responds,
    // or a miss on YES would fall through to the move rows underneath it.
    if (releaseConfirm) { monSheetConfirmTap(x, y, false); return; }
    if (monSheetBtn(x, y, true)) {           // MAKE ACTIVE
      if (pet.ceremony != CER_NONE || pet.awaitingStarter()) { sfxPlay(SFX_DENY); return; }
      if (!focusSwap((uint8_t)(partyDetail - 1))) { sfxPlay(SFX_DENY); return; }
      partyDetail = 0;
      boxSwapFrom = 0;
      partyOpen = false;
      sfxPlay(SFX_HATCH);
      return;
    }
    if (monSheetBtn(x, y, false)) {          // TO BOX
      partyDetail = 0;
      boxOpen = true;
      boxPage = 0;
      sfxPlay(SFX_TAP);
      return;
    }
    for (int i = 0; i < MOVE_SLOTS; i++) {   // tap a move to change it
      int rx, ry, rw, rh;
      uiSheetMoveRect(i, &rx, &ry, &rw, &rh);
      if (x < rx || x > rx + rw || y < ry || y > ry + rh) continue;
      movePickParty = partyDetail;
      movePickSlot = i;
      movePickPage = 0;
      movePickOpen = true;
      sfxPlay(SFX_TAP);
      return;
    }
    if (y > 380) {                           // only the BACK band at the bottom
      partyDetail = 0;
      releaseConfirm = false;
      sfxPlay(SFX_TAP);
    }
    return;
  }
  if (!partyPick && partyHubAt(x, y)) {
    boxOpen = true;                  // open the box, nothing picked yet
    boxPage = 0;
    boxSwapFrom = 0;
    sfxPlay(SFX_TAP);
    return;
  }
  // exit button only (no unmarked top-edge exit trap: issue #24)
  if (partyCloseAt(x, y)) {
    if (partyPick) {                 // declined the swap: the pet is let go
      if (!clearHandover()) { sfxPlay(SFX_DENY); return; }
      partyPick = false;
    }
    partyOpen = false;
    sfxPlay(SFX_TAP);
    return;
  }
  for (int i = 0; i < PARTY_SLOTS; i++) {
    if (partySlotAt(x, y) != i) continue;
    if (boxSel) {                    // a box creature is waiting for a slot
      if (!party.swapPartyBox(i, boxSel - 1)) { sfxPlay(SFX_DENY); return; }
      boxSel = 0;
      sfxPlay(SFX_MEDAL);
      return;
    }
    if (!partyPick) {
      if (boxSwapFrom == i + 1) {    // tapped again: take it to the box
        boxOpen = true;
        boxPage = 0;
        sfxPlay(SFX_TAP);
        return;
      }
      if (party.slots[i].empty()) { boxSwapFrom = i + 1; sfxPlay(SFX_TAP); return; }
      partyDetail = i + 1;
      boxSwapFrom = i + 1;           // armed, in case the box is opened next
      sfxPlay(SFX_TAP);
      return;
    }
    if (!handoverStored) {
      if (!party.replaceAt(i, pet.endedMon)) { sfxPlay(SFX_DENY); return; }
      handoverStored = true;
    }
    const PartyMon ended = pet.endedMon;
    if (!clearHandover()) { sfxPlay(SFX_DENY); return; }
    snprintf(partyBannerName, sizeof(partyBannerName), "%s",
             ended.nick[0] ? ended.nick : DEX_TBL[ended.dex].name);
    partyBannerUntil = deadlineIn(3500);
    partyPick = false;
    partyOpen = false;
    sfxPlay(SFX_MEDAL);
    return;
  }
}

// deslizar: dir +1 = hacia la derecha
//
// HORIZONTAL IS THE TILE AXIS, and nothing else. Every screen used to keep its
// own opinion in here -- some paged, some closed, and several paged and THEN
// closed off the end, which is one gesture meaning two things and is exactly
// how the same paging bug shipped four times. Paging moved to the rim
// (onRim), which is what frees this axis to mean one thing.
void onSwipe(int dir) {
  // First boot has no axis yet -- nothing but the region chooser exists -- so
  // horizontal still pages it there. The rim is not a gesture anyone has been
  // taught on the first screen they ever see.
  if (pet.awaitingStarter()) { rpickSwipe(dir); return; }
  if (menuOpen) { menuOpen = false; return; }   // any swipe closes the menu
  if (battleOpen) return;   // no swiping out of a fight
  if (helpOpen) { closeForkHelp(); return; }   // ANDROID FORK: off the axis, so it backs out

  int t = uiTileIndex();
  if (t >= 0) {
    // A sheet drawn on top of a tile closes first; the axis is underneath it.
    if (galleryDetail) { galleryDetail = 0; galleryPmd.unload(); galleryDirty = true; return; }
    if (partyDetail) { partyDetail = 0; return; }
    if (partyPick) {
      if (!clearHandover()) { sfxPlay(SFX_DENY); return; }
      partyPick = false;
    }
    if (pet.ceremony || confirmUntil) return;
    int n = t - dir;   // the content follows the finger
    // IT BUMPS. This is the whole point of the axis: a horizontal swipe can no
    // longer close anything, so it cannot be confused with paging.
    if (n < 0 || n >= TILE_COUNT) { sfxPlay(SFX_DENY); uiHaptic(HAPTIC_DENY); return; }
    uiTileGo(n);
    uiHaptic(HAPTIC_TICK);
    return;
  }

  // Off the axis are modals -- pickers, sheets, minigames. None of them page
  // any more, so here horizontal simply backs out.
  if (pickOpen) { pickOpen = false; return; }
  if (trainOpen) { trainOpen = false; return; }
  if (bagOpen) { bagOpen = false; return; }
  if (evoPickOpen) return;
  if (movePickOpen) { movePickOpen = false; return; }
  if (boxOpen) {
    if (boxJumpOpen) { boxJumpOpen = false; return; }
    boxOpen = false; boxSel = 0; return;
  }
  if (uiGameSwipeHeld()) return;   // ANDROID FORK: Back only, on a phone
  if (gameOpen) { leaveGame(); return; }   // swipe out, keeping what you earned
  if (spdOpen) { leaveSpeed(); return; }
  if (memoOpen) { leaveMemo(); return; }
  if (jukeOpen) { jukeSwipe(dir); return; }
  if (kbOpen) return;
  if (clockOpen) {
    if (resetConfirm) return;
    if (dir < 0 && clockPage + 1 < CLOCK_PAGES) { clockPage++; sfxPlay(SFX_TAP); }
    else if (dir > 0 && clockPage > 0) { clockPage--; sfxPlay(SFX_TAP); }
    else sfxPlay(SFX_DENY);
    return;
  }
  if (cardOpen) { cardOpen = false; return; }
}

void onTap(int16_t x, int16_t y) {
  if (pet.awaitingStarter()) {  // primera partida: region y luego inicial
    if (!starterRegionDone) {
      if (x >= LANBTN_X && x <= LANBTN_X + LANBTN_W &&
          y >= LANBTN_Y && y <= LANBTN_Y + LANBTN_H) {      // random, any region
        pet.setRegion(REGION_ALL);   // first: setRegion re-rolls a waiting egg
        pet.chooseStarter(randomStarter());
        starterRegionDone = true;
        sfxPlay(SFX_TAP);
        return;
      }
      int r = regionPickTap(x, y, RPICK_FOR_START);
      if (r >= 0) {
        pet.setRegion((uint8_t)r);   // the region picked here is where eggs come from too
        starterRegionDone = true;
        sfxPlay(SFX_TAP);
      }
      return;
    }
    if (x >= STARTER_RAND_X && x <= STARTER_RAND_X + STARTER_RAND_W &&
        y >= STARTER_RAND_Y && y <= STARTER_RAND_Y + STARTER_RAND_H) {
      pet.chooseStarter(randomStarterIn(pet.region));
      sfxPlay(SFX_TAP);
      return;
    }
    for (int i = 0; i < starterCountShown(pet.region); i++) {
      int rx, ry, rw, rh;
      uiStarterRowRect(i, &rx, &ry, &rw, &rh);
      if (x >= rx && x <= rx + rw && y >= ry && y <= ry + rh) {
        pet.chooseStarter(starterOf(pet.region, (uint8_t)i));
        sfxPlay(SFX_TAP);
        // ANDROID FORK: a new save sees the help once (fork.h section 18)
        if (uiTallFor(SCR_HELP) && forkHelpFirstRun()) openForkHelp();
        break;
      }
    }
    return;
  }
  if (helpOpen) {   // ANDROID FORK: a tap turns the page; the last one closes
    sfxPlay(SFX_TAP);
    if (helpPage + 1 < FORK_HELP_PAGES) helpPage++;
    else closeForkHelp();
    return;
  }
  if (evoPickOpen) {
    evoPickTap(x, y);
    return;
  }
  if (battleOpen) {
    battleTap(x, y);
    return;
  }
  if (exploreOpen) {
    if (forkExploreTap(x, y)) return;   // ANDROID FORK: its EXPEDITION tab; false on the board
    int8_t regionStep = exploreRegionHit(x, y);
    if (regionStep) {
      exploreStepRegion(regionStep);
      sfxPlay(SFX_TAP);
      return;
    }
    const ExploreLayout EL = exploreLayout();
    if (y >= EL.difY && y <= EL.difY + EL.difH) {
      exploreHard = !exploreHard;
      sfxPlay(SFX_TAP);
      return;
    }
    if (x >= EL.btnX - EXPLORE_BTN_PAD &&
      x <= EL.btnX + EL.btnW + EXPLORE_BTN_PAD &&
      y >= EL.btnY - EXPLORE_BTN_PAD &&
      y <= EL.btnY + EL.btnH + EXPLORE_BTN_PAD) {
      if (!startWildBattle(currentExploreRegion(), exploreHard)) { sfxPlay(SFX_DENY); return; }
      exploreOpen = false;
      sfxPlay(SFX_TAP);
    }
    return;
  }
  if (bagOpen) {
    bagTap(x, y);
    return;
  }
  if (playerOpen) {
    if (uiTall()) {   // the overview's name and avatar; elsewhere backs out
      // The overview scrolls with the medals under it: its targets answer in
      // its own coordinates, wherever the column has put it.
      int ly = y;
      const int hit = uiStackColumn() ? uiStackLocate(y, &ly) : 0;
      if (hit < 0 || hit >= GYM_REGIONS) { playerOpen = false; return; }
      y = (int16_t)ly;
      int bx, by, bw, bh;   // ANDROID FORK: the birthday chip (fork.h section 11)
      int fx, fy, fw, fh;   // ANDROID FORK: the card frame's chip (fork.h section 16)
      if (uiBdayChipRect(&bx, &by, &bw, &bh) && forkCanAskBirthday() &&
          x >= bx && x <= bx + bw && y >= by && y <= by + bh) {
        forkAskBirthday();
        sfxPlay(SFX_TAP);
      } else if (uiFrameChipRect(&fx, &fy, &fw, &fh) &&
                 x >= fx && x <= fx + fw && y >= fy && y <= fy + fh) {
        forkFrameCycle(pet.registeredCount());
        sfxPlay(SFX_TAP);
      } else if (playerTallNameHit(x, y)) {
        openKeyboardFor(KB_TRAINER);
        sfxPlay(SFX_TAP);
      } else if (playerTallAvatarHit(x, y)) {
        pet.avatar = (uint8_t)((pet.avatar + 1) % AVATAR_COUNT);
        pet.saveNow();
        sfxPlay(SFX_TAP);
      } else {
        playerOpen = false;
      }
      return;
    }
    if (playerPage == 0 && y >= 32 && y < 68) {   // the name: rename yourself
      openKeyboardFor(KB_TRAINER);
      sfxPlay(SFX_TAP);
      return;
    }
    // only the bottom BACK band closes; a miss near the avatar/name stays put (#24)
    if (playerPage == 0 && x > CX - 40 && x < CX + 40 && y > 70 && y < 146) {
      pet.avatar = (uint8_t)((pet.avatar + 1) % AVATAR_COUNT);
      pet.saveNow();
      sfxPlay(SFX_TAP);
      return;
    }
    if (y > 380) playerOpen = false;
    return;
  }
  if (medalsOpen) {   // nothing on it is live: a tap backs out, as on the card
    // Full height: which stacked page was hit, in that page's own coordinates
    // (the card's rule, so the one tap rule below serves both shapes).
    uint8_t pg = medalsPage;
    if (uiStackColumn()) {
      int ly;
      const int hit = uiStackLocate(y, &ly);
      if (hit < 0 || hit >= medalsPageCount()) { medalsOpen = false; return; }
      pg = (uint8_t)hit;
      y = (int16_t)ly;
    }
    // ANDROID FORK: except the steps page's permission button.
    if (pg == MEDALS_PAGES && forkStepsAskHit(x, y)) {
      forkAskSteps(false);
      sfxPlay(SFX_TAP);
      return;
    }
    medalsOpen = false;
    return;
  }
  if (pickOpen) {
    pickTap(x, y);
    return;
  }
  if (lanOpen) {
    lanTap(x, y);
    return;
  }
  if (gymOpen && gymPick) {
    int r = regionPickTap(x, y, RPICK_FOR_GYMS);
    if (r >= 0) {
      gymRegion = (uint8_t)r;
      gymPage = 0;
      gymPick = false;
      sfxPlay(SFX_TAP);
      return;
    }
    int lx, ly, lw, lh;
    rpickLanRect(&lx, &ly, &lw, &lh);
    if (y >= ly && y <= ly + lh && x >= lx && x <= lx + lw) {   // LAN battle
      gymOpen = false; gymPick = false;
      lan.state = LINK_OFF;
      lanOpen = true;
      sfxPlay(SFX_TAP);
      return;
    }
    if (y > rpickBackTop(RPICK_FOR_GYMS)) { gymOpen = false; gymPick = false; }
    return;
  }
  if (gymOpen) {
    if (gymDifHit(x, y)) {   // the difficulty pill
      gymHard = !gymHard;
      sfxPlay(SFX_TAP);
      return;
    }
    int lx, ly, lw, lh;
    gymLanRect(&lx, &ly, &lw, &lh);
    if (x >= lx && x <= lx + lw && y >= ly && y <= ly + lh) {
      gymOpen = false;
      lan.state = LINK_OFF;
      lanOpen = true;
      sfxPlay(SFX_TAP);
      return;
    }
    const int perPage = gymRowsPerPage();
    for (int i = 0; i < perPage; i++) {
      uint8_t idx = gymPage * perPage + i;
      if (idx >= TRAINER_COUNT) break;
      int rx, ry, rw, rh;
      gymRowRect(i, &rx, &ry, &rw, &rh);
      if (x < rx || x > rx + rw || y < ry || y > ry + rh) continue;
      if (!gymUnlocked(idx, gymHard)) { sfxPlay(SFX_DENY); return; }
      sfxPlay(SFX_TAP);
      gymOpen = false;
      pickTrainer = idx;
      pickHard = gymHard;
      pickRegion = gymRegion;     // BEFORE squadCap: it reads pickRegion now
      pickPage = 0;
      pickDefault(squadCap(idx, gymHard));
      pickOpen = true;
      return;
    }
    if (y > 380) gymOpen = false;   // only the bottom BACK band, not a missed row (#24)
    return;
  }
  if (pet.hasLearnOffer()) {
    int rx, ry, rw, rh;
    for (int i = 0; i < MOVE_SLOTS; i++) {
      uiLearnRowRect(i, &rx, &ry, &rw, &rh);
      if (x < rx || x > rx + rw || y < ry || y > ry + rh) continue;
      sfxPlay(SFX_TAP);
      pet.acceptLearn(i);
      return;
    }
    uiLearnSkipRect(&rx, &ry, &rw, &rh);
    if (x >= rx && x <= rx + rw && y >= ry && y <= ry + rh) {
      sfxPlay(SFX_TAP);
      pet.declineLearn();
    }
    return;   // modal: nothing else on screen responds until it is answered
  }
  if (trainOpen) {
    const TrainLayout TL = trainLayout();
    bool inPanel = (x >= TL.x && x <= TL.x + TL.w &&
                    y >= TL.y && y <= TL.y + TL.h);
    if (!inPanel) { trainOpen = false; return; }   // tap outside = back to the pet
    for (int i = 0; i < TRAIN_ROWS; i++) {
      int ry = TL.row0 + i * TL.pitch;
      if (x < TL.rowX || x > TL.rowX + TL.rowW) continue;
      if (y < ry || y > ry + TL.rowH) continue;
      sfxPlay(SFX_TAP);
      trainOpen = false;
      if (i == TRAIN_ROW_ATK) startSack();
      else if (i == TRAIN_ROW_SPE) startSpeedGame();
      else if (i == TRAIN_ROW_DEF) startGame();   // the ball game trains DEF
      else startMemoGame();                       // and this one trains neither
      return;
    }
    return;
  }
  // The menu is modal and has three independent ways out: the CLOSE row, a tap
  // anywhere on the dimmed area outside the panel, and any swipe (see onSwipe).
  // Deliberately no timeout: a menu that vanishes while you read it is worse
  // than one that lingers.
  if (jukeOpen) { jukeTap(x, y); return; }
  if (menuOpen) {
    const MenuLayout ML = menuLayout();
    bool inPanel = (x >= ML.x && x <= ML.x + ML.w &&
                    y >= ML.y && y <= ML.y + ML.h);
    if (!inPanel) { menuOpen = false; return; }   // tap outside = back to the pet
    for (int i = 0; i < uiMenuRowCount(); i++) {
      int rx, ry, rw, rh;
      uiMenuRowRect(i, &rx, &ry, &rw, &rh);   // the rows, or the shade's tiles
      if (x < rx || x > rx + rw) continue;
      if (y < ry || y > ry + rh) continue;
      sfxPlay(SFX_TAP);
      menuOpen = false;
      if (i == MENU_STATS) { cardOpen = true; cardPage = 1; }   // straight to the stats page
      else if (i == MENU_BAG) { bagOpen = true; bagPage = 0; }
      else if (i == MENU_DEX) { galleryOpen = true; galleryPick = true; galleryPage = 0; rpickPage = 0; galleryDetail = 0; galleryDirty = true; }
      else if (i == MENU_JUKE) { openJukebox(); }
      else if (i == MENU_SETTINGS) { openClock(); }
      else if (i == MENU_HELP) { openForkHelp(); }   // ANDROID FORK: the shade's HELP tile
      else if (i == MENU_RETIRE) {
        if (!pet.canRetireNow()) { sfxPlay(SFX_DENY); return; }
        choiceKind = 3; choiceUntil = deadlineIn(12000);
      }
      return;                                     // MENU_CLOSE: just shut
    }
    return;
  }
  if (movePickOpen) {
    uint8_t all[MOVE_COUNT];
    uint8_t n = learnableList(all, sizeof(all));
    const uint8_t per = movePickPerPage();
    for (uint8_t i = 0; i < per; i++) {
      uint8_t idx = movePickPage * per + i;
      if (idx >= n) break;
      int rx, ry, rw, rh;
      uiMovePickRowRect(i, &rx, &ry, &rw, &rh);
      if (x < rx || x > rx + rw || y < ry || y > ry + rh) continue;
      sfxPlay(SFX_TAP);
      // Swapping for a move already in another slot would silently duplicate
      // it, so trade the two slots instead of overwriting.
      if (movePickParty && !party.writable()) { sfxPlay(SFX_DENY); return; }
      uint8_t *tgt = pickTargetMoves();
      uint8_t before[MOVE_SLOTS];
      memcpy(before, tgt, sizeof(before));
      for (int s = 0; s < MOVE_SLOTS; s++)
        if (tgt[s] == all[idx] && s != movePickSlot) tgt[s] = tgt[movePickSlot];
      tgt[movePickSlot] = all[idx];
      if (movePickParty) {
        if (!party.save()) {
          memcpy(tgt, before, sizeof(before));
          sfxPlay(SFX_DENY);
          return;
        }
      } else pet.saveNow();
      movePickOpen = false;
      return;
    }
    if (y > 380) movePickOpen = false;   // only the bottom BACK band (#24)
    return;
  }
  if (partyOpen) {
    partyTap(x, y);
    return;
  }
  if (galleryOpen) {
    if (galleryPick) {
      int r = regionPickTap(x, y, RPICK_FOR_DEX);
      if (r >= 0) {
        galleryRegion = (uint8_t)r;
        galleryPage = 0;
        galleryClampPage();
        galleryDetail = 0;
        galleryDirty = true;
        galleryPick = false;
        sfxPlay(SFX_TAP);
      } else if (y > rpickBackTop(RPICK_FOR_DEX)) {
        galleryOpen = false;
      }
      return;
    }
    galleryTap(x, y);
    return;
  }
  if (kbOpen) {
    keyboardTap(x, y);
    return;
  }
  if (clockOpen) {
    clockTap(x, y);
    return;
  }
  if (pet.ceremony) return;  // durante la despedida no hay botones
  if (cardOpen) {
    // Full height: find which stacked page was hit and hand the rest of this
    // the page's own coordinates, so there is one tap rule per page.
    uint8_t pg = cardPage;
    if (uiStackColumn()) {
      int ly;
      const int hit = uiStackLocate(y, &ly);
      if (hit < 0 || hit >= cardPageCount()) { cardOpen = false; return; }
      pg = (uint8_t)hit;
      y = (int16_t)ly;
    }
    if (pg == 0 && y < 84) openKeyboard();  // tocar el nombre = renombrar
    else if (pg == 2) {
      for (int i = 0; i < MOVE_SLOTS; i++) {   // tap a slot to change it
        int ry = MOVE_ROW_Y(i);
        if (x < 70 || x > 396 || y < ry || y > ry + 50) continue;
        sfxPlay(SFX_TAP);
        movePickParty = 0;      // the live pet
        movePickSlot = i;
        movePickPage = 0;
        movePickOpen = true;
        return;
      }
      // Only the bottom BACK band exits (#24). The phone's stacked card has no
      // band -- its way out is the back arrow -- so a stray tap there does nothing.
      if (y > 380 && !uiStackColumn()) cardOpen = false;
    } else if (pg == CARD_PAGES + 1 && forkFeatures()) {
      // ANDROID FORK: the wardrobe (section 14). A tile wears, takes off or
      // explains; a miss does nothing, as on the moves page.
      wardrobeTap(x, y);
    } else if (pg == CARD_PAGES + 2 && forkFeatures()) {
      charmTap(x, y);   // ANDROID FORK: the charms, likewise
    } else if (y > 380 && !uiStackColumn()) {
      cardOpen = false;
    }
    return;
  }
  // On a phone a game's hits were taken at touch-down (handleTouch()), and a tap
  // that reaches here missed. It does nothing: it must not fall through to the
  // pet screen's buttons below, nor quit, as the board's ball game's top did.
  if (uiTallFor(SCR_GAME) && (gameOpen || sackOpen || spdOpen || memoOpen)) return;
  if (spdOpen) {
    spdTap(x, y);
    return;
  }
  if (memoOpen) {
    memoTap(x, y);
    return;
  }
  if (gameOpen) {
    gameTap(x, y);
    return;
  }
  // On a full-height pet screen the scene and its dialogs are the square's,
  // translated down (see petTall()); `sy` is a tap in THEIR coordinates. The
  // header, buttons and food popup are placed for the screen and keep `y`.
  // On the board the two are the same number.
  const int sy = y - uiSceneOy();
  if (choiceKind) {          // dialogo de decision: boton accion (arriba) / mantener (abajo)
    // Asked of uiChoiceRect(), which the drawing reads too: the board's
    // CONFIRM_* buttons, or the phone's own centred dialog.
    int bx, by, bw, bh;
    uiChoiceRect(0, &bx, &by, &bw, &bh);
    bool b1 = x >= bx && x <= bx + bw && y >= by && y <= by + bh;   // accion
    uiChoiceRect(1, &bx, &by, &bw, &bh);
    bool b2 = x >= bx && x <= bx + bw && y >= by && y <= by + bh;   // mantener / quedaros
    if (b1) uiHaptic(HAPTIC_CONFIRM);          // ANDROID FORK: a decision with weight
    if (choiceKind == 1) {                 // evolucion
      if (b1) {
        int16_t options[EVO_BRANCH_MAX];
        // ANDROID FORK: where a rule picks the branch there is nothing to
        // choose (fork.h section 5), so evolve() goes straight to it.
        if (!forkEvoRuled(pet.speciesId) && pet.evoOptions(pet.speciesId, options) > 1) {
          evoPickOpen = true;
          evoPickPage = 0;
        } else {
          int16_t old = pet.speciesId;
          pet.evolve();
          evoPmd.load(old, pet.shiny);
        }
      }
      else if (b2) pet.declineEvolve();
    } else if (choiceKind == 3) {          // retirada a peticion
      if (b1) pet.startRetire();
      // b2 is simply "no": nothing to decline, the row is always there
    } else if (choiceKind == 2) {          // despedida
      if (b1) pet.startFarewell();
      // ANDROID FORK: the farewell is offered ONCE, so anything but GOODBYE
      // declines it -- STAY, or a tap beside both buttons. Only STAY used to,
      // and a dialog closed any other way left the offer to come back.
      else pet.declineFarewell();
    }
    choiceKind = 0;
    return;
  }
  if (confirmUntil) {        // dialogo "soltar?": SI / NO
    int rx, ry, rw, rh;   // the phone's YES, where drawReleasePetTall() put it
    if (uiChoiceTall()) uiReleasePetRect(0, &rx, &ry, &rw, &rh);
    const bool yes = uiChoiceTall() ? (x >= rx && x <= rx + rw && y >= ry && y <= ry + rh)
                                    : (x >= 118 && x <= 218 && sy >= 252 && sy <= 304);
    if (deadlinePending(confirmUntil) && yes) {
      uiHaptic(HAPTIC_CONFIRM);
      pet.release();
    }
    confirmUntil = 0;
    return;
  }
  if (feedMenuUntil) {       // selector de comida
    const int fmY = uiFeedMenuY();
    if (deadlinePending(feedMenuUntil) && y >= fmY && y <= fmY + FEED_MENU_H &&
        x >= FEED_MENU_X && x <= FEED_MENU_X + FEED_MENU_W) {
      int item = (x - FEED_MENU_X) / (FEED_MENU_W / 4);
      if (item > 3) item = 3;
      eatItem = (uint8_t)item;
      if (item == 3) pet.feedCandy();
      else pet.feedBerry(item);
      sfxPlay(SFX_EAT);
    }
    feedMenuUntil = 0;
    return;
  }
  if (pet.isEgg()) {
    // the region pill first, or choosing a region would also crack the egg --
    // and a near miss is swallowed rather than counted, since three taps hatch
    if (eggRegionTap(x, sy)) return;
    pet.eggTap();
    sfxPlay(SFX_TAP);
    return;
  }
  // ANDROID FORK: out on an expedition (fork.h section 8), the creature is not
  // there to touch. Its buttons deny, the header still opens the menu, and the
  // rest of the screen does nothing. Never on the board.
  if (forkAway(pet)) {
    int hbTop, hbBot;
    uiHeaderBand(&hbTop, &hbBot);
    if ((y >= hbTop && y < hbBot) || uiMenuChevronHit(x, y)) { menuOpen = true; sfxPlay(SFX_TAP); return; }
    for (int i = 0; i < BTN_COUNT; i++) {
      int bcx, bcy;
      uiButtonAt(i, &bcx, &bcy, nullptr);
      const int hr = uiButtonHitR(), dx = x - bcx, dy = y - bcy;
      if (dx * dx + dy * dy <= hr * hr) { sfxPlay(SFX_DENY); uiButtonDenied(i); return; }
    }
    return;
  }
  // boton de evolucion: abre el dialogo evolucionar/mantener
  const uint8_t cta = uiCtaAt(x, sy);
  if (cta == UI_CTA_EVOLVE) {
    choiceKind = 1; choiceUntil = deadlineIn(12000);
    return;
  }
  // botones de final (mismo recuadro): escapada directa; despedida abre dialogo.
  //
  // The runaway does NOT ask, deliberately. A pet you have to authorise to
  // leave is not really at stake, and neglect having teeth is the whole premise.
  // What was actually wrong is that a night's sleep could reach this state at
  // all -- fixed where it belongs, in the drain, by having the creature put
  // itself to bed (Pet::tick, autoSleep).
  if (cta == UI_CTA_RUNAWAY) { pet.startRunaway(); return; }
  if (cta == UI_CTA_FAREWELL) { choiceKind = 2; choiceUntil = deadlineIn(12000); return; }
  for (int i = 0; i < BTN_COUNT; i++) {
    int bcx, bcy;
    uiButtonAt(i, &bcx, &bcy, nullptr);
    const int hr = uiButtonHitR();
    int dx = x - bcx, dy = y - bcy;
    if (dx * dx + dy * dy <= hr * hr) {
      if (uiButtonDisabled(i)) { sfxPlay(SFX_DENY); uiButtonDenied(i); return; }
      sfxPlay(SFX_TAP);
      uiHaptic(HAPTIC_TICK);
      if (i == BTN_FOOD) feedMenuUntil = deadlineIn(6000);
      else if (i == BTN_LIGHT) pet.toggleLight();
      else if (i == BTN_BATH) startBath();
      else trainOpen = true;
      return;
    }
  }
  // tapping the name/status band opens the menu. This band was inert before,
  // and it sits clear of inPetZone (which starts at y 95).
  int hbTop, hbBot;
  uiHeaderBand(&hbTop, &hbBot);
  if ((y >= hbTop && y < hbBot) || uiMenuChevronHit(x, y)) {   // or the phone's chevron
    menuOpen = true;
    sfxPlay(SFX_TAP);
    uiHaptic(HAPTIC_TICK);
    return;
  }
  // ANDROID FORK: the type ritual's sparkle (section 19), beside the head
  if (ritSparkTap(x, sy)) return;
  // tocar al bicho = caricia
  if (inPetZone(x, sy)) {
    // ANDROID FORK: a double tap hops, and where a tap lands picks a reaction
    // (fork.h section 9). False on the board, where it is upstream's caress.
    if (forkPetTap(pet, x, sy, sy < uiPetMidY(), millis())) { sfxPlay(SFX_TAP); return; }
    pet.caress();
    if (!pet.sleeping) sfxPlay(SFX_HEART);
  }
}

// ---------- render ----------

bool gNight = false;  // noche real (por hora) o durmiendo: lo fija render()
uint16_t inkColor() { return gNight ? UI_INK_NIGHT : UI_INK; }

// ---------- escena de fondo: bioma del tipo + hora real del RTC ----------

#define C565(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define HORIZON 232  // linea donde el cielo se encuentra con el suelo

uint16_t lerp565(uint16_t a, uint16_t b, int i, int n) {
  if (n <= 0) return a;
  int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31;
  int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  return (uint16_t)((((ar + (br - ar) * i / n) << 11)) |
                    (((ag + (bg - ag) * i / n) << 5)) | (ab + (bb - ab) * i / n));
}

// ANDROID FORK: the phone's "chunky" surfaces (the 2026-12 redesign). A box
// with a dark outline and a solid shadow under it, so a button reads as raised
// without a blur the panel cannot draw. Pressed, it drops onto its shadow.
// Phone layouts only: no board path calls these.
#define UI_CHUNK_SHADOW 5          // how far the shadow sits under the box
#define UI_CHUNK_LINE 3            // the outline's thickness
#define UI_PHONE_RED C565(204, 47, 11)   // the tab bar
#define UI_PHONE_NAVY C565(27, 34, 56)   // its unselected circles
void uiChunkyBox(int x, int y, int w, int h, int r, uint16_t fill, bool pressed) {
  if (pressed) y += UI_CHUNK_SHADOW - 1;
  else gfx->fillRoundRect(x, y + UI_CHUNK_SHADOW, w, h, r, UI_INK);
  gfx->fillRoundRect(x, y, w, h, r, UI_INK);
  gfx->fillRoundRect(x + UI_CHUNK_LINE, y + UI_CHUNK_LINE, w - 2 * UI_CHUNK_LINE,
                     h - 2 * UI_CHUNK_LINE, r > UI_CHUNK_LINE ? r - UI_CHUNK_LINE : 1, fill);
}
// An outlined box: on a phone's full-height screen the chunky one, everywhere
// else (the board, the square screens) exactly the flat fill-and-outline every
// caller drew by hand before. Small boxes -- icons drawn as boxes -- stay flat.
void uiBoxDraw(int x, int y, int w, int h, int r, uint16_t fill) {
  if (forkFeatures() && gPanelH > LCD_HEIGHT && uiTall() && w >= 56 && h >= 34) {
    uiChunkyBox(x, y, w, h, r < 14 ? 14 : r, fill, false);
    return;
  }
  gfx->fillRoundRect(x, y, w, h, r, fill);
  gfx->drawRoundRect(x, y, w, h, r, UI_INK);
}
// A filled pill with no outline of its own (a difficulty, a cost): chunky like
// the buttons round it on a phone's full-height screen, the plain fill elsewhere.
void uiPillDraw(int x, int y, int w, int h, int r, uint16_t fill) {
  if (forkFeatures() && gPanelH > LCD_HEIGHT && uiTall()) { uiChunkyBox(x, y, w, h, r < 14 ? 14 : r, fill, false); return; }
  gfx->fillRoundRect(x, y, w, h, r, fill);
}
// The same with the outline's colour given: chunky only when it is the ink one
// (a softer outline means a control that cannot act, which stays flat).
void uiBoxDrawL(int x, int y, int w, int h, int r, uint16_t fill, uint16_t line) {
  if (line == UI_INK) { uiBoxDraw(x, y, w, h, r, fill); return; }
  gfx->fillRoundRect(x, y, w, h, r, fill);
  gfx->drawRoundRect(x, y, w, h, r, line);
}
// A bar with the same outline: track, fill, and a dark edge where the fill stops.
void uiChunkyBar(int x, int y, int w, int h, float pct, uint16_t fill) {
  const int r = h / 2;
  gfx->fillRoundRect(x, y, w, h, r, UI_INK);
  const int ix = x + 2, iy = y + 2, iw = w - 4, ih = h - 4;
  gfx->fillRoundRect(ix, iy, iw, ih, ih / 2, UI_TRACK);
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  const int fw = (int)(iw * pct / 100.0f + 0.5f);
  if (fw <= 0) return;
  gfx->fillRoundRect(ix, iy, fw < ih ? ih : fw, ih, ih / 2, fill);
  if (fw < iw - 2) gfx->fillRect(ix + (fw < ih ? ih : fw) - 1, iy, 2, ih, UI_INK);
}

void drawPmdActZ(PmdMon &m, uint8_t actId, int cx, int groundY, uint32_t t, bool loop, bool sil,
                 uint8_t maxS, uint16_t zoom100, uint16_t maxPx);

static uint8_t speciesBiome(int16_t dex) {
  if (dex < 1 || dex > DEX_COUNT) return BIOME_MEADOW;
  const DexEntry &d = DEX_TBL[dex];
  if (d.type1 == T_GHOST || d.type2 == T_GHOST) return BIOME_GRAVEYARD;
  return d.biome;
}

static uint8_t sceneBiome() {
  if (gBiomeOverride >= 0) return (uint8_t)gBiomeOverride;
  return pet.isEgg() ? BIOME_MEADOW : speciesBiome(pet.speciesId);
}

// hora del dia 0-23 (de la hora real cacheada cada 30s; 13 si no hay reloj)
int sceneHour() {
  uint32_t e = pet.lastSeenEpoch;
  return e ? (int)((e / 3600) % 24) : 13;
}

// ANDROID FORK: the sky's phase -- the real sun on the phone (fork.h section
// 11), upstream's fixed hours everywhere else: forkSkyPhase() IS those hours
// with the switch off, so the board draws exactly what it always drew. Every
// scene asks these, never the hour, or one screen keeps the old rule.
uint8_t sceneSky() { return forkSkyPhase(pet.lastSeenEpoch); }
bool sceneNight() { return sceneSky() == FORK_SKY_NIGHT; }
// A lit sky's colours for a caller drawing it lit whatever the hour (a night
// it has decided is not night): before noon reads as dawn, after as dusk, as
// upstream's hour ladder always fell through.
static uint8_t sceneSkyLit() {
  const uint8_t ph = sceneSky();
  if (ph != FORK_SKY_NIGHT) return ph;
  return sceneHour() < 12 ? FORK_SKY_DAWN : FORK_SKY_DUSK;
}
// The hour upstream's scenery is drawn at (its sky, its sun, every biome reads
// it). The board's clock hour, untouched; on the phone an hour standing for the
// real sun's phase, so the scenery follows the sun rather than the clock.
static int sceneSkyHour() {
  if (!forkFeatures()) return sceneHour();
  switch (sceneSkyLit()) {
    case FORK_SKY_DAWN: return 6;
    case FORK_SKY_DAY:  return 12;
    default:            return 19;   // dusk
  }
}

// ground of each biome by day (at night it blends toward the night blue)
static const uint16_t BIOME_SOIL[BIOME_COUNT] = {
  C565(0x7e, 0xc0, 0x7f),  // BIOME_MEADOW
  C565(0xdc, 0xca, 0x94),  // BIOME_BEACH (sand)
  C565(0x3f, 0x78, 0x4c),  // BIOME_FOREST
  C565(0x5e, 0x40, 0x3c),  // BIOME_VOLCANO (dark basalt)
  C565(0xa8, 0x90, 0x6a),  // BIOME_MOUNTAIN
  C565(0xe6, 0xee, 0xf5),  // BIOME_SNOW
  C565(0x5e, 0x5a, 0x6e),  // BIOME_GRAVEYARD (cold violet-grey earth)
};

// One puffy cloud: a flat-bottomed body of overlapping circles, a soft shadow
// band under it and a highlight on the top puffs (from crenberries428/TamaPoke, MIT).
static void drawCloud(int cx, int cy, int s, uint16_t col, uint16_t shade) {
  auto px = [&](int v) { return v * s / 100; };
  int r1 = px(17), r2 = px(13), r3 = px(11), r4 = px(9);
  gfx->fillRoundRect(cx - px(30), cy + px(2), px(60), px(14), px(7), shade);
  gfx->fillCircle(cx + px(20), cy + px(5), r3, shade);
  gfx->fillCircle(cx - px(20), cy + px(6), r4, shade);
  gfx->fillRoundRect(cx - px(30), cy - px(2), px(60), px(14), px(7), col);
  gfx->fillCircle(cx - px(2), cy - px(6), r1, col);
  gfx->fillCircle(cx + px(18), cy + px(1), r2, col);
  gfx->fillCircle(cx - px(19), cy + px(3), r3, col);
  gfx->fillCircle(cx + px(30), cy + px(6), r4, col);
  gfx->fillCircle(cx - px(30), cy + px(7), r4, col);
}

void drawClouds(uint32_t now, uint16_t col, uint16_t shade) {
  static const int Y[3] = { 62, 108, 170 };
  static const int S[3] = { 120, 80, 100 };
  static const int OFS[3] = { 0, 190, 360 };
  static const int DIV[3] = { 70, 110, 90 };
  for (int k = 0; k < 3; k++) {
    int cx = (int)((now / DIV[k] + OFS[k]) % 600) - 70;
    drawCloud(cx, Y[k], S[k], col, shade);
  }
}

static void drawSun(int cx, int cy, int r, uint16_t core, uint16_t sky, uint32_t now) {
  for (int i = 0; i < 4; i++)
    gfx->fillCircle(cx, cy, r + 30 - i * 8, lerp565(sky, core, i + 1, 9));
  float a0 = (now % 24000) * (2.0f * PI / 24000.0f);
  for (int k = 0; k < 8; k++) {
    float a = a0 + k * (PI / 4.0f);
    float ca = cosf(a), sa = sinf(a), cb = cosf(a + 0.16f), sb = sinf(a + 0.16f);
    int r0 = r + 4, r1 = r + (k & 1 ? 20 : 28);
    gfx->fillTriangle(cx + (int)(ca * r0), cy + (int)(sa * r0),
                      cx + (int)(cb * r0), cy + (int)(sb * r0),
                      cx + (int)(ca * r1 + cb * r1) / 2, cy + (int)(sa * r1 + sb * r1) / 2,
                      lerp565(sky, core, 6, 9));
  }
  gfx->fillCircle(cx, cy, r, core);
  gfx->fillCircle(cx, cy, r - 5, lerp565(core, C565(0xff, 0xff, 0xff), 1, 3));
  gfx->fillCircle(cx - r / 3, cy - r / 3, r / 4, C565(0xff, 0xff, 0xff));
}

static void drawStars(uint32_t now, uint16_t top, uint16_t bot, int yMax) {
  static struct { int16_t x, y; uint16_t period, phase; uint8_t size; } st[STAR_COUNT];
  static bool rolled = false;
  if (!rolled) {
    for (int i = 0; i < STAR_COUNT; i++) {
      int x, y;
      do {
        x = 20 + random(426); y = 24 + random(yMax - 24);
      } while ((x - 233) * (x - 233) + (y - 233) * (y - 233) > 215 * 215);
      st[i] = { (int16_t)x, (int16_t)y, (uint16_t)(1400 + random(2600)),
                (uint16_t)random(4000), (uint8_t)(random(4) == 0 ? 2 : 1) };
    }
    rolled = true;
  }
  for (int i = 0; i < STAR_COUNT; i++) {
    int t = (int)((now + st[i].phase) % st[i].period) * 16 / st[i].period;
    int b = t < 8 ? t : 16 - t;
    int sy = st[i].y;
    uint16_t sky = lerp565(top, bot, sy, HORIZON);
    uint16_t c = lerp565(sky, C565(0xff, 0xff, 0xf0), 3 + b, 11);
    int sz = st[i].size * 2;
    gfx->fillRect(st[i].x, sy, sz, sz, c);
    if (st[i].size == 2 && b >= 5) {
      uint16_t d = lerp565(sky, c, 1, 2);
      gfx->fillRect(st[i].x - 3, sy + 1, 10, 2, d);
      gfx->fillRect(st[i].x + 1, sy - 3, 2, 10, d);
    }
  }
}

static void drawMoon(int cx, int cy, uint16_t sky) {
  const int R = 26, CR = 22, cutX = cx + 12;
  for (int i = 0; i < 4; i++)
    gfx->fillCircle(cx, cy, 50 - i * 6, lerp565(sky, C565(0xb8, 0xc4, 0xe0), i + 1, 12));
  uint16_t lit = C565(0xf2, 0xf0, 0xdc);
  for (int dy = -R; dy <= R; dy++) {
    int mw = (int)sqrtf((float)(R * R - dy * dy));
    int x0 = cx - mw, x1 = cx + mw;
    if (abs(dy) >= CR) { gfx->fillRect(x0, cy + dy, x1 - x0 + 1, 1, lit); continue; }
    int cw = (int)sqrtf((float)(CR * CR - dy * dy));
    int c0 = cutX - cw;
    if (c0 > x0) gfx->fillRect(x0, cy + dy, min(c0, x1 + 1) - x0, 1, lit);
    if (cutX + cw < x1) gfx->fillRect(cutX + cw + 1, cy + dy, x1 - cutX - cw, 1, lit);
  }
  uint16_t cr = C565(0xd6, 0xd6, 0xc2);
  gfx->fillCircle(cx - 18, cy + 8, 3, cr);
  gfx->fillCircle(cx - 20, cy - 8, 2, cr);
  gfx->fillCircle(cx - 12, cy + 18, 2, cr);
}

// Volcano biome, in the forest's style: layered tones lit from the sun side, and
// hand-built shapes rather than flat triangles. Back to front: a jagged distant
// range with a small second cone, a smoke plume lit from below, the main cone
// (craggy scanline-built edges, four rock tones, eroded gullies, a rim warmed by
// the crater), lava streams, an occasional eruption burst and lava bombs, glowing
// ground cracks, a small SLUGMA crawling far back, faceted boulders and a charred
// dead tree. The cone sits left of centre so its plume stays clear of the sun and
// moon (upper right). Keep the ground's lower left clear: poops land there (see
// drawPoops). The step counter covers the far left, the HUD everything below ~310.

// Cheap deterministic noise 0..255: fixed per (a, seed), so edges never shimmer.
static int volNoise(int a, int seed) {
  uint32_t v = (uint32_t)a * 374761393u + (uint32_t)seed * 668265263u;
  v = (v ^ (v >> 13)) * 1274126177u;
  return (int)((v >> 16) & 0xff);
}

// A boulder: a fan of facets around a noisy outline, tone chosen by the facet's
// facing (lit toward the upper right), with a lava rim-light on the lower left.
static void volBoulder(int cx, int cy, int r, int seed, bool night, uint16_t lava) {
  uint16_t t[4];
  if (night) { t[0] = C565(0x0c, 0x08, 0x0e); t[1] = C565(0x18, 0x12, 0x18); t[2] = C565(0x24, 0x1c, 0x24); t[3] = C565(0x34, 0x28, 0x30); }
  else       { t[0] = C565(0x2a, 0x1e, 0x22); t[1] = C565(0x42, 0x30, 0x34); t[2] = C565(0x5e, 0x46, 0x46); t[3] = C565(0x80, 0x60, 0x58); }
  const int N = 8;
  int vx[N + 1], vy[N + 1];
  for (int i = 0; i < N; i++) {
    float an = i * 6.2832f / N;
    int rr = r * (78 + volNoise(i, seed) % 30) / 100;
    vx[i] = cx + (int)(cosf(an) * rr * 1.25f);                // wider than tall: it sits on the ground
    vy[i] = cy + (int)(sinf(an) * rr * 0.8f);
  }
  vx[N] = vx[0]; vy[N] = vy[0];
  for (int i = 0; i < N; i++) {
    float an = (i + 0.5f) * 6.2832f / N;                       // facet facing; y is down, so up-right is negative sin
    float lit = cosf(an) * 0.6f - sinf(an) * 0.8f;             // dot with the sun direction
    uint16_t c = lit > 0.75f ? t[3] : (lit > 0.2f ? t[2] : (lit > -0.4f ? t[1] : t[0]));
    gfx->fillTriangle(cx, cy - r / 6, vx[i], vy[i], vx[i + 1], vy[i + 1], c);
  }
  uint16_t rim = lerp565(t[0], lava, 1, 2);                    // lava glow along the lower-left edge
  for (int i = 3; i <= 5; i++) gfx->drawLine(vx[i], vy[i], vx[i + 1], vy[i + 1], rim);
}

// Charred dead tree: forked bare limbs, a lit edge, and ember cracks that pulse.
// Thickness steps down limb by limb; the tips sway.
static void volDeadTree(int cx, int footY, uint32_t now, float sway, bool night, uint16_t lava) {
  uint16_t ch  = night ? C565(0x14, 0x0e, 0x10) : C565(0x2e, 0x22, 0x22);
  uint16_t chL = night ? C565(0x24, 0x1a, 0x1c) : C565(0x58, 0x40, 0x3a);
  static const int16_t LB[12][5] = {                          // x0 y0 x1 y1 width
    { 0, 0, -3, -50, 4 }, { -3, -50, 2, -96, 3 },
    { -3, -50, -26, -74, 2 }, { -26, -74, -38, -98, 2 },
    { -3, -56, 22, -72, 2 }, { 22, -72, 34, -100, 2 },
    { 2, -96, -12, -122, 2 }, { 2, -96, 16, -118, 2 },
    { -38, -98, -47, -110, 1 }, { 34, -100, 45, -111, 1 },
    { -12, -122, -18, -136, 1 }, { 16, -118, 25, -132, 1 } };
  for (int i = 0; i < 4; i++)                                // root flare
    gfx->fillTriangle(cx + (i < 2 ? -14 : 14), footY + 2, cx + (i < 2 ? -4 : 4), footY - 14, cx + (i < 2 ? -4 : 4), footY + 2, ch);
  for (int i = 0; i < 12; i++) {
    int x0 = cx + LB[i][0] + (int)(sway * -LB[i][1] / 100.0f), y0 = footY + LB[i][1];
    int x1 = cx + LB[i][2] + (int)(sway * -LB[i][3] / 100.0f), y1 = footY + LB[i][3];
    for (int w = 0; w < LB[i][4]; w++) gfx->drawLine(x0 + w - LB[i][4] / 2, y0, x1 + w - LB[i][4] / 2, y1, ch);
    gfx->drawLine(x0 + LB[i][4] / 2, y0, x1 + LB[i][4] / 2, y1, chL);            // lit right edge
  }
  float pulse = (sinf(now / 600.0f) + 1.0f) * 0.5f;
  uint16_t ember = lerp565(lava, C565(0xff, 0xd0, 0x58), (int)(pulse * 4), 8);
  static const int8_t EM[5][3] = { { -1, -14, 8 }, { 0, -30, 6 }, { -3, -52, 6 }, { 1, -74, 7 }, { -27, -80, 5 } };
  for (int i = 0; i < 5; i++)                                // glowing cracks in the char
    gfx->fillRect(cx + EM[i][0] + (int)(sway * -EM[i][1] / 100.0f), footY + EM[i][1], 1, EM[i][2], ember);
}

// A small SLUGMA creeping along the ground far behind the pet. Loaded once on
// entering the volcano (~140 KB of PSRAM) and freed when the biome changes.
static PmdMon gVolcanoMon;
static bool gVolcanoTried = false;

static void drawVolcano(uint32_t now, bool night, uint16_t top, uint16_t bot) {
  const int VX = 170, VT = HORIZON - 104, B = HORIZON + 2;   // crater centre, cone top, base
  float pulse = (sinf(now / 420.0f) + 1.0f) * 0.5f;          // 0..1
  uint16_t rockD = night ? C565(0x0e, 0x0a, 0x10) : C565(0x34, 0x24, 0x28);
  uint16_t rock  = night ? C565(0x1c, 0x16, 0x1c) : C565(0x56, 0x3e, 0x40);
  uint16_t rockM = night ? C565(0x2a, 0x20, 0x28) : C565(0x74, 0x52, 0x4c);
  uint16_t rockL = night ? C565(0x3a, 0x2e, 0x36) : C565(0x98, 0x6c, 0x60);
  uint16_t lava  = lerp565(C565(0xe8, 0x4a, 0x14), C565(0xff, 0x9a, 0x2a), (int)(pulse * 8), 8);
  uint16_t hot   = C565(0xff, 0xd0, 0x58);
  auto skyAt = [&](int y) { return lerp565(top, bot, y < 0 ? 0 : y, HORIZON); };
  auto hw = [&](int y) { return 26 + (y - VT) * 100 / (B - VT); };   // cone half-width at y
  auto seg = [&](int x0, int x1, int y, uint16_t c) { if (x1 > x0) gfx->fillRect(x0, y, x1 - x0, 2, c); };

  // heat glow along the horizon, then a jagged distant range and a small far cone
  gfx->fillRect(0, HORIZON - 12, 466, 14, lerp565(skyAt(HORIZON), lava, 1, 7));
  uint16_t far = lerp565(rock, skyAt(HORIZON - 40), 1, 2);
  for (int x = -10; x < 480; x += 14) {                      // ridge profile interpolated between noisy peaks
    int h1 = 14 + volNoise(x / 14, 11) % 30, h2 = 14 + volNoise(x / 14 + 1, 11) % 30;
    gfx->fillTriangle(x, B, x + 14, B, x, B - h1, far);
    gfx->fillTriangle(x + 14, B, x + 14, B - h2, x, B - h1, far);
  }
  gfx->fillTriangle(330, B, 480, B, 400, HORIZON - 54, far);                              // far second cone
  gfx->fillRect(393, HORIZON - 56, 14, 3, lerp565(far, lava, 1, 3 + (int)(pulse * 1)));  // its faint crater glow

  // smoke: puffs rise, grow and fade; each is a dark body with a lighter disc
  // low on it, so the young ones read as lit orange from the crater below
  uint16_t smoke = night ? C565(0x34, 0x2c, 0x3c) : C565(0x5c, 0x4a, 0x50);
  for (int k = 0; k < 7; k++) {
    int t = (int)((now / 36 + k * 31) % 217);               // 0..216 life of one puff
    int y = VT - 6 - t;
    int x = VX + 6 + t / 3 + (int)(sinf((t + k * 20) / 22.0f) * 8);
    int r = 10 + t / 8;
    uint16_t c = lerp565(smoke, skyAt(y), t, 217);
    uint16_t glowC = t < 90 ? lerp565(c, lava, 90 - t, 260) : lerp565(c, C565(0xff, 0xff, 0xff), 1, night ? 14 : 8);
    gfx->fillCircle(x, y, r, c);
    gfx->fillCircle(x + 1, y + r / 4, r * 65 / 100, glowC);
  }

  // lightning flickering inside the plume every few seconds
  if (now % 5200 < 140) {
    int lx = VX + 30, ly = VT - 120;
    uint16_t bolt = C565(0xff, 0xf4, 0xc8);
    static const int8_t Z[5][2] = { { 0, 0 }, { -9, 14 }, { 6, 28 }, { -8, 44 }, { 2, 62 } };
    for (int i = 0; i < 4; i++) {
      gfx->drawLine(lx + Z[i][0], ly + Z[i][1], lx + Z[i + 1][0], ly + Z[i + 1][1], bolt);
      gfx->drawLine(lx + Z[i][0] + 1, ly + Z[i][1], lx + Z[i + 1][0] + 1, ly + Z[i + 1][1], bolt);
    }
  }

  // main cone, one 2 px scanline at a time: noisy edges, four rock bands whose
  // borders wobble, lava warmth near the rim, and rock/light specks
  for (int y = VT; y <= B; y += 2) {
    int w = hw(y);
    int xl = VX - w + volNoise(y / 4, 1) % 5 - 2, xr = VX + w + volNoise(y / 4, 2) % 5 - 2, W = xr - xl;   // noise per 8 px: craggy, not stair-stepped
    int wob = (int)(sinf(y / 9.0f) * 4.0f);
    int b1 = xl + W * 30 / 100 + wob + volNoise(y, 3) % 7 - 3;
    int b2 = xl + W * 55 / 100 - wob + volNoise(y, 4) % 7 - 3;
    int b3 = xl + W * 76 / 100 + wob + volNoise(y, 5) % 7 - 3;
    int k = y < VT + 30 ? (30 - (y - VT)) * (50 + (int)(pulse * 14)) / 30 : 0;   // lava warmth, 0..~64
    seg(xl, b1, y, k ? lerp565(rockD, lava, k, 160) : rockD);
    seg(b1, b2, y, k ? lerp565(rock, lava, k, 160) : rock);
    seg(b2, b3, y, k ? lerp565(rockM, lava, k, 160) : rockM);
    seg(b3, xr, y, k ? lerp565(rockL, lava, k, 160) : rockL);
    if (volNoise(y, 6) < 70 && W > 4) gfx->fillRect(xl + volNoise(y, 7) % W, y, 3, 2, rockD);
    if (volNoise(y, 8) < 60 && xr > b3 + 3) gfx->fillRect(b3 + volNoise(y, 9) % (xr - b3 - 2), y, 2, 2, lerp565(rockL, C565(0xff, 0xff, 0xff), 1, 6));
  }
  for (int g = 0; g < 6; g++)                                // eroded gullies fanning from the rim
    for (int y = VT + 12; y < B - 4; y += 3) {
      int x = VX + (g * 46 - 115) * (y - VT) / (B - VT) + volNoise(y + g * 31, 12) % 5 - 2;
      gfx->fillRect(x, y, 2, 3, rockD);
    }
  volBoulder(VX - 98, B + 6, 8, 5, night, lava);              // a few boulders at the foot
  volBoulder(VX + 58, B + 8, 9, 6, night, lava);
  volBoulder(VX + 108, B + 4, 6, 7, night, lava);

  // crater: a rocky lip, a dark throat, a lava lake with a hot centre and bubbles
  gfx->fillRoundRect(VX - 34, VT - 9, 68, 17, 8, rockM);
  gfx->fillRoundRect(VX - 34, VT - 9, 68, 5, 3, rockL);                       // lit lip
  gfx->fillRoundRect(VX - 28, VT - 6, 56, 11, 5, rockD);
  gfx->fillRoundRect(VX - 25, VT - 5, 50, 9, 4, lava);
  gfx->fillRoundRect(VX - 13, VT - 3, 26, 4, 2, hot);
  for (int i = 0; i < 3; i++)                                                  // bubbles popping
    if ((now / 260 + i * 2) % 5 < 2) gfx->fillCircle(VX - 16 + i * 16 + (int)(sinf(now / 300.0f + i) * 3), VT - 3, 2, hot);

  // lava streams, wiggling, white-hot at the top, with a bright core and a glow at the foot
  const int SX[3] = { VX - 10, VX + 8, VX + 18 };
  const int SD[3] = { -34, -4, 40 };                         // total drift of each stream
  const int SL[3] = { 96, 70, 100 };                         // length
  for (int i = 0; i < 3; i++) {
    for (int y = 0; y < SL[i]; y += 2) {
      int x = SX[i] + SD[i] * y / SL[i] + (int)(sinf(y / 9.0f + i * 2) * 3);
      gfx->fillRect(x - 3, VT + 4 + y, 7, 3, lerp565(lava, rockD, 1, 5));   // dark crust edge
      gfx->fillRect(x - 2, VT + 4 + y, 5, 3, y < 10 ? hot : lava);
      gfx->fillRect(x - 1, VT + 4 + y, 2, 3, lerp565(lava, hot, 1, 2));     // core
      if (y > 20 && volNoise(y + i * 17, 16) < 50) gfx->fillRect(x - 2, VT + 4 + y, 5, 3, lerp565(lava, rockD, 2, 3));   // cooled crust patches
    }
    int fx = SX[i] + SD[i];
    if (VT + 4 + SL[i] > B - 14) gfx->fillCircle(fx, B - 2, 6 + (int)(pulse * 2), lerp565(rock, lava, 1, 2));
  }

  // every ~9 s the crater erupts for a second: a fountain of sparks and a flare
  uint32_t ep = now % 9000;
  if (ep < 1100) {
    int et = (int)(ep * 100 / 1100);                         // 0..99
    gfx->fillCircle(VX, VT - 2, 16 * (100 - et) / 100 + 4, lerp565(lava, hot, 1, 2));
    for (int i = 0; i < 16; i++) {
      int dx = (volNoise(i, 17) % 121) - 60, vy = 70 + volNoise(i, 18) % 70;
      int x = VX + dx * et / 100, y = VT - vy * et / 100 + 90 * et * et / 10000;
      if (y > 14 && y < B - 4) gfx->fillRect(x, y, 3, 3, i & 1 ? hot : lava);
    }
  }

  // lava bombs: thrown from the crater on arcs, trailing sparks
  static const int8_t BVX[4] = { -92, -40, 56, 104 };         // horizontal reach
  static const uint8_t BH[4] = { 130, 104, 120, 90 };         // arc height
  for (int k = 0; k < 4; k++) {
    for (int tr = 0; tr < 3; tr++) {                         // head, then two fading trail dots
      int ph = (int)((now / 12 + k * 50) % 210) - tr * 5;     // 0..209, tr steps back in time
      if (ph < 0 || ph >= 150) continue;
      int x = VX + BVX[k] * ph / 150;
      int y = VT - 4 * BH[k] * ph * (150 - ph) / (150 * 150);
      uint16_t c = tr == 0 ? hot : (tr == 1 ? lava : lerp565(skyAt(y), lava, 1, 2));
      int sz = tr == 0 ? 5 : (tr == 1 ? 4 : 3);
      if (y > 14 && y < B - 4) gfx->fillRect(x - sz / 2, y - sz / 2, sz, sz, c);
    }
  }

  // cracked ground: thin jagged fissures with dim lava showing through, kept to
  // the edges and well under the stream brightness so the pet stays the focus
  static const int16_t CK[5][8][2] = {                        // x,y points, x < 0 ends the line
    { { 332, 236 }, { 348, 248 }, { 338, 262 }, { 362, 274 }, { 354, 290 }, { 378, 304 }, { -1, 0 } },
    { { 348, 248 }, { 372, 254 }, { 390, 246 }, { -1, 0 } },
    { { 414, 240 }, { 426, 256 }, { 416, 270 }, { 442, 284 }, { -1, 0 } },
    { { 112, 238 }, { 126, 250 }, { 116, 262 }, { 138, 272 }, { -1, 0 } },
    { { 262, 246 }, { 274, 260 }, { 266, 274 }, { 286, 286 }, { -1, 0 } } };
  uint16_t crack = lerp565(lerp565(rockD, lava, 5, 8), lava, (int)(pulse * 3), 8);
  for (int c = 0; c < 5; c++)
    for (int i = 0; CK[c][i + 1][0] >= 0; i++) {
      int x0 = CK[c][i][0], y0 = CK[c][i][1], x1 = CK[c][i + 1][0], y1 = CK[c][i + 1][1];
      gfx->drawLine(x0 - 1, y0, x1 - 1, y1, rockD);           // dark lip either side
      gfx->drawLine(x0 + 1, y0, x1 + 1, y1, rockD);
      gfx->drawLine(x0, y0, x1, y1, crack);
    }

  // a SLUGMA creeping along behind the pet, slowly
  if (!gVolcanoTried) { gVolcanoTried = true; gVolcanoMon.load(218, false); }
  if (gVolcanoMon.loaded) {
    const uint32_t P = 34000;
    uint32_t u = now % (2 * P);
    bool right = u < P;
    uint32_t tri = right ? u : 2 * P - u;
    int x = 250 + (int)(100ULL * tri / P);
    uint8_t act = right ? PMD_WALKR : PMD_WALKL;
    if (!gVolcanoMon.has(act)) act = PMD_IDLE;
    drawPmdActZ(gVolcanoMon, act, x, 262, now, true, false, 2, 70, 220);
  }

  // faceted boulders in front, on the right and the middle ground
  volBoulder(412, 296, 17, 1, night, lava);
  volBoulder(380, 302, 10, 2, night, lava);
  volBoulder(306, 292, 11, 3, night, lava);
  volBoulder(452, 300, 12, 4, night, lava);
  // the charred tree last, so it stands in front
  volDeadTree(436, 274, now, sinf(now / 1700.0f) * 2.0f, night, lava);

  // ash drifting down across the sky, embers rising from the crater
  for (int a = 0; a < 14; a++) {
    int x = (a * 67 + (int)(now / 70) + a * a * 5) % 466;
    int y = (a * 41 + (int)(now / 34)) % (HORIZON - 30) + 24;
    gfx->fillRect(x, y, 2, 2, lerp565(skyAt(y), rockD, 1, 2));
  }
  for (int e = 0; e < 8; e++) {
    int life = (int)((now / (14 + e * 2) + e * 53) % 190);
    int x0 = VX - 20 + e * 6;
    int y0 = VT;
    int x = x0 + (int)(sinf((life + e * 17) / 14.0f) * 10);
    int y = y0 - life;
    if (y < 20) continue;
    gfx->fillRect(x, y, life < 120 ? 3 : 2, life < 120 ? 3 : 2, life < 120 ? hot : lava);
  }
}

// Beach biome: a hazy island and a sailboat on a banded sea whose crests drift
// at depth-scaled speeds, a glitter path under the sun or moon, gulls by day, a
// tide that washes foam in and out over wet sand, an EXEGGUTOR pacing the
// shore, a WINGULL overhead and shells.
// The sea horizon is higher than HORIZON so there is room for water above the
// pet; the lower left stays bare (poops land there, see drawPoops).
#define SEA_TOP 176   // sea horizon y

// A small EXEGGUTOR strolls the shore far behind the pet and a WINGULL flies
// over. Each PMD sprite (~140 KB of PSRAM) is loaded once on entering the beach
// and freed when the biome changes.
static PmdMon gBeachMon;
static PmdMon gBeachBird;          // WINGULL, wheeling across the sky by day
static bool gBeachBirdTried = false;
static bool gBeachTried = false;   // one load attempt per visit: no SD must not retry every frame

static void drawBeach(uint32_t now, bool night, int h, uint16_t top, uint16_t bot, uint16_t soil) {
  bool sunset = !night && h >= 18, sunrise = !night && h < 8;
  auto skyAt = [&](int y) { return lerp565(top, bot, y < 0 ? 0 : y, HORIZON); };

  uint16_t farC, nearC;
  if (night)  { farC = C565(0x1e, 0x38, 0x58); nearC = C565(0x0c, 0x1c, 0x34); }
  else        { farC = C565(0x86, 0xcc, 0xdc); nearC = C565(0x2a, 0x82, 0xb0); }
  if (sunset || sunrise) {                                  // tint the water by the sky
    farC = lerp565(farC, bot, 1, 3);
    nearC = lerp565(nearC, bot, 1, 5);
  }
  uint16_t crest = night ? lerp565(nearC, C565(0x8a, 0xa8, 0xd0), 1, 3) : lerp565(farC, C565(0xff, 0xff, 0xff), 2, 3);

  // distant island and sailboat sit on the horizon, hazed toward the sky
  uint16_t isl = lerp565(night ? C565(0x10, 0x20, 0x1c) : C565(0x3e, 0x72, 0x56), skyAt(SEA_TOP), 1, 3);
  gfx->fillCircle(408, SEA_TOP + 2, 24, isl);
  gfx->fillCircle(380, SEA_TOP + 4, 15, isl);
  if (!night) {
    int bob = (int)(sinf(now / 700.0f) * 1.5f);
    int bx = 172;
    gfx->fillTriangle(bx - 1, SEA_TOP - 22 + bob, bx - 1, SEA_TOP - 4 + bob, bx + 11, SEA_TOP - 4 + bob, C565(0xff, 0xff, 0xff));
    gfx->fillTriangle(bx - 3, SEA_TOP - 17 + bob, bx - 3, SEA_TOP - 4 + bob, bx - 13, SEA_TOP - 4 + bob, lerp565(C565(0xff, 0xff, 0xff), skyAt(SEA_TOP), 1, 4));
    gfx->fillRect(bx - 12, SEA_TOP - 3 + bob, 26, 3, C565(0x7a, 0x4a, 0x30));
  }

  // sea: depth bands, haze at the horizon
  const int ROWS = 6, RH = 11;
  for (int r = 0; r < ROWS; r++)
    gfx->fillRect(0, SEA_TOP + r * RH, 466, RH, lerp565(farC, nearC, r, ROWS - 1));
  gfx->fillRect(0, SEA_TOP, 466, 3, lerp565(skyAt(SEA_TOP), farC, 1, 2));

  // drifting crests: farther rows are slower and shorter (parallax)
  for (int r = 0; r < ROWS; r++) {
    int y0 = SEA_TOP + r * RH;
    for (int k = 0; k < 7; k++) {
      int x = ((k * 83 + r * 37) + (int)(now / (52 - r * 6))) % 540 - 40;
      int yy = y0 + 5 + (int)(sinf(now / 520.0f + k + r) * 2);
      int w = 10 + r * 5;
      gfx->fillRect(x, yy, w, 2, crest);
      gfx->fillRect(x + w / 3, yy + 2, w / 3, 1, lerp565(lerp565(farC, nearC, r, ROWS - 1), crest, 1, 2));
    }
  }

  // glitter path under the sun (or moon): flickering dashes that widen toward us
  int gx = sunset ? 233 : 360;
  uint16_t gl = night ? C565(0xd8, 0xe0, 0xf0) : C565(0xff, 0xf4, 0xd0);
  for (int r = 0; r < ROWS; r++)
    for (int k = 0; k < 4; k++) {
      if ((now / 140 + k * 2 + r * 3) % 4 == 0) continue;     // flicker
      int dx = (int)(sinf(now / 420.0f + k * 1.9f + r) * (5 + r * 5));
      int w = 4 + r * 2;
      gfx->fillRect(gx + dx - w / 2, SEA_TOP + r * RH + 2 + k * 2, w, 1, gl);
    }

  // sand, then the tide: per column the water reaches ye(x), wet sand just beyond
  gfx->fillRect(0, SEA_TOP + ROWS * RH, 466, 466 - (SEA_TOP + ROWS * RH), soil);
  uint16_t wet = lerp565(soil, night ? C565(0x08, 0x0c, 0x18) : C565(0x70, 0x5a, 0x3c), 1, 4);
  for (int x = 0; x < 466; x += 4) {
    int ye = 252 + (int)(sinf(now / 1100.0f + x / 46.0f) * 6);
    gfx->fillRect(x, SEA_TOP + ROWS * RH, 4, ye - (SEA_TOP + ROWS * RH), nearC);
    gfx->fillRect(x, ye, 4, 14, wet);
    gfx->fillRect(x, ye - 1, 4, 3, night ? C565(0xa8, 0xc0, 0xe0) : C565(0xff, 0xff, 0xff));      // foam line
    if (((x / 4) + (int)(now / 300)) % 3) gfx->fillRect(x, ye + 5, 4, 1, lerp565(wet, crest, 1, 2));  // thin trail
  }

  // a WINGULL crossing the sky by day, turning round at each edge: the same
  // triangle-wave beat as the walkers, with a slow bob. Its walk cycle is the
  // wingbeat, so the walk action doubles as flying.
  if (!night && !gBeachBirdTried) { gBeachBirdTried = true; gBeachBird.load(278, false); }
  if (!night && gBeachBird.loaded) {
    const uint32_t P = 17000;
    uint32_t u = (now + 5000) % (2 * P);
    bool right = u < P;
    uint32_t tri = right ? u : 2 * P - u;
    int x = -40 + (int)(540ULL * tri / P);
    int y = 156 + (int)(sinf(now / 900.0f) * 9.0f);
    uint8_t act = right ? PMD_WALKR : PMD_WALKL;
    if (!gBeachBird.has(act)) act = PMD_IDLE;
    drawPmdActZ(gBeachBird, act, x, y, now, true, false, 1, 140, 220);
  }

  // an EXEGGUTOR pacing the waterline, small and far, turning at each end of its
  // beat. Behind the pet, in front of the sea.
  if (!gBeachTried) { gBeachTried = true; gBeachMon.load(103, false); }
  if (gBeachMon.loaded) {
    static const struct { int16_t y; uint16_t zoom; uint32_t period; uint32_t phase; int16_t lo, hi; } WK[1] = {
      { 262, 125, 30000, 0, 50, 420 } };
    for (int i = 0; i < 1; i++) {
      uint32_t u = (now + WK[i].phase) % (2 * WK[i].period);
      bool right = u < WK[i].period;
      uint32_t tri = right ? u : 2 * WK[i].period - u;
      int x = WK[i].lo + (int)((WK[i].hi - WK[i].lo) * (uint64_t)tri / WK[i].period);
      uint8_t act = right ? PMD_WALKR : PMD_WALKL;
      if (!gBeachMon.has(act)) act = PMD_IDLE;
      drawPmdActZ(gBeachMon, act, x, WK[i].y, now, true, false, 1, WK[i].zoom, 220);
    }
  }

  // shells and a starfish on the dry sand, on the right where the pet is not
  gfx->fillCircle(366, 296, 5, night ? C565(0x70, 0x58, 0x60) : C565(0xf0, 0xb8, 0xb0));
  gfx->fillCircle(366, 296, 2, lerp565(soil, C565(0xff, 0xff, 0xff), 1, 3));
  uint16_t star = night ? C565(0x80, 0x48, 0x30) : C565(0xf0, 0x7a, 0x3a);
  for (int a = 0; a < 5; a++) {
    float an = a * 1.2566f - 1.5708f;
    gfx->fillTriangle(424, 292, 424 + (int)(cosf(an) * 11), 292 + (int)(sinf(an) * 11),
                      424 + (int)(cosf(an + 0.6f) * 4), 292 + (int)(sinf(an + 0.6f) * 4), star);
  }

  // gulls drifting across the sky by day, clear of the header text above y 120
  if (!night)
    for (int g = 0; g < 2; g++) {
      int x = (int)(now / 30 + g * 260) % 540 - 40;
      int y = 130 + g * 18 + (int)(sinf(now / 600.0f + g) * 4);
      int up = ((now / 200 + g) & 1) ? -4 : 2;
      uint16_t gc = lerp565(C565(0x30, 0x38, 0x48), skyAt(y), 1, 4);
      gfx->drawLine(x - 7, y + up, x, y, gc);
      gfx->drawLine(x, y, x + 7, y + up, gc);
    }
}

// Forest biome, back to front: two hazy tree lines, drifting mist, a small
// BEEDRILL and CATERPIE, two big trees on the right that sway, ferns and mushrooms on the ground, leaves
// drifting down by day and fireflies by night. The big trees stay right of the
// pet and below the sun and moon; the lower left is bare (poops land there, see
// drawPoops) and the step counter covers the far left.
// Tree-line layer: a mix of spiky pines and rounded leafy crowns, the kind and
// height fixed per x so nothing flickers. Crowns are two overlapping circles on
// a filled base; pines are single triangles.
static void forestRidge(int baseY, int step, int w, int hmin, int hmax, int seed, int x0, uint16_t col) {
  for (int x = x0; x < 480; x += step) {
    int hsh = (x * 37 + seed * 91) & 0x7fff;
    int ht = hmin + hsh % (hmax - hmin + 1);
    if ((hsh / 7) % 3 == 0) {                                // pine
      gfx->fillTriangle(x, baseY, x + w, baseY, x + w / 2, baseY - ht, col);
    } else {                                                 // leafy crown
      int r = ht * 2 / 5 + 4, cy = baseY - ht + r;
      gfx->fillCircle(x + w / 2 - r / 2, cy + r / 4, r, col);
      gfx->fillCircle(x + w / 2 + r / 2, cy, r - 1, col);
      gfx->fillRect(x + w / 2 - r, cy, 2 * r, baseY - cy, col);
    }
  }
}

// Leaf canopy tones, dark to bright, by day or night.
static void forestTones(bool night, uint16_t t[4]) {
  if (night) { t[0] = C565(0x08, 0x18, 0x12); t[1] = C565(0x0e, 0x26, 0x1a); t[2] = C565(0x16, 0x36, 0x24); t[3] = C565(0x20, 0x46, 0x30); }
  else       { t[0] = C565(0x24, 0x62, 0x38); t[1] = C565(0x38, 0x80, 0x44); t[2] = C565(0x5c, 0xa6, 0x4a); t[3] = C565(0x92, 0xcc, 0x58); }
}

// A leafy clump lit from the upper right: dark body, then mid, light and
// highlight discs stepping toward the sun, with a few leaf specks.
static void forestClump(int cx, int cy, int r, int seed, bool night) {
  uint16_t t[4]; forestTones(night, t);
  gfx->fillCircle(cx, cy, r, t[0]);
  gfx->fillCircle(cx + r / 8, cy - r / 8, r * 85 / 100, t[1]);
  gfx->fillCircle(cx + r / 4, cy - r / 4, r * 58 / 100, t[2]);
  gfx->fillCircle(cx + r * 3 / 8, cy - r * 3 / 8, r * 30 / 100, t[3]);
  for (int i = 0; i < 5; i++) {                              // specks of light and shade
    int hsh = (seed * 53 + i * 29) & 0xff;
    int dx = (hsh % (r + 1)) - r / 3, dy = ((hsh * 7) % (r + 1)) - r * 2 / 3;
    if (dx * dx + dy * dy < r * r * 7 / 10) gfx->fillRect(cx + dx, cy + dy, 2, 2, i & 1 ? t[3] : t[0]);
  }
}

// Broadleaf tree: flared roots, a barked trunk that forks, and a crown of
// clumps, with Oran berries in it. The whole crown sways; each clump also
// flutters a little on its own.
static void forestOak(int cx, int footY, uint32_t now, float sway, bool night) {
  uint16_t bark  = night ? C565(0x1c, 0x14, 0x12) : C565(0x5a, 0x3c, 0x28);
  uint16_t barkD = night ? C565(0x10, 0x0c, 0x0a) : C565(0x3c, 0x26, 0x1a);
  uint16_t barkL = night ? C565(0x2a, 0x1e, 0x1a) : C565(0x84, 0x5c, 0x3a);
  const int FORK = footY - 74;
  gfx->fillTriangle(cx - 16, footY + 2, cx - 6, footY - 16, cx - 6, footY + 2, bark);   // roots
  gfx->fillTriangle(cx + 16, footY + 2, cx + 6, footY - 16, cx + 6, footY + 2, bark);
  gfx->fillRect(cx - 7, FORK, 14, footY - FORK + 2, bark);
  gfx->fillRect(cx + 3, FORK, 4, footY - FORK + 2, barkL);                              // lit edge
  gfx->fillRect(cx - 7, FORK, 3, footY - FORK + 2, barkD);                              // shaded edge
  for (int i = 0; i < 5; i++)                                                           // bark grooves
    gfx->fillRect(cx - 2 + (i % 2) * 3, FORK + 8 + i * 13, 1, 9, barkD);
  int csx = (int)sway, ctop = FORK - 38;                                                // crown centre
  for (int k = 0; k < 2; k++) {                                                         // the two limbs
    int ex = cx + (k ? 24 : -22) + csx, ey = FORK - 26;
    for (int w = -1; w <= 1; w++) gfx->drawLine(cx + w, FORK + 2, ex + w, ey, bark);
  }
  static const int8_t CL[8][3] = { { -34, 26, 20 }, { 32, 28, 21 }, { -16, 6, 26 }, { 22, 4, 24 },
                                   { 0, -18, 24 }, { -40, 4, 16 }, { 38, 2, 16 }, { 0, 30, 20 } };
  for (int i = 0; i < 8; i++)                                                           // back to front, lower first
    forestClump(cx + CL[i][0] + csx + (int)(sinf(now / 1100.0f + i) * 1.5f),
                ctop + 28 + CL[i][1], CL[i][2], i + 3, night);
  uint16_t berry = night ? C565(0x20, 0x30, 0x70) : C565(0x4a, 0x78, 0xe0);
  static const int8_t BERRY[4][2] = { { -18, 18 }, { 14, 30 }, { 30, 14 }, { -4, 2 } };
  for (int i = 0; i < 4; i++) {
    int bx = cx + BERRY[i][0] + csx, by = ctop + 28 + BERRY[i][1];
    gfx->fillCircle(bx, by, 3, berry);
    gfx->fillRect(bx - 1, by - 1, 1, 1, night ? berry : C565(0xc8, 0xe0, 0xff));
  }
}

// A ragged pine: trunk plus four tiers with a jagged hem, three tones, the top
// tiers swaying most. The sun-facing (right) side is lit by day.
static void forestPine(int cx, int footY, int h, int w, float sway, bool night) {
  uint16_t trunk = night ? C565(0x20, 0x18, 0x14) : C565(0x5a, 0x3c, 0x28);
  uint16_t dark  = night ? C565(0x08, 0x14, 0x0e) : C565(0x1a, 0x4c, 0x32);
  uint16_t mid   = night ? C565(0x0c, 0x1e, 0x16) : C565(0x2a, 0x6c, 0x40);
  uint16_t lit   = night ? C565(0x12, 0x2c, 0x20) : C565(0x44, 0x92, 0x4c);
  int top = footY - 22 - h, tierH = h * 45 / 100, step = (h - tierH) / 3;
  gfx->fillRect(cx - 4, footY - 26, 8, 28, trunk);
  gfx->fillRect(cx + 1, footY - 26, 3, 28, night ? C565(0x2a, 0x1e, 0x1a) : C565(0x84, 0x5c, 0x3a));
  for (int i = 0; i < 4; i++) {
    int ay = top + i * step, by = ay + tierH;
    int hw = w * (45 + 18 * i) / 200;
    int sx = (int)(sway * (4 - i) / 4.0f);
    gfx->fillTriangle(cx + sx, ay, cx - hw, by, cx + hw, by, dark);
    gfx->fillTriangle(cx + sx, ay, cx + hw, by, cx - hw / 4, by, mid);
    gfx->fillTriangle(cx + sx, ay, cx + hw, by, cx + hw / 2, by, lit);
    for (int x = cx - hw; x < cx + hw; x += 7) {             // jagged hem: drooping boughs
      int t = x - cx + hw;
      uint16_t c = t > hw * 3 / 2 ? lit : (t > hw * 3 / 4 ? mid : dark);
      gfx->fillTriangle(x, by - 1, x + 7, by - 1, x + 3, by + 5 + (x & 3), c);
    }
  }
}

// A low bush: three clumps.
static void forestBush(int x, int y, int r, bool night) {
  forestClump(x - r * 2 / 3, y, r * 3 / 4, 1, night);
  forestClump(x + r * 2 / 3, y + 1, r * 3 / 4, 2, night);
  forestClump(x, y - r / 3, r, 3, night);
}

// A small BEEDRILL hovers and a CATERPIE crawls far behind the pet by day; a
// ZUBAT flutters about at night, swapped in as the hour changes. Each
// PMD sprite (~140 KB of PSRAM) is loaded once on entering the forest and freed
// when the biome changes.
static PmdMon gForestBee, gForestBug, gForestBat;   // bat: ZUBAT, night only
static bool gForestTried = false, gForestBatTried = false;

static void drawForest(uint32_t now, bool night, int h, uint16_t top, uint16_t bot, uint16_t soil) {
  auto skyAt = [&](int y) { return lerp565(top, bot, y < 0 ? 0 : y, HORIZON); };
  uint16_t farC = lerp565(night ? C565(0x10, 0x24, 0x2c) : C565(0x4a, 0x8c, 0x6c), skyAt(HORIZON - 40), 1, 2);
  uint16_t midC = lerp565(night ? C565(0x0c, 0x1c, 0x1c) : C565(0x2e, 0x6c, 0x4a), skyAt(HORIZON - 40), 1, 5);
  float sway = sinf(now / 1500.0f) * 3.0f;

  forestRidge(HORIZON + 2, 20, 30, 28, 50, 1, -10, farC);

  // mist: long soft streaks drifting slowly along the tree line
  uint16_t mist = lerp565(skyAt(HORIZON - 8), C565(0xff, 0xff, 0xff), 1, night ? 12 : 5);
  for (int k = 0; k < 4; k++) {
    int x = (int)((k * 170 + now / 70) % 640) - 140;
    gfx->fillRoundRect(x, HORIZON - 22 + (k & 1) * 12, 130, 9, 4, mist);
  }

  forestRidge(HORIZON + 2, 26, 38, 40, 72, 2, -4, midC);

  // the BEEDRILL drifts on a slow lissajous across the mid air, facing the way it
  // is heading; the CATERPIE crawls back and forth on the ground behind the ferns
  if (night) {                                               // day critters out, bat in
    if (gForestBee.loaded || gForestBug.loaded) { gForestBee.unload(); gForestBug.unload(); }
    gForestTried = false;
    if (!gForestBatTried) { gForestBatTried = true; gForestBat.load(41, false); }
  } else {
    if (gForestBat.loaded) gForestBat.unload();
    gForestBatTried = false;
  }
  if (night && gForestBat.loaded) {                          // erratic: two beats of different speed
    float a = now / 3100.0f, b = now / 1300.0f;
    int x = 190 + (int)(120.0f * sinf(a) + 30.0f * sinf(b * 1.7f));
    int y = 178 + (int)(22.0f * sinf(b) + 8.0f * sinf(a * 3.0f));
    uint8_t act = cosf(a) > 0 ? PMD_WALKR : PMD_WALKL;
    if (!gForestBat.has(act)) act = PMD_IDLE;
    drawPmdActZ(gForestBat, act, x, y, now, true, false, 1, 100, 220);
  }
  if (!night && !gForestTried) { gForestTried = true; gForestBee.load(15, false); gForestBug.load(10, false); }
  if (!night && gForestBug.loaded) {
    const uint32_t P = 26000;
    uint32_t u = now % (2 * P);
    bool right = u < P;
    uint32_t tri = right ? u : 2 * P - u;
    int x = 230 + (int)(150ULL * tri / P);
    uint8_t act = right ? PMD_WALKR : PMD_WALKL;
    if (!gForestBug.has(act)) act = PMD_IDLE;
    drawPmdActZ(gForestBug, act, x, 258, now, true, false, 2, 70, 220);
  }
  if (!night && gForestBee.loaded) {
    float ph = now / 5200.0f;
    int x = 190 + (int)(130.0f * sinf(ph));
    int y = 176 + (int)(16.0f * sinf(now / 1700.0f));
    uint8_t act = cosf(ph) > 0 ? PMD_WALKR : PMD_WALKL;
    if (!gForestBee.has(act)) act = PMD_IDLE;
    drawPmdActZ(gForestBee, act, x, y, now, true, false, 1, 110, 220);
  }

  // ferns and mushrooms, to the right of the pet
  uint16_t fern = night ? C565(0x16, 0x3a, 0x28) : C565(0x4c, 0xa0, 0x58);
  static const int16_t FN[3][2] = { { 306, 266 }, { 322, 288 }, { 338, 262 } };
  for (int f = 0; f < 3; f++)
    for (int b = -2; b <= 2; b++) {
      int ex = FN[f][0] + b * 7, ey = FN[f][1] - 16 + abs(b) * 4 + (int)(sway * 0.3f);
      gfx->drawLine(FN[f][0], FN[f][1], ex, ey, fern);
      gfx->drawLine(FN[f][0] + 1, FN[f][1], ex + 1, ey, fern);
    }
  uint16_t cap = night ? C565(0x70, 0x20, 0x28) : C565(0xe0, 0x44, 0x40);
  uint16_t stem = night ? C565(0x80, 0x78, 0x70) : C565(0xf4, 0xec, 0xdc);
  static const int16_t MU[3][3] = { { 360, 298, 7 }, { 376, 304, 5 }, { 346, 306, 4 } };
  for (int m = 0; m < 3; m++) {
    int x = MU[m][0], y = MU[m][1], r = MU[m][2];
    gfx->fillRect(x - r / 3, y - 2, r * 2 / 3 + 1, r, stem);
    gfx->fillRoundRect(x - r, y - r, r * 2, r + 1, r / 2 + 1, cap);
    gfx->fillRect(x - r / 2, y - r + 2, 2, 2, stem);
    gfx->fillRect(x + r / 3, y - r + 3, 2, 2, stem);
  }

  // the two big pines last, so they stand in front of everything else
  forestPine(384, 262, 66, 44, sway * 0.7f, night);
  forestOak(440, 272, now, sway, night);
  forestBush(404, 296, 13, night);

  if (!night) {  // leaves drifting down on a slow slant
    static const uint16_t LC[3] = { C565(0x6c, 0xb8, 0x4c), C565(0xd8, 0xc0, 0x40), C565(0xd8, 0x80, 0x38) };
    for (int i = 0; i < 6; i++) {
      int x = (i * 83 + (int)(now / 55) + (int)(sinf(now / 600.0f + i * 2.0f) * 12)) % 520 - 30;
      int y = (i * 47 + (int)(now / 30)) % 270 + 36;
      gfx->fillRect(x, y, 4, 2, LC[i % 3]);
      gfx->fillRect(x + 1, y + 2, 2, 1, LC[i % 3]);
    }
  } else {       // fireflies: bob about, each pulsing on its own beat
    uint16_t glow = C565(0xd8, 0xff, 0x70);
    for (int i = 0; i < 10; i++) {
      float pulse = (sinf(now / 350.0f + i * 2.0f) + 1.0f) * 0.5f;
      if (pulse < 0.25f) continue;
      int x = 40 + (i * 97) % 400 + (int)(sinf(now / 700.0f + i) * 14);
      int y = 170 + (i * 53) % 120 + (int)(cosf(now / 900.0f + i * 1.3f) * 10);
      gfx->fillRect(x - 1, y, 5, 3, lerp565(soil, glow, (int)(pulse * 4), 16));   // halo
      gfx->fillRect(x, y - 1, 3, 5, lerp565(soil, glow, (int)(pulse * 4), 16));
      gfx->fillRect(x, y, 3, 3, lerp565(soil, glow, (int)(pulse * 16), 16));
    }
  }
}

// Snow biome, drawn as the POLAR ICE: a flat pale sheet under a wide cold sky,
// a few faceted icebergs standing on it, one open lead, soft pressure ridges and
// cracks, and a thin wind-blown snowfall. At night a full aurora: swaying
// curtains of rays, bright at the base and fading green to cyan to violet,
// mirrored faintly in the ice. Deliberately sparse. Critters: a PIPLUP waddling
// slowly.
// Keep the lower left bare (poops land there, see drawPoops) and everything below
// the sun and moon.

// scanline ellipse (the emulator's GFX has no fillEllipse, and 1 px rows are cheap here)
static void snowEll(int cx, int cy, int rx, int ry, uint16_t c) {
  for (int dy = -ry; dy <= ry; dy++) {
    int w = (int)(rx * sqrtf(1.0f - (float)(dy * dy) / (float)(ry * ry)));
    if (w > 0) gfx->fillRect(cx - w, cy + dy, 2 * w, 1, c);
  }
}

// An iceberg: a fan of seven facets around a centre point, dark on the left to
// bright on the lit right, a darker waterline band and a turquoise glow where it
// meets the ice. 'haze' (0..8) fades it toward the sky for the distant ones.
static void iceberg(int cx, int baseY, int w, int h, int haze, uint16_t sky, uint16_t soil, bool night) {
  static const int8_t P[8][2] = {                              // x, y as percent of w, h (y up)
    { -50, 0 }, { -34, 50 }, { -12, 68 }, { 8, 100 }, { 30, 62 }, { 50, 0 }, { 0, 0 }, { -5, 25 } };
  uint16_t tone[4];
  if (night) { tone[0] = C565(0x20, 0x30, 0x58); tone[1] = C565(0x30, 0x44, 0x74); tone[2] = C565(0x44, 0x5c, 0x90); tone[3] = C565(0x64, 0x80, 0xb4); }
  else       { tone[0] = C565(0x8c, 0xb0, 0xd4); tone[1] = C565(0xb4, 0xd0, 0xe8); tone[2] = C565(0xd8, 0xea, 0xf6); tone[3] = C565(0xff, 0xff, 0xff); }
  for (int i = 0; i < 4; i++) tone[i] = lerp565(tone[i], sky, haze, 10);
  auto X = [&](int i) { return cx + P[i][0] * w / 100; };
  auto Y = [&](int i) { return baseY - P[i][1] * h / 100; };
  static const uint8_t FACE[7][3] = { { 7, 0, 1 }, { 7, 1, 2 }, { 7, 2, 3 }, { 7, 3, 4 }, { 7, 4, 5 }, { 7, 5, 6 }, { 7, 6, 0 } };
  static const uint8_t TONE[7] = { 0, 1, 2, 3, 2, 1, 0 };
  snowEll(cx, baseY + 2, w * 55 / 100, 4, lerp565(soil, night ? C565(0x30, 0x60, 0x90) : C565(0x70, 0xc8, 0xe0), 1, 3 + haze / 2));   // glow in the ice
  for (int f = 0; f < 7; f++)
    gfx->fillTriangle(X(FACE[f][0]), Y(FACE[f][0]), X(FACE[f][1]), Y(FACE[f][1]), X(FACE[f][2]), Y(FACE[f][2]), tone[TONE[f]]);
  gfx->fillRect(cx - w / 2, baseY - 2, w, 3, lerp565(tone[0], night ? C565(0x10, 0x20, 0x50) : C565(0x40, 0x78, 0xb0), 1, 2));   // waterline band
}

// Aurora: swaying curtains of vertical rays. Each column has its own base height,
// ray length and brightness, all moving; rays are brightest at the base, fade
// upward, and shift green -> cyan -> violet. Two layers at different phases give
// depth. Kept clear of the moon by dimming near it. Returns nothing; also tints
// the ice faintly through 'glowAt' so the sky seems to light the ground.
static void drawAurora(uint32_t now, uint16_t top, uint16_t bot, int moonX, int moonY) {
  float t = now / 1000.0f;
  for (int layer = 0; layer < 2; layer++)
    for (int x = 12; x < 454; x += 4) {
      float ph = layer * 1.9f;
      int base = 118 + layer * 14 + (int)(20.0f * sinf(x / 71.0f + t * 0.35f + ph) + 9.0f * sinf(x / 23.0f - t * 0.9f + ph));
      int len = 34 + (int)(24.0f * sinf(x / 43.0f + t * 0.5f + ph) + 12.0f * sinf(x / 15.0f + t * 1.3f));
      float br = 0.55f + 0.45f * sinf(x / 19.0f + t * 1.1f + ph * 2.0f);          // flicker along the curtain
      int dx = x - moonX, dy = base - len / 2 - moonY;
      float d2 = (float)(dx * dx + dy * dy);
      if (d2 < 3600.0f) continue;                                                    // inside 60 px of the moon: leave it alone
      if (d2 < 10000.0f) br *= (d2 - 3600.0f) / 6400.0f;                             // fade in out to 100 px
      if (len < 8 || br < 0.12f) continue;
      for (int j = 0; j < len; j += 6) {
        float f = (float)j / len;                                                    // 0 at the base, 1 at the tip
        int a = (int)(br * (1.0f - f) * (1.0f - f * 0.3f) * 20.0f) + 1;              // brighter at the base
        uint16_t c = f < 0.5f ? lerp565(C565(0x40, 0xff, 0x98), C565(0x40, 0xd8, 0xff), (int)(f * 20), 10)
                              : lerp565(C565(0x40, 0xd8, 0xff), C565(0xb0, 0x60, 0xff), (int)((f - 0.5f) * 20), 10);
        int y = base - j - 6;
        if (y < 18) break;
        gfx->fillRect(x, y, 4, 6, lerp565(lerp565(top, bot, y, HORIZON), c, a, 28));
      }
    }
}

// small walker (PIPLUP, or SEEL without the Sinnoh pack). The sprite is resident
// only while the biome is on screen (~110 KB of PSRAM).
static PmdMon gSnowMon;
static int16_t gSnowMonDex = 0;

static void drawSnow(uint32_t now, bool night, int h, uint16_t top, uint16_t bot, uint16_t soil) {
  auto skyAt = [&](int y) { return lerp565(top, bot, y < 0 ? 0 : y, HORIZON); };
  const int B = HORIZON + 2;
  uint16_t sW = night ? C565(0x98, 0xaa, 0xd0) : C565(0xf6, 0xfb, 0xff);
  uint16_t haze = skyAt(HORIZON - 30);

  if (night) drawAurora(now, top, bot, 360, 122);

  // distant icebergs on the horizon, hazed toward the sky
  iceberg(92, B, 120, 62, 3, haze, soil, night);
  iceberg(300, B, 80, 40, 4, haze, soil, night);
  gfx->fillRect(0, B - 1, 466, 3, lerp565(soil, haze, 1, 3));            // soft horizon line

  // the ice sheet: faint aurora glow in it at night, soft ridges, cracks, one open lead
  if (night) {
    float t = now / 1000.0f;
    for (int x = 0; x < 466; x += 8) {
      int a = 1 + (int)((sinf(x / 40.0f + t * 0.5f) + 1.0f) * 2.5f);
      gfx->fillRect(x, B + 2, 8, 22, lerp565(soil, C565(0x40, 0xe0, 0x98), a, 40));
    }
  }
  uint16_t shade = night ? C565(0x30, 0x40, 0x70) : C565(0xc0, 0xd4, 0xea);
  uint16_t lite = night ? C565(0x78, 0x8c, 0xb8) : C565(0xff, 0xff, 0xff);
  snowEll(240, 256, 84, 4, shade);                                      // two long, low pressure ridges
  snowEll(244, 254, 80, 3, lite);
  snowEll(150, 284, 60, 3, shade);
  snowEll(153, 283, 56, 2, lite);
  uint16_t crack = night ? C565(0x28, 0x38, 0x68) : C565(0x88, 0xa8, 0xd0);
  static const int16_t CK[2][6][2] = { { { 296, 246 }, { 312, 258 }, { 306, 270 }, { 330, 282 }, { 326, 296 }, { -1, 0 } },
                                       { { 100, 248 }, { 118, 256 }, { 112, 266 }, { -1, 0 } } };
  for (int c = 0; c < 2; c++)
    for (int i = 0; CK[c][i + 1][0] >= 0; i++)
      gfx->drawLine(CK[c][i][0], CK[c][i][1], CK[c][i + 1][0], CK[c][i + 1][1], crack);
  uint16_t water = night ? C565(0x10, 0x20, 0x4c) : C565(0x3c, 0x6c, 0x9c);   // the open lead, ice-rimmed
  snowEll(398, 272, 62, 6, night ? C565(0x70, 0x84, 0xb0) : C565(0xe8, 0xf2, 0xfa));
  snowEll(398, 272, 56, 4, water);
  snowEll(404, 271, 28, 1, lerp565(water, sW, 1, 3));                    // sky reflected in it
  iceberg(418, 276, 56, 42, 1, haze, soil, night);                       // one nearer berg beside it

  // sparkles on the ice: a few fixed spots, each twinkling on its own beat
  for (int i = 0; i < 8; i++) {
    int x = 130 + volNoise(i, 23) % 320, y = 244 + volNoise(i, 24) % 54;
    if (x < 200 && y > 262) continue;                        // poops land bottom left
    if ((now / 260 + i * 3) % 8 != 0) continue;
    gfx->fillRect(x, y, 2, 2, sW);
    gfx->fillRect(x - 2, y, 6, 1, lerp565(soil, sW, 1, 2));
    gfx->fillRect(x, y - 2, 1, 6, lerp565(soil, sW, 1, 2));
  }

  // the walker: a PIPLUP waddling slowly behind the pet at any hour (SEEL
  // instead if the Sinnoh pack is not on the card, so it is not left empty)
  if (!gSnowMonDex) {
    gSnowMonDex = 393;
    if (!gSnowMon.load(393, false)) { gSnowMonDex = 86; gSnowMon.load(86, false); }
  }
  if (gSnowMon.loaded) {
    const uint32_t P = 30000;
    uint32_t u = now % (2 * P);
    bool right = u < P;
    uint32_t tri = right ? u : 2 * P - u;
    int x = 250 + (int)(80ULL * tri / P);
    uint8_t act = right ? PMD_WALKR : PMD_WALKL;
    if (!gSnowMon.has(act)) act = PMD_IDLE;
    drawPmdActZ(gSnowMon, act, x, 262, now, true, false, 2, 70, 220);
  }

  // heavy snowfall in three depths, blown sideways by the wind: many small far
  // flakes, fewer big near ones, each with its own speed and a little wobble
  for (int d = 0; d < 3; d++) {
    int n = 46 - d * 12, sz = 2 + d, drift = 22 - d * 5, fall = 60 + d * 25;
    for (int i = 0; i < n; i++) {
      int x = (i * 71 + d * 37 + 466 + (int)(now / drift) + (int)(sinf(now / 700.0f + i) * 5.0f)) % 466;
      int y = (i * 53 + d * 29 + (int)(now / (38 - d * 9 - i % 3 * 3))) % (HORIZON + fall) - 10;
      if (night) { gfx->fillRect(x, y, sz, sz, d == 0 ? lerp565(skyAt(y), sW, 2, 3) : sW); continue; }
      uint16_t tint = C565(0xa8, 0xc4, 0xe4);                // by day white-on-pale is invisible: tint, plus a shadow
      if (d == 0) { gfx->fillRect(x, y, sz, sz, lerp565(skyAt(y), tint, 2, 3)); continue; }
      gfx->fillRect(x + 1, y + 1, sz, sz, tint);
      gfx->fillRect(x, y, sz, sz, C565(0xff, 0xff, 0xff));
    }
  }
}

// Meadow biome: an open flower meadow of tall grass in the wind. Layered rolling
// hills behind; in front, seven rows of long curved blades whose tips sway in a
// wave that travels across the field (brighter where it crests, stronger in
// gusts), with wildflowers standing above the grass and seed fluff drifting.
// Day: a small BUTTERFREE overhead and a RATTATA scurrying through the grass;
// night: fireflies and a VENOMOTH, everything darker. Kept calm. The lower left
// stays short and bare (poops land there, see drawPoops), the sun and moon clear.

// small residents: a flyer (BUTTERFREE by day, VENOMOTH at night) and a RATTATA
// by day, each loaded only while wanted and freed when the biome changes.
static PmdMon gMeadowFly, gMeadowWalk;
static int16_t gMeadowFlyDex = 0;
static bool gMeadowWalkTried = false;

static void drawMeadow(uint32_t now, bool night, int h, uint16_t top, uint16_t bot, uint16_t soil) {
  auto skyAt = [&](int y) { return lerp565(top, bot, y < 0 ? 0 : y, HORIZON); };
  const int B = HORIZON + 2;
  float gust = 1.0f + 0.6f * sinf(now / 3300.0f);             // 0.4..1.6: the wind comes and goes

  // layered hills: pale and hazy far away, richer green near, tiny bushes on the middle one
  uint16_t farH = lerp565(night ? C565(0x18, 0x34, 0x34) : C565(0x6c, 0xaa, 0x8c), skyAt(HORIZON - 30), 1, 3);
  uint16_t midH = night ? C565(0x14, 0x38, 0x2a) : C565(0x4c, 0x98, 0x58);
  snowEll(70, B, 150, 26, farH);
  snowEll(330, B, 170, 22, farH);
  snowEll(455, B, 100, 30, farH);
  snowEll(190, B + 2, 165, 18, midH);
  snowEll(425, B + 2, 125, 20, midH);
  forestBush(150, B - 14, 9, night);
  forestBush(322, B - 12, 8, night);
  forestBush(262, B - 8, 6, night);

  // residents: the flyer by day/night (the rattata is drawn mid-grass below)
  int16_t wantFly = night ? 49 : 12;
  if (gMeadowFlyDex != wantFly) { gMeadowFly.unload(); gMeadowFlyDex = wantFly; gMeadowFly.load(wantFly, false); }
  if (gMeadowFly.loaded) {
    float ph = now / 6200.0f;
    int x = 200 + (int)(120.0f * sinf(ph)), y = 188 + (int)(14.0f * sinf(now / 1500.0f));
    uint8_t act = cosf(ph) > 0 ? PMD_WALKR : PMD_WALKL;
    if (!gMeadowFly.has(act)) act = PMD_IDLE;
    drawPmdActZ(gMeadowFly, act, x, y, now, true, false, 1, 110, 220);
  }
  if (night) { if (gMeadowWalk.loaded) gMeadowWalk.unload(); gMeadowWalkTried = false; }
  else if (!gMeadowWalkTried) { gMeadowWalkTried = true; gMeadowWalk.load(19, false); }

  // grass tones, dark to bright, and the flower palette (day / night)
  uint16_t gT[4];
  if (night) { gT[0] = C565(0x0e, 0x24, 0x1a); gT[1] = C565(0x18, 0x38, 0x28); gT[2] = C565(0x26, 0x50, 0x36); gT[3] = C565(0x5a, 0x7c, 0x5a); }
  else       { gT[0] = C565(0x34, 0x7c, 0x3c); gT[1] = C565(0x4c, 0x9c, 0x46); gT[2] = C565(0x70, 0xbc, 0x54); gT[3] = C565(0xdc, 0xf2, 0x8c); }
  static const uint16_t FC[2][4] = {
    { C565(0xff, 0xff, 0xff), C565(0xe8, 0x40, 0x3c), C565(0x58, 0x88, 0xf0), C565(0xff, 0xd8, 0x3c) },
    { C565(0xa0, 0xa8, 0xc0), C565(0x80, 0x34, 0x40), C565(0x34, 0x4c, 0x90), C565(0xa0, 0x90, 0x40) } };
  uint16_t lav = night ? C565(0x58, 0x40, 0x80) : C565(0xa8, 0x70, 0xe0);

  // seven rows of grass, back to front, each with the flowers that stand in it
  for (int r = 0; r < 7; r++) {
    int y0 = 238 + r * 11, len = 10 + r * 4, sp = 9 + r / 2;
    float amp = 2.0f + r * 0.8f;
    gfx->fillRect(0, y0 - 2, 466, 8, lerp565(soil, gT[0], 1, 3));        // shadowed root band under the blades
    if (r == 3 && gMeadowWalk.loaded && !night) {                         // the rattata runs through the middle of the grass
      const uint32_t P = 22000;
      uint32_t u = now % (2 * P);
      bool right = u < P;
      uint32_t tri = right ? u : 2 * P - u;
      int rx = 236 + (int)(90ULL * tri / P);
      uint8_t act = right ? PMD_WALKR : PMD_WALKL;
      if (!gMeadowWalk.has(act)) act = PMD_IDLE;
      drawPmdActZ(gMeadowWalk, act, rx, 262, now, true, false, 2, 70, 220);
    }
    for (int i = -1; i * sp < 480; i++) {
      int x = i * sp + volNoise(i + r * 17, 45) % sp;
      if (x < 170 && y0 > 262) continue;                                  // keep the poop corner short and bare
      float wv = sinf(now / 560.0f + x / 48.0f + r * 0.5f);              // the travelling wave
      int off = (int)(wv * amp * gust) + volNoise(i + r * 7, 46) % 5 - 2;
      int bl = len - volNoise(i + r * 11, 47) % (len / 3 + 1);
      int mx = x + off * 2 / 5, my = y0 - bl * 55 / 100, tx = x + off, ty = y0 - bl;
      uint16_t c = gT[volNoise(i + r * 5, 48) % 3];
      uint16_t tip = (wv * gust > 0.8f) ? gT[3] : lerp565(c, gT[3], 1, 4); // crests glint
      gfx->drawLine(x, y0 + 4, mx, my, c);
      gfx->drawLine(mx, my, tx, ty, tip);
      if (r >= 3) { gfx->drawLine(x + 1, y0 + 4, mx + 1, my, c); gfx->drawLine(mx + 1, my, tx + 1, ty, tip); }
    }
    for (int f = 0; f < 44; f++) {                                       // wildflowers rooted in this row
      int fy = 240 + volNoise(f, 42) % 66;
      if (fy < y0 || fy >= y0 + 11) continue;
      int fx = 14 + volNoise(f, 43) % 440;
      if (fx < 170 && fy > 262) continue;
      float wv = sinf(now / 560.0f + fx / 48.0f + r * 0.5f);
      int sw = (int)(wv * (amp + 1.0f) * gust), fl = len + 8 + volNoise(f, 49) % 8;
      int hx = fx + sw, hy = fy - fl, kind = volNoise(f, 44) % 6;
      gfx->drawLine(fx, fy + 2, fx + sw / 2, fy - fl / 2, gT[1]);
      gfx->drawLine(fx + sw / 2, fy - fl / 2, hx, hy, gT[1]);
      if (kind == 5) {                                                    // lavender: a tall violet spike
        gfx->fillRect(hx - 1, hy - 7, 3, 9, lav);
        gfx->fillRect(hx - 2, hy - 4, 5, 2, lav);
      } else {
        uint16_t fc = FC[night][kind % 4];
        if (kind == 1) { gfx->fillRect(hx - 3, hy - 2, 7, 5, fc); gfx->fillRect(hx - 1, hy - 1, 3, 3, night ? C565(0x20, 0x10, 0x14) : C565(0x30, 0x20, 0x20)); }   // poppy
        else if (kind == 3) { gfx->fillRect(hx - 2, hy - 2, 5, 5, fc); gfx->fillRect(hx - 1, hy - 2, 2, 1, C565(0xff, 0xf4, 0xa0)); }                              // buttercup
        else { gfx->fillRect(hx - 3, hy - 1, 7, 3, fc); gfx->fillRect(hx - 1, hy - 3, 3, 7, fc); gfx->fillRect(hx - 1, hy - 1, 3, 3, night ? C565(0x80, 0x70, 0x30) : C565(0xff, 0xc0, 0x20)); }   // daisy / cornflower
      }
    }
  }

  if (!night) {  // seed fluff and pollen carried along on the wind
    for (int i = 0; i < 10; i++) {
      int x = (i * 53 + (int)(now / 14) + (int)(sinf(now / 600.0f + i) * 6.0f)) % 520 - 30;
      int y = 190 + (i * 11) % 90 + (int)(sinf(now / 450.0f + i * 1.7f) * 5.0f);
      gfx->fillRect(x, y, 2, 2, C565(0xff, 0xf6, 0xd0));
      gfx->fillRect(x + 2, y - 1, 1, 1, C565(0xff, 0xff, 0xff));
    }
  } else {       // fireflies: bob about, each pulsing on its own beat
    uint16_t glow = C565(0xd8, 0xff, 0x70);
    for (int i = 0; i < 10; i++) {
      float pulse = (sinf(now / 350.0f + i * 2.0f) + 1.0f) * 0.5f;
      if (pulse < 0.25f) continue;
      int x = 40 + (i * 97) % 400 + (int)(sinf(now / 700.0f + i) * 14);
      int y = 200 + (i * 53) % 100 + (int)(cosf(now / 900.0f + i * 1.3f) * 10);
      gfx->fillRect(x - 1, y, 5, 3, lerp565(soil, glow, (int)(pulse * 4), 16));
      gfx->fillRect(x, y - 1, 3, 5, lerp565(soil, glow, (int)(pulse * 4), 16));
      gfx->fillRect(x, y, 3, 3, lerp565(soil, glow, (int)(pulse * 16), 16));
    }
  }
}

// Mountain biome: high alpine country. Back to front: a hazy range, a mid range,
// one big near peak on the left (all faceted fans with snow caps and ragged snow
// hems, lit from the right), drifting fog banks, a rocky cliff on the right with
// a waterfall into a misty pool, one small pine, boulders and scree. Day: a
// FEAROW soaring and a GEODUDE trundling behind the pet; night: a GOLBAT and a
// CUBONE. The peaks stay below the sun and moon; the lower left is bare (poops
// land there, see drawPoops).

// A peak: a fan of eight facets around a centre point, dark on the left to bright
// on the lit right, then a snow cap (shaded left, lit right) with a ragged hem.
// 'haze' (0..10) fades it toward the sky for the far ones; snowPct is how far down
// the cap reaches.
static void mtnPeak(int cx, int baseY, int w, int H, int seed, int haze, uint16_t sky, int snowPct, bool night) {
  static const int8_t V[8][2] = { { -100, 0 }, { -52, 46 }, { -26, 70 }, { 0, 100 }, { 24, 72 }, { 50, 44 }, { 100, 0 }, { 12, 0 } };
  uint16_t tone[4], sW, sS;
  if (night) { tone[0] = C565(0x14, 0x18, 0x2c); tone[1] = C565(0x1e, 0x24, 0x40); tone[2] = C565(0x2c, 0x34, 0x54); tone[3] = C565(0x40, 0x4a, 0x70); sW = C565(0xa0, 0xb0, 0xd8); sS = C565(0x5c, 0x6c, 0x9c); }
  else       { tone[0] = C565(0x4a, 0x4e, 0x6a); tone[1] = C565(0x6a, 0x6e, 0x86); tone[2] = C565(0x8a, 0x8e, 0xa4); tone[3] = C565(0xb4, 0xb6, 0xc8); sW = C565(0xf8, 0xfc, 0xff); sS = C565(0xc0, 0xd0, 0xea); }
  for (int i = 0; i < 4; i++) tone[i] = lerp565(tone[i], sky, haze, 10);
  sW = lerp565(sW, sky, haze, 12); sS = lerp565(sS, sky, haze, 12);
  int px[8], py[8];
  for (int i = 0; i < 8; i++) {
    int jx = volNoise(i, seed) % 9 - 4, jy = (i == 0 || i == 6 || i == 7) ? 0 : volNoise(i + 9, seed) % 7 - 3;
    px[i] = cx + (V[i][0] + jx) * w / 100;
    py[i] = baseY - (V[i][1] + jy) * H / 100;
  }
  int ccx = cx, ccy = baseY - 34 * H / 100;
  static const uint8_t TN[8] = { 0, 1, 2, 3, 2, 1, 0, 0 };         // tone of the facet starting at vertex i
  for (int i = 0; i < 8; i++) {
    int j = (i + 1) & 7;
    gfx->fillTriangle(ccx, ccy, px[i], py[i], px[j], py[j], tone[TN[i]]);
  }
  // snow cap, a fraction of the way down each ridge from the summit
  auto lx = [&](int a, int b) { return px[3] + (px[a] - px[3]) * snowPct / 100; };
  auto ly = [&](int a, int b) { return py[3] + (py[a] - py[3]) * snowPct / 100; };
  int sx[5] = { lx(1, 0), lx(2, 0), px[3], lx(4, 0), lx(5, 0) };    // lower edge of the cap, left to right
  int sy[5] = { ly(1, 0), ly(2, 0), py[3] + (baseY - py[3]) * snowPct / 160, ly(4, 0), ly(5, 0) };
  gfx->fillTriangle(px[3], py[3], sx[0], sy[0], sx[1], sy[1], sS);
  gfx->fillTriangle(px[3], py[3], sx[1], sy[1], sx[2], sy[2], sS);
  gfx->fillTriangle(px[3], py[3], sx[2], sy[2], sx[3], sy[3], sW);
  gfx->fillTriangle(px[3], py[3], sx[3], sy[3], sx[4], sy[4], sW);
  for (int k = 0; k < 4; k++)                                        // ragged hem: teeth hanging off the lower edge
    for (int t = 0; t < 3; t++) {
      int ax = sx[k] + (sx[k + 1] - sx[k]) * t / 3, ay = sy[k] + (sy[k + 1] - sy[k]) * t / 3;
      int bx = sx[k] + (sx[k + 1] - sx[k]) * (t + 1) / 3, by = sy[k] + (sy[k + 1] - sy[k]) * (t + 1) / 3;
      gfx->fillTriangle(ax, ay, bx, by, (ax + bx) / 2, (ay + by) / 2 + 3 + volNoise(k * 3 + t, seed + 3) % 6, k < 2 ? sS : sW);
    }
}

// A grey boulder with a lit upper right, shaded lower left, and a tuft on top.
static void mtnBoulder(int cx, int cy, int r, int seed, bool night) {
  uint16_t t[4];
  if (night) { t[0] = C565(0x18, 0x1c, 0x2c); t[1] = C565(0x28, 0x2e, 0x44); t[2] = C565(0x3a, 0x42, 0x5c); t[3] = C565(0x50, 0x5a, 0x78); }
  else       { t[0] = C565(0x5c, 0x58, 0x5c); t[1] = C565(0x7c, 0x78, 0x78); t[2] = C565(0x9c, 0x96, 0x92); t[3] = C565(0xc0, 0xb8, 0xae); }
  const int N = 8;
  int vx[N + 1], vy[N + 1];
  for (int i = 0; i < N; i++) {
    float an = i * 6.2832f / N;
    int rr = r * (80 + volNoise(i, seed) % 26) / 100;
    vx[i] = cx + (int)(cosf(an) * rr * 1.25f);
    vy[i] = cy + (int)(sinf(an) * rr * 0.8f);
  }
  vx[N] = vx[0]; vy[N] = vy[0];
  for (int i = 0; i < N; i++) {
    float an = (i + 0.5f) * 6.2832f / N, lit = cosf(an) * 0.6f - sinf(an) * 0.8f;
    gfx->fillTriangle(cx, cy - r / 6, vx[i], vy[i], vx[i + 1], vy[i + 1], lit > 0.75f ? t[3] : (lit > 0.2f ? t[2] : (lit > -0.4f ? t[1] : t[0])));
  }
  uint16_t g = night ? C565(0x1c, 0x3a, 0x2c) : C565(0x58, 0x9c, 0x4c);                // moss on top
  gfx->fillRect(cx - r / 3, cy - r * 4 / 5, r * 2 / 3, 2, g);
  gfx->fillRect(cx - r / 4, cy - r * 4 / 5 - 2, r / 2, 2, g);
}

static PmdMon gMtnFly, gMtnWalk;
static int16_t gMtnDay = -1;   // which set is loaded: 1 day, 0 night, -1 none

static void drawMountain(uint32_t now, bool night, int h, uint16_t top, uint16_t bot, uint16_t soil) {
  auto skyAt = [&](int y) { return lerp565(top, bot, y < 0 ? 0 : y, HORIZON); };
  const int B = HORIZON + 2;
  float sway = sinf(now / 1500.0f) * 3.0f;
  uint16_t sW = night ? C565(0xa0, 0xb0, 0xd8) : C565(0xf8, 0xfc, 0xff);

  // three ranges, back to front: hazy and low, mid, then the big near peak on the left
  uint16_t hz = skyAt(HORIZON - 50);
  for (int i = 0; i < 6; i++)
    mtnPeak(10 + i * 88, B, 56 + volNoise(i, 61) % 30, 46 + volNoise(i, 62) % 34, 61 + i, 7, hz, 42, night);
  mtnPeak(60, B, 110, 78, 71, 4, hz, 40, night);
  mtnPeak(300, B, 90, 52, 72, 4, hz, 44, night);                 // below the sun and moon
  mtnPeak(430, B, 80, 48, 73, 4, hz, 44, night);
  mtnPeak(172, B, 124, 118, 81, 0, hz, 44, night);                // the big one, lit from the right

  // fog banks drifting across the ranges
  uint16_t fog = lerp565(skyAt(HORIZON - 20), C565(0xff, 0xff, 0xff), 1, night ? 9 : 4);
  for (int k = 0; k < 3; k++) {
    int x = (int)((k * 190 + now / 90) % 640) - 150;
    snowEll(x, HORIZON - 18 + k * 9, 100 + k * 14, 4, fog);
    snowEll(x + 30, HORIZON - 21 + k * 9, 60, 3, fog);
  }

  // the cliff on the right: ragged-edged strata, shaded left edge, lit right side, grass on top
  uint16_t rc[4];
  if (night) { rc[0] = C565(0x14, 0x18, 0x28); rc[1] = C565(0x20, 0x26, 0x3c); rc[2] = C565(0x2e, 0x36, 0x50); rc[3] = C565(0x42, 0x4c, 0x6c); }
  else       { rc[0] = C565(0x4c, 0x44, 0x48); rc[1] = C565(0x6c, 0x62, 0x60); rc[2] = C565(0x88, 0x7c, 0x74); rc[3] = C565(0xa8, 0x98, 0x88); }
  const int CT = 178, CB = 266;                                     // cliff top and foot
  for (int y = CT; y < CB; y += 2) {
    int xl = 376 + volNoise(y / 4, 63) % 9 - (y - CT) / 14;          // ragged, flaring out toward the foot
    int band = (y / 12 + volNoise(y / 12, 64) % 2) % 3;               // strata
    gfx->fillRect(xl, y, 12, 2, rc[0]);
    gfx->fillRect(xl + 12, y, 466 - xl - 12, 2, rc[band == 2 ? 2 : 1]);
    gfx->fillRect(430, y, 40, 2, rc[band == 0 ? 2 : 3]);             // the lit side
    if (volNoise(y, 65) < 50) gfx->fillRect(xl + 14 + volNoise(y, 66) % 40, y, 3, 2, rc[0]);   // cracks and pits
  }
  uint16_t gTop = night ? C565(0x1c, 0x3c, 0x2a) : C565(0x58, 0xa0, 0x4c);
  uint16_t gTopL = night ? C565(0x2a, 0x54, 0x38) : C565(0x86, 0xcc, 0x58);
  gfx->fillRect(372, CT - 5, 100, 6, gTop);
  gfx->fillRect(420, CT - 5, 50, 3, gTopL);
  for (int x = 374; x < 466; x += 6)                                 // grass hanging over the edge
    gfx->fillTriangle(x, CT, x + 6, CT, x + 3, CT + 4 + volNoise(x, 67) % 5, gTop);

  // the waterfall: a pale ribbon from a notch in the lip to a misty pool, with bright
  // streaks racing down it and spray rising at the foot
  const int WX = 414;
  uint16_t wt = night ? C565(0x70, 0x90, 0xc8) : C565(0xb8, 0xdc, 0xf4);
  gfx->fillRect(WX - 5, CT - 3, 10, 6, lerp565(rc[0], wt, 1, 2));    // the notch
  for (int y = CT + 2; y < CB + 6; y += 2) {
    int wob = (int)(sinf(y / 14.0f + now / 500.0f) * 1.0f);
    gfx->fillRect(WX - 4 + wob, y, 8, 2, wt);
    gfx->fillRect(WX + 2 + wob, y, 2, 2, lerp565(wt, C565(0x30, 0x58, 0x88), 1, 4));   // shaded edge
  }
  int wlen = CB - CT;
  for (int k = 0; k < 5; k++) {
    int yy = CT + 4 + (int)((now / 9 + k * 37) % wlen);
    gfx->fillRect(WX - 3 + (k * 3) % 5, yy, 2, 8, C565(0xff, 0xff, 0xff));
  }
  snowEll(WX + 4, 270, 46, 8, night ? C565(0x3a, 0x4a, 0x70) : C565(0x78, 0x9c, 0xc0));            // pool rim
  snowEll(WX + 4, 270, 42, 6, night ? C565(0x1a, 0x2c, 0x58) : C565(0x4c, 0x80, 0xb4));            // water
  for (int k = 0; k < 3; k++) {                                                                      // ripples spreading out from the splash
    int r = (int)((now / 40 + k * 14) % 42);
    gfx->fillRect(WX + 4 - r, 270, 1, 1, lerp565(C565(0x4c, 0x80, 0xb4), sW, 2, 3));
    gfx->fillRect(WX + 4 + r, 270, 1, 1, lerp565(C565(0x4c, 0x80, 0xb4), sW, 2, 3));
  }
  for (int k = 0; k < 6; k++) {                                                                      // spray: puffs rising and thinning
    int life = (int)((now / 26 + k * 40) % 120);
    int px = WX + (int)(sinf(k * 2.1f + now / 400.0f) * (8 + life / 8)), py = 266 - life / 3;
    gfx->fillCircle(px, py, 3 + life / 24, lerp565(skyAt(py), C565(0xff, 0xff, 0xff), 8 - life / 18, 14));
  }

  // an alpine pine at the cliff foot, boulders around it; tufts and scree on the ground
  forestPine(380, 270, 52, 34, sway * 0.6f, night);
  mtnBoulder(352, 292, 12, 1, night);
  mtnBoulder(300, 300, 10, 2, night);
  mtnBoulder(460, 296, 11, 3, night);
  uint16_t gD = night ? C565(0x14, 0x30, 0x24) : C565(0x4c, 0x86, 0x44);
  for (int i = 0; i < 16; i++) {
    int x = 190 + volNoise(i, 68) % 220, y = 250 + volNoise(i, 69) % 50;
    if (x > 372 && y < 270) continue;
    int sw = (int)(sinf(now / 600.0f + x / 40.0f) * 1.5f);
    gfx->drawLine(x, y, x - 3 + sw, y - 6, gD);
    gfx->drawLine(x + 1, y, x + 1 + sw, y - 8, gD);
    gfx->drawLine(x + 2, y, x + 5 + sw, y - 5, gD);
  }
  for (int i = 0; i < 26; i++) {                                    // scree: scattered pebbles
    int x = 140 + volNoise(i, 70) % 320, y = 240 + volNoise(i, 71) % 62;
    if ((x < 200 && y > 262) || (x > 366 && y < 274)) continue;
    gfx->fillRect(x, y, 2 + i % 2, 2, night ? C565(0x2a, 0x30, 0x48) : (i & 1 ? C565(0x84, 0x7c, 0x78) : C565(0xb8, 0xae, 0xa0)));
  }
  static const int16_t EW[5][2] = { { 268, 262 }, { 318, 278 }, { 232, 296 }, { 340, 258 }, { 280, 292 } };   // edelweiss
  for (int i = 0; i < 5; i++) {
    int x = EW[i][0], y = EW[i][1];
    gfx->drawLine(x, y + 2, x, y - 4, gD);
    gfx->fillRect(x - 2, y - 6, 5, 3, night ? C565(0x90, 0xa0, 0xc0) : C565(0xff, 0xff, 0xf0));
    gfx->fillRect(x, y - 5, 1, 1, C565(0xe0, 0xc0, 0x40));
  }

  // residents: FEAROW soars by day / GOLBAT at night, a GEODUDE or CUBONE trundles behind the pet
  int16_t day = night ? 0 : 1;
  if (gMtnDay != day) {
    gMtnFly.unload(); gMtnWalk.unload(); gMtnDay = day;
    gMtnFly.load(day ? 22 : 42, false);
    gMtnWalk.load(day ? 74 : 104, false);
  }
  if (gMtnFly.loaded) {                                            // a long slow glide, turning at each end, clear of the moon
    const uint32_t P = 20000;
    uint32_t u = now % (2 * P);
    bool right = u < P;
    uint32_t tri = right ? u : 2 * P - u;
    int x = 60 + (int)(250ULL * tri / P), y = 168 + (int)(sinf(now / 1400.0f) * 8.0f);
    uint8_t act = right ? PMD_WALKR : PMD_WALKL;
    if (!gMtnFly.has(act)) act = PMD_IDLE;
    drawPmdActZ(gMtnFly, act, x, y, now, true, false, 1, 100, 220);
  }
  if (gMtnWalk.loaded) {
    const uint32_t P = 26000;
    uint32_t u = now % (2 * P);
    bool right = u < P;
    uint32_t tri = right ? u : 2 * P - u;
    int x = 240 + (int)(80ULL * tri / P);
    uint8_t act = right ? PMD_WALKR : PMD_WALKL;
    if (!gMtnWalk.has(act)) act = PMD_IDLE;
    drawPmdActZ(gMtnWalk, act, x, 262, now, true, false, 2, 70, 220);
  }
}

// Graveyard biome for ghost types: always dusky, never cheerful. Back to front:
// bare gnarled trees on the horizon, a haunted house with flickering windows on a
// far hill, drifting fog, an iron fence, weathered gravestones (round, cross,
// obelisk, slab) with moss and carved lines, scattered bones, more fog, and a few
// will-o'-wisps. A small GASTLY (HAUNTER at night) drifts about; at night two bats
// cross the sky. The lower left is bare (poops land there, see
// drawPoops), and the sun and moon stay clear.

// One gravestone, lit cold from the upper right: a stone body per 'kind', a lit
// right edge, a shadowed left, moss at the foot, a hairline crack, carved lines.
// kind: 0 rounded, 1 cross, 2 obelisk, 3 slab (leaning by 'lean' px).
static void graveStone(int cx, int footY, int kind, int w, int h, int lean, int seed, bool night) {
  uint16_t stL = night ? C565(0x5c, 0x64, 0x88) : C565(0xa8, 0xa2, 0xb8);
  uint16_t stM = night ? C565(0x40, 0x48, 0x68) : C565(0x84, 0x7e, 0x98);
  uint16_t stD = night ? C565(0x26, 0x2c, 0x48) : C565(0x5a, 0x56, 0x6c);
  uint16_t moss = night ? C565(0x1e, 0x3a, 0x34) : C565(0x5c, 0x8c, 0x58);
  uint16_t earth = night ? C565(0x1c, 0x1a, 0x2a) : C565(0x44, 0x40, 0x52);
  snowEll(cx, footY + 1, w * 70 / 100, 4, earth);                              // the mound it stands in
  int x0 = cx - w / 2, top = footY - h;
  if (kind == 0) {                                                            // rounded headstone
    gfx->fillRect(x0, top + w / 2, w, h - w / 2, stM);
    gfx->fillCircle(cx, top + w / 2, w / 2, stM);
    gfx->fillRect(x0 + w - 3, top + w / 2, 3, h - w / 2, stL);
    gfx->fillRect(x0, top + w / 2, 3, h - w / 2, stD);
    gfx->fillRect(cx - 2, top + 4, 4, 5, stD);                                // a small carved cross
    gfx->fillRect(cx - 1, top + 2, 2, 9, stD);
  } else if (kind == 1) {                                                     // a cross
    int bw = w / 3;
    gfx->fillRect(cx - bw / 2, top, bw, h, stM);
    gfx->fillRect(x0, top + h / 4, w, bw, stM);
    gfx->fillRect(cx + bw / 2 - 2, top, 2, h, stL);
    gfx->fillRect(x0 + w - 2, top + h / 4, 2, bw, stL);
    gfx->fillRect(cx - bw / 2, top + h / 4 + bw, 2, h - h / 4 - bw, stD);
  } else if (kind == 2) {                                                     // an obelisk on a plinth
    int pw = w, ph = h / 5;
    gfx->fillRect(cx - pw / 2, footY - ph, pw, ph, stM);
    gfx->fillRect(cx - pw / 2, footY - ph, pw, 2, stL);
    int bw = w * 60 / 100;
    gfx->fillRect(cx - bw / 2, top + bw, bw, h - ph - bw, stM);
    gfx->fillTriangle(cx - bw / 2, top + bw, cx + bw / 2, top + bw, cx, top, stL);
    gfx->fillRect(cx + bw / 2 - 3, top + bw, 3, h - ph - bw, stL);
    gfx->fillRect(cx - bw / 2, top + bw, 3, h - ph - bw, stD);
  } else {                                                                    // a slab, leaning, a corner chipped off
    for (int y = 0; y < h; y += 2) {
      int xo = x0 + lean * (h - y) / h;
      gfx->fillRect(xo, top + y, w, 2, stM);
      gfx->fillRect(xo + w - 3, top + y, 3, 2, stL);
      gfx->fillRect(xo, top + y, 3, 2, stD);
    }
    gfx->fillTriangle(x0 + w - 5 + lean, top, x0 + w + lean, top, x0 + w + lean, top + 5, earth);
  }
  gfx->fillRect(cx - w / 2, footY - 4, w, 4, moss);                           // moss creeping up the foot
  for (int i = 0; i < 4; i++) gfx->fillRect(cx - w / 2 + volNoise(i, seed) % w, footY - 4 - volNoise(i + 5, seed) % 5, 2, 2, moss);
  gfx->drawLine(cx - 2, top + h / 2, cx + 3, top + h * 3 / 4, stD);           // a hairline crack
  if (kind != 1) for (int i = 0; i < 2; i++) gfx->fillRect(cx - w / 4, top + h / 2 + i * 4 - 2, w / 2, 1, stD);   // carved lines
}

// A will-o'-wisp: a flickering teardrop flame, violet outside, white-hot inside.
static void graveWisp(int x, int y, uint32_t now, int seed, bool night) {
  float fl = sinf(now / 90.0f + seed * 2.3f);
  int r = 3 + (fl > 0.3f);
  uint16_t out = night ? C565(0x90, 0x70, 0xe8) : C565(0xa8, 0x98, 0xd0);
  gfx->fillTriangle(x - r, y, x + r, y, x + (int)(fl * 2), y - r * 3, out);
  gfx->fillCircle(x, y + 1, r, out);
  gfx->fillTriangle(x - r / 2, y, x + r / 2, y, x + (int)(fl * 1.5f), y - r * 2, C565(0xe4, 0xd8, 0xff));
  gfx->fillRect(x - 1, y, 2, 2, C565(0xff, 0xff, 0xff));
}

// Bones for the graveyard floor. Ivory, lit on the upper right, shaded below.
static void graveBoneCols(bool night, uint16_t c[3]) {
  if (night) { c[0] = C565(0xb4, 0xbc, 0xd4); c[1] = C565(0x7c, 0x86, 0xa4); c[2] = C565(0x2a, 0x30, 0x4c); }
  else       { c[0] = C565(0xf0, 0xe8, 0xd0); c[1] = C565(0xbc, 0xb0, 0x94); c[2] = C565(0x60, 0x56, 0x4a); }
}

// A long bone (femur): a shaded shaft with a lit edge and a knobbed pair at each end.
static void graveFemur(int x0, int y0, int x1, int y1, bool night) {
  uint16_t c[3]; graveBoneCols(night, c);
  gfx->drawLine(x0, y0 + 1, x1, y1 + 1, c[1]);
  gfx->drawLine(x0, y0, x1, y1, c[0]);
  int dx = x1 - x0, dy = y1 - y0, len = (int)sqrtf((float)(dx * dx + dy * dy));
  if (len < 1) return;
  int px = -dy * 2 / len, py = dx * 2 / len;                                 // perpendicular, 2 px
  for (int e = 0; e < 2; e++) {
    int ex = e ? x1 : x0, ey = e ? y1 : y0;
    gfx->fillCircle(ex + px, ey + py, 2, c[0]);
    gfx->fillCircle(ex - px, ey - py, 2, c[1]);
  }
}

// A skull, optionally sunk into the ground up to the jaw.
static void graveSkull(int x, int y, int r, bool buried, bool night, uint16_t earth) {
  uint16_t c[3]; graveBoneCols(night, c);
  gfx->fillCircle(x, y, r, c[0]);
  gfx->fillCircle(x - r / 4, y + r / 4, r * 3 / 4, c[1]);                    // shaded lower left
  gfx->fillCircle(x + r / 5, y - r / 5, r * 3 / 4, c[0]);                    // lit upper right
  gfx->fillRect(x - r * 2 / 3, y + r / 2, r * 4 / 3, r / 2 + 1, c[1]);       // jaw
  for (int t = 0; t < 4; t++) gfx->fillRect(x - r / 2 + t * (r / 3 + 1), y + r / 2 + 1, 1, r / 3, c[2]);   // teeth
  gfx->fillRect(x - r / 2 - 1, y - r / 6, r * 2 / 5 + 2, r / 2 + 1, c[2]);   // eye sockets
  gfx->fillRect(x + r / 10, y - r / 6, r * 2 / 5 + 2, r / 2 + 1, c[2]);
  gfx->fillTriangle(x - 1, y + r / 3, x + 2, y + r / 3, x, y + r / 6, c[2]);   // nose
  if (buried) snowEll(x, y + r, r + 3, r / 2 + 1, earth);
}

// Half a ribcage: a short spine with curved ribs both sides, shrinking toward the bottom.
static void graveRibs(int x, int y, bool night) {
  uint16_t c[3]; graveBoneCols(night, c);
  gfx->drawLine(x, y, x, y + 20, c[1]);
  gfx->drawLine(x + 1, y, x + 1, y + 20, c[0]);
  for (int k = 0; k < 5; k++)
    for (int side = -1; side <= 1; side += 2) {
      int ry = y + 2 + k * 4, w = 11 - k;
      gfx->drawLine(x, ry, x + side * w, ry + 3, side > 0 ? c[0] : c[1]);
      gfx->drawLine(x + side * w, ry + 3, x + side * (w - 2), ry + 8, side > 0 ? c[0] : c[1]);
    }
}

// A row of vertebrae curving across the ground.
static void graveSpine(int x, int y, bool night) {
  uint16_t c[3]; graveBoneCols(night, c);
  for (int i = 0; i < 7; i++) {
    int vx = x + i * 5, vy = y + (int)(sinf(i * 0.7f) * 3.0f);
    gfx->fillRect(vx, vy, 4, 3, c[i & 1 ? 1 : 0]);
    gfx->fillRect(vx + 1, vy - 2, 2, 2, c[1]);                              // the spinous process
  }
}

static PmdMon gGhostMon;
static int16_t gGhostDex = 0;

static void drawGraveyard(uint32_t now, bool night, int h, uint16_t top, uint16_t bot, uint16_t soil) {
  auto skyAt = [&](int y) { return lerp565(top, bot, y < 0 ? 0 : y, HORIZON); };
  const int B = HORIZON + 2;
  uint16_t hz = skyAt(HORIZON - 30);
  uint16_t dark = night ? C565(0x0c, 0x0a, 0x1c) : C565(0x30, 0x2a, 0x40);

  // bare gnarled trees along the horizon, hazed toward the sky
  uint16_t farT = lerp565(dark, hz, 1, 3);
  for (int i = 0; i < 9; i++) {
    int x = 14 + i * 56 + volNoise(i, 81) % 20, ht = 34 + volNoise(i, 82) % 30;
    gfx->drawLine(x, B, x + volNoise(i, 83) % 5 - 2, B - ht, farT);
    gfx->drawLine(x + 1, B, x + 1 + volNoise(i, 83) % 5 - 2, B - ht, farT);
    for (int b = 0; b < 4; b++) {                                              // crooked branches, alternating sides
      int by = B - ht * (30 + b * 18) / 100, dir = (b & 1) ? 1 : -1, len = 8 + volNoise(i + b, 84) % 10;
      gfx->drawLine(x, by, x + dir * len, by - len / 2 - 3, farT);
      gfx->drawLine(x + dir * len, by - len / 2 - 3, x + dir * (len + 5), by - len - 4, farT);
    }
  }

  // the haunted house on a far hill: a main block, a roof with a gable, a tower, lit windows
  snowEll(280, B, 100, 12, lerp565(dark, hz, 1, 4));
  uint16_t hs = lerp565(dark, hz, 1, 5);
  gfx->fillRect(246, B - 40, 70, 40, hs);                                      // main block
  gfx->fillTriangle(240, B - 40, 322, B - 40, 281, B - 62, hs);               // roof
  gfx->fillRect(252, B - 66, 16, 26, hs);                                      // tower
  gfx->fillTriangle(249, B - 66, 271, B - 66, 260, B - 88, hs);               // its spire
  gfx->fillRect(300, B - 58, 6, 14, hs);                                       // chimney
  uint16_t win = night ? C565(0xff, 0xd0, 0x70) : C565(0xd8, 0xc0, 0x80);
  static const int16_t WN[5][2] = { { 256, 56 }, { 262, 28 }, { 274, 24 }, { 290, 24 }, { 303, 24 } };   // x, height above the base
  for (int i = 0; i < 5; i++) {
    int flick = volNoise((int)(now / 160) + i * 7, 85);                         // some windows flicker out for a beat
    if (flick < (night ? 26 : 90)) continue;
    gfx->fillRect(WN[i][0], B - WN[i][1], 5, 7, i == 1 ? C565(0xa8, 0x80, 0xff) : win);
  }

  // low fog behind the fence
  uint16_t fog = lerp565(soil, C565(0xd0, 0xc8, 0xf0), 1, night ? 7 : 4);
  for (int k = 0; k < 3; k++) {
    int x = (int)((k * 220 + now / (60 + k * 17)) % 700) - 170;
    snowEll(x, B + 6 + k * 6, 110 + k * 10, 5, fog);
  }

  // iron fence along the back: pointed bars between two rails, with taller posts
  uint16_t fc = night ? C565(0x10, 0x10, 0x20) : C565(0x2e, 0x2a, 0x3c);
  uint16_t fl = night ? C565(0x34, 0x3c, 0x60) : C565(0x6c, 0x66, 0x80);
  gfx->fillRect(0, B + 6, 466, 2, fc);
  gfx->fillRect(0, B + 16, 466, 2, fc);
  for (int x = 4; x < 466; x += 9) {
    gfx->fillRect(x, B, 2, 22, fc);
    gfx->fillTriangle(x - 1, B, x + 3, B, x + 1, B - 5, fc);
    gfx->fillRect(x + 1, B + 1, 1, 18, fl);                                    // lit edge
  }
  for (int x = 40; x < 466; x += 117) {                                          // taller posts with ball tops
    gfx->fillRect(x, B - 8, 5, 30, fc);
    gfx->fillCircle(x + 2, B - 10, 4, fc);
    gfx->fillRect(x + 3, B - 6, 2, 26, fl);
  }

  // gravestones: three rows back to front, nothing in the poop corner
  graveStone(196, B + 20, 0, 22, 28, 0, 1, night);
  graveStone(262, B + 18, 1, 26, 34, 0, 2, night);
  graveStone(330, B + 20, 2, 22, 40, 0, 3, night);
  graveStone(404, B + 22, 3, 24, 28, 4, 4, night);
  graveStone(300, B + 40, 3, 26, 28, -5, 5, night);
  graveStone(372, B + 46, 0, 30, 36, 0, 6, night);
  graveStone(442, B + 40, 1, 26, 32, 0, 7, night);

  // bones scattered about the ground, clear of the poop corner
  {
    uint16_t earth = night ? C565(0x1c, 0x1a, 0x2a) : C565(0x44, 0x40, 0x52);
    graveSpine(178, 274, night);
    graveFemur(288, 268, 312, 261, night);
    graveSkull(356, 262, 6, true, night, earth);
    graveSkull(330, 284, 8, false, night, earth);
    graveFemur(380, 288, 406, 280, night);
    graveFemur(388, 280, 402, 292, night);                                  // the two cross in the middle
    graveRibs(422, 262, night);
  }

  // fog drifting in front of the stones
  for (int k = 0; k < 3; k++) {
    int x = (int)((k * 240 + 200 + now / (45 + k * 13)) % 720) - 180;
    snowEll(x, 286 + k * 8, 130 + k * 12, 6, lerp565(soil, C565(0xd0, 0xc8, 0xf0), 1, night ? 6 : 4));
  }

  // wisps drifting among the graves, more of them at night
  for (int i = 0; i < (night ? 5 : 2); i++) {
    int x = 190 + (int)(sinf(now / 2100.0f + i * 1.9f) * 80.0f) + i * 36;
    int y = 262 - (int)((sinf(now / 1300.0f + i * 2.4f) + 1.0f) * 12.0f) - i * 4;
    if (x < 170 && y > 250) continue;
    graveWisp(x, y, now, i, night);
  }

  // the small ghost: GASTLY by day, HAUNTER at night, drifting about the upper air
  int16_t want = night ? 93 : 92;
  if (gGhostDex != want) { gGhostMon.unload(); gGhostDex = want; gGhostMon.load(want, false); }
  if (gGhostMon.loaded) {
    float ph = now / 7400.0f;
    int x = 180 + (int)(110.0f * sinf(ph)), y = 176 + (int)(12.0f * sinf(now / 1900.0f));
    uint8_t act = cosf(ph) > 0 ? PMD_WALKR : PMD_WALKL;
    if (!gGhostMon.has(act)) act = PMD_IDLE;
    drawPmdActZ(gGhostMon, act, x, y, now, true, false, 1, night ? 80 : 100, 220);
  }

  // two bats crossing the night sky
  if (night)
    for (int g = 0; g < 2; g++) {
      int x = 520 - (int)(now / 22 + g * 300) % 640, y = 96 + g * 30 + (int)(sinf(now / 500.0f + g * 2.0f) * 8.0f);
      int up = ((now / 110 + g) & 1) ? -5 : 3;
      uint16_t bc = C565(0x0a, 0x08, 0x14);
      gfx->fillRect(x - 1, y - 1, 3, 3, bc);
      gfx->drawLine(x - 8, y + up, x - 1, y, bc);
      gfx->drawLine(x + 1, y, x + 8, y + up, bc);
      gfx->drawLine(x - 8, y + up, x - 5, y + up + 3, bc);
      gfx->drawLine(x + 8, y + up, x + 5, y + up + 3, bc);
    }
}

void drawScene(uint8_t biome, uint32_t now, bool night) {
  const int h = sceneSkyHour();   // ANDROID FORK: sceneHour() on the board
  uint16_t top, bot;
  if (night)            { top = C565(0x0c, 0x12, 0x24); bot = C565(0x1e, 0x26, 0x46); }
  else if (h < 8)       { top = C565(0xd1, 0x6a, 0x86); bot = C565(0xf3, 0xb8, 0x7c); }
  else if (h < 18)      { top = C565(0x8f, 0xc8, 0xea); bot = C565(0xdc, 0xee, 0xe6); }
  else                  { top = C565(0xc7, 0x5a, 0x4a); bot = C565(0xf0, 0xae, 0x64); }
  forkWeatherSky(&top, &bot, night, now);   // ANDROID FORK: cloud and storm; unchanged on the board

  // cielo en bandas
  // On the board the canvas is exactly the square and sky0 is 0. A taller
  // canvas extends the sky upward to its own top edge (uiCanvasTop() < 0), and
  // the sun and moon rise with it so the upper sky is not left empty.
  const int sky0 = uiCanvasTop();
  const int lift = sky0 < 0 ? -sky0 / 2 : 0;
  for (int y = sky0; y < HORIZON; y += 8)
    gfx->fillRect(0, y, 466, 8, lerp565(top, bot, y - sky0, HORIZON - sky0));

  // ANDROID FORK: behind cloud there is neither sun nor moon (fork.h section
  // 12), and on a taller canvas they rise with the sky (`lift`). Both are no-ops
  // on the board, which draws upstream's sky exactly.
  if (forkWeatherHidesSky()) {
  } else if (night) {
    const int moonY = 122 - lift;
    drawStars(now, top, bot, HORIZON - 10);
    // ANDROID FORK: tonight's moon (fork.h section 11); upstream's otherwise.
    if (!forkDrawMoon(360, moonY, 24, lerp565(top, bot, moonY - sky0, HORIZON - sky0)))
      drawMoon(360, moonY, lerp565(top, bot, moonY - sky0, HORIZON - sky0));
  } else if (h < 18) {
    drawSun(360, 84 - lift, 24, h < 8 ? C565(0xff, 0xc8, 0x6a) : C565(0xff, 0xd9, 0x5c),
            lerp565(top, bot, 84 - lift - sky0, HORIZON - sky0), now);
    drawClouds(now, biome == BIOME_VOLCANO ? C565(0xc8, 0x9c, 0x90) : C565(0xff, 0xff, 0xff),
               lerp565(top, bot, 150, HORIZON));
  } else {
    drawSun(233, biome == BIOME_BEACH ? SEA_TOP : HORIZON - 6, 32, C565(0xff, 0xe6, 0xa0),
            lerp565(top, bot, biome == BIOME_BEACH ? SEA_TOP : HORIZON - 6, HORIZON), now);
  }

  uint16_t soil = BIOME_SOIL[biome < BIOME_COUNT ? biome : 0];
  soil = forkSeasonSoil(soil, biome);   // ANDROID FORK: autumn and winter; unchanged on the board
  if (night) soil = lerp565(soil, C565(0x16, 0x1c, 0x30), 9, 16);
  if (biome != BIOME_BEACH && (gBeachMon.loaded || gBeachTried || gBeachBird.loaded || gBeachBirdTried)) {
    gBeachMon.unload(); gBeachTried = false;
    gBeachBird.unload(); gBeachBirdTried = false;
  }
  if (biome != BIOME_GRAVEYARD && (gGhostMon.loaded || gGhostDex)) { gGhostMon.unload(); gGhostDex = 0; }
  if (biome != BIOME_MOUNTAIN && (gMtnFly.loaded || gMtnWalk.loaded || gMtnDay != -1)) {
    gMtnFly.unload(); gMtnWalk.unload(); gMtnDay = -1;
  }
  if (biome != BIOME_MEADOW && (gMeadowFly.loaded || gMeadowWalk.loaded || gMeadowFlyDex || gMeadowWalkTried)) {
    gMeadowFly.unload(); gMeadowWalk.unload(); gMeadowFlyDex = 0; gMeadowWalkTried = false;
  }
  if (biome != BIOME_SNOW && (gSnowMon.loaded || gSnowMonDex)) { gSnowMon.unload(); gSnowMonDex = 0; }
  if (biome != BIOME_VOLCANO && (gVolcanoMon.loaded || gVolcanoTried)) { gVolcanoMon.unload(); gVolcanoTried = false; }
  if (biome != BIOME_FOREST && (gForestBee.loaded || gForestBug.loaded || gForestBat.loaded || gForestTried || gForestBatTried)) {
    gForestBee.unload(); gForestBug.unload(); gForestBat.unload();
    gForestTried = gForestBatTried = false;
  }
  if (biome == BIOME_BEACH) {
    drawBeach(now, night, h, top, bot, soil);
    return;
  }

  gfx->fillRect(0, HORIZON, 466, uiCanvasBot() - HORIZON, soil);   // a taller canvas runs the ground to its foot
  uint16_t hill = lerp565(soil, night ? C565(0x0c, 0x12, 0x24) : C565(0xff, 0xff, 0xff), 3, 16);
  gfx->fillRoundRect(-60, HORIZON - 14, 586, 60, 30, hill);

  uint16_t dk = lerp565(soil, C565(0x10, 0x18, 0x20), night ? 11 : 7, 16);
  (void)dk;
  if (biome == BIOME_FOREST) {
    drawForest(now, night, h, top, bot, soil);
  } else if (biome == BIOME_VOLCANO) {
    drawVolcano(now, night, top, bot);
  } else if (biome == BIOME_MOUNTAIN) {
    drawMountain(now, night, h, top, bot, soil);
  } else if (biome == BIOME_SNOW) {
    drawSnow(now, night, h, top, bot, soil);
  } else if (biome == BIOME_GRAVEYARD) {
    drawGraveyard(now, night, h, top, bot, soil);
  } else if (biome == BIOME_MEADOW) {
    drawMeadow(now, night, h, top, bot, soil);
  }
  // ANDROID FORK: the season and the day's holiday over the scene (fork.h
  // section 11), then the weather over both (section 12). Nothing on the board.
  forkDrawWorld(biome, now, night, hill);
  forkDrawWeather(biome, now, night);
}

// primera partida: elige inicial entre Bulbasaur / Charmander / Squirtle
void renderStarterSelect() {
  const StarterLayout L = starterLayout();
  uiPanelBg();
  const char *t = T(S_CHOOSE_STARTER);
  int ts = L.titleSize;
  while (ts > 2 && (int)strlen(t) * 6 * ts > 466 - 40) ts--;
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(ts);
  gfx->setCursor(CX - (int)strlen(t) * 3 * ts, L.titleY);
  gfx->print(t);
  for (int i = 0; i < starterCountShown(pet.region); i++) {
    int16_t d = starterOf(pet.region, i);
    const DexEntry &de = DEX_TBL[d];
    int rx, ry, rw, rh;
    uiStarterRowRect(i, &rx, &ry, &rw, &rh);
    gfx->fillRoundRect(rx, ry, rw, rh, 14, lerp565(de.accent, UI_WHITE, 6, 8));
    gfx->drawRoundRect(rx, ry, rw, rh, 14, de.accent);
    const uint8_t *th = thumbs.get(d);     // miniatura del inicial (si la SD esta lista)
    if (!L.tall) {
      if (th) drawThumb(th, 76, ry - 5, 3, false);
      gfx->setTextColor(UI_INK);
      gfx->setTextSize(3);
      gfx->setCursor(178, ry + 24);
      gfx->print(de.name);
      continue;
    }
    // the thumbnail centred in a square at the card's left, the name and the
    // typing stacked in the middle of what is left
    const int box = 40 * L.thumbScale;
    if (th) drawThumbCentred(th, rx + 20 + box / 2, ry + rh / 2, L.thumbScale);
    const int roomW = rx + rw - 16 - L.nameX;
    int ns = L.nameSize;
    while (ns > 2 && (int)strlen(de.name) * 6 * ns > roomW) ns--;
    char ty[24];
    if (de.type2 == T_NONE) snprintf(ty, sizeof(ty), "%s", typeName(de.type1));
    else snprintf(ty, sizeof(ty), "%s/%s", typeName(de.type1), typeName(de.type2));
    const int blockH = 8 * ns + 12 + 16;
    const int ny = ry + (rh - blockH) / 2;
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(ns);
    gfx->setCursor(L.nameX, ny);
    gfx->print(de.name);
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(2);
    gfx->setCursor(L.nameX, ny + 8 * ns + 12);
    gfx->print(ty);
  }
  {
    const char *rl = T(S_STARTER_RANDOM);
    uiBoxDraw(STARTER_RAND_X, STARTER_RAND_Y, STARTER_RAND_W, STARTER_RAND_H, 14, UI_WHITE);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(rl) * 6, STARTER_RAND_Y + STARTER_RAND_H / 2 - 8);
    gfx->print(rl);
  }
  gfx->flush();
}

// ---------- crash breadcrumbs ----------
//
// "It has a mini crash" is not a bug report you can act on, because the board
// never says WHY it restarted. These three live in RTC memory, which survives
// a panic, a watchdog and a software reset -- everything except pulling the
// power -- so the next boot can say what the firmware was doing when it died.
//
// Written every frame. That is one word to RTC RAM per render, which costs
// nothing next to a full-screen redraw, and it means the crumb always names
// the screen that was actually on the panel rather than the last one opened.
#define CRUMB_MAGIC 0x7AABE10C
RTC_NOINIT_ATTR uint32_t gCrumbMagic;
RTC_NOINIT_ATTR uint32_t gCrumbScreen;
RTC_NOINIT_ATTR uint32_t gCrumbHeap;


// Which screen is on the panel RIGHT NOW, in the same order render() tests.
uint8_t uiCurrentScreen() {
  if (transferMode()) return SCR_TRANSFER;
  if (pet.awaitingStarter()) return starterRegionDone ? SCR_STARTER : SCR_REGION;
  if (helpOpen) return SCR_HELP;   // ANDROID FORK: over everything; never on the board
  if (evoPickOpen) return SCR_EVOPICK;
  if (galleryOpen) return galleryPick ? SCR_DEXPICK : SCR_GALLERY;
  if (movePickOpen) return SCR_MOVEPICK;
  if (partyOpen) return boxOpen ? SCR_BOX : SCR_PARTY;
  if (bagOpen) return SCR_BAGSCR;
  if (kbOpen) return SCR_KEYBOARD;
  if (cardOpen) return SCR_CARD;
  if (playerOpen) return SCR_PLAYER;
  if (medalsOpen) return SCR_MEDALS;
  if (clockOpen) return SCR_CLOCK;
  if (btlWinUntil) return SCR_WIN;
  if (battleOpen) return SCR_BATTLE;
  if (pickOpen) return SCR_PICK;
  if (lanOpen) return SCR_LAN;
  if (exploreOpen) return SCR_EXPLORE;
  if (gymOpen) return gymPick ? SCR_GYMPICK : SCR_GYM;
  if (pet.hasLearnOffer()) return SCR_LEARN;
  if (gameOpen || sackOpen || spdOpen || memoOpen) return SCR_GAME;
  if (trainOpen) return SCR_TRAIN;
  if (jukeOpen) return SCR_JUKEBOX;
  if (menuOpen) return SCR_MENU;
  return SCR_MAIN;
}

// ---------------------------------------------------------------------------
// The tile axis and the rim.
//
// Two rules replace the pile of per-screen opinions that used to live in
// onSwipe(), and between them they close the bug this project shipped FOUR
// times -- a paged screen that CLOSED instead of paging:
//
//   HORIZONTAL is the tile axis. Seven peer screens with the pet in the middle,
//   and it BUMPS at the ends. It can no longer close anything, so the gesture
//   that means "next page" and the gesture that means "exit" are different
//   gestures, which they never were before.
//
//   THE RIM is paging. A drag that starts outside RIM_R0 pages whatever is in
//   front of you, and CLAMPS at both ends. This is what frees the horizontal
//   axis -- A and C only work as a pair, and this is the joint.
//
// Vertical stays depth: up opens, down goes back.

// A tile's screen, and the chooser it opens on where it has one. Both belong to
// the same tile: the region choosers are not a level of depth, they ARE the gym
// and Pokedex tiles until a region is picked. One table, so uiTileIndex() and
// uiTileGo() cannot end up with different ideas of what is on the axis.
//
// PLAYER . MEDALS . PARTY . [PET] . EXPLORE . GYM . DEX -- yours on the left, the world
// on the right. Exploration is a primary loop, not a gym action, so it gets the
// first world-facing stop and the main screen can name it directly.
struct TileDef { uint8_t scr, alt; };
static const TileDef TILE[TILE_COUNT] = {
  { SCR_PLAYER, SCR_PLAYER }, { SCR_MEDALS, SCR_MEDALS }, { SCR_PARTY, SCR_PARTY },
  { SCR_MAIN, SCR_MAIN },
  { SCR_EXPLORE, SCR_EXPLORE }, { SCR_GYM, SCR_GYMPICK },
  { SCR_GALLERY, SCR_DEXPICK },
};

int uiTileIndex() {
  uint8_t s = uiCurrentScreen();
  for (int i = 0; i < TILE_COUNT; i++)
    if (TILE[i].scr == s || TILE[i].alt == s) return i;
  return -1;   // not on the axis: a modal, a minigame, a fight
}

// For tests: where a stop is on the axis, by name, so none of them restates
// the order. Upstream inserting MEDALS at index 1 broke every test (and the
// phone's tab bar) that had the old order typed in as numbers.
int uiTileCount() { return TILE_COUNT; }
int uiTileNamed(const char *n) {
  uint8_t want = SCR_COUNT;
  if (!strcmp(n, "player"))  want = SCR_PLAYER;
  if (!strcmp(n, "medals"))  want = SCR_MEDALS;
  if (!strcmp(n, "party"))   want = SCR_PARTY;
  if (!strcmp(n, "pet"))     want = SCR_MAIN;
  if (!strcmp(n, "explore")) want = SCR_EXPLORE;
  if (!strcmp(n, "gym"))     want = SCR_GYM;
  if (!strcmp(n, "dex"))     want = SCR_GALLERY;
  for (int i = 0; i < TILE_COUNT; i++)
    if (TILE[i].scr == want) return i;
  return -1;
}

// Jump to tile i. Every stop on the axis is a top-level screen, so this closes
// the others rather than stacking on them.
void uiTileGo(int i) {
  if (i < 0) i = 0;
  if (i >= TILE_COUNT) i = TILE_COUNT - 1;
  exploreOpen = gymOpen = partyOpen = galleryOpen = playerOpen = medalsOpen = false;
  boxOpen = false;
  boxJumpOpen = false;
  boxDetail = partyDetail = 0;
  galleryDetail = 0;
  switch (TILE[i].scr) {
    // The two multi-region screens land on their CHOOSER, never on whichever
    // region was last set. Opening straight into it is how Johto and Hoenn came
    // to be built, reachable, and completely invisible.
    case SCR_GYM: gymOpen = true; gymPick = true; gymPage = 0; rpickPage = 0; break;
    case SCR_EXPLORE: exploreOpen = true; break;
    case SCR_PARTY: partyOpen = true; break;
    case SCR_GALLERY:
      galleryOpen = true; galleryPick = true; galleryPage = 0; rpickPage = 0;
      galleryDirty = true;
      break;
    case SCR_PLAYER: playerOpen = true; playerPage = 0; break;
    case SCR_MEDALS: medalsOpen = true; medalsPage = 0; break;   // opens on TODAY
    default: break;   // the pet tile is everything else being shut
  }
  sfxPlay(SFX_TAP);
}

// ---------- the rim ----------

// The paged screens as ONE table: which variable holds the page, and how many
// there are. Three separate switches over the same list -- one to draw the
// scrollbar, one to page, one for the test -- is precisely the shape CLAUDE.md
// warns about, so draw, input and test all come through here.
static uint8_t *uiRimTarget(uint8_t *pages) {
  uint8_t n = 1;
  uint8_t *p = nullptr;
  switch (uiCurrentScreen()) {
    case SCR_GYM:     p = &gymPage;     n = (TRAINER_COUNT + gymRowsPerPage() - 1) / gymRowsPerPage(); break;
    // galleryPages(), not GAL_PAGES: with a filter on, the grid is shorter than
    // the region, and paging past the filtered end draws an empty screen.
    case SCR_GALLERY: p = &galleryPage; n = galleryPages(); break;
    case SCR_PLAYER:  p = &playerPage;  n = PLAYER_PAGES; break;
    case SCR_MEDALS:  p = &medalsPage;  n = medalsPageCount(); break;
    case SCR_BOX:
      if (!boxJumpOpen) { p = &boxPage; n = BOX_SLOTS / BOX_PER_PAGE; }
      break;
    case SCR_BAGSCR:  p = &bagPage;     n = bagPages(); break;
    case SCR_CARD:    p = &cardPage;    n = cardPageCount(); break;
    // Only while the bag is open; the move grid and the switch list never page.
    case SCR_BATTLE:
      if (btlMenu == 3) { p = &btlBagPage; n = btlBagPages(); }
      break;
    // Settings became two pages when brightness and the reset arrived; the rim
    // is how every other paged screen here works, and uiDrawRimBar() reads the
    // same table, so the second page advertises itself with no new control.
    case SCR_CLOCK:   p = &clockPage;   n = CLOCK_PAGES; break;
    case SCR_HELP:    p = &helpPage;    n = FORK_HELP_PAGES; break;   // ANDROID FORK
    case SCR_JUKEBOX: p = &jukePage;    n = JUKE_PAGES;  break;
    case SCR_MOVEPICK: {
      uint8_t all[MOVE_COUNT];
      uint8_t k = learnableList(all, sizeof(all));
      p = &movePickPage;
      const uint8_t per = movePickPerPage();
      n = k ? (uint8_t)((k + per - 1) / per) : 1;
      break;
    }
    case SCR_PICK: {
      uint8_t k = pickCandidates();
      p = &pickPage;
      const uint8_t per = pickPerPage();
      n = k ? (uint8_t)((k + per - 1) / per) : 1;
      break;
    }
    case SCR_EVOPICK: {
      int16_t options[EVO_BRANCH_MAX];
      uint8_t k = pet.evoOptions(pet.speciesId, options);
      p = &evoPickPage;
      n = k ? (uint8_t)((k + EVO_PICK_PER_PAGE - 1) / EVO_PICK_PER_PAGE) : 1;
      break;
    }
    default: break;
  }
  if (pages) *pages = n ? n : 1;
  return p;
}

// What the rim pages is VIEWS. On the board, and on every screen that does
// not stack, a view is one page. On a full-height canvas a view may show
// several board pages at once; the page variable still holds a BOARD page --
// the first of its view -- so everything that opens a screen at a page (the
// menu's STATS row, say) keeps meaning what it meant. Returns 0 for "one view
// per page", else the views' first pages in `starts`.
// Every view is at least one page and a page count is a uint8_t, so this is
// the most there can be. It was 12, which upstream's 1200-slot box (200 pages)
// overran: on a phone the box stopped scrolling at slot 144.
#define RIM_MAX_VIEWS 255
static_assert(BOX_SLOTS / BOX_PER_PAGE <= RIM_MAX_VIEWS, "the box has more pages than the rim can hold");
static uint8_t uiRimViewStarts(uint8_t n, uint8_t *starts) {
  if (!uiTall()) return 0;
  uint8_t k = 0;
  switch (uiCurrentScreen()) {
    // The stacked screens scroll by the pixel (uiStackColumn()); a view is one
    // page, the one at the top, and stepping one scrolls it to the top.
    case SCR_CARD:
    case SCR_MEDALS:
      return 0;
    case SCR_BOX: {
      const uint8_t ppv = boxPerView() / BOX_PER_PAGE;
      for (int i = 0; i < n && k < RIM_MAX_VIEWS; i += ppv) starts[k++] = (uint8_t)i;
      return k;
    }
    case SCR_CLOCK:   // both pages on one view
      starts[k++] = 0;
      return k;
    case SCR_PLAYER:
      // every region's badges in the overview, then the medals, then the goals
      starts[k++] = 0;
      starts[k++] = GYM_REGIONS;
      starts[k++] = GYM_REGIONS + 1;
      return k;
    default: return 0;
  }
}
static uint8_t uiRimViewOf(uint8_t page, const uint8_t *starts, uint8_t k) {
  uint8_t v = 0;
  for (uint8_t i = 0; i < k; i++) if (starts[i] <= page) v = i;
  return v;
}

uint8_t uiRimPages() {
  uint8_t n = 1;
  if (rpickModeNow() != 0xFF) return rpickPageCount(rpickModeNow());
  uiRimTarget(&n);
  uint8_t starts[RIM_MAX_VIEWS];
  uint8_t k = uiRimViewStarts(n, starts);
  return k ? k : n;
}

uint8_t uiRimPage() {
  if (rpickModeNow() != 0xFF) return rpickPage;
  uint8_t n = 1;
  uint8_t *p = uiRimTarget(&n);
  if (!p) return 0;
  // a stacked screen is wherever its scroll has got to
  const uint8_t page = uiStackColumn() ? uiStackTopPage() : *p;
  uint8_t starts[RIM_MAX_VIEWS];
  uint8_t k = uiRimViewStarts(n, starts);
  return k ? uiRimViewOf(page, starts, k) : page;
}

// dir > 0 is clockwise, which is forwards.
void onRim(int dir) {
  if (rpickSwipe(-dir)) return;   // the chooser pages itself, and WRAPS
  uint8_t n = 1;
  uint8_t *p = uiRimTarget(&n);
  if (!p) return;
  uint8_t starts[RIM_MAX_VIEWS];
  const uint8_t k = uiRimViewStarts(n, starts);
  const int views = k ? k : n;
  if (views < 2) return;
  const int cur = k ? uiRimViewOf(*p, starts, k) : *p;
  int v = cur + dir;
  if (v < 0) v = 0;
  if (v >= views) v = views - 1;  // CLAMPS: the rim can never close a screen
  if (v == cur) return;
  *p = k ? starts[v] : (uint8_t)v;
  if (uiCurrentScreen() == SCR_GALLERY) galleryDirty = true;
  sfxPlay(SFX_TAP);
}

// Whether a finished drag is a PAGE gesture on a rectangle. Past the tap's 40 px
// and at least twice as vertical as horizontal, at any speed. The board's swipe
// wants 80 px inside 800 ms, which a thumb flicking down a list (~65 px) or
// dragging it slowly (over a second) misses -- both were found on the S24 as
// "scrolling does not work". Never on the round panel.
bool uiPageDrag(int dx, int dy) {
  if (gPanelRound) return false;
  return abs(dy) > 40 && abs(dy) >= 2 * abs(dx);
}

// Which way a finished swipe went: 1 sideways, 2 up or down, 0 neither.
// The board's rule is 80 px along one axis with under 70 px across, sized
// for a 1.75 in disc. On a phone a thumb swipe ARCS: on the S24, up-swipes
// drifted 70-156 px sideways over 200-460 px of rise, and every one of them
// was silently dropped -- "the swipe up stops working". So a rectangle goes by
// the dominant axis instead: 80 px along it and within ~35 degrees of it
// (across < 0.7 x along). Steeper than that is a diagonal and stays nothing.
int uiSwipeAxis(int dx, int dy) {
  const int ax = abs(dx), ay = abs(dy);
  if (gPanelRound) return (ax > 80 && ay < 70) ? 1 : (ay > 80 && ax < 70) ? 2 : 0;
  if (ax > 80 && ay * 10 < ax * 7) return 1;
  if (ay > 80 && ax * 10 < ay * 7) return 2;
  return 0;
}

// PAGING BY SWIPE, on a rectangle only. A phone has no rim, and a drag down a
// thin strip at the edge reads as nothing a phone user has met before, so the
// content itself pages: swipe UP for the next view, DOWN for the previous one,
// as a list scrolls. Down on the FIRST view is still BACK, so down keeps its
// one meaning wherever there is nothing above. Up past the last view BUMPS
// rather than falling through to the screen's own "up" (the gym and Pokedex
// cycle region there), which would read as the page changing to something
// else entirely. The region chooser wraps under the rim; here it clamps too.
// Returns true when the swipe was taken. Always false on the round board.
bool uiSwipePage(int dir) {
  if (gPanelRound) return false;
  if (battleOpen || menuOpen) return false;   // their own swipe rules come first
  const uint8_t n = uiRimPages();
  if (n < 2) return false;
  const uint8_t cur = uiRimPage();
  if (dir > 0) {                 // down: previous view, or back from the first
    if (cur == 0) return false;
    onRim(-1);
    return true;
  }
  if (cur + 1 < n) onRim(1);     // up: next view; the chooser's onRim cannot wrap
  return true;                   // from here, as the last view never steps on
}

// The phone's Back key. Back means "leave this screen", never "previous page",
// so it goes straight to the down-swipe's back path rather than through
// uiSwipePage(). The wake rules are the finger's: a press that wakes a dimmed
// or dark panel does nothing else, and nothing happens mid-transfer.
void uiBackKey() {
  const bool swallow = touchOnlyWakes() || transferMode();
  if (screenOff) pet.setScreenOff(false);
  screenOff = false;
  lastInteract = millis();
  if (swallow) return;
  gBackIntent = true;    // ANDROID FORK: a deliberate Back, which may leave a game
  onSwipeV(1);
  gBackIntent = false;
}

bool uiGameSwipeHeld() {
  return uiTallFor(SCR_GAME) && (gameOpen || sackOpen || spdOpen || memoOpen) && !gBackIntent;
}

// Show view v of the current paged screen, silently: the scroller's setter.
// onRim() steps and clicks; this jumps, as often as every frame.
void uiRimSetView(int v) {
  if (v < 0) v = 0;
  if (rpickModeNow() != 0xFF) { rpickPage = (uint8_t)v; return; }
  uint8_t n = 1;
  uint8_t *p = uiRimTarget(&n);
  if (!p) return;
  uint8_t starts[RIM_MAX_VIEWS];
  const uint8_t k = uiRimViewStarts(n, starts);
  const int views = k ? k : n;
  if (v >= views) v = views - 1;
  *p = k ? starts[v] : (uint8_t)v;
  if (uiCurrentScreen() == SCR_GALLERY) galleryDirty = true;
}

bool uiOnRim(int16_t x, int16_t y) {
  if (!gPanelRound) return x >= 466 - RIM_EDGE_W;
  int dx = x - CX, dy = y - CY;
  return dx * dx + dy * dy >= RIM_R0 * RIM_R0;
}

// Degrees around the rim. On a rectangle, a pseudo-angle that grows down the
// edge strip at RIM_STEP per RIM_EDGE_PX, so the paging code is shared; it
// never wraps, which handleTouch() knows.
float uiRimAngle(int16_t x, int16_t y) {
  if (!gPanelRound) return (float)y * RIM_STEP / RIM_EDGE_PX;
  return atan2f((float)(y - CY), (float)(x - CX)) * 57.29578f;
}

// ---------- the chrome that makes both of the above visible ----------
#define TILE_DOT_Y 440

static inline uint16_t uiChromeInk() {
  return uiCurrentScreen() == SCR_MAIN ? inkColor() : UI_INK;
}

// The tile axis, drawn on every screen that is on it. Five bound gestures that
// nothing on the panel mentions is precisely how Johto and Hoenn came to be
// built, reachable and completely invisible; an axis nobody can see is that
// same mistake one level up.
// ---------- the back arrow, on a rectangle ----------
//
// The board says "tap: back" at the foot of a screen, and a tap on empty space
// or a down swipe does it. A phone user looks for an arrow at the top left, so a
// full-height screen one level deep draws one there, and it does exactly what
// the system Back does (uiBackKey). The hint text is the board's alone now.
//
// THE ONE LIST of screens that have it, stated as what is ALLOWED (CLAUDE.md
// trap 1): a new screen gets no arrow until it is put here, never one by
// default. Not on a tile's root (the tab bar is its navigation), not in a fight
// (no leaving mid-battle; its BACK button steps out of a submenu), not on the
// sheets that close on a tap outside, the win screen, the learn prompt or a
// minigame, and not on first boot's region chooser, where there is nowhere to
// go back to. The starters after it go back to it.
bool uiBackArrowOn() {
  if (gPanelRound || !uiTall()) return false;
  switch (uiCurrentScreen()) {
    case SCR_STARTER:   // first boot: back to the region chooser
    case SCR_GYM:       // a ladder, back to its region chooser
    case SCR_GALLERY:   // the grid, back to its chooser; an entry, back to the grid
    case SCR_BOX:       // back to the party; a sheet, back to the box
    case SCR_CARD:
    case SCR_BAGSCR:
    case SCR_CLOCK:     // settings
    case SCR_MOVEPICK:
    case SCR_PICK:
    case SCR_LAN:
    case SCR_GAME:      // leaves a game, keeping what was earned (leaveGame() etc.)
      return true;
    // NOT the keyboard: it ignores Back on purpose, OK being its only way out,
    // and an arrow that does nothing is worse than no arrow.
    case SCR_PARTY:     // only a creature's sheet: the grid is the tile's root
      return partyDetail != 0;
    default:
      return false;
  }
}
// The arrow's hit area: the top-left corner down to just under it, a finger's
// width across. The status bar above the cutout inset is the system's.
void uiBackArrowRect(int *x, int *y, int *w, int *h) {
  *x = 0; *y = gInsetTop; *w = 84; *h = 72;
}
// Drawn once a frame AFTER the screen, from render(): one place instead of a
// line in ten renderers. That only works because on the phone flush() just
// marks the frame and the host copies it once loop() returns, so anything drawn
// before then is in it. On the board this never draws (gPanelRound), which is
// where flush() really sends the frame.
static void uiDrawBackArrow() {
  if (!uiBackArrowOn()) return;
  int x, y, w, h;
  uiBackArrowRect(&x, &y, &w, &h);
  // The rectangle is the canvas's, as the tap is; a game leaves its origin on
  // its centred square.
  const int16_t oy = gGfxOriginY;
  uiOrigin(0);
  // Light on a game's night sky, which is as dark as the ink.
  const uint16_t ink = (uiCurrentScreen() == SCR_GAME && sceneNight())
                       ? UI_INK_NIGHT : UI_INK;
  const int cx = x + 30, cy = y + h / 2;
  for (int k = -2; k <= 2; k++) {   // a chevron, 5 px thick
    gfx->drawLine(cx + 9 + k, cy - 14, cx - 5 + k, cy, ink);
    gfx->drawLine(cx - 5 + k, cy, cx + 9 + k, cy + 14, ink);
  }
  uiOrigin(oy);
}
void uiDrawBackArrowFrame() { uiDrawBackArrow(); }
bool uiBackArrowTap(int16_t tx, int16_t ty) {
  if (!uiBackArrowOn()) return false;
  int x, y, w, h;
  uiBackArrowRect(&x, &y, &w, &h);
  if (tx < x || tx >= x + w || ty < y || ty >= y + h) return false;
  sfxPlay(SFX_TAP);
  uiBackKey();
  return true;
}

// ---------- the tab bar, on a rectangle ----------
//
// On the board the axis is a gesture with two names and six dots under it. On a
// phone those names looked like buttons and were not, and four of the six stops
// had no name anywhere. A phone's answer to "several top-level screens" is a tab
// bar, so a full-height canvas draws one in place of the dots: all six stops
// with an icon each, the current one named and marked, and a TAP on any of them
// goes there. The horizontal swipe still works exactly as before.
//
// uiTabBarOn() is the one answer to "is it there", and uiTabCellRect() the one
// answer to "where": the drawing, the tap and tall_test all ask them.
// Not under a SHEET: a creature's sheet and a Pokedex entry are drawn while the
// current screen is still the party or Pokedex tile, and they are a level deeper
// -- their own bottom buttons sit where the bar would be.
// Under the phone's pull-down menu the bar is the pet tile's: the shade
// hangs from the top, so the bottom of the screen is still the pet screen.
static bool uiTabUnderShade() {
  return menuOpen && uiCurrentScreen() == SCR_MENU && uiTallFor(SCR_MENU) && menuLayout().shade;
}
static int uiTabCurrent() { return uiTabUnderShade() ? TILE_PET : uiTileIndex(); }
bool uiTabBarOn() {
  return gPanelH > LCD_HEIGHT && uiTall() && uiTabCurrent() >= 0 && !partyDetail && !galleryDetail;
}
int uiTabBarTop() { return gPanelH - gInsetBot - UI_TAB_H; }
void uiTabCellRect(int i, int *x, int *y, int *w, int *h) {
  // 466 does not divide by six: the cells tile the width with no dead pixel
  *x = 466 * i / TILE_COUNT;
  *w = 466 * (i + 1) / TILE_COUNT - *x;
  *y = uiTabBarTop();
  *h = UI_TAB_H;
}
// Both of these ask TILE[] what a cell IS, never its position: upstream
// inserted MEDALS at index 1 in v4.3.0, and a switch on the index labelled
// every tab after PLAYER as its left-hand neighbour.
static const char *tabLabel(int i) {
  switch (TILE[i].scr) {
    case SCR_PLAYER:  return T(S_TAB_PLAYER);
    case SCR_MEDALS:  return T(S_GOALS);      // it opens on TODAY's goals
    case SCR_PARTY:   return T(S_PARTY);
    case SCR_MAIN:    return T(S_TAB_HOME);
    case SCR_EXPLORE: return T(S_EXPLORE);
    case SCR_GYM:     return T(S_GYMS);
    default:          return T(S_TAB_DEX);
  }
}

// A thumbnail scaled so the creature itself -- its painted pixels, not the
// bitmap's margin -- fills a `box` px square centred on (cx, cy), at any
// ratio. Whole-number scales left a small species at 1x in a 32 px icon slot,
// a speck beside its neighbours. Nearest neighbour, so it stays pixel art.
// `sil` >= 0 draws it as a flat silhouette in that colour (the fork's fainted seat).
static void drawThumbFit(const uint8_t *b, int cx, int cy, int box, int32_t sil = -1) {
  const int w = b[0], h = b[1], n = b[2];
  const uint8_t *pal = b + 3;
  const uint8_t *d = pal + n * 2;
  int x0 = w, y0 = h, x1 = -1, y1 = -1;
  for (int r = 0; r < h; r++)
    for (int c = 0; c < w; c++)
      if (d[r * w + c] != 0xFF) {
        if (c < x0) x0 = c;
        if (c > x1) x1 = c;
        if (r < y0) y0 = r;
        if (r > y1) y1 = r;
      }
  if (x1 < 0) return;
  const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
  const int big = bw > bh ? bw : bh;
  const int dw = bw * box / big, dh = bh * box / big;
  const int ox = cx - dw / 2, oy = cy - dh / 2;
  if (drawThumbHd(b, ox, oy, dw, dh, false, sil)) return;   // ANDROID FORK: smooth icons
  for (int y = 0; y < dh; y++) {
    const int sr = y0 + y * bh / dh;
    for (int x = 0; x < dw; x++) {
      const uint8_t idx = d[sr * w + x0 + x * bw / dw];
      if (idx == 0xFF) continue;
      gfx->fillRect(ox + x, oy + y, 1, 1, sil >= 0 ? (uint16_t)sil : (uint16_t)(pal[idx * 2] | (pal[idx * 2 + 1] << 8)));
    }
  }
}

// A ball, the shape the explore screen throws, at any radius.
static void tabBall(int cx, int cy, int r) {
  gfx->fillCircle(cx, cy, r, UI_WHITE);
  for (int dy = -r; dy < 0; dy++) {
    int hw = (int)sqrtf((float)(r * r - dy * dy));
    gfx->drawFastHLine(cx - hw, cy + dy, 2 * hw + 1, 0xE1C4);   // #e03a20
  }
  gfx->fillRect(cx - r, cy - 1, 2 * r + 1, 3, UI_INK);
  gfx->drawCircle(cx, cy, r, UI_INK);
  int b = r / 3 + 1;
  gfx->fillCircle(cx, cy, b + 1, UI_INK);
  gfx->fillCircle(cx, cy, b - 1, UI_WHITE);
}

// Each stop's icon, drawn into a 32 px square centred on (cx, cy). Where the
// game already has a picture of the thing -- your avatar, your creature, a
// badge -- that picture is the icon.
static void tabIcon(int i, int cx, int cy) {
  switch (TILE[i].scr) {
    case SCR_PLAYER:   // PLAYER: you
      drawAvatar(pet.avatar, cx - AVATAR_PX, cy - AVATAR_PX, 2);
      break;
    case SCR_MEDALS:   // TODAY / MEDALS: a medal on its ribbon
      gfx->fillTriangle(cx - 10, cy - 16, cx - 2, cy - 16, cx - 2, cy - 2, 0x4C7A);
      gfx->fillTriangle(cx + 10, cy - 16, cx + 2, cy - 16, cx + 2, cy - 2, 0xE1C4);
      gfx->fillCircle(cx, cy + 5, 11, UI_BAR_WARN);
      gfx->drawCircle(cx, cy + 5, 11, UI_INK);
      gfx->drawCircle(cx, cy + 5, 6, UI_INK);
      break;
    case SCR_PARTY:    // PARTY: three balls
      tabBall(cx - 9, cy + 6, 8);
      tabBall(cx + 9, cy + 6, 8);
      tabBall(cx, cy - 8, 8);
      break;
    case SCR_MAIN: { // HOME: the creature you are raising, or its egg
      const uint8_t *th = petThumb();
      if (th) drawThumbFit(th, cx, cy, 32);
      else drawMap(SPR_EGG, SPRITE_H, cx - SPRITE_W / 2, cy - SPRITE_H / 2, 1, false);
      break;
    }
    case SCR_EXPLORE:   // EXPLORE: the ball the explore screen throws
      tabBall(cx, cy, 14);
      break;
    case SCR_GYM: { // GYMS: the first badge of the ladder
      const BadgeArt *a = badgeArtFor(0, 0);
      if (!a) { gfx->fillCircle(cx, cy, 13, UI_BAR_WARN); gfx->drawCircle(cx, cy, 13, UI_INK); break; }
      for (int r = 0; r < BADGE_PX; r++)
        for (int c = 0; c < BADGE_PX; c++) {
          uint8_t v = a->idx[r * BADGE_PX + c];
          if (v != 0xFF) gfx->fillRect(cx - BADGE_PX / 2 + c, cy - BADGE_PX / 2 + r, 1, 1, a->pal[v]);
        }
      break;
    }
    default:  // POKEDEX: the red book with its blue lens
      uiBoxDraw(cx - 12, cy - 15, 24, 30, 4, 0xE1C4);
      gfx->fillRect(cx - 8, cy - 1, 16, 11, UI_WHITE);
      gfx->drawRect(cx - 8, cy - 1, 16, 11, UI_INK);
      gfx->fillCircle(cx - 4, cy - 8, 4, 0x4C7A);
      gfx->drawCircle(cx - 4, cy - 8, 4, UI_WHITE);
      gfx->fillCircle(cx + 6, cy - 9, 2, UI_BAR_OK);
      break;
  }
}

// Where tab i's label is drawn, in canvas x: centred under its icon, kept
// 4 px inside both edges. Size 2 is UiCanvas's UIF_SMALL.
void uiTabLabelSpan(int i, int *l, int *r) {
  int x, y, w, h;
  uiTabCellRect(i, &x, &y, &w, &h);
  const char *lab = tabLabel(i);
  const int dw = UiCanvas::measureUi(UIF_SMALL, (const uint8_t *)lab, strlen(lab));
  int left = x + w / 2 - dw / 2;
  if (left + dw > LCD_WIDTH - 4) left = LCD_WIDTH - 4 - dw;
  if (left < 4) left = 4;
  *l = left; *r = left + dw;
}

// ANDROID FORK (2026-12 redesign): a red bar, each stop on a dark circle and the
// current one lifted onto a white one. Same cells, same hit areas and the same
// label span as the cream bar it replaced (uiDrawTabBarCream below), so taps and
// tall_test see no difference.
static void uiDrawTabBarCream(int t);
#define TAB_DISC_R 25
static void uiDrawTabBar(int t) {
  if (!forkFeatures()) { uiDrawTabBarCream(t); return; }
  const int top = uiTabBarTop();
  gfx->fillRect(0, top, 466, gPanelH - top, UI_PHONE_RED);
  gfx->fillRect(0, top, 466, 3, UI_INK);
  int16_t fx = -1, fy = -1;
  const bool press = uiPressAt(&fx, &fy) && fy >= top;
  for (int i = 0; i < TILE_COUNT; i++) {
    if (i == t) continue;
    int x, y, w, h;
    uiTabCellRect(i, &x, &y, &w, &h);
    const int cx = x + w / 2, cy = y + 30;
    const bool held = press && fx >= x && fx < x + w;
    gfx->fillCircle(cx, cy, TAB_DISC_R, held ? lerp565(UI_PHONE_NAVY, UI_WHITE, 1, 4) : UI_PHONE_NAVY);
    tabIcon(i, cx, cy);
  }
  // The current stop last, over the others: its lifted disc slides from the
  // stop you left (uiTabPillX()), carrying the icon; the name waits where it
  // is going.
  int x, y, w, h;
  uiTabCellRect(t, &x, &y, &w, &h);
  // (kept inside the bar: the screen above it never changes for the bar's sake)
  const int cy = y + TAB_DISC_R + 3, dx = uiTabPillX(t, x + w / 2);
  gfx->fillCircle(dx, cy + UI_CHUNK_SHADOW, TAB_DISC_R + 2, UI_INK);
  gfx->fillCircle(dx, cy, TAB_DISC_R + 2, UI_INK);
  gfx->fillCircle(dx, cy, TAB_DISC_R - 1, UI_WHITE);
  tabIcon(t, dx, cy);
  const char *lab = tabLabel(t);
  int l, r;
  uiTabLabelSpan(t, &l, &r);
  const int lx = l - ((int)strlen(lab) * 12 - (r - l)) / 2;   // the cursor that draws at l
  gfx->setTextColor(UI_WHITE);
  gfx->setTextSize(2);
  gfx->setCursor(lx, y + 56);
  gfx->print(lab);
}

static void uiDrawTabBarCream(int t) {
  // Under the pull-down menu the bar is still the pet screen's own: the same
  // night colours, and no cream surface of its own.
  const bool onPet = uiCurrentScreen() == SCR_MAIN || uiTabUnderShade();
  const bool dark = onPet && gNight;
  const uint16_t ink = onPet ? inkColor() : UI_INK;   // uiChromeInk(), the shade counted
  const uint16_t mark = dark ? UI_SCROLL_NIGHT : UI_TRACK;
  const int top = uiTabBarTop();
  // Off the pet screen the bar is its own cream surface: explore's ground is
  // dark at any hour, and a label printed straight onto it disappeared. The pet
  // screen's panel already runs under the bar, in its own day or night colour.
  if (!onPet) gfx->fillRect(0, top, 466, gPanelH - top, UI_BG_DAY);
  gfx->drawFastHLine(0, top, 466, mark);
  // The current stop sits on a pill and is the only one named, the way a
  // phone's tab bar marks where you are. A name under all six would need
  // size 1 to fit, which is unreadable on a phone. The pill slides from the
  // stop you left (uiTabPillX()); a finger on another stop greys its place.
  {
    int x, y, w, h;
    uiTabCellRect(t, &x, &y, &w, &h);
    const int px = uiTabPillX(t, x + w / 2);
    int16_t fx, fy;
    if (uiPressAt(&fx, &fy) && fy >= top)
      for (int i = 0; i < TILE_COUNT; i++) {
        int qx, qy, qw, qh;
        uiTabCellRect(i, &qx, &qy, &qw, &qh);
        if (i != t && fx >= qx && fx < qx + qw)
          gfx->fillRoundRect(qx + qw / 2 - 32, qy + 28 - 19, 64, 38, 19, lerp565(mark, onPet && gNight ? UI_BG_NIGHT : UI_BG_DAY, 2, 3));
      }
    gfx->fillRoundRect(px - 32, y + 28 - 19, 64, 38, 19, mark);
  }
  for (int i = 0; i < TILE_COUNT; i++) {
    int x, y, w, h;
    uiTabCellRect(i, &x, &y, &w, &h);
    const int cx = x + w / 2, cy = y + 28;
    tabIcon(i, cx, cy);
    if (i == t) {
      // Clamp on the width the font DRAWS, not the old 12 px a character:
      // UiCanvas centres the proportional text on that monospace box and may
      // overrun it, which ran POKEDEX off the right edge. uiTabLabelSpan() is
      // the one answer, for tall_test too.
      const char *lab = tabLabel(i);
      int l, r;
      uiTabLabelSpan(i, &l, &r);
      const int lx = l - ((int)strlen(lab) * 12 - (r - l)) / 2;   // the cursor that draws at l
      gfx->setTextColor(ink);
      gfx->setTextSize(2);
      gfx->setCursor(lx, y + 52);
      gfx->print(lab);
    }
  }
}

// A tap on the bar: go to that stop. Tapping the one you are on goes to its
// root -- the gym and Pokedex tiles back to their region chooser -- as a phone's
// tab bar does. Refused, not acted on, while something on the tile is waiting
// for an answer: a confirm, an evolution, or choosing who to replace, where
// leaving would discard the creature being handed over.
bool uiTabBarTap(int16_t x, int16_t y) {
  if (!uiTabBarOn() || y < uiTabBarTop()) return false;
  // Under the phone's choice dialog the bar is dimmed with the rest: a tap
  // there is a tap outside the dialog, which onTap() reads as "no".
  if (choiceKind) return false;
  if (pet.ceremony || confirmUntil || partyPick) { sfxPlay(SFX_DENY); uiHaptic(HAPTIC_DENY); return true; }
  for (int i = 0; i < TILE_COUNT; i++) {
    int cx, cy, cw, ch;
    uiTabCellRect(i, &cx, &cy, &cw, &ch);
    if (x < cx || x >= cx + cw) continue;
    if (galleryDetail) galleryPmd.unload();
    menuOpen = false;   // the bar works under the pull-down menu, and leaves it
    uiTileGo(i);
    sfxPlay(SFX_TAP);
    uiHaptic(HAPTIC_TICK);
    return true;
  }
  return true;   // the bar's own pixels never fall through to the screen under it
}

void uiDrawTileDots() {
  int t = uiTabCurrent();
  if (t < 0) return;
  if (uiTabBarOn()) { uiDrawTabBar(t); return; }
  if (uiPolishOn()) return;   // ANDROID FORK: a sheet with no tab bar has its back arrow, not the board's dots
  uint16_t ink = uiChromeInk();
  // Round: the names centred above the dots. Full height: one row along the
  // bottom edge, names at the sides where the swipe that reaches them starts.
  const bool tall = uiTall();
  int navY = 408, dotY = TILE_DOT_Y;
  if (tall) uiBottomNav(&navY, &dotY);
  if (t == TILE_PET) {
    char left[28], right[24];
    snprintf(left, sizeof(left), "< %s", T(S_PARTY));
    snprintf(right, sizeof(right), "%s >", T(S_EXPLORE));
    const size_t lLen = strlen(left), rLen = strlen(right);
    const int lMono = (int)lLen * 12, rMono = (int)rLen * 12;
    const int lW = UiCanvas::measureUi(UIF_SMALL, (const uint8_t *)left, lLen);
    const int rW = UiCanvas::measureUi(UIF_SMALL, (const uint8_t *)right, rLen);
    const int gap = 16;
    const int xLeft = CX - (lW + gap + rW) / 2;
    const int xRight = xLeft + lW + gap;
    gfx->setTextColor(ink);
    gfx->setTextSize(2);
    // full height: the names out at the edges, where the swipe that reaches them starts
    gfx->setCursor((tall ? 18 : xLeft) - (lMono - lW) / 2, navY);
    gfx->print(left);
    gfx->setCursor((tall ? 466 - 18 - rW : xRight) - (rMono - rW) / 2, navY);
    gfx->print(right);
  }
  for (int i = 0; i < TILE_COUNT; i++) {
    int x = CX - (TILE_COUNT - 1) * 13 + i * 26;
    if (i == t) gfx->fillRoundRect(x - 9, dotY - 3, 18, 7, 3, ink);
    else gfx->fillCircle(x, dotY, 3, UI_TRACK);
  }
}

// The arc scrollbar, at 2-4 o'clock, replacing the dot rows the paged screens
// used to carry. A straight bar is at its thinnest exactly where a list is
// longest, and dots show position without showing extent. Both this and the
// rim drag read uiRimTarget(), so they cannot disagree about where you are.
void uiDrawRimBar() {
  float colAt, colLen;
  if (uiStackColumn()) {   // ANDROID FORK: a column's thumb is its band, to scale
    if (!uiStackBar(&colAt, &colLen)) return;
    const int x = 466 - 14, len = RIM_BAR_Y1 - RIM_BAR_Y0;
    int tl = (int)(colLen * len);
    if (tl < 24) tl = 24;
    const int t0 = RIM_BAR_Y0 + (int)((len - tl) * colAt);
    gfx->fillRoundRect(x - 3, RIM_BAR_Y0, 7, len, 3, UI_TRACK);
    gfx->fillRoundRect(x - 3, t0, 7, tl, 3, uiChromeInk());
    return;
  }
  uint8_t n = uiRimPages();
  if (n < 2) return;
  uint8_t p = uiRimPage();
  if (p >= n) p = n - 1;
  int span = RIM_BAR_A1 - RIM_BAR_A0;
  int thumb = span / n;
  if (thumb < 9) thumb = 9;
  int a0 = RIM_BAR_A0 + (span - thumb) * (int)p / (int)(n - 1);
  if (!gPanelRound) {
    // between two views while scrolling: the thumb sits between them too
    a0 += (int)((span - thumb) * uiScrollFrac() / (n - 1));   // a straight bar in the edge strip, same proportions
    const int x = 466 - 14, len = RIM_BAR_Y1 - RIM_BAR_Y0;
    int t0 = RIM_BAR_Y0 + (a0 - RIM_BAR_A0) * len / span, tl = thumb * len / span;
    gfx->fillRoundRect(x - 3, RIM_BAR_Y0, 7, len, 3, UI_TRACK);
    gfx->fillRoundRect(x - 3, t0, 7, tl, 3, uiChromeInk());
    return;
  }
  uiArc(CX, CY, RIM_BAR_R, RIM_BAR_A0, RIM_BAR_A1, 7, UI_TRACK);
  uiArc(CX, CY, RIM_BAR_R, a0, a0 + thumb, 7, uiChromeInk());
}

// Called by every renderer that is on the axis or pages, immediately before it
// flushes. One call, so a screen either has the chrome or visibly does not.
void uiChrome() {
  uiDrawTileDots();
  uiDrawRimBar();
}

uint8_t currentExploreRegion() {
  if (exploreRegion < REGION_COUNT && regionAvailable(exploreRegion)) return exploreRegion;
  uint8_t base = pet.region % REGION_COUNT;
  exploreRegion = regionAvailable(base) ? base : nextAvailableRegion(base);
  return exploreRegion;
}

// Where explore's three controls are, for tall_test: the same layout the draw
// and the tap read.
void uiExploreRects(int *regY, int *regH, int *difY, int *difH, int *btnY, int *btnH) {
  const ExploreLayout L = exploreLayout();
  *regY = L.regY; *regH = L.regH; *difY = L.difY; *difH = L.difH;
  *btnY = L.btnY; *btnH = L.btnH;
}

int8_t exploreRegionHit(int16_t x, int16_t y) {
  const ExploreLayout L = exploreLayout();
  if (y < L.regY || y > L.regY + L.regH ||
      x < L.regX || x > L.regX + L.regW) return 0;
  if (x <= L.regX + EXPLORE_REGION_ARROW_W) return -1;
  if (x >= L.regX + L.regW - EXPLORE_REGION_ARROW_W) return 1;
  return 0;
}

void exploreStepRegion(int8_t step) {
  int region = currentExploreRegion();
  for (uint8_t i = 0; i < REGION_COUNT; i++) {
    region += step < 0 ? -1 : 1;
    if (region < 0) region = REGION_COUNT - 1;
    else if (region >= REGION_COUNT) region = 0;
    if (regionAvailable((uint8_t)region)) {
      exploreRegion = (uint8_t)region;
      return;
    }
  }
}

void renderExplore() {
  if (forkFeatures() && forkExpMode) { renderForkExpedition(); return; }   // ANDROID FORK
  if (forkFeatures() && forkAdvMode) { renderForkAdventure(); return; }    // ANDROID FORK
  const ExploreLayout L = exploreLayout();
  gNight = pet.sleeping || sceneNight();
  if (L.groundY >= 0) uiOrigin(L.groundY - HORIZON);   // full height: the world fills it
  drawScene(sceneBiome(), millis(), gNight);
  if (L.groundY >= 0) uiOrigin(0);

  uiBoxDraw(L.titleX, L.titleY, L.titleW, L.titleH, 14, UI_BG_DAY);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(T(S_EXPLORE)) * 9, L.titleY + (L.titleH - 22) / 2);
  gfx->print(T(S_EXPLORE));
  drawForkExploreTabs();   // ANDROID FORK: the title becomes two tabs; nothing on the board

  drawMap(SPR_ICON_PLAY, 16, CX - 8 * L.iconScale, L.iconY, L.iconScale, false);
  const char *region = REGIONS[currentExploreRegion()].name;
  uiBoxDraw(L.regX, L.regY, L.regW, L.regH, 16, UI_BG_DAY);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  const int arrowY = L.regY + (L.regH - 36) / 2;
  gfx->setCursor(L.regX + 38, arrowY);
  gfx->print("<");
  gfx->setCursor(L.regX + L.regW - 56, arrowY);
  gfx->print(">");
  gfx->setTextSize(strlen(region) <= 10 ? 3 : 2);
  int regionCharHalf = strlen(region) <= 10 ? 9 : 6;
  gfx->setCursor(CX - (int)strlen(region) * regionCharHalf,
                 arrowY + (strlen(region) <= 10 ? 0 : 6));
  gfx->print(region);

  const char *dif = T(exploreHard ? S_HARD : S_EASY);
  int dw = (int)strlen(dif) * 12 + 48;
  if (dw < 140) dw = 140;
  if (L.groundY >= 0 && dw < 220) dw = 220;
  uiPillDraw(CX - dw / 2, L.difY, dw, L.difH, 12, exploreHard ? UI_BAR_BAD : UI_TRACK);
  gfx->setTextColor(exploreHard ? UI_BG_DAY : UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(dif) * 6, L.difY + (L.difH - 16) / 2);
  gfx->print(dif);

  bool live = !pet.isEgg() && pet.ceremony == CER_NONE;
  uiBoxDrawL(L.btnX, L.btnY, L.btnW, L.btnH,
                     16, live ? UI_BAR_OK : UI_TRACK, live ? UI_INK : UI_INK_SOFT);
  gfx->setTextColor(live ? UI_WHITE : UI_INK_SOFT);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(T(S_EXPLORE)) * 9, L.btnY + (L.btnH - 24) / 2);
  gfx->print(T(S_EXPLORE));
  uiChrome();
  gfx->flush();
}

// ---------- ANDROID FORK: expeditions (fork.h section 8) ----------
//
// Explore's title becomes two tabs, EXPLORE and EXPEDITION, and the second
// reuses explore's own layout: the region row picks the SITE, the difficulty
// pill the LENGTH, and the big button SENDS. The scene behind is the site's.
// None of it exists on the board: every entry point asks forkFeatures().

// The clock the countdown runs on: the phone's own, since the game's is only
// refreshed every 30 s and a countdown that jumps by half a minute reads as
// broken. The game's when there is none.
static uint32_t forkExpNow() {
  const uint32_t e = rtcEpoch();
  return e ? e : pet.lastSeenEpoch;
}

// Which tab a point is on: 0 explore, 1 expedition, 2 adventure, -1 none.
static int8_t forkExploreTabAt(int16_t x, int16_t y) {
  const ExploreLayout L = exploreLayout();
  if (y < L.titleY || y > L.titleY + L.titleH || x < L.titleX || x > L.titleX + L.titleW) return -1;
  const int t = (x - L.titleX) * 3 / L.titleW;
  return (int8_t)(t > 2 ? 2 : t);
}
static uint8_t forkExploreTab() { return forkAdvMode ? 2 : (forkExpMode ? 1 : 0); }
// Where tab i is drawn, for a test to aim at (CLAUDE.md, "A test that keeps
// its own copy of a LAYOUT": exped_test once tapped x=300, the old right half).
void uiExploreTabRect(int i, int *x, int *y, int *w, int *h) {
  const ExploreLayout L = exploreLayout();
  *w = L.titleW / 3; *h = L.titleH; *x = L.titleX + i * *w; *y = L.titleY;
}

void drawForkExploreTabs() {
  if (!forkFeatures()) return;
  const ExploreLayout L = exploreLayout();
  const int half = L.titleW / 3;   // a third each; "half" from when there were two
  gfx->fillRoundRect(L.titleX, L.titleY, L.titleW, L.titleH, 14, UI_BG_DAY);
  gfx->fillRoundRect(L.titleX + forkExploreTab() * half, L.titleY, half, L.titleH, 14, UI_INK);
  gfx->drawRoundRect(L.titleX, L.titleY, L.titleW, L.titleH, 14, UI_INK);
  const char *lab[3] = { T(S_EXPLORE), FT(FS_EXP_TITLE), FT(FS_ADV_TITLE) };
  for (int i = 0; i < 3; i++) {
    const bool on = i == forkExploreTab();
    int ts = 3;
    while (ts > 1 && (int)strlen(lab[i]) * 6 * ts > half - 16) ts--;
    gfx->setTextSize(ts);
    gfx->setTextColor(on ? UI_BG_DAY : UI_INK);
    gfx->setCursor(L.titleX + i * half + half / 2 - (int)strlen(lab[i]) * 3 * ts,
                   L.titleY + (L.titleH - 8 * ts) / 2);
    gfx->print(lab[i]);
  }
}

// Why the button is grey, or null when it can go.
static const char *forkExpWhyNot(uint8_t why) {
  switch (why) {
    case FORK_EXP_OK:     return nullptr;
    case FORK_EXP_ASLEEP: return FT(FS_EXP_ASLEEP);
    case FORK_EXP_SICK:   return FT(FS_EXP_SICKNO);
    case FORK_EXP_TIRED:  return FT(FS_EXP_TIRED);
    default:              return FT(FS_EXP_SEND);   // greyed with no reason worth giving
  }
}

static void forkExpBackIn(char *b, size_t n) {
  const uint32_t left = forkExpSecondsLeft(forkExpNow());
  snprintf(b, n, FT(FS_EXP_BACK_IN_FMT), (unsigned)(left / 60), (unsigned)(left % 60));
}

// A centred line at size ts, dropping a size while it is too wide for w.
static void forkExpLine(const char *t, int y, int ts, int w) {
  while (ts > 1 && (int)strlen(t) * 6 * ts > w) ts--;
  gfx->setTextSize(ts);
  gfx->setCursor(CX - (int)strlen(t) * 3 * ts, y);
  gfx->print(t);
}

void renderForkExpedition() {
  const ExploreLayout L = exploreLayout();
  const bool away = forkAway(pet);
  const uint8_t site = away ? forkData.st.expSite : forkExpSite;
  const uint8_t len = away ? forkData.st.expLen : forkExpLen;
  gNight = pet.sleeping || sceneNight();
  if (L.groundY >= 0) uiOrigin(L.groundY - HORIZON);
  drawScene(forkExpBiome(site), millis(), gNight);
  if (L.groundY >= 0) uiOrigin(0);
  drawForkExploreTabs();

  char b[40];
  // the middle: what walking earns, or the countdown while it is out
  const int cy = L.iconY + 8 * L.iconScale;
  const uint16_t ink = gNight ? UI_INK_NIGHT : UI_INK;
  gfx->setTextColor(ink);
  if (away) {
    forkExpLine(forkExpSiteName(site), cy - 34, 3, L.regW);
    forkExpBackIn(b, sizeof(b));
    forkExpLine(b, cy + 6, 3, L.regW);
  } else {
    snprintf(b, sizeof(b), FT(FS_EXP_WALK_FMT), (unsigned)FORK_EXP_WALK[len]);
    forkExpLine(b, cy - 8, 2, L.regW);
  }

  // the site row, explore's region row
  uiBoxDraw(L.regX, L.regY, L.regW, L.regH, 16, UI_BG_DAY);
  gfx->setTextColor(UI_INK);
  const int arrowY = L.regY + (L.regH - 24) / 2;
  if (!away) {
    gfx->setTextSize(3);
    gfx->setCursor(L.regX + 38, arrowY);
    gfx->print("<");
    gfx->setCursor(L.regX + L.regW - 56, arrowY);
    gfx->print(">");
  }
  forkExpLine(forkExpSiteName(site), arrowY, 3, L.regW - 2 * EXPLORE_REGION_ARROW_W);

  // the length pill, explore's difficulty pill
  snprintf(b, sizeof(b), FT(FS_EXP_MIN_FMT), (unsigned)FORK_EXP_MINUTES[len]);
  char cost[20];
  snprintf(cost, sizeof(cost), FT(FS_EXP_ENERGY_FMT), (unsigned)FORK_EXP_ENERGY[len]);
  strncat(b, "  ", sizeof(b) - strlen(b) - 1);
  strncat(b, cost, sizeof(b) - strlen(b) - 1);
  int dw = (int)strlen(b) * 12 + 48;
  if (L.groundY >= 0 && dw < 220) dw = 220;
  if (dw > L.regW) dw = L.regW;
  uiPillDraw(CX - dw / 2, L.difY, dw, L.difH, 12, away ? UI_TRACK : UI_BAR_WARN);
  gfx->setTextColor(UI_INK);
  forkExpLine(b, L.difY + (L.difH - 16) / 2, 2, dw - 16);

  // the button
  const uint8_t why = forkExpCanSend(pet, len, forkExpNow());
  const bool live = why == FORK_EXP_OK;
  uiBoxDrawL(L.btnX, L.btnY, L.btnW, L.btnH, 16, live ? UI_BAR_OK : UI_TRACK, live ? UI_INK : UI_INK_SOFT);
  gfx->setTextColor(live ? UI_WHITE : UI_INK_SOFT);
  const char *lab = live ? FT(FS_EXP_SEND) : forkExpWhyNot(why);
  if (away) { forkExpBackIn(b, sizeof(b)); lab = b; }
  forkExpLine(lab, L.btnY + (L.btnH - 24) / 2, 3, L.btnW - 24);
  uiChrome();
  gfx->flush();
}

bool forkExploreTap(int16_t x, int16_t y) {
  if (!forkFeatures()) return false;
  const int8_t tab = forkExploreTabAt(x, y);
  if (tab >= 0) {
    if (tab != forkExploreTab()) { forkExpMode = tab == 1; forkAdvMode = tab == 2; sfxPlay(SFX_TAP); }
    return true;
  }
  if (forkAdvMode) return forkAdvTap(x, y);
  if (!forkExpMode) return false;
  // Everything below is the expedition tab's; nothing falls through to explore.
  const bool away = forkAway(pet);
  const ExploreLayout L = exploreLayout();
  const int8_t step = exploreRegionHit(x, y);
  if (step) {
    if (away) { sfxPlay(SFX_DENY); return true; }
    forkExpSite = (uint8_t)((forkExpSite + FORK_EXP_SITES + step) % FORK_EXP_SITES);
    sfxPlay(SFX_TAP);
    return true;
  }
  if (y >= L.difY && y <= L.difY + L.difH) {
    if (away) { sfxPlay(SFX_DENY); return true; }
    forkExpLen = (uint8_t)((forkExpLen + 1) % FORK_EXP_LENS);
    sfxPlay(SFX_TAP);
    return true;
  }
  if (x >= L.btnX - EXPLORE_BTN_PAD && x <= L.btnX + L.btnW + EXPLORE_BTN_PAD &&
      y >= L.btnY - EXPLORE_BTN_PAD && y <= L.btnY + L.btnH + EXPLORE_BTN_PAD) {
    if (!forkExpSend(pet, forkExpSite, forkExpLen, forkExpNow())) { sfxPlay(SFX_DENY); return true; }
    sfxPlay(SFX_TAP);
    exploreOpen = false;   // back to the pet screen, which now shows it gone
    return true;
  }
  return true;
}

// Where the creature stands while it is out: a sign with where it went and
// when it is back. drawPet() calls it, in whatever origin the screen set.
void drawForkAway() {
  const uint16_t ink = gNight ? UI_INK_NIGHT : UI_INK;
  const int w = 300, hgt = 100, x = CX - w / 2, y = PET_CY - hgt / 2;
  // a post into the ground, then the board on it
  gfx->fillRect(CX - 6, y + hgt, 12, PET_GROUND - (y + hgt), 0x8A22);
  gfx->fillRoundRect(x, y, w, hgt, 14, gNight ? UI_BG_NIGHT : UI_BG_DAY);
  gfx->drawRoundRect(x, y, w, hgt, 14, ink);
  gfx->setTextColor(ink);
  forkExpLine(forkExpSiteName(forkData.st.expSite), y + 16, 3, w - 20);
  char b[32];
  forkExpBackIn(b, sizeof(b));
  forkExpLine(b, y + 62, 2, w - 20);
}

// ---------- ANDROID FORK: adventures (fork_adv.h, plan Phase 12c) ----------
//
// Explore's third tab. The run itself lives in fork_adv.cpp (gAdv) and is
// saved after every step, so these screens only DRAW its phase and turn taps
// into its calls: nothing here holds run state that a killed app would lose.
// The narration and the give-up confirmation are the only things kept here,
// and both are allowed to vanish.
//
// None of it exists on the board: the tab is only drawn, and only answers,
// with forkFeatures() on.

uint8_t forkAdvDiff = RAID_EASY;          // the idle tab's choice, not saved
static bool advMega = false;              // the fight's TRANSFORM toggle
static uint64_t advSureUntil = 0;         // GIVE UP asked once; a second tap within this
// A screen that replaces another under the same finger must not take the taps
// meant for the one before. Found on the S24: tapping a move fast carried into
// the catch screen and pressed SWAP; and the idle tab's START sits where the
// keep's DONE was, so a double tap on DONE started (and paid for) a second run.
// So every adventure tap waits this long after a fight or a run ends. A run that
// costs coins asks twice anyway, as GIVE UP does.
static uint64_t advQuietUntil = 0;
static uint64_t advPayUntil = 0;
// Defined further down; declared here for arduino-cli, which does not always
// auto-prototype (the emulator's proto.h would hide a missing one).
int drawTypeChip(int x, int y, uint8_t type);
int drawTypeChip(int x, int y, uint8_t type, int s);
void drawPmdActFit(PmdMon &m, uint8_t actId, int cx, int groundY, uint32_t t, bool loop, bool sil,
                   uint8_t maxS, int fitH, int capH);
static int16_t advKeepPick = -1;          // KEEP: -1 nothing chosen yet, a catch, or ADV_KEEP_NONE
#define ADV_LINES 40
#define ADV_LINE_LEN 36
static char advLine[ADV_LINES][ADV_LINE_LEN];
static uint8_t advLineN = 0;              // the lines of the event on screen
static char advNote[40] = "";             // the last thing the run said outside a fight
// 12e part 3, with other players. A guest's lobby pick, shown until the host's
// state confirms it; and which button the pay confirmation is for (START or HOST).
static int8_t advNetLoan = -1;
static uint8_t advPayFor = 0;
static const char *advMyName() { return pet.trainerName[0] ? pet.trainerName : "TRAINER"; }
// Connected to other players in this run: every choice goes through gRaid.
static bool advNet() { return gRaid.state == RNET_IN && gAdv.net.role != ADV_SOLO; }

static void advSay(const char *fmt, ...) {
  if (advLineN >= ADV_LINES) return;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(advLine[advLineN++], ADV_LINE_LEN, fmt, ap);
  va_end(ap);
}

// Who an actor is, by seat or the boss.
static const Combatant &advActor(uint8_t who) {
  const RaidBattle &b = gAdv.battle;
  return who == RAID_BOSS_ACTOR ? b.boss.mon : b.seat[who < RAID_SEATS ? who : 0].mon;
}

// One event as lines, with upstream's battle wording wherever it has one. None
// for an action that did nothing worth saying (asleep, recharging).
static void advEventLines(const RaidEvent &e) {
  advLineN = 0;
  const Combatant &a = advActor(e.actor), &tg = advActor(e.target);
  if (e.transformed) {
    const uint8_t f = gAdv.battle.seat[e.actor < RAID_SEATS ? e.actor : 0].form;
    advSay(FT(FS_ADV_BECAME_FMT), a.name, forkForm(f) ? forkForm(f)->label : "");
    return;
  }
  if (e.revived) { advSay(FT(FS_ADV_REVIVED_FMT), a.name); return; }
  if (e.endTurn) {
    if (e.log.damage) advSay(FT(FS_ADV_HURT_FMT), a.name);
  } else {
    const TurnLog &lg = e.log;
    if (lg.skipped) return;
    if (lg.hurtSelf) advSay("%s", T(S_BTL_HURTSELF));
    else {
      if (lg.move) advSay(T(S_BTL_USED), a.name, moveName(lg.move));
      if (lg.missed) advSay(T(S_BTL_MISS), a.name);
      else if (lg.immune) advSay("%s", T(S_BTL_IMMUNE));
      else if (e.shielded) {
        advSay(FT(FS_ADV_SHIELDS_HIT_FMT), (unsigned)e.shieldsBroken);
        if (e.staggered) advSay("%s", FT(FS_ADV_STAGGER));
      } else {
        if (lg.crit) advSay("%s", T(S_BTL_CRIT));
        if (lg.damage && lg.effPct > 100) advSay("%s", T(S_BTL_SUPER));
        else if (lg.damage && lg.effPct < 100) advSay("%s", T(S_BTL_WEAK));
        if (lg.inflicted && lg.inflicted < 7) {
          static const StrId AIL_STR[] = { S_AIL_PARA, S_AIL_PARA, S_AIL_BURN, S_AIL_POISON,
                                           S_AIL_SLEEP, S_AIL_FREEZE, S_AIL_CONFUSE };
          advSay(T(S_BTL_STATUS), tg.name, T(AIL_STR[lg.inflicted]));
        }
        if (lg.targetFainted) advSay(T(S_BTL_FAINT), tg.name);
      }
    }
  }
  if (e.barrier) advSay("%s", FT(FS_ADV_SHIELDS_UP));
  for (uint8_t h = 0; h < e.heartsLost; h++) advSay("%s", FT(FS_ADV_HEART));
}

// --- layout -----------------------------------------------------------------

struct AdvLayout {
  int top, bot;        // the run's own area, under the tabs and above the nav
  int x, w;            // its columns
};
static AdvLayout advLayout() {
  const ExploreLayout E = exploreLayout();
  AdvLayout L;
  L.top = E.titleY + E.titleH + 12;
  if (uiTallFor(SCR_EXPLORE)) {
    int navY, dotY;
    uiBottomNav(&navY, &dotY);
    L.bot = navY - 12;
  } else {
    L.bot = 466 - 30;
  }
  L.x = E.titleX;
  L.w = E.titleW;
  return L;
}

// The lowest row: GIVE UP in a run, which asks twice.
static void advGiveUpRect(int *x, int *y, int *w, int *h) {
  const AdvLayout L = advLayout();
  *w = 200; *h = 48; *x = CX - 100; *y = L.bot - *h;
}

// Heart `i`'s place in the header (the middle of its two circles).
static void advHeartAt(uint8_t i, int *x, int *y) {
  const AdvLayout L = advLayout();
  *x = L.x + 26 + i * 36;
  *y = L.top + 26;
}

// A heart: two circles over a point. `r` is the circles' radius, 7 in the
// header. `side` < 0 draws only its left half, > 0 only its right.
static void advHeart(int hx, int hy, int r, uint16_t c, int side = 0) {
  const int o = r * 6 / 7, w = r * 13 / 7, t = r * 2 / 7, d = r * 18 / 7;
  if (side <= 0) {
    gfx->fillCircle(hx - o, hy, r, c);
    gfx->fillTriangle(hx - w, hy + t, hx, hy + t, hx, hy + d, c);
  }
  if (side >= 0) {
    gfx->fillCircle(hx + o, hy, r, c);
    gfx->fillTriangle(hx, hy + t, hx + w, hy + t, hx, hy + d, c);
  }
}

// --- 12l. around the fight: the intro, the catch, the stage ----------------------
//
// Each phase of a run used to cut to the next: a door tap jumped straight to
// the move grid, a catch was a screen that simply appeared, and the stage
// number changed in place. Now the screen notices the run change phase
// (advFxObserve(), from the render, so a guest sees what its host decided the
// same way) and plays the step between:
//  - INTRO, door -> fight: the door picked swings open on the foe's shape,
//    the foe drops in at an ordinary size, lands, grows to Dynamax size in its
//    aura, and "A wild X appeared!" shows where the moves will be. The final
//    stage has no doors, so its intro starts at the drop.
//  - CATCH, fight -> catch (after the winning turn has played): a ball is
//    thrown, the creature goes into it as a white shape, it falls, wobbles
//    three times and clicks, and then the swap choice appears.
//  - STAGE, whenever the stage moves on: the old number slides up and out, the
//    new one in, and the header and its hearts bump.
// A tap finishes an intro or a catch; 2X halves them, solo only. Nothing here
// is saved: a run resumed after a restart opens on its phase without them.
enum : uint8_t { ADV_FX_NONE, ADV_FX_INTRO, ADV_FX_CATCH };
#define ADV_DOOR_OPEN_MS 700    // the intro's door, when there is one
#define ADV_DROP_MS      450    // the intro after it: the drop,
#define ADV_LAND_MS      600    //   landing,
#define ADV_GROWN_MS     1100   //   grown,
#define ADV_INTRO_MS     1700   //   and the banner until here
#define ADV_THROW_MS     600    // the catch: the throw,
#define ADV_INBALL_MS    900    //   into the ball,
#define ADV_FALL_END_MS  1200   //   the fall,
#define ADV_WOBBLE_MS    350    //   three wobbles of this,
#define ADV_CLICK_MS     2250   //   the click
#define ADV_CATCH_MS     2650
#define ADV_STAGE_MS     900
static uint8_t advFx = ADV_FX_NONE;
static uint32_t advFxFrom = 0;
static bool advFxDoor = false;           // the intro opens with the door
static uint8_t advFxBeat = 0;            // the catch's sounds already played
static uint32_t advStageFxFrom = 0;      // 0: no stage change on screen
static uint8_t advStageFxOld = 0;
static uint8_t advSeenPhase = 0xFF, advSeenStage = 0;   // 0xFF: nothing seen yet
static uint8_t advPlaySpeed();
static bool advPlayOn = false;

static uint32_t advFxLen() {
  return advFx == ADV_FX_CATCH ? ADV_CATCH_MS : (advFxDoor ? ADV_DOOR_OPEN_MS : 0) + ADV_INTRO_MS;
}
// ms into the step on screen, at 1X; it ends itself when it has run.
static uint32_t advFxT() {
  if (!advFx) return 0;
  const uint32_t t = (millis() - advFxFrom) * advPlaySpeed();
  if (t >= advFxLen()) { advFx = ADV_FX_NONE; return 0; }
  return t;
}
// The intro's clock after its door: -1 when there is no intro, or it is
// still at the door.
static int advIntroT() {
  if (advFx != ADV_FX_INTRO) return -1;
  const uint32_t t = advFxT(), d = advFxDoor ? ADV_DOOR_OPEN_MS : 0;
  if (advFx != ADV_FX_INTRO || t < d) return -1;
  return (int)(t - d);
}

static void advFxObserve() {
  if (advPlayOn) return;   // a fight's last turn plays out first
  const uint8_t ph = gAdv.phase, st = gAdv.stage;
  if (ph == advSeenPhase && st == advSeenStage) return;
  const uint8_t was = advSeenPhase, wasStage = advSeenStage;
  advSeenPhase = ph;
  advSeenStage = st;
  if (was == 0xFF) return;   // the first frame: what is on screen is where we are
  const uint32_t now = millis() ? millis() : 1;
  advFx = ADV_FX_NONE;
  if (ph == ADV_FIGHT && (was == ADV_DOOR || was == ADV_CATCH)) {
    advFx = ADV_FX_INTRO;
    advFxDoor = was == ADV_DOOR;
  } else if (was == ADV_FIGHT && (ph == ADV_CATCH || (ph == ADV_KEEP && gAdv.won))) {
    // The final boss is caught the same way, before KEEP ONE lists it.
    advFx = ADV_FX_CATCH;
  }
  advFxFrom = now;
  advFxBeat = 0;
  if (st == wasStage + 1 && ph != ADV_KEEP && ph != ADV_IDLE) {
    advStageFxFrom = now;
    advStageFxOld = wasStage;
  }
}

// What the header drew last frame, for advround_test.
static int advStageOldDy = -1, advStageNewDy = 0, advHeartsBumped = 0;
static bool advHdrFlash = false, advBossBadge = false;
static void advSpeedRect(int *x, int *y, int *w, int *h);

// The header every phase of a run shares: hearts, the stage, and the boss as
// a silhouette (in the fight it is drawn in full instead). Returns its bottom.
static int advDrawHeader(bool bossShown, uint8_t hearts, uint8_t stage) {
  const AdvLayout L = advLayout();
  const int y = L.top, h = 84;
  uint32_t sT = ADV_STAGE_MS;
  if (advStageFxFrom) {
    sT = (millis() - advStageFxFrom) * advPlaySpeed();
    if (sT >= ADV_STAGE_MS) advStageFxFrom = 0;
  }
  const bool moving = sT < ADV_STAGE_MS;
  advStageOldDy = -1;
  advStageNewDy = 0;
  advHeartsBumped = 0;
  advHdrFlash = false;
  advBossBadge = false;
  uiBoxDraw(L.x, y, L.w, h, 14, UI_BG_DAY);
  if (moving && sT < 320) {   // the bump: a ring leaving the header
    const int g = (int)sT / 40;
    gfx->drawRoundRect(L.x - 1 - g, y - 1 - g, L.w + 2 + 2 * g, h + 2 + 2 * g, 15 + g, UI_BAR_WARN);
    gfx->drawRoundRect(L.x - 2 - g, y - 2 - g, L.w + 4 + 2 * g, h + 4 + 2 * g, 16 + g, UI_BAR_WARN);
    advHdrFlash = true;
  }
  for (uint8_t i = 0; i < RAID_HEARTS; i++) {
    int hx, hy;
    advHeartAt(i, &hx, &hy);
    int r = 7;
    const int local = (int)sT - 120 - i * 70;
    if (moving && local >= 0 && local < 240) {   // each heart bumps in turn
      r += (int)(3.5f * sinf(3.14159f * local / 240));
      advHeartsBumped++;
    }
    advHeart(hx, hy - (r - 7), r, i < hearts ? UI_BAR_BAD : UI_TRACK);
  }
  char b[24];
  gfx->setTextSize(2);
  const uint16_t bg = UI_BG_DAY;
  if (moving) {
    // The old number slides up and fades, the new one slides up into place.
    const int u1 = sT < 350 ? (int)sT * 255 / 350 : 255;
    const int u2 = sT < 250 ? 0 : sT > 600 ? 255 : ((int)sT - 250) * 255 / 350;
    if (u1 < 255) {
      snprintf(b, sizeof(b), FT(FS_ADV_STAGE_FMT), (unsigned)(advStageFxOld + 1), (unsigned)ADV_STAGES);
      advStageOldDy = 14 * u1 / 255;
      gfx->setTextColor(lerp565(UI_INK, bg, u1, 255));
      gfx->setCursor(L.x + 14, y + h - 26 - advStageOldDy);
      gfx->print(b);
    }
    advStageNewDy = 8 - 8 * u2 / 255;   // from just under its place, inside the header
    snprintf(b, sizeof(b), FT(FS_ADV_STAGE_FMT), (unsigned)(stage + 1), (unsigned)ADV_STAGES);
    gfx->setTextColor(lerp565(bg, UI_INK, u2, 255));
    gfx->setCursor(L.x + 14, y + h - 26 + advStageNewDy);
    gfx->print(b);
  } else {
    snprintf(b, sizeof(b), FT(FS_ADV_STAGE_FMT), (unsigned)(stage + 1), (unsigned)ADV_STAGES);
    gfx->setTextColor(UI_INK);
    gfx->setCursor(L.x + 14, y + h - 26);
    gfx->print(b);
  }
  if (bossShown && stage == ADV_STAGES - 1) {
    // The final fight: the boss is below in full, and a badge says this is it,
    // where the silhouette waited (left of 2X when that is there).
    const char *lab = FT(FS_ADV_BOSS);
    const int bw = (int)strlen(lab) * 12 + 44, bh = 34;
    int right = L.x + L.w - 14;
    if (!advNet()) { int sx, sy, sw, sh; advSpeedRect(&sx, &sy, &sw, &sh); right = sx - 12; }
    const int bx = right - bw, by = y + (h - bh) / 2;
    uiBoxDraw(bx, by, bw, bh, 10, UI_BAR_BAD);
    // a crown: three points over a band
    const int cx = bx + 18, cy = by + bh / 2 + 5;
    gfx->fillRect(cx - 9, cy - 3, 18, 5, UI_BAR_WARN);
    gfx->fillTriangle(cx - 9, cy - 3, cx - 9, cy - 12, cx - 4, cy - 3, UI_BAR_WARN);
    gfx->fillTriangle(cx - 4, cy - 3, cx, cy - 13, cx + 4, cy - 3, UI_BAR_WARN);
    gfx->fillTriangle(cx + 4, cy - 3, cx + 9, cy - 12, cx + 9, cy - 3, UI_BAR_WARN);
    gfx->setTextColor(UI_WHITE);
    gfx->setCursor(bx + 34, by + (bh - 16) / 2);
    gfx->print(lab);
    advBossBadge = true;
  }
  if (!bossShown) {   // the boss, waiting at the end
    const uint8_t *th = thumbs.get(gAdv.boss.dex);
    const int bx = L.x + L.w - 70;
    if (th) drawThumbFit(th, bx, y + h / 2 - 8, 54, INK_K);
    gfx->setTextSize(1);
    gfx->setTextColor(UI_INK);
    gfx->setCursor(bx - (int)strlen(FT(FS_ADV_BOSS)) * 3, y + h - 14);
    gfx->print(FT(FS_ADV_BOSS));
  }
  return y + h;
}

static void advDrawGiveUp() {
  int x, y, w, h;
  advGiveUpRect(&x, &y, &w, &h);
  const bool sure = deadlinePending(advSureUntil);
  uiBoxDraw(x, y, w, h, 12, sure ? UI_BAR_BAD : UI_TRACK);
  gfx->setTextColor(sure ? UI_WHITE : UI_INK);
  forkExpLine(sure ? FT(FS_ADV_SURE) : FT(FS_ADV_GIVEUP), y + (h - 16) / 2, 2, w - 12);
}

// A creature's thumbnail fitted to a box, or its silhouette.
static void advThumb(int16_t dex, int cx, int cy, int box) {
  const uint8_t *th = thumbs.get(dex);
  if (th) drawThumbFit(th, cx, cy, box);
}

// One seat or creature as a row: thumbnail, name, form chip, HP bar.
static void advMonRow(const Combatant &c, uint8_t form, int x, int y, int w, int h, bool mine, bool hpBar) {
  uiBoxDrawL(x, y, w, h, 10, mine ? UI_BG_DAY : UI_TRACK, mine ? UI_INK : UI_INK_SOFT);
  advThumb(c.dex, x + h / 2 + 4, y + h / 2, h - 8);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(x + h + 12, y + 8);
  gfx->print(c.name);
  int cx = x + h + 12;
  const int ty = y + h - 22;
  const DexEntry &d = DEX_TBL[c.dex];
  const uint8_t t1 = c.typed ? c.type1 : d.type1, t2 = c.typed ? c.type2 : d.type2;
  cx += drawTypeChip(cx, ty, t1) + 4;
  if (t2 != T_NONE && t2 != t1) cx += drawTypeChip(cx, ty, t2) + 4;
  if (form && forkForm(form)) {
    gfx->setTextSize(1);
    gfx->setTextColor(UI_BAR_BAD);
    gfx->setCursor(cx + 4, ty + 4);
    gfx->print(forkForm(form)->label);
  }
  if (!hpBar) return;
  const int bw = 120, bx = x + w - bw - 12, by = y + h / 2 - 6;
  gfx->fillRoundRect(bx, by, bw, 12, 6, UI_TRACK);
  const int fw = c.maxHp ? (int)((uint32_t)bw * c.hp / c.maxHp) : 0;
  const uint16_t col = c.hp * 4 > c.maxHp * 2 ? UI_BAR_OK : (c.hp * 4 > c.maxHp ? UI_BAR_WARN : UI_BAR_BAD);
  if (fw) gfx->fillRoundRect(bx, by, fw, 12, 6, col);
  char hp[16];
  snprintf(hp, sizeof(hp), "%u/%u", c.hp, c.maxHp);
  gfx->setTextSize(1);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setCursor(bx, by + 16);
  gfx->print(hp);
}

// --- IDLE: choose a difficulty and start --------------------------------------

static uint32_t advToday() { return forkExpNow() / 86400; }

static void advDiffRect(uint8_t i, int *x, int *y, int *w, int *h) {
  const ExploreLayout E = exploreLayout();
  *w = (E.regW - 2 * 12) / 3; *h = E.regH;
  *x = E.regX + i * (*w + 12); *y = E.regY;
}

// HOST and JOIN, side by side above the difficulties: only on a phone with a
// network to play over (forkRaidOn()), so the board and the tests draw the
// tab exactly as before.
static void advFriendRect(uint8_t i, int *x, int *y, int *w, int *h) {
  const ExploreLayout E = exploreLayout();
  *h = 80; *w = (E.regW - 12) / 2;
  *x = E.regX + i * (*w + 12); *y = E.regY - 24 - *h;
}

static void renderAdvIdle() {
  const ExploreLayout E = exploreLayout();
  const AdvLayout L = advLayout();
  const uint16_t ink = UI_INK;
  uiBoxDraw(L.x, L.top + 20, L.w, advNote[0] ? 136 : 100, 14, UI_BG_DAY);
  gfx->setTextColor(ink);
  forkExpLine(FT(FS_ADV_BLURB1), L.top + 40, 3, L.w - 20);
  forkExpLine(FT(FS_ADV_BLURB2), L.top + 84, 2, L.w - 20);
  for (uint8_t i = 0; i < RAID_DIFFS; i++) {
    int x, y, w, h;
    advDiffRect(i, &x, &y, &w, &h);
    const bool on = i == forkAdvDiff;
    uiBoxDraw(x, y, w, h, 14, on ? (i == RAID_HARD ? UI_BAR_BAD : UI_BAR_WARN) : UI_BG_DAY);
    gfx->setTextColor(on && i == RAID_HARD ? UI_WHITE : UI_INK);
    const char *n = FT((FStrId)(FS_ADV_EASY + i));
    int ts = 2;
    while (ts > 1 && (int)strlen(n) * 6 * ts > w - 8) ts--;
    gfx->setTextSize(ts);
    gfx->setCursor(x + w / 2 - (int)strlen(n) * 3 * ts, y + h / 2 - 18);
    gfx->print(n);
    char lv[12];
    snprintf(lv, sizeof(lv), "LV %u", (unsigned)raidRules(i).level);
    gfx->setTextSize(2);
    gfx->setCursor(x + w / 2 - (int)strlen(lv) * 6, y + h / 2 + 6);
    gfx->print(lv);
  }
  const uint32_t cost = advStartCost(advToday());
  char b[40];
  if (cost) snprintf(b, sizeof(b), FT(FS_ADV_COST_FMT), (unsigned)cost, (unsigned long)forkData.st.coins);
  else snprintf(b, sizeof(b), "%s", FT(FS_ADV_FREE));
  int dw = E.regW;
  uiPillDraw(CX - dw / 2, E.difY, dw, E.difH, 12, cost ? UI_TRACK : UI_BAR_OK);
  gfx->setTextColor(cost ? UI_INK : UI_WHITE);
  forkExpLine(b, E.difY + (E.difH - 16) / 2, 2, dw - 16);
  const bool live = forkData.st.coins >= cost;
  uiBoxDrawL(E.btnX, E.btnY, E.btnW, E.btnH, 16, live ? UI_BAR_OK : UI_TRACK, live ? UI_INK : UI_INK_SOFT);
  gfx->setTextColor(live ? UI_WHITE : UI_INK_SOFT);
  const bool asking = cost && deadlinePending(advPayUntil);
  forkExpLine(!live ? FT(FS_NO_COINS) : (asking && advPayFor == 0 ? FT(FS_ADV_SURE) : FT(FS_ADV_START)),
              E.btnY + (E.btnH - 24) / 2, 3, E.btnW - 24);
  if (forkRaidOn()) {
    for (uint8_t i = 0; i < 2; i++) {
      int x, y, w, h;
      advFriendRect(i, &x, &y, &w, &h);
      uiBoxDrawL(x, y, w, h, 16, live ? UI_BG_DAY : UI_TRACK, live ? UI_INK : UI_INK_SOFT);
      gfx->setTextColor(live ? UI_INK : UI_INK_SOFT);
      const char *lab = i == 0 ? (asking && advPayFor == 1 ? FT(FS_ADV_SURE) : FT(FS_RAID_HOST))
                               : FT(FS_RAID_JOIN);
      int ts = 3;
      while (ts > 1 && (int)strlen(lab) * 6 * ts > w - 16) ts--;
      gfx->setTextSize(ts);
      gfx->setCursor(x + w / 2 - (int)strlen(lab) * 3 * ts, y + h / 2 - 4 * ts);
      gfx->print(lab);
    }
    int x, y, w, h;
    advFriendRect(0, &x, &y, &w, &h);
    gfx->setTextColor(UI_WHITE);
    forkExpLine(FT(FS_RAID_FRIENDS), y - 24, 2, E.regW);
  }
  if (advNote[0]) {
    gfx->setTextColor(ink);
    forkExpLine(advNote, L.top + 118, 2, L.w - 20);
  }
}

static bool advIdleTap(int16_t x, int16_t y) {
  const ExploreLayout E = exploreLayout();
  for (uint8_t i = 0; i < RAID_DIFFS; i++) {
    int bx, by, bw, bh;
    advDiffRect(i, &bx, &by, &bw, &bh);
    if (x >= bx && x <= bx + bw && y >= by && y <= by + bh) {
      forkAdvDiff = i;
      sfxPlay(SFX_TAP);
      return true;
    }
  }
  int8_t which = -1;   // 0 START, 1 HOST
  if (x >= E.btnX - EXPLORE_BTN_PAD && x <= E.btnX + E.btnW + EXPLORE_BTN_PAD &&
      y >= E.btnY - EXPLORE_BTN_PAD && y <= E.btnY + E.btnH + EXPLORE_BTN_PAD)
    which = 0;
  if (forkRaidOn()) {
    for (uint8_t i = 0; i < 2; i++) {
      int bx, by, bw, bh;
      advFriendRect(i, &bx, &by, &bw, &bh);
      if (x < bx || x > bx + bw || y < by || y > by + bh) continue;
      if (i == 0) { which = 1; break; }
      // JOIN pays when the host's run starts for us, at today's price: so it
      // asks for the coins now, and asks no confirmation (nothing is spent yet).
      if (forkData.st.coins < advStartCost(advToday())) { sfxPlay(SFX_DENY); return true; }
      advPayUntil = 0;
      if (!forkRaidBrowse(advMyName())) {
        snprintf(advNote, sizeof(advNote), "%s", FT(FS_RAID_NO_NET));
        sfxPlay(SFX_DENY);
        return true;
      }
      advNote[0] = 0;
      sfxPlay(SFX_TAP);
      return true;
    }
  }
  if (which < 0) return true;
  const uint32_t today = advToday(), cost = advStartCost(today);
  if (forkData.st.coins < cost) { sfxPlay(SFX_DENY); return true; }
  if (cost && !(deadlinePending(advPayUntil) && advPayFor == (uint8_t)which)) {
    advPayUntil = deadlineIn(3000);   // the first tap only asks
    advPayFor = (uint8_t)which;
    sfxPlay(SFX_TAP);
    return true;
  }
  advPayUntil = 0;
  if (!advStart(forkAdvDiff, today)) { sfxPlay(SFX_DENY); return true; }
  // The run is saved before the coins go, so a cut in between gives a free
  // run rather than taking coins for nothing.
  if (cost) {
    forkData.st.coins -= cost;
    forkData.markDirty();
    forkFlush();
  }
  advNote[0] = 0;
  // HOST: the same run, then open to others. If the network will not have it
  // the run goes on alone rather than taking the coins for nothing.
  if (which == 1 && !forkRaidHost(advMyName()))
    snprintf(advNote, sizeof(advNote), "%s", FT(FS_RAID_NO_NET));
  advNetLoan = -1;
  sfxPlay(SFX_TAP);
  return true;
}

// --- LOAN: one of three --------------------------------------------------------

// With other players the LOAN is the lobby (fork_raidnet.h): the three loans
// get shorter to make room for who is in the run, and the host's START.
#define ADV_LOBBY_SEAT_H 40
#define ADV_LOBBY_START_H 60
static void advLoanRect(uint8_t i, int *x, int *y, int *w, int *h) {
  const AdvLayout L = advLayout();
  const int top = L.top + 84 + 64, room = L.bot - 64 - top;
  *h = room / ADV_LOANS - 14;
  if (advNet()) {
    const int seats = RAID_SEATS * (ADV_LOBBY_SEAT_H + 4) + 6;
    *h = (room - seats - ADV_LOBBY_START_H - 10) / ADV_LOANS - 10;
    if (*h > 88) *h = 88;
    *x = L.x; *w = L.w; *y = top + i * (*h + 10);
    return;
  }
  if (*h > 140) *h = 140;
  *x = L.x; *w = L.w; *y = top + i * (*h + 14);
}
static void advLobbySeatRect(uint8_t i, int *x, int *y, int *w, int *h) {
  int lx, ly, lw, lh;
  advLoanRect(ADV_LOANS - 1, &lx, &ly, &lw, &lh);
  *x = lx; *w = lw; *h = ADV_LOBBY_SEAT_H;
  *y = ly + lh + 6 + i * (ADV_LOBBY_SEAT_H + 4);
}
static void advLobbyStartRect(int *x, int *y, int *w, int *h) {
  int sx, sy, sw, sh;
  advLobbySeatRect(RAID_SEATS - 1, &sx, &sy, &sw, &sh);
  *x = sx; *w = sw; *h = ADV_LOBBY_START_H; *y = sy + sh + 10;
}

// Who sits where, as this phone sees it: YOU, a player's name, or AI.
static const char *advSeatOwner(uint8_t i) {
  if (i == 0) return FT(FS_RAID_YOU);
  if (gAdv.net.player[i] && gAdv.net.name[i][0]) return gAdv.net.name[i];
  return gAdv.net.player[i] ? "?" : FT(FS_RAID_AI);
}
// Seats whose loan is settled: the AI's from the start, a person's once picked.
static uint8_t advLobbyPicked() {
  uint8_t m = gRaid.isHost ? (uint8_t)(gRaid.loanMask | (gRaid.hostLoan >= 0 ? 1 : 0)) : gRaid.loanSeen;
  for (uint8_t i = 1; i < RAID_SEATS; i++)
    if (!gAdv.net.player[i]) m |= (uint8_t)(1u << i);
  return m;
}
// This phone's pick, for the highlight: the host's own, a guest's as sent.
static int8_t advLobbyMine() {
  if (gRaid.isHost) return gRaid.hostLoan;
  if (advNetLoan >= 0) return advNetLoan;
  if (gRaid.loanSeen & 1)
    for (uint8_t i = 0; i < ADV_LOANS; i++)
      if (gAdv.loan[i].dex && gAdv.loan[i].dex == gAdv.seatMon[0].dex) return (int8_t)i;
  return -1;
}

static void renderAdvLoan() {
  const AdvLayout L = advLayout();
  const int hy = advDrawHeader(false, gAdv.hearts, gAdv.stage);
  gfx->setTextColor(gNight ? UI_INK_NIGHT : UI_INK);
  forkExpLine(FT(FS_ADV_LOAN), hy + 20, 3, L.w);
  const bool net = advNet();
  const int8_t mine = net ? advLobbyMine() : -1;
  if (net && gRaid.isHost) {   // what a guest types when NSD finds nothing
    char ip[24], l[40];
    if (forkNetMyAddress(ip, sizeof(ip))) {
      snprintf(l, sizeof(l), FT(FS_NET_ADDR_FMT), ip);
      gfx->setTextColor(UI_INK_SOFT);
      forkExpLine(l, hy + 47, 2, L.w);   // between the title and the first loan
    }
  }
  for (uint8_t i = 0; i < ADV_LOANS; i++) {
    int x, y, w, h;
    advLoanRect(i, &x, &y, &w, &h);
    Combatant c;
    advBuild(c, gAdv.loan[i], advLevel(), false);
    advMonRow(c, gAdv.loan[i].form, x, y, w, h, true, false);
    if (mine == (int8_t)i) {
      gfx->drawRoundRect(x - 3, y - 3, w + 6, h + 6, 12, UI_BAR_WARN);
      gfx->drawRoundRect(x - 2, y - 2, w + 4, h + 4, 12, UI_BAR_WARN);
    }
  }
  if (net) {
    const uint8_t picked = advLobbyPicked();
    for (uint8_t i = 0; i < RAID_SEATS; i++) {
      int x, y, w, h;
      advLobbySeatRect(i, &x, &y, &w, &h);
      const bool done = (picked >> i) & 1;
      uiBoxDrawL(x, y, w, h, 10, i == 0 ? UI_BG_DAY : UI_TRACK, UI_INK_SOFT);
      gfx->fillCircle(x + 20, y + h / 2, 7, done ? UI_BAR_OK : UI_INK_SOFT);
      gfx->setTextColor(UI_INK);
      gfx->setTextSize(2);
      gfx->setCursor(x + 40, y + h / 2 - 8);
      gfx->print(advSeatOwner(i));
      const int16_t dex = gAdv.seatMon[i].dex;
      if (done && dex > 0 && dex <= DEX_COUNT) {
        const char *nm = DEX_TBL[dex].name;
        gfx->setCursor(x + w - 14 - (int)strlen(nm) * 12, y + h / 2 - 8);
        gfx->print(nm);
      }
    }
    int x, y, w, h;
    advLobbyStartRect(&x, &y, &w, &h);
    if (gRaid.isHost) {
      const bool ok = gRaid.canStart();
      uiBoxDrawL(x, y, w, h, 16, ok ? UI_BAR_OK : UI_TRACK, ok ? UI_INK : UI_INK_SOFT);
      gfx->setTextColor(ok ? UI_WHITE : UI_INK_SOFT);
      forkExpLine(FT(FS_ADV_START), y + h / 2 - 12, 3, w - 24);
    } else {
      gfx->setTextColor(gNight ? UI_INK_NIGHT : UI_INK);
      forkExpLine(FT(FS_RAID_WAIT_HOST), y + h / 2 - 8, 2, w);
    }
  }
  advDrawGiveUp();
}

// --- DOOR: one of two -------------------------------------------------------------

static void advDoorRect(uint8_t i, int *x, int *y, int *w, int *h) {
  const AdvLayout L = advLayout();
  *w = (L.w - 20) / 2;
  *x = L.x + i * (*w + 20);
  *y = L.top + 84 + 64;
  *h = 260;
}

static void advDownRow(const Combatant &c, int x, int y, int w, int h, int sink);
static uint8_t advDoorGreyMask = 0;   // the seats drawn down last frame (advround_test)

// A seat that went down stays down here too, as the fight drew it, until the
// next fight's revive: on the S24 a fainted MOTHIM was back in colour at the
// doors with 0/113 under it.
static void advDrawTeam(int y) {
  const AdvLayout L = advLayout();
  const int h = 58;
  advDoorGreyMask = 0;
  for (uint8_t i = 0; i < RAID_SEATS; i++) {
    const Combatant &c = gAdv.seat[i];
    if (c.dex > 0 && !c.hp) { advDownRow(c, L.x, y + i * (h + 6), L.w, h, 255); advDoorGreyMask |= 1 << i; }
    else advMonRow(c, 0, L.x, y + i * (h + 6), L.w, h, i == 0, true);
  }
}

static int advDoorLeafW = -1;   // the opening door's leaf last frame (advround_test)

// The doors; with `openT` >= 0 the intro's first beat, the one picked
// swinging open on the foe's shape and the other fading away.
static void renderAdvDoor(int openT = -1) {
  const AdvLayout L = advLayout();
  const int hy = advDrawHeader(false, gAdv.hearts, gAdv.stage);
  advDoorLeafW = -1;
  gfx->setTextColor(gNight ? UI_INK_NIGHT : UI_INK);
  // With others the host leads the way; a guest sees the doors and waits.
  const bool lead = !advNet() || gRaid.isHost;
  forkExpLine(lead ? FT(FS_ADV_DOOR) : FT(FS_RAID_WAIT_HOST), hy + 20, lead ? 3 : 2, L.w);
  for (uint8_t i = 0; i < ADV_DOORS; i++) {
    int x, y, w, h;
    advDoorRect(i, &x, &y, &w, &h);
    const uint8_t t = DEX_TBL[gAdv.door[i].dex].type1;
    const uint16_t col = typeColor(t);
    if (openT >= 0) {
      const int u = openT >= ADV_DOOR_OPEN_MS ? 255 : openT * 255 / ADV_DOOR_OPEN_MS;
      const uint16_t bg = gNight ? UI_BG_NIGHT : UI_BG_DAY;
      if (i != gAdv.doorPicked) {   // the other way fades
        gfx->fillRoundRect(x, y, w, h, 40, lerp565(col, bg, u, 255));
        continue;
      }
      // The frame, dark inside, the foe's shape lit there, and the leaf
      // narrowing on its hinge as it swings toward us.
      uiBoxDraw(x, y, w, h, 40, col);
      gfx->fillRoundRect(x + 12, y + 12, w - 24, h - 24, 32, UI_INK);
      const uint8_t *th = thumbs.get(gAdv.battle.boss.mon.dex);
      if (th) drawThumbFit(th, x + w / 2, y + h / 2, (w - 40) * (128 + u / 2) / 255,
                           lerp565(UI_INK, UI_WHITE, 80 + u * 120 / 255, 255));
      const float e = 1.0f - (1.0f - u / 255.0f) * (1.0f - u / 255.0f);
      const int lw = (int)((w - 24) * (1.0f - e)) + 8;
      uiBoxDraw(x + 12, y + 12, lw, h - 24, lw < 64 ? lw / 2 : 32, col);
      advDoorLeafW = lw;
      continue;
    }
    gfx->fillRoundRect(x, y, w, h, 40, col);   // an arched door in the type's colour
    gfx->drawRoundRect(x, y, w, h, 40, UI_INK);
    gfx->fillRoundRect(x + 18, y + 18, w - 36, h - 36, 30, lerp565(col, UI_INK, 64, 255));
    gfx->fillCircle(x + w - 34, y + h / 2 + 20, 6, UI_BAR_WARN);   // the handle
    drawTypeChip(x + w / 2 - 30, y + h / 2 - 20, t, 2);
  }
  int dx, dy, dw, dh;
  advDoorRect(0, &dx, &dy, &dw, &dh);
  advDrawTeam(dy + dh + 20);
  advDrawGiveUp();
}

// --- FIGHT --------------------------------------------------------------------------

static PmdMon advPmd;
static uint32_t advPmdKey = 0;

// --- the turn, played back -------------------------------------------------------
//
// A turn resolves in ONE call, so the state it leaves is the end of the turn.
// Drawn straight from that, every bar, shield and heart jumped at once on the
// tap, and the story followed as pages of text about a fight already finished.
// So the fight screen draws a SHOWN state: the fight as it stood before the
// turn, moved on one event at a time by what each event left behind
// (RaidEvent's after-state, which a guest receives with the turn), while the
// one acting lunges, the one hit shakes and the bars drain. That includes the
// turn that ENDS a fight, which used to vanish on the way to the catch: the
// fight stays on screen until it has played out, then says how it ended.
//
// One clock moves it, advPlayTick(), called by the render AND by a tap, so time
// that passes with nothing drawn still counts. A tap finishes the event on
// screen. 2X halves every beat, solo only: players in one run watch the same
// fight at the same pace.

struct AdvShow {
  RaidBattle b;
  uint8_t hearts = 0, stage = 0;
  bool valid = false;
};
static AdvShow advPre;     // the fight as last drawn: where a turn is played FROM
static AdvShow advShowS;   // what the playback shows now
static RaidTurn advPlayT;
static uint8_t advPlayAt = 0;       // the event on screen; advPlayT.n is the end beat
static bool advPlayHit = false;     // that event's after-state is applied
static uint32_t advPlayFrom = 0;    // when it started
static bool adv2x = false;
enum : uint8_t { ADV_END_NONE, ADV_END_STAGE, ADV_END_BOSS, ADV_END_LOST };
static uint8_t advPlayEnd = ADV_END_NONE;
#define ADV_PLAY_END_MS 1600
static float advHpF[RAID_SEATS + 1];   // the bars, easing toward the shown HP
static uint32_t advHpAt = 0;

static uint8_t advPlaySpeed() { return adv2x && !advNet() ? 2 : 1; }

static void advPreTake() {
  advPre.b = gAdv.battle;
  advPre.hearts = gAdv.hearts;
  advPre.stage = gAdv.stage;
  advPre.valid = true;
}

static Combatant &advShowMon(AdvShow &v, uint8_t who) {
  return who == RAID_BOSS_ACTOR ? v.b.boss.mon : v.b.seat[who < RAID_SEATS ? who : 0].mon;
}

// A seat going down, from the blow that does it (ms at 1X): the bar drains,
// then the row goes grey as the creature slumps, then the heart it cost flies
// from the row to the header and breaks there. A revive is sparkles, a flash
// as it comes back, and its bar filling to the revive share.
#define ADV_FALL_MS    380
#define ADV_SINK_MS    180
#define ADV_FLY_FROM   450
#define ADV_FLY_MS     500
#define ADV_BREAK_MS   420
#define ADV_DOWN_MS    (ADV_FLY_FROM + ADV_FLY_MS + ADV_BREAK_MS)
#define ADV_REVIVE_MS  1150
// A transform (12k): its old and new silhouettes flicker in white, faster and
// faster, under turning rays; a white flash at the hit; then the new form in
// colour. The after-state (its typing, its maximum) lands with the flash.
#define ADV_FORM_HIT_MS   1300
#define ADV_FORM_FLASH_MS 260
#define ADV_FORM_MS       1950

// When an event's after-state lands, and when the next event starts.
static void advEvTiming(const RaidEvent &e, uint32_t *hit, uint32_t *dur) {
  if (e.revived) { *hit = 250; *dur = ADV_REVIVE_MS; }
  else if (e.transformed) { *hit = ADV_FORM_HIT_MS; *dur = ADV_FORM_MS; }   // the flicker, then the flash
  else if (e.endTurn) { *hit = 150; *dur = 800; }
  else if (e.log.missed || e.log.immune || !e.log.move) { *hit = 300; *dur = 900; }
  else if (e.staggered) { *hit = 300; *dur = 1600; }   // the last shield: the boss reels
  else if (e.barrier) { *hit = 300; *dur = 1350; }     // the shields go up one by one
  else { *hit = 300; *dur = 1150; }
  if (e.heartsLost && *dur < *hit + ADV_DOWN_MS + 80) *dur = *hit + ADV_DOWN_MS + 80;   // the heart breaks first
  const uint8_t k = advPlaySpeed();
  *hit /= k;
  *dur /= k;
}

// Who an event hurts: confusion turns a move on its user.
static uint8_t advEvHurt(const RaidEvent &e) { return e.log.hurtSelf ? e.actor : e.target; }

static void advPlayApply(const RaidEvent &e, bool sound) {
  raidReplay(advShowS.b, advShowS.hearts, e, gAdv.battle);
  if (!sound) return;
  const TurnLog &l = e.log;
  if (e.heartsLost || l.targetFainted) sfxPlay(SFX_FAINT);
  else if (e.transformed) sfxPlay(SFX_EVOLVE);
  else if (e.revived) sfxPlay(SFX_HEART);
  else if (e.barrier) sfxPlay(SFX_STATUS);
  else if (e.shielded && e.shieldsBroken) sfxPlay(e.staggered ? SFX_SUPER : SFX_BEAM);
  else if (l.damage && l.effPct > 100) sfxPlay(SFX_SUPER);
  else if (l.damage) sfxPlay(l.move && l.move < MOVE_COUNT && MOVE_TBL[l.move].cat == MC_SPEC ? SFX_BEAM : SFX_HIT);
  else if (l.inflicted) sfxPlay(SFX_STATUS);
}

static void advFormFree();
static void advPlayFinish() {
  advPlayOn = false;
  advFormFree();
  advLineN = 0;
  // The screen after a fight sits under the same finger (advQuietUntil).
  if (gAdv.phase != ADV_FIGHT) advQuietUntil = deadlineIn(800);
}

// Puts event `i` on screen from `from`. An event with nothing to say and
// nothing to show (asleep, recharging) passes at once.
static void advPlayGo(uint8_t i, uint32_t from) {
  advPlayAt = i;
  advPlayHit = false;
  advPlayFrom = from;
  while (advPlayAt < advPlayT.n) {
    advEventLines(advPlayT.ev[advPlayAt]);
    if (advLineN) return;
    advPlayApply(advPlayT.ev[advPlayAt], false);
    advPlayAt++;
  }
  advLineN = 0;   // the end beat
  if (advPlayEnd == ADV_END_LOST) sfxPlay(SFX_FAINT);
  else if (advPlayEnd != ADV_END_NONE) sfxPlay(SFX_VICTORY);
}

static void advPlayTick() {
  for (int guard = 0; advPlayOn && guard < RAID_EVENTS_MAX + 2; guard++) {
    const uint32_t el = millis() - advPlayFrom;
    if (advPlayAt >= advPlayT.n) {
      if (advPlayEnd == ADV_END_NONE || el >= ADV_PLAY_END_MS / advPlaySpeed()) advPlayFinish();
      return;
    }
    const RaidEvent &e = advPlayT.ev[advPlayAt];
    uint32_t hit, dur;
    advEvTiming(e, &hit, &dur);
    if (!advPlayHit && el >= hit) { advPlayApply(e, true); advPlayHit = true; }
    if (el < dur) return;
    advPlayGo(advPlayAt + 1, advPlayFrom + dur);
  }
}

// A tap: the event on screen ends now (its after-state lands), or the end beat does.
static void advPlaySkip() {
  if (!advPlayOn) return;
  if (advPlayAt >= advPlayT.n) { advPlayFinish(); return; }
  if (!advPlayHit) advPlayApply(advPlayT.ev[advPlayAt], true);
  advPlayGo(advPlayAt + 1, millis());
}

// A turn just resolved (here, or on the host). Played from advPre, the fight
// as last drawn -- unless that is some other fight (a relaunch, a guest that
// was not looking), when there is nothing true to play it from.
static void advPlayBegin(const RaidTurn &t) {
  const bool ended = gAdv.phase != ADV_FIGHT;
  if (!ended) advPlayEnd = ADV_END_NONE;
  else if (gAdv.phase == ADV_CATCH) advPlayEnd = ADV_END_STAGE;
  else if (gAdv.won) advPlayEnd = ADV_END_BOSS;
  else advPlayEnd = gAdv.hearts ? ADV_END_NONE : ADV_END_LOST;   // a forfeit says nothing here
  const bool same = advPre.valid && advPre.stage == gAdv.stage &&
                    advPre.b.boss.mon.dex == gAdv.battle.boss.mon.dex &&
                    advPre.b.boss.final == gAdv.battle.boss.final;
  if (!t.n || !same) {
    advPlayOn = false;
    advLineN = 0;
    if (ended) advQuietUntil = deadlineIn(800);
    return;
  }
  advShowS = advPre;
  advPlayT = t;
  advPlayOn = true;
  advPlayGo(0, millis());
}

// The bars ease toward the shown HP while a turn plays; otherwise they are it.
static void advEaseHp(AdvShow &v) {
  const uint32_t now = millis();
  const uint32_t dt = advHpAt ? now - advHpAt : 1000;
  advHpAt = now;
  const float k = 1.0f - expf(-(float)dt * advPlaySpeed() / 140.0f);
  for (uint8_t i = 0; i <= RAID_SEATS; i++) {
    const float to = advShowMon(v, i).hp;
    if (!advPlayOn || fabsf(to - advHpF[i]) < 0.5f) advHpF[i] = to;
    else advHpF[i] += (to - advHpF[i]) * k;
  }
}

// This frame's push on an actor: the one acting lunges (the boss down, a seat
// right), the one hit shakes.
struct AdvMotion { int dx = 0, dy = 0; bool acting = false, hurt = false; uint32_t t = 0; };
static AdvMotion advMotion(uint8_t who) {
  AdvMotion m;
  if (!advPlayOn || advPlayAt >= advPlayT.n) return m;
  const RaidEvent &e = advPlayT.ev[advPlayAt];
  uint32_t hit, dur;
  advEvTiming(e, &hit, &dur);
  const uint32_t el = millis() - advPlayFrom;
  m.t = el;
  const bool attack = !e.endTurn && !e.revived && !e.transformed && e.log.move && !e.log.skipped;
  if (who == e.actor) {
    m.acting = true;
    if (attack && hit && el < 2 * hit) {
      const int amt = (int)(el < hit ? el : 2 * hit - el) * 18 / (int)hit;
      if (who == RAID_BOSS_ACTOR) m.dy = amt; else m.dx = amt;
    }
  }
  // A shield takes a blow for the boss, so the boss does not flinch at it --
  // except the one that breaks the last, which staggers it (advStaggerSink()).
  const bool shieldTook = who == RAID_BOSS_ACTOR && e.shielded && !e.staggered;
  const bool struck = (e.log.damage || e.shielded) && !e.log.missed && !e.log.immune && !shieldTook;
  if (who == advEvHurt(e) && struck && el >= hit && el < hit + 420 / advPlaySpeed()) {
    m.hurt = true;
    m.dx += ((el / 45) % 2) ? 6 : -6;
  }
  return m;
}

// --- the shields, and the stagger ------------------------------------------------
//
// Shields used to be a row of diamonds that simply went away, and a blow on one
// shook the boss exactly like a blow that hurt it, so nothing said that the hit
// had done no damage, and breaking the last one -- the moment the fight turns --
// looked like any other hit. Now:
//  - While a shield stands, a BUBBLE sits round the boss, and a blow flashes on
//    it where it lands. The boss does not flinch: the shield took it.
//  - The diamonds keep their slots: a broken one stays as an outline, so the
//    row reads as how many are left of how many.
//  - A broken diamond SHATTERS into shards that fly and fall.
//  - At a barrier the bubble grows round the boss and the diamonds pop in one
//    at a time.
//  - Breaking the last is the STAGGER: the bubble bursts outward, the boss
//    reels (its hurt frames, sinking over the pool and climbing back) with
//    stars circling its head, and while its defences are down a mark of two
//    down-chevrons sits where the diamonds were.
// Everything is timed from the event's hit, as the HP bars are, and halves at 2X.

#define ADV_SHIELD_COL   0x4C98   // the diamonds
#define ADV_BUBBLE_COL   0x5DDF   // the bubble round the boss
#define ADV_SHARD_MS     600
#define ADV_SHARDS_EACH  5
#define ADV_POP_MS       110      // between one diamond appearing and the next
#define ADV_BURST_MS     450

// The shield event on screen, from the moment its blow landed.
struct AdvShieldFx {
  bool on = false;
  uint32_t since = 0;            // ms since the hit, at 1X (scaled for 2X here)
  uint8_t broke = 0, before = 0; // diamonds it broke, and how many stood before it
  bool raised = false, stagger = false;
};
static AdvShieldFx advShieldFx() {
  AdvShieldFx f;
  if (!advPlayOn || advPlayAt >= advPlayT.n || !advPlayHit) return f;
  const RaidEvent &e = advPlayT.ev[advPlayAt];
  if (!e.barrier && !e.shielded) return f;
  uint32_t hit, dur;
  advEvTiming(e, &hit, &dur);
  const uint32_t el = millis() - advPlayFrom;
  f.on = true;
  f.since = (el > hit ? el - hit : 0) * advPlaySpeed();
  f.raised = e.barrier;
  f.broke = e.shieldsBroken;
  f.before = e.shieldsAfter + e.shieldsBroken;
  f.stagger = e.staggered;
  return f;
}

// What the last frame drew, for advshield_test.
static int advBubbleR = 0, advShardsN = 0, advSlotsFull = 0, advSlotsHollow = 0;
static bool advStarsOn = false, advDefDownOn = false, advBubbleHitOn = false;

// The boss sinking as it reels, then climbing back: px down this frame.
static int advStaggerSink() {
  const AdvShieldFx f = advShieldFx();
  if (!f.on || !f.stagger) return 0;
  const float t = f.since / 1000.0f;            // 0..~1.3 s
  if (t >= 1.2f) return 0;
  return (int)(14.0f * sinf(t * 2.6f) * expf(-t * 1.5f) + 0.5f);   // down, and back
}

// A small four-point star.
static void advStar(int x, int y, int r, uint16_t c) {
  gfx->fillTriangle(x - r, y, x + r, y, x, y - r - 2, c);
  gfx->fillTriangle(x - r, y, x + r, y, x, y + r + 2, c);
  gfx->fillTriangle(x, y - r, x, y + r, x - r - 2, y, c);
  gfx->fillTriangle(x, y - r, x, y + r, x + r + 2, y, c);
}

// The bubble round the boss while a shield stands, and how it goes up, takes a
// blow and bursts. Then the stagger's stars. Drawn over the boss.
static void advShieldBubble(const RaidBoss &k, int cx, int cy, int r, int headY) {
  const AdvShieldFx f = advShieldFx();
  const uint16_t bg = gNight ? UI_BG_NIGHT : UI_BG_DAY;
  const uint32_t t = millis();
  if (k.shields) {
    int rr = r;
    if (f.raised && f.since < 260) rr = r * (int)f.since / 260;   // it grows round the boss
    const bool flash = (f.raised && f.since < 260) || (!f.raised && f.since < 160 && f.on);
    advBubbleHitOn = f.on && !f.raised && f.since < 160;
    if (rr > 4) {
      const uint16_t c = flash ? UI_WHITE : ADV_BUBBLE_COL;
      gfx->drawCircle(cx, cy, rr, c);
      gfx->drawCircle(cx, cy, rr - 1, c);
      gfx->drawCircle(cx, cy, rr - 2, lerp565(bg, c, 120, 255));
      // a shimmer: a short bright arc turning slowly round it
      const float a0 = (float)(t % 3000) / 3000 * 6.2831853f;
      for (int i = 0; i < 14; i++) {
        const float a = a0 + i * 0.06f;
        gfx->fillCircle(cx + (int)(cosf(a) * (rr - 1)), cy + (int)(sinf(a) * (rr - 1)), 2, UI_WHITE);
      }
      advBubbleR = rr;
    }
    if (advBubbleHitOn) {   // where the blow met it: the bubble's foot, toward the seats
      const int ir = 6 + (int)f.since / 12;
      gfx->fillCircle(cx, cy + rr, 8 - (int)f.since / 25, UI_WHITE);
      gfx->drawCircle(cx, cy + rr, ir, ADV_BUBBLE_COL);
      gfx->drawCircle(cx, cy + rr, ir + 1, UI_WHITE);
    }
  } else if (f.on && f.stagger && f.since < ADV_BURST_MS) {
    // the last shield gone: the bubble bursts outward and fades
    const int rr = r + (int)f.since * 46 / ADV_BURST_MS;
    const int fade = 255 - (int)f.since * 255 / ADV_BURST_MS;
    for (int j = 0; j < 4; j++)
      gfx->drawCircle(cx, cy, rr - j, lerp565(bg, j < 2 ? UI_WHITE : ADV_BUBBLE_COL, fade, 255));
    advBubbleR = rr;
  }
  if (f.on && f.stagger && f.since < 1300) {   // dizzy: three stars circling its head
    const float a0 = (float)(t % 1200) / 1200 * 6.2831853f;
    for (int i = 0; i < 3; i++) {
      const float a = a0 + i * 2.0944f;
      advStar(cx + (int)(cosf(a) * 30), headY + 4 + (int)(sinf(a) * 8), 4,
              i == 1 ? UI_WHITE : UI_BAR_WARN);
    }
    advStarsOn = true;
  }
}

// A slot's centre in the diamonds' row, laid out for every shield there is.
static int advSlotX(uint8_t i, uint8_t n) { return CX - (n - 1) * 14 + i * 28; }

static void advDiamond(int x, int y, int r, uint16_t c, bool fill) {
  if (fill) {
    gfx->fillTriangle(x - r, y, x + r, y, x, y - r, c);
    gfx->fillTriangle(x - r, y, x + r, y, x, y + r, c);
  } else {
    gfx->drawLine(x - r, y, x, y - r, c); gfx->drawLine(x, y - r, x + r, y, c);
    gfx->drawLine(x + r, y, x, y + r, c); gfx->drawLine(x, y + r, x - r, y, c);
  }
}

// The diamonds (standing filled, broken as outlines, new ones popping in), the
// shards of the ones just broken, and the stagger mark once none stand.
static void advShieldRow(const RaidBoss &k, int sy) {
  const AdvShieldFx f = advShieldFx();
  const uint16_t bg = gNight ? UI_BG_NIGHT : UI_BG_DAY;
  const uint8_t n = k.shieldsMax;
  const bool shattering = f.on && f.broke && f.since < ADV_SHARD_MS;
  if (n && (k.shields || shattering)) {
    for (uint8_t i = 0; i < n; i++) {
      const int x = advSlotX(i, n);
      if (i < k.shields) {
        int r = 10;
        if (f.raised) {   // popping in, one after another, with a little overshoot
          const int age = (int)f.since - i * ADV_POP_MS;
          if (age < 0) { advDiamond(x, sy, 10, lerp565(bg, ADV_SHIELD_COL, 70, 255), false); advSlotsHollow++; continue; }
          if (age < 160) r = age < 110 ? age * 13 / 110 : 13 - (age - 110) * 3 / 50;
        }
        if (r > 0) advDiamond(x, sy, r, ADV_SHIELD_COL, true);
        advSlotsFull++;
      } else {
        advDiamond(x, sy, 10, lerp565(bg, ADV_SHIELD_COL, 110, 255), false);
        advSlotsHollow++;
      }
    }
  }
  if (shattering) {   // the ones this blow broke fly apart
    const float ts = (float)f.since;
    const int fade = 255 - (int)f.since * 255 / ADV_SHARD_MS;
    for (uint8_t j = f.before - f.broke; j < f.before && j < n; j++) {
      const int x = advSlotX(j, n);
      if (f.since < 90) gfx->fillCircle(x, sy, 13 - (int)f.since / 10, UI_WHITE);   // the crack
      for (uint8_t q = 0; q < ADV_SHARDS_EACH; q++) {
        const float a = -1.5708f + (q - 2) * 0.62f + (j % 2 ? 0.25f : -0.25f);
        const float v = 0.16f + 0.03f * ((q + j) % 3);
        const int px = x + (int)(cosf(a) * v * ts);
        const int py = sy + (int)(sinf(a) * v * ts + 0.0006f * ts * ts);   // up, then falling
        const int sz = 7 - (int)f.since * 5 / ADV_SHARD_MS;
        const uint16_t c = lerp565(bg, q % 2 ? UI_WHITE : ADV_SHIELD_COL, fade, 255);
        gfx->fillTriangle(px - sz, py + sz, px + sz, py + sz / 2, px, py - sz, c);
        advShardsN++;
      }
    }
  }
  // Its defences are down (the stagger's drop, until the next barrier's shields).
  if (!k.shields && !shattering && k.barrier && k.mon.stage[SI_DEF] < 0) {
    for (int c = 0; c < 2; c++) {
      const int x = CX - 9 + c * 18;
      gfx->fillTriangle(x - 7, sy - 6, x + 7, sy - 6, x, sy + 2, UI_BAR_WARN);
      gfx->fillTriangle(x - 7, sy, x + 7, sy, x, sy + 8, UI_BAR_WARN);
    }
    advDefDownOn = true;
  }
}

// --- your team: going down, and coming back ----------------------------------
//
// A seat that went down used to look exactly like one at 1 HP with its bar
// empty, and the heart it cost simply went out in the header. Now, timed from
// the blow as the bars are (and halved at 2X):
//  - the bar drains, then the row goes GREY and the creature slumps into a
//    flat silhouette, and stays that way while it is down;
//  - a heart flies from the row to the header, and the heart it cost there
//    cracks in two and falls (until it lands, the header still counts it);
//  - at the end of the turn the revive sparkles over the row, flashes as the
//    creature comes back, and its bar fills from empty to the revive share.

// The seats the event on screen knocks out, as a mask, and ms since its blow
// at 1X. 0 when it knocks out none (or its blow has not landed).
static uint8_t advDownFx(uint32_t *since) {
  if (!advPlayOn || advPlayAt >= advPlayT.n || !advPlayHit) return 0;
  const RaidEvent &e = advPlayT.ev[advPlayAt];
  if (!e.heartsLost) return 0;
  uint8_t m = 0;
  if (e.target < RAID_SEATS && !e.targetHp) m |= 1 << e.target;
  if (e.actor < RAID_SEATS && !e.actorHp) m |= 1 << e.actor;
  uint32_t hit, dur;
  advEvTiming(e, &hit, &dur);
  const uint32_t el = millis() - advPlayFrom;
  *since = (el > hit ? el - hit : 0) * advPlaySpeed();
  return m;
}

// The header slot of the heart that seat `i` of `mask` cost (settleSeats()
// takes them in seat order, from the top), or -1.
static int advDownHeart(uint8_t mask, uint8_t i) {
  if (!advPlayOn || advPlayAt >= advPlayT.n) return -1;
  const RaidEvent &e = advPlayT.ev[advPlayAt];
  int k = 0;
  for (uint8_t j = 0; j < i; j++) k += (mask >> j) & 1;
  if (k >= e.heartsLost) return -1;
  const int slot = e.heartsAfter + e.heartsLost - 1 - k;
  return slot >= 0 && slot < RAID_HEARTS ? slot : -1;
}

// Hearts still drawn whole in the header: those this event cost stay until
// their flying heart arrives.
static uint8_t advHeartsShown(uint8_t hearts) {
  uint32_t since;
  const uint8_t m = advDownFx(&since);
  if (!m || since >= ADV_FLY_FROM + ADV_FLY_MS) return hearts;
  const RaidEvent &e = advPlayT.ev[advPlayAt];
  const int n = hearts + e.heartsLost;
  return (uint8_t)(n > RAID_HEARTS ? RAID_HEARTS : n);
}

// The revive on screen: its seat, and ms since the event began at 1X. -1 if none.
static int advReviveFx(uint32_t *t) {
  if (!advPlayOn || advPlayAt >= advPlayT.n) return -1;
  const RaidEvent &e = advPlayT.ev[advPlayAt];
  if (!e.revived || e.actor >= RAID_SEATS) return -1;
  *t = (millis() - advPlayFrom) * advPlaySpeed();
  return e.actor;
}

// What the last frame drew, for advteam_test.
static uint8_t advGreyMask = 0, advHeartsDrawn = 0;
static int advFlyingN = 0, advBreakingN = 0, advSparkN = 0, advSinkPx = 0;
static bool advReviveFlashOn = false;

// A seat that is down: grey, its creature a slumped silhouette, an empty bar.
// `sink` 0..255 is how far it has slumped.
static void advDownRow(const Combatant &c, int x, int y, int w, int h, int sink) {
  // Darker than a companion's row, which is already UI_TRACK.
  const uint16_t fill = lerp565(UI_TRACK, UI_INK_SOFT, 2, 5), ink = lerp565(UI_INK_SOFT, UI_INK, 1, 3);
  uiBoxDrawL(x, y, w, h, 10, fill, UI_INK_SOFT);
  const uint8_t *th = thumbs.get(c.dex);
  const int box = (h - 8) - 10 * sink / 255, cy = y + h / 2 + 5 * sink / 255;
  if (th) drawThumbFit(th, x + h / 2 + 4, cy, box, ink);
  advSinkPx = 5 * sink / 255;
  gfx->setTextColor(ink);
  gfx->setTextSize(2);
  gfx->setCursor(x + h + 12, y + 8);
  gfx->print(c.name);
  const int bw = 120, bx = x + w - bw - 12, by = y + h / 2 - 6;
  gfx->fillRoundRect(bx, by, bw, 12, 6, UI_TRACK);
  gfx->drawRoundRect(bx, by, bw, 12, 6, ink);
  char hp[16];
  snprintf(hp, sizeof(hp), "0/%u", c.maxHp);
  gfx->setTextSize(1);
  gfx->setCursor(bx, by + 16);
  gfx->print(hp);
}

// The revive over a seat's row: sparkles rising through it, and a flash as the
// creature comes back. `t` is ms since the event began, at 1X.
static void advReviveSparkle(int x, int y, int w, int h, uint32_t t) {
  if (t >= ADV_REVIVE_MS) return;
  const uint16_t bg = gNight ? UI_BG_NIGHT : UI_BG_DAY;
  for (int q = 0; q < 8; q++) {
    const int age = (int)t - q * 60;
    if (age < 0 || age > 700) continue;
    const int sx = x + 30 + (q * 5 % 8) * (w - 60) / 7;
    const int sy = y + h - age * (h + 24) / 700;
    const int fade = 255 - age * 255 / 700;
    advStar(sx, sy, 3 + (q % 2), lerp565(bg, q % 3 ? UI_WHITE : UI_BAR_WARN, fade, 255));
    advSparkN++;
  }
  if (t >= 250 && t < 250 + 260) {   // it comes back: a white ring leaves the row
    const int g = (int)(t - 250) / 26;
    gfx->drawRoundRect(x - 2 - g, y - 2 - g, w + 4 + 2 * g, h + 4 + 2 * g, 12 + g, UI_WHITE);
    gfx->drawRoundRect(x - 3 - g, y - 3 - g, w + 6 + 2 * g, h + 6 + 2 * g, 13 + g, UI_BAR_WARN);
    advReviveFlashOn = true;
  }
}

// The hearts the event on screen cost: each flies from its seat's row to its
// place in the header, then cracks in two there and falls. Drawn last, over
// everything. `rowY(i)` is the seat's row top, `rowH` its height.
static void advHeartFlight(int rowX, const int *rowY, int rowH) {
  uint32_t since;
  const uint8_t m = advDownFx(&since);
  if (!m || since < ADV_FLY_FROM || since >= ADV_DOWN_MS) return;
  const uint16_t hbg = UI_BG_DAY;   // the header's own fill
  for (uint8_t i = 0; i < RAID_SEATS; i++) {
    if (!((m >> i) & 1)) continue;
    const int slot = advDownHeart(m, i);
    if (slot < 0) continue;
    int hx, hy;
    advHeartAt((uint8_t)slot, &hx, &hy);
    const uint32_t f = since - ADV_FLY_FROM;
    if (f < ADV_FLY_MS) {   // on its way: an arc up from the row, easing in
      const float u = (float)f / ADV_FLY_MS, e = 1.0f - (1.0f - u) * (1.0f - u);
      const int x0 = rowX + rowH / 2 + 4, y0 = rowY[i] + rowH / 2 - 4;
      const int x = x0 + (int)((hx - x0) * e);
      const int y = y0 + (int)((hy - y0) * e) - (int)(50.0f * sinf(u * 3.14159f));
      const int r = 5 + (int)(2 * u);
      advHeart(x, y, r + 1, UI_WHITE);
      advHeart(x, y, r, UI_BAR_BAD);
      advFlyingN++;
      continue;
    }
    // arrived: a white flash, then the two halves part and fall, fading
    const int b = (int)(f - ADV_FLY_MS);
    if (b < 90) advHeart(hx, hy, 7 + (90 - b) / 30, UI_WHITE);
    const int fade = 255 - b * 255 / ADV_BREAK_MS;
    const int dx = 2 + b / 18, dy = b * b / 4000;
    advHeart(hx - dx, hy + dy, 7, lerp565(hbg, UI_BAR_BAD, fade, 255), -1);
    advHeart(hx + dx, hy + dy + b / 40, 7, lerp565(hbg, UI_BAR_BAD, fade, 255), 1);
    advBreakingN++;
  }
}

// The boss's sprite: its form's when it has one, scaled up as a Dynamax foe is.
//
// It FILLS its box, whatever its place in a line. Fitted by its canvas at the
// board's cap, EELEKTROSS and CHI YU drew at about 60 px inside a 146 px glow:
// the smallest creature on the screen was the Dynamax one, while the catch
// screen drew the same creature three times the size. A Dynamax foe is the
// whole box, measured by the rows it paints (pmdActSpan()), as wide as the
// panel allows.
static int pmdActSpan(const PmdAct &a);
#define ADV_BOSS_MAX_S 7   // past this a small creature is all blocks
static uint8_t advBossScale(PmdMon &m, int box, int maxW) {
  const PmdAct &a = m.acts[PMD_IDLE];
  if (!a.h) return 2;
  const int span = pmdActSpan(a);
  int s = (box + span / 3) / span;   // to the nearest, a little over the box at most
  if (s > ADV_BOSS_MAX_S) s = ADV_BOSS_MAX_S;
  if (a.w && s > maxW / a.w) s = maxW / a.w;
  return (uint8_t)(s < 2 ? 2 : s);
}
static int advBossPx = 0;     // the painted height last drawn (advboss_test)
static int advBossTopY = 0;   // and the highest row it painted on screen

// A slow 0..255..0 wave over `period` ms, for the aura and the bob.
static int advWave(uint32_t t, uint32_t period, uint32_t phase = 0) {
  const float a = (float)((t + phase) % period) / period * 6.2831853f;
  return (int)((sinf(a) + 1.0f) * 127.5f);
}

// The Dynamax aura: a red-violet glow that breathes, brightest at its heart,
// sparks circling it, and a dark pool at the feet. Drawn behind the sprite.
static void advBossAura(int cx, int cy, int r, int groundY) {
  const uint32_t t = millis();
  const uint16_t bg = gNight ? UI_BG_NIGHT : UI_BG_DAY;
  const uint16_t violet = 0x881F, red = UI_BAR_BAD;
  const int p = advWave(t, 1600), q = advWave(t, 2300, 700);
  const int outer = r + 12 + p * 8 / 255;
  for (int j = 0; j < 8; j++) {   // rings, outside in: violet and faint to red and strong
    const int rr = outer - j * (outer - r / 3) / 8;
    const uint16_t hue = lerp565(violet, red, j, 7);
    gfx->fillCircle(cx, cy, rr, lerp565(bg, hue, 30 + j * (14 + q * 6 / 255), 255));
  }
  for (int i = 0; i < 10; i++) {   // sparks, on two orbits turning opposite ways
    const bool in = i % 2;
    const float a = (in ? 1 : -1) * (float)(t % 5000) / 5000 * 6.2831853f + i * 0.6283f;
    const int sr = in ? outer - 10 : outer + 4;
    gfx->fillCircle(cx + (int)(cosf(a) * sr), cy + (int)(sinf(a) * sr), in ? 2 : 3,
                    in ? UI_WHITE : (i % 4 ? violet : red));
  }
  const int pw = r * 3 / 4;   // the pool at its feet: an ellipse, row by row
  for (int dy = -6; dy <= 6; dy++) {
    const int hw = (int)(pw * sqrtf(1.0f - dy * dy / 36.0f));
    gfx->drawFastHLine(cx - hw, groundY + dy, 2 * hw, lerp565(bg, violet, 150, 255));
  }
}

// One frame of a boss's attack or hurt, anchored by what THAT frame paints:
// its lowest row on the ground, its middle on cx. PMD moves a creature around
// inside a bigger canvas for those actions (RATICATE's attack is a leap in a
// 72 px canvas), and at a boss's scale that leap carried it over the header.
// The lunge and the shake give the motion instead.
uint8_t pmdFrameAt(const PmdAct &a, uint32_t t, bool loop);
static void advBossFrame(const PmdMon &m, uint8_t act, int cx, int groundY, uint32_t t, uint8_t s) {
  const PmdAct &a = m.acts[act];
  if (!a.frames || !a.data) return;
  const uint8_t *fr = a.data + (uint32_t)pmdFrameAt(a, t, false) * a.w * a.h;
  int l = a.w, r = -1, top = -1, bot = -1;
  for (int y = 0; y < a.h; y++)
    for (int x = 0; x < a.w; x++)
      if (fr[y * a.w + x] != 0xFF) { if (x < l) l = x; if (x > r) r = x; if (top < 0) top = y; bot = y; }
  if (bot < 0) return;
  const int x0 = cx - (l + r + 1) * s / 2, y0 = groundY - (bot + 1) * s;
  advBossTopY = y0 + top * s;
  for (int y = 0; y <= bot; y++)
    for (int x = l; x <= r; x++) {
      const uint8_t idx = fr[y * a.w + x];
      if (idx != 0xFF) gfx->fillRect(x0 + x * s, y0 + y * s, s, s, m.pal[idx]);
    }
}

// The intro's hold on the boss: grown 0..100 (-1: no intro), and how far
// above its ground it is falling.
static int advBossGrow = -1, advBossDrop = 0;

static void advBossSprite(const RaidBoss &k, int cx, int groundY, int fitH, int maxW) {
  const uint32_t key = (uint32_t)k.mon.dex | (uint32_t)k.form << 16 | (k.mon.shiny ? 1u << 24 : 0);
  if (advPmdKey != key) {
    advPmd.unload();
    const FormEntry *f = forkForm(k.form);
    bool ok = f ? advPmd.loadForm(k.mon.dex, f->sub, k.mon.shiny) : false;
    if (!ok) ok = advPmd.load(k.mon.dex, k.mon.shiny);
    advPmdKey = key;
  }
  if (advBossGrow < 0) advBossAura(cx, groundY - fitH / 2, fitH / 2 + 4, groundY);   // stays clear of the header
  else if (advBossGrow > 0)   // it grows into its aura
    advBossAura(cx, groundY - fitH * advBossGrow / 200, (fitH / 2 + 4) * advBossGrow / 100, groundY);
  groundY -= advBossDrop;
  const AdvMotion m = advMotion(RAID_BOSS_ACTOR);
  cx += m.dx;
  groundY += m.dy - advWave(millis(), 2400) * 5 / 255;   // a slow bob over the pool
  groundY += advStaggerSink();
  if (advPmd.loaded && advPmd.has(PMD_IDLE)) {
    uint8_t act = PMD_IDLE;
    bool loop = true;
    uint32_t t = millis();
    if (m.hurt && advPmd.has(PMD_HURT)) { act = PMD_HURT; loop = false; t = m.t; }
    else if (m.acting && m.dy && advPmd.has(PMD_ATTACK)) { act = PMD_ATTACK; loop = false; t = m.t; }
    // Drawn at exactly the boss's scale: the canvas fit at its own cap, and no
    // shrinking for an action's bigger canvas (it is anchored by the feet).
    uint8_t s = advBossScale(advPmd, fitH, maxW);
    if (advBossGrow >= 0) {   // half its size, growing to all of it
      const int s0 = s / 2 > 2 ? s / 2 : 2;
      if (s > s0) s = (uint8_t)(s0 + (s - s0) * advBossGrow / 100);
    }
    if (act == PMD_IDLE) {
      const bool was = gFitLine;
      gFitLine = false;
      drawPmdActFit(advPmd, act, cx, groundY, t, loop, false, s, s * advPmd.acts[PMD_IDLE].h, 255 * s);
      gFitLine = was;
      const PmdAct &a = advPmd.acts[PMD_IDLE];
      advBossTopY = groundY - pmdActSpan(a) * s;   // its feet are on groundY
    } else {
      advBossFrame(advPmd, act, cx, groundY, t, s);
    }
    advBossPx = pmdActSpan(advPmd.acts[PMD_IDLE]) * s;
    return;
  }
  const int box = advBossGrow >= 0 ? fitH * (40 + 60 * advBossGrow / 100) / 100 : fitH;
  advThumb(k.mon.dex, cx, groundY - box / 2, box);
  advBossPx = box;
}

// The boss's own blows: the screen shakes as one lands. Its offset this frame.
static int advQuake() {
  if (!advPlayOn || advPlayAt >= advPlayT.n) return 0;
  const RaidEvent &e = advPlayT.ev[advPlayAt];
  if (e.actor != RAID_BOSS_ACTOR || e.endTurn || !e.log.damage || e.log.missed || e.log.immune) return 0;
  uint32_t hit, dur;
  advEvTiming(e, &hit, &dur);
  const uint32_t el = millis() - advPlayFrom;
  if (el < hit || el >= hit + 320 / advPlaySpeed()) return 0;
  const int amp = e.log.effPct > 100 || e.log.crit ? 6 : 4;
  return ((el - hit) / 40) % 2 ? amp : -amp;
}

// Which seat the boss is going for, and the blow itself: the seat's row is
// marked from the windup, and a streak in the move's type colour joins the two
// as it lands. Without it the only way to tell was to scan four HP bars.
// Returns the seat, or -1 with no boss attack on screen.
static int advBossTarget(uint32_t *el, uint32_t *hit, uint16_t *col) {
  if (!advPlayOn || advPlayAt >= advPlayT.n) return -1;
  const RaidEvent &e = advPlayT.ev[advPlayAt];
  if (e.actor != RAID_BOSS_ACTOR || e.endTurn || !e.log.move || e.log.skipped || e.log.hurtSelf ||
      e.target >= RAID_SEATS)
    return -1;
  uint32_t dur;
  advEvTiming(e, hit, &dur);
  *el = millis() - advPlayFrom;
  *col = e.log.move < MOVE_COUNT ? typeColor(MOVE_TBL[e.log.move].type) : UI_BAR_BAD;
  return e.target;
}

// The seat the boss's mark is on this frame (windup to just after the blow), or -1.
static int advBossAim() {
  uint32_t el, hit;
  uint16_t col;
  const int t = advBossTarget(&el, &hit, &col);
  return t >= 0 && el < hit + 420 / advPlaySpeed() ? t : -1;
}

// The boss's HP trails a pale "ghost" of what it just lost, which holds a
// moment and then follows, so a hit reads as an amount rather than a jump.
static float advGhostF = 0;
static float advGhostTo = -1;
static uint32_t advGhostHold = 0;
static void advEaseGhost(float to, uint32_t dt) {
  const uint32_t now = millis();
  if (!advPlayOn || to >= advGhostF) { advGhostF = to; advGhostTo = to; return; }
  if (to != advGhostTo) { advGhostTo = to; advGhostHold = now + 450 / advPlaySpeed(); }
  if ((int32_t)(now - advGhostHold) < 0) return;
  advGhostF += (to - advGhostF) * (1.0f - expf(-(float)dt * advPlaySpeed() / 260.0f));
  if (advGhostF - to < 0.5f) advGhostF = to;
}

// A barrier just reached, on screen: the event that crossed it, from its hit.
static bool advBarrierFlash(uint32_t *since) {
  if (!advPlayOn || advPlayAt >= advPlayT.n) return false;
  const RaidEvent &e = advPlayT.ev[advPlayAt];
  if (!e.barrier || !advPlayHit) return false;
  uint32_t hit, dur;
  advEvTiming(e, &hit, &dur);
  *since = millis() - advPlayFrom - hit;
  return true;
}

struct AdvFightLayout {
  int bossTop, bossGround, bossFit, barY;
  int seatY, seatH;
  int gridY, cellW, cellH, megaY;
};
static AdvFightLayout advFightLayout() {
  const AdvLayout L = advLayout();
  AdvFightLayout F;
  F.bossTop = L.top + 84 + 8;
  F.bossFit = 126;   // the boss fills this, feet to head
  F.bossGround = F.bossTop + F.bossFit + 4;
  F.barY = F.bossGround + 26;   // under the pool at its feet
  F.seatH = 44;
  F.seatY = F.barY + 62;
  F.megaY = F.seatY + RAID_SEATS * (F.seatH + 4) + 4;
  F.gridY = F.megaY + 50;
  F.cellW = (L.w - 12) / 2;
  int give, gx, gw, gh;
  advGiveUpRect(&gx, &give, &gw, &gh);
  F.cellH = (give - 12 - F.gridY - 12) / 2;
  if (F.cellH > 96) F.cellH = 96;
  return F;
}

static void advCellRect(uint8_t i, int *x, int *y, int *w, int *h) {
  const AdvLayout L = advLayout();
  const AdvFightLayout F = advFightLayout();
  *w = F.cellW; *h = F.cellH;
  *x = L.x + (i % 2) * (F.cellW + 12);
  *y = F.gridY + (i / 2) * (F.cellH + 12);
}

// The 2X switch, in the header's right end (the boss is drawn in full below it
// during a fight, so the silhouette's place is free). Solo only.
static void advSpeedRect(int *x, int *y, int *w, int *h) {
  const AdvLayout L = advLayout();
  *w = 76; *h = 48;
  *x = L.x + L.w - *w - 14;
  *y = L.top + 18;
}

// The TRANSFORM toggle, above the moves.
static void advMegaRect(int *x, int *y, int *w, int *h) {
  *w = 220; *h = 44;
  *x = CX - *w / 2;
  *y = advFightLayout().megaY;
}

// 2X in the header, solo only.
static void advDrawSpeed() {
  if (advNet()) return;
  int sx, sy, sw, sh;
  advSpeedRect(&sx, &sy, &sw, &sh);
  uiBoxDraw(sx, sy, sw, sh, 12, adv2x ? UI_INK : UI_BG_DAY);
  gfx->setTextColor(adv2x ? UI_WHITE : UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(sx + (sw - 24) / 2, sy + (sh - 16) / 2);
  gfx->print(adv2x ? "2X" : "1X");
}

static bool advCanMega() {
  const RaidSeat &s = gAdv.battle.seat[0];
  return s.form && !s.formed && forkFormUsable(s.form) && !s.mon.fainted();
}

// --- 12k. what a move does to the boss, and the transform ----------------------
//
// A move button shows its effectiveness against the boss before you choose:
// a super-effective hit breaks two shields (raidShieldBreak()), and nothing on
// screen said which moves those were. The number is the engine's own
// (battleEffVs(), on the boss's typing, a form's included), so the chip cannot
// disagree with the hit. A status move and a neutral one carry no chip.

// The boss's multiplier for a move, in percent; -1 for no chip.
static int advMoveEff(uint8_t mv) {
  if (!mv || mv >= MOVE_COUNT || MOVE_TBL[mv].cat == MC_STATUS) return -1;
  const int e = battleEffVs(MOVE_TBL[mv].type, gAdv.battle.boss.mon);
  return e == 100 ? -1 : e;
}
static char advEffShown[MOVE_SLOTS][6];   // what each button's chip said last frame (advmove_test)

// The chip at a button's bottom right: x2 / x4 green, x1/2 / x1/4 amber, x0 grey.
static void advEffChip(int x, int y, int w, int h, int eff, char *said) {
  said[0] = 0;
  if (eff < 0) return;
  if (eff == 0) snprintf(said, 6, "x0");
  else if (eff > 100) snprintf(said, 6, "x%d", eff / 100);
  else snprintf(said, 6, "x1/%d", 100 / eff);
  const int cw = (int)strlen(said) * 12 + 12, ch = 22;
  const int cx = x + w - cw - 8, cy = y + h - ch - 6;
  const uint16_t fill = eff == 0 ? UI_INK_SOFT : eff > 100 ? UI_BAR_OK : UI_BAR_WARN;
  uiBoxDraw(cx, cy, cw, ch, 6, fill);
  gfx->setTextSize(2);
  gfx->setTextColor(eff == 0 ? UI_WHITE : UI_INK);
  gfx->setCursor(cx + 6, cy + 3);
  gfx->print(said);
}

// The transform on screen: its seat, and ms since the event began at 1X. -1 if none.
static int advFormFx(uint32_t *t) {
  if (!advPlayOn || advPlayAt >= advPlayT.n) return -1;
  const RaidEvent &e = advPlayT.ev[advPlayAt];
  if (!e.transformed || e.actor >= RAID_SEATS) return -1;
  *t = (millis() - advPlayFrom) * advPlaySpeed();
  return e.actor;
}

// Its two sprites, streamed when a transform comes on screen and freed when the
// turn has played: what it was, and the form (the species' own if the form is
// not packed). Only a phone draws this screen, so the board never holds them.
static PmdMon advFormPmd[2];
static uint32_t advFormKey = 0;
static void advFormFree() {
  advFormPmd[0].unload();
  advFormPmd[1].unload();
  advFormKey = 0;
}
static void advFormLoad(const Combatant &c, uint8_t form) {
  const uint32_t key = (uint32_t)c.dex | (uint32_t)form << 16 | (c.shiny ? 1u << 24 : 0) | 1u << 25;
  if (advFormKey == key) return;
  advFormFree();
  advFormKey = key;
  advFormPmd[0].load(c.dex, c.shiny);
  const FormEntry *f = forkForm(form);
  if (!(f && advFormPmd[1].loadForm(c.dex, f->sub, c.shiny))) advFormPmd[1].load(c.dex, c.shiny);
}

// What the last frame drew (advmove_test): 0 nothing, 1 the old silhouette,
// 2 the new silhouette, 3 the new form in colour; and whether the flash was up.
static uint8_t advFormDrawn = 0;
static bool advFormFlashOn = false;

// One of its two looks, standing on groundY in a fitH box.
static void advFormSprite(uint8_t which, const Combatant &c, int cx, int groundY, int fitH, int maxW, bool white) {
  PmdMon &m = advFormPmd[which];
  if (m.loaded && m.has(PMD_IDLE)) {
    const uint8_t s = advBossScale(m, fitH, maxW);
    const bool was = gFitLine;
    gFitLine = false;
    gPmdSilCol = white ? UI_WHITE : -1;
    drawPmdActFit(m, PMD_IDLE, cx, groundY, millis(), true, white, s, s * m.acts[PMD_IDLE].h, 255 * s);
    gPmdSilCol = -1;
    gFitLine = was;
    return;
  }
  const uint8_t *th = thumbs.get(c.dex);
  if (th) drawThumbFit(th, cx, groundY - fitH / 2, fitH, white ? (int32_t)UI_WHITE : -1);
}

// The stage, in the caption box above its line: x, top, w, h are the box.
static void advFormStage(const Combatant &c, uint8_t form, int x, int top, int w, int h, uint32_t t) {
  advFormLoad(c, form);
  const int fitH = h - 84 > 60 ? h - 84 : 60;
  const int cx = x + w / 2, ground = top + h - 48, cy = ground - fitH / 2;
  const int reach = (h - 56) / 2;
  if (t < ADV_FORM_HIT_MS) {
    const float u = (float)t / ADV_FORM_HIT_MS;
    // a halo that grows, and rays that turn, behind it
    const uint16_t glow = lerp565(UI_WHITE, UI_BAR_WARN, 1, 2);
    const int halo = 20 + (int)(u * (reach - 20));
    for (int k = 0; k < 3; k++) if (halo - k * 6 > 0) gfx->drawCircle(cx, cy, halo - k * 6, glow);
    const float base = millis() * 0.004f;
    for (int i = 0; i < 12; i++) {
      const float a = base + i * 0.5235988f;
      const int len = reach * 2 / 3 + (int)(reach / 3 * (0.5f + 0.5f * sinf(millis() * 0.012f + i)));
      gfx->drawLine(cx, cy, cx + (int)(cosf(a) * len), cy + (int)(sinf(a) * len), glow);
    }
    // the two shapes in white, trading places faster and faster
    const uint32_t period = 60 + (uint32_t)(220 * (1.0f - u));
    const uint8_t which = (t / period) % 2 ? 1 : 0;
    advFormSprite(which, c, cx, ground, fitH, w - 40, true);
    advFormDrawn = (uint8_t)(1 + which);
    return;
  }
  advFormSprite(1, c, cx, ground, fitH, w - 40, false);
  advFormDrawn = 3;
  const uint32_t f = t - ADV_FORM_HIT_MS;
  if (f < ADV_FORM_FLASH_MS) {   // the flash: a white disc over it that closes, then a ring leaving
    advFormFlashOn = true;
    const int half = ADV_FORM_FLASH_MS / 2;
    if ((int)f < half) gfx->fillCircle(cx, cy, 8 + (reach + 12) * (half - (int)f) / half, UI_WHITE);
    else {
      const int r = reach + ((int)f - half) * 30 / half;
      gfx->drawCircle(cx, cy, r, UI_BAR_WARN);
      gfx->drawCircle(cx, cy, r + 1, UI_BAR_WARN);
      gfx->drawCircle(cx, cy, r + 2, UI_WHITE);
    }
    return;
  }
  for (int q = 0; q < 6; q++) {   // and a few sparkles rising off the new form
    const int age = (int)f - ADV_FORM_FLASH_MS - q * 50;
    if (age < 0 || age > 500) continue;
    const int sx = cx - fitH / 2 + (q * 37 % 6) * fitH / 5;
    const int sy = ground - age * (fitH + 10) / 500;
    advStar(sx, sy, 3 + q % 2, q % 2 ? UI_BAR_WARN : UI_INK_SOFT);
  }
}

static bool advMovesOn = false, advBannerOn = false;   // what the move area drew last frame
static char advBannerText[64] = "";   // what the banner said last (advround_test)

static void renderAdvFight() {
  const AdvLayout L = advLayout();
  const AdvFightLayout F = advFightLayout();
  advPlayTick();
  if (!advPlayOn && gAdv.phase == ADV_FIGHT) advPreTake();
  static AdvShow live;
  if (!advPlayOn) { live.b = gAdv.battle; live.hearts = gAdv.hearts; live.stage = gAdv.stage; }
  AdvShow &V = advPlayOn ? advShowS : live;
  const uint32_t ghostDt = advHpAt ? millis() - advHpAt : 1000;
  advEaseHp(V);
  advEaseGhost(advShowMon(V, RAID_BOSS_ACTOR).hp, ghostDt);
  advGreyMask = 0;
  advFlyingN = advBreakingN = advSparkN = advSinkPx = 0;
  advReviveFlashOn = false;
  advFormDrawn = 0;
  advFormFlashOn = false;
  advHeartsDrawn = advHeartsShown(V.hearts);
  advDrawHeader(true, advHeartsDrawn, V.stage);
  advDrawSpeed();
  const RaidBoss &k = V.b.boss;
  int qy = advQuake();   // everything under the header shakes as the boss lands a blow
  // 12l: the intro. It drops in at an ordinary size from behind the header,
  // lands with a thump, then grows to its full size in its aura.
  const int iT = advPlayOn ? -1 : advIntroT();
  advBossGrow = -1;
  advBossDrop = 0;
  if (iT >= 0) {
    if (iT < ADV_DROP_MS) {
      const float u = (float)iT / ADV_DROP_MS;
      advBossDrop = (int)(F.bossFit * 1.4f * (1.0f - u * u));
      advBossGrow = 0;
    } else if (iT < ADV_LAND_MS) {
      advBossGrow = 0;
      qy = ((iT / 40) % 2 ? 1 : -1) * 5 * (ADV_LAND_MS - iT) / (ADV_LAND_MS - ADV_DROP_MS);
    } else if (iT < ADV_GROWN_MS) {
      const float u = (float)(iT - ADV_LAND_MS) / (ADV_GROWN_MS - ADV_LAND_MS);
      advBossGrow = (int)(100 * (1.0f - (1.0f - u) * (1.0f - u)));
    }
  }
  advBossSprite(k, CX, F.bossGround + qy, F.bossFit, L.w - 40);
  if (advBossDrop) { advDrawHeader(true, advHeartsDrawn, V.stage); advDrawSpeed(); }   // it falls from behind the header
  advBubbleR = advShardsN = advSlotsFull = advSlotsHollow = 0;
  advStarsOn = advDefDownOn = advBubbleHitOn = false;
  if (advBossGrow < 0)
    advShieldBubble(k, CX, F.bossGround + qy - F.bossFit / 2, F.bossFit / 2 + 8,
                    advBossTopY > F.bossTop - 20 ? advBossTopY : F.bossTop);

  // the boss's name, HP and shields
  char nm[32];
  const FormEntry *f = forkForm(k.form);
  snprintf(nm, sizeof(nm), f ? "%s %s" : "%s", k.mon.name, f ? f->label : "");
  gfx->setTextColor(gNight ? UI_INK_NIGHT : UI_INK);
  forkExpLine(nm, F.barY + qy, 2, L.w);
  const int bw = L.w - 40, bx = L.x + 20, by = F.barY + 22 + qy;
  gfx->fillRoundRect(bx, by, bw, 14, 7, UI_TRACK);
  float bossHp = advHpF[RAID_BOSS_ACTOR];
  if (advBossGrow >= 0) bossHp = bossHp * advBossGrow / 100;   // 12l: the bar fills as it grows
  const int fw = k.mon.maxHp ? (int)(bw * bossHp / k.mon.maxHp) : 0;
  const int gw = k.mon.maxHp ? (int)(bw * advGhostF / k.mon.maxHp) : 0;
  if (gw > fw && advBossGrow < 0) gfx->fillRoundRect(bx, by, gw < bw ? gw : bw, 14, 7, 0xFF2D);   // what it just lost
  if (fw > 0) gfx->fillRoundRect(bx, by, fw < bw ? fw : bw, 14, 7, UI_BAR_BAD);
  for (uint8_t i = k.barrier; i < RAID_BARRIERS_MAX && k.barrierPct[i]; i++)   // barriers still ahead
    gfx->fillRect(bx + bw * k.barrierPct[i] / 100 - 1, by - 3, 3, 20, UI_INK);
  uint32_t since;
  if (k.barrier && advBarrierFlash(&since) && since < 700 / advPlaySpeed()) {
    // The bar stopped dead on a barrier: its marker flares where the HP stopped.
    const int mx = bx + bw * k.barrierPct[k.barrier - 1] / 100;
    const bool on = (since / 90) % 2 == 0;
    gfx->fillRect(mx - 3, by - 9, 7, 32, on ? UI_WHITE : UI_BAR_WARN);
    gfx->drawRect(mx - 4, by - 10, 9, 34, UI_INK);
    const int rr = 8 + (int)since * 18 / (700 / advPlaySpeed());
    gfx->drawCircle(mx, by + 7, rr, UI_BAR_WARN);
    gfx->drawCircle(mx, by + 7, rr + 1, UI_BAR_WARN);
  }
  if (advBossGrow < 0) advShieldRow(k, by + 28);   // the shields, as diamonds (shakes with the bar)

  const bool net = advNet();
  uint32_t bEl = 0, bHit = 0;
  uint16_t bCol = 0;
  const int bTarget = advBossTarget(&bEl, &bHit, &bCol), bAim = advBossAim();
  uint32_t dSince = 0, rT = 0;
  const uint8_t dMask = advDownFx(&dSince);
  const int rSeat = advReviveFx(&rT);
  uint32_t fT = 0;
  const int fSeat = advFormFx(&fT);
  int rowYs[RAID_SEATS];
  for (uint8_t i = 0; i < RAID_SEATS; i++) {
    const RaidSeat &st = V.b.seat[i];
    const int ry = F.seatY + i * (F.seatH + 4) + qy;
    Combatant c = st.mon;
    const float hp = advHpF[i];
    c.hp = (uint16_t)(hp < 0 ? 0 : hp + 0.5f);
    rowYs[i] = ry;
    const AdvMotion m = advMotion(i);
    const bool aimed = bAim == i;
    // Down: grey from the moment its bar has drained, until it comes back.
    const bool falling = (dMask >> i) & 1;
    if (st.occupied() && !st.mon.hp && !(falling && dSince < ADV_FALL_MS)) {
      const int sink = !falling ? 255
                     : dSince >= ADV_FALL_MS + ADV_SINK_MS ? 255
                     : (int)(dSince - ADV_FALL_MS) * 255 / ADV_SINK_MS;
      advDownRow(st.mon, L.x, ry, L.w, F.seatH, sink);
      advGreyMask |= 1 << i;
      if (rSeat == i) advReviveSparkle(L.x, ry, L.w, F.seatH, rT);
      continue;
    }
    if (m.acting && st.occupied())   // whose action this is
      gfx->fillRoundRect(L.x - 4 + m.dx, ry - 3, L.w + 8, F.seatH + 6, 12, UI_BAR_WARN);
    else if (aimed)   // the boss's mark on the seat it is going for, from the windup
      gfx->fillRoundRect(L.x - 4 + m.dx, ry - 3, L.w + 8, F.seatH + 6, 12,
                         m.hurt && (bEl / 70) % 2 == 0 ? UI_WHITE : UI_BAR_BAD);
    advMonRow(c, st.formed ? st.form : 0, L.x + m.dx, ry, L.w, F.seatH, i == 0, true);
    if (m.hurt) {
      gfx->drawRoundRect(L.x + m.dx, ry, L.w, F.seatH, 10, UI_BAR_BAD);
      gfx->drawRoundRect(L.x + m.dx + 1, ry + 1, L.w - 2, F.seatH - 2, 9, UI_BAR_BAD);
    }
    if (rSeat == i) advReviveSparkle(L.x, ry, L.w, F.seatH, rT);
    if (fSeat == i && fT >= ADV_FORM_HIT_MS && fT < ADV_FORM_HIT_MS + ADV_FORM_FLASH_MS) {
      // its row flashes as it takes the form (its typing and maximum land now)
      const int g = (int)(fT - ADV_FORM_HIT_MS) / 26;
      gfx->drawRoundRect(L.x - 2 - g, ry - 2 - g, L.w + 4 + 2 * g, F.seatH + 4 + 2 * g, 12 + g, UI_WHITE);
      gfx->drawRoundRect(L.x - 3 - g, ry - 3 - g, L.w + 6 + 2 * g, F.seatH + 6 + 2 * g, 13 + g, UI_BAR_WARN);
    }
    if (!net || !st.occupied() || advPlayOn) continue;
    // whose seat, over its HP bar, and a dot once a person has chosen
    gfx->setTextSize(1);
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setCursor(L.x + L.w - 132, ry + 4);
    gfx->print(advSeatOwner(i));
    if (st.chooser != SEAT_AI && st.mon.hp)
      gfx->fillCircle(L.x + L.w - 8, ry + 8, 4, ((gRaid.pickMask >> i) & 1) ? UI_BAR_OK : UI_TRACK);
  }

  if (bTarget >= 0 && bEl + 90 / advPlaySpeed() >= bHit && bEl < bHit + 200 / advPlaySpeed()) {
    // the blow: a streak from the boss down to the seat's creature, as it lands
    const int x1 = CX, y1 = F.bossGround - F.bossFit / 3 + qy;
    const int x2 = L.x + F.seatH / 2 + 4, y2 = F.seatY + bTarget * (F.seatH + 4) + F.seatH / 2 + qy;
    for (int o = -3; o <= 3; o++) gfx->drawLine(x1 + o, y1, x2 + o, y2, o == 0 || o == 1 ? UI_WHITE : bCol);
    gfx->fillCircle(x2, y2, 10, UI_WHITE);
    gfx->drawCircle(x2, y2, 12, bCol);
    gfx->drawCircle(x2, y2, 13, bCol);
  }

  int x0, y0, w0, h0, x3, y3, w3, h3;
  advCellRect(0, &x0, &y0, &w0, &h0);
  advCellRect(3, &x3, &y3, &w3, &h3);
  const int top = F.megaY, boxH = y3 + h3 - top;
  for (uint8_t i = 0; i < MOVE_SLOTS; i++) advEffShown[i][0] = 0;
  advMovesOn = false;
  advBannerOn = false;
  if (iT >= 0 || (advFx == ADV_FX_INTRO && !advPlayOn)) {
    // 12l: no moves until it has arrived; then the banner, sliding in
    if (iT >= ADV_GROWN_MS) {
      const int sl = iT - ADV_GROWN_MS < 160 ? (160 - (iT - ADV_GROWN_MS)) * L.w / 160 : 0;
      const int bh = 96, by2 = top + (boxH - bh) / 2;
      gfx->fillRoundRect(L.x - sl, by2, L.w, bh, 14, UI_WHITE);
      gfx->fillRect(L.x - sl + 14, by2 + 10, L.w - 28, 6, UI_BAR_BAD);
      gfx->fillRect(L.x - sl + 14, by2 + bh - 16, L.w - 28, 6, UI_BAR_BAD);
      gfx->drawRoundRect(L.x - sl, by2, L.w, bh, 14, UI_INK);
      char b[64];   // the name as the boss's row says it, form and all
      snprintf(b, sizeof(b), T(S_WILD_MET), nm);
      strncpy(advBannerText, b, sizeof(advBannerText) - 1);
      gfx->setTextColor(UI_INK);
      forkExpLine(b, by2 + bh / 2 - 8, 2, L.w - 24);
      advBannerOn = true;
    }
  } else if (advPlayOn && fSeat >= 0) {   // a transform: its own stage, dark, its line beneath
    uiBoxDrawL(L.x, top, L.w, boxH, 12, UI_INK, UI_INK_SOFT);
    advFormStage(V.b.seat[fSeat].mon, V.b.seat[fSeat].form, L.x, top, L.w, boxH, fT);
    gfx->setTextColor(UI_WHITE);
    if (advLineN) forkExpLine(advLine[0], top + boxH - 34, 2, L.w - 24);
  } else if (advPlayOn) {   // the event on screen, or how the fight ended
    uiBoxDraw(L.x, top, L.w, boxH, 12, UI_WHITE);
    gfx->setTextColor(UI_INK);
    if (advPlayAt >= advPlayT.n) {
      const char *end = advPlayEnd == ADV_END_BOSS ? FT(FS_ADV_WON)
                      : advPlayEnd == ADV_END_LOST ? FT(FS_ADV_LOST) : T(S_BTL_WIN);
      gfx->setTextColor(advPlayEnd == ADV_END_LOST ? UI_BAR_BAD : UI_INK);
      forkExpLine(end, top + boxH / 2 - 12, 3, L.w - 24);
    } else {
      const int rowH = 26, y = top + (boxH - advLineN * rowH) / 2;
      for (uint8_t r = 0; r < advLineN; r++)
        forkExpLine(advLine[r], y + r * rowH, 2, L.w - 24);
    }
  } else if (!forkRaidMyTurn()) {   // chosen (or down): the others are still deciding
    uiBoxDrawL(L.x, top, L.w, boxH, 12, UI_BG_DAY, UI_INK_SOFT);
    gfx->setTextColor(UI_INK);
    forkExpLine(FT(FS_RAID_WAIT), top + boxH / 2 - 8, 2, L.w - 20);
  } else {
    if (advCanMega()) {
      const char *lab = forkForm(gAdv.battle.seat[0].form)->label;
      int mx, my, mw, mh;
      advMegaRect(&mx, &my, &mw, &mh);
      uiBoxDraw(mx, my, mw, mh, 12, advMega ? UI_BAR_BAD : UI_BG_DAY);
      gfx->setTextColor(advMega ? UI_WHITE : UI_INK);
      forkExpLine(lab, my + 14, 2, mw - 12);
    }
    const Combatant &me = gAdv.battle.seat[0].mon;
    advMovesOn = true;
    for (uint8_t i = 0; i < MOVE_SLOTS; i++) {
      int x, y, w, h;
      advCellRect(i, &x, &y, &w, &h);
      const uint8_t mv = me.moves[i];
      uiBoxDraw(x, y, w, h, 10, mv ? UI_BG_DAY : UI_TRACK);
      if (!mv) continue;
      const char *name = moveName(mv);
      gfx->setTextColor(UI_INK);
      gfx->setTextSize(strlen(name) <= 14 ? 2 : 1);
      gfx->setCursor(x + 10, y + 8);
      gfx->print(name);
      drawTypeChip(x + 10, y + h - 22, MOVE_TBL[mv].type);
      advEffChip(x, y, w, h, advMoveEff(mv), advEffShown[i]);
    }
  }
  advDrawGiveUp();
  advHeartFlight(L.x, rowYs, F.seatH);   // over everything
}

// The fight's own taps. A turn being played back takes every tap before this
// (forkAdvTap()), so here the moves are on screen.
static bool advFightTap(int16_t x, int16_t y) {
  int mx, my, mw, mh;
  advMegaRect(&mx, &my, &mw, &mh);
  if (advCanMega() && y >= my && y <= my + mh && x >= mx && x <= mx + mw) {
    advMega = !advMega;
    sfxPlay(SFX_TAP);
    return true;
  }
  if (!forkRaidMyTurn()) return true;   // waiting: nothing here to press
  for (uint8_t i = 0; i < MOVE_SLOTS; i++) {
    int cx, cy, cw, ch;
    advCellRect(i, &cx, &cy, &cw, &ch);
    if (x < cx || x > cx + cw || y < cy || y > cy + ch) continue;
    if (advNet()) {   // the host resolves; the turn's story arrives as gRaid.turnNew
      if (!gRaid.act(i, advMega && advCanMega())) { sfxPlay(SFX_DENY); return true; }
      advMega = false;
      sfxPlay(SFX_TAP);
      return true;
    }
    advPreTake();   // the fight this turn is played from
    RaidTurn t;
    if (!advTurn(i, advMega && advCanMega(), t)) { sfxPlay(SFX_DENY); return true; }
    advMega = false;
    sfxPlay(SFX_TAP);
    advNote[0] = 0;
    advPlayBegin(t);
    return true;
  }
  return false;
}

// --- CATCH: swap or not ---------------------------------------------------------------

static void advTwoButtons(int *y, int *h, int *w) {
  int gx, gy, gw, gh;
  advGiveUpRect(&gx, &gy, &gw, &gh);
  *h = 96; *y = gy - 20 - *h;
  *w = (advLayout().w - 20) / 2;
}

// --- 12l. the catch, played --------------------------------------------------------

// A ball of radius r at (cx, cy) turned by `ang` radians: red over white, a
// dark band and its button. Drawn a pixel at a time so it can tilt.
static void advBall(int cx, int cy, int r, float ang, bool lit) {
  const float c = cosf(ang), sn = sinf(ang);
  const int band = r / 6 + 1, btn = r / 3;
  for (int dy = -r; dy <= r; dy++)
    for (int dx = -r; dx <= r; dx++) {
      if (dx * dx + dy * dy > r * r) continue;
      const float ux = dx * c + dy * sn, uy = -dx * sn + dy * c;   // into the ball's own frame
      uint16_t col;
      if (ux * ux + uy * uy <= (float)btn * btn) col = ux * ux + uy * uy <= (float)(btn - 3) * (btn - 3) ? (lit ? UI_BAR_WARN : UI_WHITE) : UI_INK;
      else if (uy < -band) col = UI_BAR_BAD;
      else if (uy > band) col = UI_WHITE;
      else col = UI_INK;
      if (dx * dx + dy * dy > (r - 2) * (r - 2)) col = UI_INK;   // its outline
      gfx->fillRect(cx + dx, cy + dy, 1, 1, col);
    }
}

// What the catch drew last frame (advround_test): its beat (0 the throw,
// 1 into the ball, 2 the fall, 3 a wobble, 4 the click), the creature's box
// (0 once it is in), and the ball's tilt.
static int advCatchBeat = -1, advCatchMonBox = 0, advCatchSparks = 0;
static float advCatchTilt = 0;

static void advCatchScene(const AdvMon &m, int hy, uint32_t t) {
  const AdvLayout L = advLayout();
  const int cy = hy + 150, ground = hy + 250, r = 22;
  int bx = CX, by = cy - 20, box = 180;
  float ang = 0;
  bool lit = false;
  const uint8_t *th = thumbs.get(m.dex);
  advCatchMonBox = 0;
  advCatchSparks = 0;
  // its sounds, once each, as their beats are reached
  static const uint32_t AT[6] = { ADV_INBALL_MS - 300, ADV_FALL_END_MS, ADV_FALL_END_MS + ADV_WOBBLE_MS,
                                  ADV_FALL_END_MS + 2 * ADV_WOBBLE_MS, ADV_CLICK_MS, 0xFFFFFFFF };
  static const uint8_t CUE[5] = { SFX_BEAM, SFX_TAP, SFX_TAP, SFX_TAP, SFX_MEDAL };
  while (advFxBeat < 5 && t >= AT[advFxBeat]) sfxPlay(CUE[advFxBeat++]);
  if (t < ADV_THROW_MS) {   // the throw: an arc up from the bottom left, spinning
    advCatchBeat = 0;
    if (th) drawThumbFit(th, CX, cy, box);
    advCatchMonBox = box;
    const float u = (float)t / ADV_THROW_MS;
    const int x0 = L.x + 30, y0 = hy + 430;
    bx = x0 + (int)((CX - x0) * u);
    by = y0 + (int)((cy - 20 - y0) * u) - (int)(160 * sinf(u * 3.14159f));
    ang = u * 12.0f;
  } else if (t < ADV_INBALL_MS) {   // it opens: the creature goes in as a white shape
    advCatchBeat = 1;
    const float u = (float)(t - ADV_THROW_MS) / (ADV_INBALL_MS - ADV_THROW_MS);
    box = (int)(180 * (1.0f - u));
    by = cy - 70;
    if (th && box > 4) drawThumbFit(th, CX, cy - (int)(50 * u), box, UI_WHITE);
    advCatchMonBox = box > 4 ? box : 0;
    for (int i = -2; i <= 2; i++)   // the beam that draws it in
      gfx->drawLine(bx + i * 4, by + r - 4, CX + i * box / 6, cy - (int)(50 * u), UI_BAR_WARN);
    lit = true;
  } else if (t < ADV_FALL_END_MS) {   // the fall, and a small bounce
    advCatchBeat = 2;
    const float u = (float)(t - ADV_INBALL_MS) / (ADV_FALL_END_MS - ADV_INBALL_MS);
    const float f = u < 0.8f ? (u / 0.8f) * (u / 0.8f) : 1.0f - 0.15f * sinf((u - 0.8f) / 0.2f * 3.14159f);
    by = cy - 70 + (int)((ground - r - (cy - 70)) * f);
  } else if (t < ADV_CLICK_MS) {   // three wobbles, a pause after each
    advCatchBeat = 3;
    by = ground - r;
    const uint32_t local = (t - ADV_FALL_END_MS) % ADV_WOBBLE_MS;
    if (local < 250) ang = 0.5f * sinf(6.2831853f * local / 250);
    bx += (int)(ang * 12);
  } else {   // the click: it settles, its button lights, stars burst
    advCatchBeat = 4;
    by = ground - r;
    lit = true;
    const int age = (int)(t - ADV_CLICK_MS);
    for (int q = 0; q < 6; q++) {
      const float a = q * 1.0471976f - 1.5707963f;
      const int d = 26 + age * 70 / (ADV_CATCH_MS - ADV_CLICK_MS);
      advStar(bx + (int)(cosf(a) * d), by + (int)(sinf(a) * d), 4, q % 2 ? UI_BAR_WARN : UI_INK_SOFT);
      advCatchSparks++;
    }
  }
  // a shadow under it on the ground, from the fall on
  if (advCatchBeat >= 2) {
    for (int dy = -3; dy <= 3; dy++) {
      const int hw = (int)(18 * sqrtf(1.0f - dy * dy / 9.0f));
      gfx->drawFastHLine(bx - hw, ground + 4 + dy, 2 * hw, UI_TRACK);
    }
  }
  advCatchTilt = ang;
  advBall(bx, by, r, ang, lit);
}

static bool advCatchButtonsOn = false;   // last frame (advround_test)

static void renderAdvCatch() {
  const AdvLayout L = advLayout();
  const int hy = advDrawHeader(false, gAdv.hearts, gAdv.stage);
  const AdvMon &m = gAdv.caught[gAdv.caughtN ? gAdv.caughtN - 1 : 0];
  advCatchButtonsOn = false;
  advCatchBeat = -1;
  if (advFx == ADV_FX_CATCH) {   // 12l: the ball first; the choice once it has clicked
    const uint32_t t = advFxT();
    if (advFx == ADV_FX_CATCH) {
      advCatchScene(m, hy, t);
      advDrawGiveUp();
      return;
    }
  }
  Combatant c;
  advBuild(c, m, advLevel(), false);
  char b[40];
  snprintf(b, sizeof(b), FT(FS_ADV_CAUGHT_FMT), c.name);
  gfx->setTextColor(gNight ? UI_INK_NIGHT : UI_INK);
  forkExpLine(b, hy + 20, 3, L.w);
  advThumb(m.dex, CX, hy + 150, 180);
  if (m.shiny) { gfx->setTextSize(2); gfx->setCursor(CX + 80, hy + 70); gfx->print("*"); }
  advMonRow(c, advSeatFormOf(m.dex), L.x, hy + 260, L.w, 64, true, false);
  advMonRow(gAdv.seat[0], 0, L.x, hy + 340, L.w, 64, false, true);
  int y, h, w;
  advTwoButtons(&y, &h, &w);
  if (!forkRaidMyTurn()) {   // decided: the others have not
    gfx->setTextColor(gNight ? UI_INK_NIGHT : UI_INK);
    forkExpLine(FT(FS_RAID_WAIT), y + h / 2 - 8, 2, L.w);
    advDrawGiveUp();
    return;
  }
  const char *lab[2] = { FT(FS_ADV_SWAP), FT(FS_ADV_STAY) };
  advCatchButtonsOn = true;
  for (int i = 0; i < 2; i++) {
    const int x = L.x + i * (w + 20);
    uiBoxDraw(x, y, w, h, 16, i == 0 ? UI_BAR_OK : UI_BG_DAY);
    gfx->setTextColor(i == 0 ? UI_WHITE : UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(x + w / 2 - (int)strlen(lab[i]) * 6, y + h / 2 - 8);
    gfx->print(lab[i]);
  }
  advDrawGiveUp();
}

static bool advCatchTap(int16_t x, int16_t y) {
  const AdvLayout L = advLayout();
  int by, bh, bw;
  advTwoButtons(&by, &bh, &bw);
  if (y < by || y > by + bh) return false;
  const bool swap = x < L.x + bw + 10;
  if (!forkRaidMyTurn()) return true;
  if (advNet()) { sfxPlay(gRaid.catchChoice(swap) ? SFX_TAP : SFX_DENY); return true; }
  if (!advCatch(swap)) { sfxPlay(SFX_DENY); return true; }
  sfxPlay(SFX_TAP);
  return true;
}

// --- KEEP: one catch, or nothing -----------------------------------------------------------

static void advKeepRect(uint8_t i, int *x, int *y, int *w, int *h) {
  const AdvLayout L = advLayout();
  *x = L.x; *w = L.w; *h = 64;
  *y = L.top + 84 + 64 + i * (*h + 8);
}

// The KEEP's heading. A fight is lost only by spending the last heart
// (raidResolve()), so a run that ends with hearts left was GIVEN UP -- by this
// player, or on a guest's phone by the host -- and must not read as a defeat.
const char *uiAdvKeepTitle() {
  if (gAdv.won) return FT(FS_ADV_WON);
  return gAdv.hearts ? FT(FS_ADV_ENDED) : FT(FS_ADV_LOST);
}

static bool advKeepListOn = false;   // the KEEP ONE list drawn last frame (advround_test)
static void renderAdvKeep() {
  const AdvLayout L = advLayout();
  const int hy = advDrawHeader(false, gAdv.hearts, gAdv.stage);
  advCatchBeat = -1;
  if (advFx == ADV_FX_CATCH && gAdv.caughtN) {   // a won run: the boss into the ball first
    const uint32_t t = advFxT();
    if (advFx == ADV_FX_CATCH) {
      advCatchScene(gAdv.caught[gAdv.caughtN - 1], hy, t);
      advKeepListOn = false;
      return;
    }
  }
  advKeepListOn = true;
  gfx->setTextColor(gNight ? UI_INK_NIGHT : UI_INK);
  forkExpLine(uiAdvKeepTitle(), hy + 12, 3, L.w);
  forkExpLine(FT(FS_ADV_KEEP), hy + 44, 2, L.w);
  for (uint8_t i = 0; i <= gAdv.caughtN; i++) {
    int x, y, w, h;
    advKeepRect(i, &x, &y, &w, &h);
    const bool sel = advKeepPick == (i < gAdv.caughtN ? (int16_t)i : (int16_t)ADV_KEEP_NONE);
    if (i == gAdv.caughtN) {   // nothing, for double coins
      uiBoxDraw(x, y, w, h, 10, sel ? UI_BAR_WARN : UI_BG_DAY);
      gfx->setTextColor(UI_INK);
      forkExpLine(FT(FS_ADV_NONE), y + h / 2 - 8, 2, w - 16);
      break;
    }
    Combatant c;
    advBuild(c, gAdv.caught[i], advLevel(), true);
    const uint8_t form = gAdv.caught[i].form;
    advMonRow(c, form, x, y, w, h, true, false);
    if (gAdv.caught[i].shiny) { gfx->setTextColor(UI_BAR_WARN); gfx->setTextSize(2); gfx->setCursor(x + w - 30, y + 8); gfx->print("*"); }
    if (sel) {
      gfx->drawRoundRect(x - 3, y - 3, w + 6, h + 6, 12, UI_BAR_WARN);
      gfx->drawRoundRect(x - 2, y - 2, w + 4, h + 4, 12, UI_BAR_WARN);
    }
  }
  // the reward for what is chosen, then the button
  int y, h, w;
  advTwoButtons(&y, &h, &w);
  // A host finishing before its guests have the KEEP would strand their
  // catches (fork_raidnet.h, allSeen()); a guest who drops out stops counting.
  const bool held = advNet() && gRaid.isHost && !gRaid.allSeen();
  const bool chosen = advKeepPick >= 0 && !held;
  if (advKeepPick >= 0) {
    const AdvReward rw = advReward((uint8_t)advKeepPick);
    char b[40];
    snprintf(b, sizeof(b), FT(FS_GOT_COINS), (unsigned long)rw.coins);
    if (rw.item) {
      char it[24];
      snprintf(it, sizeof(it), "  %s x%u", itemEntry(rw.item).name, (unsigned)rw.itemN);
      strncat(b, it, sizeof(b) - strlen(b) - 1);
    }
    gfx->setTextColor(gNight ? UI_INK_NIGHT : UI_INK);
    forkExpLine(b, y - 30, 2, L.w);
  }
  uiBoxDrawL(L.x, y, L.w, h, 16, chosen ? UI_BAR_OK : UI_TRACK, chosen ? UI_INK : UI_INK_SOFT);
  gfx->setTextColor(chosen ? UI_WHITE : UI_INK_SOFT);
  forkExpLine(held ? FT(FS_RAID_WAIT) : FT(FS_ADV_DONE), y + h / 2 - (held ? 8 : 12), held ? 2 : 3, L.w - 24);
}

PartyMon caughtPartyMon(int16_t dex, uint8_t lvl, const uint8_t iv[4], bool shiny, const uint8_t moves[MOVE_SLOTS]);
bool storeCaughtMon(const PartyMon &m);

// Banks the chosen catch, pays, and only then ends the run (fork_adv.h): a cut
// in between repeats a payout, never loses the creature.
static void advKeepConfirm() {
  const uint8_t pick = (uint8_t)advKeepPick;
  const AdvReward rw = advReward(pick);
  if (pick < gAdv.caughtN) {
    const AdvMon &m = gAdv.caught[pick];
    Combatant c;
    AdvMon plain = m;
    plain.form = 0;
    advBuild(c, plain, advLevel(), false);
    const PartyMon pm = caughtPartyMon(m.dex, advLevel(), m.iv, m.shiny, c.moves);
    if (!storeCaughtMon(pm)) { sfxPlay(SFX_DENY); return; }
    // A Mega or G-Max boss comes home able to transform; a fusion as itself.
    if (m.form) forkKeepForm(forkKeyOf(m.iv[0], m.iv[1], m.iv[2], m.iv[3], m.shiny), m.dex, m.form);
    snprintf(advNote, sizeof(advNote), FT(FS_ADV_KEPT_FMT), DEX_TBL[m.dex].name);
  } else {
    advNote[0] = 0;
  }
  if (rw.coins) forkAddCoins(rw.coins);
  if (rw.item) bag.add(rw.item, rw.itemN);
  advFinish();
  advKeepPick = -1;
  advQuietUntil = deadlineIn(800);
  sfxPlay(SFX_VICTORY);
}

static bool advKeepTap(int16_t x, int16_t y) {
  for (uint8_t i = 0; i <= gAdv.caughtN; i++) {
    int bx, by, bw, bh;
    advKeepRect(i, &bx, &by, &bw, &bh);
    if (x >= bx && x <= bx + bw && y >= by && y <= by + bh) {
      advKeepPick = i < gAdv.caughtN ? (int16_t)i : (int16_t)ADV_KEEP_NONE;
      sfxPlay(SFX_TAP);
      return true;
    }
  }
  int y0, h, w;
  advTwoButtons(&y0, &h, &w);
  if (y >= y0 && y <= y0 + h) {
    if (advKeepPick < 0) { sfxPlay(SFX_DENY); return true; }
    if (advNet() && gRaid.isHost && !gRaid.allSeen()) { sfxPlay(SFX_DENY); return true; }
    advKeepConfirm();
    return true;
  }
  return false;
}

// --- with other players: finding a host, and losing one (12e part 3) -----------

// BROWSE lists adventure hosts; JOINING and FAILED say one thing. The bottom
// button is BACK (OK when FAILED) in GIVE UP's place; TYPE AN ADDRESS above it.
static void advBrowseRow(uint8_t i, int *x, int *y, int *w, int *h) {
  const AdvLayout L = advLayout();
  *x = L.x; *w = L.w; *h = 72;
  *y = L.top + 110 + i * (*h + 12);
}
static void advBrowseTypeRect(int *x, int *y, int *w, int *h) {
  int gx, gy, gw, gh;
  advGiveUpRect(&gx, &gy, &gw, &gh);
  const AdvLayout L = advLayout();
  *x = L.x; *w = L.w; *h = 64; *y = gy - 20 - *h;
}
static uint8_t advBrowseRows() {
  int tx, ty, tw, th;
  advBrowseTypeRect(&tx, &ty, &tw, &th);
  uint8_t n = 0;
  for (; n < NET_LIST_MAX; n++) {
    int x, y, w, h;
    advBrowseRow(n, &x, &y, &w, &h);
    if (y + h > ty - 12) break;
  }
  return n;
}
static const char *advRefuseText() {
  if (gRaid.state == RNET_LOST) return FT(FS_RAID_R_SILENT);
  switch (gRaid.refused) {
    case RNR_PROTO: case RNR_BUILD: return FT(FS_RAID_R_VERSION);
    case RNR_FULL:    return FT(FS_RAID_R_FULL);
    case RNR_STARTED: return FT(FS_RAID_R_STARTED);
    default:          return FT(FS_RAID_R_GONE);
  }
}
static void advButton(int x, int y, int w, int h, const char *lab, bool live) {
  uiBoxDrawL(x, y, w, h, 12, live ? UI_BG_DAY : UI_TRACK, live ? UI_INK : UI_INK_SOFT);
  gfx->setTextColor(live ? UI_INK : UI_INK_SOFT);
  forkExpLine(lab, y + (h - 16) / 2, 2, w - 12);
}

static void renderAdvBrowse(uint8_t view) {
  const AdvLayout L = advLayout();
  gfx->setTextColor(UI_INK);
  int gx, gy, gw, gh;
  advGiveUpRect(&gx, &gy, &gw, &gh);
  if (view == RAIDV_JOINING) {
    forkExpLine(FT(FS_RAID_JOINING), L.top + 120, 3, L.w);
    advButton(gx, gy, gw, gh, T(S_BACK_BTN), true);
    return;
  }
  if (view == RAIDV_FAILED) {
    forkExpLine(advRefuseText(), L.top + 120, 3, L.w);
    advButton(gx, gy, gw, gh, FT(FS_RAID_OK), true);
    return;
  }
  forkExpLine(FT(FS_RAID_FIND), L.top + 24, 3, L.w);
  if (gAdv.phase == ADV_IDLE) {   // a fresh join pays; a rejoin does not
    const uint32_t cost = advStartCost(advToday());
    char b[40];
    if (cost) snprintf(b, sizeof(b), FT(FS_ADV_COST_FMT), (unsigned)cost, (unsigned long)forkData.st.coins);
    else snprintf(b, sizeof(b), "%s", FT(FS_ADV_FREE));
    gfx->setTextColor(UI_INK_SOFT);
    forkExpLine(b, L.top + 66, 2, L.w);
  }
  ForkNetHost hs[NET_LIST_MAX];
  const uint8_t n = forkNetHosts(hs, advBrowseRows());
  for (uint8_t i = 0; i < n; i++) {
    int x, y, w, h;
    advBrowseRow(i, &x, &y, &w, &h);
    uiBoxDraw(x, y, w, h, 12, UI_BG_DAY);
    gfx->setTextColor(UI_INK);
    forkExpLine(hs[i].name[0] ? hs[i].name : hs[i].addr, y + (h - 24) / 2, 3, w - 20);
  }
  if (!n) {
    gfx->setTextColor(UI_INK_SOFT);
    forkExpLine(FT(FS_NET_LOOKING), L.top + 140, 2, L.w);
    forkExpLine(FT(FS_NET_NONE), L.top + 170, 2, L.w);
  }
  int tx, ty, tw, th;
  advBrowseTypeRect(&tx, &ty, &tw, &th);
  advButton(tx, ty, tw, th, FT(FS_NET_TYPE), true);
  advButton(gx, gy, gw, gh, T(S_BACK_BTN), true);
}

static bool advBrowseTap(uint8_t view, int16_t x, int16_t y) {
  int gx, gy, gw, gh;
  advGiveUpRect(&gx, &gy, &gw, &gh);
  if (x >= gx && x <= gx + gw && y >= gy && y <= gy + gh) {   // BACK, or OK
    forkRaidStop();
    sfxPlay(SFX_TAP);
    return true;
  }
  if (view != RAIDV_BROWSE) return true;
  ForkNetHost hs[NET_LIST_MAX];
  const uint8_t n = forkNetHosts(hs, advBrowseRows());
  for (uint8_t i = 0; i < n; i++) {
    int bx, by, bw, bh;
    advBrowseRow(i, &bx, &by, &bw, &bh);
    if (x < bx || x > bx + bw || y < by || y > by + bh) continue;
    sfxPlay(forkNetJoin(hs[i].addr) ? SFX_TAP : SFX_DENY);   // forkRaidPoll() asks next frame
    return true;
  }
  int tx, ty, tw, th;
  advBrowseTypeRect(&tx, &ty, &tw, &th);
  if (x >= tx && x <= tx + tw && y >= ty && y <= ty + th) {
    sfxPlay(SFX_TAP);
    forkNetAskAddress();
    return true;
  }
  return true;
}

// AWAY: a guest's run with no host on the line (it went quiet, or the app was
// killed). The run stays drawn underneath; REJOIN finds the host again, and
// GIVE UP, still in its place, keeps what was caught.
static void advAwayRect(int *x, int *y, int *w, int *h) {
  const AdvLayout L = advLayout();
  *w = L.w - 60; *h = 80; *x = CX - *w / 2;
  *y = L.top + 84 + 200;
}
static void renderAdvAway() {
  const AdvLayout L = advLayout();
  int gx, gy, gw, gh;
  advGiveUpRect(&gx, &gy, &gw, &gh);
  const int top = L.top + 84 + 40, bot = gy - 16;
  uiBoxDraw(L.x, top, L.w, bot - top, 16, UI_WHITE);
  gfx->setTextColor(UI_INK);
  forkExpLine(FT(FS_RAID_AWAY), top + 60, 3, L.w - 20);
  int x, y, w, h;
  advAwayRect(&x, &y, &w, &h);
  uiBoxDraw(x, y, w, h, 16, UI_BAR_OK);
  gfx->setTextColor(UI_WHITE);
  forkExpLine(FT(FS_RAID_REJOIN), y + h / 2 - 12, 3, w - 20);
}

// A turn the host resolved, narrated once: on the host it is its own turn
// coming back from the protocol, on a guest the host's news. A fight already
// over drops it, as a solo run does (advFightTap()).
static void advTakeTurn() {
  if (!gRaid.turnNew) return;
  gRaid.turnNew = false;
  advPlayBegin(gRaid.turn);
}

// --- the tab -------------------------------------------------------------------------

void renderForkAdventure() {
  const ExploreLayout E = exploreLayout();
  advTakeTurn();
  if (gAdv.phase != ADV_LOAN) advNetLoan = -1;
  const uint8_t view = forkRaidView();
  if (view == RAIDV_BROWSE || view == RAIDV_JOINING || view == RAIDV_FAILED) {
    gNight = false;
    uiPanelBg();
    drawForkExploreTabs();
    renderAdvBrowse(view);
    uiChrome();
    gfx->flush();
    return;
  }
  // Idle shows the mountains, wherever the pet lives; a run is a plain page,
  // since its cards and headings cover the sky and must read at night too.
  if (gAdv.phase == ADV_IDLE) {
    gNight = pet.sleeping || sceneNight();
    if (E.groundY >= 0) uiOrigin(E.groundY - HORIZON);
    drawScene(4, millis(), gNight);
    if (E.groundY >= 0) uiOrigin(0);
  } else {
    gNight = false;
    uiPanelBg();
  }
  drawForkExploreTabs();
  if (advSureUntil && millis() >= advSureUntil) advSureUntil = 0;
  advPlayTick();
  advFxObserve();
  const uint32_t fxT = advFxT();
  if (advPlayOn) renderAdvFight();   // the last turn of a fight plays out first
  else switch (gAdv.phase) {
    case ADV_LOAN:  renderAdvLoan(); break;
    case ADV_DOOR:  renderAdvDoor(); break;
    case ADV_FIGHT:   // 12l: the intro opens at the door it came through
      if (advFx == ADV_FX_INTRO && advFxDoor && fxT < ADV_DOOR_OPEN_MS) renderAdvDoor((int)fxT);
      else renderAdvFight();
      break;
    case ADV_CATCH: renderAdvCatch(); break;
    case ADV_KEEP:  renderAdvKeep(); break;
    default:        renderAdvIdle(); break;
  }
  if (view == RAIDV_AWAY) renderAdvAway();
  uiChrome();
  gfx->flush();
}

static bool advTapIn(int16_t x, int16_t y, int bx, int by, int bw, int bh) {
  return x >= bx && x <= bx + bw && y >= by && y <= by + bh;
}

bool forkAdvTap(int16_t x, int16_t y) {
  advPlayTick();
  if (deadlinePending(advQuietUntil)) return true;
  const uint8_t view = forkRaidView();
  if (view == RAIDV_BROWSE || view == RAIDV_JOINING || view == RAIDV_FAILED)
    return advBrowseTap(view, x, y);
  if (view == RAIDV_AWAY) {
    // A turn's story under the panel would hold GIVE UP (forkAdvTap() pages
    // it first): with no host there is nothing to read until a rejoin.
    advPlayOn = false;
    advLineN = 0;
    int ax, ay, aw, ah;
    advAwayRect(&ax, &ay, &aw, &ah);
    if (advTapIn(x, y, ax, ay, aw, ah)) {
      sfxPlay(forkRaidBrowse(advMyName()) ? SFX_TAP : SFX_DENY);
      return true;
    }
    int gx, gy, gw, gh;
    advGiveUpRect(&gx, &gy, &gw, &gh);
    if (!advTapIn(x, y, gx, gy, gw, gh)) return true;   // GIVE UP below; nothing else
  }
  if ((advPlayOn || gAdv.phase == ADV_FIGHT) && !advNet()) {   // 2X, which is not a skip
    int sx, sy, sw, sh;
    advSpeedRect(&sx, &sy, &sw, &sh);
    if (advTapIn(x, y, sx, sy, sw, sh)) {
      adv2x = !adv2x;
      sfxPlay(SFX_TAP);
      return true;
    }
  }
  if (advPlayOn) { advPlaySkip(); return true; }   // a turn playing: finish what is on screen
  if (advFx && advFxT()) { advFx = ADV_FX_NONE; return true; }   // 12l: an intro or a catch: finish it
  if (gAdv.phase != ADV_IDLE && gAdv.phase != ADV_KEEP) {
    int gx, gy, gw, gh;
    advGiveUpRect(&gx, &gy, &gw, &gh);
    if (advTapIn(x, y, gx, gy, gw, gh)) {
      if (deadlinePending(advSureUntil)) {
        advSureUntil = 0;
        advForfeit();
        sfxPlay(SFX_DENY);
      } else {
        advSureUntil = deadlineIn(3000);
        sfxPlay(SFX_TAP);
      }
      return true;
    }
  }
  switch (gAdv.phase) {
    case ADV_LOAN:
      for (uint8_t i = 0; i < ADV_LOANS; i++) {
        int bx, by, bw, bh;
        advLoanRect(i, &bx, &by, &bw, &bh);
        if (advTapIn(x, y, bx, by, bw, bh)) {
          if (advNet()) {   // the lobby: say which; the host starts when all have
            const bool ok = gRaid.pickLoan(i);
            if (ok && !gRaid.isHost) advNetLoan = (int8_t)i;
            sfxPlay(ok ? SFX_TAP : SFX_DENY);
            return true;
          }
          sfxPlay(advPickLoan(i) ? SFX_TAP : SFX_DENY);
          return true;
        }
      }
      if (advNet() && gRaid.isHost) {
        int bx, by, bw, bh;
        advLobbyStartRect(&bx, &by, &bw, &bh);
        if (advTapIn(x, y, bx, by, bw, bh)) {
          sfxPlay(gRaid.start() ? SFX_TAP : SFX_DENY);
          return true;
        }
      }
      return true;
    case ADV_DOOR:
      for (uint8_t i = 0; i < ADV_DOORS; i++) {
        int bx, by, bw, bh;
        advDoorRect(i, &bx, &by, &bw, &bh);
        if (advTapIn(x, y, bx, by, bw, bh)) {
          advMega = false;
          if (!forkRaidMyTurn()) { sfxPlay(SFX_DENY); return true; }   // the host leads
          sfxPlay(advPickDoor(i) ? SFX_TAP : SFX_DENY);
          return true;
        }
      }
      return true;
    case ADV_FIGHT: advFightTap(x, y); return true;
    case ADV_CATCH: advCatchTap(x, y); return true;
    case ADV_KEEP:  advKeepTap(x, y); return true;
    default:        return advIdleTap(x, y);
  }
}

// A fight's turn is still being played back (advPlayBegin()): taps finish it.
bool uiAdvPlaying() { return advPlayOn; }
int uiAdvBossPx() { return advBossPx; }
// (The comment before each brace keeps these two out of the emulator's proto.h,
// which is included before fork_adv.h declares RaidEvent.)
void advEvTimingT(const RaidEvent &e, uint32_t *hit, uint32_t *dur) /* test */ { advEvTiming(e, hit, dur); }
int uiAdvBossAim() { return advBossAim(); }
int uiAdvQuake() { return advQuake(); }
bool uiAdvBarrierFlash() { uint32_t since; return advBarrierFlash(&since); }
int uiAdvBubbleR() { return advBubbleR; }
int uiAdvShards() { return advShardsN; }
void uiAdvSlots(int *full, int *hollow) { *full = advSlotsFull; *hollow = advSlotsHollow; }
bool uiAdvStars() { return advStarsOn; }
bool uiAdvDefDown() { return advDefDownOn; }
bool uiAdvBubbleHit() { return advBubbleHitOn; }
uint8_t uiAdvGreyMask() { return advGreyMask; }
uint8_t uiAdvHeartsDrawn() { return advHeartsDrawn; }
int uiAdvHeartsFlying() { return advFlyingN; }
int uiAdvHeartsBreaking() { return advBreakingN; }
int uiAdvSparks() { return advSparkN; }
int uiAdvSinkPx() { return advSinkPx; }
bool uiAdvReviveFlash() { return advReviveFlashOn; }
const char *uiAdvEffShown(uint8_t i) { return advEffShown[i < MOVE_SLOTS ? i : 0]; }
uint8_t uiAdvFormDrawn() { return advFormDrawn; }
uint32_t uiAdvFormFlashMs() { return ADV_FORM_FLASH_MS; }
bool uiAdvFormFlash() { return advFormFlashOn; }
uint8_t uiAdvFx() { return advFx; }
int uiAdvDoorLeafW() { return advDoorLeafW; }
int uiAdvBossGrow() { return advBossGrow; }
int uiAdvBossDrop() { return advBossDrop; }
bool uiAdvMovesOn() { return advMovesOn; }
bool uiAdvBannerOn() { return advBannerOn; }
int uiAdvCatchBeat() { return advCatchBeat; }
int uiAdvCatchMonBox() { return advCatchMonBox; }
float uiAdvCatchTilt() { return advCatchTilt; }
int uiAdvCatchSparks() { return advCatchSparks; }
bool uiAdvCatchButtonsOn() { return advCatchButtonsOn; }
void uiAdvStageFx(int *oldDy, int *newDy, int *bumped, bool *flash) {
  *oldDy = advStageOldDy; *newDy = advStageNewDy; *bumped = advHeartsBumped; *flash = advHdrFlash;
}
bool uiAdvBossBadge() { return advBossBadge; }
uint8_t uiAdvDoorGrey() { return advDoorGreyMask; }
const char *uiAdvBannerText() { return advBannerText; }
bool uiAdvKeepListOn() { return advKeepListOn; }
int uiAdvKeepPick() { return advKeepPick; }
bool uiAdvFormLoaded() { return advFormPmd[0].loaded || advFormPmd[1].loaded; }
float uiAdvSeatHpShown(uint8_t i) { return advHpF[i < RAID_SEATS ? i : 0]; }
int uiAdvStaggerSink() { return advStaggerSink(); }
bool uiAdvBossFlinch() { return advMotion(RAID_BOSS_ACTOR).hurt; }
const RaidEvent *uiAdvEvent() /* test */ { return advPlayOn && advPlayAt < advPlayT.n ? &advPlayT.ev[advPlayAt] : nullptr; }
int uiAdvBossBox() { return advFightLayout().bossFit; }
int uiAdvBossTopY() { return advBossTopY; }
int uiAdvHeaderBottom() { return advLayout().top + 84; }
float uiAdvBossGhost() { return advGhostF; }
float uiAdvBossHpShown() { return advHpF[RAID_BOSS_ACTOR]; }
uint8_t uiAdvPlayAt() { return advPlayAt; }
bool uiAdv2x() { return adv2x; }

// Where the screens put things, for advscreen_test to aim at rather than retype
// (CLAUDE.md, "A test that keeps its own copy of a LAYOUT").
void uiAdvRect(uint8_t what, uint8_t i, int *x, int *y, int *w, int *h) {
  switch (what) {
    case 0: advDiffRect(i, x, y, w, h); break;
    case 1: { const ExploreLayout E = exploreLayout(); *x = E.btnX; *y = E.btnY; *w = E.btnW; *h = E.btnH; } break;
    case 2: advLoanRect(i, x, y, w, h); break;
    case 3: advDoorRect(i, x, y, w, h); break;
    case 4: advCellRect(i, x, y, w, h); break;
    case 5: { int h2, w2; advTwoButtons(y, &h2, &w2); *h = h2; *w = w2; *x = advLayout().x + i * (w2 + 20); } break;
    case 6: advKeepRect(i, x, y, w, h); break;
    case 7: advGiveUpRect(x, y, w, h); break;
    // 12e part 3: HOST / JOIN, the lobby's seats and START, the host list,
    // TYPE AN ADDRESS, and REJOIN
    case 8: advFriendRect(i, x, y, w, h); break;
    case 9: advLobbySeatRect(i, x, y, w, h); break;
    case 10: advLobbyStartRect(x, y, w, h); break;
    case 11: advBrowseRow(i, x, y, w, h); break;
    case 12: advBrowseTypeRect(x, y, w, h); break;
    case 13: advAwayRect(x, y, w, h); break;
    case 14: advSpeedRect(x, y, w, h); break;   // 2X
    case 15: advMegaRect(x, y, w, h); break;   // TRANSFORM
    default: *x = *y = *w = *h = 0;
  }
}

static void crumbDrop() {
  gCrumbMagic = CRUMB_MAGIC;
  gCrumbScreen = uiCurrentScreen();
  gCrumbHeap = ESP.getFreeHeap();
}

static const char *resetReasonName(int r) {
  switch (r) {
    case ESP_RST_POWERON:  return "power on";
    case ESP_RST_EXT:      return "reset pin";
    case ESP_RST_SW:       return "software (our own restart)";
    case ESP_RST_PANIC:    return "PANIC -- a crash";
    case ESP_RST_INT_WDT:  return "INTERRUPT WATCHDOG";
    case ESP_RST_TASK_WDT: return "TASK WATCHDOG -- something blocked too long";
    case ESP_RST_WDT:      return "watchdog";
    case ESP_RST_BROWNOUT: return "BROWNOUT -- the supply sagged";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    default: return "unknown";
  }
}

// Printed once at boot. On a clean start it is one line; after a crash it says
// which screen was up and how much heap was left, which is the whole point.
void bootReport() {
  int r = (int)esp_reset_reason();
  bool bad = (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT ||
              r == ESP_RST_TASK_WDT || r == ESP_RST_WDT || r == ESP_RST_BROWNOUT);
  Serial.printf("boot: reset=%s heap=%u psram=%u\n", resetReasonName(r),
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());
  if (bad && gCrumbMagic == CRUMB_MAGIC) {
    Serial.printf("CRASH: it died on the '%s' screen with heap=%u\n",
                  gCrumbScreen < SCR_COUNT ? SCREEN_NAME[gCrumbScreen] : "?",
                  (unsigned)gCrumbHeap);
  } else if (bad) {
    Serial.println("CRASH: no breadcrumb (RTC memory was lost too)");
  }
  gCrumbMagic = 0;   // one report per crash, not on every later boot
}

// THE TRANSFER SCREEN, both shapes: three centred lines. On the board at
// y 160 / 212 / 290 in sizes 2 / 3 / 2. On a rectangle the same three lines at
// 3 / 5 / 2, centred on the canvas. It takes no taps, so there are no hit areas.
struct TransferLayout { int titleY, titleS, countY, countS, hintY, hintS; };
static TransferLayout transferLayout() {
  TransferLayout L;
  if (!uiTallFor(SCR_TRANSFER)) {
    L.titleY = 160; L.titleS = 2; L.countY = 212; L.countS = 3; L.hintY = 290; L.hintS = 2;
    return L;
  }
  L.titleS = 3; L.countS = 5; L.hintS = 2;
  const int mid = gInsetTop + (gPanelH - gInsetTop - gInsetBot) / 2;
  L.countY = mid - 4 * L.countS;
  L.titleY = L.countY - 56 - 8 * L.titleS;
  L.hintY = L.countY + 8 * L.countS + 72;
  return L;
}
// A centred line at size s. On a rectangle it drops a size while it is wider
// than the canvas allows; the board draws exactly what it always did.
static void xferLine(const char *t, int y, int s) {
  if (uiTallFor(SCR_TRANSFER)) while (s > 1 && (int)strlen(t) * 6 * s > 466 - 40) s--;
  gfx->setTextSize(s);
  gfx->setCursor(CX - (int)strlen(t) * 3 * s, y);
  gfx->print(t);
}

// Dark on purpose: it can sit on an AMOLED for the length of a whole install.
void renderTransfer() {
  const TransferLayout L = transferLayout();
  gfx->fillScreen(RGB565_BLACK);
  gfx->setTextColor(UI_INK_NIGHT);
  xferLine(T(S_XFER), L.titleY, L.titleS);
  char n[32];
  snprintf(n, sizeof(n), T(S_XFER_FMT), (unsigned)sdTransferFiles);
  xferLine(n, L.countY, L.countS);
  gfx->setTextColor(UI_SCROLL_NIGHT);
  xferLine(T(S_XFER_HINT), L.hintY, L.hintS);
  gfx->flush();
}
void uiTransferLines(int *titleY, int *countY, int *hintY, int *countS) {
  const TransferLayout L = transferLayout();
  *titleY = L.titleY; *countY = L.countY; *hintY = L.hintY; *countS = L.countS;
}

// The pet screen on a full-height canvas. See petTall() for the arrangement:
// the square's scene translated down, with the header, care bars, buttons and
// nav laid out for the height. It is drawn this way even with the menu open,
// since the menu is a square overlay on top of it.
void renderMainTall() {
  const PetTallLayout L = petTall();
  gFrameSquareY = -1;
  // ANDROID FORK (2026-12 redesign): a white sheet by day, outlined.
  const uint16_t panelBg = gNight ? UI_BG_NIGHT : (forkFeatures() ? UI_WHITE : UI_BG_DAY);

  // the world, reaching both edges of the canvas
  uiOrigin(L.sceneOy);
  drawScene(sceneBiome(), millis(), gNight);
  drawForkVisitor();   // ANDROID FORK: behind everything but the world (fork.h section 13)

  // the lower panel: a sheet with rounded shoulders over the ground
  uiOrigin(0);
  if (forkFeatures() && !gNight) gfx->fillRoundRect(0, L.panelTop - 3, 466, gPanelH - L.panelTop + 43, 30, UI_INK);
  gfx->fillRoundRect(0, L.panelTop, 466, gPanelH - L.panelTop + 40, 28, panelBg);

  uiOrigin(L.sceneOy);
  if (pet.ceremony) {
    drawCeremony();
  } else if (pet.isEgg()) {
    int es = 5, ex = CX - 16 * es, ey = PET_CY - 16 * es;
    drawMap(SPR_EGG, SPRITE_H, ex, ey, es, false);
    if (pet.eggCracks() >= 1)
      for (auto &c : CRACK1) gfx->fillRect(ex + c[0] * es, ey + c[1] * es, es, es, INK_K);
    if (pet.eggCracks() >= 2)
      for (auto &c : CRACK2) gfx->fillRect(ex + c[0] * es, ey + c[1] * es, es, es, INK_K);
    // the square's lower panel content: rarity, the dex count, the region pill
    if (pet.eggRarity() >= R_RARO) {
      const char *rar = (pet.eggRarity() == R_LEGENDARIO) ? T(S_EGG_LEGEND) : T(S_EGG_RARE);
      gfx->setTextColor(pet.eggRarity() == R_LEGENDARIO ? UI_BAR_WARN : 0x4C98);
      gfx->setTextSize(2);
      gfx->setCursor(CX - strlen(rar) * 6, 316);
      gfx->print(rar);
    }
    char reg[24];
    snprintf(reg, sizeof(reg), T(S_POKEDEX_FMT),
             pet.dexCountIn(DEXV_COMPLETE, false, 1, DEX_COUNT), DEX_COUNT);
    gfx->setTextColor(inkColor());
    gfx->setTextSize(2);
    gfx->setCursor(CX - strlen(reg) * 6, 344);
    gfx->print(reg);
    drawEggRegion();
  } else {
    gPetBoost = true;   // a bigger creature: the phone has the room
    gFitLine = forkFeatures();   // ANDROID FORK: sized by its line, not its canvas
    drawPet();
    gFitLine = false;
    gPetBoost = false;
    drawBath();
    drawForkScrub();   // ANDROID FORK: nothing unless a scrub is on (fork.h section 17)
    drawPoops();
    drawForkRitual(millis());   // ANDROID FORK: the sparkle, the glow or a ritual (section 19)
  }

  // the header, below the camera cutout
  uiOrigin(L.hdrOy);
  if (pet.ceremony) {
    const DexEntry &d = DEX_TBL[pet.speciesId];
    const char *msg = (pet.ceremony == CER_FAREWELL) ? T(S_FAREWELL)
                      : (pet.ceremony == CER_RUNAWAY) ? T(S_RUNAWAY)
                                                      : T(S_GOODBYE);
    drawHeader(d.name, d.accent, msg);
  } else if (pet.isEgg()) {
    drawHeader(T(S_EGG_HDR), inkColor(), eggMsg());
  } else {
    const DexEntry &d = DEX_TBL[pet.speciesId];
    char name[28];
    const char *base = pet.nick[0] ? pet.nick : d.name;
    snprintf(name, sizeof(name), T(S_NAME_FMT), pet.shiny ? "*" : "", base, pet.level());
    if (uiPetPlate()) {
      // ANDROID FORK (2026-12 redesign): the name and mood on a raised white
      // plate, the menu's chevron inside it. The name keeps its species colour,
      // darkened enough to read on white.
      uiChunkyBox(PT_PLATE_X, PT_PLATE_Y, 466 - 2 * PT_PLATE_X, PT_PLATE_H, 22, UI_WHITE, false);
      gHdrPlate = true;
      drawHeader(name, lerp565(d.accent, UI_INK, 2, 5), statusMsg());
      gHdrPlate = false;
    } else {
      drawHeader(name, gNight ? UI_INK_NIGHT : d.accent, statusMsg());
    }
    drawStreakBadge();
    drawStepCount();
  }

  uiOrigin(0);
  if (!pet.ceremony && !pet.isEgg()) {
    drawBarsTall(L.barsY);
    drawButtons();
    drawAsleepNote(L.panelTop - 52);   // ANDROID FORK: a tapped button's "it's asleep"
  }

  uiOrigin(L.sceneOy);
  if (!pet.ceremony && !pet.isEgg()) {
    drawCelebration();
    if (pet.wantEvolveButton()) drawEvolveButton();
    else if (pet.canRunawayNow()) drawRunawayButton();
    else if (pet.wantFarewellButton()) drawFarewellButton();
  }
  if (!pet.ceremony) drawSleepZz();
  uiOrigin(0);
  if (!pet.ceremony) drawFeedMenu();
  uiOrigin(L.sceneOy);
  if (!pet.ceremony) drawMainDialogs();

  uiOrigin(0);
  if (!pet.ceremony) uiChrome();   // the square layout shows none during one either
  // The choice dialog last, over the dimmed screen and its tab bar: it is modal.
  if (!pet.ceremony && choiceKind && uiChoiceTall()) drawChoiceDialogTall();
  if (!pet.ceremony && confirmUntil && uiChoiceTall()) drawReleasePetTall();
  if (menuOpen) {
    // a sheet across the canvas on a rectangle; the board's square otherwise
    uiOrigin(uiTallFor(SCR_MENU) ? 0 : uiSquareOy());
    drawMenu();
    uiOrigin(0);
    // The shade leaves the bottom of the screen alone, so the tab bar stays
    // on top of the dimming and keeps working (uiTabBarOn()).
    if (menuLayout().shade) uiChrome();
  } else if (uiMenuPullPx() > 0) {
    // the shade on its way down under a finger, or settling either way
    const int h = menuLayout().h, px = uiMenuPullPx();
    drawMenuShade(px - h, MENU_DIM * px / h);
    uiChrome();   // the tab bar stays on top, undimmed
  } else if (uiMenuCanPull()) {
    // A chevron under the status line says there is something above: the
    // menu pulls down from here, or opens on a tap of the header.
    int rx, ry, rw, rh;
    uiMenuChevronRect(&rx, &ry, &rw, &rh);
    const int cy = ry + rh / 2;
    const uint16_t c = (gNight && !uiPetPlate()) ? UI_INK_NIGHT : UI_INK_SOFT;
    for (int k = 0; k < 3; k++) {
      gfx->drawLine(CX - 12, cy - 4 + k, CX, cy + 4 + k, c);
      gfx->drawLine(CX, cy + 4 + k, CX + 12, cy - 4 + k, c);
    }
  }
  gfx->flush();
}

// The pet screen's overlays. Shared verbatim by the square layout and the
// full-height one, which draws them in the square's own coordinates.
void drawSleepZz() {
  if (pet.sleeping) {
    gfx->setTextColor(UI_INK_NIGHT);
    gfx->setTextSize(3);
    gfx->setCursor(320, 130);
    gfx->print("Zz");
  }
}

// selector de comida
void drawFeedMenu() {
  const int fmY = uiFeedMenuY();
  if (feedMenuUntil) {
    if (!deadlinePending(feedMenuUntil)) {
      feedMenuUntil = 0;
    } else {
      gfx->fillRoundRect(FEED_MENU_X, fmY, FEED_MENU_W, FEED_MENU_H, 14, UI_WHITE);
      gfx->drawRoundRect(FEED_MENU_X, fmY, FEED_MENU_W, FEED_MENU_H, 14, inkColor());
      drawMap(SPR_ICON_FOOD, 16, FEED_MENU_X + 9, fmY + 8, 3, false);
      drawMap(SPR_ICON_BERRY_B, 16, FEED_MENU_X + 75, fmY + 8, 3, false);
      drawMap(SPR_ICON_BERRY_G, 16, FEED_MENU_X + 141, fmY + 8, 3, false);
      drawMap(SPR_ICON_CANDY, 16, FEED_MENU_X + 207, fmY + 8, 3, false);
    }
  }
}

void drawMainDialogs() {
  // dialogo "soltar?" (pulsacion larga sobre el bicho)
  if (confirmUntil) {
    if (!deadlinePending(confirmUntil)) {
      confirmUntil = 0;
    } else if (uiChoiceTall()) {
      // the phone's: drawReleasePetTall(), over the chrome (renderMainTall)
    } else {
      uiBoxDraw(94, 168, 278, 152, 16, UI_WHITE);
      char q[28];
      snprintf(q, sizeof(q), T(S_RELEASE_FMT), DEX_TBL[pet.speciesId].name);
      gfx->setTextColor(UI_INK);
      gfx->setTextSize(2);
      gfx->setCursor(CX - strlen(q) * 6, 196);
      gfx->print(q);
      gfx->fillRoundRect(118, 252, 100, 52, 12, UI_BAR_OK);
      gfx->setTextColor(UI_WHITE);
      gfx->setCursor(118 + (100 - (int)strlen(T(S_YES)) * 12) / 2, 270);
      gfx->print(T(S_YES));
      gfx->fillRoundRect(248, 252, 100, 52, 12, UI_BAR_BAD);
      gfx->setCursor(248 + (100 - (int)strlen(T(S_NO)) * 12) / 2, 270);
      gfx->print(T(S_NO));
    }
  }

  // dialogo de decision (evolucionar/mantener, despedirse/quedaros)
  if (choiceKind) {
    if (!deadlinePending(choiceUntil)) {
      // ANDROID FORK: a farewell offer left to time out is declined too (see onTap()).
      if (choiceKind == 2) pet.declineFarewell();
      choiceKind = 0;
    }
    else if (!uiChoiceTall()) drawChoiceDialog();   // the phone's: drawChoiceDialogTall()
  }

  // "<name> joined the party!" after a farewell or release
  if (partyBannerUntil) {
    if (!deadlinePending(partyBannerUntil)) {
      partyBannerUntil = 0;
    } else {
      char b[40];
      snprintf(b, sizeof(b), T(S_PARTY_JOINED), partyBannerName);
      uiBoxDraw(53, 176, 360, 74, 16, UI_BAR_OK);
      gfx->setTextColor(UI_WHITE);
      gfx->setTextSize(2);
      gfx->setCursor(CX - (int)strlen(b) * 6, 206);
      gfx->print(b);
    }
  }
}

// One frame of whatever is up. render() is this, except while a list on a
// rectangle rests between two views, when uiScrollRender() draws both.
void renderScreen() {
  crumbDrop();   // so a crash can name the screen it happened on
  uiStackForget();   // ANDROID FORK: a stacked screen measures afresh each time it opens
  // A square screen sits centred on a taller canvas; a full-height one starts
  // at the top. On the board both are 0. The pet screen overrides this below,
  // because it is drawn full height even with the menu open over it.
  gFrameSquareY = uiTall() ? -1 : (int16_t)uiSquareOy();
  uiOrigin(gFrameSquareY < 0 ? 0 : gFrameSquareY);
  if (transferMode()) {
    renderTransfer();
    return;
  }
  if (pet.awaitingStarter()) {  // primera partida: region y luego inicial
    if (!starterRegionDone) renderRegionPick(RPICK_FOR_START);
    else renderStarterSelect();
    return;
  }
  if (helpOpen) {   // ANDROID FORK: fork.h section 18
    renderForkHelp();
    return;
  }
  if (evoPickOpen) {
    renderEvoPick();
    return;
  }
  if (galleryOpen) {
    if (galleryPick) { renderRegionPick(RPICK_FOR_DEX); return; }
    renderGallery();
    return;
  }
  if (movePickOpen) {
    renderMovePick();
    return;
  }
  if (partyOpen) {
    if (boxOpen) {
      if (boxDetail) renderBoxDetail();
      else renderBox();
    } else if (partyDetail) renderPartyDetail();
    else renderParty();
    return;
  }
  if (gameOpen) {
    renderGame();
    return;
  }
  if (bagOpen) {
    renderBag();
    return;
  }
  if (sackOpen) {
    renderSack();
    return;
  }
  if (spdOpen) {
    renderSpeed();
    return;
  }
  if (memoOpen) {
    renderMemo();
    return;
  }
  if (trainOpen) {
    renderTrain();
    return;
  }
  if (jukeOpen) {
    renderJukebox();
    return;
  }
  if (kbOpen) {
    renderKeyboard();
    return;
  }
  if (clockOpen) {
    renderClock();
    return;
  }
  if (battleOpen) {
    btlLinkPoll();
    renderBattle();
    return;
  }
  if (pickOpen) {
    renderPick();
    return;
  }
  if (lanOpen) {
    renderLan();
    return;
  }
  if (exploreOpen) {
    renderExplore();
    return;
  }
  if (gymOpen) {
    if (gymPick) renderRegionPick(RPICK_FOR_GYMS);
    else renderGyms();
    return;
  }
  if (playerOpen) {
    renderPlayer();
    return;
  }
  if (medalsOpen) {
    renderMedals();
    return;
  }
  if (pet.hasLearnOffer()) {
    renderLearn();
    return;
  }
  if (cardOpen) {
    renderCard();
    return;
  }
  gNight = pet.sleeping || sceneNight();
  if (uiPetTall()) {
    renderMainTall();
    return;
  }
  // drawScene cubre los 466x466 completos: sin fillScreen(NEGRO) previo para
  // que un flush DMA solapado nunca capture negro a medias (anti-parpadeo)
  drawScene(sceneBiome(), millis(), gNight);
  drawForkVisitor();   // ANDROID FORK: fork.h section 13; nothing on the board

  if (pet.ceremony) {
    const DexEntry &d = DEX_TBL[pet.speciesId];
    const char *msg = (pet.ceremony == CER_FAREWELL) ? T(S_FAREWELL)
                      : (pet.ceremony == CER_RUNAWAY) ? T(S_RUNAWAY)
                                                      : T(S_GOODBYE);
    drawHeader(d.name, d.accent, msg);
    drawCeremony();
    gfx->flush();
    return;
  }

  if (pet.isEgg()) {
    drawHeader(T(S_EGG_HDR), inkColor(), eggMsg());
    int s = 5, x = CX - 16 * s, y = PET_CY - 16 * s;
    drawMap(SPR_EGG, SPRITE_H, x, y, s, false);
    if (pet.eggCracks() >= 1)
      for (auto &c : CRACK1) gfx->fillRect(x + c[0] * s, y + c[1] * s, s, s, INK_K);
    if (pet.eggCracks() >= 2)
      for (auto &c : CRACK2) gfx->fillRect(x + c[0] * s, y + c[1] * s, s, s, INK_K);
    if (pet.eggRarity() >= R_RARO) {
      const char *rar = (pet.eggRarity() == R_LEGENDARIO) ? T(S_EGG_LEGEND) : T(S_EGG_RARE);
      gfx->setTextColor(pet.eggRarity() == R_LEGENDARIO ? UI_BAR_WARN : 0x4C98);
      gfx->setTextSize(2);
      gfx->setCursor(CX - strlen(rar) * 6, 316);
      gfx->print(rar);
    }
    char reg[24];
    snprintf(reg, sizeof(reg), T(S_POKEDEX_FMT),
             pet.dexCountIn(DEXV_COMPLETE, false, 1, DEX_COUNT), DEX_COUNT);
    gfx->fillRect(0, 312, 466, 154, gNight ? UI_BG_NIGHT : UI_BG_DAY);
    gfx->setTextColor(inkColor());
    gfx->setTextSize(2);
    gfx->setCursor(CX - strlen(reg) * 6, 344);
    gfx->print(reg);

    // Which generation this egg comes from. It lives HERE rather than in the
    // settings screen because this is the only moment it does anything: the
    // species is decided when the egg appears, so choosing the region is
    // something you do to the egg in front of you.
    drawEggRegion();
  } else {
    const DexEntry &d = DEX_TBL[pet.speciesId];
    char name[28];
    const char *base = pet.nick[0] ? pet.nick : d.name;
    snprintf(name, sizeof(name), T(S_NAME_FMT), pet.shiny ? "*" : "", base, pet.level());
    drawHeader(name, gNight ? UI_INK_NIGHT : d.accent, statusMsg());
    drawStreakBadge();
    drawStepCount();   // ANDROID FORK: the phone's own step counter; nothing on the board
    if (!forkFeatures()) drawStepPill();   // upstream's IMU counter: the board's
    drawPet();
    drawEatFood();
    drawBath();
    drawForkScrub();   // ANDROID FORK: nothing on the board
    drawPoops();
    // panel inferior: base limpia para barras y botones sobre el paisaje
    gfx->fillRect(0, 312, 466, 154, gNight ? UI_BG_NIGHT : UI_BG_DAY);
    drawBars();
    drawButtons();
    drawCelebration();
    if (pet.wantEvolveButton()) drawEvolveButton();        // CTA rojo: evolucionar
    else if (pet.canRunawayNow()) drawRunawayButton();     // CTA sombrio: escapada (abandono)
    else if (pet.wantFarewellButton()) drawFarewellButton();  // CTA dorado: despedida
  }

  drawSleepZz();
  drawFeedMenu();
  drawMainDialogs();

  uiChrome();
  if (menuOpen) drawMenu();

  gfx->flush();
}

// ---------- minijuego: toques con la pokeball ----------

void startGame() {
  if (pet.isEgg() || pet.sleeping || pet.ceremony) return;
  gameOpen = true;
  gameOverUntil = 0;
  gameUntil = deadlineIn(GAME_MS);
  gameScore = 0;
  gameMisses = 0;
  gameNewHi = false;
  hitTime = 0;
  gamePetX = gamePetPX = 233;
  gameTickAt = millis();
  respawnBall();
}

void respawnBall() {
  ballX = 150 + random(166);
  ballY = 96;
  float sp = 1.6f + gameScore * 0.05f;  // mas viva segun avanzas
  if (sp > 4.0f) sp = 4.0f;
  ballVX = random(2) ? sp : -sp;
  ballVY = 0;
  ballPX = ballX;   // a new ball appears; it does not fly in from the floor
  ballPY = ballY;
}

// Leaving a minigame early banks what was actually earned rather than voiding
// it. Quitting used to forfeit everything, which mattered little when the ball
// game trained a stat you could grind back -- but it is now purely about
// happiness, and a pet that just played should be happier for it. The
// gameOver/over guards stop a swipe during the results screen paying twice.
void leaveGame() {
  if (!gameOverUntil) pet.playResult(gameScore);
  gameOpen = false;
}
void leaveSack() {
  if (!sackOverUntil) pet.trainStrength(sackHits);
  sackOpen = false;
}
void leaveSpeed() {
  if (!spdOverUntil) pet.trainSpeed(spdHits);
  spdOpen = false;
}

// Where the ball and the creature are DRAWN: between the last two physics steps
// on a phone, exactly where they are on the board (gameAlpha 1).
static float gameLerp(float prev, float cur) {
  return gameAlpha >= 1.0f ? cur : prev + (cur - prev) * gameAlpha;
}
float ballDrawX() { return gameLerp(ballPX, ballX); }
float ballDrawY() { return gameLerp(ballPY, ballY); }
float gamePetDrawX() { return gameLerp(gamePetPX, gamePetX); }

// A tap on the ball, in the square's coordinates: true if it was hit. Aimed at
// where the ball is drawn, which is where the finger went.
// On a phone x, y are the canvas's and the ball is where gameYf() drew it,
// with a hit radius grown as the ball was.
bool gameHit(int16_t x, int16_t y) {
  float dx = ballDrawX() - x, dy = gameYf(ballDrawY()) - y;
  const int hr = gameR(74);
  bool onBall = (dx * dx + dy * dy < hr * hr);
  if (onBall) {  // toque a la bola!
    gameBuzz(0);
    gameScore++;
    sfxPlay(SFX_PLAY);
    // golpe mas suave: impulso moderado que crece poco a poco con la puntuacion
    float lift = 6.6f + (gameScore > 16 ? 3.5f : gameScore * 0.22f);
    ballVY = -lift;
    ballVX += dx * (gameTall() ? 0.12f / 1.5f : 0.12f);   // the same spin for the same aim
    if (ballVX > 6.5f) ballVX = 6.5f;
    if (ballVX < -6.5f) ballVX = -6.5f;
    hitX = ballDrawX();
    hitY = ballDrawY();
    hitTime = millis();
  }
  return onBall;
}

void gameTap(int16_t x, int16_t y) {
  if (gameOverUntil) return;
  // The ball is checked BEFORE the quit strip. The ball bounces inside a circle
  // of radius 205 about the centre, so it reaches y=28 -- well inside the y<72
  // header. Reaching up to hit a high ball used to abandon the game instead,
  // silently forfeiting the score, the speed training and the record.
  if (gameHit(x, y)) return;
  if (y < 72) leaveGame();  // tocar la cabecera = salir, conservando lo ganado
}

// The physics, at the board's rate whatever the frame rate. On the board that
// is one step a frame, exactly as it always was. On a phone it is as many fixed
// steps as the clock says are due, then gameAlpha places the drawing between
// the last two.
void gameAdvance() {
  if (!uiTallFor(SCR_GAME)) { stepGame(); return; }
  const uint32_t now = millis();
  int n = 0;
  while (now - gameTickAt >= GAME_TICK_MS && !gameOverUntil) {
    if (++n > 4) { gameTickAt = now; break; }   // far behind: do not race to catch up
    ballPX = ballX; ballPY = ballY; gamePetPX = gamePetX;
    stepGame();
    gameTickAt += GAME_TICK_MS;
  }
  const float a = (float)(now - gameTickAt) / GAME_TICK_MS;
  gameAlpha = a < 0 ? 0 : (a > 1 ? 1 : a);
}

// A press in a game on a phone (handleTouch()), in canvas coordinates: true if
// it landed -- a ball, a pad, a target, the bag. Never on the back arrow, which
// is a tap and must reach it.
bool uiBackArrowOn();
void uiBackArrowRect(int *x, int *y, int *w, int *h);
bool gamePress(int16_t x, int16_t y) {
  if (uiBackArrowOn()) {
    int ax, ay, aw, ah;
    uiBackArrowRect(&ax, &ay, &aw, &ah);
    if (x >= ax && x < ax + aw && y >= ay && y < ay + ah) return false;
  }
  if (sackOpen) return sackTapAt(x, y);
  if (spdOpen) return spdTap(x, y);
  if (memoOpen) return memoTap(x, y);
  if (gameOpen) return !gameOverUntil && gameHit(x, y);
  return false;
}

void stepGame() {
  float grav = 0.40f + gameScore * 0.013f;  // cae un poco mas rapido cada vez
  if (grav > 0.80f) grav = 0.80f;
  ballVY += grav;
  ballX += ballVX;
  ballY += ballVY;
  // rebote en la pared circular
  float dx = ballX - CX, dy = ballY - CY;
  float d = sqrtf(dx * dx + dy * dy);
  if (d > 205) {
    float nx = dx / d, ny = dy / d;
    float dot = ballVX * nx + ballVY * ny;
    if (dot > 0) {
      ballVX = (ballVX - 2 * dot * nx) * 0.85f;
      ballVY = (ballVY - 2 * dot * ny) * 0.85f;
    }
    ballX = CX + nx * 205;
    ballY = CY + ny * 205;
  }
  // the clock, or three misses, whichever lands first
  if (gameUntil && !deadlinePending(gameUntil) && !gameOverUntil) {
    gameNewHi = (gameScore > pet.gameHi);
    pet.playResult(gameScore);
    sfxPlay(gameNewHi && gameScore > 0 ? SFX_MEDAL : SFX_LEVEL);
    gameOverUntil = deadlineIn(4000);
    return;
  }
  if (ballY > 384) {  // al suelo
    if (++gameMisses >= 3) {
      gameNewHi = (gameScore > pet.gameHi);
      pet.playResult(gameScore);  // actualiza el record y da felicidad
      sfxPlay(gameNewHi && gameScore > 0 ? SFX_MEDAL : SFX_LEVEL);
      gameOverUntil = deadlineIn(4000);
    } else {
      respawnBall();
    }
  }
  // el bicho la sigue por abajo
  float chase = (ballX - gamePetX) * 0.12f;
  if (chase > 7) chase = 7;
  if (chase < -7) chase = -7;
  gamePetX += chase;
}

// The ball game's head-up display: the score, the record under it, the lives
// if the game has them (lives < 0 when not), and the clock as a bar that turns
// amber in its last quarter. The ball game draws it everywhere; ANDROID FORK:
// on a phone the bag and the reaction test draw it too, so all three training
// games read the same way (playtest notes, 2026-11-26). The board keeps their
// own layouts.
void drawGameHud(uint16_t score, uint16_t best, int8_t lives, uint32_t left, uint32_t total) {
  const uint16_t ink = sceneNight() ? UI_INK_NIGHT : UI_INK;
  char buf[8];
  snprintf(buf, sizeof(buf), "%u", score);
  gfx->setTextColor(ink);
  gameTextC(buf, 30, 4);
  char rec[12];
  snprintf(rec, sizeof(rec), T(S_REC_FMT), best);
  gameTextC(rec, 76, 2);
  for (int i = 0; lives >= 0 && i < 3; i++) {
    if (i < lives) gfx->fillCircle(gameXs(180 + i * 28), gameY(104), gameR(6), UI_BAR_BAD);
    else gfx->drawCircle(gameXs(180 + i * 28), gameY(104), gameR(6), UI_TRACK);
  }
  // Thin and near the rim: the middle belongs to the game.
  int bw = gameR(200), fw = (int)((uint32_t)bw * left / total);
  gfx->fillRoundRect(CX - bw / 2, gameY(124), bw, gameR(10), gameR(4), UI_TRACK);
  if (fw > 2)
    gfx->fillRoundRect(CX - bw / 2, gameY(124), fw, gameR(10), gameR(4),
                       left * 4 < total ? UI_BAR_WARN : UI_BAR_OK);
}
// ANDROID FORK: the pay of a hardened training game, "x1.25", in the HUD's
// lives row (the trainers have no lives). Nothing at tier 0.
void drawTrainPay(uint8_t tier) {
  if (!tier) return;
  const uint16_t pct = forkTrainPayPct(tier);
  char b[10];
  snprintf(b, sizeof(b), "x%u.%02u", (unsigned)(pct / 100), (unsigned)(pct % 100));
  gfx->setTextColor(UI_BAR_WARN);
  gameTextC(b, 104, 2);
}
// The highest board row the game itself may use on a phone: below the HUD.
#define GAME_HUD_BOTTOM 140

// ---------- saco de entrenamiento (entrena la fuerza) ----------

void startSack() {
  if (pet.isEgg() || pet.sleeping || pet.ceremony) return;
  sackOpen = true;
  sackUntil = deadlineIn(10000);
  sackOverUntil = 0;
  sackHits = 0;
  sackShake = 0;
  sackNewHi = false;
  sackTier = forkTrainTier(pet.level());
}

bool sackTap() {
  if (!deadlinePending(sackUntil)) return false;  // ya termino el tiempo
  gameBuzz(0);
  sackHits++;
  sackShake = 16;  // sacude el saco
  return true;
}

// ANDROID FORK: where the bag is, for the draw and the tap alike. From tier 1
// it swings (forkSackSwayX()); `off` is the shake, board pixels.
struct SackRect { int sx, top, hook, bw, bh, br; };
static SackRect sackRect(int off) {
  const bool hud = gameTall();
  const uint32_t elapsed = 10000 - deadlineLeft(sackUntil);
  SackRect r;
  r.sx = CX + gameR(off + forkSackSwayX(sackTier, elapsed));
  r.top = gameY(hud ? GAME_HUD_BOTTOM + 30 : 86);
  r.hook = gameY(hud ? GAME_HUD_BOTTOM : 56);
  r.bw = gameR(84); r.bh = gameR(150); r.br = gameR(26);
  return r;
}

// A tap at (x, y). At tier 0 anywhere hits, as on the board; from tier 1 only
// a tap on the swinging bag (chain to bottom, with a finger's margin) does.
bool sackTapAt(int16_t x, int16_t y) {
  if (sackTier) {
    const SackRect r = sackRect(0);
    const int m = gameR(16);
    if (x < r.sx - r.bw / 2 - m || x > r.sx + r.bw / 2 + m ||
        y < r.top - gameR(30) - m || y > r.top + r.bh + m) return false;
  }
  return sackTap();
}

void drawGameScene();  // prototipo (definida mas abajo)

void renderSack() {
  uint32_t now = millis();
  drawGameScene();  // fondo del habitat
  bool night = sceneNight();
  uint16_t ink = night ? UI_INK_NIGHT : UI_INK;

  // pantalla de resultado
  if (sackOverUntil) {
    if (!deadlinePending(sackOverUntil)) { sackOpen = false; return; }
    char b[20];
    snprintf(b, sizeof(b), T(S_HITS_FMT), sackHits);
    gfx->setTextColor(ink);
    gameTextC(b, 150, 4);
    char g[18];
    snprintf(g, sizeof(g), T(S_STR_GAIN_FMT), sackGain);
    gfx->setTextColor(UI_BAR_BAD);
    gameTextC(g, 210, 3);
    if (sackNewHi && sackHits > 0) {
      gfx->setTextColor(UI_BAR_WARN);
      gameTextC(T(S_NEW_RECORD), 256, 2);
    } else {
      char r[18];
      snprintf(r, sizeof(r), T(S_RECORD_FMT), pet.strHi);
      gfx->setTextColor(ink);
      gameTextC(r, 256, 2);
    }
    gfx->flush();
    return;
  }

  // se acabaron los 10 s: aplicar entrenamiento
  if (!deadlinePending(sackUntil)) {
    sackNewHi = (sackHits > pet.strHi);
    sackGain = pet.trainStrength(sackHits);
    sfxPlay(sackNewHi ? SFX_MEDAL : SFX_PLAY);
    sackOverUntil = deadlineIn(3500);
    gfx->flush();
    return;
  }

  // aporreo activo
  // The shake decays per frame on the board. A phone draws five times as often,
  // so there it decays by the time elapsed instead, at the same rate.
  if (uiTallFor(SCR_GAME)) {
    static uint32_t shakeAt = 0;
    const uint32_t dt = now - shakeAt;
    shakeAt = now;
    sackShake *= powf(0.84f, (float)(dt > 500 ? 500 : dt) / GAME_TICK_MS);
  } else {
    sackShake *= 0.84f;
  }
  int off = (int)(sackShake * sinf(now * 0.05f));
  // gameY()/gameR() are the board's numbers on the board, and a bigger bag
  // hung lower on a phone
  // ANDROID FORK: on a phone the HUD takes the top, so the bag hangs below it.
  const bool hud = gameTall();
  const SackRect R = sackRect(off);
  const int sx = R.sx, top = R.top, hook = R.hook, bw = R.bw, bh = R.bh, br = R.br;
  if (sackTier) {   // ANDROID FORK: a swinging bag runs along a rail, its rope straight down
    const int rail = gameR(150);   // past the widest swing (100) plus the shake
    gfx->fillRoundRect(CX - rail, hook - gameR(3), rail * 2, gameR(6), gameR(3), ink);
    gfx->fillRect(sx - gameR(3), hook, gameR(6), top - hook, ink);
  } else {
    gfx->fillRect(CX - gameR(3), hook, gameR(6), top - hook, ink);          // gancho/cuerda
  }
  gfx->fillRect(sx - gameR(4), top - gameR(30), gameR(8), gameR(34), ink);  // cadena
  gfx->fillRoundRect(sx - bw / 2, top, bw, bh, br, C565(0xb5, 0x3a, 0x3a));  // saco
  gfx->fillRoundRect(sx - bw / 2, top, bw, gameR(22), gameR(18), C565(0x7e, 0x28, 0x28));   // tapa
  gfx->drawRoundRect(sx - bw / 2, top, bw, bh, br, ink);
  gfx->fillRect(sx - bw / 2, top + gameR(70), bw, gameR(4), C565(0x7e, 0x28, 0x28));        // costura

  if (hud) {
    drawGameHud(sackHits, pet.strHi, -1, deadlineLeft(sackUntil), 10000);
    drawTrainPay(sackTier);
    gfx->setTextColor(ink);
    gameTextC(T(S_HIT_FAST), 322, 2);
    gfx->flush();
    return;
  }
  // contador de golpes
  char buf[8];
  snprintf(buf, sizeof(buf), "%u", sackHits);
  gfx->setTextColor(ink);
  gameTextC(buf, 268, 6);
  gameTextC(T(S_HIT_FAST), 322, 2);

  // barra de tiempo
  uint32_t left = deadlineLeft(sackUntil);
  int tw = gameR(280), fw = (int)((uint32_t)tw * left / 10000);
  gfx->fillRoundRect(CX - tw / 2, gameY(350), tw, gameR(16), gameR(5), UI_TRACK);
  if (fw > 2) gfx->fillRoundRect(CX - tw / 2, gameY(350), fw, gameR(16), gameR(5), UI_BAR_OK);

  gfx->flush();
}

// fondo del minijuego: hatibat del bicho (cielo por hora + suelo del bioma)
void drawGameScene() {
  const uint8_t ph = sceneSky();
  bool night = ph == FORK_SKY_NIGHT;
  uint16_t top, bot;
  if (night)                    { top = C565(0x0c, 0x12, 0x24); bot = C565(0x1e, 0x26, 0x46); }
  else if (ph == FORK_SKY_DAWN) { top = C565(0xd1, 0x6a, 0x86); bot = C565(0xf3, 0xb8, 0x7c); }
  else if (ph == FORK_SKY_DAY)  { top = C565(0x8f, 0xc8, 0xea); bot = C565(0xdc, 0xee, 0xe6); }
  else                          { top = C565(0xc7, 0x5a, 0x4a); bot = C565(0xf0, 0xae, 0x64); }
  int hor = 376;
  if (gameTall()) {   // the same scene, spread down the whole canvas
    const int h = gameY(hor);
    for (int y = 0; y < h; y += 8)
      gfx->fillRect(0, y, 466, 8, lerp565(top, bot, y, h));
    if (night)
      drawStars(millis(), top, bot, 225);   // the board's twinkling field, at the top
    uint8_t bio = sceneBiome();
    uint16_t soil = BIOME_SOIL[bio < BIOME_COUNT ? bio : 0];
    if (night) soil = lerp565(soil, C565(0x16, 0x1c, 0x30), 9, 16);
    gfx->fillRect(0, h, 466, gPanelH - h, soil);
    return;
  }
  for (int y = 0; y < hor; y += 8)
    gfx->fillRect(0, y, 466, 8, lerp565(top, bot, y, hor));
  if (night)
    drawStars(millis(), top, bot, 225);
  uint8_t bio = sceneBiome();
  uint16_t soil = BIOME_SOIL[bio < BIOME_COUNT ? bio : 0];
  if (night) soil = lerp565(soil, C565(0x16, 0x1c, 0x30), 9, 16);
  gfx->fillRect(0, hor, 466, 466 - hor, soil);
}

void renderGame() {
  // sin fillScreen(NEGRO): drawGameScene cubre los 466x466 completos. Si el
  // DMA del flush anterior aun lee el buffer, vera contenido valido (no negro
  // a medio pintar), que era el parpadeo a 25 fps.
  bool night = sceneNight();
  uint16_t ink = night ? UI_INK_NIGHT : UI_INK;

  if (gameOverUntil) {
    drawGameScene();
    if (!deadlinePending(gameOverUntil)) {
      gameOpen = false;
      return;
    }
    char buf[22];
    snprintf(buf, sizeof(buf), T(S_SCORE_FMT), gameScore);
    gfx->setTextColor(ink);
    gameTextC(buf, 160, 4);
    if (gameNewHi && gameScore > 0) {
      gfx->setTextColor(UI_BAR_WARN);
      gameTextC(T(S_NEW_RECORD), 214, 2);
    } else {
      char rec[20];
      snprintf(rec, sizeof(rec), T(S_RECORD_FMT), pet.gameHi);
      gfx->setTextColor(ink);
      gameTextC(rec, 214, 2);
    }
    const char *msg = gameScore >= 10 ? T(S_GREAT_JOY) : T(S_PLUS_JOY);
    gfx->setTextColor(ink);
    gameTextC(msg, 250, 2);
    gfx->flush();
    return;
  }

  drawGameScene();
  gameAdvance();

  // marcador, record, vidas y reloj
  if (!gameOverUntil) {
    drawGameHud(gameScore, pet.gameHi, (int8_t)(3 - gameMisses),
                deadlineLeft(gameUntil), GAME_MS);
  }

  if (pmd.loaded) {
    uint8_t act = (ballX > gamePetX + 4) ? PMD_WALKR : (ballX < gamePetX - 4) ? PMD_WALKL : PMD_IDLE;
    if (!pmd.has(act)) act = PMD_IDLE;
    drawPmdAct(act, (int)gamePetDrawX(), gameY(394), millis(), true, false, gameR(3));
  } else if (mon.loaded) {
    int s = gameR((mon.h * 2 > 130) ? 1 : 2);
    int w = mon.w * s, h = mon.h * s;
    uint16_t fm = mon.frameMs ? mon.frameMs : 100;
    uint16_t fi = (millis() / fm) % mon.frames;
    const uint8_t *fr = mon.data + (uint32_t)fi * mon.w * mon.h;
    int px = (int)gamePetDrawX() - w / 2, py = gameY(394) - h;
    for (int r = 0; r < mon.h; r++) {
      const uint8_t *row = fr + r * mon.w;
      forRuns(mon.w, [&](int c) { return indexedKey(row[c], false); },
              [&](int c0, int len, int k) { gfx->fillRect(px + c0 * s, py + r * s, len * s, s, mon.pal[k]); });
    }
  }

  // anillo de impacto que se expande y desvanece (feedback suave del golpe)
  uint32_t ht = millis() - hitTime;
  if (hitTime && ht < 260) {
    int rad = gameR(22 + (int)(ht / 6));
    gfx->drawCircle((int)hitX, (int)gameYf(hitY), rad, C565(0xff, 0xe7, 0x9f));
    gfx->drawCircle((int)hitX, (int)gameYf(hitY), rad - 2, C565(0xff, 0xd9, 0x8a));
  }

  // la pokeball
  {
    const int sc = gameR(3);   // 16 px art: 48 px on the board, 64 on a phone
    drawMap(SPR_ICON_PLAY, 16, (int)ballDrawX() - 8 * sc, (int)gameYf(ballDrawY()) - 8 * sc, sc, false);
  }

  gfx->flush();
}

// ---------- ficha del bicho (deslizar vertical) ----------

// una fila de la ficha: etiqueta, barra, valor y (si iv != IV_NONE) el valor
// individual que fija el techo de ese stat
// (sin argumento por defecto: el generador de prototipos de Arduino los
// descarta y las llamadas que lo omitan no compilarian)
#define IV_NONE 0xFF
void drawCardStat(int y, const char *label, uint16_t val, uint16_t maxBar,
                  uint16_t color, uint8_t iv) {
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(70, y);
  gfx->print(label);
  // The bar used to start at 112, which leaves 42px for a label drawn at size 2
  // -- three characters. BOND (EN), LIEN (FR) and LACO (PT) are four, so the
  // label ran under the bar. 132 fits five, with the bar narrowed to keep the
  // number clear of it.
  int bw = 130;
  int fw = (int)val * bw / maxBar;
  if (fw > bw) fw = bw;
  gfx->fillRoundRect(132, y + 2, bw, 11, 3, UI_TRACK);
  if (fw > 2) gfx->fillRoundRect(132, y + 2, fw, 11, 3, color);
  char num[8];
  snprintf(num, sizeof(num), "%u", val);
  gfx->setCursor(272, y);
  gfx->print(num);
  if (iv != IV_NONE) {
    char b[10];
    snprintf(b, sizeof(b), T(S_IV_FMT), iv);
    // un IV perfecto se resalta: es el golpe de suerte que el jugador busca
    gfx->setTextColor(iv >= 31 ? UI_BAR_WARN : UI_TRACK);
    gfx->setCursor(344, y);
    gfx->print(b);
  }
}

// ---------- ajuste de hora en pantalla (deslizar abajo) ----------
// El usuario pone su hora LOCAL a ojo; el firmware la usa tal cual, asi que
// no hay que gestionar zona horaria. Preserva el dia (no rompe racha/edad).

void openClock() {
  uint32_t e = pet.lastSeenEpoch ? pet.lastSeenEpoch : rtcEpoch();
  clockH = (e / 3600) % 24;
  clockM = (e / 60) % 60;
  clockOpen = true;
  clockPage = 0;         // always opens on the clock, never on wherever it was
  resetConfirm = false;  // and never with a wipe half-asked
}

void applyClock() {
  uint32_t base = pet.lastSeenEpoch ? pet.lastSeenEpoch : rtcEpoch();
  uint32_t e = (base / 86400) * 86400 + (uint32_t)clockH * 3600 + (uint32_t)clockM * 60;
  rtcSetEpoch(e);
  pet.setClock(e);
  clockOpen = false;
}

void drawClockBtn(int x, int y, const char *l) {
  uiBoxDraw(x, y, 58, 58, 12, UI_WHITE);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(4);
  gfx->setCursor(x + 17, y + 15);
  gfx->print(l);
}

// ---------------------------------------------------------------------------
// SETTINGS IS TWO PAGES NOW, and it had to become two.
//
// It was one, and full: the clock took the top half and a single 30 px strip at
// y 296 carried the sound switch, the volume mixer and the language pill across
// 34..432 with nothing between them. There was no room for brightness, let alone
// an in-game reset, and the strip's controls were already only 30 px tall --
// under the finger floor CLAUDE.md section 4 keeps warning about.
//
// It pages through the RIM, like every other paged screen, so no new gesture is
// invented and the arc scrollbar advertises the second page by itself. Splitting
// on the OK button is what makes the split honest: only the TIME needs applying,
// and everything on page 1 takes effect the moment it is touched.
//
// CLOCK_PAGES and clockPage live up with the other screen state, because
// uiRimTarget() reaches them ~900 lines above here.

// Page 1's rows. As wide as the glass allows AT THEIR OWN HEIGHT, the same rule
// gymRowRect() follows -- one width for every row wastes the middle and hangs the
// bottom row's corners off the bezel.
// Its metrics live up with the other layout constants, because uiButtonHeights()
// holds SET_ROW_H to the finger floor ~1700 lines above here.
// The -/+ pair on a stepper row sits at its two ends, so the label and the bar
// own the middle.
#define SET_STEP_W 54
#define SET_NAV_Y 372
#define SET_NAV_H UI_TAP_MIN
#define SET_NAV_BTN_W 54
#define SET_NAV_GAP 8

// One answer for where a settings row is, asked by the draw path, the tap path
// and hit_test. Three copies of this arithmetic is how a control ends up
// somewhere its graphic is not.
void setRowRect(int i, int *x, int *y, int *w, int *h) {
  int ry = SET_ROW_Y(i);
  int half = uiSafeHalfWidthFor(ry, ry + SET_ROW_H) - SET_ROW_INSET;
  if (x) *x = CX - half;
  if (y) *y = ry;
  if (w) *w = half * 2;
  if (h) *h = SET_ROW_H;
}
void setNavRect(int which, int *x, int *y, int *w, int *h) {
  int half = uiSafeHalfWidthFor(SET_NAV_Y, SET_NAV_Y + SET_NAV_H) - 20;
  if (which < 0) {
    if (x) *x = CX - half;
    if (w) *w = SET_NAV_BTN_W;
  } else if (which > 0) {
    if (x) *x = CX + half - SET_NAV_BTN_W;
    if (w) *w = SET_NAV_BTN_W;
  } else {
    if (x) *x = CX - half + SET_NAV_BTN_W + SET_NAV_GAP;
    if (w) *w = half * 2 - 2 * (SET_NAV_BTN_W + SET_NAV_GAP);
  }
  if (y) *y = SET_NAV_Y;
  if (h) *h = SET_NAV_H;
}
int uiSettingsRowCenterY(int i) { return SET_ROW_Y(i) + SET_ROW_H / 2; }
int uiSettingsRows() { return SET_ROWS; }
int uiBrightMax() { return BRIGHT_LEVELS; }
int uiBrightDefault() { return BRIGHT_DEFAULT; }

// The training menu and quiz geometry, published for hit_test
// so it holds them to the finger floor and the round bezel without keeping its own
// copy of either -- a test that restates a layout proves the transcription and
// then drifts from it.
int uiTrainRows() { return TRAIN_ROWS; }
int uiTrainRowH() { return trainLayout().rowH; }
int uiTrainRowTop(int i) { const TrainLayout L = trainLayout(); return L.row0 + i * L.pitch; }
int uiTrainPanelTop() { return trainLayout().y; }
int uiTrainPanelBot() { const TrainLayout L = trainLayout(); return L.y + L.h; }
int uiTrainPanelHalfW() { return trainLayout().w / 2; }
int uiQuizOpts() { return QUIZ_OPTS; }
int uiQuizOptH() { return QUIZ_OPT_H; }

static const char *const LANG_CODES[LANG_COUNT] = { "ES", "EN", "FR", "DE", "IT", "PT", "NL" };

// Page 1: the clock.
static void renderClockTime() {
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(T(S_SET_TIME)) * 9, 30);
  gfx->print(T(S_SET_TIME));

  char t[8];
  snprintf(t, sizeof(t), "%02d:%02d", clockH, clockM);
  gfx->setTextSize(7);
  gfx->setCursor(CX - 105, 100);
  gfx->print(t);

  drawClockBtn(104, 184, "-");  // hora -
  drawClockBtn(170, 184, "+");  // hora +
  drawClockBtn(252, 184, "-");  // min -
  drawClockBtn(318, 184, "+");  // min +
  gfx->setTextSize(2);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setCursor(120, 250);
  gfx->print(T(S_HOUR));
  gfx->setCursor(276, 250);
  gfx->print(T(S_MIN));

  gfx->fillRoundRect(133, 310, 200, 48, 14, UI_BAR_OK);
  gfx->setTextColor(UI_BG_DAY);
  gfx->setTextSize(3);
  gfx->setCursor(CX - 18, 322);
  gfx->print("OK");
}

// A stepper row: label, a level bar, and -/+ at the two ends. Volume and
// brightness are the same control over different state, so they are drawn by the
// same function -- two copies would drift the moment one of them was retuned.
// `fmt` carries its own %u, so the volume row keeps using the string it always
// had ("VOL %u") rather than needing a bare label added beside it in all six
// languages -- and STRINGS is positional, so every avoidable entry is one fewer
// chance to shift a row.
static void drawStepperRow(int i, const char *fmt, uint8_t v, uint8_t vmax,
                           uint16_t barCol) {
  int rx, ry, rw, rh;
  setRowRect(i, &rx, &ry, &rw, &rh);
  uiBoxDraw(rx, ry, rw, rh, 10, UI_BG_DAY);
  for (int b = 0; b < 2; b++) {
    const bool plus = (b != 0);
    const int bx = plus ? rx + rw - SET_STEP_W : rx;
    const bool live = plus ? (v < vmax) : (v > 0);
    uiBoxDraw(bx, ry, SET_STEP_W, rh, 10, live ? UI_WHITE : UI_TRACK);
    gfx->setTextColor(live ? UI_INK : 0x8410);
    gfx->setTextSize(3);
    gfx->setCursor(bx + SET_STEP_W / 2 - 8, ry + rh / 2 - 11);
    gfx->print(plus ? "+" : "-");
  }
  const int mid = rx + SET_STEP_W, midW = rw - SET_STEP_W * 2;
  char l[24];
  snprintf(l, sizeof(l), fmt, (unsigned)v);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(mid + (midW - (int)strlen(l) * 12) / 2, ry + 6);
  gfx->print(l);
  const int barW = midW - 24;
  gfx->fillRoundRect(mid + 12, ry + rh - 14, barW, 8, 3, UI_TRACK);
  if (v) gfx->fillRoundRect(mid + 12, ry + rh - 14, barW * v / vmax, 8, 3, barCol);
}

// Page 0: everything that takes effect the moment it is touched (opens first).
static void renderClockOptions() {
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(T(S_SETTINGS)) * 9, 30);
  gfx->print(T(S_SETTINGS));

  int rx, ry, rw, rh;
  // sound: a full-width switch, so the master control is unmissable
  {
    setRowRect(SET_SOUND, &rx, &ry, &rw, &rh);
    // ANDROID FORK: on the phone the row is shared with the buzz switch, the
    // sound on its left half (uiBuzzRect()). The whole row on the board.
    int hx, hy, hw, hh;
    const bool split = uiBuzzRect(&hx, &hy, &hw, &hh);
    if (split) rw = hx - UI_SPLIT_GAP - rx;
    const bool snd = audioEnabled();
    const char *sl = snd ? T(S_SND_ON) : T(S_SND_OFF);
    uiBoxDraw(rx, ry, rw, rh, 10, snd ? UI_BAR_OK : UI_WHITE);
    gfx->setTextColor(snd ? UI_BG_DAY : UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(rx + rw / 2 - (int)strlen(sl) * 6, ry + rh / 2 - 8);
    gfx->print(sl);
    if (split) {
      const bool on = forkHapticsOn();
      const char *bl = FT(on ? FS_BUZZ_ON : FS_BUZZ_OFF);
      uiBoxDraw(hx, hy, hw, hh, 10, on ? UI_BAR_OK : UI_WHITE);
      gfx->setTextColor(on ? UI_BG_DAY : UI_INK);
      gfx->setCursor(hx + hw / 2 - (int)strlen(bl) * 6, hy + hh / 2 - 8);
      gfx->print(bl);
    }
  }
  drawStepperRow(SET_VOL, T(S_VOL_FMT), audioVolume(), 10, UI_BAR_OK);
  drawStepperRow(SET_BRIGHT, T(S_BRIGHT_FMT), gBrightLevel, BRIGHT_LEVELS,
                 UI_BAR_WARN);
  // language: a pill that cycles
  {
    setRowRect(SET_LANG, &rx, &ry, &rw, &rh);
    // ANDROID FORK: on the phone the row is shared with the weather switch,
    // the language on its left half (uiWeatherRect()). The whole row on the board.
    int wx, wy, ww, wh;
    const bool split = uiWeatherRect(&wx, &wy, &ww, &wh);
    if (split) rw = wx - UI_SPLIT_GAP - rx;
    uiBoxDraw(rx, ry, rw, rh, 10, UI_WHITE);
    char lp[24];
    snprintf(lp, sizeof(lp), "%s  %s >", T(S_LANG_LABEL), LANG_CODES[gLang]);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor((split ? rx + rw / 2 : CX) - (int)strlen(lp) * 6, ry + rh / 2 - 8);
    gfx->print(lp);
    if (split) {
      const bool on = forkWeatherOn();
      const char *wl = FT(on ? FS_WEATHER_ON : FS_WEATHER_OFF);
      uiBoxDraw(wx, wy, ww, wh, 10, on ? UI_BAR_OK : UI_WHITE);
      gfx->setTextColor(on ? UI_BG_DAY : UI_INK);
      gfx->setCursor(wx + ww / 2 - (int)strlen(wl) * 6, wy + wh / 2 - 8);
      gfx->print(wl);
    }
  }
  // steps: a full-width switch alongside Sound and Brightness.
  // ANDROID FORK: upstream's counter reads the board's IMU; the phone counts
  // its own steps (fork.h), so the switch is the board's alone, like its pill.
  if (!forkFeatures()) {
    setRowRect(SET_STEPS, &rx, &ry, &rw, &rh);
    const char *sl = T(gStepCounterEnabled ? S_STEP_ON : S_STEP_OFF);
    uiBoxDraw(rx, ry, rw, rh, 10, gStepCounterEnabled ? UI_BAR_OK : UI_WHITE);
    gfx->setTextColor(gStepCounterEnabled ? UI_BG_DAY : UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(sl) * 6, ry + rh / 2 - 8);
    gfx->print(sl);
  }
}

// ---------- page 3: GAME ----------------------------------------------------
// The settings that change how a life runs: real minutes per level (1..60),
// farewell level (50..100), whether eggs prefer unfinished lines, and RESET GAME
// (tucked onto page 3 so the destructive wipe is two page turns away). Each
// numeric value sits between four buttons (-10, -1, +1, +10) that stop at the
// ends rather than wrapping, with a "ONE LIFE" duration readout underneath.
#define GAME_ROW_H 44
#define GAME_BTN_W 48
#define GAME_BTN_GAP 4
#define GAME_HALF 170          // the row spans CX - 170 .. CX + 170
#define GAME_LBL_Y(r) (80 + (r) * 74)
#define GAME_ROW_Y(r) (GAME_LBL_Y(r) + 20)
#define GAME_LIFE_Y 226
#define GAME_EGG_Y 252
#define GAME_EGG_H UI_TAP_MIN
#define GAME_RESET_Y 308
#define GAME_RESET_H UI_TAP_MIN

void setStepCounter(bool on) {
  stepCounterSet(on);
  imuSetEnabled(on);
}

static void gameToggleRect(int y, int h, int *rx, int *rw) {
  int half = uiSafeHalfWidthFor(y, y + h) - 18;
  *rx = CX - half;
  *rw = half * 2;
}

int gameStepAt(int r, int16_t x, int16_t y) {
  if (y < GAME_ROW_Y(r) || y > GAME_ROW_Y(r) + GAME_ROW_H) return 0;
  const int l0 = CX - GAME_HALF, l1 = l0 + GAME_BTN_W + GAME_BTN_GAP;
  const int r1 = CX + GAME_HALF - GAME_BTN_W, r0 = r1 - GAME_BTN_W - GAME_BTN_GAP;
  if (x >= l0 && x < l0 + GAME_BTN_W) return -10;
  if (x >= l1 && x < l1 + GAME_BTN_W) return -1;
  if (x >= r0 && x < r0 + GAME_BTN_W) return 1;
  if (x >= r1 && x < r1 + GAME_BTN_W) return 10;
  return 0;
}
int uiGameRowY(int r) { return GAME_ROW_Y(r) + GAME_ROW_H / 2; }
int uiGameEggY() { return GAME_EGG_Y + GAME_EGG_H / 2; }
int uiGameResetY() { return GAME_RESET_Y + GAME_RESET_H / 2; }
bool gameEggAt(int16_t x, int16_t y) {
  int rx, rw;
  gameToggleRect(GAME_EGG_Y, GAME_EGG_H, &rx, &rw);
  return y >= GAME_EGG_Y && y <= GAME_EGG_Y + GAME_EGG_H && x >= rx && x <= rx + rw;
}
bool gameResetAt(int16_t x, int16_t y) {
  int rx, rw;
  gameToggleRect(GAME_RESET_Y, GAME_RESET_H, &rx, &rw);
  return y >= GAME_RESET_Y && y <= GAME_RESET_Y + GAME_RESET_H && x >= rx && x <= rx + rw;
}
int uiGameBtnX(int step) {
  const int l0 = CX - GAME_HALF, l1 = l0 + GAME_BTN_W + GAME_BTN_GAP;
  const int r1 = CX + GAME_HALF - GAME_BTN_W, r0 = r1 - GAME_BTN_W - GAME_BTN_GAP;
  const int x = step == -10 ? l0 : step == -1 ? l1 : step == 1 ? r0 : r1;
  return x + GAME_BTN_W / 2;
}

static void drawGameRow(int r, const char *label, int v, int lo, int hi) {
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(label) * 6, GAME_LBL_Y(r));
  gfx->print(label);
  const int y = GAME_ROW_Y(r);
  static const int steps[4] = { -10, -1, 1, 10 };
  static const char *const glyph[4] = { "<<", "<", ">", ">>" };
  for (int k = 0; k < 4; k++) {
    const int bx = uiGameBtnX(steps[k]) - GAME_BTN_W / 2;
    const bool live = steps[k] < 0 ? v > lo : v < hi;
    uiBoxDraw(bx, y, GAME_BTN_W, GAME_ROW_H, 10, live ? UI_WHITE : UI_TRACK);
    gfx->setTextColor(live ? UI_INK : 0x8410);
    gfx->setTextSize(2);
    gfx->setCursor(bx + GAME_BTN_W / 2 - (int)strlen(glyph[k]) * 6, y + GAME_ROW_H / 2 - 8);
    gfx->print(glyph[k]);
  }
  char val[8];
  snprintf(val, sizeof(val), "%d", v);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(val) * 9, y + GAME_ROW_H / 2 - 11);
  gfx->print(val);
}

// "2 d 11 h", "5 h 40 min", "49 min": a life from hatching to the farewell.
void lifeSpanText(char *out, size_t cap) {
  const uint32_t mins = (uint32_t)(gFarewellLevel - 1) * gLevelMins;
  const uint32_t d = mins / 1440, h = (mins % 1440) / 60, m = mins % 60;
  if (d) snprintf(out, cap, "%lu d %lu h", (unsigned long)d, (unsigned long)h);
  else if (h) snprintf(out, cap, "%lu h %lu min", (unsigned long)h, (unsigned long)m);
  else snprintf(out, cap, "%lu min", (unsigned long)m);
}

void renderGameOptions() {
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(T(S_GAME_TITLE)) * 9, 30);
  gfx->print(T(S_GAME_TITLE));
  drawGameRow(0, T(S_LEVEL_SPEED_FMT), gLevelMins, LEVEL_SPEED_MIN, LEVEL_SPEED_MAX);
  drawGameRow(1, T(S_FAREWELL_LVL), gFarewellLevel, FAREWELL_LVL_MIN, FAREWELL_LVL_MAX);
  char span[24], life[40];
  lifeSpanText(span, sizeof(span));
  snprintf(life, sizeof(life), T(S_LIFE_FMT), span);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(life) * 6, GAME_LIFE_Y);
  gfx->print(life);

  // Eggs toggle pill
  {
    int rx, rw;
    gameToggleRect(GAME_EGG_Y, GAME_EGG_H, &rx, &rw);
    const char *lbl = T(S_EGG_NEW);
    const char *yn = T(gEggPreferNew ? S_YES : S_NO);
    uiBoxDraw(rx, GAME_EGG_Y, rw, GAME_EGG_H, 10, gEggPreferNew ? UI_BAR_OK : UI_WHITE);
    gfx->setTextColor(gEggPreferNew ? UI_BG_DAY : UI_INK);
    gfx->setTextSize(2);
    const int ty = GAME_EGG_Y + GAME_EGG_H / 2 - 8;
    const int lw = (int)strlen(lbl) * 12, yw = (int)strlen(yn) * 12;
    if (lw + yw + 36 <= rw) {
      gfx->setCursor(rx + 14, ty);
      gfx->print(lbl);
      gfx->setCursor(rx + rw - 14 - yw, ty);
      gfx->print(yn);
    } else {
      char comb[48];
      snprintf(comb, sizeof(comb), "%s %s", lbl, yn);
      gfx->setCursor(CX - (int)strlen(comb) * 6, ty);
      gfx->print(comb);
    }
  }

  // Reset game: drawn as the destructive thing it is, and it only ever OPENS
  // the confirm -- see gameOptionsTap() / clockTap()
  {
    int rx, rw;
    gameToggleRect(GAME_RESET_Y, GAME_RESET_H, &rx, &rw);
    gfx->fillRoundRect(rx, GAME_RESET_Y, rw, GAME_RESET_H, 10, UI_TRACK);
    gfx->drawRoundRect(rx, GAME_RESET_Y, rw, GAME_RESET_H, 10, UI_BAR_BAD);
    gfx->setTextColor(UI_BAR_BAD);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(T(S_RESET)) * 6, GAME_RESET_Y + GAME_RESET_H / 2 - 8);
    gfx->print(T(S_RESET));
  }
}

// Settings at full height: upstream's three pages (options, clock, game) laid
// one under another in the stacked column (uiStackColumn()), each drawn and
// tapped by its own board code in its own square -- so there is nothing to
// page. The phone's own controls are a fourth item under them (PHONE_ITEM).
#define SET_PHONE_ITEM CLOCK_PAGES
// The origins the clock and options pages are drawn at right now, for the
// tests: what a page's own coordinate needs added to aim at it. `split` is
// the game page's.
void uiClockTallOy(int *oyTime, int *oyOpts, int *split) {
  if (oyTime) *oyTime = uiStackPageOy(1);
  if (oyOpts) *oyOpts = uiStackPageOy(0);
  if (split) *split = uiStackPageOy(2);
}

// ---------------------------------------------------------------------------
// THE PHONE'S SAVE BACKUP. The board backs up over the serial console (EXPORT,
// and the web installer reading it); a phone has no console, so the Android
// host offers the same backup through its share sheet and file picker. The host
// sets these two before setup(). On the board and in the emulator they stay
// null, and then nothing below draws or answers: the board's settings screen is
// exactly what it was.
void (*gHostSaveBackup)() = nullptr;
void (*gHostSaveRestore)() = nullptr;

#define SAVE_BTN_GAP 20
// Whether the column has the phone's item at all: only with a host.
static bool setPhoneItem() { return gHostSaveBackup && gHostSaveRestore && uiTallFor(SCR_CLOCK); }

// The phone's item, in its OWN coordinates (as a page's are): the charging row
// (ANDROID FORK: the self-care switch, fork.h section 10, on its left half and
// the standby clock's, section 11, on its right), then BACK UP and RESTORE a
// finger tall, then the version line. The public rects below add the item's
// origin; the drawing works in these.
// Centred, and as wide as RESET GAME just above it: the column's rows line up.
#define SET_PHONE_TOP 24
static void setPhoneSpan(int *x, int *w) { gameToggleRect(GAME_RESET_Y, GAME_RESET_H, x, w); }
static bool chargeRowLocal(int *x, int *y, int *w, int *h) {
  if (!forkFeatures() || !setPhoneItem()) return false;
  setPhoneSpan(x, w);
  *y = SET_PHONE_TOP; *h = SET_ROW_H;
  return true;
}
static bool saveBtnLocal(int i, int *x, int *y, int *w, int *h) {
  if (!setPhoneItem()) return false;
  int top = SET_PHONE_TOP;
  int cx, cy, cw, ch;
  if (chargeRowLocal(&cx, &cy, &cw, &ch)) top = cy + ch + SAVE_BTN_GAP;
  int sx, sw;
  setPhoneSpan(&sx, &sw);
  const int bw = (sw - SAVE_BTN_GAP) / 2;
  *x = i ? sx + sw - bw : sx;
  *y = top; *w = bw; *h = UI_TAP_FINGER;
  return true;
}
// A local rect moved to where the column draws the item now.
static bool phoneRectOut(bool ok, int lx, int ly, int lw, int lh, int *x, int *y, int *w, int *h) {
  if (!ok) return false;
  if (x) *x = lx;
  if (y) *y = ly + uiStackPageOy(SET_PHONE_ITEM);
  if (w) *w = lw;
  if (h) *h = lh;
  return true;
}
static bool uiChargeRowRect(int *x, int *y, int *w, int *h) {
  int lx, ly, lw, lh;
  const bool ok = chargeRowLocal(&lx, &ly, &lw, &lh);
  return phoneRectOut(ok, lx, ly, lw, lh, x, y, w, h);
}
bool uiSelfCareRect(int *x, int *y, int *w, int *h) {
  int rx, ry, rw, rh;
  if (!uiChargeRowRect(&rx, &ry, &rw, &rh)) return false;
  if (x) *x = rx;
  if (y) *y = ry;
  if (w) *w = (rw - UI_SPLIT_GAP) / 2;
  if (h) *h = rh;
  return true;
}
bool uiStandbyRect(int *x, int *y, int *w, int *h) {
  int rx, ry, rw, rh;
  if (!uiChargeRowRect(&rx, &ry, &rw, &rh)) return false;
  const int half = (rw - UI_SPLIT_GAP) / 2;
  if (x) *x = rx + rw - half;
  if (y) *y = ry;
  if (w) *w = half;
  if (h) *h = rh;
  return true;
}
// BACK UP (0) and RESTORE (1), side by side, a finger tall. False when there
// is no host or the screen is square. The one answer for the drawing,
// clockTap() and tall_test.
bool uiSaveBtnRect(int i, int *x, int *y, int *w, int *h) {
  int lx, ly, lw, lh;
  const bool ok = saveBtnLocal(i, &lx, &ly, &lw, &lh);
  return phoneRectOut(ok, lx, ly, lw, lh, x, y, w, h);
}

static void drawSaveButtons() {
  for (int i = 0; i < 2; i++) {
    int x, y, w, h;
    if (!saveBtnLocal(i, &x, &y, &w, &h)) return;
    uiBoxDraw(x, y, w, h, 12, UI_WHITE);
    const char *l = T(i ? S_SAVE_RESTORE : S_SAVE_BACKUP);
    const int n = (int)strlen(l);
    const int s = n * 18 <= w - 16 ? 3 : 2;   // RIPRISTINA does not fit at 3
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(s);
    gfx->setCursor(x + (w - n * 6 * s) / 2, y + (h - 8 * s) / 2);
    gfx->print(l);
  }
}

// ANDROID FORK: drawn like the sound switch, filled while on.
static void drawChargeSwitch(int x, int y, int w, int h, bool on, const char *l) {
  uiBoxDraw(x, y, w, h, 10, on ? UI_BAR_OK : UI_WHITE);
  gfx->setTextColor(on ? UI_BG_DAY : UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(x + (w - (int)strlen(l) * 12) / 2, y + h / 2 - 8);
  gfx->print(l);
}
static void drawSelfCareSwitch() {
  int x, y, w, h;
  if (!chargeRowLocal(&x, &y, &w, &h)) return;
  // what both halves are about, in the gap above them
  const char *cap = FT(FS_ON_CHARGE);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(1);
  gfx->setCursor(CX - (int)strlen(cap) * 3, y - 13);
  gfx->print(cap);
  const int half = (w - UI_SPLIT_GAP) / 2;
  const bool care = forkSelfCareOn();
  drawChargeSwitch(x, y, half, h, care, FT(care ? FS_SELFCARE_SHORT_ON : FS_SELFCARE_SHORT_OFF));
  const bool clock = forkStandbyOn();
  drawChargeSwitch(x + w - half, y, half, h, clock, FT(clock ? FS_STANDBY_ON : FS_STANDBY_OFF));
}
// The phone's item in the settings column: its own coordinates, like a page.
void renderSetPhoneItem() {
  drawSelfCareSwitch();   // ANDROID FORK: nothing without the switch
  drawSaveButtons();
  int x, y, w, h;
  if (!saveBtnLocal(0, &x, &y, &w, &h)) return;
  char ver[20];   // the firmware version, discreet, last
  snprintf(ver, sizeof(ver), "TamaPoke v%s", FW_VERSION);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(1);
  gfx->setCursor(CX - (int)strlen(ver) * 3, y + h + 30);
  gfx->print(ver);
}

void gameOptionsTap(int16_t x, int16_t y) {
  if (gameEggAt(x, y)) {
    eggPreferNewSet(!gEggPreferNew);
    sfxPlay(SFX_TAP);
    return;
  }
  if (gameResetAt(x, y)) {                       // ASKS. Always.
    resetConfirm = true;
    sfxPlay(SFX_DENY);
    return;
  }
  for (int r = 0; r < 2; r++) {
    const int step = gameStepAt(r, x, y);
    if (!step) continue;
    if (r == 0) {
      const uint8_t before = gLevelMins;
      levelSpeedSet((int)gLevelMins + step);
      sfxPlay(gLevelMins != before ? SFX_TAP : SFX_DENY);
    } else {
      const uint8_t before = gFarewellLevel;
      farewellLevelSet((int)gFarewellLevel + step);
      sfxPlay(gFarewellLevel != before ? SFX_TAP : SFX_DENY);
    }
    return;
  }
}

void renderClock() {
  // ANDROID FORK: at full height the three pages, and the phone's own block
  // under them, are one scrolling column (stackItemDraw()).
  if (uiStackColumn()) { renderStackColumn(); return; }
  gfx->fillScreen(RGB565_BLACK);
  gfx->fillCircle(CX, CY, 231, UI_BG_DAY);
  if (clockPage == 0) renderClockOptions();
  else if (clockPage == 1) renderClockTime();
  else renderGameOptions();

  // page indicator (and battery readout on Audio & Display) under the title
  {
    char sub[28];
    int pc = (clockPage == 0) ? batPercent() : -1;
    if (clockPage == 0 && pc >= 0)
      snprintf(sub, sizeof(sub), "%u/%u  %s %d%%", (unsigned)(clockPage + 1),
               (unsigned)CLOCK_PAGES, batCharging() ? "CHG" : "BAT", pc);
    else
      snprintf(sub, sizeof(sub), "%u/%u", (unsigned)(clockPage + 1),
               (unsigned)CLOCK_PAGES);
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(sub) * 6, 60);
    gfx->print(sub);
  }

  // shared footer navigation bar: <  CLOSE  >
  for (int which = -1; which <= 1; which++) {
    int nx, ny, nw, nh;
    setNavRect(which, &nx, &ny, &nw, &nh);
    const bool live = (which == 0) || (which < 0 ? clockPage > 0 : clockPage + 1 < CLOCK_PAGES);
    uiBoxDraw(nx, ny, nw, nh, 10, live ? UI_WHITE : UI_TRACK);
    gfx->setTextColor(live ? UI_INK : 0x8410);
    if (which == 0) {
      const char *bl = T(S_CLOSE);
      gfx->setTextSize(2);
      gfx->setCursor(nx + (nw - (int)strlen(bl) * 12) / 2, ny + nh / 2 - 8);
      gfx->print(bl);
    } else {
      gfx->setTextSize(3);
      gfx->setCursor(nx + nw / 2 - 9, ny + nh / 2 - 11);
      gfx->print(which < 0 ? "<" : ">");
    }
  }

  // version del firmware (discreta, abajo del todo)
  char ver[20];
  snprintf(ver, sizeof(ver), "TamaPoke v%s", FW_VERSION);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(1);
  gfx->setCursor(CX - (int)strlen(ver) * 3, 436);
  gfx->print(ver);
  // the arc scrollbar and the tile dots, so the other pages advertise themselves
  uiChrome();
  // Drawn LAST and over everything, because it is modal: while it is up nothing
  // else on the screen responds (clockTap checks it first). At full height it
  // sits in the middle, as the board's square would.
  if (resetConfirm)
    drawConfirmPanel(T(S_RESET_Q), T(S_RESET_COST), nullptr, UI_BAR_BAD,
                     T(S_RESET), UI_BAR_BAD, UI_WHITE, T(S_NO), UI_BAR_OK, UI_WHITE);
  gfx->flush();
}

void clockTap(int16_t x, int16_t y) {
  // The phone's backup buttons, in canvas coordinates, before y is moved into
  // either page. Not while the reset confirm is up: that is modal.
  for (int i = 0; i < 2 && !resetConfirm; i++) {
    int bx, by, bw, bh;
    if (!uiSaveBtnRect(i, &bx, &by, &bw, &bh)) break;
    if (x < bx || x > bx + bw || y < by || y > by + bh) continue;
    sfxPlay(SFX_TAP);
    (i ? gHostSaveRestore : gHostSaveBackup)();
    return;
  }
  // ANDROID FORK: the self-care switch, the same way (fork.h section 10), and
  // the standby clock's beside it (section 11).
  {
    int sx, sy, sw, sh;
    if (!resetConfirm && uiSelfCareRect(&sx, &sy, &sw, &sh) &&
        x >= sx && x <= sx + sw && y >= sy && y <= sy + sh) {
      forkSetSelfCare(!forkSelfCareOn());
      sfxPlay(SFX_TAP);
      return;
    }
    if (!resetConfirm && uiStandbyRect(&sx, &sy, &sw, &sh) &&
        x >= sx && x <= sx + sw && y >= sy && y <= sy + sh) {
      forkSetStandby(!forkStandbyOn());
      sfxPlay(SFX_TAP);
      return;
    }
  }
  // Which page answers: the one on the panel, or at full height the one under
  // the finger, with y moved back into that page's own square.
  uint8_t page = clockPage;
  if (uiStackColumn() && !resetConfirm) {   // the phone's dialog answers in canvas coordinates
    int ly;
    const int hit = uiStackLocate(y, &ly);
    if (hit < 0 || hit >= CLOCK_PAGES) return;   // a gap, or the phone's item (handled above)
    page = (uint8_t)hit;
    y = ly;
  }
  // MODAL FIRST. The confirm covers the rows underneath it, and its NO button
  // sits over the reset row -- so with the rows tested first, declining the wipe
  // would re-open the very dialog it was declining.
  if (resetConfirm) {
    int c1t, c1b, c2t, c2b;
    uiConfirmRects(&c1t, &c1b, &c2t, &c2b);
    bool inX = x >= CONFIRM_BTN_X && x <= CONFIRM_BTN_X + CONFIRM_BTN_W;
    if (uiTallFor(SCR_CLOCK)) {   // the phone's dialog (drawPhoneDlg()): its own buttons
      int bx, by, bw, bh;
      uiResetRect(0, &bx, &by, &bw, &bh);
      inX = x >= bx && x <= bx + bw;
      c1t = by; c1b = by + bh;
      uiResetRect(1, &bx, &by, &bw, &bh);
      c2t = by; c2b = by + bh;
    }
    if (inX) {
      if (y >= c1t && y <= c1b) {            // yes, wipe it
        resetConfirm = false;
        // Record the intent, stop anything writing the old creature back, and
        // restart. The wipe itself happens at the top of the next boot, before
        // any of this is loaded again -- see save.h section RESET_NS.
        resetArm();
        if (!resetArmed()) {
          Serial.println("reset: intent could not be verified; save left intact");
          sfxPlay(SFX_DENY);
          return;
        }
        saveInhibited = true;
        Serial.println("reset: armed by the player; restarting");
        delay(100);
        ESP.restart();
        return;
      }
      if (y >= c2t && y <= c2b) {            // no
        resetConfirm = false;
        sfxPlay(SFX_TAP);
        return;
      }
    }
    return;      // anything else while it is up does nothing at all
  }

  // the board's footer, <  CLOSE  >; the phone's column has no pages to step
  for (int which = -1; which <= 1 && !uiStackColumn(); which++) {
    int nx, ny, nw, nh;
    setNavRect(which, &nx, &ny, &nw, &nh);
    if (x >= nx && x <= nx + nw && y >= ny && y <= ny + nh) {
      if (which < 0) {
        if (clockPage > 0) { clockPage--; sfxPlay(SFX_TAP); }
        else sfxPlay(SFX_DENY);
      } else if (which > 0) {
        if (clockPage + 1 < CLOCK_PAGES) { clockPage++; sfxPlay(SFX_TAP); }
        else sfxPlay(SFX_DENY);
      } else {
        clockOpen = false;
        sfxPlay(SFX_TAP);
      }
      return;
    }
  }

  if (page == 2) { gameOptionsTap(x, y); return; }
  if (page == 0) {
    for (int i = 0; i < SET_ROWS; i++) {
      int rx, ry, rw, rh;
      setRowRect(i, &rx, &ry, &rw, &rh);
      if (x < rx || x > rx + rw || y < ry || y > ry + rh) continue;
      if (i == SET_SOUND) {
        int hx, hy, hw, hh;   // ANDROID FORK: the buzz switch's half of the row
        if (uiBuzzRect(&hx, &hy, &hw, &hh) && x >= hx) {
          forkSetHaptics(!forkHapticsOn());
          uiHaptic(HAPTIC_TICK);   // so turning it on is felt
          sfxPlay(SFX_TAP);
          return;
        }
        audioSetEnabled(!audioEnabled());
        if (audioEnabled()) sfxPlay(SFX_TAP);    // confirma al encender
        return;
      }
      if (i == SET_VOL || i == SET_BRIGHT) {
        const bool minus = (x < rx + SET_STEP_W);
        const bool plus = (x > rx + rw - SET_STEP_W);
        if (!minus && !plus) {
          const int barX0 = rx + SET_STEP_W + 12;
          const int barW = rw - SET_STEP_W * 2 - 24;
          int rel = x - barX0;
          if (rel < 0) rel = 0;
          if (rel > barW) rel = barW;
          if (i == SET_VOL) {
            uint8_t v = (uint8_t)((rel * 10 + barW / 2) / barW);
            if (v > 10) v = 10;
            audioSetVolume(v);
            sfxPlay(SFX_TAP);
          } else {
            uint8_t lv = (uint8_t)(1 + (rel * (BRIGHT_LEVELS - 1) + barW / 2) / barW);
            if (lv > BRIGHT_LEVELS) lv = BRIGHT_LEVELS;
            brightSetLevel(lv);
            sfxPlay(SFX_TAP);
          }
          return;
        }
        if (i == SET_VOL) {
          uint8_t v = audioVolume();
          if (plus && v < 10) audioSetVolume(v + 1);
          else if (minus && v > 0) audioSetVolume(v - 1);
          sfxPlay(SFX_TAP);                      // so the new level is audible
        } else {
          // 1, not 0: see brightBase(). A settings screen that could reach a
          // black panel would leave no visible way back from it.
          if (plus) brightSetLevel(gBrightLevel + 1);
          else if (gBrightLevel > 1) brightSetLevel(gBrightLevel - 1);
          sfxPlay(SFX_TAP);
        }
        return;
      }
      if (i == SET_LANG) {
        int wx, wy, ww, wh;   // ANDROID FORK: the weather switch's half of the row
        if (uiWeatherRect(&wx, &wy, &ww, &wh) && x >= wx) {
          forkSetWeather(!forkWeatherOn());
          sfxPlay(SFX_TAP);
          return;
        }
        setLang((Lang)((gLang + 1) % LANG_COUNT));
        sfxPlay(SFX_TAP);
        return;
      }
      if (i == SET_STEPS && !forkFeatures()) {
        setStepCounter(!gStepCounterEnabled);
        sfxPlay(SFX_TAP);
        return;
      }
    }
    return;
  }

  if (y >= 184 && y <= 242) {  // fila de botones +/-
    if (x >= 104 && x < 162) clockH = (clockH + 23) % 24;
    else if (x >= 170 && x < 228) clockH = (clockH + 1) % 24;
    else if (x >= 252 && x < 310) clockM = (clockM + 59) % 60;
    else if (x >= 318 && x < 376) clockM = (clockM + 1) % 60;
    return;
  }
  if (y >= 310 && y <= 358 && x >= 133 && x <= 333) { applyClock(); return; }
}

// llama + numero de racha arriba a la izquierda
// ANDROID FORK: today's steps, top right, opposite the streak (fork.h section
// 7). Only while the phone is counting them, so nothing on the board.
void drawStepCount() {
  if (forkStepsStatus() != FORK_STEPS_ON) return;
  char s[12];
  snprintf(s, sizeof(s), "%lu", (unsigned long)forkStepsToday(pet.lastSeenEpoch));
  const int right = 466 - 26, w = (int)strlen(s) * 12;
  const int x = right - w, y = 16;
  // two footprints, staggered
  const uint16_t ink = inkColor();
  gfx->fillRoundRect(x - 22, y + 1, 6, 9, 3, ink);
  gfx->fillRoundRect(x - 13, y + 8, 6, 9, 3, ink);
  gfx->setTextColor(ink);
  gfx->setTextSize(2);
  gfx->setCursor(x, y + 2);
  gfx->print(s);
}

void drawStreakBadge() {
  if (pet.streak < 1) return;
  int x = 26, y = 16;
  gfx->fillTriangle(x + 8, y, x + 1, y + 17, x + 15, y + 17, UI_BAR_BAD);
  gfx->fillTriangle(x + 8, y + 7, x + 4, y + 17, x + 12, y + 17, UI_BAR_WARN);
  char s[6];
  snprintf(s, sizeof(s), "%u", pet.streak);
  gfx->setTextColor(inkColor());
  gfx->setTextSize(2);
  gfx->setCursor(x + 22, y + 2);
  gfx->print(s);
}

// Compact daily step counter pill centered below statusMsg(). Hidden whenever
// the player turns the step counter off in Settings -> GAME.
void drawStepPill() {
  if (!gStepCounterEnabled) return;
  const int w = 132, h = 24;
  const int x = CX - w / 2, y = 114;
  const uint32_t steps = pet.stepsToday();
  const uint16_t ink = inkColor();
  gfx->fillRoundRect(x, y, w, h, 10, gNight ? C565(0x1c, 0x26, 0x44) : UI_WHITE);
  gfx->drawRoundRect(x, y, w, h, 10, ink);

  // Two small staggered footprints on the left of the pill
  for (int f = 0; f < 2; f++) {
    int fx = x + 10 + f * 6;
    int fy = y + (f ? 7 : 4);
    gfx->fillRoundRect(fx, fy, 4, 6, 1, ink);
    gfx->fillRect(fx + 1, fy + 7, 2, 2, ink);
  }

  char buf[8];
  snprintf(buf, sizeof(buf), "%lu", (unsigned long)steps);
  const int tw = (int)strlen(buf) * 12;
  const int areaX = x + 28, areaW = w - 36;
  gfx->setTextColor(ink);
  gfx->setTextSize(2);
  gfx->setCursor(areaX + (areaW - tw) / 2, y + 3);
  gfx->print(buf);

  const int barX = x + 10, barY = y + h - 5, barW = w - 20;
  gfx->fillRoundRect(barX, barY, barW, 3, 1, UI_TRACK);
  const uint32_t capped = steps > STEP_GOAL ? STEP_GOAL : steps;
  int fillW = (int)(capped * (uint32_t)barW / STEP_GOAL);
  if (fillW > 0)
    gfx->fillRoundRect(barX, barY, fillW, 3, 1, steps >= STEP_GOAL ? UI_BAR_WARN : UI_BAR_OK);
}

// banner temporal: medalla nueva o hito de racha
void drawCelebration() {
  const char *l1 = nullptr, *l2 = nullptr;
  char buf[20];
  if (pet.showMedal()) {
    for (int i = 0; i < MED_COUNT; i++)
      if (pet.newMedal & (1 << i)) { l2 = medalName(i); break; }
    l1 = T(S_MEDAL_BANNER);
  } else if (pet.showMilestone()) {
    snprintf(buf, sizeof(buf), T(S_STREAK_DAYS_FMT), pet.streak);
    l1 = T(S_GREAT);
    l2 = buf;
  } else {
    forkBanner(&l1, &l2);   // ANDROID FORK: a step milestone or rank; never on the board
  }
  if (!l1 || !l2) return;
  uiBoxDraw(73, 150, 320, 96, 16, UI_BAR_WARN);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(l1) * 9, 176);
  gfx->print(l1);
  gfx->setTextSize(2);
  gfx->setCursor(CX - strlen(l2) * 6, 212);
  gfx->print(l2);
}

// medallas en la ficha: badge con etiqueta, color si conseguida
void drawMedalBadge(int x, int y, int i) {
  bool got = pet.hasMedal(1 << i);
  gfx->fillRoundRect(x, y, 100, 24, 6, got ? UI_BAR_OK : UI_TRACK);
  if (!got) gfx->drawRoundRect(x, y, 100, 24, 6, UI_TRACK);
  gfx->setTextColor(got ? UI_BG_DAY : 0x9492);
  gfx->setTextSize(2);
  gfx->setCursor(x + (100 - (int)strlen(medalLabel(i)) * 12) / 2, y + 5);
  gfx->print(medalLabel(i));
}

// pagina 0: perfil (retrato grande, identidad, racha, vinculo, baya)
void renderCardProfile() {
  const DexEntry &d = DEX_TBL[pet.speciesId];
  const char *nm = pet.nick[0] ? pet.nick : d.name;
  char head[26];
  snprintf(head, sizeof(head), T(S_NAME_FMT), pet.shiny ? "*" : "", nm, pet.level());
  gfx->setTextColor(d.accent);
  // auto-encoge: a tamano 3 los nombres largos no caben en la franja estrecha de
  // arriba de la pantalla redonda, asi que se cortaban por el borde
  int hlen = strlen(head);
  int hts = (hlen <= 11) ? 3 : 2;
  gfx->setTextSize(hts);
  gfx->setCursor(CX - hlen * (hts == 3 ? 9 : 6), hts == 3 ? 34 : 40);
  gfx->print(head);
  if (pet.nick[0]) {  // especie real bajo el apodo
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (strlen(d.name) + 2) * 6, 64);
    gfx->printf("(%s)", d.name);
  }

  // retrato grande animado
  if (pmd.loaded) {
    forkHeadClear();
    drawPmdAct(PMD_IDLE, CX, 206, millis(), true, false, 4);
    drawForkAcc(forkAccWorn(pet));   // ANDROID FORK: NONE on the board (section 14)
  }

  // racha con llama
  int sx = 138, sy = 224;
  gfx->fillTriangle(sx + 8, sy, sx + 1, sy + 18, sx + 15, sy + 18, UI_BAR_BAD);
  gfx->fillTriangle(sx + 8, sy + 7, sx + 4, sy + 18, sx + 12, sy + 18, UI_BAR_WARN);
  char rl[30];
  snprintf(rl, sizeof(rl), T(S_STREAK_FMT), pet.streak, pet.bestStreak);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(sx + 24, sy + 2);
  gfx->print(rl);

  drawCardStat(258, T(S_VIN), pet.bond, 100, C565(0xd4, 0x52, 0x7e), IV_NONE);

  const char *berry = !pet.berryKnown ? T(S_BERRY_UNK)
                      : pet.lovesBerry(0) ? T(S_BERRY_RED)
                      : pet.lovesBerry(1) ? T(S_BERRY_BLUE)
                                          : T(S_BERRY_GREEN);
  char info[40];
  snprintf(info, sizeof(info), T(S_INFO_FMT), berry,
           (unsigned long)(pet.realAgeMin / 1440));   // REAL days, at any speed
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - strlen(info) * 6, 296);
  gfx->print(info);

  // Its temperament, beside the berry it likes -- the other thing about this
  // individual that is true from the moment it hatches and never changes. Derived
  // from the IVs, so it costs the save nothing; see Pet::personality().
  // ANDROID FORK: its nature (fork.h) follows on the same line, in ink, so the
  // two traits read as two things. Off, the line is exactly upstream's.
  const char *natName = forkFeatures() ? natureName(pet.nature()) : "";
  // ...and SICK after it, in red, while it is (fork.h section 6).
  const char *sickName = forkSick(pet) ? FT(FS_SICK) : "";
  const int traitW = (int)strlen(personalityName()) * 12 +
                     (*natName ? (2 + (int)strlen(natName)) * 12 : 0) +
                     (*sickName ? (2 + (int)strlen(sickName)) * 12 : 0);
  gfx->setTextColor(DEX_TBL[pet.speciesId].accent);
  gfx->setTextSize(2);
  gfx->setCursor(CX - traitW / 2, 320);
  gfx->print(personalityName());
  if (*natName) {
    gfx->setTextColor(UI_INK);
    gfx->setCursor(CX - traitW / 2 + (2 + (int)strlen(personalityName())) * 12, 320);
    gfx->print(natName);
  }
  if (*sickName) {
    gfx->setTextColor(UI_BAR_BAD);
    gfx->setCursor(CX - traitW / 2 + (4 + (int)strlen(personalityName()) +
                                      (int)strlen(natName)) * 12, 320);
    gfx->print(sickName);
  }

  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(1);
  gfx->setCursor(CX - strlen(T(S_RENAME_HINT)) * 3, 346);
  gfx->print(T(S_RENAME_HINT));
}

// pagina 1: combate (4 barras + boton de entrenar)
void renderCardStats() {
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(T(S_BATTLE)) * 9, 44);
  gfx->print(T(S_BATTLE));

  // typing, in the accent colour of the species (English in every language,
  // same as the species names themselves)
  const DexEntry &de = DEX_TBL[pet.speciesId];
  // ANDROID FORK (12f): a kept fusion's typing and stats, as it fights.
  Combatant fv;
  combatantFromPet(fv, pet);
  forkSquadForm(fv, forkCreatureKey(pet));
  const uint8_t ty1 = fv.typed ? fv.type1 : de.type1, ty2 = fv.typed ? fv.type2 : de.type2;
  char ty[24];
  if (ty2 == T_NONE) snprintf(ty, sizeof(ty), "%s", typeName(ty1));
  else snprintf(ty, sizeof(ty), "%s/%s", typeName(ty1), typeName(ty2));
  gfx->setTextColor(de.accent);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(ty) * 6, 76);
  gfx->print(ty);

  // 360 de tope de barra: a nivel 73 (fin de ciclo) el stat mas alto de toda
  // la dex es la vitalidad de CHANSEY (355). El 260 anterior ya se desbordaba.
  drawCardStat(104, T(S_STAT_ATK), fv.base[SI_ATK], 360, UI_BAR_BAD, pet.ivAtk);
  drawCardStat(144, T(S_STAT_DEF), fv.base[SI_DEF], 360, 0x4C98, pet.ivDef);
  drawCardStat(184, T(S_STAT_SPE), fv.base[SI_SPE], 360, UI_BAR_WARN, pet.ivSpe);
  drawCardStat(224, T(S_STAT_VIT), fv.maxHp, 360, UI_BAR_OK, pet.ivHp);
  drawCardStat(264, T(S_STAT_WGT), pet.weight, 100, 0xB3C8, IV_NONE);

}

// Draws one move as a row: name, its type in the type's own colour, and either
// power or a STATUS marker. Shared by the moves page and the picker so a move
// looks the same wherever you meet it.
// A filled chip in the type's own colour, label in whichever of black/white
// reads on it. Returns its width so a caller can lay out beside it.
// s is the text size: 1 on the board, 2 for a full-height row.
int drawTypeChip(int x, int y, uint8_t type, int s) {
  const char *nm = typeName(type);
  int w = (int)strlen(nm) * 6 * s + 10 * s;
  gfx->fillRoundRect(x, y, w, 15 * s, 4 * s, typeColor(type));
  gfx->setTextSize(s);
  gfx->setTextColor(typeColorIsLight(type) ? UI_INK : UI_WHITE);
  gfx->setCursor(x + 5 * s, y + 4 * s);
  gfx->print(nm);
  return w;
}
int drawTypeChip(int x, int y, uint8_t type) { return drawTypeChip(x, y, type, 1); }

// A move row in any rectangle. `big` is the full-height row: the name at size
// 3, the chip, STAB and power at size 2, laid out for a row about 96 tall.
// The board's row (big = false) is exactly what drawMoveRow() always drew.
void drawMoveRowAt(int x, int y, int w, int h, uint8_t mv, bool highlight, int16_t dex, bool big) {
  const int s = big ? 2 : 1;
  uiBoxDraw(x, y, w, h, 12, highlight ? UI_BAR_WARN : UI_BG_DAY);
  if (!mv) {
    const int ts = big ? 3 : 2;
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(ts);
    gfx->setCursor(x + w / 2 - (int)strlen(T(S_MOVE_EMPTY)) * 3 * ts, y + (h - 8 * ts) / 2);
    gfx->print(T(S_MOVE_EMPTY));
    return;
  }
  const MoveEntry &m = MOVE_TBL[mv];
  const char *name = moveName(mv);
  // the name on top, the chip line under it, both inset 12 from the left
  const int nameY = big ? y + (h - 54) / 2 : y + 8;
  const int chipY = big ? nameY + 30 : y + 29;
  const int lineY = chipY + 4 * s;   // where size-s text on the chip line sits
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(big ? 3 : 2);
  gfx->setCursor(x + 12, nameY);
  gfx->print(name);
  // There is no per-type palette (DexEntry.accent is per species), and inventing
  // one by hand would duplicate what gen_dex.py generates. Colouring same-type
  // moves in the species accent is more useful anyway: STAB is a 1.5x damage
  // bonus, so this marks the moves that actually hit hardest for this creature.
  // The chip carries the TYPE; STAB moved onto the power figure, where it
  // belongs -- STAB is a damage bonus, so saying it next to the damage reads
  // straight, and it leaves the type free to be its own colour.
  bool stab = hasStab(dex, m.type) && m.cat != MC_STATUS;
  int cw = drawTypeChip(x + 12, chipY, m.type, s);
  if (stab) {
    gfx->setTextColor(DEX_TBL[dex].accent);
    gfx->setTextSize(s);
    gfx->setCursor(x + 12 + cw + 6 * s, lineY);
    gfx->print("STAB");
  }
  char pw[16];
  if (m.cat == MC_STATUS) snprintf(pw, sizeof(pw), "%s", T(S_MOVE_STATUS));
  else snprintf(pw, sizeof(pw), T(S_MOVE_PWR), m.power);
  gfx->setTextColor(stab ? DEX_TBL[dex].accent : UI_INK);
  gfx->setTextSize(s);
  gfx->setCursor(x + w - 12 - (int)strlen(pw) * 6 * s, lineY);
  gfx->print(pw);
}
void drawMoveRow(int y, uint8_t mv, bool highlight, int16_t dex) {
  drawMoveRowAt(70, y, 326, 50, mv, highlight, dex, false);
}

// card page 4: the four known moves. Tapping a slot opens the picker.
void renderCardMoves() {
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(T(S_MOVES)) * 9, 44);
  gfx->print(T(S_MOVES));
  for (int i = 0; i < MOVE_SLOTS; i++) drawMoveRow(MOVE_ROW_Y(i), pet.moves[i], false, pet.speciesId);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(1);
  gfx->setCursor(CX - (int)strlen(T(S_MOVE_TAP)) * 3, 340);
  gfx->print(T(S_MOVE_TAP));
}

// Every move the species can learn by this level, so a slot can be swapped for
// anything legal -- not just the handful a level-up would have offered. That
// includes what its earlier forms learn, each behind THEIR level: evolving late
// skips the prompts for the levels already passed, and some later forms drop a
// move the earlier one had (Sirfetch'd and Air Slash). Either way it stays here.
uint8_t learnableFor(int16_t dex, uint8_t lvl, uint8_t *out, uint8_t max) {
  if (dex < 1 || dex > DEX_COUNT) return 0;
  int16_t line[1 + PRE_EVO_MAX];
  line[0] = dex;
  const uint8_t forms = 1 + preEvolutions(dex, line + 1, PRE_EVO_MAX);
  uint8_t w = 0;
  for (uint8_t f = 0; f < forms; f++) {
    const int16_t sp = line[f];
    const uint8_t n = learnCount(sp);
    for (uint8_t i = 0; i < n && w < max; i++) {
      // moveUnlockLevel(), NOT learnLevel(): a TM is stored as level 0 and would
      // otherwise clear this check at level 1. That is how a level 22 Charmeleon
      // came to be offered FIRE BLAST -- the same class of bug as the level 1
      // Squirtle with SURF, in the one path that fix did not reach.
      if (moveUnlockLevel(sp, i) > lvl) continue;
      uint8_t mv = learnMove(sp, i);
      if (!mv || mv >= MOVE_COUNT) continue;
      bool dup = false;
      for (uint8_t j = 0; j < w; j++)
        if (out[j] == mv) { dup = true; break; }
      if (!dup) out[w++] = mv;
    }
  }
  return w;
}

// The picker targets either the live pet or a banked member. A banked one keeps
// its frozen level, so it can only relearn what it could have known back then.
uint8_t learnableList(uint8_t *out, uint8_t max) {
  if (movePickParty) {
    const PartyMon &m = party.slots[movePickParty - 1];
    return learnableFor(m.dex, (uint8_t)m.level, out, max);
  }
  return pet.isEgg() ? 0 : learnableFor(pet.speciesId, pet.level(), out, max);
}

uint8_t *pickTargetMoves() {
  return movePickParty ? party.slots[movePickParty - 1].moves : pet.moves;
}
int16_t pickTargetDex() {
  return movePickParty ? party.slots[movePickParty - 1].dex : pet.speciesId;
}

void renderMovePick() {
  const bool tall = uiTallFor(SCR_MOVEPICK);
  MovePickTallLayout TL = {};
  if (tall) TL = movePickTall();
  uiPanelBg();
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(tall ? 3 : 2);
  gfx->setCursor(CX - strlen(T(S_MOVE_PICK)) * (tall ? 9 : 6), tall ? TL.titleY : 40);
  gfx->print(T(S_MOVE_PICK));

  uint8_t all[MOVE_COUNT];
  uint8_t n = learnableList(all, sizeof(all));
  const uint8_t per = movePickPerPage();
  uint8_t pages = n ? (n + per - 1) / per : 1;
  if (movePickPage >= pages) movePickPage = 0;
  for (uint8_t i = 0; i < per; i++) {
    uint8_t idx = movePickPage * per + i;
    if (idx >= n) break;
    // the move already in this slot is highlighted, so replacing like for like
    // is obvious rather than a guess
    int rx, ry, rw, rh;
    uiMovePickRowRect(i, &rx, &ry, &rw, &rh);
    drawMoveRowAt(rx, ry, rw, rh, all[idx], all[idx] == pickTargetMoves()[movePickSlot],
                  pickTargetDex(), tall);
  }
  if (tall && pages > 1) {
    // a page NUMBER, as the bag and the Pokedex use on a tall canvas; the
    // board's pages show on its rim scrollbar (uiChrome())
    char pg[12];
    snprintf(pg, sizeof(pg), "%u/%u", movePickPage + 1, pages);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(pg) * 6, TL.pageY);
    gfx->print(pg);
  }
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - strlen(T(S_BACK)) * 6, tall ? TL.backY : 402);
  if (gPanelRound) gfx->print(T(S_BACK));   // the phone has its back arrow
  uiChrome();   // the rim scrollbar; at full height the straight one by the edge strip
  gfx->flush();
}

void renderEvoPick() {
  gfx->fillScreen(RGB565_BLACK);
  gfx->fillCircle(CX, CY, 231, UI_BG_DAY);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(T(S_EVO_PICK)) * 6, 48);
  gfx->print(T(S_EVO_PICK));

  int16_t options[EVO_BRANCH_MAX];
  uint8_t count = pet.evoOptions(pet.speciesId, options);
  uint8_t pages = count ? (count + EVO_PICK_PER_PAGE - 1) / EVO_PICK_PER_PAGE : 1;
  if (evoPickPage >= pages) evoPickPage = 0;
  for (uint8_t i = 0; i < EVO_PICK_PER_PAGE; i++) {
    uint8_t index = evoPickPage * EVO_PICK_PER_PAGE + i;
    if (index >= count) break;
    const DexEntry &entry = DEX_TBL[options[index]];
    int x, y, w, h;
    evoPickRowRect(i, &x, &y, &w, &h);
    uiBoxDraw(x, y, w, h, 18, entry.accent);
    const uint16_t color = entry.accent;
    const int luminance = ((color >> 11) & 31) * 24 +
                          ((color >> 5) & 63) * 24 + (color & 31) * 8;
    const uint16_t text = luminance > 1400 ? UI_INK : UI_WHITE;
    gfx->setTextColor(text);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(entry.name) * 6, y + (h - 16) / 2);
    gfx->print(entry.name);
    if (!pet.isRegistered(options[index])) gfx->fillCircle(x + 22, y + h / 2, 6, text);
  }
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(T(S_BACK)) * 6, 406);
  gfx->print(T(S_BACK));
  uiChrome();
  gfx->flush();
}

bool evoPickRowRect(uint8_t row, int *x, int *y, int *w, int *h) {
  if (row >= EVO_PICK_PER_PAGE) return false;
  const int rowY = EVO_PICK_Y(row);
  const int half = uiSafeHalfWidthFor(rowY, rowY + EVO_PICK_ROW_H) - 6;
  if (x) *x = CX - half;
  if (y) *y = rowY;
  if (w) *w = half * 2;
  if (h) *h = EVO_PICK_ROW_H;
  return true;
}

void evoPickTap(int16_t x, int16_t y) {
  int16_t options[EVO_BRANCH_MAX];
  uint8_t count = pet.evoOptions(pet.speciesId, options);
  for (uint8_t i = 0; i < EVO_PICK_PER_PAGE; i++) {
    uint8_t index = evoPickPage * EVO_PICK_PER_PAGE + i;
    if (index >= count) break;
    int rowX, rowY, rowW, rowH;
    evoPickRowRect(i, &rowX, &rowY, &rowW, &rowH);
    if (x < rowX || x > rowX + rowW || y < rowY || y > rowY + rowH) continue;
    const int16_t oldSpecies = pet.speciesId;
    if (pet.evolveTo(options[index])) {
      evoPickOpen = false;
      evoPmd.load(oldSpecies, pet.shiny);
      sfxPlay(SFX_TAP);
    } else {
      sfxPlay(SFX_DENY);
    }
    return;
  }
  evoPickOpen = false;
  sfxPlay(SFX_TAP);
}

// ---------- battle ----------

// Draws a battle backdrop scaled 2x. Emitted as runs of identical indices
// rather than a write per pixel: this is flat pixel art with long horizontal
// runs, and 240x112 at 2x would otherwise be 26,880 fillRect calls a frame.
// The round bezel crops the overhang physically, so nothing is clipped here.
// The full-height battle draws its backdrop at 3x (720 wide, so the sides crop)
// and places it in the scene's height: a little sky above it, more ground below,
// because your creature stands nearer the viewer than the foe.
// ANDROID FORK: at 4x from the top of the canvas. At 3x, centred, the strip
// above the art was its top row's colour continued: a flat band of treeline
// green or cave brown, never sky, since the art is cropped scenery.
#define BTL_TALL_SC 4
static int gBtlQx = 0;   // this frame's shake (btlQuake); 0 on the board
int btlBackTop() { return uiCanvasTop(); }
// The colour covering most of one row of a backdrop.
static uint16_t backRowColor(const BackScene &b, int r) {
  uint8_t cnt[256] = {0};
  const uint8_t *row = b.idx + (uint32_t)r * b.w;
  uint8_t best = row[0];
  for (int c = 0; c < b.w; c++)
    if (++cnt[row[c]] > cnt[best]) best = row[c];
  return b.pal[best];
}

static void drawBack(const BackScene &b, int y0, int SC, int dx = 0) {
  int x0 = CX - (b.w * SC) / 2 + dx;   // ANDROID FORK: dx, the phone's shake
  for (int r = 0; r < b.h; r++) {
    const uint8_t *row = b.idx + (uint32_t)r * b.w;
    int c = 0;
    while (c < b.w) {
      uint8_t v = row[c];
      int run = 1;
      while (c + run < b.w && row[c + run] == v) run++;
      uint16_t col = b.pal[v];
      gfx->fillRect(x0 + c * SC, y0 + r * SC, run * SC, SC, col);
      c += run;
    }
  }
}

// Which scene: the FOE's biome, since a battle happens where it lives, and the
// same day/night split the main screen already uses.
static void drawBattleBack() {
  int16_t dex = btlFoe.dex;
  if (dex < 1 || dex > DEX_COUNT) { gfx->fillCircle(CX, CY, 231, UI_BG_DAY); return; }
  uint8_t bi = speciesBiome(dex);
  if (bi >= BACK_BIOMES) bi = (bi == BIOME_GRAVEYARD) ? BIOME_FOREST : BIOME_MEADOW;
  bool night = sceneNight();
  const BackScene &b = BACKS[bi][night ? 1 : 0];
  if (!uiBattleTall()) { drawBack(b, 30, 2); return; }
  // Full height: the art at 3x, with its top row's colour continued as sky
  // above it and its bottom row's as ground below, down to the lower band.
  // One flat colour each -- stretching a row turns a star into a line.
  const int y0 = btlBackTop();
  const int y1 = y0 + b.h * BTL_TALL_SC;
  gfx->fillRect(0, y1, 466, btlLayout().sceneBot - y1, backRowColor(b, b.h - 1));
  drawBack(b, y0, BTL_TALL_SC, gBtlQx);
}

// Streams a side's sprite if it is not already the one loaded. Called whenever
// a creature steps in, never per frame.
static uint8_t btlPmdForm[2] = { 0, 0 };   // ANDROID FORK (12f): the form loaded; 0 on the board
static void btlSyncSprite(uint8_t who, const Combatant &c) {
  int16_t key = c.dex * (c.shiny ? -1 : 1);
  if (btlPmdDex[who] == key && btlPmdForm[who] == c.form && btlPmd[who].loaded) return;
  btlPmd[who].unload();
  btlPmdDex[who] = 0;
  btlPmdForm[who] = c.form;
  if (c.dex < 1 || c.dex > DEX_COUNT) return;
  // ANDROID FORK (12f): a fusion or a transformed Mega in its own sprite, and
  // its species' when the form is not packed.
  if (c.form && btlPmd[who].loadForm(c.dex, FORM_TBL[c.form].sub, c.shiny)) { btlPmdDex[who] = key; return; }
  if (btlPmd[who].load(c.dex, c.shiny)) btlPmdDex[who] = key;   // NOT (uint8_t): Hoenn runs past 255
}

static void btlFreeSprites() {
  for (int i = 0; i < 2; i++) { btlPmd[i].unload(); btlPmdDex[i] = 0; btlPmdForm[i] = 0; }
}

// --- ANDROID FORK: the gym battle, played back (phone only) -----------------
//
// A turn resolves in ONE call (btlResolve), so everything the screen reads is
// already the end of the turn. The board shows that at once -- both creatures
// lunge together, both flinch together, both bars drain together -- and then
// pages of text about a turn already over, a tap a line. The winning blow was
// never seen at all: the win screen replaced the fight on the same call.
//
// The phone plays the turn back instead, as the adventure's fight does (12g).
// Every line the battle says is tagged with an EVENT: what one action did,
// with the state it left behind (btlNarrate's BtlEvScope), or, for a line said
// anywhere else, a plain caption with the state at the moment it was said.
// The screen shows one event at a time: its lines together as a caption, the
// actor lunging, the hit landing about 0.3 s in (the target flinches, the bars
// start to drain, the sound plays), a knocked-out creature sinking away. Then
// the next event starts by itself. A tap finishes the event on screen. The
// fight's last line (a loss, a run, a catch) waits for a tap, as before; a
// gym win plays its winning turn and THEN shows the badge.
//
// The board never tags anything: every hook below answers "not mine" there,
// and its tap-a-line queue runs unchanged.
enum : uint8_t { BEV_SAY, BEV_ACT, BEV_CHIP };
struct BtlEv {
  uint8_t ser = 0, kind = BEV_SAY;
  int8_t actor = -1, hurt = -1;    // 0 your side, 1 the foe's
  uint16_t hp[2] = { 0, 0 };       // the state it leaves
  uint8_t ail[2] = { 0, 0 };
  bool sfx = false;                // its sound is log's (btlSfxFor), played at the hit
  TurnLog log;
};
static BtlEv btlLineEv[BTL_MSG_MAX];   // beside btlMsg, line for line
static BtlEv btlEvOpenE;
static bool btlEvOpen = false;
static uint8_t btlEvSer = 0;
static uint32_t btlEvFrom = 0;         // when the event at the head started
static bool btlEvHitDone = false;      // and whether its state has landed
static bool btlWinDue = false;         // a gym win, shown once the turn has played
static bool btlEndDue = false;         // the end's music and fanfare, likewise
static uint16_t btlShowHp[2] = { 0, 0 };   // what the plates and sprites show
static uint8_t btlShowAil[2] = { 0, 0 };
static uint32_t btlKoAt[2] = { 0, 0 };     // when a knocked-out creature starts to sink
#define BTL_EV_HIT_MS 300
static float easeToward(float cur, float target, uint32_t dt, float tau);
#define BTL_KO_DELAY_MS 600              // the bar drains first
static void btlDoSwap();
static void btlSfxFor(const TurnLog &lg);
static void btlGhostBar(int x, int y, int w, const Combatant &c, uint8_t who);

static bool btlPlayOn() { return uiPolishOn() && uiBattleTall(); }

static void btlEvSnap(BtlEv &e) {
  e.hp[0] = btlYou.hp; e.hp[1] = btlFoe.hp;
  e.ail[0] = btlYou.ailment; e.ail[1] = btlFoe.ailment;
}

// btlSay(): line i is part of the open event, or a caption of its own.
static void btlEvTag(uint8_t i) {
  if (!btlPlayOn() || i >= BTL_MSG_MAX) return;
  if (btlEvOpen) {
    btlLineEv[i] = btlEvOpenE;
  } else {
    BtlEv e;
    e.ser = ++btlEvSer;
    btlEvSnap(e);
    btlLineEv[i] = e;
  }
  if (i == 0) { btlEvFrom = millis(); btlEvHitDone = false; }   // nothing was playing
}

// One action as one event: opened before btlNarrate says anything, its state
// taken then (battleAct has already run), closed when btlNarrate returns.
struct BtlEvScope {
  bool on = false;
  BtlEvScope(const Combatant &actor, const Combatant &target, const TurnLog &lg) {
    if (!btlPlayOn()) return;
    on = true;
    BtlEv &e = btlEvOpenE;
    e = BtlEv();
    e.ser = ++btlEvSer;
    e.log = lg;
    const int8_t a = &actor == &btlFoe ? 1 : 0, t = &target == &btlFoe ? 1 : 0;
    e.kind = (&actor == &target) ? BEV_CHIP : BEV_ACT;
    e.actor = a;
    e.hurt = lg.hurtSelf ? a : t;
    e.sfx = true;
    btlEvSnap(e);
    btlEvOpen = true;
  }
  ~BtlEvScope() { if (on) btlEvOpen = false; }
  bool keepsSfx() const { return on; }   // played at the hit instead
};

// The end of a fight waits for the turn that ended it.
static bool btlEvDeferEnd() {
  if (!btlPlayOn() || !btlMsgCount) return false;
  btlEndDue = true;
  return true;
}
static bool btlEvDeferWin() {
  if (!btlPlayOn() || !btlMsgCount) return false;
  btlWinDue = true;
  return true;
}

static uint8_t btlEvLines() {   // lines in the head event
  uint8_t n = 1;
  while (n < btlMsgCount && btlLineEv[n].ser == btlLineEv[0].ser) n++;
  return n;
}

// When an event's state lands, and when the next starts (ms).
static void btlEvTiming(const BtlEv &e, uint32_t *hit, uint32_t *dur) {
  const uint8_t extra = btlEvLines() - 1;
  if (e.kind == BEV_SAY) { *hit = 0; *dur = 1100; }
  else if (e.kind == BEV_CHIP) { *hit = 150; *dur = 900; }
  else if (!e.log.move || e.log.charged) { *hit = BTL_EV_HIT_MS; *dur = 1000; }
  else { *hit = BTL_EV_HIT_MS; *dur = 1200; }
  *dur += extra * 350;   // time to read what else it says
  // a creature this event knocks out sinks away before the next one starts
  for (int i = 0; i < 2; i++)
    if (e.hp[i] == 0 && (btlEvHitDone ? btlKoAt[i] != 0 : btlShowHp[i] > 0)) {
      const uint32_t end = *hit + BTL_KO_DELAY_MS + BTL_FAINT_MS + 200;
      if (*dur < end) *dur = end;
    }
}

static void btlEvApply(const BtlEv &e, bool sound) {
  for (int i = 0; i < 2; i++) {
    if (e.hp[i] == 0 && btlShowHp[i] > 0) btlKoAt[i] = btlEvFrom + (e.kind == BEV_SAY ? 0 : BTL_EV_HIT_MS) + BTL_KO_DELAY_MS;
    btlShowHp[i] = e.hp[i];
    btlShowAil[i] = e.ail[i];
  }
  if (sound && e.sfx) btlSfxFor(e.log);
}

// The fight's last line waits for a tap: there is nothing after it to go to.
static bool btlEvHolds() {
  return btlOver && !btlWinDue && btlEvLines() == btlMsgCount;
}

static void btlEvPop() {
  const uint8_t n = btlEvLines();
  for (uint8_t i = n; i < btlMsgCount; i++) {
    memcpy(btlMsg[i - n], btlMsg[i], sizeof(btlMsg[0]));
    btlLineEv[i - n] = btlLineEv[i];
  }
  btlMsgCount -= n;
  btlEvHitDone = false;
}

// Nothing left to play: the replacement steps in, the badge is shown, and the
// screen shows the fight as it really is.
static void btlPlayDrained(uint32_t now) {
  if (btlEndDue) {
    btlEndDue = false;
    audioMusic(btlWon ? MUS_VICTORY : MUS_NONE);
    if (btlWon) sfxPlay(SFX_VICTORY);
  }
  if (btlWinDue) { btlWinDue = false; btlWinUntil = deadlineIn(60000); }
}

void btlPlayTick() {
  if (!btlPlayOn() || !battleOpen) return;
  const uint32_t now = millis();
  for (int guard = 0; guard < BTL_MSG_MAX + 4; guard++) {
    for (int i = 0; i < 2; i++) {   // alive for real: never sinking
      const Combatant &c = i ? btlFoe : btlYou;
      if (!c.fainted()) btlKoAt[i] = 0;
    }
    if (!btlMsgCount) {
      if (btlSwapWho >= 0) { btlDoSwap(); if (btlMsgCount) btlEvFrom = now; continue; }
      btlPlayDrained(now);
      btlShowHp[0] = btlYou.hp; btlShowHp[1] = btlFoe.hp;
      btlShowAil[0] = btlYou.ailment; btlShowAil[1] = btlFoe.ailment;
      return;
    }
    const BtlEv &e = btlLineEv[0];
    uint32_t hit, dur;
    btlEvTiming(e, &hit, &dur);
    const uint32_t el = now - btlEvFrom;
    if (!btlEvHitDone && el >= hit) { btlEvApply(e, true); btlEvHitDone = true; }
    if (el < dur || btlEvHolds()) return;
    const uint32_t next = btlEvFrom + dur;
    btlEvPop();
    btlEvFrom = next;
  }
}

// A tap while a turn plays finishes the event on screen. The last line of a
// finished fight, and the menus, are the board's own taps.
static bool btlPlayTap() {
  if (!btlPlayOn() || btlWinUntil || !btlMsgCount) return false;
  if (btlEvHolds()) {
    if (!btlEvHitDone) { btlEvApply(btlLineEv[0], true); btlEvHitDone = true; }
    btlMsgCount = 1;   // the board's tap below takes the last line and leaves
    return false;
  }
  if (!btlEvHitDone) btlEvApply(btlLineEv[0], true);
  btlEvPop();
  btlEvFrom = millis();
  btlPlayTick();
  return true;
}

// A fight starts: both creatures step in, and nothing is left over from the last.
static void btlPlayStart() {
  if (!btlPlayOn()) return;
  btlEvOpen = btlWinDue = btlEndDue = false;
  btlKoAt[0] = btlKoAt[1] = 0;
  btlShowHp[0] = btlYou.hp; btlShowHp[1] = btlFoe.hp;
  btlShowAil[0] = btlYou.ailment; btlShowAil[1] = btlFoe.ailment;
  btlEnterUntil[1] = deadlineIn(BTL_ENTER_MS * 8 / 5);   // the foe first, then you
  btlEnterUntil[0] = deadlineIn(BTL_ENTER_MS * 12 / 5);
}

// The HP the bars ease toward (uiBtlEaseSmooth).
uint16_t btlShowHpOf(uint8_t who) {
  if (!btlPlayOn() || !btlMsgCount) return who ? btlFoe.hp : btlYou.hp;
  return btlShowHp[who & 1];
}
// --- end ANDROID FORK --------------------------------------------------------

static void btlSay(const char *fmt, ...) {
  if (btlMsgCount >= (uiPolishOn() ? BTL_MSG_MAX : 6)) return;   // ANDROID FORK: the phone's turn is longer
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(btlMsg[btlMsgCount], sizeof(btlMsg[0]), fmt, ap);
  va_end(ap);
  btlEvTag(btlMsgCount);   // ANDROID FORK: what the line shows; nothing on the board
  btlMsgCount++;
}

// Turns a TurnLog into narration. Everything here was already decided by the
// engine -- nothing is recomputed, so the text can never disagree with the maths.
// Picks the cue for an action from the TurnLog, so the sound can never
// disagree with what actually happened.
static void btlSfxFor(const TurnLog &lg) {
  if (lg.targetFainted) { sfxPlay(SFX_FAINT); return; }
  if (lg.inflicted) { sfxPlay(SFX_STATUS); return; }
  if (lg.damage && lg.effPct > 100) { sfxPlay(SFX_SUPER); return; }
  if (lg.damage) {
    sfxPlay(lg.move && MOVE_TBL[lg.move].cat == MC_SPEC ? SFX_BEAM : SFX_HIT);
    return;
  }
  if (lg.move && MOVE_TBL[lg.move].cat == MC_STATUS && !lg.missed) sfxPlay(SFX_STATUS);
}

static void btlNarrate(const Combatant &actor, const Combatant &target, const TurnLog &lg) {
  if (lg.skipped) return;
  BtlEvScope ev(actor, target, lg);   // ANDROID FORK: the phone plays this back as one event
  if (!ev.keepsSfx()) btlSfxFor(lg);
  if (lg.hurtSelf) { btlSay(T(S_BTL_HURTSELF)); return; }
  if (lg.charged) { btlSay(T(S_BTL_USED), actor.name, moveName(lg.move)); return; }
  if (lg.move) btlSay(T(S_BTL_USED), actor.name, moveName(lg.move));
  if (lg.missed) { btlSay(T(S_BTL_MISS), actor.name); return; }
  if (lg.immune) { btlSay(T(S_BTL_IMMUNE)); return; }
  if (lg.crit) btlSay(T(S_BTL_CRIT));
  if (lg.damage && lg.effPct > 100) btlSay(T(S_BTL_SUPER));
  else if (lg.damage && lg.effPct < 100) btlSay(T(S_BTL_WEAK));
  if (lg.inflicted) {
    static const StrId AIL_STR[] = { S_AIL_PARA, S_AIL_PARA, S_AIL_BURN, S_AIL_POISON,
                                     S_AIL_SLEEP, S_AIL_FREEZE, S_AIL_CONFUSE };
    if (lg.inflicted < 7) btlSay(T(S_BTL_STATUS), target.name, T(AIL_STR[lg.inflicted]));
  }
  if (lg.targetFainted) btlSay(T(S_BTL_FAINT), target.name);
}

// Builds one opponent through Pet, so it gets the same stat formula and the
// same learnset-driven moveset the player's creatures do.
static void foeFromSpecies(Combatant &c, int16_t dex, uint8_t lvl, uint8_t iv) {
  Pet foe;
  foe.dbgHatchAs(dex, false);
  foe.ivAtk = foe.ivDef = foe.ivSpe = foe.ivHp = iv;
  foe.ageMinutes = (uint32_t)(lvl ? lvl - 1 : 0) * MINUTES_PER_LEVEL;
  foe.relearnFromLevel();
  combatantFromPet(c, foe);
}

// Your side: the live pet first, then the banked party.
//
// Both ladders cap your LEVEL to the leader's best, so a gym is always fought
// on its own terms and grinding is never the answer -- the type chart, the
// movesets and the choices are. Hard additionally caps your team SIZE to the
// leader's, so Brock is two-on-two. The caps are applied while BUILDING the
// combatants, so nothing is ever written back to the stored creature, exactly
// like ailments.
// ANDROID FORK (12f): `forms` brings each creature's kept form (fork_adv.h,
// forkSquadForm()); false for a LAN squad, which must go out as plain species.
static void buildSquad(uint8_t maxLvl, uint8_t maxCount, uint16_t mask, bool forms = true) {
  btlSquadN = 0;
  btlSquadAt = 0;
  btlPetIn = false;
  btlFormUsed = btlFormArmed = false;
  if (maxCount > TRAINER_TEAM_MAX) maxCount = TRAINER_TEAM_MAX;
  // ANDROID FORK: not while it is out on an expedition (fork.h section 8).
  if (!pet.isEgg() && !forkAway(pet) && btlSquadN < maxCount && (mask & 1)) {
    combatantFromPet(btlSquad[btlSquadN++], pet, maxLvl);
    forkSickBattle(pet, btlSquad[btlSquadN - 1]);   // ANDROID FORK: weaker while sick
    if (forms) forkSquadForm(btlSquad[btlSquadN - 1], forkCreatureKey(pet));   // ANDROID FORK (12f)
    btlPetIn = true;      // the training reward goes to whoever fought for it
  }
  for (int i = 0; i < PARTY_SLOTS && btlSquadN < maxCount; i++) {
    if (party.slots[i].empty() || !(mask & (1 << (i + 1)))) continue;
    PartyMon m = party.slots[i];
    if (maxLvl && m.level > maxLvl) m.level = maxLvl;
    combatantFromParty(btlSquad[btlSquadN++], m);
    if (forms) forkSquadForm(btlSquad[btlSquadN - 1], monKey(m));   // ANDROID FORK (12f)
  }
  if (btlSquadN) btlYou = btlSquad[0];
}

// How many you may bring: the leader's own count in hard mode, six otherwise.
// PICK_TRAINERS, not TRAINERS -- this answers for the fight being set up, so it
// must read the region the picker was opened for.
uint8_t squadCap(uint8_t idx, bool hard) {
  if (idx >= TRAINER_COUNT) return TRAINER_TEAM_MAX;   // PICK_LAN: uncapped six
  return hard ? PICK_TRAINERS[idx].count : TRAINER_TEAM_MAX;
}

// A fight against another device. The squads are already exchanged; the host
// owns resolution and the guest renders what it is sent.
void startLinkBattle() {
  if (!lan.mineN || !lan.theirsN) return;
  // Rebuilt from lan.mine, NOT from squadMask. What we fight with has to be
  // exactly what the peer was told we have -- rebuilding from the party would
  // silently diverge if anything changed between offering and starting.
  btlSquadN = 0;
  btlSquadAt = 0;
  for (uint8_t i = 0; i < lan.mineN && i < TRAINER_TEAM_MAX; i++)
    linkMonTo(btlSquad[btlSquadN++], lan.mine[i]);
  if (!btlSquadN) return;
  btlYou = btlSquad[0];
  btlLink = true;
  btlLinkHost = lan.isHost;
  btlWild = false;
  btlTrainer = -1;
  btlHard = false;
  btlFoeAt = 0;
  btlFoeSquadN = 0;
  for (uint8_t i = 0; i < lan.theirsN && i < TRAINER_TEAM_MAX; i++)
    linkMonTo(btlFoeSquad[btlFoeSquadN++], lan.theirs[i]);
  btlFoe = btlFoeSquad[0];
  btlMyAct = 0;
  btlMsgCount = 0;
  btlOver = false;
  btlWon = false;
  btlMenu = 0;
  btlWinUntil = 0;
  btlWinItem = ITEM_NONE;
  btlSwapWho = -1;
  btlFaintUntil[0] = btlFaintUntil[1] = 0;
  btlEnterUntil[0] = btlEnterUntil[1] = 0;
  btlHpShown[0] = btlYou.maxHp;
  btlHpShown[1] = btlFoe.maxHp;
  btlSyncSprite(0, btlYou);
  btlSyncSprite(1, btlFoe);
  audioMusic(MUS_BATTLE);
  btlPlayStart();   // ANDROID FORK: both step in; nothing on the board
  battleOpen = true;
}

void startTrainerBattle(uint8_t idx, bool hard) {
  if (idx >= TRAINER_COUNT || pet.isEgg() || pet.ceremony != CER_NONE) return;
  uint8_t region = gymRegion % GYM_REGIONS;
  const Trainer &tr = TRAINER_SETS[region].list[idx];
  uint8_t top = 0;
  for (int k = 0; k < tr.count; k++)
    if (tr.team[k].level > top) top = tr.team[k].level;
  // BOTH ladders cap your level to the leader's best. Without it a L73 team
  // walks every trainer at 100% and the type chart never matters. Hard adds the
  // size cap on top, plus a smarter AI and better opposing IVs.
  buildSquad(top, hard ? tr.count : TRAINER_TEAM_MAX, squadMask);
  if (!btlSquadN) return;
  btlTrainer = (int8_t)idx;
  btlRegion = region;
  btlHard = hard;
  btlWild = false;
  btlFoeAt = 0;
  foeFromSpecies(btlFoe, tr.team[0].dex, tr.team[0].level, hard ? HARD_IV : EASY_IV);
  btlMsgCount = 0;
  btlOver = false;
  btlWon = false;
  btlMenu = 0;
  btlWinUntil = 0;
  btlWinItem = ITEM_NONE;
  btlSwapWho = -1;
  btlFaintUntil[0] = btlFaintUntil[1] = 0;
  btlEnterUntil[0] = btlEnterUntil[1] = 0;
  btlHpShown[0] = btlYou.maxHp;
  btlHpShown[1] = btlFoe.maxHp;
  btlSyncSprite(0, btlYou);
  btlSyncSprite(1, btlFoe);
  audioMusic(MUS_BATTLE);
  btlPlayStart();   // ANDROID FORK: both step in; nothing on the board
  audioCry(btlFoe.dex);
  btlLungeUntil[0] = btlLungeUntil[1] = 0;
  btlHitUntil[0] = btlHitUntil[1] = 0;
  battleOpen = true;
}

void startBattle(int16_t dex, uint8_t lvl) {
  if (pet.isEgg() || pet.ceremony != CER_NONE) return;
  if (dex < 1 || dex > DEX_COUNT) return;
  buildSquad(0, TRAINER_TEAM_MAX, 0xFFFF);
  if (!btlSquadN) return;
  // The opponent is built through Pet so it gets the same stat formula and the
  // same learnset-driven moveset the player's creature does -- no special-cased
  // "enemy" maths that could quietly diverge.
  Pet foe;
  foe.dbgHatchAs(dex, false);
  foe.ivAtk = foe.ivDef = foe.ivSpe = foe.ivHp = 20;
  foe.ageMinutes = (uint32_t)(lvl ? lvl - 1 : 0) * MINUTES_PER_LEVEL;
  foe.relearnFromLevel();
  combatantFromPet(btlFoe, foe);
  btlWild = false;
  // Not a leader, not hard, not a link: without these a debug fight after a gym
  // fight kept that leader's index, and winning it awarded their badge.
  btlTrainer = -1;
  btlHard = false;
  btlLink = false;
  btlMsgCount = 0;
  btlOver = false;
  btlWon = false;
  btlMenu = 0;
  btlWinUntil = 0;
  btlWinItem = ITEM_NONE;
  btlSwapWho = -1;
  btlFaintUntil[0] = btlFaintUntil[1] = 0;
  btlEnterUntil[0] = btlEnterUntil[1] = 0;
  btlHpShown[0] = btlYou.maxHp;
  btlHpShown[1] = btlFoe.maxHp;
  btlSyncSprite(0, btlYou);
  btlSyncSprite(1, btlFoe);
  audioMusic(MUS_BATTLE);
  btlPlayStart();   // ANDROID FORK: both step in; nothing on the board
  audioCry(btlFoe.dex);
  btlLungeUntil[0] = btlLungeUntil[1] = 0;
  btlHitUntil[0] = btlHitUntil[1] = 0;
  battleOpen = true;
}

// The guest's whole turn: copy in what the host resolved and play the same
// animations the host is playing. It runs no battle logic at all -- that is the
// entire point of one side being authoritative (see link.h).
static void btlApplyResult() {
  if (lan.resultN < sizeof(LinkResult)) { lan.resultNew = false; return; }
  LinkResult r;
  memcpy(&r, lan.result, sizeof(r));
  lan.resultNew = false;

  // The wire says "host"/"guest"; here we are always the guest, so their fields
  // are the foe's and ours are ours.
  if (r.guestIdx < btlSquadN && r.guestIdx != btlSquadAt) {
    btlSquad[btlSquadAt] = btlYou;
    btlSquadAt = r.guestIdx;
    btlYou = btlSquad[btlSquadAt];
    btlSyncSprite(0, btlYou);
    btlLungeUntil[0] = btlHitUntil[0] = btlFaintUntil[0] = 0;
    btlEnterUntil[0] = deadlineIn(BTL_ENTER_MS);
  }
  if (r.hostIdx != btlFoeAt && r.hostIdx < lan.theirsN) {
    btlFoeAt = r.hostIdx;
    linkMonTo(btlFoe, lan.theirs[btlFoeAt]);
    btlHpShown[1] = btlFoe.maxHp;
    btlSyncSprite(1, btlFoe);
    btlLungeUntil[1] = btlHitUntil[1] = btlFaintUntil[1] = 0;
    btlEnterUntil[1] = deadlineIn(BTL_ENTER_MS);
  }
  btlYou.hp = r.guestHp > btlYou.maxHp ? btlYou.maxHp : r.guestHp;
  btlFoe.hp = r.hostHp > btlFoe.maxHp ? btlFoe.maxHp : r.hostHp;
  btlYou.ailment = r.guestAil;
  btlFoe.ailment = r.hostAil;

  btlMsgCount = 0;
  if (r.hostMove) btlSay(T(S_BTL_USED), btlFoe.name, moveName(r.hostMove));
  if (r.guestMove) btlSay(T(S_BTL_USED), btlYou.name, moveName(r.guestMove));
  if (r.guestDmg) { btlHitUntil[0] = deadlineIn(BTL_HIT_MS); sfxPlay(SFX_HIT); }
  if (r.hostDmg) { btlHitUntil[1] = deadlineIn(BTL_HIT_MS); sfxPlay(SFX_HIT); }
  if (btlYou.fainted()) {
    btlFaintUntil[0] = deadlineIn(BTL_FAINT_MS);
    btlSay(T(S_BTL_FAINT), btlYou.name);
  }
  if (btlFoe.fainted()) {
    btlFaintUntil[1] = deadlineIn(BTL_FAINT_MS);
    btlSay(T(S_BTL_FAINT), btlFoe.name);
  }
}

// Radio packets land on another task, so the guest picks them up here, once a
// frame, rather than rendering from inside an interrupt.
static void btlLinkPoll() {
  if (!btlLink) return;

  // A peer that stopped answering. Ending the fight is the only honest thing to
  // do -- there is no result coming, and pretending otherwise is the hang this
  // whole layer exists to remove.
  if (!lan.live() && !btlOver) {
    btlOver = true;
    btlWon = false;
    audioMusic(MUS_NONE);
    btlMsgCount = 0;
    btlSay("%s", T(S_LAN_GONE));
    return;
  }

  if (btlLinkHost) {
    // Our own action was latched when it was tapped; theirs arrives whenever
    // the radio manages it. Whichever is second sets the turn going.
    if (btlMyAct && lan.hasPeerAct() && !btlOver && !btlMsgCount &&
        btlSwapWho < 0) {
      uint8_t act = btlMyAct;
      btlMyAct = 0;
      if (LINK_ACT_IS_SWITCH(act)) btlSwitchTo(LINK_ACT_SLOT(act));
      else btlResolve(btlYou.moves[LINK_ACT_SLOT(act) % MOVE_SLOTS]);
    }
    return;
  }

  if (lan.resultNew) btlApplyResult();
  if (lan.state == LINK_DONE && !btlOver) {
    btlOver = true;
    btlWon = lan.youWon;
    audioMusic(btlWon ? MUS_VICTORY : MUS_NONE);
    if (btlWon) sfxPlay(SFX_VICTORY);
    btlSay("%s", btlWon ? T(S_BTL_WIN) : T(S_BTL_LOSE));
  }
}

// Packs the outcome for the guest. Only the host ever calls this.
static void btlShipResult(uint8_t yourMove, uint8_t theirMove,
                          uint16_t hp0You, uint16_t hp0Foe) {
  LinkResult r = {};
  r.hostHp = btlYou.hp;   r.guestHp = btlFoe.hp;
  r.hostAil = btlYou.ailment; r.guestAil = btlFoe.ailment;
  r.hostMove = yourMove;  r.guestMove = theirMove;
  r.hostDmg = (hp0You > btlYou.hp) ? hp0You - btlYou.hp : 0;
  r.guestDmg = (hp0Foe > btlFoe.hp) ? hp0Foe - btlFoe.hp : 0;
  r.hostIdx = btlSquadAt; r.guestIdx = btlFoeAt;
  if (btlYou.fainted() || btlFoe.fainted()) r.flags |= 0x04;
  lan.sendResult((const uint8_t *)&r, (uint8_t)sizeof(r));
}

// ---------- wild battle actions ----------

// What beating a wild creature is worth. Each draw EXCLUDES every earlier one,
// so a settlement can never list the same item twice -- which would read as a
// bug rather than as luck, the same reasoning that stops rewardTraining()
// picking a stat with no headroom.
static void wildGrantDrops() {
  wildDropN = 0;
  uint8_t n = wildDropCount(btlHard, (uint8_t)random(100));
  for (uint8_t i = 0; i < n && i < 4; i++) {
    ItemKey k = bag.grantWeightedDrop((uint32_t)random(0x7fffffff), wildDrops, wildDropN);
    if (!k) break;
    wildDrops[wildDropN++] = k;
    btlSay(T(S_FOUND_ITEM), itemEntry(k).name);
  }
}

// Where a caught creature goes. It reuses the SAME slot-finding path a farewell
// uses -- party, then box, then ask -- rather than growing a second copy of it.
// CLAUDE.md's most repeated bug is a rule enforced in one path but not its
// twin, and "which slot does a creature take" is exactly that shape.
bool storeCaughtMon(const PartyMon &m);
static bool wildStoreCaught() { return storeCaughtMon(wildToPartyMon()); }
// ANDROID FORK: split out so the adventures' keep (fork_adv.h) banks its
// creature exactly as a wild capture is banked -- one rule, one function.
bool storeCaughtMon(const PartyMon &m) {
  // NOT registered as raised here: switchTo() does that when the creature
  // actually becomes active. Once durable storage succeeds, noteCaught() records
  // it in the CAUGHT Pokedex (and CAUGHT SHINY if shiny).
  if (!party.writable()) return false;
  bool stored = false;
  if (party.firstFree() >= 0) stored = party.add(m);
  else if (party.boxFirstFree() >= 0) stored = party.boxAdd(m);
  else {
    // Both full: hand it to the chooser the endings already own.
    if (pet.endedKind != CER_NONE) return false;
    const uint32_t gen = pet.petGeneration();
    pet.setEnded(m, CER_RELEASE);
    if (pet.petGeneration() == gen) {
      pet.endedMon = PartyMon();
      pet.endedKind = CER_NONE;
      return false;
    }
    stored = true;
  }
  if (!stored) return false;
  pet.noteCaught(m.dex, m.shiny != 0);
  pet.saveNow();
  return true;
}

// The wild shiny roll and a ball's catch chance, each with the walking bonus
// (fork.h section 7), which is nothing on the board. Functions, so steps_test
// drives the same answer the encounter and the throw use.
bool wildRollShiny(uint32_t roll) {
  return wildShinyForRoll(roll, 0) || forkStepShiny(roll, pet.lastSeenEpoch);
}
uint8_t btlBallChance(uint8_t k) {   // an ItemKey; uint8_t for the emulator's proto.h
  const uint8_t c = wildCaptureChance(DEX_TBL[btlFoe.dex].rarity, btlFoe.hp,
                                      btlFoe.maxHp, btlFoe.ailment != AIL_NONE,
                                      itemEntry(k).param);
  return forkStepCatch(c, pet.lastSeenEpoch);
}

// Throwing a ball. Spends the turn either way: a free capture attempt every
// round would make weakening the target pointless.
static void btlThrowBall(ItemKey k) {
  if (!party.writable() || pet.endedKind != CER_NONE) {
    sfxPlay(SFX_DENY);
    return;
  }
  if (!bag.consume(k)) { sfxPlay(SFX_DENY); return; }
  btlMenu = 0;
  btlSay(T(S_THREW), itemEntry(k).name);
  uint8_t chance = btlBallChance(k);
  if (random(100) < chance) {
    if (!wildStoreCaught()) {
      Serial.println("save: capture storage failed; encounter retained");
      sfxPlay(SFX_DENY);
      btlSay("%s", T(S_ITEM_NOUSE));
      return;
    }
    wildCaught = true;
    btlOver = true;
    btlWon = true;
    audioMusic(MUS_VICTORY);
    sfxPlay(SFX_VICTORY);
    btlSay(T(S_CAUGHT), btlFoe.name);
    wildGrantDrops();
    return;
  }
  sfxPlay(SFX_DENY);
  btlSay("%s", T(S_BROKE_FREE));
  btlResolve(0);   // move 0 = no attack, so only the foe acts
}

// A potion or a full heal, on whichever creature is out. It works on the
// Combatant, so like every ailment it is battle-only and is never written back.
static void btlUseItem(ItemKey k) {
  const ItemEntry &e = itemEntry(k);
  bool useful = (e.category == IC_HEAL) ? btlYou.hp < btlYou.maxHp
              : (e.category == IC_CURE) ? btlYou.ailment != AIL_NONE
              : false;
  if (!useful) { sfxPlay(SFX_DENY); btlSay("%s", T(S_ITEM_NOUSE)); btlMenu = 0; return; }
  if (!bag.consume(k)) { sfxPlay(SFX_DENY); return; }
  if (e.category == IC_HEAL) {
    uint32_t hp = (uint32_t)btlYou.hp + (uint16_t)e.param;
    btlYou.hp = hp > btlYou.maxHp ? btlYou.maxHp : (uint16_t)hp;
  } else {
    btlYou.ailment = AIL_NONE;
    btlYou.ailTurns = 0;
    btlYou.confuseTurns = 0;
  }
  btlMenu = 0;
  sfxPlay(SFX_TAP);
  btlSay(T(S_ITEM_USED), e.name);
  btlResolve(0);   // using an item costs the turn, as it does in the real games
}

// ANDROID FORK (12f): the creature out becomes its kept Mega or G-Max for the
// rest of this fight. Called before btlResolve(), so the new stats and speed
// count from the first action of the turn. Never written back: the next fight
// rebuilds the squad from the stored creature.
static void btlTransform() {
  if (!btlCanTransform() || !forkTransform(btlYou)) return;
  btlFormUsed = true;
  btlFormArmed = false;
  btlSay(FT(FS_ADV_BECAME_FMT), btlYou.name, forkForm(btlYou.form)->label);
  btlSyncSprite(0, btlYou);
}

// One exchange: both sides act in speed order, then burn/poison chip.
static void btlResolve(uint8_t yourMove) {
  TurnLog lg;
  // Against another device the opponent's move comes off the wire, never from
  // the AI -- and the host is the only side that runs this at all.
  uint8_t foeMove;
  bool foeSwitched = false;
  if (btlLink) {
    // Off the wire, never from the AI. A switch is carried in the same message
    // as a move, and like our own switch it costs the turn: they change, we act.
    uint8_t act = lan.pendingAct;
    if (LINK_ACT_IS_SWITCH(act)) {
      uint8_t to = LINK_ACT_SLOT(act);
      if (to < btlFoeSquadN && to != btlFoeAt && !btlFoeSquad[to].fainted()) {
        btlFoeSquad[btlFoeAt] = btlFoe;     // remember how battered it was
        btlFoeAt = to;
        btlFoe = btlFoeSquad[to];
        btlHpShown[1] = btlFoe.hp;
        btlSyncSprite(1, btlFoe);
        btlLungeUntil[1] = btlHitUntil[1] = btlFaintUntil[1] = 0;
        btlEnterUntil[1] = deadlineIn(BTL_ENTER_MS);
        btlSay(T(S_BTL_SENDS), lan.peerName, btlFoe.name);
        foeSwitched = true;
      }
      foeMove = 0;
    } else {
      foeMove = btlFoe.moves[LINK_ACT_SLOT(act) % MOVE_SLOTS];
    }
    lan.pendingAct = 0;
  } else {
    foeMove = aiChooseMove(btlFoe, btlYou, btlHard);
    // A wild creature can leave. It spends its ACTION doing so rather than
    // fleeing and attacking in the same turn, so the fight simply ends -- with
    // no drops, which is what makes weakening it worth doing before it goes.
    if (btlWild && random(100) < wildFoeEscapeChance(btlFoe.hp, btlFoe.maxHp)) {
      btlOver = true;
      btlWon = false;
      audioMusic(MUS_NONE);
      btlSay(T(S_WILD_FLED), btlFoe.name);
      return;
    }
  }
  (void)foeSwitched;

  bool youFirst = battleMovesFirst(btlYou, yourMove, btlFoe, foeMove);
  Combatant *a = youFirst ? &btlYou : &btlFoe;
  Combatant *b = youFirst ? &btlFoe : &btlYou;
  uint8_t ma = youFirst ? yourMove : foeMove;
  uint8_t mb = youFirst ? foeMove : yourMove;

  uint16_t hp0You = btlYou.hp, hp0Foe = btlFoe.hp;
  battleAct(*a, *b, ma, lg);
  btlNarrate(*a, *b, lg);
  if (lg.damage && !lg.hurtSelf) btlLungeUntil[a == &btlYou ? 0 : 1] = deadlineIn(BTL_LUNGE_MS);
  if (!b->fainted()) {
    battleAct(*b, *a, mb, lg);
    btlNarrate(*b, *a, lg);
    if (lg.damage && !lg.hurtSelf)
      btlLungeUntil[b == &btlYou ? 0 : 1] = deadlineIn(BTL_LUNGE_MS + BTL_LUNGE_MS);
  }
  // whoever actually lost health flinches, whichever side dealt it
  if (btlYou.hp < hp0You) btlHitUntil[0] = deadlineIn(BTL_HIT_MS);
  if (btlFoe.hp < hp0Foe) btlHitUntil[1] = deadlineIn(BTL_HIT_MS);
  if (btlLink && btlLinkHost) btlShipResult(yourMove, foeMove, hp0You, hp0Foe);
  if (!btlYou.fainted() && !btlFoe.fainted()) {
    battleEndTurn(btlYou, lg);
    if (lg.damage) btlNarrate(btlYou, btlYou, lg);
    battleEndTurn(btlFoe, lg);
    if (lg.damage) btlNarrate(btlFoe, btlFoe, lg);
  }
  // Someone went down. The replacement is NOT swapped in here -- that made the
  // change instant and read as a jump cut. Flag it, let the sprite drop out of
  // frame, and swap when the player dismisses the message.
  if (btlFoe.fainted() && btlLink && btlFoeAt + 1 < btlFoeSquadN) {
    btlFaintUntil[1] = deadlineIn(BTL_FAINT_MS);
    btlSwapWho = 1;
    return;
  }
  if (btlFoe.fainted() && btlTrainer >= 0 && btlFoeAt + 1 < BTL_TRAINERS[btlTrainer].count) {
    btlFaintUntil[1] = deadlineIn(BTL_FAINT_MS);
    btlSwapWho = 1;
    return;
  }
  if (btlYou.fainted() && btlSquadAt + 1 < btlSquadN) {
    btlFaintUntil[0] = deadlineIn(BTL_FAINT_MS);
    btlSwapWho = 0;
    return;
  }
  if (btlFoe.fainted() || btlYou.fainted()) {
    btlOver = true;
    btlWon = btlFoe.fainted();
    btlNewBadge = false;
    btlTrainGain = 0;
    btlWinItem = ITEM_NONE;
    if (btlWon && btlTrainer >= 0 && !pet.hasBadge(btlRegion, btlTrainer, btlHard)) {
      pet.winBadge(btlRegion, btlTrainer, btlHard);
      btlNewBadge = true;
    }
    // A badge and nothing else made the ladder a one-way checklist. A win now
    // trains the creature that fought for it -- so a leader you can already
    // beat is worth returning to. It goes to the LIVE pet only: banked members
    // are frozen at the level and training they were banked with, and battling
    // already costs the live pet energy, which is what rate-limits the grind
    // without needing a cooldown.
    if (btlWon && btlTrainer >= 0 && btlPetIn) {
      // Later leaders are worth more, and hard mode is worth roughly double.
      uint8_t amt = (btlHard ? 6 + random(5) : 3 + random(3)) + btlTrainer / 3;
      btlTrainGain = pet.rewardTraining(amt, btlTrainWhich);
    }
    if (btlWon && !btlLink && btlTrainer >= 0)
      btlWinItem = bag.grantWeightedDrop((uint32_t)random(0x7fffffff));
    if (!btlEvDeferEnd()) {   // ANDROID FORK: the phone plays these once the turn has played
      audioMusic(btlWon ? MUS_VICTORY : MUS_NONE);
      if (btlWon) sfxPlay(SFX_VICTORY);
    }
    // Tell the peer before anything else: if we stop here without sending, the
    // other device sits on a battle that will never take another turn.
    if (btlLink && btlLinkHost) lan.sendEnd(btlWon);
    if (btlLink) { btlSay("%s", btlWon ? T(S_BTL_WIN) : T(S_BTL_LOSE)); return; }
    // A wild win reports its drops as narration rather than on the win screen:
    // that screen is the badge ceremony, and it has no badge to show.
    // ANDROID FORK: a win pays coins (fork.h section 6); 0 on the board.
    if (btlWon && (btlWild || btlTrainer >= 0)) {
      btlCoinGain = forkAddCoins(forkWinCoins(btlWild, btlHard, btlTrainer));
    } else {
      btlCoinGain = 0;
    }
    if (btlWon && btlWild) {
      btlSay("%s", T(S_BTL_WIN));
      wildGrantDrops();
      if (btlCoinGain) btlSay(FT(FS_GOT_COINS), (unsigned long)btlCoinGain);
      return;
    }
    if (btlWon && btlTrainer >= 0) {
      // ANDROID FORK: on the phone the winning turn plays first (btlPlayTick).
      if (btlEvDeferWin()) return;
      btlWinUntil = deadlineIn(60000);
      return;
    }
    btlSay("%s", T(S_BTL_LOSE));
  }
}

static void btlHpBar(int x, int y, int w, const Combatant &c, uint16_t shown) {
  int fw = c.maxHp ? (w - 4) * shown / c.maxHp : 0;
  uint16_t col = (shown * 2 > c.maxHp) ? UI_BAR_OK
                 : (shown * 4 > c.maxHp) ? UI_BAR_WARN : UI_BAR_BAD;
  gfx->fillRoundRect(x, y, w, 14, 4, UI_TRACK);
  if (fw > 0) gfx->fillRoundRect(x + 2, y + 2, fw, 10, 3, col);
  gfx->drawRoundRect(x, y, w, 14, 4, UI_INK);
}

static void btlSide(int tx, int ty, int sx, int sy, const Combatant &c, uint8_t who) {
  // the scenes are busy, so the name and bar sit on their own plate rather
  // than fighting the artwork for contrast
  // On a full-height canvas the plate doubles its text and grows to match;
  // the board's numbers are the ts == 1 case, unchanged.
  const bool tall = uiBattleTall();
  const int ts = tall ? 2 : 1;
  const int pw = tall ? 270 : 158;           // plate width
  const int lab = 18 * ts;                   // the "HP" label's column
  const int row2 = tall ? 26 : 14, row3 = tall ? 48 : 28;
  int ph = (who == 0) ? 54 : 40;
  if (tall) ph = (who == 0 || c.ailment != AIL_NONE) ? 74 : 50;
  uiBoxDraw(tx - 8, ty - 8, pw, ph, 8, UI_BG_DAY);
  char l[28];
  snprintf(l, sizeof(l), "%s Lv.%u", c.name, c.level);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(ts);
  gfx->setCursor(tx, ty);
  gfx->print(l);
  gfx->setTextColor(UI_BAR_WARN);
  gfx->setCursor(tx, ty + row2);
  gfx->print("HP");
  btlHpBar(tx + lab, ty + row2 - 2, pw - 18 - lab, c, btlHpShown[who]);
  btlGhostBar(tx + lab, ty + row2 - 2, pw - 18 - lab, c, who);   // ANDROID FORK: nothing on the board
  if (who == 0) {                 // your own numbers, as the games do
    char hp[16];
    snprintf(hp, sizeof(hp), "%u/%u", btlHpShown[who], c.maxHp);
    gfx->setTextColor(UI_INK);
    gfx->setCursor(tx + pw - 18 - (int)strlen(hp) * 6 * ts, ty + row3);
    gfx->print(hp);
  }
  if (c.ailment != AIL_NONE) {   // a status is the thing you most need to see
    static const StrId AIL_STR[] = { S_AIL_PARA, S_AIL_PARA, S_AIL_BURN, S_AIL_POISON,
                                     S_AIL_SLEEP, S_AIL_FREEZE, S_AIL_CONFUSE };
    gfx->setTextColor(UI_BAR_BAD);
    gfx->setCursor(tx + lab, ty + row3);
    gfx->print(T(AIL_STR[c.ailment]));
  }
  if (btlPlayOn()) return;   // ANDROID FORK: the phone draws its creatures itself (btlPhoneMon)
  // a platform under each creature, so they stand in the scene rather than
  // floating over it
  uint32_t now = millis();
  int ox = 0, oy = 0;
  bool flash = false;
  if (deadlinePending(btlFaintUntil[who])) {  // sinks out of frame as it faints
    uint32_t left = deadlineLeft(btlFaintUntil[who]);
    oy += (int)((BTL_FAINT_MS - left) * 70 / BTL_FAINT_MS);
  } else if (c.fainted() && btlSwapWho == (int8_t)who) {
    return;                                // gone, waiting to be replaced
  }
  if (deadlinePending(btlEnterUntil[who])) {  // and the next one rises into place
    uint32_t left = deadlineLeft(btlEnterUntil[who]);
    oy += (int)(left * 70 / BTL_ENTER_MS);
  }
  if (deadlinePending(btlLungeUntil[who])) {  // lean in, then back out
    uint32_t left = deadlineLeft(btlLungeUntil[who]);
    int amt = (int)(left > BTL_LUNGE_MS / 2 ? BTL_LUNGE_MS - left : left) * 22 / (BTL_LUNGE_MS / 2);
    ox = who == 0 ? amt : -amt;            // you lunge right, the foe lunges left
    oy = who == 0 ? -amt / 2 : amt / 2;
  }
  if (deadlinePending(btlHitUntil[who])) {
    uint32_t left = deadlineLeft(btlHitUntil[who]);
    ox += ((left / 50) % 2) ? 5 : -5;      // jitter
  }

  // Real PMD playback when the sprite streamed: attack while lunging, hurt
  // while flinching, idle otherwise. `has()` guards every one, because not
  // every species ships every action -- falling through to idle, and to the
  // flat thumbnail if the sprite is missing entirely (no SD).
  if (btlPmd[who].loaded) {
    uint8_t act = PMD_IDLE;
    bool loop = true;
    uint32_t t = now;
    if (deadlinePending(btlHitUntil[who]) && btlPmd[who].has(PMD_HURT)) {
      act = PMD_HURT; loop = false; t = BTL_HIT_MS - deadlineLeft(btlHitUntil[who]);
    } else if (deadlinePending(btlLungeUntil[who]) && btlPmd[who].has(PMD_ATTACK)) {
      act = PMD_ATTACK; loop = false; t = BTL_LUNGE_MS - deadlineLeft(btlLungeUntil[who]);
    }
    gPetBoost = tall;   // the phone has room for bigger creatures
    drawPmdActM(btlPmd[who], act, sx + 24 + ox, sy + 78 + oy, t, loop, false, 4);
    gPetBoost = false;
    return;
  }
  const uint8_t *th = thumbs.get(c.dex);
  if (!th) return;
  if (deadlinePending(btlHitUntil[who])) flash = (deadlineLeft(btlHitUntil[who]) / 60) % 2 == 0;
  drawThumb(th, sx + ox, sy + oy, tall ? 4 : 3, flash);
}

// --- ANDROID FORK: the phone's fight, drawn ------------------------------------
//
// What the turn played back (btlPlayTick) looks like. The creatures are sized
// by their line, as on the pet screen, the foe smaller because it stands
// further off; they slide in from the sides when a fight starts. An attacker
// lunges at its target and lands at the hit, in its PMD attack frames when it
// has them; the one hit flashes white and shakes in its hurt frames, with a
// burst in the move's type colour where it lands (a special move fires a beam
// across first), and a super-effective hit or a critical shakes the scene. A
// miss is dodged; a status move sparkles on whoever it changes; burn and
// poison bubble up off the creature they chip. Bars keep a pale ghost of what
// a hit took, which holds a moment and then follows. A knocked-out creature
// goes dark and sinks away.

static int btlMonCx[2] = { 0, 0 }, btlMonCy[2] = { 0, 0 };   // last drawn, for the effects
static bool btlMonDrawn[2] = { false, false };              // and whether it was (btlplay_test)

// The head event, if a resolved action is on screen, and how far into it.
static const BtlEv *btlHeadAct(uint32_t now, uint32_t *el, uint32_t *hit) {
  if (!btlPlayOn() || !btlMsgCount) return nullptr;
  const BtlEv &e = btlLineEv[0];
  if (e.kind == BEV_SAY) return nullptr;
  uint32_t dur;
  btlEvTiming(e, hit, &dur);
  *el = now - btlEvFrom;
  return &e;
}

static int btlQuake(uint32_t now) {
  uint32_t el, hit;
  const BtlEv *e = btlHeadAct(now, &el, &hit);
  if (!e || e->kind != BEV_ACT || !e->log.damage || e->log.missed || e->log.immune) return 0;
  if (!(e->log.effPct > 100 || e->log.crit) || el < hit || el >= hit + 320) return 0;
  return (((el - hit) / 35) % 2 ? 1 : -1) * (int)(8 * (320 - (el - hit)) / 320);
}

static void btlPhoneMon(uint8_t who, int cx, int feet, int fitH, uint32_t now) {
  const Combatant &c = who ? btlFoe : btlYou;
  btlMonDrawn[who] = false;
  int dx = gBtlQx, dy = 0;
  uint8_t act = PMD_IDLE;
  uint32_t t = now;
  bool flash = false, dark = false;
  // steps in from its own side: the foe from the right, you from the left
  if (deadlinePending(btlEnterUntil[who])) {
    const uint32_t left = deadlineLeft(btlEnterUntil[who]);
    const int p = left > BTL_ENTER_MS ? 100 : (int)(left * 100 / BTL_ENTER_MS);
    dx += (who ? 1 : -1) * 330 * p * p / 10000;
  }
  if (btlKoAt[who] && (int32_t)(now - btlKoAt[who]) >= 0) {   // goes dark, and sinks away
    const uint32_t k = now - btlKoAt[who];
    if (k >= BTL_FAINT_MS) return;   // gone, until its replacement steps in
    dy += (int)(k * 90 / BTL_FAINT_MS);
    dark = k > BTL_FAINT_MS / 4;
  }
  uint32_t el, hit;
  if (const BtlEv *e = btlHeadAct(now, &el, &hit)) {
    const TurnLog &l = e->log;
    if (e->kind == BEV_ACT && e->actor == (int8_t)who && l.move && !l.hurtSelf && el < hit + 140) {
      const int amt = el < hit ? (int)(el * 36 / hit) : (int)((hit + 140 - el) * 36 / 140);
      dx += who ? -amt : amt;            // you lunge up and right, the foe down and left
      dy += who ? amt / 2 : -amt / 2;
      if (btlPmd[who].has(PMD_ATTACK)) { act = PMD_ATTACK; t = el; }
    }
    const bool struck = l.damage && !l.missed && !l.immune;
    if (e->hurt == (int8_t)who && struck && el >= hit && el < hit + BTL_HIT_MS) {
      const uint32_t k = el - hit;
      dx += ((k / 45) % 2 ? 1 : -1) * (int)(6 * (BTL_HIT_MS - k) / BTL_HIT_MS);
      if (btlPmd[who].has(PMD_HURT)) { act = PMD_HURT; t = k; }
      flash = k < 70;
    }
    if (e->kind == BEV_ACT && e->hurt == (int8_t)who && l.missed && el + 60 >= hit && el < hit + 240) {
      const float a = (float)(el + 60 - hit) / 300.0f * 3.14159f;   // a sidestep, and back
      dx += (who ? 1 : -1) * (int)(30 * sinf(a));
    }
  }
  btlMonDrawn[who] = true;
  PmdMon &m = btlPmd[who];
  if (m.loaded && m.has(PMD_IDLE)) {
    gFitLine = true;   // sized by its line, as on the pet screen
    const uint8_t s = pmdFitScale(m, 6, fitH);
    const int span = pmdActSpan(m.acts[PMD_IDLE]) * s;
    btlMonCx[who] = cx + dx;
    btlMonCy[who] = feet + dy - span / 2;
    if (flash || dark || act == PMD_IDLE) {
      gPmdSilCol = flash ? UI_WHITE : dark ? C565(0x30, 0x30, 0x38) : -1;
      drawPmdActFit(m, PMD_IDLE, cx + dx, feet + dy, t, true, flash || dark, 6, fitH, 4000);
      gPmdSilCol = -1;
    } else {
      // An attack or hurt frame, anchored by what it paints: PMD moves the
      // creature about inside a bigger canvas for those, as the boss found.
      const int was = advBossTopY;
      advBossFrame(m, act, cx + dx, feet + dy, t, s);
      advBossTopY = was;
    }
    gFitLine = false;
    return;
  }
  const uint8_t *th = thumbs.get(c.dex);   // no sprite: the flat thumbnail
  btlMonCx[who] = cx + dx;
  btlMonCy[who] = feet + dy - fitH / 3;
  if (th) drawThumbFit(th, cx + dx, feet + dy - fitH / 3, fitH * 2 / 3,
                       flash ? (int32_t)UI_WHITE : dark ? (int32_t)C565(0x30, 0x30, 0x38) : -1);
}

static void btlStar(int x, int y, int r, uint16_t col) {
  if (r < 1) return;
  gfx->fillRect(x - r, y - 1, 2 * r + 1, 3, col);
  gfx->fillRect(x - 1, y - r, 3, 2 * r + 1, col);
}

static void btlThickLine(int x0, int y0, int x1, int y1, int w, uint16_t col) {
  const float dx = (float)(x1 - x0), dy = (float)(y1 - y0);
  const float len = sqrtf(dx * dx + dy * dy);
  if (len < 1) return;
  const float nx = -dy / len, ny = dx / len;
  for (int k = -w / 2; k <= w / 2; k++)
    gfx->drawLine(x0 + (int)(nx * k), y0 + (int)(ny * k), x1 + (int)(nx * k), y1 + (int)(ny * k), col);
}

static void btlPhoneFx(uint32_t now) {
  uint32_t el, hit;
  const BtlEv *e = btlHeadAct(now, &el, &hit);
  if (!e || e->hurt < 0) return;
  const TurnLog &l = e->log;
  const int tx = btlMonCx[e->hurt], ty = btlMonCy[e->hurt];
  if (e->kind == BEV_CHIP) {   // burn and poison bubble up off it
    if (el < hit || el >= hit + 700) return;
    const uint32_t k = el - hit;
    const uint16_t col = btlShowAil[e->hurt] == AIL_BURN ? C565(0xff, 0x80, 0x30) : C565(0xb0, 0x50, 0xd0);
    for (int i = 0; i < 5; i++) {
      const int x = tx - 40 + i * 20, y = ty + 20 - (int)(k * (60 + i * 9) / 700);
      gfx->fillCircle(x, y, 7 - (int)(k * 5 / 700), col);
    }
    return;
  }
  if (!l.move || l.move >= MOVE_COUNT || l.hurtSelf || l.charged) return;
  const MoveEntry &mv = MOVE_TBL[l.move];
  const uint16_t col = typeColor(mv.type);
  const int ax = btlMonCx[e->actor], ay = btlMonCy[e->actor];
  const bool lands = !l.missed && !l.immune;
  if (mv.cat == MC_SPEC && lands && el + 150 >= hit && el < hit + 80) {   // a beam across first
    const float head = el >= hit ? 1.0f : (float)(el + 150 - hit) / 150.0f;
    const float tail = el <= hit ? 0.0f : (float)(el - hit) / 80.0f;
    const int x0 = ax + (int)((tx - ax) * tail), y0 = ay + (int)((ty - ay) * tail);
    const int x1 = ax + (int)((tx - ax) * head), y1 = ay + (int)((ty - ay) * head);
    btlThickLine(x0, y0, x1, y1, 14, col);
    btlThickLine(x0, y0, x1, y1, 4, UI_WHITE);
  }
  if (l.damage && lands && el >= hit && el < hit + 380) {   // the burst where it lands
    const uint32_t k = el - hit;
    const int r = 22 + (int)(k * 80 / 380);
    for (int w = 0; w < (l.effPct > 100 ? 5 : 3); w++) gfx->drawCircle(tx, ty, r - w, col);
    const float spin = k / 380.0f * 0.6f;
    for (int i = 0; i < 8; i++) {
      const float a = i * 0.7854f + 0.39f + spin;
      const int r0 = r * 6 / 10, r1 = r + 10;
      btlThickLine(tx + (int)(cosf(a) * r0), ty + (int)(sinf(a) * r0),
                   tx + (int)(cosf(a) * r1), ty + (int)(sinf(a) * r1), 4, i % 2 ? UI_WHITE : col);
    }
    if (l.crit) btlStar(tx, ty, 26 - (int)(k * 20 / 380), UI_WHITE);
  }
  if (mv.cat == MC_STATUS && !l.missed && el >= hit && el < hit + 700) {   // sparkles on who it changes
    const uint32_t k = el - hit;
    const uint8_t on = mv.target == TG_SELF ? e->actor : e->hurt;
    const int cx = btlMonCx[on], cy = btlMonCy[on];
    for (int i = 0; i < 6; i++) {
      const float a = i * 1.0472f + k / 700.0f * 1.6f;
      btlStar(cx + (int)(cosf(a) * 56), cy + (int)(sinf(a) * 40) - (int)(k * 30 / 700),
              7 - (int)(k * 5 / 700), i % 2 ? UI_WHITE : col);
    }
  }
}

// The pale ghost of what a hit took: it holds, then follows the bar down.
static void btlGhostBar(int x, int y, int w, const Combatant &c, uint8_t who) {
  if (!btlPlayOn() || !c.maxHp) return;
  static float ghost[2] = { 0, 0 };
  static uint32_t heldAt[2] = { 0, 0 }, last[2] = { 0, 0 };
  const uint32_t now = millis();
  const uint32_t dt = now - last[who] > 200 ? 16 : now - last[who];
  last[who] = now;
  const float shown = btlHpShown[who];
  if (shown >= ghost[who] || ghost[who] > c.maxHp) { ghost[who] = shown; heldAt[who] = now; return; }
  if (now - heldAt[who] > 450) ghost[who] = easeToward(ghost[who], shown, dt, 120.0f);
  const int f0 = (int)((w - 4) * shown / c.maxHp), f1 = (int)((w - 4) * ghost[who] / c.maxHp);
  if (f1 > f0) gfx->fillRect(x + 2 + f0, y + 2, f1 - f0, 10, C565(0xff, 0xd8, 0xa0));
}

// The trainer's team as balls under its plate: who is left to come.
static void btlFoePips(int x, int y) {
  uint8_t n = 0;
  if (btlTrainer >= 0 && !btlWild) n = BTL_TRAINERS[btlTrainer].count;
  else if (btlLink) n = btlFoeSquadN;
  if (n < 2) return;
  for (uint8_t i = 0; i < n; i++) {
    const int cx = x + 9 + i * 22;
    const bool down = i < btlFoeAt || (i == btlFoeAt && btlShowHp[1] == 0) ||
                      (btlLink && i < btlFoeSquadN && i != btlFoeAt && btlFoeSquad[i].fainted());
    gfx->fillCircle(cx, y, 8, down ? UI_TRACK : UI_WHITE);
    if (!down)
      for (int dy = -8; dy < 0; dy++) {
        const int hw = (int)sqrtf((float)(64 - dy * dy));
        gfx->drawFastHLine(cx - hw, y + dy, 2 * hw + 1, UI_BAR_BAD);
      }
    gfx->drawFastHLine(cx - 8, y, 17, UI_INK);
    gfx->drawCircle(cx, y, 8, down ? 0x8410 : UI_INK);
    gfx->fillCircle(cx, y, 2, UI_WHITE);
    gfx->drawCircle(cx, y, 2, UI_INK);
  }
}

// The caption: every line of the event on screen, as large as they fit.
static void btlPhoneCaption() {
  const int x = BTL_GRID_X, y = BTL_GRID_Y, w = BTL_GRID_W, h = BTL_GRID_H;
  uiBoxDraw(x, y, w, h, 12, UI_WHITE);
  const uint8_t n = btlEvLines();
  const bool hold = btlEvHolds();
  char wrapped[12][40];
  int lines = 0, ts = 3;
  for (; ts >= 2; ts--) {
    const int cols = (w - 36) / (6 * ts), pitch = ts * 8 + 10;
    lines = 0;
    for (uint8_t i = 0; i < n && lines < 12; i++) {
      const char *p = btlMsg[i];
      while (*p && lines < 12) {
        while (*p == ' ') p++;
        int take = (int)strlen(p);
        if (take > cols) {
          take = cols;
          int word = take;
          while (word > 0 && p[word] != ' ') word--;
          if (word > 0) take = word;
        }
        memcpy(wrapped[lines], p, take);
        wrapped[lines][take] = 0;
        p += take;
        lines++;
      }
    }
    if (lines * pitch <= h - (hold ? 44 : 24) || ts == 2) break;
  }
  const int pitch = ts * 8 + 10;
  int y0 = y + (h - (hold ? 20 : 0) - lines * pitch) / 2 + 5;
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(ts);
  for (int i = 0; i < lines; i++) {
    gfx->setCursor(CX - (int)strlen(wrapped[i]) * 3 * ts, y0 + i * pitch);
    gfx->print(wrapped[i]);
  }
  if (hold) {   // the one line that waits for you
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(2);
    const char *tp = "tap...";
    gfx->setCursor(CX - (int)strlen(tp) * 6, y + h - 28);
    gfx->print(tp);
  }
}

// Your squad under the grid, as the creatures themselves: dark when down,
// the one fighting on a lit tile.
static void btlPhoneSquadRow() {
  const int cy = BTL_BACK_Y + BTL_BACK_H / 2, pitch = 68, box = 48;
  int x = CX - (btlSquadN - 1) * pitch / 2;
  for (uint8_t i = 0; i < btlSquadN; i++, x += pitch) {
    const Combatant &m = (i == btlSquadAt) ? btlYou : btlSquad[i];
    const bool down = (i == btlSquadAt) ? btlShowHp[0] == 0 && btlMsgCount : m.fainted();
    if (i == btlSquadAt) {
      uiBoxDraw(x - 30, cy - 30, 60, 60, 12, UI_TRACK);
    }
    const uint8_t *th = thumbs.get(m.dex);
    if (th) drawThumbFit(th, x, cy, box, down ? (int32_t)0xA514 : -1);
    else gfx->fillCircle(x, cy, 11, down ? UI_TRACK : UI_BAR_OK);
  }
}

// What btlplay_test reads, rather than re-deriving the playback's rules.
uint8_t uiBtlEvLines() { return btlPlayOn() && btlMsgCount ? btlEvLines() : 0; }
bool uiBtlEvHolds() { return btlPlayOn() && btlMsgCount && btlEvHolds(); }
int uiBtlQuake() { return btlQuake(millis()); }
bool uiBtlMonDrawn(uint8_t who) { return btlMonDrawn[who & 1]; }
int uiBtlEvActor() { return btlPlayOn() && btlMsgCount && btlLineEv[0].kind == BEV_ACT ? btlLineEv[0].actor : -1; }

// The scene above the grid: both creatures, what hits them, both plates.
static void btlPhoneScene(const BtlLayout &BL) {
  const uint32_t now = millis();
  const int top = btlBackTop();
  // the foe a little past the middle of the scene, on the art's ground; you
  // at the front, nearer the viewer and larger
  const int foeFeet = top + (BL.sceneBot - top) * 57 / 100, youFeet = BL.sceneBot - 34;
  btlPhoneMon(1, 334, foeFeet, 170, now);
  btlPhoneMon(0, 128, youFeet, 210, now);
  btlPhoneFx(now);
  Combatant sf = btlFoe, sy = btlYou;   // the plates read the turn as played so far
  if (btlMsgCount) {
    sf.hp = btlShowHp[1]; sf.ailment = btlShowAil[1];
    sy.hp = btlShowHp[0]; sy.ailment = btlShowAil[0];
  }
  const int foeTy = gInsetTop + 26;
  btlSide(28, foeTy, 0, 0, sf, 1);
  btlFoePips(28, foeTy - 8 + (sf.ailment != AIL_NONE ? 74 : 50) + 16);
  btlSide(466 - 20 - 270 + 8, BL.sceneBot - 74 - 12 + 8, 0, 0, sy, 0);
}
// --- end ANDROID FORK --------------------------------------------------------

// Bars drain rather than snap: a hit that removes half your health should be
// visible as it happens, not as a value that was already different.
static void btlEaseBars() {
  if (uiBtlEaseSmooth()) return;   // ANDROID FORK: the phone eases by time, not by frame
  const uint16_t real[2] = { btlYou.hp, btlFoe.hp };
  for (int i = 0; i < 2; i++) {
    int diff = (int)real[i] - (int)btlHpShown[i];
    if (!diff) continue;
    int step = diff / 5;
    if (!step) step = diff > 0 ? 1 : -1;
    btlHpShown[i] = (uint16_t)((int)btlHpShown[i] + step);
  }
}

// Where each line of the win screen goes, and how big. The board's values
// are the ones it always used; on a rectangle everything is a size up, the
// badge is drawn at 6x, and the block is centred between the cutout and the
// BACK hint at the bottom edge. A tap anywhere dismisses, so nothing here is
// a hit area.
struct WinLayout {
  int titleY, titleS, beatY, beatS, badgeY, badgeS, haloR0, haloR1, medalR;
  int newY, countY, trainY, maxedY, itemY, textS, maxedS, backY;
};
static WinLayout winLayout() {
  WinLayout L;
  if (!uiTallFor(SCR_WIN)) {
    L.titleY = 54; L.titleS = 3; L.beatY = 96; L.beatS = 2;
    L.badgeY = 190; L.badgeS = 3; L.haloR0 = 56; L.haloR1 = 62; L.medalR = 26;
    L.newY = 266; L.countY = 294; L.trainY = 322; L.maxedY = 326; L.itemY = 350;
    L.textS = 2; L.maxedS = 1; L.backY = 386;
    return L;
  }
  L.titleS = 5; L.beatS = 3; L.badgeS = 6; L.textS = 3; L.maxedS = 2;
  L.haloR0 = 112; L.haloR1 = 124; L.medalR = 52;
  L.backY = gPanelH - gInsetBot - 40;
  // the block's offsets from its own top, then the block centred
  const int beat = 40 + 30, badge = beat + 24 + 30 + L.haloR1;
  const int nw = badge + L.haloR1 + 36, count = nw + 50, train = count + 48;
  const int item = train + 48, blockH = item + 24;
  const int top = gInsetTop, room = L.backY - 24 - top;
  const int y0 = top + (room > blockH ? (room - blockH) / 2 : 0);
  L.titleY = y0;
  L.beatY = y0 + beat;
  L.badgeY = y0 + badge;
  L.newY = y0 + nw;
  L.countY = y0 + count;
  L.trainY = y0 + train;
  L.maxedY = y0 + train + 4;
  L.itemY = y0 + item;
  return L;
}

// Centred text. On a rectangle a line too wide for its size drops a size
// until it fits; the board draws at its sizes exactly as it always did.
static void winText(const char *t, int y, int size, uint16_t color) {
  if (uiTallFor(SCR_WIN))
    while (size > 1 && (int)strlen(t) * 6 * size > 466 - 2 * 20) size--;
  gfx->setTextColor(color);
  gfx->setTextSize(size);
  gfx->setCursor(CX - (int)strlen(t) * 3 * size, y);
  gfx->print(t);
}

// The moment the ladder builds toward. It used to be one more line in the same
// message box as "It's super effective!", with the badge awarded silently.
void renderWin() {
  const Trainer &t = BTL_TRAINERS[btlTrainer];
  const WinLayout L = winLayout();
  uiPanelBg();

  winText(T(S_BTL_WIN), L.titleY, L.titleS, UI_BAR_WARN);

  char l[40];
  snprintf(l, sizeof(l), T(S_BTL_BEAT), t.name);
  winText(l, L.beatY, L.beatS, UI_INK);

  // the badge, large, with the hard-mode halo if that is how it was won
  if (btlTrainer < TRAINER_GYMS) {
    int by = L.badgeY;
    if (btlHard) {
      for (int r = L.haloR1; r >= L.haloR0; r--) gfx->drawCircle(CX, by, r, r % 2 ? 0xFEA0 : 0xFF60);
    }
    const BadgeArt *a = badgeArtFor(btlRegion, btlTrainer);
    if (a) {
      const int k = L.badgeS;
      for (int r = 0; r < BADGE_PX; r++)
        for (int c = 0; c < BADGE_PX; c++) {
          uint8_t v = a->idx[r * BADGE_PX + c];
          if (v == 0xFF) continue;
          // 3x, so it reads as a prize rather than a list entry
          gfx->fillRect(CX - BADGE_PX * k / 2 + c * k, by - BADGE_PX * k / 2 + r * k,
                        k, k, a->pal[v]);
        }
    } else {
      // This region has no badge art. Say so with a plain medal in the leader's
      // type colour rather than borrowing another region's badge.
      const Trainer &tr = TRAINER_SETS[btlRegion % GYM_REGIONS].list[btlTrainer];
      gfx->fillCircle(CX, by, L.medalR, typeColor(tr.type));
      gfx->drawCircle(CX, by, L.medalR, UI_INK);
      char n[4];
      snprintf(n, sizeof(n), "%u", (unsigned)(btlTrainer + 1));
      const int ns = L.badgeS;   // 3 on the board, as it always was
      gfx->setTextSize(ns);
      gfx->setTextColor(typeColorIsLight(tr.type) ? UI_INK : UI_WHITE);
      gfx->setCursor(CX - (int)strlen(n) * 3 * ns, by - (ns * 8) / 2 + (ns == 3 ? 1 : 0));
      gfx->print(n);
    }
    if (btlNewBadge) winText(T(S_BTL_NEWBADGE), L.newY, L.textS, UI_BAR_OK);
  }
  snprintf(l, sizeof(l), T(S_BADGES_FMT), pet.badgeCountIn(btlRegion, btlHard));
  winText(l, L.countY, L.textS, UI_INK);

  // what the win was worth beyond the badge
  if (btlTrainGain) {
    static const StrId NAMES[3] = { S_TR_ATK, S_TR_DEF, S_TR_SPE };
    snprintf(l, sizeof(l), T(S_WIN_TRAIN_FMT),
             T(NAMES[btlTrainWhich % 3]), btlTrainGain);
    winText(l, L.trainY, L.textS, UI_BAR_OK);
  } else if (btlPetIn && btlTrainer >= 0) {
    winText(T(S_WIN_MAXED), L.maxedY, L.maxedS, UI_INK_SOFT);
  }
  // ANDROID FORK: the coins it paid, halfway to BACK. Never on the board.
  if (btlCoinGain) {
    snprintf(l, sizeof(l), FT(FS_GOT_COINS), (unsigned long)btlCoinGain);
    const int above = btlWinItem != ITEM_NONE ? L.itemY : max(L.trainY, L.maxedY);
    winText(l, (above + L.backY) / 2, L.textS, UI_BAR_WARN);
  }
  if (btlWinItem != ITEM_NONE) {
    snprintf(l, sizeof(l), T(S_FOUND_ITEM), itemEntry(btlWinItem).name);
    winText(l, L.itemY, L.textS, UI_TEXT_WARN);
  }

  winText(T(S_BACK), L.backY, 2, UI_INK_SOFT);
  gfx->flush();
}

// Phone only: your squad as a row of dots in the strip the BACK bar uses on
// the other menus, so the grid never has to move between menus to fill it.
// Grey is fainted; the ring marks the one fighting.
static void drawBtlSquadRow() {
  const int cy = BTL_BACK_Y + BTL_BACK_H / 2, pitch = 40;
  int x = CX - (btlSquadN - 1) * pitch / 2;
  for (uint8_t i = 0; i < btlSquadN; i++, x += pitch) {
    const Combatant &m = (i == btlSquadAt) ? btlYou : btlSquad[i];
    gfx->fillCircle(x, cy, 11, m.fainted() ? UI_TRACK : UI_BAR_OK);
    gfx->drawCircle(x, cy, 11, m.fainted() ? 0x8410 : UI_INK);
    if (i == btlSquadAt) gfx->drawCircle(x, cy, 15, UI_INK);
  }
}

// ANDROID FORK (2026-12 redesign): the phone's battle cells are raised, and a
// move is filled with its type's colour. The board keeps its flat cells.
static bool btlChunky() { return forkFeatures() && uiBattleTall(); }
static void btlCellBg(int x, int y, bool live) {
  if (btlChunky()) {
    uiChunkyBox(x, y, BTL_CELL_W, BTL_CELL_H - UI_CHUNK_SHADOW, 16, live ? UI_WHITE : UI_TRACK, false);
    return;
  }
  uiBoxDrawL(x, y, BTL_CELL_W, BTL_CELL_H, 10, live ? UI_BG_DAY : UI_TRACK, live ? UI_INK : 0x8410);
}
// Left-aligned text at the visual x: the UI font centres its proportional
// glyphs in the old monospace box, so a plain cursor lands a few px right.
// The face UiCanvas::write() will pick for this text at this size on a
// rectangle (its ladder, stepped down for a long string), and its width.
static int uiTextW(int ts, const char *t) {
  static const UiFont *const LADDER[] = { &UIF_TINY, &UIF_SMALL, &UIF_MID, &UIF_BIG, &UIF_HUGE };
  const size_t n = strlen(t);
  if (ts <= 1) return (int)n * 6;
  int idx = (ts >= 5) ? 4 : (ts == 4) ? 3 : (ts == 3) ? 2 : 1;
  const int mono = (int)n * 6 * ts;
  int maxW = (n >= 11) ? (mono + 18) : (mono + 32);
  if (maxW > LCD_WIDTH - 16) maxW = LCD_WIDTH - 16;
  while (idx > 0 && UiCanvas::measureUi(*LADDER[idx], (const uint8_t *)t, n) > maxW) idx--;
  return UiCanvas::measureUi(*LADDER[idx], (const uint8_t *)t, n);
}
static void btlTextAt(int x, int y, int ts, const char *t) {
  const size_t n = strlen(t);
  const int mono = (int)n * 6 * ts;
  const int prop = uiTextW(ts, t);
  gfx->setTextSize(ts);
  gfx->setCursor(x - (mono - prop) / 2, y);
  gfx->print(t);
}
static void btlPhoneMoveCell(int x, int y, uint8_t mv) {
  const int w = BTL_CELL_W, h = BTL_CELL_H - UI_CHUNK_SHADOW;
  if (!mv) { uiChunkyBox(x, y, w, h, 16, UI_TRACK, false); return; }
  const MoveEntry &m = MOVE_TBL[mv];
  const uint16_t tc = typeColor(m.type);
  const bool light = typeColorIsLight(m.type);
  const uint16_t fg = light ? UI_INK : UI_WHITE;
  uiChunkyBox(x, y, w, h, 16, tc, false);
  const char *name = moveName(mv);
  const int ts = uiTextW(3, name) <= w - 28 ? 3 : 2;
  gfx->setTextColor(fg);
  btlTextAt(x + 14, y + 14, ts, name);
  // the type on a darker pill of its own colour, the power at the right
  const char *tn = typeName(m.type);
  const int pw = uiTextW(2, tn) + 16, ph = 22;
  const int py = y + h - ph - 12;
  gfx->fillRoundRect(x + 12, py, pw, ph, ph / 2, lerp565(tc, UI_INK, light ? 3 : 2, 5));
  gfx->setTextColor(UI_WHITE);
  btlTextAt(x + 20, py + 3, 2, tn);
  // "PWR 80" where it fits beside the pill, the bare number where it does not
  char pwr[16];
  if (m.cat == MC_STATUS) snprintf(pwr, sizeof(pwr), "%s", T(S_MOVE_STATUS));
  else snprintf(pwr, sizeof(pwr), T(S_MOVE_PWR), m.power);
  const int room = w - 12 - pw - 10 - 14;
  if (uiTextW(2, pwr) > room) {
    if (m.cat == MC_STATUS) snprintf(pwr, sizeof(pwr), "-");
    else snprintf(pwr, sizeof(pwr), "%u", m.power);
  }
  gfx->setTextColor(fg);
  btlTextAt(x + w - 14 - uiTextW(2, pwr), py + 3, 2, pwr);
  // how it lands on the creature in front of you: x2 / x4 / x0
  if (m.cat == MC_STATUS) return;
  const uint16_t eff = battleEffVs(m.type, btlFoe);
  const char *tag = eff >= 400 ? "x4" : eff >= 200 ? "x2" : eff == 0 ? "x0" : nullptr;
  if (!tag) return;
  const int bw = 44, bh = 26, bx = x + w - bw - 8, by = y - 10;
  gfx->fillRoundRect(bx - 2, by - 2, bw + 4, bh + 4, (bh + 4) / 2, UI_INK);
  gfx->fillRoundRect(bx, by, bw, bh, bh / 2, eff ? C565(255, 216, 77) : UI_TRACK);
  gfx->setTextColor(UI_INK);
  btlTextAt(bx + (bw - uiTextW(2, tag)) / 2, by + 5, 2, tag);
}

void renderBattle() {
  btlPlayTick();   // ANDROID FORK: the turn on the phone moves on by the clock
  if (btlWinUntil) { renderWin(); return; }
  btlEaseBars();
  gBtlQx = btlPlayOn() ? btlQuake(millis()) : 0;   // ANDROID FORK: 0 on the board
  // black behind the round bezel; on a rectangle the bands are on show
  gfx->fillScreen(gPanelRound ? RGB565_BLACK : UI_BG_DAY);
  drawBattleBack();
  // the lower band stays flat so the move grid and the HP text keep their
  // contrast against it
  const BtlLayout BL = btlLayout();
  gfx->fillRect(0, BL.sceneBot, 466, uiCanvasBot() - BL.sceneBot, UI_BG_DAY);

  if (!uiBattleTall()) {
    // x=82 not 58: at y=60 the round bezel starts around x=77, and a longer
    // name like BLASTOISE was losing its first characters off the edge
    btlSide(82, 82, 300, 40, btlFoe, 1);    // foe reads top-left, sprite top-right
    btlSide(250, 190, 76, 168, btlYou, 0);  // you read bottom-right, sprite bottom-left
  } else {
    // ANDROID FORK: the phone's scene, played back (btlPhoneScene).
    btlPhoneScene(BL);
  }

  // Waiting on the other device. Without this the screen is identical to the
  // one where it is your turn, so a tap that has been sent and a tap that was
  // never registered look exactly the same.
  bool lanWait = btlLink && !btlOver &&
                 (btlLinkHost ? (btlMyAct && !lan.hasPeerAct())
                              : (lan.state == LINK_WAITING));
  if (lanWait && !btlMsgCount) {
    uiBoxDraw(BTL_GRID_X, BTL_GRID_Y, BTL_GRID_W, BTL_GRID_H, 12, UI_WHITE);
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(2);
    const char *w = T(S_LAN_WAITFOE);
    gfx->setCursor(CX - (int)strlen(w) * 6, BTL_GRID_Y + BTL_GRID_H / 2 - 10);
    gfx->print(w);
  } else if (btlMsgCount && btlPlayOn()) {   // ANDROID FORK: the whole event, large
    btlPhoneCaption();
  } else if (btlMsgCount) {            // narration takes over the menu area
    uiBoxDraw(BTL_GRID_X, BTL_GRID_Y, BTL_GRID_W, BTL_GRID_H, 12, UI_WHITE);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    char lines[3][25] = {{0}};
    const char *p = btlMsg[0];
    uint8_t lineCount = 0;
    while (*p && lineCount < 3) {
      while (*p == ' ') p++;
      int take = (int)strlen(p);
      if (take > 24) take = 24;
      if (p[take] && p[take] != ' ') {
        int word = take;
        while (word > 0 && p[word] != ' ') word--;
        if (word > 0) take = word;
      }
      memcpy(lines[lineCount], p, take);
      lines[lineCount][take] = 0;
      p += take;
      lineCount++;
    }
    // centred in the box: the board's box is exactly the 116 px this was laid
    // out in, so there the offset is 0
    int firstY = BTL_GRID_Y + (BTL_GRID_H - 116) / 2 + 18 + (3 - lineCount) * 10;
    for (uint8_t i = 0; i < lineCount; i++) {
      gfx->setCursor(CX - (int)strlen(lines[i]) * 6, firstY + i * 24);
      gfx->print(lines[i]);
    }
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(1);
    gfx->setCursor(CX - 18, BTL_GRID_Y + BTL_GRID_H - 14);
    gfx->print("tap...");
  } else if (btlMenu == 0) {
    // Four options on the 2x2 grid: FIGHT and BAG on top, POKEMON and RUN
    // below. FIGHT used to be a full-width row, which left nowhere for the bag;
    // all four now reuse the move grid's cells and so inherit its padded hit
    // areas -- the same padding that fixed POKEMON being hard to press.
    const char *opt[4] = { T(S_FIGHT), T(S_BAG), T(S_BTL_SWITCH), T(S_BTL_RUN) };
    for (int i = 0; i < 4; i++) {
      int x = BTL_CELL_X(i), y = BTL_CELL_Y(i);
      const int ts = uiBattleTall() ? 3 : 2;
      // The bag is dead in a link fight: an item the peer was never told about
      // would desync the two devices, and the host is authoritative.
      bool live = !(i == 1 && btlLink);
      btlCellBg(x, y, live);
      gfx->setTextColor(live ? UI_INK : 0x8410);
      gfx->setTextSize(ts);
      gfx->setCursor(x + (BTL_CELL_W - (int)strlen(opt[i]) * 6 * ts) / 2,
                     y + (ts == 2 ? 19 : (BTL_CELL_H - 7 * ts) / 2));
      gfx->print(opt[i]);
    }
  } else if (btlMenu == 3) {
    drawBtlBack();
    // The battle bag: balls and medicine, never vitamins -- training is
    // permanent and belongs to the care sim.
    // Using up the last item of the last page leaves the page past the end.
    if (btlBagPage >= btlBagPages()) btlBagPage = btlBagPages() - 1;
    uint8_t shown = 0;
    uint8_t n = bag.distinctCount();
    for (uint8_t idx = 0; idx < n; idx++) {
      ItemKey k = bag.keyAt(idx);
      if (!itemUsableInBattle(k)) continue;
      if (shown < btlBagPage * 4) { shown++; continue; }
      int cell = shown - btlBagPage * 4;
      if (cell >= 4) break;
      int x = BTL_CELL_X(cell), y = BTL_CELL_Y(cell);
      bool live = !itemIsBall(k) || btlWild;   // a ball needs a wild target
      btlCellBg(x, y, live);
      y += BTL_CELL_PAD_Y;
      gfx->setTextColor(live ? UI_INK : 0x8410);
      gfx->setTextSize(strlen(itemEntry(k).name) <= 11 ? 2 : 1);
      gfx->setCursor(x + 10, y + 8);
      gfx->print(itemEntry(k).name);
      gfx->setTextSize(1);
      char cnt[8];
      snprintf(cnt, sizeof(cnt), "x%u", bag.count(k));
      gfx->setCursor(x + 10, y + 28);
      gfx->print(cnt);
      shown++;
    }
    if (!shown) {
      gfx->setTextColor(UI_INK_SOFT);
      gfx->setTextSize(1);
      gfx->setCursor(CX - (int)strlen(T(S_BAG_EMPTY)) * 3, BTL_GRID_Y + BTL_GRID_H / 2 - 18);
      gfx->print(T(S_BAG_EMPTY));
    }
  } else if (btlMenu == 2) {
    drawBtlBack();
    // who to bring on instead; the current one and anything fainted is inert
    for (uint8_t i = 0; i < btlSquadN && i < 4; i++) {
      int x = BTL_CELL_X(i), y = BTL_CELL_Y(i);
      const Combatant &m = (i == btlSquadAt) ? btlYou : btlSquad[i];
      bool usable = (i != btlSquadAt) && !m.fainted();
      btlCellBg(x, y, usable);
      y += BTL_CELL_PAD_Y;
      gfx->setTextColor(usable ? UI_INK : 0x8410);
      gfx->setTextSize(strlen(m.name) <= 11 ? 2 : 1);
      gfx->setCursor(x + 10, y + 8);
      gfx->print(m.name);
      gfx->setTextSize(1);
      char hp[20];
      snprintf(hp, sizeof(hp), "%u/%u", m.hp, m.maxHp);
      gfx->setCursor(x + 10, y + 28);
      gfx->print(hp);
    }
  } else {
    drawBtlBack();
    for (int i = 0; i < MOVE_SLOTS; i++) {
      int x = BTL_CELL_X(i), y = BTL_CELL_Y(i);
      uint8_t mv = btlYou.moves[i];
      if (btlChunky()) { btlPhoneMoveCell(x, y, mv); continue; }   // ANDROID FORK
      uiBoxDraw(x, y, BTL_CELL_W, BTL_CELL_H, 10, mv ? UI_BG_DAY : UI_TRACK);
      if (!mv) continue;
      y += BTL_CELL_PAD_Y;
      const char *name = moveName(mv);
      gfx->setTextColor(UI_INK);
      gfx->setTextSize(strlen(name) <= 11 ? 2 : 1);
      gfx->setCursor(x + 10, y + 7);
      gfx->print(name);
      // Same chip as the move list: in a fight the type IS the decision, and
      // grey 6px text was the least visible thing on the busiest screen.
      int cw = drawTypeChip(x + 10, y + 34, MOVE_TBL[mv].type);
      if (battleStab(btlYou, MOVE_TBL[mv].type) &&   // ANDROID FORK: a form's typing
          MOVE_TBL[mv].cat != MC_STATUS) {
        gfx->setTextSize(1);
        gfx->setTextColor(DEX_TBL[btlYou.dex].accent);
        gfx->setCursor(x + 10 + cw + 4, y + 38);
        gfx->print("+");
      }
    }
  }
  // the strip under the grid holds BACK on the sub-menus and the squad otherwise
  if (uiBattleTall() && (lanWait || btlMsgCount || btlMenu == 0)) {
    if (btlPlayOn()) btlPhoneSquadRow();   // ANDROID FORK: the creatures, not dots
    else drawBtlSquadRow();
  }
  if (btlMenu == 3) uiDrawRimBar();   // the bag pages: say so, as every list does
  gfx->flush();
}

// Brings on the flagged replacement and starts its entrance.
static void btlDoSwap() {
  if (btlSwapWho == 1 && btlLink) {
    btlFoeSquad[btlFoeAt] = btlFoe;
    // the next one still standing, not simply the next index
    uint8_t nxt = btlFoeAt;
    while (++nxt < btlFoeSquadN && btlFoeSquad[nxt].fainted()) {}
    if (nxt >= btlFoeSquadN) { btlSwapWho = -1; return; }
    btlFoeAt = nxt;
    btlFoe = btlFoeSquad[btlFoeAt];
    btlHpShown[1] = btlFoe.hp;
    btlSyncSprite(1, btlFoe);
    btlLungeUntil[1] = btlHitUntil[1] = btlFaintUntil[1] = 0;
    btlEnterUntil[1] = deadlineIn(BTL_ENTER_MS);
    btlSay(T(S_BTL_SENDS), lan.peerName, btlFoe.name);
  } else if (btlSwapWho == 1) {
    const Trainer &t = BTL_TRAINERS[btlTrainer];
    btlFoeAt++;
    foeFromSpecies(btlFoe, t.team[btlFoeAt].dex, t.team[btlFoeAt].level,
                   btlHard ? HARD_IV : EASY_IV);
    btlHpShown[1] = btlFoe.maxHp;
    btlSyncSprite(1, btlFoe);
    btlLungeUntil[1] = btlHitUntil[1] = btlFaintUntil[1] = 0;
    btlEnterUntil[1] = deadlineIn(BTL_ENTER_MS);
    btlSay(T(S_BTL_SENDS), t.name, btlFoe.name);
  } else if (btlSwapWho == 0) {
    btlSquad[btlSquadAt] = btlYou;     // remember how battered it was
    btlSquadAt++;
    btlYou = btlSquad[btlSquadAt];
    btlHpShown[0] = btlYou.hp;
    btlSyncSprite(0, btlYou);
    btlLungeUntil[0] = btlHitUntil[0] = btlFaintUntil[0] = 0;
    btlEnterUntil[0] = deadlineIn(BTL_ENTER_MS);
    btlSay(T(S_BTL_GO), btlYou.name);
  }
  btlSwapWho = -1;
}

// Switching spends your turn: the opponent still acts. That is what stops it
// being a free look at the matchup every round.
static void btlSwitchTo(uint8_t i) {
  if (i >= btlSquadN || i == btlSquadAt) return;
  btlSquad[btlSquadAt] = btlYou;
  btlSquadAt = i;
  btlYou = btlSquad[i];
  btlHpShown[0] = btlYou.hp;
  btlSyncSprite(0, btlYou);
  btlLungeUntil[0] = btlHitUntil[0] = btlFaintUntil[0] = 0;
  btlEnterUntil[0] = deadlineIn(BTL_ENTER_MS);
  btlMenu = 0;
  btlSay(T(S_BTL_GO), btlYou.name);
  audioCry(btlYou.dex);      // it announces itself as it steps in
  btlResolve(0);          // move 0 = no attack, so only the foe acts
}

int btlCellIndexAt(int16_t x, int16_t y) {
  for (int i = 0; i < 4; i++)
    if (btlCellHit(i, x, y)) return i;
  return -1;
}
// Where a cell and the BACK bar are drawn, for a test to aim at rather than
// retype (CLAUDE.md: "A test that keeps its own copy of a LAYOUT").
void uiBtlCellRect(int i, int *x, int *y, int *w, int *h) {
  *x = BTL_CELL_X(i); *y = BTL_CELL_Y(i); *w = BTL_CELL_W; *h = BTL_CELL_H;
}
void uiBtlBackRect(int *x, int *y, int *w, int *h) { btlBackRectNow(x, y, w, h); }

// The way out of the move and switch screens. Without it the only exits were
// choosing something or leaving the fight entirely.
static void drawBtlBack() {
  int bx, by, bw, bh;
  btlBackRectNow(&bx, &by, &bw, &bh);
  if (btlChunky()) {
    uiChunkyBox(bx, by, bw, bh - UI_CHUNK_SHADOW, 14, UI_TRACK, false);   // ANDROID FORK
  } else {
    uiBoxDraw(bx, by, bw, bh, 11, UI_TRACK);
  }
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  // A button says what it does; "tap: back" is the board's hint for a strip.
  const char *bk = gPanelRound ? T(S_BACK) : T(S_BACK_BTN);
  gfx->setCursor(bx + bw / 2 - (int)strlen(bk) * 6, by + (bh - 16) / 2);
  gfx->print(bk);
  // ANDROID FORK (12f): the TRANSFORM toggle beside it, lit while armed.
  if (btlFormShown()) {
    int fx, fy, fw, fh;
    uiBtlFormRect(&fx, &fy, &fw, &fh);
    uiBoxDraw(fx, fy, fw, fh, 11, btlFormArmed ? UI_BAR_BAD : UI_BG_DAY);
    gfx->setTextColor(btlFormArmed ? UI_WHITE : UI_INK);
    const char *lab = forkForm(btlYou.canForm)->label;
    int ts = 2;
    while (ts > 1 && (int)strlen(lab) * 6 * ts > fw - 12) ts--;
    gfx->setTextSize(ts);
    gfx->setCursor(fx + fw / 2 - (int)strlen(lab) * 3 * ts, fy + (fh - 8 * ts) / 2);
    gfx->print(lab);
  }
}

static bool btlBackTap(int16_t x, int16_t y) {
  int bx, by, bw, bh;
  btlBackRectNow(&bx, &by, &bw, &bh);
  if (x < bx || x > bx + bw || y < by || y > by + bh) return false;
  btlMenu = 0;
  sfxPlay(SFX_TAP);
  return true;
}

// Running. A gym leader keeps their badge and the fight simply ends; against
// another device the peer is told, so it does not sit waiting for a move that
// will never come.
//
// A WILD fight is the exception: getting away is a roll, and failing it costs
// the turn. That is what stops a ball being risk-free -- you cannot throw one,
// see it fail and simply leave.
static void btlRun() {
  if (btlWild && !btlOver) {
    btlMenu = 0;
    if (random(100) >= wildEscapeChance(btlYou.level, btlFoe.level)) {
      sfxPlay(SFX_DENY);
      btlSay("%s", T(S_NO_ESCAPE));
      btlResolve(0);   // move 0 = no attack, so only the foe acts
      return;
    }
    // Narrated and left OVER rather than closed here, so the message is
    // actually seen: battleTap() dismisses a finished fight, and closing on the
    // same beat would flash the line for one frame.
    sfxPlay(SFX_TAP);
    btlOver = true;
    btlWon = false;
    audioMusic(MUS_NONE);
    btlSay("%s", T(S_GOT_AWAY));
    return;
  }
  sfxPlay(SFX_DENY);
  btlFreeSprites();
  audioMusic(MUS_NONE);
  if (btlLink) { lanLeave(); btlLink = false; lanOpen = true; }
  battleOpen = false;
  btlWild = false;
  btlMenu = 0;
}

void battleTap(int16_t x, int16_t y) {
  if (btlPlayTap()) return;   // ANDROID FORK: a tap finishes the event on screen
  if (btlWinUntil) {          // dismiss the win screen and leave the fight
    btlWinUntil = 0;
    btlFreeSprites();
    audioMusic(MUS_NONE);
    battleOpen = false;
    btlWild = false;
    if (btlLink) { btlLink = false; lanOpen = true; }
    return;
  }
  if (btlMsgCount) {          // one readable event per tap; never skip queued text
    for (uint8_t i = 1; i < btlMsgCount; i++)
      memcpy(btlMsg[i - 1], btlMsg[i], sizeof(btlMsg[0]));
    btlMsgCount--;
    if (btlMsgCount) return;
    if (btlOver) {
      btlFreeSprites();
      // Its twin above (the btlWinUntil dismiss) already stops the music; a
      // wild win/loss and a losing trainer fight end here instead and were the
      // one path that left MUS_BATTLE/MUS_VICTORY looping under the next screen.
      audioMusic(MUS_NONE);
      battleOpen = false;
      btlWild = false;
      // Back to the LAN screen rather than all the way out: that is where a
      // rematch is offered, and re-pairing for every fight would be tedious.
      if (btlLink) { btlLink = false; lanOpen = true; }
      return;
    }
    if (btlSwapWho >= 0) btlDoSwap();   // the replacement arrives on this beat
    return;
  }
  if (btlMenu == 0) {
    if (btlCellHit(0, x, y)) { sfxPlay(SFX_TAP); btlMenu = 1; btlFormArmed = false; return; }   // FIGHT
    if (btlCellHit(1, x, y)) {
      if (btlLink) { sfxPlay(SFX_DENY); return; }   // see renderBattle
      sfxPlay(SFX_TAP); btlMenu = 3; btlBagPage = 0; return;
    }
    if (btlCellHit(2, x, y)) { sfxPlay(SFX_TAP); btlMenu = 2; return; }
    if (btlCellHit(3, x, y)) { btlRun(); return; }
    return;
  }
  if (btlMenu == 3) {
    if (btlBackTap(x, y)) return;
    if (btlBagPage >= btlBagPages()) btlBagPage = btlBagPages() - 1;   // as the draw does
    uint8_t shown = 0;
    uint8_t n = bag.distinctCount();
    for (uint8_t idx = 0; idx < n; idx++) {
      ItemKey k = bag.keyAt(idx);
      if (!itemUsableInBattle(k)) continue;
      if (shown < btlBagPage * 4) { shown++; continue; }
      int cell = shown - btlBagPage * 4;
      if (cell >= 4) break;
      shown++;
      if (!btlCellHit(cell, x, y)) continue;
      // ONE predicate decides whether a ball may be thrown, and the draw above
      // asks the same one -- a greyed cell that still worked is the exact fault
      // uiButtonDisabled() exists to prevent on the home row.
      if (itemIsBall(k)) {
        if (!btlWild) { sfxPlay(SFX_DENY); return; }
        btlThrowBall(k);
      } else {
        btlUseItem(k);
      }
      return;
    }
    btlMenu = 0;      // anywhere else backs out
    return;
  }
  if (btlMenu == 2) {
    if (btlBackTap(x, y)) return;
    for (uint8_t i = 0; i < btlSquadN && i < 4; i++) {
      if (!btlCellHit(i, x, y)) continue;
      const Combatant &m = (i == btlSquadAt) ? btlYou : btlSquad[i];
      if (i == btlSquadAt || m.fainted()) { sfxPlay(SFX_DENY); return; }
      sfxPlay(SFX_TAP);
      if (btlLink && !btlLinkHost) {
        // The guest asks; it never switches on its own. A switch rides the same
        // message as a move, so the host spends the turn on it exactly as it
        // would for us.
        lan.sendAct(LINK_ACT_SWITCH_TO(i));
        btlMenu = 0;
        return;
      }
      if (btlLink) {            // host: latched like a move, see btlLinkPoll
        btlMyAct = LINK_ACT_SWITCH_TO(i);
        btlMenu = 0;
        if (!lan.hasPeerAct()) return;
        btlMyAct = 0;
      }
      btlSwitchTo(i);
      return;
    }
    btlMenu = 0;      // anywhere else backs out
    return;
  }
  // ANDROID FORK (12f): the TRANSFORM toggle. Arming costs nothing; the move
  // that follows carries it out, before anyone acts that turn.
  if (btlFormShown()) {
    int fx, fy, fw, fh;
    uiBtlFormRect(&fx, &fy, &fw, &fh);
    if (x >= fx && x <= fx + fw && y >= fy && y <= fy + fh) {
      btlFormArmed = !btlFormArmed;
      sfxPlay(SFX_TAP);
      return;
    }
  }
  if (btlBackTap(x, y)) return;
  for (int i = 0; i < MOVE_SLOTS; i++) {
    if (!btlYou.moves[i]) continue;
    if (!btlCellHit(i, x, y)) continue;
    sfxPlay(SFX_TAP);
    btlMenu = 0;
    if (btlFormArmed && btlCanTransform()) btlTransform();   // ANDROID FORK (12f)
    btlFormArmed = false;
    if (btlLink && !btlLinkHost) {
      lan.sendAct(LINK_ACT_MOVE(i));   // the guest asks; the host decides
      return;
    }
    if (btlLink) {
      // Latched, not discarded. The host used to throw the tap away when the
      // rival had not chosen yet, so you had to keep jabbing at the move until
      // the timing happened to line up.
      btlMyAct = LINK_ACT_MOVE(i);
      if (!lan.hasPeerAct()) return;   // resolved by btlLinkPoll when it lands
      btlMyAct = 0;
    }
    btlResolve(btlYou.moves[i]);
    return;
  }
  btlMenu = 0;        // a tap off the grid goes back to FIGHT/POKEMON
}

// ---------- player card (swipe down) ----------
// Everything here is player-wide and outlives the creature: badges, the daily
// streak, the Pokedex and the party. No player sprite yet -- the SD carries
// PMD creature sprites only, so a trainer portrait needs new art.
// Page 1: who you are -- avatar, badges, totals. Tap the avatar to cycle it;
// the four sprites are hand-drawn (see species.h) because SpriteCollab has no
// trainer art and ripped sprites would be unlicensed.
// One badge centred on (bx, by): the art if won, a golden halo if won on hard,
// a faint outline if not. Shared by the board's per-region pages and the
// phone's all-regions view.
static void drawBadgeAt(uint8_t region, int i, int bx, int by) {
  bool got = pet.hasBadge(region, i, false);
  bool hard = pet.hasBadge(region, i, true);
  if (hard) {
    // Beaten on hard: a golden halo. Concentric rings, not a filled disc --
    // a disc sat behind the art and read as a gold coin rather than a glow.
    gfx->drawCircle(bx, by, 25, 0xFDE0);
    gfx->drawCircle(bx, by, 24, 0xFEA0);
    gfx->drawCircle(bx, by, 23, 0xFF60);
    gfx->drawCircle(bx, by, 22, 0xFEA0);
    gfx->drawCircle(bx, by, 21, 0xFDE0);
  }
  if (!got) {
    gfx->drawCircle(bx, by, 20, UI_TRACK);
    return;
  }
  const BadgeArt *a = badgeArtFor(region, i);
  if (!a) {                 // no art for this region: a filled disc, won is won
    gfx->fillCircle(bx, by, 14, typeColor(TRAINER_SETS[region % GYM_REGIONS].list[i].type));
    gfx->drawCircle(bx, by, 14, UI_INK);
    return;
  }
  for (int r = 0; r < BADGE_PX; r++)
    for (int c = 0; c < BADGE_PX; c++) {
      uint8_t v = a->idx[r * BADGE_PX + c];
      if (v == 0xFF) continue;
      gfx->fillRect(bx - BADGE_PX / 2 + c, by - BADGE_PX / 2 + r, 1, 1, a->pal[v]);
    }
}

// The phone's first player view: who you are, then every region's ladder as a
// row of eight. Positions come from here for the drawing AND the taps.
#define PT_FRAME_CHIP_H 52   // ANDROID FORK: the frame chip (fork.h section 16)
struct PlayerTallLayout {
  int avX, avY;            // the avatar (4x), tap to change it
  int nameX, nameY;        // the trainer name, tap to rename
  int statsY;              // streak / pokedex / party, under the name
  int rowsTop, rowPitch;   // the badge rows
};
static PlayerTallLayout playerTall() {
  PlayerTallLayout L;
  const int y0 = gInsetTop + 20;
  L.avX = 28; L.avY = y0;
  L.nameX = 28 + AVATAR_PX * 4 + 20; L.nameY = y0 + 2;
  L.statsY = y0 + 34;
  L.rowsTop = y0 + 124;
  // ANDROID FORK: the card frame's chip under the header (fork.h section 16)
  // pushes the badge rows down; there is room to spare above the footer.
  if (forkFeatures()) L.rowsTop += PT_FRAME_CHIP_H + 16;
  // the rows share what is left above the footer, up to a comfortable pitch
  int room = gPanelH - gInsetBot - uiStackFooterH() - 8 - L.rowsTop;
  L.rowPitch = room / GYM_REGIONS;
  if (L.rowPitch > 76) L.rowPitch = 76;
  return L;
}
bool playerTallNameHit(int16_t x, int16_t y) {
  const PlayerTallLayout L = playerTall();
  return x >= L.nameX - 8 && y >= L.nameY - 8 && y < L.nameY + 30;
}
bool playerTallAvatarHit(int16_t x, int16_t y) {
  const PlayerTallLayout L = playerTall();
  return x >= L.avX - 10 && x < L.avX + AVATAR_PX * 4 + 10 &&
         y >= L.avY - 10 && y < L.avY + AVATAR_PX * 4 + 26;
}

// ANDROID FORK: the card frame (fork.h section 16). The border goes round the
// header -- the avatar, the name and the three lines under it -- and the chip
// that changes it sits below, the full width. False on the board.
bool uiFrameChipRect(int *x, int *y, int *w, int *h) {
  if (!forkFeatures() || !uiTallFor(SCR_PLAYER)) return false;
  const PlayerTallLayout L = playerTall();
  if (x) *x = 24;
  if (y) *y = L.avY + 124;
  if (w) *w = 466 - 48;
  if (h) *h = PT_FRAME_CHIP_H;
  return true;
}
static void playerFrameBox(int *x, int *y, int *w, int *h) {
  const PlayerTallLayout L = playerTall();
  // clear of the scrollbar at the right edge (x 449..455), which would sit on it
  *x = 8; *y = L.avY - 12; *w = 466 - 8 - 22; *h = 130;
}

// ANDROID FORK: the player's birthday (fork.h section 11), right-aligned on the
// PARTY line, as tall as a finger needs. Under the name's hit band, so the two
// never overlap. False on the board, or with nothing to show and no way to set it.
bool uiBdayChipRect(int *x, int *y, int *w, int *h) {
  if (!forkFeatures() || !uiTallFor(SCR_PLAYER)) return false;
  if (!forkCanAskBirthday() && !forkBirthday(nullptr, nullptr)) return false;
  const PlayerTallLayout L = playerTall();
  const int bw = 150, bh = UI_TAP_MIN;
  const int cy = L.statsY + 48 + 8;   // the PARTY line's middle
  if (x) *x = 466 - 28 - bw;   // inside the card frame's ring (section 16)
  if (y) *y = cy - bh / 2;
  if (w) *w = bw;
  if (h) *h = bh;
  return true;
}

// For a test to aim at, rather than retype (CLAUDE.md: a test that keeps its
// own copy of a layout).
void uiPlayerTallAvatar(int *x, int *y) {
  const PlayerTallLayout L = playerTall();
  // in canvas rows: the overview scrolls with the column under it
  *x = L.avX + AVATAR_PX * 2; *y = L.avY + AVATAR_PX * 2 + (uiStackColumn() ? uiStackPageOy(0) : 0);
}
int uiMoveRowY(int i) { return MOVE_ROW_Y(i); }
int uiGymRegions() { return GYM_REGIONS; }

void drawForkFrame();   // ANDROID FORK: fork.h section 16
static void renderPlayerOverviewTall() {
  const PlayerTallLayout L = playerTall();
  drawForkFrame();   // ANDROID FORK: behind the header; nothing on the board
  drawAvatar(pet.avatar, L.avX, L.avY, 4);
  const char *an = AVATARS[pet.avatar % AVATAR_COUNT].name;
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(1);
  gfx->setCursor(L.avX + AVATAR_PX * 2 - (int)strlen(an) * 3, L.avY + AVATAR_PX * 4 + 8);
  gfx->print(an);

  const char *tn = pet.trainerName[0] ? pet.trainerName : T(S_TRAINER);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(strlen(tn) <= 14 ? 3 : 2);
  gfx->setCursor(L.nameX, L.nameY);
  gfx->print(tn);
  char l[32];
  gfx->setTextSize(2);
  snprintf(l, sizeof(l), T(S_STREAK_FMT), pet.streak, pet.bestStreak);
  gfx->setCursor(L.nameX, L.statsY);
  gfx->print(l);
  snprintf(l, sizeof(l), T(S_POKEDEX_FMT),
           pet.dexCountIn(DEXV_COMPLETE, false, 1, DEX_COUNT), DEX_COUNT);
  gfx->setCursor(L.nameX, L.statsY + 24);
  gfx->print(l);
  snprintf(l, sizeof(l), T(S_PARTY_FMT), party.count());
  gfx->setCursor(L.nameX, L.statsY + 48);
  gfx->print(l);
  drawBdayChip();   // ANDROID FORK: nothing on the board

  // one row per region: its name and count, then the eight badges
  for (int r = 0; r < GYM_REGIONS; r++) {
    const int ry = L.rowsTop + r * L.rowPitch;
    int got = 0;
    for (int i = 0; i < TRAINER_GYMS; i++) got += pet.hasBadge(r, i, false) ? 1 : 0;
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(24, ry);
    gfx->print(TRAINER_SETS[r].region);
    snprintf(l, sizeof(l), "%d/%d", got, TRAINER_GYMS);
    gfx->setTextColor(got == TRAINER_GYMS ? UI_BAR_OK : UI_INK_SOFT);
    const int countX = 466 - 24 - (int)strlen(l) * 12;
    gfx->setCursor(countX, ry);
    gfx->print(l);
    // ANDROID FORK: who to beat next, in the colour of their type, beside the
    // count (polish Tier 2). Nothing once the champion has fallen.
    const int8_t next = uiNextLeader(r);
    if (next >= 0) {
      const Trainer &tr = TRAINER_SETS[r].list[next];
      const int nx = countX - 14 - (int)strlen(tr.name) * 12;
      if (nx > 24 + (int)strlen(TRAINER_SETS[r].region) * 12 + 12) {
        gfx->setTextColor(lerp565(typeColor(tr.type), UI_INK, 1, 4));
        gfx->setCursor(nx, ry);
        gfx->print(tr.name);
      }
    }
    const int by = ry + 16 + (L.rowPitch - 16) / 2;
    for (int i = 0; i < TRAINER_GYMS; i++) drawBadgeAt(r, i, 52 + i * 52, by);
  }
}

static void renderPlayerBadges() {
  // the player's name if they have set one, the generic title if not; either
  // way tapping it opens the keyboard
  const char *tn = pet.trainerName[0] ? pet.trainerName : T(S_TRAINER);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(tn) * 9, 40);
  gfx->print(tn);

  // Pages 1 and 2 are the other regions' ladders: name them, and drop the
  // avatar so the badges have the room. Only page 0 is "you".
  if (playerBadgeRegion != 0) {
    const char *rn = TRAINER_SETS[playerBadgeRegion].region;
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(rn) * 6, 120);
    gfx->print(rn);
  } else if (gShowAllAvatars) {          // emulator only: every avatar at once
    for (uint8_t i = 0; i < AVATAR_COUNT; i++)
      drawAvatar(i, 60 + (i % 4) * 88, 60 + (i / 4) * 60, 3);
  } else {
    drawAvatar(pet.avatar, CX - AVATAR_PX * 2, 72, 4);
    // the sprite alone is not always obvious at 16x16, so it is named
    const char *an = AVATARS[pet.avatar % AVATAR_COUNT].name;
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(1);
    gfx->setCursor(CX - (int)strlen(an) * 3, 143);
    gfx->print(an);
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setCursor(CX - (int)strlen(T(S_AVATAR_HINT)) * 3, 154);
    gfx->print(T(S_AVATAR_HINT));
  }

  // The real badges, 2x4. Unearned ones draw as a faint outline so the shape
  // of what is missing is still visible.
  for (int i = 0; i < TRAINER_GYMS; i++)
    drawBadgeAt(playerBadgeRegion, i, 140 + (i % 4) * 62, 188 + (i / 4) * 62);
  char l[32];
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  snprintf(l, sizeof(l), T(S_STREAK_FMT), pet.streak, pet.bestStreak);
  gfx->setCursor(CX - (int)strlen(l) * 6, 286);
  gfx->print(l);
  snprintf(l, sizeof(l), T(S_POKEDEX_FMT),
           pet.dexCountIn(DEXV_COMPLETE, false, 1, DEX_COUNT), DEX_COUNT);
  gfx->setCursor(CX - (int)strlen(l) * 6, 312);
  gfx->print(l);
  snprintf(l, sizeof(l), T(S_PARTY_FMT), party.count());
  gfx->setCursor(CX - (int)strlen(l) * 6, 338);
  gfx->print(l);
}

// The medals of the creature in front of you: the creature screen's second page.
static void renderPlayerMedals() {
  int got = 0;
  for (int i = 0; i < MED_COUNT; i++)
    if (pet.hasMedal(1 << i)) got++;
  char head[24];
  snprintf(head, sizeof(head), T(S_MEDALS_FMT), got, MED_COUNT);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(head) * 9, 44);
  gfx->print(head);

  for (int i = 0; i < MED_COUNT; i++) {
    int x = 46 + (i % 2) * 190, y = 96 + (i / 2) * 58;
    bool g = pet.hasMedal(1 << i);
    uiBoxDraw(x, y, 180, 48, 10, g ? UI_BAR_OK : UI_TRACK);
    gfx->setTextColor(g ? UI_BG_DAY : UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(x + (180 - (int)strlen(medalLabel(i)) * 12) / 2, y + 6);
    gfx->print(medalLabel(i));
    gfx->setTextSize(1);
    gfx->setCursor(x + (180 - (int)strlen(medalDesc(i)) * 6) / 2, y + 30);
    gfx->print(medalDesc(i));
  }
  char tot[28];
  snprintf(tot, sizeof(tot), T(S_MEDALS_TOTAL_FMT), pet.totalMedals);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(1);
  gfx->setCursor(CX - (int)strlen(tot) * 3, 344);
  gfx->print(tot);
}

// The trait's name. Indexed by the PERS_* value, in the same order as the enum,
// so there is no switch that could disagree with it.
const char *personalityName() {
  static const StrId NAMES[Pet::PERSONALITY_COUNT] = {
    S_PERS_BOLD, S_PERS_STURDY, S_PERS_BRISK, S_PERS_HARDY, S_PERS_EAGER, S_PERS_CALM,
  };
  return T(NAMES[pet.personality() % Pet::PERSONALITY_COUNT]);
}

// ---------------------------------------------------------------------------
// TODAY'S CARE CHECKLIST.
//
// NON-DESTRUCTIVE, and that is the whole design rather than a caveat. Every line
// is COMPUTED from state the save already holds, so:
//   * nothing new is written, no field is added, no migration exists to get wrong;
//   * the list resets itself with the day, because lastCareDay and the bars
//     already do;
//   * and there is deliberately NO REWARD. A reward would have to be marked as
//     claimed, which means a per-day persisted flag, which is the migration this
//     avoids -- and the fork this idea came from pays for its version by
//     CONSUMING A LIVING CREATURE, which is not a trade worth making. The value
//     here is answering "what does it need right now", and a checklist does that
//     without being a currency.
//
// Every check reads existing state rather than a separate "did you do X" counter.
struct GoalDef {
  StrId label;
  bool (*met)();
};
static bool goalCared()  { return pet.caredToday(); }
static bool goalFed()    { return pet.fullness >= 70; }
static bool goalClean()  { return pet.poops == 0 && pet.hygiene >= 70; }
static bool goalHappy()  { return pet.joy >= 70; }
static bool goalRested() { return pet.energy >= 70; }
static const GoalDef GOALS[] = {
  { S_GOAL_CARED,  goalCared  },
  { S_GOAL_FED,    goalFed    },
  { S_GOAL_CLEAN,  goalClean  },
  { S_GOAL_HAPPY,  goalHappy  },
  { S_GOAL_RESTED, goalRested },
};
#define GOAL_COUNT ((int)(sizeof(GOALS) / sizeof(GOALS[0])))
// Its metrics live up with the other layout constants; uiRowHeights() holds
// GOAL_ROW_H to the hard floor far above here.

// Published so a test can drive the firmware's own answers rather than
// re-implementing five predicates and proving only the transcription.
int uiGoalCount() { return GOAL_COUNT; }
bool uiGoalMet(int i) { return i >= 0 && i < GOAL_COUNT && GOALS[i].met(); }
int uiGoalsMet() {
  int n = 0;
  for (int i = 0; i < GOAL_COUNT; i++) if (GOALS[i].met()) n++;
  return n;
}

static void renderPlayerGoals() {
  const int done = uiGoalsMet();
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(T(S_GOALS)) * 9, 44);
  gfx->print(T(S_GOALS));
  char sub[24];
  snprintf(sub, sizeof(sub), T(S_GOALS_FMT), done, GOAL_COUNT);
  gfx->setTextColor(done == GOAL_COUNT ? UI_BAR_OK : UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(sub) * 6, 76);
  gfx->print(sub);

  for (int i = 0; i < GOAL_COUNT; i++) {
    const int ry = GOAL_ROW_Y(i);
    // As wide as the glass allows AT THIS HEIGHT, the same rule every other row
    // list here follows -- one width for all five would hang the last one's
    // corners off the bezel.
    const int half = uiSafeHalfWidthFor(ry, ry + GOAL_ROW_H) - 18;
    const int rx = CX - half;
    const bool met = GOALS[i].met();
    uiBoxDraw(rx, ry, half * 2, GOAL_ROW_H, 10, met ? UI_BAR_OK : UI_TRACK);
    // A tick or an empty box, so the state does not rest on colour alone -- the
    // filled green and the grey track are close in luminance and this screen has
    // to read for somebody who cannot tell them apart.
    const int bx = rx + 14, by = ry + GOAL_ROW_H / 2;
    if (met) {
      gfx->fillCircle(bx + 8, by, 9, UI_BG_DAY);
      gfx->drawLine(bx + 4, by, bx + 7, by + 4, UI_INK);
      gfx->drawLine(bx + 5, by, bx + 8, by + 4, UI_INK);
      gfx->drawLine(bx + 7, by + 4, bx + 13, by - 5, UI_INK);
      gfx->drawLine(bx + 8, by + 4, bx + 14, by - 5, UI_INK);
    } else {
      gfx->drawCircle(bx + 8, by, 9, UI_INK_SOFT);
    }
    const char *l = T(GOALS[i].label);
    gfx->setTextColor(met ? UI_BG_DAY : UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(bx + 30, by - 8);
    gfx->print(l);
  }
}

void renderStackColumn();   // the overview, then the medals and goals, as one column
void renderPlayer() {
  if (uiTall()) { renderStackColumn(); return; }
  uiPanelBg();
  renderPlayerBadges();

  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - strlen(T(S_BACK)) * 6, 392);
  gfx->print(T(S_BACK));
  uiChrome();
  gfx->flush();
}

// ANDROID FORK: the steps page (fork.h section 7), the medals screen's third.
// Square, like its two neighbours. Until the phone may count steps, the big
// number's place is the button that asks; with no sensor, it says so.
#define STEPS_ASK_Y 78
#define STEPS_ASK_H 50
bool forkStepsAskHit(int16_t x, int16_t y) {
  if (forkStepsStatus() != FORK_STEPS_OFF) return false;
  const int half = uiSafeHalfWidthFor(STEPS_ASK_Y, STEPS_ASK_Y + STEPS_ASK_H) - 18;
  // a little taller than drawn, as every small target here is
  return x >= CX - half && x <= CX + half && y >= STEPS_ASK_Y - 8 && y <= STEPS_ASK_Y + STEPS_ASK_H + 8;
}

static void renderForkSteps() {
  const uint32_t now = pet.lastSeenEpoch;
  const uint32_t today = forkStepsToday(now);
  const uint8_t status = forkStepsStatus();
  // The first time the page is seen, the phone asks for the permission (its
  // own dialog). Once per run; after that it is the button.
  static bool asked = false;
  if (!asked && status == FORK_STEPS_OFF) { asked = true; forkAskSteps(true); }

  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(FT(FS_STEPS_TITLE)) * 9, 40);
  gfx->print(FT(FS_STEPS_TITLE));

  char b[32];
  if (status == FORK_STEPS_ON) {
    snprintf(b, sizeof(b), "%lu", (unsigned long)today);
    gfx->setTextSize(5);
    gfx->setTextColor(UI_INK);
    gfx->setCursor(CX - (int)strlen(b) * 15, 84);
    gfx->print(b);
  } else {
    const char *l = FT(status == FORK_STEPS_OFF ? FS_STEPS_OFF : FS_STEPS_NONE);
    if (status == FORK_STEPS_OFF) {
      const int half = uiSafeHalfWidthFor(STEPS_ASK_Y, STEPS_ASK_Y + STEPS_ASK_H) - 18;
      uiBoxDraw(CX - half, STEPS_ASK_Y, half * 2, STEPS_ASK_H, 12, UI_BAR_WARN);
    }
    gfx->setTextSize(2);
    gfx->setTextColor(status == FORK_STEPS_OFF ? UI_INK : UI_INK_SOFT);
    gfx->setCursor(CX - (int)strlen(l) * 6, STEPS_ASK_Y + STEPS_ASK_H / 2 - 8);
    gfx->print(l);
  }

  // The day's milestones, ticked like the goals page's rows.
  const ForkState &st = forkData.st;
  const bool isToday = now && st.stepDay == now / 86400;
  for (int i = 0; i < FORK_STEP_MILES; i++) {
    const int ry = 140 + i * 44, rh = 38;
    const int half = uiSafeHalfWidthFor(ry, ry + rh) - 18;
    const bool met = isToday && ((st.stepMiles >> i) & 1);
    uiBoxDraw(CX - half, ry, half * 2, rh, 10, met ? UI_BAR_OK : UI_TRACK);
    const int bx = CX - half + 14, by = ry + rh / 2;
    if (met) {
      gfx->fillCircle(bx + 8, by, 9, UI_BG_DAY);
      gfx->drawLine(bx + 4, by, bx + 7, by + 4, UI_INK);
      gfx->drawLine(bx + 7, by + 4, bx + 13, by - 5, UI_INK);
    } else {
      gfx->drawCircle(bx + 8, by, 9, UI_INK_SOFT);
    }
    snprintf(b, sizeof(b), FT(FS_STEPS_FMT), (unsigned long)FORK_STEP_MILE[i]);
    gfx->setTextColor(met ? UI_BG_DAY : UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(bx + 30, by - 8);
    gfx->print(b);
  }

  gfx->setTextSize(2);
  gfx->setTextColor(UI_INK_SOFT);
  snprintf(b, sizeof(b), FT(FS_STEPS_GAIN_FMT), isToday ? st.stepJoy : 0, isToday ? st.stepBond : 0);
  gfx->setCursor(CX - (int)strlen(b) * 6, 280);
  gfx->print(b);
  snprintf(b, sizeof(b), FT(FS_STEPS_WILD_FMT), (unsigned)forkStepWildPct(now));
  gfx->setCursor(CX - (int)strlen(b) * 6, 304);
  gfx->print(b);
  snprintf(b, sizeof(b), FT(FS_STEPS_TOTAL_FMT), (unsigned long)st.stepsTotal);
  gfx->setTextColor(UI_INK);
  gfx->setCursor(CX - (int)strlen(b) * 6, 334);
  gfx->print(b);
  const char *rank = forkStepRankName(forkStepRankFor(st.stepsTotal));
  gfx->setTextColor(UI_BAR_WARN);
  gfx->setCursor(CX - (int)strlen(rank) * 6, 358);
  gfx->print(rank);
}

// ANDROID FORK: the album (fork.h section 13), the medals screen's pages after
// the steps page. Square like its neighbours, FORK_ALBUM_PER_PAGE lives a page,
// the most recent first: who it was, how it ended, its level and medals, and
// the days it hatched and left.
#define ALBUM_ROW_Y0 84
#define ALBUM_ROW_H  94
#define ALBUM_ROW_GAP 8
#define ALBUM_THUMB_BOX 80   // drawThumb()'s box, GAL_CELL, which is defined further down
static void renderForkAlbum(uint8_t page) {
  char b[40];
  const uint8_t pages = forkAlbumPages();
  if (pages > 1) snprintf(b, sizeof(b), "%s %u/%u", FT(FS_ALBUM_TITLE), page + 1, pages);
  else snprintf(b, sizeof(b), "%s", FT(FS_ALBUM_TITLE));
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(b) * 9, 40);
  gfx->print(b);
  if (!forkAlbumCount()) {
    gfx->setTextSize(2);
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setCursor(CX - (int)strlen(FT(FS_ALBUM_EMPTY)) * 6, 220);
    gfx->print(FT(FS_ALBUM_EMPTY));
    return;
  }
  for (int r = 0; r < FORK_ALBUM_PER_PAGE; r++) {
    ForkAlbumEntry e;
    if (!forkAlbumGet((uint16_t)(page * FORK_ALBUM_PER_PAGE + r), &e)) break;
    const int ry = ALBUM_ROW_Y0 + r * (ALBUM_ROW_H + ALBUM_ROW_GAP);
    const int half = uiSafeHalfWidthFor(ry, ry + ALBUM_ROW_H) - 14;
    const int x0 = CX - half;
    uiBoxDraw(x0, ry, half * 2, ALBUM_ROW_H, 14, UI_WHITE);
    const uint8_t *th = creatureThumb(e.dex, e.key);
    if (th) drawThumb(th, x0 + 6, ry + (ALBUM_ROW_H - ALBUM_THUMB_BOX) / 2, 2, false);
    else {
      snprintf(b, sizeof(b), "%d", e.dex);   // no art: the dex number, as everywhere
      gfx->setTextColor(UI_INK_SOFT);
      gfx->setTextSize(2);
      gfx->setCursor(x0 + 46 - (int)strlen(b) * 6, ry + ALBUM_ROW_H / 2 - 8);
      gfx->print(b);
    }
    const int tx = x0 + 6 + ALBUM_THUMB_BOX + 6, tw = x0 + half * 2 - 10 - tx;
    snprintf(b, sizeof(b), "%s%s", e.shiny ? "*" : "", e.nick[0] ? e.nick : DEX_TBL[e.dex].name);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize((int)strlen(b) * 12 <= tw ? 2 : 1);
    gfx->setCursor(tx, ry + 8);
    gfx->print(b);
    // how it ended, coloured as the ceremony was: a farewell is the good one
    snprintf(b, sizeof(b), "LV.%u %s", (unsigned)e.level, forkEndingName(e.ending));
    gfx->setTextColor(e.ending == FORK_END_FAREWELL ? UI_BAR_OK
                      : e.ending == FORK_END_RUNAWAY ? UI_BAR_BAD : UI_INK_SOFT);
    gfx->setTextSize((int)strlen(b) * 12 <= tw ? 2 : 1);
    gfx->setCursor(tx, ry + 30);
    gfx->print(b);
    snprintf(b, sizeof(b), FT(FS_ALBUM_MEDALS_FMT), (unsigned)e.medals);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(tx, ry + 52);
    gfx->print(b);
    char h[16], l[16];
    forkDayLabel(e.hatchDay, h, sizeof(h));
    forkDayLabel(e.leftDay, l, sizeof(l));
    snprintf(b, sizeof(b), "%s - %s", h, l);
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(1);
    gfx->setCursor(tx, ry + 76);
    gfx->print(b);
  }
}

static void renderMedalsPage(uint8_t pg) {
  if (pg == 0) renderPlayerGoals();
  else if (pg == MEDALS_PAGES && forkFeatures()) renderForkSteps();
  else if (pg > MEDALS_PAGES && forkFeatures()) renderForkAlbum((uint8_t)(pg - MEDALS_PAGES - 1));
  else renderPlayerMedals();
}

// The creature screen: today's checklist, and on the rim its medals.
void renderMedals() {
  if (uiTall()) { renderStackColumn(); return; }
  uiPanelBg();
  renderMedalsPage(medalsPage);

  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - strlen(T(S_BACK)) * 6, 392);
  gfx->print(T(S_BACK));
  uiChrome();
  gfx->flush();
}

// ---------- reaction test (trains SPEED) ----------
// The third training verb. The bag is a masher and the ball is a juggler, so
// this one is a reaction: a target appears somewhere on the panel and you tap
// it before it expires. The window shrinks as you go, which is what makes it
// read as speed rather than as endurance.
#define SPD_MS 15000UL       // session length
#define SPD_LIFE0 1100       // first target's window, ms
#define SPD_LIFE_MIN 380
#define SPD_R 46             // target radius

void spdSpawn() {
  // Keep the whole target inside the bezel: pick an angle and a radius that
  // leave SPD_R of margin, rather than a square that clips at the corners.
  int ang = random(360);
  int rad = random(150);
  float a = ang * 3.14159f / 180.0f;
  spdX = CX + (int)(cosf(a) * rad);
  spdY = CY + (int)(sinf(a) * rad);
  // ANDROID FORK: on a phone the HUD takes the top, so the same spread is
  // pressed into the rows below it (the bottom stays where it was).
  if (gameTall()) {
    const int lo = GAME_HUD_BOTTOM + SPD_R, top = CY - 150, bot = CY + 150;
    spdY = lo + (spdY - top) * (bot - lo) / (bot - top);
  }
  spdBorn = millis();
}

void startSpeedGame() {
  if (pet.isEgg() || pet.sleeping || pet.ceremony) return;
  spdOpen = true;
  spdUntil = deadlineIn(SPD_MS);
  spdOverUntil = 0;
  spdHits = 0;
  spdMisses = 0;
  spdGain = 0;
  spdNewHi = false;
  spdTier = forkTrainTier(pet.level());
  spdSpawn();
}

// ANDROID FORK: by tier (forkSpdLife()); tier 0 is the board's exact rule.
static uint16_t spdLife() { return forkSpdLife(spdTier, spdHits, SPD_LIFE0, SPD_LIFE_MIN); }
static int spdR() { return forkSpdRadius(spdTier, SPD_R); }

// For trainlevel_test: the window and radius the game is using right now, and
// where the bag hangs, in canvas pixels -- never numbers a test re-types.
int uiSpdLife() { return spdLife(); }
int uiSpdHitR() { return gameR(spdR() + 14); }
void uiSackBagRect(int *x, int *y, int *w, int *h) {
  const SackRect r = sackRect(0);
  *x = r.sx - r.bw / 2; *y = r.top; *w = r.bw; *h = r.bh;
}

bool spdTap(int16_t x, int16_t y) {
  if (spdOverUntil) return false;
  // where it is drawn, as big as it is drawn (gameY, gameR)
  const int hr = gameR(spdR() + 14);
  int dx = x - spdX, dy = y - gameY(spdY);
  if (dx * dx + dy * dy <= hr * hr) {
    gameBuzz(0);
    spdHits++;
    sfxPlay(SFX_TAP);
    spdSpawn();
    return true;
  }
  return false;
}

void renderSpeed() {
  uint32_t now = millis();
  drawGameScene();
  bool night = sceneNight();
  uint16_t ink = night ? UI_INK_NIGHT : UI_INK;

  if (spdOverUntil) {
    if (!deadlinePending(spdOverUntil)) { spdOpen = false; return; }
    char b[24];
    snprintf(b, sizeof(b), T(S_SCORE_FMT), spdHits);
    gfx->setTextColor(ink);
    gameTextC(b, 150, 4);
    char g[20];
    snprintf(g, sizeof(g), T(S_SPD_GAIN_FMT), spdGain);
    gfx->setTextColor(UI_BAR_WARN);
    gameTextC(g, 210, 3);
    if (spdNewHi && spdHits > 0) {
      gfx->setTextColor(UI_BAR_WARN);
      gameTextC(T(S_NEW_RECORD), 256, 2);
    } else {
      char r[20];
      snprintf(r, sizeof(r), T(S_RECORD_FMT), pet.spdHi);
      gfx->setTextColor(ink);
      gameTextC(r, 256, 2);
    }
    gfx->flush();
    return;
  }

  // session over?
  if (!deadlinePending(spdUntil)) {
    spdNewHi = (spdHits > pet.spdHi);
    spdGain = pet.trainSpeed(spdHits);
    sfxPlay(spdNewHi ? SFX_MEDAL : SFX_PLAY);
    spdOverUntil = deadlineIn(3500);
    gfx->flush();
    return;
  }
  // target expired?
  if (now - spdBorn > spdLife()) {
    spdMisses++;
    spdSpawn();
  }

  // the target, shrinking as its window runs out so the urgency is visible
  uint32_t age = now - spdBorn;
  int life = spdLife();
  int r = spdR() - (int)((uint32_t)spdR() * age / (life ? life : 1) / 2);
  if (r < 8) r = 8;
  r = gameR(r);
  const int ty = gameY(spdY);
  gfx->fillCircle(spdX, ty, r, UI_BAR_BAD);
  gfx->fillCircle(spdX, ty, r * 2 / 3, UI_WHITE);
  gfx->fillCircle(spdX, ty, r / 3, UI_BAR_BAD);

  if (gameTall()) {   // ANDROID FORK: the training games' one HUD
    drawGameHud(spdHits, pet.spdHi, -1, deadlineLeft(spdUntil), SPD_MS);
    drawTrainPay(spdTier);
    gfx->flush();
    return;
  }
  char b[12];
  snprintf(b, sizeof(b), "%u", spdHits);
  gfx->setTextColor(ink);
  gameTextC(b, 30, 4);
  // seconds left
  uint32_t left = (deadlineLeft(spdUntil) + 999) / 1000;
  snprintf(b, sizeof(b), "%us", (unsigned)left);
  gameTextC(b, 76, 2);
  gfx->flush();
}

// ---------- type quiz (joy and bond, no stat) ----------
//
// The fourth thing to do with a creature, and deliberately NOT a fourth stat
// trainer: the bag trains ATK, the reaction test SPE and the ball DEF. This one
// pays in joy and bond. It replaces the colour-sequence memory game; its
// score has its own checkpointed record because the scores are not comparable.
//
// One defending type is shown; three attacking types are offered and exactly
// one of them is super effective against it. 20 seconds for the whole game, or
// three mistakes. The score is the number of right answers.

bool memoOver = false;
uint32_t memoOverAt = 0;
uint8_t memoBest = 0;        // right answers this session (the score)
bool memoNewHi = false;
uint8_t memoGain = 0;
uint8_t quizDef = 0;                 // the defending type asked about
uint8_t quizOpt[QUIZ_OPTS];          // the three attacking types offered
uint8_t quizAns = 0;                 // which of them is the super effective one
uint8_t quizLives = QUIZ_LIVES;
uint32_t quizStartedAt = 0;
bool quizFlashing = false;
uint32_t quizFlashAt = 0;
int8_t quizPicked = -1;              // what was tapped, while that shows

// ONE answer for where an option is: the draw path and the tap path both ask.
// On a phone the column is spread down the canvas like every other game
// (gameY), each option keeping the board's width and growing in height.
void quizOptRect(int i, int *x, int *y, int *w, int *h) {
  const int top = gameY(QUIZ_OPT_Y(i));
  if (x) *x = CX - QUIZ_OPT_W / 2;
  if (y) *y = top;
  if (w) *w = QUIZ_OPT_W;
  if (h) *h = gameY(QUIZ_OPT_Y(i) + QUIZ_OPT_H) - top;
}
int quizOptAt(int16_t x, int16_t y) {
  for (int i = 0; i < QUIZ_OPTS; i++) {
    int bx, by, bw, bh;
    quizOptRect(i, &bx, &by, &bw, &bh);
    if (x >= bx && x < bx + bw && y >= by && y < by + bh) return i;
  }
  return -1;
}

// A question: a defending type (never the same twice in a row), one attacker
// that is super effective against it and two that are not, in random places.
// Every one of the 18 types has at least one weakness, so there is always one.
void quizNextQuestion() {
  uint8_t d;
  do { d = (uint8_t)random(TYPE_COUNT); } while (d == quizDef);   // 0xFF on a fresh game
  quizDef = d;
  uint8_t good[TYPE_COUNT], bad[TYPE_COUNT], ng = 0, nb = 0;
  for (uint8_t a = 0; a < TYPE_COUNT; a++) {
    if (TYPE_FX[a][d] > 10) good[ng++] = a;
    else bad[nb++] = a;
  }
  quizAns = (uint8_t)random(QUIZ_OPTS);
  const uint8_t right = good[random(ng)];
  const uint8_t b1 = bad[random(nb)];
  uint8_t b2;
  do { b2 = bad[random(nb)]; } while (b2 == b1);
  uint8_t k = 0;
  for (uint8_t i = 0; i < QUIZ_OPTS; i++)
    quizOpt[i] = (i == quizAns) ? right : (k++ == 0 ? b1 : b2);
  quizPicked = -1;
}

void startMemoGame() {
  if (pet.isEgg() || pet.sleeping || pet.ceremony) return;
  memoOpen = true;
  memoOver = false;
  memoBest = 0;
  memoNewHi = false;
  memoGain = 0;
  quizLives = QUIZ_LIVES;
  quizFlashing = false;
  quizDef = 0xFF;
  quizStartedAt = millis();
  quizNextQuestion();
}

// Ends the session and banks what was earned. Its own function because three
// paths reach it -- the clock, the third mistake, and walking away -- and the
// reward must be applied exactly once however it ended.
static void memoFinish() {
  if (memoOver) return;
  memoNewHi = (memoBest > pet.quizHi);
  memoGain = pet.playQuiz(memoBest);
  sfxPlay(memoNewHi && memoBest > 0 ? SFX_MEDAL : SFX_LEVEL);
  memoOver = true;
  memoOverAt = millis();
}

// Leaving early BANKS what was earned rather than voiding it, exactly as the
// other three do.
void leaveMemo() {
  memoFinish();
  memoOpen = false;
}

bool memoTap(int16_t x, int16_t y) {
  if (memoOver) return false;
  const uint32_t now = millis();
  if (now - quizStartedAt >= QUIZ_MS) {
    memoFinish();
    return true;
  }
  if (quizFlashing) return false;
  const int o = quizOptAt(x, y);
  if (o < 0) return false;
  quizPicked = (int8_t)o;
  quizFlashing = true;
  quizFlashAt = now;
  if (o == quizAns) {
    memoBest++;
    gameBuzz(0);
    sfxPlay(SFX_TAP);
  } else {
    gameBuzz(1);
    sfxPlay(SFX_DENY);
    if (quizLives) quizLives--;
  }
  return true;
}

void renderMemo() {
  const uint32_t now = millis();
  drawGameScene();
  const bool night = sceneNight();
  const uint16_t ink = night ? UI_INK_NIGHT : UI_INK;

  if (memoOver) {
    if (now - memoOverAt >= 3500) { memoOpen = false; gfx->flush(); return; }
    char b[24];
    snprintf(b, sizeof(b), T(S_MEMO_FMT), memoBest);
    gfx->setTextColor(ink);
    gameTextC(b, 150, 4);
    char g[22];
    snprintf(g, sizeof(g), T(S_PLUS_JOY_FMT), memoGain);
    gfx->setTextColor(C565(0xd4, 0x52, 0x7e));
    gameTextC(g, 210, 3);
    if (memoNewHi && memoBest > 0) {
      gfx->setTextColor(UI_BAR_WARN);
      gameTextC(T(S_NEW_RECORD), 256, 2);
    } else {
      char r[22];
      snprintf(r, sizeof(r), T(S_RECORD_FMT), pet.quizHi);
      gfx->setTextColor(ink);
      gameTextC(r, 256, 2);
    }
    gfx->flush();
    return;
  }

  if (now - quizStartedAt >= QUIZ_MS) {
    sfxPlay(SFX_PLAY);
    memoFinish(); gfx->flush(); return;
  }
  // The third mistake ends the quiz after its answer has been shown.
  if (quizFlashing && now - quizFlashAt >= QUIZ_FLASH_MS) {
    quizFlashing = false;
    if (!quizLives) { memoFinish(); gfx->flush(); return; }
    quizNextQuestion();
  }

  // the question
  gfx->setTextColor(ink);
  gameTextC(T(S_MEMO_WATCH), 62, 2);
  {
    // On a phone (gameY) the pill keeps its board size and moves down with
    // the rest of the layout; on the board every gameY() is the identity.
    const char *nm = typeName(quizDef);
    const int w = (int)strlen(nm) * 18 + 36;
    const int py = gameY(92);
    gfx->fillRoundRect(CX - w / 2, py, w, 52, 14, typeColor(quizDef));
    gfx->drawRoundRect(CX - w / 2, py, w, 52, 14, ink);
    gfx->setTextColor(typeColorIsLight(quizDef) ? UI_INK : UI_WHITE);
    gfx->setTextSize(3);
    gfx->setCursor(CX - (int)strlen(nm) * 9, py + 14);
    gfx->print(nm);
  }

  // the three answers; after a tap the right one turns green, a wrong pick red
  for (int i = 0; i < QUIZ_OPTS; i++) {
    int bx, by, bw, bh;
    quizOptRect(i, &bx, &by, &bw, &bh);
    const uint8_t t = quizOpt[i];
    uint16_t edge = ink;
    if (quizFlashing) {
      if (i == quizAns) edge = UI_BAR_OK;
      else if (i == quizPicked) edge = UI_BAR_BAD;
    }
    gfx->fillRoundRect(bx, by, bw, bh, 12, typeColor(t));
    gfx->drawRoundRect(bx, by, bw, bh, 12, edge);
    if (edge != ink) {
      gfx->drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 11, edge);
      gfx->drawRoundRect(bx + 2, by + 2, bw - 4, bh - 4, 10, edge);
      gfx->drawRoundRect(bx + 3, by + 3, bw - 6, bh - 6, 9, edge);
    }
    const char *nm = typeName(t);
    gfx->setTextColor(typeColorIsLight(t) ? UI_INK : UI_WHITE);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(nm) * 6, by + bh / 2 - 7);
    gfx->print(nm);
  }

  // the clock, the lives and the score
  const uint32_t left = QUIZ_MS - (now - quizStartedAt);
  const int tw = 200, tx = CX - tw / 2, ty = gameY(366);
  gfx->fillRoundRect(tx, ty, tw, 10, 4, UI_TRACK);
  const int fw = (int)((uint32_t)(tw - 4) * left / QUIZ_MS);
  if (fw > 0) gfx->fillRoundRect(tx + 2, ty + 2, fw, 6, 3, left < 5000 ? UI_BAR_BAD : UI_BAR_OK);
  for (int i = 0; i < QUIZ_LIVES; i++) {
    const int lx = CX - 70 + i * 22, ly = gameY(396);
    if (i < quizLives) gfx->fillCircle(lx, ly, 7, UI_BAR_BAD);
    else gfx->drawCircle(lx, ly, 7, ink);
  }
  char sc[8];
  snprintf(sc, sizeof(sc), "%u", memoBest);
  gfx->setTextColor(ink);
  gfx->setTextSize(3);
  gfx->setCursor(CX + 40, gameY(396) - 10);
  gfx->print(sc);
  char rec[22];
  snprintf(rec, sizeof(rec), T(S_REC_FMT), pet.quizHi);
  gameTextC(rec, 418, 1);
  gfx->flush();
}

// ---------- team select ----------
// Which creatures come to this fight. It exists because hard mode caps your
// team to the leader's size, so the difference between a sweep and a wipe is
// bringing the right type -- and the squad used to be simply whoever sat first
// in the party.

// candidate n: 0 = the live pet, 1..PARTY_SLOTS = banked members
bool pickExists(uint8_t n) {
  if (n == 0) return !pet.isEgg() && !forkAway(pet);   // ANDROID FORK: not while it is out
  return n <= PARTY_SLOTS && !party.slots[n - 1].empty();
}
uint8_t pickChosen() {
  uint8_t c = 0;
  for (uint8_t n = 0; n <= PARTY_SLOTS; n++)
    if (pickExists(n) && (squadMask & (1 << n))) c++;
  return c;
}
uint8_t pickCandidates() {
  uint8_t c = 0;
  for (uint8_t n = 0; n <= PARTY_SLOTS; n++)
    if (pickExists(n)) c++;
  return c;
}
// Trims the selection to the first `cap` candidates. The default used to be
// "everything", which with a live pet plus six banked is seven against a cap of
// six -- so the screen opened already invalid.
void pickDefault(uint8_t cap) {
  squadMask = 0;
  uint8_t taken = 0;
  for (uint8_t n = 0; n <= PARTY_SLOTS && taken < cap; n++)
    if (pickExists(n)) { squadMask |= (1 << n); taken++; }
}

// The full-height card: name across the top, the thumbnail at 3x on the
// left, level and typing beside it at a size that can be read.
static void drawPickCellTall(int x, int y, int w, int h, bool on, int16_t dex, uint32_t key,
                             uint16_t lvl, const char *nm, bool shiny) {
  uiBoxDrawL(x, y, w, h, 14, on ? UI_BG_DAY : UI_TRACK, on ? UI_INK : 0x8410);
  const uint8_t *th = creatureThumb(dex, key);
  const int body = y + 34;                 // under the name
  // The text column is as wide as the longest type name (8 characters at
  // size 2) with a margin to the border; the thumbnail is centred in what is
  // left. drawThumb() centres a sprite in an 80 px box at (x, y).
  const int tx = x + w - 10 - 8 * 12;
  if (th) drawThumb(th, (x + tx) / 2 - 40, (body + y + h) / 2 - 40, 3, !on);
  gfx->setTextColor(on ? UI_INK : 0x8410);
  gfx->setTextSize(2);
  char name[16];
  snprintf(name, sizeof(name), "%s", nm);
  const int maxChars = (w - 12 - 40) / 12;   // clear of the tick
  if ((int)strlen(name) > maxChars) name[maxChars] = 0;
  gfx->setCursor(x + 12, y + 12);
  gfx->print(name);
  char l[16];
  snprintf(l, sizeof(l), "Lv.%u", (unsigned)lvl);
  gfx->setCursor(tx, body + 6);
  gfx->print(l);
  if (shiny) gfx->print("*");
  const DexEntry &d = DEX_TBL[dex];
  gfx->setTextColor(on ? d.accent : 0x8410);
  gfx->setCursor(tx, body + 34);
  gfx->print(typeName(d.type1));
  if (d.type2 != T_NONE) {
    gfx->setCursor(tx, body + 58);
    gfx->print(typeName(d.type2));
  }
  if (on) {
    gfx->fillCircle(x + w - 22, y + 20, 13, UI_BAR_OK);
    gfx->setTextColor(UI_BG_DAY);
    gfx->setCursor(x + w - 27, y + 13);
    gfx->print("*");
  }
}

static void drawPickCell(uint8_t n, int x, int y, uint8_t capLvl, int w = 0, int h = 0) {
  bool on = (squadMask & (1 << n)) != 0;
  int16_t dex; uint16_t lvl; const char *nm; bool shiny; uint32_t key;
  if (n == 0) {
    dex = pet.speciesId; lvl = pet.level(); shiny = pet.shiny; key = forkCreatureKey(pet);
    nm = pet.nick[0] ? pet.nick : DEX_TBL[dex].name;
  } else {
    const PartyMon &m = party.slots[n - 1];
    dex = m.dex; lvl = m.level; shiny = m.shiny; key = monKey(m);
    nm = m.nick[0] ? m.nick : DEX_TBL[dex].name;
  }
  if (capLvl && lvl > capLvl) lvl = capLvl;   // show the level it will FIGHT at
  if (w) { drawPickCellTall(x, y, w, h, on, dex, key, lvl, nm, shiny); return; }
  uiBoxDrawL(x, y, PICK_CELL_W, PICK_CELL_H, 10, on ? UI_BG_DAY : UI_TRACK, on ? UI_INK : 0x8410);
  const uint8_t *th = creatureThumb(dex, key);
  if (th) drawThumb(th, x - 12, y - 6, 2, !on);
  gfx->setTextColor(on ? UI_INK : 0x8410);
  gfx->setTextSize(1);
  gfx->setCursor(x + 54, y + 14);
  gfx->print(nm);
  char l[16];
  snprintf(l, sizeof(l), "Lv.%u%s", (unsigned)lvl, shiny ? " *" : "");
  gfx->setCursor(x + 54, y + 30);
  gfx->print(l);
  // its typing is the whole reason you are on this screen
  const DexEntry &d = DEX_TBL[dex];
  gfx->setTextColor(on ? d.accent : 0x8410);
  gfx->setCursor(x + 54, y + 48);
  gfx->print(typeName(d.type1));
  if (d.type2 != T_NONE) {
    gfx->setCursor(x + 54, y + 60);
    gfx->print(typeName(d.type2));
  }
  if (on) {
    gfx->fillCircle(x + PICK_CELL_W - 16, y + 16, 9, UI_BAR_OK);
    gfx->setTextColor(UI_BG_DAY);
    gfx->setCursor(x + PICK_CELL_W - 19, y + 13);
    gfx->print("*");
  }
}

void renderPick() {
  const bool tall = uiTallFor(SCR_PICK);
  PickTallLayout TL = {};
  if (tall) TL = pickTall();
  uiPanelBg();
  uint8_t cap = squadCap(pickTrainer, pickHard);
  uint8_t top = 0;          // the level cap shown on each cell; 0 = uncapped
  char head[40];
  if (pickTrainer == PICK_LAN) {
    snprintf(head, sizeof(head), "%s: %s", T(S_LAN),
             lanWantHost ? T(S_LAN_HOST) : T(S_LAN_JOIN));
  } else {
    const Trainer &t = PICK_TRAINERS[pickTrainer];
    for (int k = 0; k < t.count; k++)
      if (t.team[k].level > top) top = t.team[k].level;
    snprintf(head, sizeof(head), "%s  Lv.%u x%u", t.name, top, t.count);
  }
  gfx->setTextColor(UI_INK);
  // the title a size up on the phone, when it fits the width
  const int hs = (tall && (int)strlen(head) * 18 <= 466 - 2 * PKT_X) ? 3 : 2;
  gfx->setTextSize(hs);
  gfx->setCursor(CX - (int)strlen(head) * 3 * hs, tall ? TL.titleY : 44);
  gfx->print(head);
  char sub[28];
  snprintf(sub, sizeof(sub), T(S_PICK_FMT), pickChosen(), cap);
  const int ss = tall ? 2 : 1;
  gfx->setTextSize(ss);
  // On the board this line is UI_TRACK, faint by design under a round bezel;
  // on the phone it is the count you are steering by, so it is ink.
  gfx->setTextColor(pickChosen() > cap ? UI_BAR_BAD : (tall ? UI_INK_SOFT : UI_TRACK));
  gfx->setCursor(CX - (int)strlen(sub) * 3 * ss, tall ? TL.subY : 68);
  gfx->print(sub);

  const uint8_t per = pickPerPage();
  uint8_t seen = 0, drawn = 0;
  for (uint8_t n = 0; n <= PARTY_SLOTS; n++) {
    if (!pickExists(n)) continue;
    if (seen++ < pickPage * per) continue;
    if (drawn >= per) break;
    int cx0, cy0, cw, ch;
    uiPickCellRect(drawn, &cx0, &cy0, &cw, &ch);
    if (tall) drawPickCell(n, cx0, cy0, top, cw, ch);
    else drawPickCell(n, cx0, cy0, top);
    drawn++;
  }

  bool ok = pickChosen() > 0 && pickChosen() <= cap;
  const int bs = tall ? 3 : 2;   // button label size
  int bx, by, bw, bh;
  uiPickButtonRect(false, &bx, &by, &bw, &bh);
  uiBoxDraw(bx, by, bw, bh, 12, UI_TRACK);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(bs);
  const char *bk = gPanelRound ? T(S_BACK) : T(S_BACK_BTN);   // a button says what it does
  gfx->setCursor(bx + (bw - (int)strlen(bk) * 6 * bs) / 2,
                 tall ? by + (bh - 8 * bs) / 2 : by + 14);
  gfx->print(bk);
  uiPickButtonRect(true, &bx, &by, &bw, &bh);
  uiBoxDraw(bx, by, bw, bh, 12, ok ? UI_BAR_OK : UI_TRACK);
  gfx->setTextColor(ok ? UI_BG_DAY : 0x8410);
  gfx->setTextSize(bs);
  gfx->setCursor(bx + (bw - (int)strlen(T(S_FIGHT)) * 6 * bs) / 2,
                 tall ? by + (bh - 8 * bs) / 2 : by + 14);
  gfx->print(T(S_FIGHT));
  uiChrome();
  gfx->flush();
}

void pickTap(int16_t x, int16_t y) {
  int bx, by, bw, bh;
  uiPickButtonRect(false, &bx, &by, &bw, &bh);
  if (y >= by && y <= by + bh && x >= bx && x <= bx + bw) {   // BACK
    sfxPlay(SFX_TAP);
    pickOpen = false;
    if (pickTrainer == PICK_LAN) { lanOpen = true; }
    else { gymOpen = true; }
    return;
  }
  uiPickButtonRect(true, &bx, &by, &bw, &bh);
  if (y >= by && y <= by + bh && x >= bx && x <= bx + bw) {
    uint8_t cap = squadCap(pickTrainer, pickHard);
    if (pickChosen() == 0 || pickChosen() > cap) return;   // GO stays inert
    sfxPlay(SFX_TAP);
    pickOpen = false;
    if (pickTrainer == PICK_LAN) {
      // The squad is chosen BEFORE the radio comes up, so what gets offered to
      // the peer is what the player picked -- lanOffer() builds lan.mine from
      // squadMask, and the fight is then rebuilt from lan.mine rather than from
      // the party (see startLinkBattle).
      lanOffer(lanWantHost);
      lanOpen = true;
      return;
    }
    // The fight has to be the one the picker just showed you. startTrainerBattle()
    // snapshots gymRegion into btlRegion, so handing the picker's own region back
    // to the chooser here is what keeps the cap you were shown, the leader you
    // were shown and the ladder the badge lands on all the same region -- without
    // giving the function a second source of truth to disagree with.
    gymRegion = pickRegion;
    startTrainerBattle(pickTrainer, pickHard);
    return;
  }
  const uint8_t per = pickPerPage();
  uint8_t seen = 0, drawn = 0;
  for (uint8_t n = 0; n <= PARTY_SLOTS; n++) {
    if (!pickExists(n)) continue;
    if (seen++ < pickPage * per) continue;
    if (drawn >= per) break;
    int cx0, cy0, cw, ch;
    uiPickCellRect(drawn, &cx0, &cy0, &cw, &ch);
    drawn++;
    if (x < cx0 || x > cx0 + cw || y < cy0 || y > cy0 + ch) continue;
    squadMask ^= (1 << n);
    sfxPlay(SFX_TAP);
    return;
  }
}

// ---------- LAN battle ----------
// Set when the radio would not start, so the refusal says that rather than
// "different version": a peer was never heard at all. Cleared on each offer.
static bool lanNoRadio = false;

// Pairing on a touch-only screen: one device hosts, the other joins, and the
// protocol does the rest. There is no MAC entry because there is no keyboard
// worth typing one on.
//
// THE LAN SCREEN, both shapes. On the board: the title at y 44, the status
// at 76 in size 1, HOST and JOIN as 286 x 56 rows at y 120 and 190, FIGHT or
// AGAIN as a 226 x 56 button at y 220, and a BACK hint at 392 answering below
// y 370. On a rectangle the title and status sit under the cutout at sizes 3
// and 2, the buttons go to the bottom at 100 px, nearest the thumb, with the
// lower one where FIGHT/AGAIN appear, and the rival's name fills the middle.
// Drawing, lanTap() and tall_test all read this.
struct LanLayout {
  bool tall;
  int titleY, titleS, msgY, msgS;
  int btnX, btnW, btnH, btnY[2];     // HOST, JOIN
  int actX, actW, actH, actY;        // FIGHT / AGAIN
  int peerY, peerS, vsY;             // READY; DONE puts the name at doneY
  int doneY;
  int backY, backTop;                // the BACK hint, and where its band starts
};
static LanLayout lanLayout() {
  LanLayout L;
  L.tall = uiTallFor(SCR_LAN);
  if (!L.tall) {
    L.titleY = 44; L.titleS = 2; L.msgY = 76; L.msgS = 1;
    L.btnX = 90; L.btnW = 286; L.btnH = 56; L.btnY[0] = 120; L.btnY[1] = 190;
    L.actX = 120; L.actW = 226; L.actH = 56; L.actY = 220;
    L.peerY = 130; L.peerS = 2; L.vsY = 150; L.doneY = 140;
    L.backY = 392; L.backTop = 370;
    return L;
  }
  L.titleS = 3; L.msgS = 2;
  L.titleY = gInsetTop + 40;
  L.msgY = L.titleY + 8 * L.titleS + 20;
  L.backY = gPanelH - gInsetBot - 40;
  L.backTop = L.backY - 24;
  L.btnX = L.actX = 20;
  L.btnW = L.actW = 466 - 40;
  L.btnH = L.actH = 100;
  L.btnY[1] = L.backTop - 16 - L.btnH;
  L.btnY[0] = L.btnY[1] - 24 - L.btnH;
  L.actY = L.btnY[1];
  // the rival's name and squad, centred between the status and the button
  L.peerS = 4;
  const int top = L.msgY + 8 * L.msgS, block = 8 * L.peerS + 20 + 16;
  L.peerY = top + (L.actY - top - block) / 2;
  L.vsY = L.peerY + 8 * L.peerS + 20;
  L.doneY = L.peerY + (block - 8 * L.peerS) / 2;
  return L;
}
void uiLanButtonRect(int i, int *x, int *y, int *w, int *h) {
  const LanLayout L = lanLayout();
  *x = L.btnX; *y = L.btnY[i]; *w = L.btnW; *h = L.btnH;
}
void uiLanActionRect(int *x, int *y, int *w, int *h) {
  const LanLayout L = lanLayout();
  *x = L.actX; *y = L.actY; *w = L.actW; *h = L.actH;
}
int uiLanBackTop() { return lanLayout().backTop; }
// A centred line at size s; on a rectangle it drops a size while too wide.
static void lanLine(const LanLayout &L, const char *t, int y, int s) {
  if (L.tall) while (s > 1 && (int)strlen(t) * 6 * s > 466 - 40) s--;
  gfx->setTextSize(s);
  gfx->setCursor(CX - (int)strlen(t) * 3 * s, y);
  gfx->print(t);
}
// A button's label, centred in its box: at size 2 on the board, 3 on a phone.
static void lanLabel(const LanLayout &L, const char *t, int x, int y, int w, int h) {
  int s = L.tall ? 3 : 2;
  while (s > 2 && (int)strlen(t) * 6 * s > w - 24) s--;
  gfx->setTextSize(s);
  if (L.tall) gfx->setCursor(x + (w - (int)strlen(t) * 6 * s) / 2, y + (h - 8 * s) / 2);
  else gfx->setCursor(CX - (int)strlen(t) * 6, y + 20);
  gfx->print(t);
}

// ANDROID FORK (12e): the phone's LAN screen while pairing over the network.
// A guest sees the hosts found so far, one row each in the HOST/JOIN column
// between the status and the bottom button, and TYPE AN ADDRESS in the bottom
// button's place (the phone's own dialog: the game's keyboard has no digits).
// A host sees its own address, which is what a guest types. Draw, tap and
// netlan_test all read uiLanHostRect().
static int lanHostRows(const LanLayout &L, int *top, int *rowH) {
  const int t = L.msgY + 8 * L.msgS + (L.tall ? 32 : 14);
  const int h = L.tall ? 96 : 40, gap = L.tall ? 16 : 6;
  const int bottom = L.actY - gap;
  int n = (bottom - t + gap) / (h + gap);
  if (n > NET_LIST_MAX) n = NET_LIST_MAX;
  if (n < 0) n = 0;
  if (top) *top = t;
  if (rowH) *rowH = h;
  return n;
}
bool uiLanHostRect(int i, int *x, int *y, int *w, int *h) {
  const LanLayout L = lanLayout();
  int top, rh;
  const int n = lanHostRows(L, &top, &rh);
  if (i < 0 || i >= n) return false;
  *x = L.btnX; *w = L.btnW; *h = rh;
  *y = top + i * (rh + (L.tall ? 16 : 6));
  return true;
}
static void lanNetDraw(const LanLayout &L) {
  if (forkNetAwaitingGuest(lan)) {
    char ip[24], l[40];
    if (forkNetMyAddress(ip, sizeof(ip))) {
      snprintf(l, sizeof(l), FT(FS_NET_ADDR_FMT), ip);
      gfx->setTextColor(UI_INK);
      lanLine(L, l, L.peerY, L.tall ? 3 : 2);
    }
    return;
  }
  ForkNetHost hs[NET_LIST_MAX];
  const uint8_t n = forkNetHosts(hs, NET_LIST_MAX);
  for (uint8_t i = 0; i < n; i++) {
    int x, y, w, h;
    if (!uiLanHostRect(i, &x, &y, &w, &h)) break;
    uiBoxDraw(x, y, w, h, 12, UI_BG_DAY);
    gfx->setTextColor(UI_INK);
    lanLabel(L, hs[i].name[0] ? hs[i].name : hs[i].addr, x, y, w, h);
  }
  if (!n) {
    gfx->setTextColor(UI_INK_SOFT);
    lanLine(L, FT(FS_NET_NONE), L.peerY, 2);
  }
  int ax, ay, aw, ah;
  uiLanActionRect(&ax, &ay, &aw, &ah);
  uiBoxDraw(ax, ay, aw, ah, 12, UI_BG_DAY);
  gfx->setTextColor(UI_INK);
  lanLabel(L, FT(FS_NET_TYPE), ax, ay, aw, ah);
}
// True when the tap was the list's (a host or TYPE AN ADDRESS).
static bool lanNetTap(int16_t x, int16_t y) {
  ForkNetHost hs[NET_LIST_MAX];
  const uint8_t n = forkNetHosts(hs, NET_LIST_MAX);
  for (uint8_t i = 0; i < n; i++) {
    int bx, by, bw, bh;
    if (!uiLanHostRect(i, &bx, &by, &bw, &bh)) break;
    if (x < bx || x > bx + bw || y < by || y > by + bh) continue;
    sfxPlay(SFX_TAP);
    forkNetJoin(hs[i].addr);   // forkNetPoll() says hello on the next frame
    return true;
  }
  int ax, ay, aw, ah;
  uiLanActionRect(&ax, &ay, &aw, &ah);
  if (x >= ax && x <= ax + aw && y >= ay && y <= ay + ah) {
    sfxPlay(SFX_TAP);
    forkNetAskAddress();
    return true;
  }
  return false;
}

// The status line under the title. One answer, for the drawing and tall_test.
const char *lanStatusText() {
  // ANDROID FORK (12e): a phone guest choosing a host, a phone host waiting
  if (forkNetChoosing(lan)) return FT(FS_NET_LOOKING);
  if (forkNetAwaitingGuest(lan)) return FT(FS_NET_WAIT_GUEST);
  switch (lan.state) {
    case LINK_HANDSHAKE:
    case LINK_LISTENING:
    case LINK_SQUADS:    return T(S_LAN_WAIT);
    case LINK_READY:     return T(S_LAN_READY);
    case LINK_REFUSED:   return T(lanNoRadio ? S_LAN_NORADIO : S_LAN_REFUSED);
    case LINK_LOST:      return T(S_LAN_GONE);
    case LINK_DONE:      return lan.youWon ? T(S_BTL_WIN) : T(S_BTL_LOSE);
    default:             return T(S_LAN_PICK);
  }
}
void renderLan() {
  const LanLayout L = lanLayout();
  uiPanelBg();
  gfx->setTextColor(UI_INK);
  lanLine(L, T(S_LAN), L.titleY, L.titleS);

  const char *msg = lanStatusText();
  const bool bad = lan.state == LINK_REFUSED || lan.state == LINK_LOST;
  // UI_TRACK is a bar's empty track: legible at size 1 on the board's small
  // panel, too faint for the phone's main line of news
  gfx->setTextColor(bad ? UI_BAR_BAD : (L.tall ? UI_INK_SOFT : UI_TRACK));
  lanLine(L, msg, L.msgY, L.msgS);

  if (forkNetChoosing(lan) || forkNetAwaitingGuest(lan)) {
    lanNetDraw(L);   // ANDROID FORK (12e): the host list, or our address
  } else if (lan.state == LINK_OFF || bad) {
    const char *lab[2] = { T(S_LAN_HOST), T(S_LAN_JOIN) };
    for (int i = 0; i < 2; i++) {
      int bx, by, bw, bh;
      uiLanButtonRect(i, &bx, &by, &bw, &bh);
      uiBoxDraw(bx, by, bw, bh, 12, UI_BG_DAY);
      gfx->setTextColor(UI_INK);
      lanLabel(L, lab[i], bx, by, bw, bh);
    }
  } else if (lan.state == LINK_READY) {
    char l[40];
    gfx->setTextColor(UI_INK);
    if (lan.peerName[0]) lanLine(L, lan.peerName, L.peerY, L.peerS);
    snprintf(l, sizeof(l), T(S_LAN_VS), lan.theirsN);
    lanLine(L, l, L.vsY, 2);
    int ax, ay, aw, ah;
    uiLanActionRect(&ax, &ay, &aw, &ah);
    uiBoxDraw(ax, ay, aw, ah, 12, UI_BAR_OK);
    gfx->setTextColor(UI_BG_DAY);
    if (L.tall) lanLabel(L, T(S_FIGHT), ax, ay, aw, ah);
    else {   // the board's FIGHT keeps the size its READY lines left set
      gfx->setCursor(CX - strlen(T(S_FIGHT)) * 6, 240);
      gfx->print(T(S_FIGHT));
    }
  } else if (lan.state == LINK_DONE) {
    // Both squads are still in hand on both devices, so going again costs one
    // packet -- there is nothing to re-exchange.
    gfx->setTextColor(UI_INK);
    if (lan.peerName[0]) lanLine(L, lan.peerName, L.doneY, L.peerS);
    int ax, ay, aw, ah;
    uiLanActionRect(&ax, &ay, &aw, &ah);
    uiBoxDraw(ax, ay, aw, ah, 12, UI_BG_DAY);
    gfx->setTextColor(UI_INK);
    lanLabel(L, T(S_LAN_REMATCH), ax, ay, aw, ah);
  }
  gfx->setTextColor(UI_INK_SOFT);
  if (gPanelRound) lanLine(L, T(S_BACK), L.backY, 2);   // the phone has its back arrow
  gfx->flush();
}

// Hands our chosen squad to the link, then announces.
// Leaving deliberately: tell the peer so it reports at once instead of sitting
// out the timeout, then free the radio -- it costs real current.
void lanLeave() {
  if (lan.live()) lan.sendBye();
  linkNowEnd();
  lan.state = LINK_OFF;
}

static void lanOffer(bool host) {
  // The squad is built BEFORE the radio is touched. What we advertise has to be
  // exactly what the player just chose in the picker, and that does not depend
  // on whether the radio comes up -- doing it the other way round meant a
  // failed radio skipped the squad entirely and left nothing to inspect.
  lan.begin(host, pet.trainerName);
  snprintf(lan.peerName, sizeof(lan.peerName), "%s", pet.trainerName);
  // ANDROID FORK (12f): plain species, never kept forms -- the peer may be a
  // board, and the link carries only species and stats (fork_adv.h).
  buildSquad(0, TRAINER_TEAM_MAX, squadMask, false);
  for (uint8_t i = 0; i < btlSquadN; i++) {
    LinkMon m;
    linkMonFrom(m, btlSquad[i]);
    lan.addMon(m);
  }
  lanNoRadio = false;
  forkNetRole(host, pet.trainerName);   // ANDROID FORK (12e): before the socket opens
  if (!linkNowBegin(&lan)) {          // no radio: say so rather than hanging
    lan.state = LINK_REFUSED;
    lanNoRadio = true;
    return;
  }
  // ANDROID FORK (12e): a phone guest has nobody to say hello to until it
  // picks a host from the list; forkNetPoll() starts it then.
  if (forkNetChoosing(lan)) return;
  // BOTH sides announce. Which of them ends up hosting is settled by id inside
  // the hello, so the buttons are only a preference -- two players who both tap
  // HOST still get a working fight instead of two authorities, and two who both
  // tap JOIN still get one instead of mutual silence.
  lan.start();
}

void lanTap(int16_t x, int16_t y) {
  if (forkNetChoosing(lan) && lanNetTap(x, y)) return;   // ANDROID FORK (12e)
  if (lan.state == LINK_OFF || lan.state == LINK_REFUSED ||
      lan.state == LINK_LOST) {
    for (int i = 0; i < 2; i++) {
      int bx, by, bw, bh;
      uiLanButtonRect(i, &bx, &by, &bw, &bh);
      if (x < bx || x > bx + bw || y < by || y > by + bh) continue;
      sfxPlay(SFX_TAP);
      lanWantHost = (i == 0);
      lanOpen = false;
      pickTrainer = PICK_LAN;
      pickHard = false;
      pickRegion = gymRegion;   // no ladder in a LAN fight; kept in step anyway
      pickPage = 0;
      pickDefault(squadCap(PICK_LAN, false));
      pickOpen = true;
      return;
    }
  } else if (lan.state == LINK_READY) {
    int ax, ay, aw, ah;
    uiLanActionRect(&ax, &ay, &aw, &ah);
    if (x >= ax && x <= ax + aw && y >= ay && y <= ay + ah) {
      sfxPlay(SFX_TAP);
      lanOpen = false;
      startLinkBattle();
      return;
    }
  } else if (lan.state == LINK_DONE) {
    int ax, ay, aw, ah;
    uiLanActionRect(&ax, &ay, &aw, &ah);
    if (x >= ax && x <= ax + aw && y >= ay && y <= ay + ah) {
      sfxPlay(SFX_TAP);
      lan.sendRematch();      // both sides go back to READY and tap FIGHT
      return;
    }
  }
  if (y > uiLanBackTop()) { lanLeave(); lanOpen = false; }   // back
}

// ---------- gym list ----------
void renderGyms() {
  uiPanelBg();
  const bool tall = uiTallFor(SCR_GYM);
  GymTallLayout TL = {};
  if (tall) TL = gymTall();
  // The ladder's own region in the title, since a vertical swipe moves between
  // three of them and "GYMS" alone would not say which you are looking at.
  char title[28];
  snprintf(title, sizeof(title), "%s %s", TRAINER_SETS[gymRegion % GYM_REGIONS].region,
           T(S_GYMS));
  gfx->setTextColor(UI_INK);
  const int tts = (tall && strlen(title) * 18 <= 400) ? 3 : 2;
  gfx->setTextSize(tts);
  gfx->setCursor(CX - (int)strlen(title) * 3 * tts, tall ? TL.titleY : 42);
  gfx->print(title);
  // The badge count used to sit here, directly behind the difficulty pill. The
  // region chooser already shows it per region, which is where you are choosing
  // from, so it was both redundant and in the way.
  // difficulty pill: hard caps YOUR team to the leader's size and level, so it
  // is a different ladder with its own badges rather than a damage multiplier
  const char *dif = T(gymHard ? S_HARD : S_EASY);
  int dw = (int)strlen(dif) * 12 + 48;      // wider as well as taller
  if (dw < 120) dw = 120;
  if (tall && dw < 220) dw = 220;
  const int difY = tall ? TL.difY : GYMDIF_Y, difH = tall ? TL.difH : GYMDIF_H;
  uiPillDraw(CX - dw / 2, difY, dw, difH, 12, gymHard ? UI_BAR_BAD : UI_TRACK);
  gfx->setTextColor(gymHard ? UI_BG_DAY : UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(dif) * 6, difY + (difH - 16) / 2);
  gfx->print(dif);

  const int perPage = gymRowsPerPage();
  for (int i = 0; i < perPage; i++) {
    uint8_t idx = gymPage * perPage + i;
    if (idx >= TRAINER_COUNT) break;
    const Trainer &t = TRAINERS[idx];
    int rx, y, rw, rh;
    gymRowRect(i, &rx, &y, &rw, &rh);
    bool done = pet.hasBadge(gymRegion, idx, gymHard);
    bool open_ = gymUnlocked(idx, gymHard);
    uiBoxDrawL(rx, y, rw, rh, 10, done ? UI_TRACK : UI_BG_DAY, open_ ? UI_INK : UI_TRACK);
    // the level of the strongest creature: the honest measure of the wall
    uint8_t top = 0;
    for (int k = 0; k < t.count; k++)
      if (t.team[k].level > top) top = t.team[k].level;
    char lv[16];
    snprintf(lv, sizeof(lv), "Lv.%u x%u", top, t.count);
    // Full height: the same four things at twice the size, the name on top
    // and the place and the wall along the bottom of the row.
    const int big = tall ? 3 : 2, small = tall ? 2 : 1;
    const int nameY = tall ? y + 12 : y + 8;
    const int subY = tall ? y + rh - 12 - 16 : y + 28;
    gfx->setTextColor(open_ ? UI_INK : UI_TRACK);
    gfx->setTextSize(big);
    gfx->setCursor(rx + 14, nameY);
    gfx->print(t.name);
    gfx->setTextSize(small);
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setCursor(rx + 14, subY);
    gfx->print(open_ ? t.place : T(S_LOCKED));
    gfx->setTextColor(done ? UI_BAR_OK : (open_ ? UI_INK : UI_TRACK));
    gfx->setCursor(rx + rw - 12 - (int)strlen(lv) * 6 * small, subY);
    gfx->print(lv);
    if (done) {
      gfx->setTextColor(UI_BAR_OK);
      gfx->setTextSize(tall ? 3 : 1);
      gfx->setCursor(rx + rw - (tall ? 34 : 26), nameY);
      gfx->print("*");
    }
  }
  int lx, ly, lw, lh;
  gymLanRect(&lx, &ly, &lw, &lh);
  uiBoxDraw(lx, ly, lw, lh, 11, UI_BG_DAY);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(lx + (lw - (int)strlen(T(S_LAN)) * 12) / 2, ly + (lh - 16) / 2);
  gfx->print(T(S_LAN));
  uiChrome();
  gfx->flush();
}

// The region pill under a waiting egg. Tapping it cycles; Pet::setRegion swaps
// the egg to that region's creature, keeping the rarity it was granted and
// remembering each region's answer so flipping back and forth is not a re-roll.
#define EGGREG_X 133
#define EGGREG_Y 374
#define EGGREG_W 200
#define EGGREG_H 34
// The hit area is BIGGER than the pill, like the BOX button and the battle
// grid, and for the same reason: a 34 px target is under UI_TAP_MIN and a
// finger is not a stylus.
//
// The guard band matters more than the padding. Missing this pill fell through
// to pet.eggTap(), and THREE taps hatch the egg -- so fumbling at the region
// selector hatched the very egg you were trying to re-aim. A near miss now
// does nothing at all, which is the correct answer for a control whose
// neighbour is irreversible.
#define EGGREG_PAD 16
#define EGGREG_GUARD 14

static void drawEggRegion() {
  char l[24];
  snprintf(l, sizeof(l), "%s >", pet.regionName());
  uiBoxDraw(EGGREG_X, EGGREG_Y, EGGREG_W, EGGREG_H, 10, UI_WHITE);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(EGGREG_X + (EGGREG_W - (int)strlen(l) * 12) / 2, EGGREG_Y + 9);
  gfx->print(l);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(1);
  gfx->setCursor(CX - (int)strlen(T(S_EGG_REGION)) * 3, EGGREG_Y + EGGREG_H + 6);
  gfx->print(T(S_EGG_REGION));
}

// True if the tap was on the region pill, so the egg does not also get cracked.
// The egg's region pill: its graphic, and the area that actually accepts a tap.
// Exposed so a test can prove the second is bigger than the first and that a
// near miss does not reach pet.eggTap().
void uiEggPillRect(int *x, int *y, int *w, int *h, bool hitArea) {
  int pad = hitArea ? EGGREG_PAD : 0;
  if (x) *x = EGGREG_X - pad;
  if (y) *y = EGGREG_Y - pad;
  if (w) *w = EGGREG_W + 2 * pad;
  if (h) *h = EGGREG_H + 2 * pad;
}

// 1 = cycled the region, -1 = a near miss that must NOT reach the egg, 0 = not
// ours at all.
static int eggRegionTap(int16_t x, int16_t y) {
  if (!pet.isEgg()) return 0;
  int inset = EGGREG_PAD, guard = EGGREG_PAD + EGGREG_GUARD;
  bool hit = x >= EGGREG_X - inset && x <= EGGREG_X + EGGREG_W + inset &&
             y >= EGGREG_Y - inset && y <= EGGREG_Y + EGGREG_H + inset;
  if (hit) {
    pet.setRegion(nextAvailableRegion(pet.region));
    sfxPlay(SFX_TAP);
    return 1;
  }
  bool near = x >= EGGREG_X - guard && x <= EGGREG_X + EGGREG_W + guard &&
              y >= EGGREG_Y - guard && y <= EGGREG_Y + EGGREG_H + guard;
  if (near) { sfxPlay(SFX_DENY); return -1; }
  return 0;
}

// The region chooser used by the Pokedex and the gym ladder. Each row carries
// its own progress, so the screen answers "where am I up to" as well as "where
// do I want to go".
#define RPICK_X 74
#define RPICK_W 318
#define RPICK_H 62
#define RPICK_Y(i) (108 + (i) * 72)
// The page dots sit BETWEEN the last row and the LAN button, not over it.
// They used to be at y=366, which is inside the LAN button (336..380) and on
// top of its label -- invisible until a region chooser had more than one page,
// so it appeared the moment Sinnoh made GYM_REGIONS 4 and went unnoticed
// because swipe_test drives the paging and never looks at the pixels.
#define RPICK_DOTS_Y 325
#define RPICK_DOT_R 5
// Guards, not decoration: both of these are the collision that shipped, and a
// static_assert is the only check that cannot be forgotten when somebody moves
// a button. The dots must clear the LAN button below and the last row above.
static_assert(RPICK_DOTS_Y + RPICK_DOT_R < LANBTN_Y,
              "the region-chooser page dots overlap the LAN button");
static_assert(RPICK_DOTS_Y - RPICK_DOT_R > RPICK_Y(RPICK_PER_PAGE - 1) + RPICK_H,
              "the region-chooser page dots overlap the last region row");

// How many regions this mode lists. Gyms genuinely only exist for three
// (GYM_REGIONS); the Pokedex and the starter screen list every REAL region,
// which is GAL_REGIONS -- REGION_COUNT minus the ALL pseudo-region.
//
// This used to be GYM_REGIONS for ALL THREE MODES, with the names read out of
// TRAINER_SETS -- a trainer table driving the Pokedex chooser. So the moment
// Sinnoh landed it had no row, while the gallery's vertical swipe cycled it
// happily: built, reachable, and looking absent. That is the exact failure the
// chooser was added to prevent.
uint8_t rpickRegions(uint8_t mode) {
  return (mode == RPICK_FOR_GYMS) ? (uint8_t)GYM_REGIONS : (uint8_t)GAL_REGIONS;
}

// At full height: the title at the top, then up the bottom edge the tile
// dots, BACK, LAN BATTLE (gyms only) and the page dots, and the regions as a
// tallList() between. Draw, tap and the tests all ask this.
struct RpickTallLayout {
  int titleY, dotsY, backY, backTop, lanX, lanY, lanW, lanH;
  TallList rows;
};
static uint8_t rpickScreen(uint8_t mode) {
  return mode == RPICK_FOR_START ? SCR_REGION
       : mode == RPICK_FOR_DEX ? SCR_DEXPICK : SCR_GYMPICK;
}
static bool rpickTall(uint8_t mode) { return uiTallFor(rpickScreen(mode)); }
static RpickTallLayout rpickTallLayout(uint8_t mode) {
  RpickTallLayout L = {};
  int navY, dotY;
  uiBottomNav(&navY, &dotY);
  L.titleY = gInsetTop + 26;
  int above = dotY - 24;                      // the bottom of what is above the tile dots
  if (mode != RPICK_FOR_START) {              // first boot has nowhere to go back to
    L.backY = above - 16;
    L.backTop = L.backY - 24;
    above = L.backTop;
  }
  if (mode == RPICK_FOR_GYMS) {
    L.lanW = 300; L.lanH = 72;
    L.lanX = 233 - L.lanW / 2;
    L.lanY = above - 8 - L.lanH;
    above = L.lanY;
  }
  L.dotsY = above - 24;
  L.rows = tallList(rpickRegions(mode), L.titleY + 56, L.dotsY - 20, 110);
  return L;
}
// Regions per view: the board's three, or as many as the canvas gives.
uint8_t rpickPerPage(uint8_t mode) {
  return rpickTall(mode) ? (uint8_t)rpickTallLayout(mode).rows.rows : RPICK_PER_PAGE;
}
static void rpickRowRect(uint8_t mode, int row, int *x, int *y, int *w, int *h) {
  if (rpickTall(mode)) {
    const TallList R = rpickTallLayout(mode).rows;
    *x = TL_X; *y = R.top + row * R.pitch; *w = TL_W; *h = R.h;
    return;
  }
  *x = RPICK_X; *y = RPICK_Y(row); *w = RPICK_W; *h = RPICK_H;
}
// LAN BATTLE on the gym chooser, and where BACK starts, in both shapes.
void rpickLanRect(int *x, int *y, int *w, int *h) {
  if (rpickTall(RPICK_FOR_GYMS)) {
    const RpickTallLayout L = rpickTallLayout(RPICK_FOR_GYMS);
    *x = L.lanX; *y = L.lanY; *w = L.lanW; *h = L.lanH;
    return;
  }
  *x = LANBTN_X; *y = LANBTN_Y; *w = LANBTN_W; *h = LANBTN_H;
}
int rpickBackTop(uint8_t mode) {
  return rpickTall(mode) ? rpickTallLayout(mode).backTop : 380;
}

uint8_t rpickPageCount(uint8_t mode) {
  uint8_t n = rpickRegions(mode);
  const uint8_t per = rpickPerPage(mode);
  uint8_t p = (uint8_t)((n + per - 1) / per);
  return p ? p : 1;
}

// The chooser WRAPS rather than closing off the end, unlike the other paged
// screens. It is the root of its own screen, and at first boot there is
// nowhere to go back to at all -- exiting would strand the player before they
// have chosen anything.
// Which chooser is on the panel, or 0xFF for none. THE single answer: the
// swipe handler and swipe_test both ask this rather than each deciding.
uint8_t rpickModeNow() {
  switch (uiCurrentScreen()) {
    case SCR_REGION:  return RPICK_FOR_START;
    case SCR_DEXPICK: return RPICK_FOR_DEX;
    case SCR_GYMPICK: return RPICK_FOR_GYMS;
    default: return 0xFF;
  }
}

static bool rpickSwipe(int dir) {
  uint8_t mode = rpickModeNow();
  if (mode == 0xFF) return false;
  uint8_t pages = rpickPageCount(mode);
  int p = (int)rpickPage + (dir > 0 ? -1 : 1);
  if (p < 0) p = pages - 1;
  if (p >= pages) p = 0;
  rpickPage = (uint8_t)p;
  sfxPlay(SFX_TAP);
  return true;
}

static void renderRegionPick(uint8_t mode) {
  bool forGyms = (mode == RPICK_FOR_GYMS);
  uint8_t nreg = rpickRegions(mode);
  uint8_t pages = rpickPageCount(mode);
  if (rpickPage >= pages) rpickPage = 0;
  const uint8_t per = rpickPerPage(mode);
  uint8_t first = (uint8_t)(rpickPage * per);
  const bool tall = rpickTall(mode);
  RpickTallLayout TL = {};
  if (tall) TL = rpickTallLayout(mode);
  uiPanelBg();
  char ttl[40];
  if (mode == RPICK_FOR_START) snprintf(ttl, sizeof(ttl), "%s", T(S_CHOOSE_REGION));
  else if (forGyms) snprintf(ttl, sizeof(ttl), "%s", T(S_GYMS));
  else snprintf(ttl, sizeof(ttl), T(S_POKEDEX_FMT),
                pet.dexCountIn(DEXV_COMPLETE, false, 1, DEX_COUNT), DEX_COUNT);
  gfx->setTextColor(UI_INK);
  const int tts = (tall && strlen(ttl) * 18 <= 400) ? 3 : 2;
  gfx->setTextSize(tts);
  gfx->setCursor(CX - (int)strlen(ttl) * 3 * tts, tall ? TL.titleY : 48);
  gfx->print(ttl);

  for (uint8_t row = 0; row < per; row++) {
    uint8_t i = (uint8_t)(first + row);
    if (i >= nreg) break;
    int rx, y, rw, rh;
    rpickRowRect(mode, row, &rx, &y, &rw, &rh);
    // The sprite pack is the gate. A region without it is drawn GREYED with a
    // reason rather than dropped from the list: hiding it would say "this
    // region does not exist" when what we mean is "download its pack".
    //
    // AND THAT NOW INCLUDES THE GYMS. This read `forGyms || regionAvailable(i)`,
    // so a ladder was always enterable whether its pack was on the card or not --
    // the rule was enforced for the Pokedex and the egg pool and not for its twin,
    // which is the shape CLAUDE.md keeps warning about. The cost was a gym leader
    // opening with a bare dex NUMBER where a creature should be, which trainers.h
    // calls out as the one thing that must not happen. Alola could already do it;
    // Galar and Paldea would have made it ordinary.
    //
    // It fails in the safe direction: gRegionArt defaults to ALL SET, so a board
    // with no card at all keeps every ladder exactly as before.
    bool open = regionAvailable(i);
    uiBoxDrawL(rx, y, rw, rh, 12, open ? UI_WHITE : UI_BG_DAY, open ? UI_INK : UI_TRACK);
    const char *nm = forGyms ? TRAINER_SETS[i].region : REGIONS[i].name;
    gfx->setTextColor(open ? UI_INK : UI_TRACK);
    gfx->setTextSize(3);
    gfx->setCursor(rx + 18, tall ? y + (rh - 24) / 2 : y + 12);
    gfx->print(nm);
    // At first boot there is no subtitle: naming the starter here would give
    // away the next screen, and the counts the other two modes show would all
    // read zero on a new save anyway.
    char sub[28];
    sub[0] = 0;
    if (!open)
      snprintf(sub, sizeof(sub), "%s", T(S_NEED_PACK));
    else if (mode == RPICK_FOR_GYMS)
      snprintf(sub, sizeof(sub), T(S_BADGES_FMT), pet.badgeCountIn(i, gymHard));
    else if (mode == RPICK_FOR_DEX)
      snprintf(sub, sizeof(sub), "%u/%u",
               pet.dexCountIn(DEXV_COMPLETE, false, REGIONS[i].lo, REGIONS[i].hi),
               (unsigned)(REGIONS[i].hi - REGIONS[i].lo + 1));
    if (sub[0]) {
      gfx->setTextColor(UI_INK_SOFT);
      gfx->setTextSize(2);
      gfx->setCursor(rx + rw - 18 - (int)strlen(sub) * 12, tall ? y + (rh - 16) / 2 : y + 22);
      gfx->print(sub);
    } else if (tall && mode == RPICK_FOR_START) {
      // ANDROID FORK: on the phone a first boot shows each region's starters
      // at the row's right, so the region is chosen knowing what it offers.
      // The board keeps its bare names (see above).
      const int sc = rh >= 88 ? 2 : 1, cell = 40 * sc + 4;
      const uint8_t n = starterCountShown(i);
      for (uint8_t k = 0; k < n; k++) {
        const uint8_t *th = thumbs.get(starterOf(i, k));
        if (th) drawThumbCentred(th, rx + rw - 10 - cell * (n - k) + cell / 2, y + rh / 2, sc);
      }
    }
  }
  if (mode == RPICK_FOR_START) {          // the random starter from any region
    const char *rl = T(S_STARTER_RANDOM);
    uiBoxDraw(LANBTN_X, LANBTN_Y, LANBTN_W, LANBTN_H, 11, UI_WHITE);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(rl) * 6, LANBTN_Y + 14);
    gfx->print(rl);
  }
  if (forGyms) {
    int lx, ly, lw, lh;
    rpickLanRect(&lx, &ly, &lw, &lh);
    uiBoxDraw(lx, ly, lw, lh, 11, UI_BG_DAY);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(CX - strlen(T(S_LAN)) * 6, ly + (lh - 16) / 2);
    gfx->print(T(S_LAN));
  }
  // dots: which page of regions this is. Not on the phone, where the
  // scrollbar says it (polish Tier 2).
  if (pages > 1 && !tall) {
    int total = pages * 16 - 8;
    for (uint8_t d = 0; d < pages; d++) {
      int cx = CX - total / 2 + d * 16;
      const int dy = tall ? TL.dotsY : RPICK_DOTS_Y;
      if (d == rpickPage) gfx->fillCircle(cx, dy, RPICK_DOT_R, UI_INK);
      else gfx->drawCircle(cx, dy, RPICK_DOT_R, UI_TRACK);
    }
  }
  if (mode != RPICK_FOR_START) {          // first boot has nowhere to go back to
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(2);
    gfx->setCursor(CX - strlen(T(S_BACK)) * 6, tall ? TL.backY : 392);
    if (gPanelRound) gfx->print(T(S_BACK));   // the phone has the tab bar and Back
  }
  uiChrome();
  gfx->flush();
}

// Returns the region tapped, or -1. Takes the mode because the row on screen is
// an offset into the current page, not the region index -- and because a region
// whose sprite pack is missing must not be selectable, which is the whole point
// of the gate. The chooser still SHOWS it, greyed, saying why.
// Where a region-chooser row is, so a test can tap one without restating the
// geometry. Same reason uiMenuRowCenterY() and uiTrainRowTop() exist.
// They answer for the chooser on the panel now (the gyms' when none is), so
// the same test drives either shape.
static uint8_t rpickModeOrGyms() { uint8_t m = rpickModeNow(); return m == 0xFF ? RPICK_FOR_GYMS : m; }
int uiRegionRowCenterY(int row) {
  int x, y, w, h;
  rpickRowRect(rpickModeOrGyms(), row, &x, &y, &w, &h);
  return y + h / 2;
}
int uiRegionRowX() {
  int x, y, w, h;
  rpickRowRect(rpickModeOrGyms(), 0, &x, &y, &w, &h);
  return x + w / 2;
}
int uiRegionRowsPerPage() { return rpickPerPage(rpickModeOrGyms()); }

int regionPickTap(int16_t x, int16_t y, uint8_t mode) {
  uint8_t nreg = rpickRegions(mode);
  const uint8_t per = rpickPerPage(mode);
  for (uint8_t row = 0; row < per; row++) {
    uint8_t i = (uint8_t)(rpickPage * per + row);
    if (i >= nreg) break;
    int rx, ry, rw, rh;
    rpickRowRect(mode, row, &rx, &ry, &rw, &rh);
    if (x < rx || x > rx + rw) return -1;
    if (y >= ry && y <= ry + rh) {
      // Every mode, gyms included -- the draw path greys the row, so the tap path
      // has to refuse it or the two disagree and a greyed row still works.
      if (!regionAvailable(i)) {
        sfxPlay(SFX_DENY);      // locked: say no out loud rather than do nothing
        return -1;
      }
      return i;
    }
  }
  return -1;
}

// ---------- level-up learn prompt ----------
static void renderLearnTall() {
  const LearnTallLayout L = learnTall();
  uiPanelBg();
  uint8_t mv = pet.learnOffer();
  char head[40];
  const char *nm = pet.nick[0] ? pet.nick : DEX_TBL[pet.speciesId].name;
  snprintf(head, sizeof(head), T(S_LEARN_Q), nm);
  const int hs = (int)strlen(head) * 12 <= LT_W ? 2 : 1;
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(hs);
  gfx->setCursor(CX - (int)strlen(head) * 3 * hs, L.headY);
  gfx->print(head);
  // the offer as a full row, highlighted: its type, STAB and power are what
  // the choice turns on
  drawMoveRowAt(LT_X, L.offerY, LT_W, L.offerH, mv, true, pet.speciesId, true);
  int rx, ry, rw, rh;
  for (int i = 0; i < MOVE_SLOTS; i++) {
    uiLearnRowRect(i, &rx, &ry, &rw, &rh);
    drawMoveRowAt(rx, ry, rw, rh, pet.moves[i], false, pet.speciesId, true);
  }
  uiLearnSkipRect(&rx, &ry, &rw, &rh);
  uiBoxDraw(rx, ry, rw, rh, 12, UI_TRACK);
  const int ss = (int)strlen(T(S_LEARN_SKIP)) * 18 <= rw - 24 ? 3 : 2;
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(ss);
  gfx->setCursor(CX - (int)strlen(T(S_LEARN_SKIP)) * 3 * ss, ry + (rh - 8 * ss) / 2);
  gfx->print(T(S_LEARN_SKIP));
  gfx->flush();
}

void renderLearn() {
  if (uiTallFor(SCR_LEARN)) { renderLearnTall(); return; }
  uiPanelBg();
  uint8_t mv = pet.learnOffer();
  char head[40];
  const char *nm = pet.nick[0] ? pet.nick : DEX_TBL[pet.speciesId].name;
  snprintf(head, sizeof(head), T(S_LEARN_Q), nm);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(1);
  gfx->setCursor(CX - (int)strlen(head) * 3, 48);
  gfx->print(head);
  gfx->setTextColor(DEX_TBL[pet.speciesId].accent);
  const char *move = moveName(mv);
  int moveSize = strlen(move) <= 17 ? 3 : 2;
  gfx->setTextSize(moveSize);
  gfx->setCursor(CX - (int)strlen(move) * moveSize * 3, moveSize == 3 ? 66 : 72);
  gfx->print(move);

  for (int i = 0; i < MOVE_SLOTS; i++) drawMoveRow(LEARN_ROW_Y(i), pet.moves[i], false, pet.speciesId);

  uiBoxDraw(70, LEARN_SKIP_Y, 326, 44, 12, UI_TRACK);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - strlen(T(S_LEARN_SKIP)) * 6, LEARN_SKIP_Y + 14);
  gfx->print(T(S_LEARN_SKIP));
  gfx->flush();
}

// pagina 2: medallas con etiqueta descriptiva
void renderCardMedals() {
  int got = 0;
  for (int i = 0; i < MED_COUNT; i++)
    if (pet.hasMedal(1 << i)) got++;
  char head[20];
  snprintf(head, sizeof(head), T(S_MEDALS_FMT), got, MED_COUNT);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(head) * 9, 48);
  gfx->print(head);

  for (int i = 0; i < MED_COUNT; i++) {
    int x = 28 + (i % 2) * 206, y = 104 + (i / 2) * 54;
    bool g = pet.hasMedal(1 << i);
    gfx->fillRoundRect(x, y, 196, 44, 10, g ? UI_BAR_OK : UI_TRACK);
    if (g) {  // marca de conseguida
      gfx->fillCircle(x + 22, y + 22, 11, UI_BG_DAY);
      gfx->setTextColor(UI_BAR_OK);
      gfx->setTextSize(2);
      gfx->setCursor(x + 16, y + 13);
      gfx->print("v");
    }
    gfx->setTextColor(g ? UI_BG_DAY : 0x8410);
    gfx->setTextSize(2);
    gfx->setCursor(x + 44, y + 14);
    gfx->print(medalDesc(i));
  }
}

// pagina 3: progreso (nivel, evolucion, descuidos) — saca a la luz mecanicas
// que antes eran invisibles (cuanto falta para subir/evolucionar y por que)
void renderCardProgress() {
  const DexEntry &d = DEX_TBL[pet.speciesId];
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(T(S_PROGRESS)) * 9, 44);
  gfx->print(T(S_PROGRESS));

  // nivel grande
  char lv[10];
  snprintf(lv, sizeof(lv), T(S_LVL_FMT), pet.level());
  gfx->setTextSize(5);
  gfx->setCursor(CX - strlen(lv) * 15, 86);
  gfx->print(lv);

  // barra de progreso al siguiente nivel (1 nivel = 60 min de juego; the
  // speed setting decides how many real minutes that is)
  uint8_t into = pet.ageMinutes % MINUTES_PER_LEVEL;
  int bx = 93, bw = 280, by = 158, bh = 22;
  gfx->fillRoundRect(bx, by, bw, bh, 6, UI_TRACK);
  int fw = (bw - 4) * into / MINUTES_PER_LEVEL;
  if (fw > 0) gfx->fillRoundRect(bx + 2, by + 2, fw, bh - 4, 5, UI_BAR_OK);
  char nx[26];
  snprintf(nx, sizeof(nx), T(S_NEXT_LVL_FMT),
           (unsigned)pet.realMinutesToNextLevel(), pet.level() + 1);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - strlen(nx) * 6, by + 32);
  gfx->print(nx);

  // estado de evolucion
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setCursor(CX - strlen(T(S_EVO_LABEL)) * 6, 230);
  gfx->print(T(S_EVO_LABEL));
  char evoBuf[28];
  const char *evo;
  uint16_t evoCol = UI_INK;
  if (d.evolvesTo == 0) {
    evo = T(S_FINAL_FORM);
  } else {
    // The SAME sum canEvolveNow() uses -- including the day owed for retiring
    // the previous creature early. A card that left evoPenalty() out would
    // promise an evolution that then does not happen.
    int needed = d.evolveLevel + pet.careMistakes + pet.evoPenalty();
    // ANDROID FORK: a rule can hold back a creature whose level is there --
    // too little bond, or the wrong time of day -- and the card must say so
    // rather than promise an evolution (fork.h section 5). Null off the switch.
    const char *wait = pet.forkEvoWaitText();
    if (pet.level() >= needed && wait && pet.lowestStat() >= 40) {
      evo = wait; evoCol = UI_BAR_WARN;
    } else if (pet.level() >= needed) {
      if (pet.lowestStat() >= 40) { evo = T(S_EVO_READY); evoCol = UI_BAR_OK; }
      else { evo = T(S_EVO_BLOCKED); evoCol = UI_BAR_BAD; }
    } else {
      snprintf(evoBuf, sizeof(evoBuf), T(S_EVO_IN_FMT), needed - pet.level());
      evo = evoBuf;
    }
  }
  gfx->setTextColor(evoCol);
  gfx->setCursor(CX - strlen(evo) * 6, 256);
  gfx->print(evo);

  // the day inherited from an early retire, said out loud -- otherwise this
  // creature simply evolves late and the player has no way to know why
  if (pet.evoPenalty()) {
    gfx->setTextSize(1);
    gfx->setTextColor(UI_BAR_WARN);
    gfx->setCursor(CX - (int)strlen(T(S_EVO_SLOW)) * 3, 286);
    gfx->print(T(S_EVO_SLOW));
    gfx->setTextSize(2);
  }

  // descuidos (retrasan la evolucion)
  char ms[24];
  snprintf(ms, sizeof(ms), T(S_MISTAKES_FMT), pet.careMistakes);
  gfx->setTextColor(pet.careMistakes > 0 ? UI_BAR_BAD : UI_INK);
  gfx->setCursor(CX - strlen(ms) * 6, 312);
  gfx->print(ms);
}

// ---------- ANDROID FORK: the EVOLUTION page (fork.h section 5) ----------
//
// Every form this creature could become, what each one needs, what already
// holds, and which one it is heading for -- so a player never has to look an
// evolution up. A form not yet in the Pokedex is a silhouette named "???",
// like the Pokedex draws it: the future is visible, not given away.

#define EVO_COND_LEVEL 0xFF   // a plain dex.h evolution: the level is all it needs

// The forms to show. The fork's own list where it rules the species; otherwise
// dex.h's single target, if it can be shown at all. 0 for a final form.
static uint8_t cardEvoForms(ForkEvo *b) {
  if (pet.isEgg() || pet.frozen) return 0;
  const uint8_t n = pet.forkEvoBranches(b);
  if (n) return n;
  const int16_t to = DEX_TBL[pet.speciesId].evolvesTo;
  if (to == 0 || !speciesShowable(to)) return 0;
  b[0] = ForkEvo{ to, EVO_COND_LEVEL, 0, true, true };
  return 1;
}

// What a form needs beyond the level, with the creature's own numbers in it.
static void cardEvoCond(const ForkEvo &e, char *out, size_t n) {
  out[0] = 0;
  switch (e.cond) {
    case EVC_BOND:
    case EVC_BOND_HIGH:
      snprintf(out, n, "%s %u/%u", T(S_VIN), pet.bond,
               e.cond == EVC_BOND_HIGH ? FORK_EVO_BOND_HIGH : FORK_EVO_BOND);
      break;
    case EVC_BOND_DAY:
    case EVC_BOND_NIGHT:
      snprintf(out, n, "%s %u/%u %s", T(S_VIN), pet.bond, FORK_EVO_BOND,
               FT(e.cond == EVC_BOND_DAY ? FS_EVO_DAY : FS_EVO_NIGHT));
      break;
    case EVC_ATK_GT_DEF:
    case EVC_DEF_GT_ATK:
    case EVC_ATK_EQ_DEF: {
      const char *op = e.cond == EVC_ATK_GT_DEF ? ">" : e.cond == EVC_DEF_GT_ATK ? "<" : "=";
      snprintf(out, n, "%s%s%s %u/%u", T(S_STAT_ATK), op, T(S_STAT_DEF), pet.trAtk, pet.trDef);
      break;
    }
    case EVC_STEPS:
      snprintf(out, n, FT(FS_EVO_STEPS_FMT), (unsigned long)forkEvoWalked(pet),
               (unsigned long)e.arg * 1000ul);
      break;
    case EVC_NATURE:
      for (uint8_t k = 0; k < NATURE_COUNT; k++) {
        if (!((e.arg >> k) & 1)) continue;
        const size_t used = strlen(out);
        snprintf(out + used, n - used, "%s%s", used ? "/" : "", natureName(k));
      }
      break;
  }
}

// One form in a box: thumbnail on the left, name and condition on the right.
// `big` is the list of up to three (thumbnail at 2x); otherwise Eevee's grid.
static void drawEvoForm(const ForkEvo &e, int x, int y, int w, int h, bool big) {
  uiBoxDrawL(x, y, w, h, 12, e.picked ? UI_WHITE : UI_TRACK, e.picked ? UI_BAR_OK : UI_INK_SOFT);
  if (e.picked) gfx->drawRoundRect(x + 1, y + 1, w - 2, h - 2, 11, UI_BAR_OK);
  const bool known = pet.isRegistered(e.to);
  const int ts = big ? 2 : 1, tbox = big ? 80 : 44;
  const uint8_t *th = thumbs.get(e.to);
  // drawThumb() centres in its 80 px GAL_CELL box, defined further down.
  if (th) drawThumb(th, x + 4 + tbox / 2 - 40, y + h / 2 - 40, ts, !known);
  const int tx = x + 8 + tbox, avail = x + w - 6 - tx;
  char nm[16];
  snprintf(nm, sizeof(nm), "%s", known ? DEX_TBL[e.to].name : "???");
  int ns = 2;
  if ((int)strlen(nm) * 12 > avail) ns = 1;
  gfx->setTextSize(ns);
  gfx->setTextColor(UI_INK);
  gfx->setCursor(tx, y + h / 2 - (big ? 18 : 12));
  gfx->print(nm);
  char cond[48];
  cardEvoCond(e, cond, sizeof(cond));
  if (!cond[0]) return;
  int cs = big ? 2 : 1;
  if ((int)strlen(cond) * 6 * cs > avail) cs = 1;
  if ((int)strlen(cond) * 6 * cs > avail) cond[avail / 6] = 0;
  gfx->setTextSize(cs);
  gfx->setTextColor(e.met ? UI_BAR_OK : UI_INK_SOFT);
  gfx->setCursor(tx, y + h / 2 + (big ? 4 : 4));
  gfx->print(cond);
}

void renderCardEvolution() {
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(T(S_EVO_LABEL)) * 9, 44);
  gfx->print(T(S_EVO_LABEL));

  ForkEvo b[FORK_EVO_MAX];
  const uint8_t n = cardEvoForms(b);
  // Centred on the disc on the board. Stacked on a phone, the page's content
  // follows its title: centring there only opened a gap under it.
  const bool packed = uiStackColumn();
  if (n == 0) {
    gfx->setTextSize(2);
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setCursor(CX - (int)strlen(T(S_FINAL_FORM)) * 6, packed ? 88 : 220);
    gfx->print(T(S_FINAL_FORM));
    return;
  }

  // The level every form shares, green once it is reached: the same sum
  // canEvolveNow() uses, care mistakes and the retire debt included.
  const uint16_t need = pet.forkEvoLevel();
  char lv[12];
  snprintf(lv, sizeof(lv), T(S_LVL_FMT), need);
  gfx->setTextSize(2);
  gfx->setTextColor(pet.level() >= need ? UI_BAR_OK : UI_INK_SOFT);
  gfx->setCursor(CX - (int)strlen(lv) * 6, 80);
  gfx->print(lv);

  // Everything stays above the board's page dots at y 374.
  int bottom;
  if (n <= 3) {
    const int rh = 76, gap = 8, top = packed ? 112 : 236 - (n * rh + (n - 1) * gap) / 2;
    for (uint8_t i = 0; i < n; i++)
      drawEvoForm(b[i], 64, top + i * (rh + gap), 338, rh, true);
    bottom = top + n * rh + (n - 1) * gap;
  } else {
    // Eevee: two columns of up to four, inside the circle at their corners.
    const int rows = (n + 1) / 2, rh = 58, gap = 6;
    const int top = packed ? 112 : 232 - (rows * rh + (rows - 1) * gap) / 2;
    for (uint8_t i = 0; i < n; i++) {
      const int col = i % 2, row = i / 2;
      drawEvoForm(b[i], col ? 236 : 52, top + row * (rh + gap), 178, rh, false);
    }
    bottom = top + rows * rh + (rows - 1) * gap;
  }

  // The bond hint: ready in every other way, and only the rule is missing.
  const char *wait = pet.forkEvoWaitText();
  if (wait && pet.level() >= need && pet.lowestStat() >= 40) {
    gfx->setTextSize(2);
    gfx->setTextColor(UI_BAR_WARN);
    gfx->setCursor(CX - (int)strlen(wait) * 6, min(bottom + 14, 346));
    gfx->print(wait);
  }
}

// ---------- ANDROID FORK: accessories (fork.h section 14) ----------

// One map at (x, y), its top left, `s` screen pixels a map pixel. `flat`
// draws every pixel in one colour: a locked tile's silhouette.
static void drawForkAccMap(uint8_t a, int x, int y, int s, bool flat, uint16_t flatC) {
  if (a == FORK_ACC_NONE || a >= FORK_ACC_COUNT) return;
  const ForkAccArt &art = FORK_ACC_ART[a];
  for (int r = 0; r < art.h; r++) {
    const char *row = art.rows[r];
    for (int c = 0; c < art.w; c++) {
      const char ch = row[c];
      if (ch == '.') continue;
      uint16_t col = flatC;
      if (!flat)
        for (const ForkAccInk &k : FORK_ACC_PAL)
          if (k.k == ch) { col = k.c; break; }
      gfx->fillRect(x + c * s, y + r * s, s, s, col);
    }
  }
}

// On the head drawPmdActFit() last noted. Nothing for NONE, or with no head.
void drawForkAcc(uint8_t a) {
  if (a == FORK_ACC_NONE || a >= FORK_ACC_COUNT) return;
  const ForkHead h = forkHeadLast();
  if (!h.ok) return;
  const ForkAccArt &art = FORK_ACC_ART[a];
  const int s = h.s, w = art.w * s;
  const int y = h.y - (art.h - art.overlap) * s;
  int x;
  if (art.sit == FORK_ACC_SIT_SIDE) {
    // on the head's upper right: its middle over the band's right end
    x = h.right - w / 2 - s;
    if (x < h.x) x = h.x;
  } else {
    x = h.x - w / 2;
  }
  drawForkAccMap(a, x, y, s, false, 0);
}

// The wardrobe: two rows of four tiles, inside the circle.
#define WARD_COLS 4
#define WARD_TW 94
#define WARD_TH 94
#define WARD_GAP 6
#define WARD_TOP 120
static uint8_t gWardSel = FORK_ACC_NONE;   // the tile last tapped, for its line
static void wardrobeTile(uint8_t a, int *x, int *y) {
  const int i = a - 1, col = i % WARD_COLS, row = i / WARD_COLS;
  const int total = WARD_COLS * WARD_TW + (WARD_COLS - 1) * WARD_GAP;
  *x = CX - total / 2 + col * (WARD_TW + WARD_GAP);
  *y = WARD_TOP + row * (WARD_TH + WARD_GAP);
}
// The accessory whose tile holds (x, y), in the page's coordinates, or NONE.
// Tests aim with uiWardrobeCenter() rather than restating the layout.
uint8_t uiWardrobeAt(int x, int y) {
  for (uint8_t a = 1; a < FORK_ACC_CHARM_FIRST; a++) {   // the charms have their own page
    int tx, ty;
    wardrobeTile(a, &tx, &ty);
    if (x >= tx && x < tx + WARD_TW && y >= ty && y < ty + WARD_TH) return a;
  }
  return FORK_ACC_NONE;
}
void uiWardrobeCenter(uint8_t a, int *x, int *y) {
  wardrobeTile(a, x, y);
  *x += WARD_TW / 2;
  *y += WARD_TH / 2;
}

// Which card page it is, for tests.
uint8_t uiCardWardrobePage() { return CARD_PAGES + 1; }

static void renderCardWardrobe() {
  const char *title = FT(FS_WARDROBE);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(title) * 9, 52);
  gfx->print(title);
  const uint8_t worn = forkAccWorn(pet);
  for (uint8_t a = 1; a < FORK_ACC_CHARM_FIRST; a++) {   // the charms have their own page
    int x, y;
    wardrobeTile(a, &x, &y);
    const bool own = forkAccOwned(a);
    gfx->fillRoundRect(x, y, WARD_TW, WARD_TH, 14, a == worn ? UI_BAR_OK : UI_TRACK);
    if (a == gWardSel) gfx->drawRoundRect(x, y, WARD_TW, WARD_TH, 14, UI_INK);
    const ForkAccArt &art = FORK_ACC_ART[a];
    int s = 7;
    while (s > 1 && (art.w * s > WARD_TW - 16 || art.h * s > WARD_TH - 16)) s--;
    drawForkAccMap(a, x + (WARD_TW - art.w * s) / 2, y + (WARD_TH - art.h * s) / 2, s,
                   !own, UI_INK_SOFT);
  }
  // The line: how to get the chosen tile, what is worn, or what to do.
  char line[40];
  const bool locked = gWardSel && gWardSel < FORK_ACC_CHARM_FIRST && !forkAccOwned(gWardSel);
  if (locked) snprintf(line, sizeof(line), "%s", forkAccHint(gWardSel));
  else if (worn) snprintf(line, sizeof(line), FT(FS_ACC_WEARING_FMT), forkAccName(worn));
  else snprintf(line, sizeof(line), "%s", FT(FS_ACC_TAP));
  gfx->setTextColor(locked ? UI_INK_SOFT : UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(line) * 6, WARD_TOP + 2 * WARD_TH + WARD_GAP + 24);
  gfx->print(line);
}

// True if a tile took the tap: an owned one goes on, or comes off if it was
// on; a locked one only says how to get it.
static bool wardrobeTap(int x, int y) {
  const uint8_t a = uiWardrobeAt(x, y);
  if (a == FORK_ACC_NONE) return false;
  sfxPlay(SFX_TAP);
  gWardSel = a;
  if (forkAccOwned(a)) forkAccWear(pet, forkAccWorn(pet) == a ? FORK_ACC_NONE : a);
  return true;
}

// ANDROID FORK: the type charms (fork_ritual.h): six across, three down, one
// per type in PkType order, and the ritual streak under them.
#define CHARM_COLS 6
#define CHARM_TW 66
#define CHARM_GAP 6
#define CHARM_TOP 100
static void charmTile(uint8_t a, int *x, int *y) {
  const int i = a - FORK_ACC_CHARM_FIRST, col = i % CHARM_COLS, row = i / CHARM_COLS;
  const int total = CHARM_COLS * CHARM_TW + (CHARM_COLS - 1) * CHARM_GAP;
  *x = CX - total / 2 + col * (CHARM_TW + CHARM_GAP);
  *y = CHARM_TOP + row * (CHARM_TW + CHARM_GAP);
}
uint8_t uiCharmAt(int x, int y) {
  for (uint8_t a = FORK_ACC_CHARM_FIRST; a < FORK_ACC_COUNT; a++) {
    int tx, ty;
    charmTile(a, &tx, &ty);
    if (x >= tx && x < tx + CHARM_TW && y >= ty && y < ty + CHARM_TW) return a;
  }
  return FORK_ACC_NONE;
}
void uiCharmCenter(uint8_t a, int *x, int *y) {
  charmTile(a, x, y);
  *x += CHARM_TW / 2;
  *y += CHARM_TW / 2;
}
uint8_t uiCardCharmsPage() { return CARD_PAGES + 2; }

static void renderCardCharms() {
  const char *title = FT(FS_CHARMS);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(title) * 9, 52);
  gfx->print(title);
  const uint8_t worn = forkAccWorn(pet);
  for (uint8_t a = FORK_ACC_CHARM_FIRST; a < FORK_ACC_COUNT; a++) {
    int x, y;
    charmTile(a, &x, &y);
    const bool own = forkAccOwned(a);
    const uint8_t t = a - FORK_ACC_CHARM_FIRST;
    gfx->fillRoundRect(x, y, CHARM_TW, CHARM_TW, 12, a == worn ? UI_BAR_OK : UI_TRACK);
    // the type's colour along the bottom, so a locked one still says whose it is
    gfx->fillRect(x + 10, y + CHARM_TW - 8, CHARM_TW - 20, 4, typeColor(t));
    if (a == gWardSel) gfx->drawRoundRect(x, y, CHARM_TW, CHARM_TW, 12, UI_INK);
    const ForkAccArt &art = FORK_ACC_ART[a];
    int s = 5;
    while (s > 1 && (art.w * s > CHARM_TW - 14 || art.h * s > CHARM_TW - 18)) s--;
    drawForkAccMap(a, x + (CHARM_TW - art.w * s) / 2, y + (CHARM_TW - 8 - art.h * s) / 2, s,
                   !own, UI_INK_SOFT);
  }
  char line[40];
  snprintf(line, sizeof(line), FT(FS_RIT_CARD_FMT), (unsigned)forkRitualStreak(pet), (unsigned)forkRitualBest());
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(line) * 6, 324);
  gfx->print(line);
  // the chosen tile's name or how to get it; else whether today's is done
  const bool sel = gWardSel >= FORK_ACC_CHARM_FIRST && gWardSel < FORK_ACC_COUNT;
  const bool locked = sel && !forkAccOwned(gWardSel);
  if (locked) snprintf(line, sizeof(line), "%s", forkAccHint(gWardSel));
  else if (sel) snprintf(line, sizeof(line), "%s", forkAccName(gWardSel));
  else snprintf(line, sizeof(line), "%s", FT(forkRitualDoneToday(pet) ? FS_RIT_DONE_TODAY : FS_RIT_TODO));
  gfx->setTextColor(locked ? UI_INK_SOFT : UI_INK);
  gfx->setCursor(CX - (int)strlen(line) * 6, 352);
  gfx->print(line);
}

// The wardrobe's rule for a charm: an owned one goes on or comes off; a locked
// one says how to get it.
static bool charmTap(int x, int y) {
  const uint8_t a = uiCharmAt(x, y);
  if (a == FORK_ACC_NONE) return false;
  sfxPlay(SFX_TAP);
  gWardSel = a;
  if (forkAccOwned(a)) forkAccWear(pet, forkAccWorn(pet) == a ? FORK_ACC_NONE : a);
  return true;
}

static void renderCardPage(uint8_t pg) {
  if (pg == 0) renderCardProfile();
  else if (pg == 1) renderCardStats();
  else if (pg == 2) renderCardMoves();
  // ANDROID FORK: the page after upstream's last exists only with the switch
  // on. Anything else past the end stays upstream's progress page, as before.
  else if (pg == CARD_PAGES && forkFeatures()) renderCardEvolution();
  else if (pg == CARD_PAGES + 1 && forkFeatures()) renderCardWardrobe();
  else if (pg == CARD_PAGES + 2 && forkFeatures()) renderCardCharms();
  else renderCardProgress();
}

// ---------------------------------------------------------------------------
// ANDROID FORK: THE STACKED SCREENS AS ONE COLUMN (the card, the medals, the
// player card). See "STACKED SCREENS" near the top for why.
//
// Each page is MEASURED, not described: it is drawn alone onto the blank
// canvas and the rows it touched are kept. A list of hand-typed extents would
// be one more copy of eleven layouts, wrong the first time somebody moves a
// line (CLAUDE.md: derive, never restate). Measuring happens only at the start
// of renderStackColumn(), before the real frame is drawn over it, and again at
// most once a second; between, draw and tap read the same cached layout, so a
// page always answers where it was last drawn. An extent only GROWS while the
// screen stays open, so a blinking line at a page's edge cannot make the list
// jump each time it blinks.
//
// The scroll is a pixel position down the column (gStack.pos). The page
// variable keeps its board meaning: the page whose rows are at the top. Set it
// from anywhere else (the menu's STATS row, a test) and the column scrolls
// that page to the top.
// ---------------------------------------------------------------------------
#define STACK_MAX 48
struct StackCol {
  uint8_t scr = 0xFF;          // the screen this was measured for; 0xFF = none
  uint8_t n = 0;               // its pages
  int16_t lo[STACK_MAX], hi[STACK_MAX];   // rows drawn, in the page's own coordinates
  int16_t at[STACK_MAX];       // where each page's first drawn row sits in the column
  int total = 0;               // the column's height, both pads included
  uint32_t probedAt = 0;
  float pos = 0;               // px of the column scrolled off the top of the band
  uint8_t seenPage = 0xFF;     // the page variable when pos was last set
};
static StackCol gStack;

// Off a stacked screen, drop what was measured: the next one opened is
// measured afresh, at the top of its page.
void uiStackForget() { if (!uiStackColumn()) gStack.scr = 0xFF; }

bool uiStackColumn() {
  if (gPanelRound || !uiTall()) return false;
  const uint8_t s = uiCurrentScreen();
  return s == SCR_CARD || s == SCR_MEDALS || s == SCR_PLAYER || s == SCR_CLOCK;
}

static uint8_t stackItems(uint8_t scr) {
  uint8_t n = 0;
  switch (scr) {
    case SCR_CARD:   n = cardPageCount(); break;
    case SCR_MEDALS: n = medalsPageCount(); break;
    case SCR_PLAYER: n = 3; break;   // the overview (every region's badges), medals, goals
    case SCR_CLOCK:  n = CLOCK_PAGES + (setPhoneItem() ? 1 : 0); break;   // + the phone's block
  }
  return n > STACK_MAX ? STACK_MAX : n;
}
// The board page an item is, and back. Only the player card differs: its
// overview stands for all GYM_REGIONS badge pages.
static uint8_t stackItemPage(uint8_t scr, int i) {
  return scr == SCR_PLAYER && i > 0 ? (uint8_t)(GYM_REGIONS + i - 1) : (uint8_t)i;
}
static int stackItemOf(uint8_t scr, uint8_t page, uint8_t n) {
  int i = page;
  if (scr == SCR_PLAYER) i = page < GYM_REGIONS ? 0 : page - GYM_REGIONS + 1;
  return i < n ? i : n - 1;
}
// The overview is the one item laid out for the canvas rather than the square.
static int stackItemRows(uint8_t scr, int i) {
  return scr == SCR_PLAYER && i == 0 ? gPanelH : LCD_HEIGHT;
}
static void stackItemDraw(uint8_t scr, int i) {
  switch (scr) {
    case SCR_CARD:   renderCardPage((uint8_t)i); break;
    case SCR_MEDALS: renderMedalsPage((uint8_t)i); break;
    case SCR_PLAYER:
      if (i == 0) renderPlayerOverviewTall();
      else if (i == 1) renderPlayerMedals();
      else renderPlayerGoals();
      break;
    case SCR_CLOCK:   // upstream's page order: options, clock, game
      if (i == 0) renderClockOptions();
      else if (i == 1) renderClockTime();
      else if (i == 2) renderGameOptions();
      else renderSetPhoneItem();
      break;
  }
}

// Draw each page alone on the blank canvas and keep the rows it touched. The
// scroll bar's lane at the right edge is the frame's, never a page's.
static void stackProbe(uint8_t scr, uint8_t n) {
  const bool keep = gStack.scr == scr && gStack.n == n;
  uint16_t *fb = gfx->getFramebuffer();
  const int W = LCD_WIDTH, XS = W - 20;
  for (int i = 0; i < n; i++) {
    const int rows = stackItemRows(scr, i);
    uiOrigin(0);
    gfx->fillRect(0, 0, W, rows, UI_BG_DAY);
    stackItemDraw(scr, i);
    uiOrigin(0);
    int lo = -1, hi = -1;
    for (int r = 0; r < rows && fb; r++) {
      const uint16_t *row = fb + (size_t)r * W;
      for (int x = 0; x < XS; x++)
        if (row[x] != UI_BG_DAY) { if (lo < 0) lo = r; hi = r + 1; break; }
    }
    if (lo < 0) { lo = 0; hi = 0; }   // a blank page takes no room
    if (keep && gStack.hi[i] > gStack.lo[i]) {
      if (hi > lo) {
        if (gStack.lo[i] < lo) lo = gStack.lo[i];
        if (gStack.hi[i] > hi) hi = gStack.hi[i];
      } else {
        lo = gStack.lo[i]; hi = gStack.hi[i];
      }
    }
    gStack.lo[i] = (int16_t)lo;
    gStack.hi[i] = (int16_t)hi;
  }
  int y = STACK_PAD;
  for (int i = 0; i < n; i++) {
    gStack.at[i] = (int16_t)y;
    const int h = gStack.hi[i] - gStack.lo[i];
    if (h > 0) y += h + STACK_GAP;
  }
  gStack.total = (y > STACK_PAD ? y - STACK_GAP : y) + STACK_PAD;
  if (!keep) { gStack.pos = 0; gStack.seenPage = 0xFF; }
  gStack.scr = scr;
  gStack.n = n;
  gStack.probedAt = millis();
}

// The rows the column scrolls in: from the cutout down to just above the tab
// bar (or the bottom edge, off the tile axis).
static void stackBandRows(int *top, int *bot) {
  *top = gInsetTop;
  *bot = gPanelH - gInsetBot - uiStackNavH() - STACK_FOOT;
}

// The layout for the screen that is up. Only the renderer may measure on a
// timer: a measurement draws on the canvas, so anywhere else it would wipe a
// finished frame. Elsewhere it measures only if there is nothing to read.
static bool stackLayout(bool mayProbe) {
  if (!uiStackColumn()) return false;
  const uint8_t scr = uiCurrentScreen(), n = stackItems(scr);
  if (!n) return false;
  const bool fresh = gStack.scr == scr && gStack.n == n;
  if (!fresh || (mayProbe && millis() - gStack.probedAt >= 1000)) stackProbe(scr, n);
  return true;
}

static float stackMaxPos() {
  int top, bot;
  stackBandRows(&top, &bot);
  const int m = gStack.total - (bot - top);
  return m > 0 ? (float)m : 0.0f;
}
static float stackClamp(float p) {
  const float m = stackMaxPos();
  return p < 0 ? 0 : (p > m ? m : p);
}
// The canvas row of item i's first drawn row.
static int stackRow(int i) {
  int top, bot;
  stackBandRows(&top, &bot);
  return top + gStack.at[i] - (int)gStack.pos;
}

// Follow the page variable if something other than the scroll moved it. True
// if the column moved.
bool uiStackSync() {
  if (!stackLayout(false)) return false;
  uint8_t n = 1;
  uint8_t *p = uiRimTarget(&n);
  if (!p) return false;
  if (*p == gStack.seenPage) return false;
  const int i = stackItemOf(gStack.scr, *p, gStack.n);
  gStack.pos = stackClamp((float)(gStack.at[i] - STACK_PAD));
  gStack.seenPage = *p;
  return true;
}

bool uiStackBand(int *top, int *bot) {
  if (!stackLayout(false)) return false;
  uiStackSync();
  if (stackMaxPos() <= 0) return false;   // it all fits: nothing to scroll
  stackBandRows(top, bot);
  return true;
}

float uiStackScrollPos() {
  if (!stackLayout(false)) return 0;
  uiStackSync();
  return gStack.pos;
}

// The page at the top of the band: the first whose rows reach below it.
static uint8_t stackTopPage() {
  int top, bot;
  stackBandRows(&top, &bot);
  int i = 0;
  while (i + 1 < gStack.n && stackRow(i) + (gStack.hi[i] - gStack.lo[i]) <= top) i++;
  return stackItemPage(gStack.scr, i);
}
uint8_t uiStackTopPage() {
  if (!stackLayout(false)) return 0;
  uiStackSync();
  return stackTopPage();
}

// The scroller's setter. The page variable follows, so whatever reads it
// (the menu reopening at STATS, the tests) sees the page that is at the top.
void uiStackScrollSet(float pos) {
  if (!stackLayout(false)) return;
  gStack.pos = stackClamp(pos);
  uint8_t n = 1;
  uint8_t *p = uiRimTarget(&n);
  if (!p) return;
  *p = stackTopPage();
  gStack.seenPage = *p;
}

// The scroll bar: where the band starts and how much of the column it shows,
// both as fractions. False when nothing scrolls.
bool uiStackBar(float *at, float *len) {
  int top, bot;
  if (!uiStackBand(&top, &bot)) return false;
  const float m = stackMaxPos();
  *len = (float)(bot - top) / (float)gStack.total;
  *at = m > 0 ? gStack.pos / m : 0;
  return true;
}

// Which page a canvas row is on, and that row in the page's own coordinates;
// -1 off every page. A gap is split between its two pages, as the board's
// stacked sections were; above the first page and below the last is nothing.
int uiStackLocate(int y, int *ly) {
  if (!stackLayout(false)) return -1;
  uiStackSync();
  int top, bot;
  stackBandRows(&top, &bot);
  if (y < top || y >= bot) return -1;
  for (int i = 0; i < gStack.n; i++) {
    const int h = gStack.hi[i] - gStack.lo[i];
    if (h <= 0) continue;
    const int r0 = stackRow(i);
    const int lo = r0 - (i ? STACK_GAP / 2 : 0);
    const int hi = r0 + h + (i + 1 < gStack.n ? STACK_GAP / 2 : 0);
    if (y >= lo && y < hi) {
      *ly = y - (r0 - gStack.lo[i]);
      return stackItemPage(gStack.scr, i);
    }
  }
  return -1;
}

// The origin a page is drawn at right now, in canvas rows: what a test adds
// to a page's own coordinate to aim at it. The page need not be on screen.
int uiStackPageOy(uint8_t page) {
  if (!stackLayout(false)) return 0;
  uiStackSync();
  const int i = stackItemOf(gStack.scr, page, gStack.n);
  return stackRow(i) - gStack.lo[i];
}

void renderStackColumn() {
  if (!stackLayout(true)) return;
  uiStackSync();
  const uint8_t scr = gStack.scr;
  int top, bot;
  stackBandRows(&top, &bot);
  uiPanelBg();
  for (int i = 0; i < gStack.n; i++) {
    const int h = gStack.hi[i] - gStack.lo[i];
    if (h <= 0) continue;
    const int r0 = stackRow(i);
    if (r0 >= bot || r0 + h <= top) continue;   // off the band
    uiOrigin(r0 - gStack.lo[i]);
    stackItemDraw(scr, i);
    uiOrigin(0);
    if (i && r0 - STACK_GAP / 2 >= top) gfx->drawFastHLine(40, r0 - STACK_GAP / 2, 466 - 80, UI_TRACK);
  }
  // A page cut by the band's edges stops there: the cutout above and the tab
  // bar below are the frame's.
  uiOrigin(0);
  gfx->fillRect(0, 0, LCD_WIDTH, top, UI_BG_DAY);
  gfx->fillRect(0, bot, LCD_WIDTH, gPanelH - bot, UI_BG_DAY);
  uiChrome();
  // settings' wipe confirm is modal, over everything (clockTap() checks it first)
  if (scr == SCR_CLOCK && resetConfirm) drawResetTall();
  gfx->flush();
}

void renderCard() {
  if (uiTall()) { renderStackColumn(); return; }
  uiPanelBg();
  renderCardPage(cardPage);

  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - strlen(T(S_BACK)) * 6, 398);
  gfx->print(T(S_BACK));
  uiChrome();
  gfx->flush();
}

// ---------- menu overlay ----------

// Row labels are built fresh each frame because two of them carry live counts.
static void menuRowLabel(int i, char *out, size_t n) {
  switch (i) {
    case MENU_STATS: snprintf(out, n, "%s", T(S_STATS)); break;
    case MENU_BAG:   snprintf(out, n, "%s", T(S_BAG)); break;
    case MENU_DEX:   snprintf(out, n, T(S_POKEDEX_FMT),
                              pet.dexCountIn(DEXV_COMPLETE, false, 1, DEX_COUNT), DEX_COUNT); break;
    case MENU_JUKE:     snprintf(out, n, "%s", T(S_JUKEBOX)); break;
    case MENU_SETTINGS: snprintf(out, n, "%s", T(S_SETTINGS)); break;
    case MENU_RETIRE:   snprintf(out, n, "%s", T(S_RETIRE)); break;
    default:            snprintf(out, n, "%s", T(S_CLOSE)); break;
  }
}

// Where a menu row is, asked of the firmware rather than restated.
//
// touch_test held the literal `104 + 16 + 22` next to a comment claiming it was
// MENU_ROW_Y(0) + 22 -- which it never was. It landed one pixel inside row 0
// and passed for that reason alone, until the panel gained a sixth row and the
// same tap started opening the BAG. A test that keeps its own copy of a layout
// proves the transcription; see CLAUDE.md on rpickPageCount() and
// uiButtonHeights(), which exist for exactly this.
int uiMenuRowCenterY(int i) {
  int y, h;
  uiMenuRowRect(i, nullptr, &y, nullptr, &h);
  return y + h / 2;
}

// THE PHONE'S PULL-DOWN SHADE. `dy` is how far above its resting place it is
// drawn (0 open, -L.h fully hidden), so the same drawing follows a finger
// (menuPull*) and rests open. `dim` darkens what is below it, 0..MENU_DIM,
// in step with how far out it is.
static void menuGear(int cx, int cy, uint16_t c) {
  for (int k = 0; k < 8; k++) {
    const float a = k * 0.785398f;
    const int tx = cx + (int)(cosf(a) * 14), ty = cy + (int)(sinf(a) * 14);
    gfx->fillRect(tx - 3, ty - 3, 7, 7, c);
  }
  gfx->fillCircle(cx, cy, 13, c);
  gfx->fillCircle(cx, cy, 5, UI_WHITE);
}
static void menuBagIcon(int cx, int cy) {
  const uint16_t body = C565(0xc0, 0x7a, 0x3c), flap = C565(0x8e, 0x52, 0x22);
  gfx->drawRoundRect(cx - 8, cy - 20, 16, 12, 5, UI_INK);   // the handle
  uiBoxDraw(cx - 17, cy - 12, 34, 30, 7, body);
  uiBoxDraw(cx - 17, cy - 12, 34, 13, 6, flap);
  gfx->fillRect(cx - 4, cy - 2, 8, 7, UI_BAR_WARN);
  gfx->drawRect(cx - 4, cy - 2, 8, 7, UI_INK);
}
// The jukebox's tile: a pair of beamed quavers.
static void menuNoteIcon(int cx, int cy) {
  const uint16_t c = UI_INK;
  gfx->fillCircle(cx - 11, cy + 12, 7, c);
  gfx->fillCircle(cx + 13, cy + 8, 7, c);
  gfx->fillRect(cx - 6, cy - 16, 4, 28, c);
  gfx->fillRect(cx + 18, cy - 20, 4, 28, c);
  for (int k = 0; k < 6; k++) gfx->drawLine(cx - 6, cy - 16 + k, cx + 21, cy - 20 + k, c);
}
static void menuTileIcon(int i, int cx, int cy) {
  switch (i) {
    case MENU_STATS: {   // the creature itself
      const uint8_t *th = petThumb();
      if (th) drawThumbFit(th, cx, cy, 44);
      break;
    }
    case MENU_BAG: menuBagIcon(cx, cy); break;
    case MENU_DEX: tabIcon(TILE_COUNT - 1, cx, cy); break;   // the Pokedex tab's book
    case MENU_JUKE: menuNoteIcon(cx, cy); break;
    default: menuGear(cx, cy, UI_INK_SOFT); break;
  }
}
static void menuTileSub(int i, char *out, size_t n) {
  out[0] = 0;
  switch (i) {
    case MENU_STATS: snprintf(out, n, "Lv.%u", (unsigned)pet.level()); break;
    case MENU_BAG: {
      unsigned total = 0;
      for (uint8_t k = 0; k < bag.distinctCount(); k++) total += bag.count(bag.keyAt(k));
      snprintf(out, n, "x%u", total);
      break;
    }
    case MENU_DEX:
      snprintf(out, n, "%u/%u", (unsigned)pet.dexCountIn(DEXV_COMPLETE, false, 1, DEX_COUNT),
               (unsigned)DEX_COUNT);
      break;
    case MENU_SETTINGS: {
      const uint32_t e = rtcEpoch();
      snprintf(out, n, "%02u:%02u", (unsigned)((e / 3600) % 24), (unsigned)((e / 60) % 60));
      break;
    }
  }
}
static void menuCentred(const char *t, int cx, int y, int size, int maxW, uint16_t c) {
  while (size > 2 && (int)strlen(t) * 6 * size > maxW) size--;
  gfx->setTextColor(c);
  gfx->setTextSize(size);
  gfx->setCursor(cx - (int)strlen(t) * 3 * size, y);
  gfx->print(t);
}
// Darkens rows y0..y1 of the canvas towards black by a/256: a real dim, where
// the board's menu draws stripes. Canvas rows, not origin-relative: the shade
// is only ever drawn at origin 0.
static void uiDimRows(int y0, int y1, int a) {
  if (a <= 0) return;
  if (a > 255) a = 255;
  if (y0 < 0) y0 = 0;
  if (y1 > gPanelH) y1 = gPanelH;
  uint16_t *fb = gfx->getFramebuffer();
  if (!fb) return;
  const int k = 256 - a;
  for (int y = y0; y < y1; y++) {
    uint16_t *p = fb + (size_t)y * 466;
    for (int x = 0; x < 466; x++) {
      const uint16_t c = p[x];
      const int r = (((c >> 11) & 31) * k) >> 8, g = (((c >> 5) & 63) * k) >> 8, b = ((c & 31) * k) >> 8;
      p[x] = (uint16_t)((r << 11) | (g << 5) | b);
    }
  }
}
void drawMenuShade(int dy, int dim) {
  const MenuLayout L = menuLayout();
  const int bot = L.y + L.h + dy;
  uiDimRows(bot > 0 ? bot : 0, gPanelH, dim);
  if (bot <= 0) return;
  // a soft shadow under the edge, darker nearest it, then the shade, its top
  // corners off-canvas
  uiDimRows(bot, bot + 3, 70);
  uiDimRows(bot + 3, bot + 7, 35);
  gfx->fillRoundRect(0, -40, 466, bot + 40, 24, UI_BG_DAY);
  for (int i = 0; i < MENU_RETIRE; i++) {   // the tiles: every row above RETIRE
    int x, y, w, h;
    uiMenuRowRect(i, &x, &y, &w, &h);
    y += dy;
    if (y + h < 0) continue;
    uiBoxDraw(x, y, w, h, 16, UI_WHITE);
    menuTileIcon(i, x + w / 2, y + 32);
    const char *lbl = i == MENU_STATS ? T(S_STATS) : i == MENU_BAG ? T(S_BAG)
                    : i == MENU_DEX ? T(S_TAB_DEX) : i == MENU_JUKE ? T(S_JUKEBOX) : T(S_SETTINGS);
    menuCentred(lbl, x + w / 2, y + 62, 3, w - 16, UI_INK);
    char sub[16];
    menuTileSub(i, sub, sizeof(sub));
    if (sub[0]) menuCentred(sub, x + w / 2, y + 94, 2, w - 16, UI_INK_SOFT);
  }
  {   // RETIRE, across the width; greyed for an egg or a companion
    int x, y, w, h;
    uiMenuRowRect(MENU_RETIRE, &x, &y, &w, &h);
    y += dy;
    const bool dead = !pet.canRetireNow();
    uiBoxDraw(x, y, w, h, 16, dead ? UI_TRACK : UI_WHITE);
    menuCentred(T(S_RETIRE), x + w / 2, y + h / 2 - 12, 3, w - 24, dead ? UI_INK_SOFT : UI_INK);
  }
  if (uiMenuRowCount() > MENU_HELP) {   // ANDROID FORK: HELP, beside it (fork.h section 18)
    int x, y, w, h;
    uiMenuRowRect(MENU_HELP, &x, &y, &w, &h);
    y += dy;
    uiBoxDraw(x, y, w, h, 16, UI_WHITE);
    gfx->fillCircle(x + w / 2, y + 32, 20, UI_BAR_OK);   // a tile like the others: its icon,
    menuCentred("?", x + w / 2, y + 32 - 12, 3, w, UI_WHITE);   // then its name
    menuCentred(FT(FS_HELP), x + w / 2, y + 62, 3, w - 16, UI_INK);
  }
  // the handle: what to grab to put it away, and the CLOSE row's place
  gfx->fillRoundRect(CX - 32, L.hdlY + dy + L.hdlH / 2 - 3, 64, 7, 3, UI_INK_SOFT);
}

void drawMenu() {
  if (menuLayout().shade) { drawMenuShade(0, MENU_DIM); return; }
  // dim the game behind the panel so the overlay reads as modal, and so it is
  // obvious that tapping the darkened area is a way out
  for (int y = uiCanvasTop(); y < uiCanvasBot(); y += 2)
    gfx->drawFastHLine(0, y, 466, gNight ? 0x0000 : 0x2104);

  const MenuLayout L = menuLayout();
  uiBoxDraw(L.x, L.y, L.w, L.h, 18, UI_WHITE);

  for (int i = 0; i < MENU_ROWS; i++) {
    int y = L.row0 + i * L.pitch;
    bool close = (i == MENU_CLOSE);
    bool dead = (i == MENU_RETIRE && !pet.canRetireNow());   // an egg or a companion
    bool retire = (i == MENU_RETIRE && !dead);
    uiBoxDraw(L.rowX, y, L.rowW, L.rowH, 12, retire ? UI_BAR_BAD : close || dead ? UI_TRACK : UI_BG_DAY);
    char lbl[28];
    menuRowLabel(i, lbl, sizeof(lbl));
    // a label wider than the row drops back a size rather than overrunning it
    int ts = L.textSize;
    while (ts > 2 && (int)strlen(lbl) * 6 * ts > L.rowW - 24) ts--;
    gfx->setTextColor(retire ? UI_WHITE : UI_INK);
    gfx->setTextSize(ts);
    gfx->setCursor(CX - (int)strlen(lbl) * 3 * ts, y + L.rowH / 2 - 4 * ts);
    gfx->print(lbl);
  }
}

// ---------- the pull-down menu ----------
//
// On the phone the menu is a shade at the top edge, and a downward drag from
// the pet screen pulls it down under the finger. It opens past a third of its
// height or on a flick, and otherwise goes back up. The drag is the pet
// screen's down swipe, which had nothing to do there (down is BACK, and the
// pet screen is home). It never starts on the creature itself, where a drag
// is a stroke (fork.h section 9). The board has no shade: uiMenuCanPull() is
// false there and none of this runs.
static bool menuPullArmed = false, menuPullOn = false, menuPullSettling = false;
// Pushing an OPEN shade back up, by its handle or anywhere on it: the same
// drag in reverse. It opens again if let go less than a third of the way up.
static bool menuPullClosing = false;
static int menuPullPx = 0, menuPullFrom = 0, menuPullTo = 0;
static uint32_t menuPullAt = 0;
#define MENU_PULL_SLOP 16
#define MENU_PULL_MS 200

// Whether the pet screen's menu can be pulled down right now: the same
// moments the header tap opens it.
bool uiMenuCanPull() {
  return uiTallFor(SCR_MENU) && menuLayout().shade && uiCurrentScreen() == SCR_MAIN &&
         // choiceKind is whether the choice dialog is up; its timer stays set
         // after it is answered (see the stroke gate in handleTouch())
         !pet.isEgg() && !pet.ceremony && !confirmUntil && !choiceKind && !feedMenuUntil;
}
void uiMenuPullGrab(int x, int y, bool swallow) {
  menuPullOn = false;
  menuPullClosing = menuOpen && !swallow && !menuPullSettling && uiTallFor(SCR_MENU) &&
                    menuLayout().shade && uiCurrentScreen() == SCR_MENU && y < menuLayout().h + 8;
  menuPullArmed = menuPullClosing ||
                  (!swallow && !menuPullSettling && uiMenuCanPull() && !inPetZone(x, y - uiSceneOy()));
}
void uiMenuPullMove(int dx, int dy) {
  if (!menuPullArmed) return;
  const int h = menuLayout().h;
  const int d = menuPullClosing ? -dy : dy;   // along the way it is going
  if (!menuPullOn) {
    if (d > MENU_PULL_SLOP && d > 2 * abs(dx)) {
      menuPullOn = true;
      // Closing hands the shade from the menu screen to the pull, which the
      // pet screen draws: from here on it is under the finger, not open.
      if (menuPullClosing) menuOpen = false;
    } else if (abs(dx) > MENU_PULL_SLOP || d < -MENU_PULL_SLOP) { menuPullArmed = false; return; }
    else return;
  }
  int px = menuPullClosing ? h - (d - MENU_PULL_SLOP) : d - MENU_PULL_SLOP;
  menuPullPx = px < 0 ? 0 : px > h ? h : px;
}
// On lifting the finger. True if it was a pull, which the swipe resolver then
// leaves alone.
bool uiMenuPullRelease(int dy, uint32_t dt) {
  menuPullArmed = false;
  if (!menuPullOn) return false;
  menuPullOn = false;
  const int h = menuLayout().h;
  const bool open = menuPullClosing
      ? !(menuPullPx * 3 < h * 2 || (dt < 350 && dy < -70))   // up a third, or flicked up
      : (menuPullPx * 3 > h || (dt < 350 && dy > 70));
  menuPullFrom = menuPullPx;
  menuPullTo = open ? h : 0;
  menuPullAt = millis();
  menuPullSettling = true;
  return true;
}
void uiMenuPullStep() {
  if (!menuPullSettling) return;
  float t = (float)(millis() - menuPullAt) / MENU_PULL_MS;
  if (t >= 1.0f || uiCurrentScreen() != SCR_MAIN) {
    menuPullSettling = false;
    if (menuPullTo > 0 && uiCurrentScreen() == SCR_MAIN) {
      menuOpen = true;
      if (!menuPullClosing) { sfxPlay(SFX_TAP); uiHaptic(HAPTIC_TICK); }   // a shade let go back open is not news
    }
    menuPullClosing = false;
    menuPullPx = 0;
    return;
  }
  const float u = 1 - t;
  menuPullPx = menuPullFrom + (int)((menuPullTo - menuPullFrom) * (1 - u * u * u));
}
bool uiMenuPullAnimating() { return menuPullOn || menuPullSettling; }
bool uiMenuPullBusy() { return menuPullOn || menuPullSettling || menuPullPx > 0; }
int uiMenuPullPx() { return menuPullPx; }

// ---------- jukebox ----------

static const uint8_t JUKE_ORDER[] = {
  TUNE_TITLE, TUNE_PALLET, TUNE_ROUTE1, TUNE_CENTER, TUNE_LAVENDER,
  TUNE_WILD, TUNE_TRN, TUNE_GYM, TUNE_WIN,
};
static_assert(sizeof(JUKE_ORDER) == TUNE_COUNT, "every song needs a place in JUKE_ORDER");
static_assert(S_TUNE_ROUTE1 - S_TUNE_GYM + 1 == TUNE_COUNT,
              "S_TUNE_* names must run in TUNE_* order");

const char *tuneName(uint8_t t) { return T((StrId)(S_TUNE_GYM + (t < TUNE_COUNT ? t : 0))); }

static void jukeHint(uint8_t t, char *out, size_t n) {
  const TuneRule &r = tuneRule(t);
  switch (r.kind) {
    case TRULE_BADGES:
      if (r.n == 1) snprintf(out, n, "%s", T(S_TRULE_BADGE));
      else snprintf(out, n, T(S_TRULE_BADGES_FMT), r.n);
      break;
    case TRULE_HATCH:   snprintf(out, n, "%s", T(S_TRULE_HATCH)); break;
    case TRULE_GOODBYE: snprintf(out, n, "%s", T(S_TRULE_GOODBYE)); break;
    case TRULE_STREAK:  snprintf(out, n, T(S_TRULE_STREAK_FMT), r.n); break;
    case TRULE_CAUGHT:  snprintf(out, n, "%s", T(S_TRULE_CAUGHT)); break;
    default:            snprintf(out, n, "?"); break;
  }
}

void jukeRowRect(int i, int *x, int *y, int *w, int *h) {
  int ry = JUKE_ROW_Y(i);
  int half = uiSafeHalfWidthFor(ry, ry + JUKE_ROW_H) - 18;
  if (x) *x = CX - half;
  if (y) *y = ry;
  if (w) *w = half * 2;
  if (h) *h = JUKE_ROW_H;
}

void jukeNavRect(int which, int *x, int *y, int *w, int *h) {
  int half = uiSafeHalfWidthFor(JUKE_NAV_Y, JUKE_NAV_Y + JUKE_NAV_H) - 20;
  if (which < 0) {
    if (x) *x = CX - half;
    if (w) *w = 54;
  } else if (which > 0) {
    if (x) *x = CX + half - 54;
    if (w) *w = 54;
  } else {
    if (x) *x = CX - half + 54 + 8;
    if (w) *w = half * 2 - 2 * (54 + 8);
  }
  if (y) *y = JUKE_NAV_Y;
  if (h) *h = JUKE_NAV_H;
}

void openJukebox() {
  pet.checkTunes(false);
  jukeOpen = true;
  jukePage = 0;
}

bool jukeAudible() {
  return audioCurrentTrack() != 0xFF && audioEnabled() && audioVolume() > 0;
}

void jukeSwipe(int dir) {
  if (dir < 0 && jukePage + 1 < JUKE_PAGES) { jukePage++; sfxPlay(SFX_TAP); }
  else if (dir > 0 && jukePage > 0) { jukePage--; sfxPlay(SFX_TAP); }
  else sfxPlay(SFX_DENY);
}

void jukeTap(int16_t x, int16_t y) {
  for (int which = -1; which <= 1; which++) {
    int nx, ny, nw, nh;
    jukeNavRect(which, &nx, &ny, &nw, &nh);
    if (x >= nx && x <= nx + nw && y >= ny && y <= ny + nh) {
      if (which < 0) { if (jukePage > 0) { jukePage--; sfxPlay(SFX_TAP); } else sfxPlay(SFX_DENY); }
      else if (which > 0) { if (jukePage + 1 < JUKE_PAGES) { jukePage++; sfxPlay(SFX_TAP); } else sfxPlay(SFX_DENY); }
      else { jukeOpen = false; sfxPlay(SFX_TAP); }
      return;
    }
  }
  for (uint8_t i = 0; i < JUKE_PER_PAGE; i++) {
    uint8_t idx = jukePage * JUKE_PER_PAGE + i;
    if (idx >= TUNE_COUNT) break;
    int rx, ry, rw, rh;
    jukeRowRect(i, &rx, &ry, &rw, &rh);
    if (x < rx || x > rx + rw || y < ry || y > ry + rh) continue;
    uint8_t t = JUKE_ORDER[idx];
    if (!pet.tuneUnlocked(t)) { sfxPlay(SFX_DENY); return; }
    if (audioCurrentTrack() == t) {
      audioMusic(MUS_NONE);
      sfxPlay(SFX_TAP);
    } else {
      audioPlayTrack(t);
    }
    return;
  }
}

static void jukeIcon(int cx, int cy, bool playing, uint16_t col) {
  if (playing) gfx->fillRect(cx - 7, cy - 7, 14, 14, col);
  else gfx->fillTriangle(cx - 6, cy - 9, cx - 6, cy + 9, cx + 9, cy, col);
}

void renderJukebox() {
  gfx->fillScreen(RGB565_BLACK);
  gfx->fillCircle(CX, CY, 231, UI_BG_DAY);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(T(S_JUKEBOX)) * 9, 30);
  gfx->print(T(S_JUKEBOX));

  const bool muted = !audioEnabled() || audioVolume() == 0;
  char sub[36];
  if (muted) snprintf(sub, sizeof(sub), "%s", T(S_JUKE_SOUND_OFF));
  else snprintf(sub, sizeof(sub), "%u/%u", (unsigned)(jukePage + 1), (unsigned)JUKE_PAGES);
  gfx->setTextColor(muted ? UI_BAR_BAD : UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(sub) * 6, 60);
  gfx->print(sub);

  uint8_t on = audioCurrentTrack();
  for (uint8_t i = 0; i < JUKE_PER_PAGE; i++) {
    uint8_t idx = jukePage * JUKE_PER_PAGE + i;
    if (idx >= TUNE_COUNT) break;
    uint8_t t = JUKE_ORDER[idx];
    int rx, ry, rw, rh;
    jukeRowRect(i, &rx, &ry, &rw, &rh);
    bool open_ = pet.tuneUnlocked(t);
    bool playing = (on == t);
    uiBoxDraw(rx, ry, rw, rh, 12, playing ? UI_BAR_OK : open_ ? UI_WHITE : UI_TRACK);
    if (open_) {
      uint16_t ink = playing ? UI_WHITE : UI_INK;
      jukeIcon(rx + 24, ry + rh / 2, playing, ink);
      const char *nm = tuneName(t);
      gfx->setTextColor(ink);
      gfx->setTextSize(2);
      gfx->setCursor(rx + 46, ry + rh / 2 - 8);
      gfx->print(nm);
    } else {
      char hint[48];
      jukeHint(t, hint, sizeof(hint));
      gfx->setTextColor(UI_INK_SOFT);
      gfx->setTextSize(1);
      gfx->setCursor(rx + 18, ry + 10);
      gfx->print("???");
      gfx->setTextColor(UI_INK);
      gfx->setCursor(rx + 18, ry + 28);
      gfx->print(hint);
    }
  }

  for (int which = -1; which <= 1; which++) {
    int nx, ny, nw, nh;
    jukeNavRect(which, &nx, &ny, &nw, &nh);
    const bool live = (which == 0) || (which < 0 ? jukePage > 0 : jukePage + 1 < JUKE_PAGES);
    uiBoxDraw(nx, ny, nw, nh, 10, live ? UI_WHITE : UI_TRACK);
    gfx->setTextColor(live ? UI_INK : 0x8410);
    if (which == 0) {
      const char *bl = T(S_CLOSE);
      gfx->setTextSize(2);
      gfx->setCursor(nx + (nw - (int)strlen(bl) * 12) / 2, ny + nh / 2 - 8);
      gfx->print(bl);
    } else {
      gfx->setTextSize(3);
      gfx->setCursor(nx + nw / 2 - 9, ny + nh / 2 - 11);
      gfx->print(which < 0 ? "<" : ">");
    }
  }
  uiChrome();
  gfx->flush();
}

// ---------- who you are raising ----------

// Exchange the creature on the main screen with a stored one.
//
// A TRUE exchange: the live pet takes the slot the newcomer vacates, so this
// needs no free slot and nothing can be lost. Both records carry their full
// care state, so swapping away and back returns the creature exactly as it was
// rather than handing back a blanked copy -- which is the whole reason
// PartyMon grew a care block.
//
// An EGG is the one asymmetric case: it has nothing to bank, so the slot simply
// empties. That is what the old frozen BRING BACK did, and it is the only way
// this can cost you anything.
// JOURNALLED, because the exchange spans two checkpoint records and cannot be one
// commit. Party::focusBegin() carries the essay; the shape here is:
//
//   1. write the intent, holding BOTH creatures        (one small record)
//   2. put the outgoing creature in the slot           (the pair record)
//   3. make the incoming creature the live one         (the pet record)
//   4. retract the intent
//
// A cut anywhere in 2..3 is repaired at boot by focusRecover(), which forces the
// end state rather than guessing which half landed. A cut before 2 leaves the
// game exactly as it was and the journal is replayed onto an unchanged state,
// which lands in the same place.
static bool focusMonValid(const PartyMon &m) {
  if (m.empty() || m.dex > DEX_COUNT || !memchr(m.nick, '\0', sizeof(m.nick))) return false;
  for (uint8_t move : m.moves) if (move >= MOVE_COUNT) return false;
  return true;
}

bool focusSwap(uint8_t slot) {
  if (slot >= PARTY_SLOTS || !party.writable()) return false;
  uint8_t pendingSlot; PartyMon pendingOut, pendingIn; bool pendingEgg; uint32_t pendingGen;
  if (party.focusPending(&pendingSlot, &pendingOut, &pendingEgg, &pendingIn, &pendingGen))
    return false;
  if (!party.writable()) return false;
  PartyMon incoming = party.slots[slot];   // by value: the slot is about to change
  if (!focusMonValid(incoming)) return false;
  const bool wasEgg = pet.isEgg();
  const PartyMon outgoing = wasEgg ? PartyMon() : pet.toPartyMon();
  if (!party.focusBegin(slot, outgoing, wasEgg, incoming, pet.petGeneration()))
    return false;
  focusBlocked = true;
  if (!(wasEgg ? party.releaseAt(slot) : party.replaceAt(slot, outgoing))) return false;
  const uint32_t gen = pet.petGeneration();
  pet.switchTo(incoming);
  if (pet.petGeneration() == gen) {
    // Keep the journal authoritative; normal gameplay must not save over this
    // half-finished exchange before recovery completes it.
    return false;
  }
  const bool acknowledged = party.focusEnd();
  focusBlocked = false;
  return acknowledged;
}

// Finishes a swap that lost power part way through. Called once at boot, AFTER
// pet.begin() -- it needs the pet checkpoint's generation loaded to tell an
// unfinished swap from a stale journal.
void focusRecover() {
  uint8_t slot = 0;
  PartyMon outgoing, incoming;
  bool wasEgg = false;
  uint32_t armedGen = 0;
  if (!party.focusPending(&slot, &outgoing, &wasEgg, &incoming, &armedGen)) {
    focusBlocked = false;
    return;
  }
  focusBlocked = true;
  if (slot >= PARTY_SLOTS || !focusMonValid(incoming) ||
      (!wasEgg && !focusMonValid(outgoing))) {
    static bool reported = false;
    if (!reported) Serial.println("save: invalid focus intent; recovery required, NOT discarding");
    reported = true;
    return;
  }

  // The pet record's generation is the identity PartyMon lacks. switchTo() saves
  // once, so armedGen + 1 means the pet half committed; anything above that means
  // the game saved again afterwards and this journal is merely stale. Replaying
  // either would undo real play.
  if (pet.petGeneration() > armedGen) {
    // A prior pet commit proves the party half landed first. Leave the journal
    // in place if storage is unavailable rather than acknowledging uncertainty.
    if (party.writable() && party.saveHealthy()) party.focusEnd();
    focusBlocked = false;
    return;
  }
  Serial.printf("save: finishing an interrupted focus swap into slot %u\n",
                (unsigned)slot);
  if (!(wasEgg ? party.releaseAt(slot) : party.replaceAt(slot, outgoing))) return;
  const uint32_t gen = pet.petGeneration();
  pet.switchTo(incoming);
  if (pet.petGeneration() == gen) return;
  party.focusEnd();
  focusBlocked = false;
}

// ---------- the bag ----------

// How many pages the field bag needs. One even when empty, so the screen can
// say so instead of drawing nothing and reading as a crash.
// The bag at full height: the title at the top, the BACK hint and the page
// number at the bottom, and the rows as a tallList() sized for the whole item
// catalogue, so the page size does not change as the bag fills.
struct BagTallLayout { int titleY, pageY, backY; TallList rows; };
static BagTallLayout bagTall() {
  BagTallLayout L;
  L.titleY = gInsetTop + 22;
  L.backY = gPanelH - gInsetBot - 40;
  L.pageY = L.backY - 40;
  L.rows = tallList(ITEM_COUNT - 1 + forkBagRows(), L.titleY + 50, L.pageY - 16, 96);
  return L;
}
uint8_t bagPerPage() {
  return uiTallFor(SCR_BAGSCR) ? (uint8_t)bagTall().rows.rows : BAG_PER_PAGE;
}
void bagRowRect(int i, int *x, int *y, int *w, int *h) {
  if (uiTallFor(SCR_BAGSCR)) {
    const TallList R = bagTall().rows;
    *x = TL_X; *y = R.top + i * R.pitch; *w = TL_W; *h = R.h;
    return;
  }
  *x = 76; *y = BAG_ROW_Y(i); *w = 314; *h = 50;
}

// ANDROID FORK: medicine and its shop are the bag's first two rows -- what a
// player opens the bag for when the creature is sick -- and not
// ItemKeys -- items.h is append-only and upstream appends to it (fork.h
// section 6). Both are 0 on the board, so its list is exactly upstream's.
uint8_t forkBagRows() { return forkFeatures() ? 2 : 0; }
static uint8_t bagRowCount() { return (uint8_t)(bag.distinctCount() + forkBagRows()); }

uint8_t bagPages() {
  uint8_t n = bagRowCount();
  const uint8_t per = bagPerPage();
  return n ? (uint8_t)((n + per - 1) / per) : 1;
}

int uiBagRowCenterY(int i) {
  int x, y, w, h;
  bagRowRect(i, &x, &y, &w, &h);
  return y + h / 2;
}

// The battle bag shows 4 items a page -- the move grid's cells -- and holds up
// to 8 kinds (four balls, three potions, FULL HEAL). btlBagPage existed but
// nothing ever moved it, and the draw stopped after 4, so the 5th kind on was
// carried and could not be used in a fight. The rim pages it now.
uint8_t btlBagPages() {
  uint8_t n = 0;
  for (uint8_t i = 0; i < bag.distinctCount(); i++)
    if (itemUsableInBattle(bag.keyAt(i))) n++;
  return n ? (uint8_t)((n + 3) / 4) : 1;
}

// A toast over the bag: what the last item did. Not a dialog -- using a vitamin
// is not a decision, and a confirmation for every tap would make training worse
// than the punching bag it competes with.
static char bagMsg[40] = "";
static uint64_t bagMsgUntil = 0;

static void bagSay(const char *fmt, const char *arg) {
  snprintf(bagMsg, sizeof(bagMsg), fmt, arg);
  bagMsgUntil = deadlineIn(2200);
}

// Applies a field item to the live pet. Returns false when the item was valid
// but had nothing to do -- a fully trained stat, say -- which the caller reports
// rather than silently consuming the item.
static bool bagUseOnPet(ItemKey k) {
  const ItemEntry &e = itemEntry(k);
  if (e.category != IC_TRAIN) return false;
  // The IV-bound ceiling applies here exactly as it does to the punching bag and
  // to a gym reward. An item that could push past trMaxFor() would make the IV
  // roll decorative, which is the one thing it must not be.
  uint8_t *cur;
  uint8_t cap;
  switch ((uint8_t)e.param) {
    case TRAIN_ATK: cur = &pet.trAtk; cap = pet.trMaxAtk(); break;
    case TRAIN_DEF: cur = &pet.trDef; cap = pet.trMaxDef(); break;
    default:        cur = &pet.trSpe; cap = pet.trMaxSpe(); break;
  }
  if (*cur >= cap) return false;
  uint16_t next = (uint16_t)*cur + e.amount;
  *cur = next > cap ? cap : (uint8_t)next;
  pet.saveNow();
  return true;
}

// ANDROID FORK: row 0 is the medicine, row 1 the shop that sells it.
static void drawForkBagRow(uint8_t row, int rx, int y, int rw, int rh, bool tall) {
  const bool med = row == 0;
  const bool usable = med ? forkData.st.medicine > 0 && forkSick(pet)
                          : forkData.st.coins >= FORK_MED_PRICE;
  uiBoxDraw(rx, y, rw, rh, 10, usable ? UI_WHITE : UI_TRACK);
  gfx->setTextColor(usable ? UI_INK : 0x8410);
  const int ts = tall ? 3 : 2;
  gfx->setTextSize(ts);
  const int ty = y + (rh - 8 * ts) / 2;
  gfx->setCursor(rx + 16, ty);
  gfx->print(FT(med ? FS_MEDICINE : FS_BUY_MEDICINE));
  char r[8];
  snprintf(r, sizeof(r), med ? "x%u" : "%u", med ? forkData.st.medicine : FORK_MED_PRICE);
  const int rw2 = (int)strlen(r) * 6 * ts;
  gfx->setCursor(rx + rw - 16 - rw2, ty);
  gfx->print(r);
  if (!med) {   // a coin before the price
    const int cr = 4 * ts;
    gfx->fillCircle(rx + rw - 16 - rw2 - cr - 6, y + rh / 2, cr, UI_BAR_WARN);
    gfx->drawCircle(rx + rw - 16 - rw2 - cr - 6, y + rh / 2, cr, UI_INK);
  }
}

static void bagSay(const char *fmt, const char *arg);
static void forkBagTap(uint8_t row) {
  if (row == 0) {
    if (!forkData.st.medicine || pet.isEgg()) { sfxPlay(SFX_DENY); return; }
    if (!forkCure(pet)) { sfxPlay(SFX_DENY); bagSay("%s", FT(FS_NOT_SICK)); return; }
    sfxPlay(SFX_TAP);
    bagSay("%s", FT(FS_CURED));
    return;
  }
  if (!forkBuyMedicine()) { sfxPlay(SFX_DENY); bagSay("%s", FT(FS_NO_COINS)); return; }
  sfxPlay(SFX_TAP);
  bagSay("%s", FT(FS_BOUGHT));
}

void renderBag() {
  const bool tall = uiTallFor(SCR_BAGSCR);
  BagTallLayout TL = {};
  if (tall) TL = bagTall();
  // the middle of the canvas, where the empty note and a message sit
  const int midY = tall ? gPanelH / 2 : CY;
  uiPanelBg();
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(tall ? 3 : 2);
  gfx->setCursor(CX - (int)strlen(T(S_BAG)) * (tall ? 9 : 6), tall ? TL.titleY : 40);
  gfx->print(T(S_BAG));

  uint8_t n = bagRowCount();
  uint8_t pages = bagPages();
  if (bagPage >= pages) bagPage = 0;
  // ANDROID FORK: the coin purse, under the title.
  if (forkFeatures()) {
    char purse[24];
    snprintf(purse, sizeof(purse), FT(FS_COINS_FMT), (unsigned long)forkData.st.coins);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    // under the title, in the gap above the first row (rows start at +50)
    gfx->setCursor(CX - (int)strlen(purse) * 6, tall ? TL.titleY + 28 : 66);
    gfx->print(purse);
  }
  gfx->setTextSize(2);
  if (!n) {
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setCursor(CX - (int)strlen(T(S_BAG_EMPTY)) * 6, midY - 8);
    gfx->print(T(S_BAG_EMPTY));
  }
  const uint8_t per = bagPerPage();
  for (uint8_t i = 0; i < per; i++) {
    uint8_t idx = (uint8_t)(bagPage * per + i);
    if (idx >= n) break;
    int rx, y, rw, rh;
    bagRowRect(i, &rx, &y, &rw, &rh);
    const uint8_t nFork = forkBagRows();
    if (idx < nFork) { drawForkBagRow(idx, rx, y, rw, rh, tall); continue; }
    ItemKey k = bag.keyAt(idx - nFork);
    bool usable = itemUsableInField(k);
    uiBoxDraw(rx, y, rw, rh, 10, usable ? UI_WHITE : UI_TRACK);
    gfx->setTextColor(usable ? UI_INK : 0x8410);
    const int ts = tall ? 3 : 2;   // 12 characters at size 3 fit the list width
    gfx->setTextSize(ts);
    const int ty = y + (rh - 8 * ts) / 2;
    gfx->setCursor(rx + 16, ty);
    gfx->print(itemEntry(k).name);
    char cnt[8];
    snprintf(cnt, sizeof(cnt), "x%u", bag.count(k));
    gfx->setCursor(rx + rw - 16 - (int)strlen(cnt) * 6 * ts, ty);
    gfx->print(cnt);
  }
  // A page NUMBER, not a dot row: the catalogue is append-only and a dot per
  // page stopped fitting the round panel once the Pokedex reached 25 of them.
  if (pages > 1) {
    char pg[12];
    snprintf(pg, sizeof(pg), "%u/%u", bagPage + 1, pages);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(pg) * 6, tall ? TL.pageY : 386);
    gfx->print(pg);
  }
  if (bagMsgUntil && deadlinePending(bagMsgUntil)) {
    uiBoxDraw(66, midY - 26, 334, 52, 12, UI_WHITE);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(bagMsg) * 6, midY - 8);
    gfx->print(bagMsg);
  }
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(T(S_BACK)) * 6, tall ? TL.backY : 414);
  if (gPanelRound) gfx->print(T(S_BACK));   // the phone has its back arrow
  uiChrome();
  gfx->flush();
}

void bagTap(int16_t x, int16_t y) {
  uint8_t n = bagRowCount();
  const uint8_t per = bagPerPage();
  for (uint8_t i = 0; i < per; i++) {
    uint8_t idx = (uint8_t)(bagPage * per + i);
    if (idx >= n) break;
    int rx, ry, rw, rh;
    bagRowRect(i, &rx, &ry, &rw, &rh);
    if (x < rx || x > rx + rw || y < ry || y > ry + rh) continue;
    const uint8_t nFork = forkBagRows();
    if (idx < nFork) { forkBagTap(idx); return; }
    ItemKey k = bag.keyAt(idx - nFork);
    if (!itemUsableInField(k) || pet.isEgg()) { sfxPlay(SFX_DENY); return; }
    // ANDROID FORK: nobody to give it to while it is out (fork.h section 8)
    if (forkAway(pet)) { sfxPlay(SFX_DENY); bagSay("%s", FT(FS_EXP_AWAY_BAG)); return; }
    if (!bagUseOnPet(k)) { sfxPlay(SFX_DENY); bagSay("%s", T(S_ITEM_NOUSE)); return; }
    bag.consume(k);
    sfxPlay(SFX_TAP);
    bagSay(T(S_ITEM_USED), itemEntry(k).name);
    return;
  }
  if (y > 380) bagOpen = false;   // only the bottom BACK band, not a missed row (#24)
}

// ---------- wild encounters ----------

// Rolls a whole wild individual and opens the fight.
//
// The species, the level band, the tier and the shiny roll are all decided
// HERE and remembered, because a capture has to hand back the creature that was
// actually fought. Re-rolling any of it at capture time would mean the thing
// you caught was not the thing on screen.
bool startWildBattle(uint8_t region, bool hard) {
  if (pet.isEgg() || pet.ceremony != CER_NONE) return false;
  if (region >= REGION_COUNT || !regionAvailable(region)) return false;
  // The level FIRST, so the species can be one that exists at it: an evolved
  // form below the level it evolves at (a level 2 INFERNAPE) is not offered.
  uint8_t lo = wildLevelMin(pet.level(), hard);
  uint8_t hi = wildLevelMax(pet.level(), hard);
  const uint8_t lvl = (uint8_t)(lo + random(hi - lo + 1));
  // ANDROID FORK: a mythical earned by completing a Pokedex takes the encounter
  // (fork.h section 21); the pools below never hold one. No roll is spent
  // unless one is due, so the board's sequence is untouched.
  int16_t myth = forkMythicalDue(pet);
  if (myth && !forkMythicalMeet(myth, (uint8_t)random(100))) myth = 0;
  uint8_t tier = wildTierForRoll((uint8_t)random(100));
  int16_t dex = myth ? myth
                     : wildPickSpecies(region, tier, (uint32_t)random(65536) * 31u + random(31), lvl);
  // A tier can be empty: only some packs installed, or -- for the evolved tier
  // below a region's first evolution level (7 in Kanto) -- nothing evolved can
  // exist yet. Fall back to a common one rather than refusing the encounter,
  // since "nothing happened" reads as a broken button. Rare and legendary
  // rolls are never moved: base forms exist at every level.
  if (!dex) dex = wildPickSpecies(region, R_COMUN, random(65536), lvl);
  if (!dex) return false;

  wildDex = dex;
  wildLvl = lvl;
  for (int i = 0; i < 4; i++) wildIv[i] = (uint8_t)(8 + random(24));
  if (myth) forkMythicalIvs(wildIv);   // ANDROID FORK: as a legendary hatches
  // Bonus 0: nothing in this build earns one yet, so every wild shiny is the
  // flat 1/4096. The parameter stays because it is where a farewell reward
  // would land, and wild_test already pins the curve it would follow.
  wildShiny = wildRollShiny((uint32_t)random(WILD_SHINY_SCALE));
  wildApplyShiny(wildShiny, wildIv[0], wildIv[1], wildIv[2], wildIv[3]);
  wildCaught = false;
  wildDropN = 0;

  buildSquad(0, TRAINER_TEAM_MAX, squadMask);
  if (!btlSquadN) return false;

  // Built through Pet like every other opponent, so it uses the same stat
  // formula and the same learnset-driven moveset the player's creature does.
  Pet foe;
  foe.dbgHatchAs(dex, wildShiny);
  foe.ivAtk = wildIv[0]; foe.ivDef = wildIv[1];
  foe.ivSpe = wildIv[2]; foe.ivHp = wildIv[3];
  foe.ageMinutes = (uint32_t)(wildLvl ? wildLvl - 1 : 0) * MINUTES_PER_LEVEL;
  foe.relearnFromLevel();
  combatantFromPet(btlFoe, foe);
  btlFoe.shiny = wildShiny;

  btlWild = true;
  btlLink = false;
  btlTrainer = -1;
  btlHard = hard;
  btlFoeAt = 0;
  btlFoeSquadN = 0;
  btlMsgCount = 0;
  btlOver = false;
  btlWon = false;
  btlMenu = 0;
  btlBagPage = 0;
  btlWinUntil = 0;
  btlWinItem = ITEM_NONE;
  btlSwapWho = -1;
  btlFaintUntil[0] = btlFaintUntil[1] = 0;
  btlEnterUntil[0] = btlEnterUntil[1] = 0;
  btlHpShown[0] = btlYou.maxHp;
  btlHpShown[1] = btlFoe.maxHp;
  btlSyncSprite(0, btlYou);
  btlSyncSprite(1, btlFoe);
  audioMusic(MUS_BATTLE);
  btlPlayStart();   // ANDROID FORK: both step in; nothing on the board
  audioCry(btlFoe.dex);
  btlLungeUntil[0] = btlLungeUntil[1] = 0;
  btlHitUntil[0] = btlHitUntil[1] = 0;
  battleOpen = true;
  btlSay(T(S_WILD_MET), DEX_TBL[dex].name);
  if (myth) btlSay("%s", FT(FS_MYTH_MET));   // ANDROID FORK
  return true;
}

// The wild creature as a storable record. It goes through the same PartyMon the
// party and box already hold, so a caught creature is a first-class member the
// moment it lands: it can be swapped in, raised, evolved and battled with.
PartyMon caughtPartyMon(int16_t dex, uint8_t lvl, const uint8_t iv[4], bool shiny, const uint8_t moves[MOVE_SLOTS]);
PartyMon wildToPartyMon() { return caughtPartyMon(wildDex, wildLvl, wildIv, wildShiny, btlFoe.moves); }
// ANDROID FORK: split out of wildToPartyMon() so the adventures' keep builds
// its record by the same rules (fork_adv.h).
PartyMon caughtPartyMon(int16_t dex, uint8_t lvl, const uint8_t iv[4], bool shiny, const uint8_t moves[MOVE_SLOTS]) {
  const uint8_t wildLvl = lvl;   // the rules below were written against the wild globals
  PartyMon m;
  m.dex = dex;
  m.level = wildLvl;
  m.ivAtk = iv[0]; m.ivDef = iv[1];
  m.ivSpe = iv[2]; m.ivHp = iv[3];
  m.shiny = shiny ? 1 : 0;
  for (int i = 0; i < MOVE_SLOTS; i++) m.moves[i] = moves[i];
  // A caught creature has real care state from the start rather than being a
  // v0 record, so switching to it does not reset a creature that was never
  // banked in the first place. Its age IS its level: nothing raised it.
  m.stateVersion = PARTYMON_STATE_VERSION;
  m.ageMinutes = (uint32_t)(wildLvl ? wildLvl - 1 : 0) * MINUTES_PER_LEVEL;
  m.realAgeMin = 0;            // its real age is counted from the capture
  m.lastLearnLevel = wildLvl;   // do not replay gates it already passed
  // Caught already at/past the active farewell level: nobody raised it there,
  // so its farewell -- and the blessed egg that comes with it -- is not on offer.
  if (wildLvl >= gFarewellLevel) m.berryKnown |= PM_FAREWELL;
  m.setOrigin(ORIGIN_WILD);     // a capture, and so is everything it evolves into
  return m;
}

// ---------- training submenu (5th icon) ----------

// Bars here show progress toward the IV-capped ceiling, not a raw stat: 100%
// means this individual cannot train the stat any higher, which is the whole
// point of trMaxFor() gating training by IV.
static uint8_t trainPct(uint8_t cur, uint8_t cap) {
  return cap ? (uint8_t)((uint16_t)cur * 100 / cap) : 0;
}

void renderTrain() {
  for (int y = uiCanvasTop(); y < uiCanvasBot(); y += 2)
    gfx->drawFastHLine(0, y, 466, gNight ? 0x0000 : 0x2104);

  const TrainLayout L = trainLayout();
  uiBoxDraw(L.x, L.y, L.w, L.h, 18, UI_WHITE);

  gfx->setTextColor(UI_INK);
  gfx->setTextSize(L.titleSize);
  gfx->setCursor(CX - (int)strlen(T(S_TRAIN)) * 3 * L.titleSize, L.titleY);
  gfx->print(T(S_TRAIN));

  const char *lbl[TRAIN_ROWS] = { T(S_TR_ATK), T(S_TR_SPE), T(S_TR_DEF), T(S_MEMO) };
  uint8_t cur[TRAIN_ROWS] = { pet.trAtk, pet.trSpe, pet.trDef, 0 };
  uint8_t cap[TRAIN_ROWS] = { pet.trMaxAtk(), pet.trMaxSpe(), pet.trMaxDef(), 0 };
  const int ts = L.textSize + 1;   // the row label: 2 on the board, 3 on the phone

  for (int i = 0; i < TRAIN_ROWS; i++) {
    int y = L.row0 + i * L.pitch;
    uiBoxDraw(L.rowX, y, L.rowW, L.rowH, 12, UI_BG_DAY);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(ts);
    gfx->setCursor(L.rowX + 14, y + L.labelDy);
    gfx->print(lbl[i]);

    // The MEMORY row has no bar, because it trains no stat -- it pays in joy and
    // bond. Drawing a progress bar for it would promise a ceiling to fill, and
    // there is none; the record goes there instead, which is what it does have.
    if (i == TRAIN_ROW_MEMO) {
      char r[22];
      snprintf(r, sizeof(r), T(S_REC_FMT), pet.quizHi);
      gfx->setTextColor(UI_INK_SOFT);
      gfx->setTextSize(L.textSize);
      gfx->setCursor(L.rowX + 14, y + L.barDy);
      gfx->print(r);
      continue;
    }
    uint8_t pct = trainPct(cur[i], cap[i]);
    int bx = L.rowX + 14, bw = L.rowW - 28, bh = L.barH, by = y + L.barDy;
    gfx->fillRoundRect(bx, by, bw, bh, 4, UI_TRACK);
    int fw = (bw - 4) * pct / 100;
    if (fw > 0)
      gfx->fillRoundRect(bx + 2, by + 2, fw, bh - 4, 3, pct >= 100 ? UI_BAR_OK : UI_BAR_WARN);
  }

  // a hint wider than the sheet drops back a size rather than overrunning it
  int hs = L.textSize;
  while (hs > 1 && (int)strlen(T(S_TR_DEF_HINT)) * 6 * hs > L.w - 24) hs--;
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(hs);
  gfx->setCursor(CX - (int)strlen(T(S_TR_DEF_HINT)) * 3 * hs, L.hintY);
  gfx->print(T(S_TR_DEF_HINT));
  gfx->flush();   // without this the panel never updates and the screen freezes
}

// ---------- the box ----------
// Storage past the six that fight. A creature is moved by picking a party slot
// and then a box slot, which swaps them -- so one gesture covers deposit,
// withdraw and exchange rather than needing three.

// Should box slot `a` be drawn AFTER slot `b` under the current order?
//
// Empty slots always last, whatever the key: a grid with holes punched through it
// is harder to read than a full one, and the empty cells are only there to be
// swap targets anyway.
static bool boxSortAfter(uint16_t a, uint16_t b) {
  const PartyMon &ma = party.box[a], &mb = party.box[b];
  if (ma.empty() != mb.empty()) return ma.empty();
  if (ma.empty()) return false;                  // both empty: keep slot order
  if (boxSort == BSORT_DEX) {
    if (ma.dex != mb.dex) return ma.dex > mb.dex;
  } else if (boxSort == BSORT_LEVEL) {
    if (ma.level != mb.level) return ma.level < mb.level;   // strongest first
  }
  return false;      // equal keys: leave them in slot order, so this is STABLE
}

// Which REAL box slot a visual position shows.
//
// A VIEW PERMUTATION, NEVER A DATA ONE, and that is not a style preference.
// party.box[] is half of a CRC-checked checkpoint written as one record with the
// party; reordering the array would rewrite the largest blob in the store every
// time somebody glanced at the box, and boxDetail/boxSel/boxSwapFrom all carry
// REAL indices into it, so a sort landing mid-gesture would retarget a pending
// swap onto a different creature. Cache the sorted LOOK until a committed
// mutation or load changes the collection revision, not once per drawn cell.
//
// box_test asserts this is a BIJECTION for every mode, because the one bug class
// that matters here is two visual cells resolving to the same real slot -- which
// is how a creature gets overwritten.
uint16_t boxSlotFor(uint16_t visual) {
  if (visual >= BOX_SLOTS) return 0;
  if (boxSort == BSORT_SLOT || !party.box.data()) return visual;
  static uint16_t order[BOX_SLOTS];
  static uint32_t revision = 0;
  static uint8_t mode = BSORT_COUNT;
  if (mode != boxSort || revision != party.revision()) {
    for (uint16_t i = 0; i < BOX_SLOTS; i++) order[i] = i;
    std::sort(order, order + BOX_SLOTS, [](uint16_t a, uint16_t b) {
      if (boxSortAfter(a, b)) return false;
      if (boxSortAfter(b, a)) return true;
      return a < b;  // deterministic slot order for equal keys, including empties
    });
    mode = boxSort;
    revision = party.revision();
  }
  return order[visual];
}

const char *boxSortName() {
  switch (boxSort) {
    case BSORT_DEX:   return T(S_SORT_DEX);
    case BSORT_LEVEL: return T(S_SORT_LVL);
    default: return T(S_SORT_SLOT);
  }
}

bool boxHubHold(int16_t x, int16_t y) {
  if (uiCurrentScreen() != SCR_BOX || boxDetail || boxJumpOpen ||
      movePickOpen || releaseConfirm || !partyHubAt(x, y)) return false;
  boxJumpOpen = true;
  sfxPlay(SFX_TAP);
  return true;
}

void boxJumpRect(int dir, int *x, int *y, int *w, int *h) {
  if (x) *x = CX - 110;
  if (y) *y = dir < 0 ? 130 : 242;
  if (w) *w = 220;
  if (h) *h = UI_TAP_FINGER;
}

void renderBox() {
  if (uiTall()) { renderBoxTall(); return; }
  uiPanelBg();
  char head[32];
  snprintf(head, sizeof(head), T(S_BOX_FMT), party.boxCount(), BOX_SLOTS);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(head) * 6, 40);
  gfx->print(head);
  drawSaveWarning();
  if (boxJumpOpen) {
    char pg[12];
    snprintf(pg, sizeof(pg), "%u/%u", (unsigned)(boxPage + 1),
             (unsigned)(BOX_SLOTS / BOX_PER_PAGE));
    gfx->setCursor(CX - (int)strlen(pg) * 6, 86);
    gfx->print(pg);
    for (int dir = -1; dir <= 1; dir += 2) {
      int x, y, w, h;
      boxJumpRect(dir, &x, &y, &w, &h);
      gfx->fillRoundRect(x, y, w, h, 16, UI_TRACK);
      gfx->setCursor(CX - 18, y + h / 2 - 8);
      gfx->print(dir < 0 ? "-10" : "+10");
    }
    gfx->setCursor(CX - strlen(T(S_BACK)) * 6, 392);
    gfx->print(T(S_BACK));
    gfx->flush();
    return;
  }
  if (boxSwapFrom) {
    const PartyMon &p = party.slots[boxSwapFrom - 1];
    char sub[40];
    snprintf(sub, sizeof(sub), T(S_BOX_SWAP),
             p.empty() ? "-" : (p.nick[0] ? p.nick : DEX_TBL[p.dex].name));
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(1);
    gfx->setCursor(CX - (int)strlen(sub) * 3, PSLOT_PROMPT_Y);
    gfx->print(sub);
  }
  for (uint8_t i = 0; party.box.data() && i < BOX_PER_PAGE; i++) {
    uint16_t visual = (uint16_t)boxPage * BOX_PER_PAGE + i;
    if (visual >= BOX_SLOTS) break;
    drawPartySlot(i, party.box[boxSlotFor(visual)]);
  }
  {
    // The hub carries the page AND the order, and tapping it cycles the order --
    // see boxTap(). It is the easiest place to hit on a round panel, and it used
    // to answer a tap by closing the box, which is what BACK and a swipe already
    // do twice over.
    char pg[12];
    snprintf(pg, sizeof(pg), "%u/%u", (unsigned)(boxPage + 1),
             (unsigned)(BOX_SLOTS / BOX_PER_PAGE));
    drawPartyHub(pg, boxSortName(), boxSwapFrom != 0);
  }
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(1);
  gfx->setCursor(CX - 27, 375);
  gfx->print("1s: +/-10");
  gfx->setTextSize(2);
  gfx->setCursor(CX - strlen(T(S_BACK)) * 6, 402);
  gfx->print(T(S_BACK));
  uiChrome();
  gfx->flush();
}

void boxTap(int16_t x, int16_t y) {
  if (!party.box.data()) { boxOpen = false; boxDetail = 0; sfxPlay(SFX_DENY); return; }
  if (boxJumpOpen) {
    for (int dir = -1; dir <= 1; dir += 2) {
      int bx, by, w, h;
      boxJumpRect(dir, &bx, &by, &w, &h);
      if (x < bx || x >= bx + w || y < by || y >= by + h) continue;
      int page = (int)boxPage + dir * 10;
      const int last = BOX_SLOTS / BOX_PER_PAGE - 1;
      boxPage = (uint8_t)(page < 0 ? 0 : page > last ? last : page);
      sfxPlay(SFX_TAP);
      return;
    }
    boxJumpOpen = false;
    return;
  }
  // The sheet is checked first and is modal in the same way the party's is.
  if (boxDetail) {
    if (releaseConfirm) { monSheetConfirmTap(x, y, true); return; }
    if (monSheetBtn(x, y, true)) {          // TO PARTY
      int free = party.firstFree();
      if (free < 0) {
        boxSel = boxDetail;
        boxDetail = 0;
        boxOpen = false;
        sfxPlay(SFX_TAP);
        return;
      }
      if (!party.swapPartyBox((uint8_t)free, boxDetail - 1)) { sfxPlay(SFX_DENY); return; }
      boxDetail = 0;
      boxSel = 0;
      sfxPlay(SFX_MEDAL);
      return;
    }
    if (monSheetBtn(x, y, false)) {         // RELEASE -- ask first, always
      releaseConfirm = true;
      sfxPlay(SFX_TAP);
      return;
    }
    if (y > 380) {                          // only the bottom BACK band (#24)
      boxDetail = 0;
      releaseConfirm = false;
      sfxPlay(SFX_TAP);
    }
    return;
  }
  // The hub cycles the order. Checked BEFORE the slots: the hub sits in the
  // middle of the ring and does not overlap them, but ordering it first keeps the
  // rule "the thing drawn on top answers first" true here as everywhere else.
  if (partyHubAt(x, y)) {
    boxSort = (uint8_t)((boxSort + 1) % BSORT_COUNT);
    // A pending swap is armed against a REAL slot, so re-ordering the view does
    // not invalidate it -- boxSlotFor() is a permutation of the same slots. The
    // open sheet is closed anyway, because it was opened from a visual position
    // the player can no longer see.
    boxDetail = 0;
    releaseConfirm = false;
    sfxPlay(SFX_TAP);
    return;
  }
  const uint8_t perView = boxPerView(), first = boxViewPage();
  for (uint8_t i = 0; i < perView; i++) {
    uint16_t visual = (uint16_t)first * BOX_PER_PAGE + i;
    if (visual >= BOX_SLOTS) break;
    uint16_t idx = boxSlotFor(visual);
    if (partySlotAt(x, y) != (int)i) continue;
    if (boxSwapFrom) {           // a party slot is waiting: complete the trade
      if (party.slots[boxSwapFrom - 1].empty() && party.box[idx].empty()) {
        sfxPlay(SFX_DENY);
        return;
      }
      if (!party.swapPartyBox(boxSwapFrom - 1, idx)) { sfxPlay(SFX_DENY); return; }
      boxSwapFrom = 0;
      boxSel = 0;
      sfxPlay(SFX_MEDAL);
      return;
    }
    // Otherwise open its SHEET. It used to go straight to the party, which is a
    // lot to happen from one tap and left nowhere to put RELEASE; the sheet
    // offers TO PARTY explicitly and shows what you are about to move.
    if (party.box[idx].empty()) { sfxPlay(SFX_DENY); return; }
    boxDetail = idx + 1;
    releaseConfirm = false;
    sfxPlay(SFX_TAP);
    return;
  }
  // Only the bottom BACK band closes: a slightly missed circle used to close
  // the box and lose your page (issue #24). Swipe down also goes back.
  if (y > 380) {
    boxOpen = false;
    boxSwapFrom = 0;
    boxDetail = 0;
    releaseConfirm = false;
  }
}

// ---------- party ----------

void drawPartySlot(int i, const PartyMon &m) {
  int cx, cy;
  partySlotPos(i, &cx, &cy);
  gfx->fillCircle(cx, cy, PSLOT_R, m.empty() ? UI_TRACK : UI_WHITE);
  gfx->drawCircle(cx, cy, PSLOT_R, UI_INK);
  gfx->drawCircle(cx, cy, PSLOT_R - 1, UI_INK);
  if (m.empty()) {
    gfx->setTextColor(0x8410);
    gfx->setTextSize(2);
    gfx->setCursor(cx - (int)strlen(T(S_PARTY_EMPTY)) * 6, cy - 8);
    gfx->print(T(S_PARTY_EMPTY));
    return;
  }
  const uint8_t *th = monThumb(m);
  if (th) drawThumb(th, cx - 24, cy - 44, 1, false);
  const DexEntry &d = DEX_TBL[m.dex];
  const char *nm = m.nick[0] ? m.nick : d.name;
  gfx->setTextColor(d.accent);
  gfx->setTextSize(1);
  gfx->setCursor(cx - (int)strlen(nm) * 3, cy + 8);
  gfx->print(nm);
  if (m.shiny) {
    gfx->setTextColor(UI_BAR_WARN);
    gfx->setCursor(cx + (int)strlen(nm) * 3 + 3, cy + 8);
    gfx->print("*");
  }
  char lv[12];
  snprintf(lv, sizeof(lv), T(S_LVL_FMT), (unsigned)m.level);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(cx - (int)strlen(lv) * 6, cy + 20);
  gfx->print(lv);
}

// The hub in the middle of the ring. On the party it is the BOX button; in the
// box it is the page. Either way the centre of a round panel is the easiest
// place on it to hit, so the primary action belongs there.
void drawPartyHub(const char *top, const char *bot, bool armed) {
  gfx->fillCircle(CX, PSLOT_CY, PSLOT_HUB_R, armed ? UI_BAR_WARN : UI_BG_DAY);
  gfx->drawCircle(CX, PSLOT_CY, PSLOT_HUB_R, UI_INK);
  gfx->drawCircle(CX, PSLOT_CY, PSLOT_HUB_R - 1, UI_INK);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(top) * 6, PSLOT_CY - 14);
  gfx->print(top);
  gfx->setTextSize(1);
  gfx->setCursor(CX - (int)strlen(bot) * 3, PSLOT_CY + 10);
  gfx->print(bot);
}

void renderParty() {
  if (uiTall()) { renderPartyTall(); return; }
  uiPanelBg();

  char head[24];
  snprintf(head, sizeof(head), T(S_PARTY_FMT), party.count());
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(head) * 9, 42);
  gfx->print(head);

  // the box lives behind the hub in the middle of the ring; it also shows how
  // full it is, so the player knows there is anything in there without opening
  if (!partyPick) {
    char bl[24];
    snprintf(bl, sizeof(bl), "%u/%u", party.boxCount(), BOX_SLOTS);
    drawPartyHub(bl, T(S_BOX_BTN), boxSwapFrom != 0);
  }

  if (boxSel && party.box.data() && boxSel <= BOX_SLOTS) {
    const PartyMon &b = party.box[boxSel - 1];
    char sw[44];
    snprintf(sw, sizeof(sw), T(S_BOX_SWAP),
             b.nick[0] ? b.nick : DEX_TBL[b.dex].name);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(1);
    gfx->setCursor(CX - (int)strlen(sw) * 3, PSLOT_PROMPT_Y);
    gfx->print(sw);
  }

  // when a newcomer is waiting, say so instead of the usual hint. The urgency
  // is carried by the red CLOSE button below, not by tinting the sentence:
  // UI_BAR_BAD as small text on cream is 3.2:1.
  if (partyPick) {
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(1);
    gfx->setCursor(CX - (int)strlen(T(S_PARTY_FULL)) * 3, PSLOT_PROMPT_Y);
    gfx->print(T(S_PARTY_FULL));
  }

  for (int i = 0; i < PARTY_SLOTS; i++) drawPartySlot(i, party.slots[i]);

  // exit: an explicit button, always in the same place
  const char *ex = partyPick ? T(S_PARTY_LETGO) : T(S_CLOSE);
  uiBoxDraw(PARTYCLOSE_X, PARTYCLOSE_Y, PARTYCLOSE_W, PARTYCLOSE_H, 12, partyPick ? UI_BAR_BAD : UI_TRACK);
  gfx->setTextColor(partyPick ? UI_WHITE : UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(ex) * 6, PARTYCLOSE_Y + 14);
  gfx->print(ex);
  uiChrome();
  gfx->flush();
}

// ---------- teclado para renombrar ----------

static const char KB_KEYS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ.-";  // 28 + DEL + OK = 30
#define KB_COLS 6
#define KB_ROWS 5
#define KB_KEYS_N 30

// The keyboard in both shapes. The board's is a 6x5 grid of 64 x 52 cells
// under the name field. At full height the keys widen to the canvas and grow
// to finger height at the bottom, nearest the thumb, with the title and the
// field centred in the space above them. Draw, tap and tall_test all read
// this; nothing else types a key position.
struct KbLayout {
  int titleY, titleText;
  int fieldX, fieldY, fieldW, fieldH, fieldText;
  int keysX, keysY, pitchX, pitchY, gap, keyText;
};
static KbLayout kbLayout() {
  KbLayout L;
  if (!uiTallFor(SCR_KEYBOARD)) {
    L.titleY = 56; L.titleText = 2;
    L.fieldX = 83; L.fieldY = 84; L.fieldW = 300; L.fieldH = 40; L.fieldText = 3;
    L.keysX = 40; L.keysY = 150; L.pitchX = 64; L.pitchY = 52; L.gap = 6; L.keyText = 2;
    return L;
  }
  const int margin = 16, bottom = gPanelH - gInsetBot - 24;
  L.pitchX = (466 - 2 * margin) / KB_COLS;
  L.keysX = (466 - L.pitchX * KB_COLS) / 2;
  L.gap = 10;
  // as tall as the room allows, capped so the keys stay key-shaped
  const int head = 48 + 72 + 32;   // title, field and the space between
  int pitch = (bottom - (gInsetTop + head + 24)) / KB_ROWS;
  if (pitch > 100) pitch = 100;
  L.pitchY = pitch;
  L.keysY = bottom - pitch * KB_ROWS;
  L.keyText = 3;
  L.fieldW = 400; L.fieldH = 72; L.fieldText = 4;
  L.fieldX = (466 - L.fieldW) / 2;
  const int room = L.keysY - gInsetTop;
  L.titleY = gInsetTop + (room - head) / 2;
  L.fieldY = L.titleY + 48;
  L.titleText = 3;
  return L;
}
// Key i's hit cell: the full pitch, so the gap between two drawn keys still
// belongs to one of them, exactly as on the board.
void uiKbKeyRect(int i, int *x, int *y, int *w, int *h) {
  const KbLayout L = kbLayout();
  *x = L.keysX + (i % KB_COLS) * L.pitchX;
  *y = L.keysY + (i / KB_COLS) * L.pitchY;
  *w = L.pitchX; *h = L.pitchY;
}

// The keyboard is shared, so it has to be told what it is naming. It used to
// hardcode pet.rename() on commit, which is why a second caller needed this.
void openKeyboardFor(uint8_t target) {
  kbTarget = target;
  kbOpen = true;
  const char *cur = (target == KB_TRAINER) ? pet.trainerName : pet.nick;
  strncpy(nameBuf, cur, sizeof(nameBuf) - 1);
  nameBuf[sizeof(nameBuf) - 1] = 0;
  nameLen = strlen(nameBuf);
}
void openKeyboard() { openKeyboardFor(KB_PET); }

void renderKeyboard() {
  const KbLayout L = kbLayout();
  uiPanelBg();
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(L.titleText);
  gfx->setCursor(CX - strlen(T(S_NAME)) * 3 * L.titleText, L.titleY);
  gfx->print(T(S_NAME));
  // buffer actual
  uiBoxDraw(L.fieldX, L.fieldY, L.fieldW, L.fieldH, 8, UI_WHITE);
  gfx->setTextSize(L.fieldText);
  gfx->setCursor(L.fieldX + 12, L.fieldY + (L.fieldH - 8 * L.fieldText) / 2 + 2);
  gfx->print(nameLen ? nameBuf : "_");

  const int cw = 6 * L.keyText, ch = 8 * L.keyText;   // one glyph cell
  for (int i = 0; i < KB_KEYS_N; i++) {
    int x, y, w, h;
    uiKbKeyRect(i, &x, &y, &w, &h);
    const int kw = w - L.gap, kh = h - L.gap;
    bool special = (i >= 28);
    uiBoxDraw(x, y, kw, kh, 6, special ? UI_BAR_WARN : UI_WHITE);
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(L.keyText);
    if (i < 28) {
      gfx->setCursor(x + w / 2 - cw * 3 / 4, y + h / 2 - ch * 5 / 8);
      gfx->print(KB_KEYS[i]);
    } else {
      const char *lab = (i == 28) ? "<-" : "OK";
      gfx->setCursor(x + w / 2 - cw * 5 / 4, y + h / 2 - ch * 5 / 8);
      gfx->print(lab);
    }
  }
  gfx->flush();
}

void keyboardTap(int16_t x, int16_t y) {
  const KbLayout L = kbLayout();
  // The board's arithmetic is kept as it was: it truncates toward zero, so a
  // tap just left of or above the grid still takes the first column or row.
  // At full height that band is the space under the name field, so it is not.
  if (uiTallFor(SCR_KEYBOARD) && (x < L.keysX || y < L.keysY)) return;
  int col = (x - L.keysX) / L.pitchX, row = (y - L.keysY) / L.pitchY;
  if (col < 0 || col >= KB_COLS || row < 0 || row >= KB_ROWS) return;
  int i = row * KB_COLS + col;
  if (i >= KB_KEYS_N) return;
  if (i == 28) {  // borrar
    if (nameLen) nameBuf[--nameLen] = 0;
  } else if (i == 29) {  // OK
    if (kbTarget == KB_TRAINER) pet.renameTrainer(nameBuf);
    else pet.rename(nameBuf);
    kbOpen = false;
  } else if (nameLen < sizeof(nameBuf) - 1) {
    nameBuf[nameLen++] = KB_KEYS[i];
    nameBuf[nameLen] = 0;
  }
}

// ---------- galeria pokedex ----------

#define GAL_X 73
#define GAL_Y 84
#define GAL_CELL 80

// The grid in both shapes. The board's is 4x4 of 80 px under a tappable
// filter strip; at full height the cells widen to the list width, the strip
// becomes a pill, and as many rows fit as the canvas allows -- 28 a view on a
// 1010-tall canvas, so Kanto is six views instead of ten. Draw, tap and
// galleryPages() all read this; nothing types 16 or 4 any more.
struct GalLayout {
  int titleY, filtTop, filtBot;   // the view buttons' band
  int x, y, cell, cols, rows;
  int pgY;                        // the page number
};
static GalLayout galLayout() {
  GalLayout L;
  if (!uiTallFor(SCR_GALLERY)) {
    L.titleY = 36; L.filtTop = GAL_VBTN_Y; L.filtBot = GAL_VBTN_Y + GAL_VBTN_H;
    L.x = GAL_X; L.y = GAL_Y; L.cell = GAL_CELL; L.cols = 4; L.rows = 4;
    L.pgY = 410;
    return L;
  }
  int navY, dotY;
  uiBottomNav(&navY, &dotY);
  L.titleY = gInsetTop + 20;
  L.filtTop = gInsetTop + 58;
  L.filtBot = L.filtTop + 56;
  L.cols = 4;
  L.cell = TL_W / L.cols;
  L.x = TL_X + (TL_W - L.cols * L.cell) / 2;
  L.y = L.filtBot + 14;
  L.pgY = dotY - 30 - 16;
  L.rows = (L.pgY - 12 - L.y) / L.cell;
  if (L.rows < 1) L.rows = 1;
  return L;
}
// Cell i of the current view, and the view buttons' band (both shapes): what
// the drawing, galleryViewAt() and tall_test read.
void uiGalleryCellRect(int i, int *x, int *y, int *w, int *h) {
  const GalLayout L = galLayout();
  *x = L.x + (i % L.cols) * L.cell; *y = L.y + (i / L.cols) * L.cell;
  *w = *h = L.cell;
}
void uiGalleryFilterBand(int *top, int *bot) {
  const GalLayout L = galLayout();
  *top = L.filtTop; *bot = L.filtBot;
}
uint16_t galleryPerPage() {
  const GalLayout L = galLayout();
  return (uint16_t)(L.cols * L.rows);
}

// A POKEDEX ENTRY, both shapes. The board draws the name at y 56, the creature
// standing on y 300 and the BACK hint at 408. On a rectangle the name sits
// under the cutout with the typing below it, the creature fills the box in the
// middle at the largest scale that fits it, standing just above the base stats,
// and the hint sits above the tile dots. A tap anywhere goes back, so there are
// no hit areas; tall_test reads this to check the pieces stay apart.
void drawPmdActFit(PmdMon &m, uint8_t actId, int cx, int groundY, uint32_t t, bool loop, bool sil,
                   uint8_t maxS, int fitH, int capH);
uint8_t pmdFitScale(PmdMon &m, uint8_t maxS, int fitH);
static int pmdActSpan(const PmdAct &a);
struct DexEntryLayout {
  bool tall;
  int headY, typeY, groundY, statY, backY;
  int boxH, fitH, maxS;               // the creature's box, full height only
  int thumbCy, thumbScale;            // with no PMD sprite, full height only
};
static DexEntryLayout dexEntryLayout() {
  DexEntryLayout L;
  L.tall = uiTallFor(SCR_GALLERY);
  if (!L.tall) {
    L.headY = 56; L.typeY = 0; L.groundY = 300; L.statY = 0; L.backY = 408;
    L.boxH = 0; L.fitH = 0; L.maxS = 6; L.thumbCy = 0; L.thumbScale = 4;
    return L;
  }
  int navY, dotY;
  uiBottomNav(&navY, &dotY);
  L.headY = gInsetTop + 22;
  L.typeY = L.headY + 24 + 12;
  L.backY = dotY - 30 - 16;
  L.statY = L.backY - 48 - (28 + 16);
  const int top = L.typeY + 16 + 24;
  L.groundY = L.statY - 36;
  L.boxH = L.groundY - top;
  // an idle frame carries its own padding, so aim it at most of the box and
  // leave the rest for the larger frames an idle animation sometimes has
  L.fitH = L.boxH * 3 / 4;
  L.maxS = 8;   // the pet screen's largest; past it a small creature is all blocks
  L.thumbScale = L.boxH / 40;
  if (L.thumbScale > 8) L.thumbScale = 8;
  if (L.thumbScale < 2) L.thumbScale = 2;
  L.thumbCy = (top + L.groundY) / 2;
  return L;
}
void uiDexEntryLayout(int *headY, int *groundY, int *statY, int *backY) {
  const DexEntryLayout L = dexEntryLayout();
  *headY = L.headY; *groundY = L.groundY; *statY = L.statY; *backY = L.backY;
}

// dibuja una miniatura centrada en su celda; sil=true la pinta en tinta
void drawThumb(const uint8_t *b, int x, int y, int s, bool sil);
// A thumbnail centred on (cx, cy) at any scale: drawThumb() centres in its
// GAL_CELL box, so this is that box placed around the point.
void drawThumbCentred(const uint8_t *b, int cx, int cy, int s) {
  drawThumb(b, cx - GAL_CELL / 2, cy - GAL_CELL / 2, s, false);
}
void drawThumb(const uint8_t *b, int x, int y, int s, bool sil) {
  uint8_t w = b[0], h = b[1], n = b[2];
  const uint8_t *pal = b + 3;
  const uint8_t *d = pal + n * 2;
  int ox = x + (GAL_CELL - w * s) / 2;
  int oy = y + (GAL_CELL - h * s) / 2;
  if (drawThumbHdAt(b, ox, oy, s, false, sil ? INK_K : -1)) return;   // ANDROID FORK
  for (int r = 0; r < h; r++) {
    const uint8_t *row = d + r * w;
    forRuns(w, [&](int c) { return indexedKey(row[c], sil); },
            [&](int c0, int len, int k) {
              uint16_t col = sil ? INK_K : (uint16_t)(pal[k * 2] | (pal[k * 2 + 1] << 8));
              gfx->fillRect(ox + c0 * s, oy + r * s, len * s, s, col);
            });
  }
}

// ---------- party and box, full height ----------

// One creature's card on the phone's grid. The board's slot is a disc drawn
// around a centre; this is the same content laid out in a rectangle.
static void drawPartyCell(int x, int y, int w, int h, const PartyMon &m, bool big) {
  uiBoxDraw(x, y, w, h, 14, m.empty() ? UI_TRACK : UI_WHITE);
  gfx->drawRoundRect(x + 1, y + 1, w - 2, h - 2, 13, UI_INK);
  const int cx = x + w / 2;
  if (m.empty()) {
    gfx->setTextColor(0x8410);
    gfx->setTextSize(2);
    gfx->setCursor(cx - (int)strlen(T(S_PARTY_EMPTY)) * 6, y + h / 2 - 8);
    gfx->print(T(S_PARTY_EMPTY));
    return;
  }
  const DexEntry &d = DEX_TBL[m.dex];
  const char *nm = m.nick[0] ? m.nick : d.name;
  const int nameSz = (big && (int)strlen(nm) * 12 <= w - 12) ? 2 : 1;
  const int lvSz = big ? 3 : 2;
  const int lvY = y + h - 10 - 8 * lvSz;
  const int nameY = lvY - 6 - 8 * nameSz;
  // as big as the room above the name allows; drawThumb() centres in a
  // GAL_CELL box, so aim that box's centre
  const uint8_t *th = monThumb(m);
  if (th) {
    int room = nameY - y - 8;
    if (room > w - 16) room = w - 16;
    int sc = room / (th[0] > th[1] ? th[0] : th[1]);
    if (sc > 3) sc = 3;
    if (sc < 1) sc = 1;
    drawThumb(th, cx - GAL_CELL / 2, y + (nameY - y) / 2 - GAL_CELL / 2 + 2, sc, false);
  }
  gfx->setTextColor(d.accent);
  gfx->setTextSize(nameSz);
  const int nw = (int)strlen(nm) * 6 * nameSz;
  gfx->setCursor(cx - nw / 2, nameY);
  gfx->print(nm);
  if (m.shiny) {
    gfx->setTextColor(UI_BAR_WARN);
    gfx->setCursor(cx + nw / 2 + 3, nameY);
    gfx->print("*");
  }
  char lv[12];
  snprintf(lv, sizeof(lv), T(S_LVL_FMT), (unsigned)m.level);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(lvSz);
  gfx->setCursor(cx - (int)strlen(lv) * 3 * lvSz, lvY);
  gfx->print(lv);
}

static void drawTallPrompt(const char *t, int y) {
  gfx->setTextColor(UI_INK);
  gfx->setTextSize((int)strlen(t) * 12 <= 440 ? 2 : 1);
  const int sz = (int)strlen(t) * 12 <= 440 ? 12 : 6;
  gfx->setCursor(CX - (int)strlen(t) * sz / 2, y);
  gfx->print(t);
}

// The pill that replaces the ring's hub: a top line and a small second line.
static void drawTallHub(const PartyTallLayout &L, const char *top, const char *bot, bool armed) {
  uiBoxDraw(L.hubX, L.hubY, L.hubW, L.hubH, 20, armed ? UI_BAR_WARN : UI_WHITE);
  gfx->drawRoundRect(L.hubX + 1, L.hubY + 1, L.hubW - 2, L.hubH - 2, 19, UI_INK);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(top) * 9, L.hubY + 20);
  gfx->print(top);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(bot) * 6, L.hubY + L.hubH - 34);
  gfx->print(bot);
}

// ---------- ANDROID FORK: the farm (fork.h section 13) ----------
//
// The party screen's title becomes two tabs, PARTY and FARM, as explore's
// became EXPLORE and EXPEDITION. The farm is the banked creatures out in a
// field: frozen exactly as upstream keeps them, only visible. A tap on one says
// who it is and makes it hop; nothing on this tab changes any state. Only at
// full height, only with the switch, and never while a newcomer waits for a
// slot (partyPick), a sheet is open, or a box creature is waiting for one.

static bool forkFarmMode = false;
static int8_t forkFarmSel = -1;       // the creature last tapped, -1 none
static uint32_t forkFarmSelAt = 0;    // ms it was tapped: the hop

static bool forkPartyTabsOn() {
  return forkFeatures() && uiTall() && !partyPick && !partyDetail && !boxSel && !boxOpen;
}
bool forkFarmShowing() { return forkPartyTabsOn() && forkFarmMode; }

static void forkPartyTabRect(int *x, int *y, int *w, int *h) {
  const PartyTallLayout L = partyTall(false);
  *x = PT_GRID_X; *w = 466 - 2 * PT_GRID_X;
  *y = L.titleY - 12; *h = 48;
}

// The field: between the tabs and the CLOSE button.
static void forkFarmField(int *x, int *y, int *w, int *h) {
  const PartyTallLayout L = partyTall(false);
  int tx, ty, tw, th;
  forkPartyTabRect(&tx, &ty, &tw, &th);
  *x = PT_GRID_X; *w = 466 - 2 * PT_GRID_X;
  *y = ty + th + 14;
  *h = L.closeY - 16 - *y;
}

// Where creature i of n stands at ms: THE one answer, asked by the drawing and
// by the tap, so the hit can never be somewhere the creature is not. Two
// columns of home spots down the grass, each wandering side to side.
#define FARM_SKY_FRAC 4            // the sky is a quarter of the field
#define FARM_WANDER 34             // px either side of home
#define FARM_SCALE 3               // thumbnails at 3x: the phone has the room
#define FARM_ROW_MAX 150           // px between rows at most
static void forkFarmSpot(int i, int n, uint32_t ms, int *cx, int *feet, bool *right) {
  int fx, fy, fw, fh;
  forkFarmField(&fx, &fy, &fw, &fh);
  const int grassTop = fy + fh / FARM_SKY_FRAC + 90;   // room for the tallest above it
  const int grassBot = fy + fh - 56;                   // and the info line below
  const int rows = (n + 1) / 2 > 0 ? (n + 1) / 2 : 1;
  const int col = i % 2, row = i / 2;
  // a few creatures stand together in the middle of the field rather than at
  // its far edges: the rows' spacing is capped and the herd centred
  int pitch = rows > 1 ? (grassBot - grassTop) / (rows - 1) : 0;
  if (pitch > FARM_ROW_MAX) pitch = FARM_ROW_MAX;
  const int top = (grassTop + grassBot) / 2 - pitch * (rows - 1) / 2;
  const int baseY = top + row * pitch;
  // odd rows sit a little in, so the two columns read as a herd, not a grid
  const int baseX = fx + fw * (col ? 3 : 1) / 4 + ((row & 1) ? (col ? -18 : 18) : 0);
  const float ph = (float)ms / 2300.0f + (float)i * 1.9f;
  *cx = baseX + (int)(FARM_WANDER * sinf(ph));
  *feet = baseY;
  if (right) *right = cosf(ph) > 0;
}

static void drawForkPartyTabs() {
  int x, y, w, h;
  forkPartyTabRect(&x, &y, &w, &h);
  const int half = w / 2;
  gfx->fillRoundRect(x, y, w, h, 14, UI_BG_DAY);
  gfx->fillRoundRect(x + (forkFarmMode ? half : 0), y, half, h, 14, UI_INK);
  gfx->drawRoundRect(x, y, w, h, 14, UI_INK);
  char head[24];
  snprintf(head, sizeof(head), T(S_PARTY_FMT), party.count());
  const char *lab[2] = { head, FT(FS_FARM_TAB) };
  for (int i = 0; i < 2; i++) {
    const bool on = (i == 1) == forkFarmMode;
    int ts = 3;
    while (ts > 1 && (int)strlen(lab[i]) * 6 * ts > half - 16) ts--;
    gfx->setTextSize(ts);
    gfx->setTextColor(on ? UI_BG_DAY : UI_INK);
    gfx->setCursor(x + i * half + half / 2 - (int)strlen(lab[i]) * 3 * ts, y + (h - 8 * ts) / 2);
    gfx->print(lab[i]);
  }
}

// Shared by both tabs, so the farm's CLOSE is the party's own button.
static void drawPartyTallClose(const PartyTallLayout &L) {
  const char *ex = partyPick ? T(S_PARTY_LETGO) : T(S_CLOSE);
  uiBoxDraw(L.closeX, L.closeY, L.closeW, L.closeH, 16, partyPick ? UI_BAR_BAD : UI_TRACK);
  gfx->setTextColor(partyPick ? UI_WHITE : UI_INK);
  gfx->setTextSize(strlen(ex) * 18 <= (size_t)L.closeW - 16 ? 3 : 2);
  const int cw = strlen(ex) * 18 <= (size_t)L.closeW - 16 ? 9 : 6;
  gfx->setCursor(CX - (int)strlen(ex) * cw, L.closeY + L.closeH / 2 - (cw == 9 ? 11 : 7));
  gfx->print(ex);
}

static void renderForkFarm() {
  uiPanelBg();
  const PartyTallLayout L = partyTall(false);
  drawForkPartyTabs();
  int fx, fy, fw, fh;
  forkFarmField(&fx, &fy, &fw, &fh);
  const bool night = sceneNight();
  // the field: sky, a far hill, grass and a fence along the back
  const int skyH = fh / FARM_SKY_FRAC;
  const uint16_t sky = night ? C565(0x2a, 0x34, 0x5c) : C565(0xa8, 0xd8, 0xf0);
  const uint16_t grass = night ? C565(0x3a, 0x60, 0x40) : C565(0x7e, 0xc0, 0x7f);
  const uint16_t hill = night ? C565(0x30, 0x52, 0x38) : C565(0x5f, 0xa8, 0x62);
  const uint16_t fence = night ? C565(0x6a, 0x58, 0x48) : C565(0xa0, 0x78, 0x50);
  gfx->fillRoundRect(fx, fy, fw, fh, 18, grass);
  gfx->fillRoundRect(fx, fy, fw, skyH + 20, 18, sky);
  gfx->fillRect(fx, fy + skyH, fw, 20, grass);
  gfx->fillRoundRect(fx, fy + skyH - 16, fw, 70, 34, hill);   // a far hill, inside the field
  gfx->fillRect(fx, fy + skyH + 34, fw, fh - skyH - 52, grass);
  if (night) gfx->fillCircle(fx + fw - 60, fy + 40, 16, C565(0xf0, 0xec, 0xd0));
  else gfx->fillCircle(fx + fw - 60, fy + 40, 20, C565(0xff, 0xe0, 0x70));
  const int fenceY = fy + skyH + 30;
  gfx->fillRect(fx + 8, fenceY, fw - 16, 4, fence);
  gfx->fillRect(fx + 8, fenceY + 14, fw - 16, 4, fence);
  for (int px = fx + 20; px < fx + fw - 10; px += 46) gfx->fillRect(px, fenceY - 8, 6, 30, fence);
  gfx->drawRoundRect(fx, fy, fw, fh, 18, UI_INK);

  ForkFarmMon out[FORK_FARM_SHOWN];
  uint16_t total = 0;
  const uint8_t n = forkFarmPick(party, pet.lastSeenEpoch / 86400, out, &total);
  const uint16_t ink = night ? UI_INK_NIGHT : UI_INK;
  char b[44];
  gfx->setTextColor(ink);
  gfx->setTextSize(2);
  if (!n) {
    snprintf(b, sizeof(b), "%s", FT(FS_FARM_EMPTY));
    gfx->setCursor(CX - (int)strlen(b) * 6, fy + fh / 2);
    gfx->print(b);
  } else {
    if (total > n) snprintf(b, sizeof(b), FT(FS_FARM_SHOWN_FMT), (unsigned)n, (unsigned)total);
    else snprintf(b, sizeof(b), FT(FS_FARM_COUNT_FMT), (unsigned)total);
    gfx->setCursor(fx + 18, fy + 16);
    gfx->print(b);
  }
  const uint32_t now = millis();
  // back rows first, so a nearer creature stands in front
  for (int i = 0; i < n; i++) {
    const PartyMon *m = forkFarmMon(party, out[i]);
    if (!m || m->empty()) continue;
    int cx, feet;
    bool right;
    forkFarmSpot(i, n, now, &cx, &feet, &right);
    if (i == forkFarmSel && now - forkFarmSelAt < 700) feet -= (int)(24 * sinf((float)(now - forkFarmSelAt) / 700.0f * 3.14159f));
    gfx->fillRoundRect(cx - 34, feet - 7, 68, 14, 7, hill);   // its shadow
    const uint8_t *th = monThumb(*m);
    if (th) drawForkThumbFacing(th, cx, feet - (forkThumbFeet(th) - th[1] / 2) * FARM_SCALE, FARM_SCALE, right);
    else {
      snprintf(b, sizeof(b), "%d", m->dex);
      gfx->setTextColor(ink);
      gfx->setTextSize(2);
      gfx->setCursor(cx - (int)strlen(b) * 6, feet - 30);
      gfx->print(b);
    }
  }
  if (forkFarmSel >= 0 && forkFarmSel < n) {
    const PartyMon *m = forkFarmMon(party, out[forkFarmSel]);
    if (m && !m->empty()) {
      snprintf(b, sizeof(b), "%s%s  LV.%u  %s", m->shiny ? "*" : "",
               m->nick[0] ? m->nick : DEX_TBL[m->dex].name, (unsigned)m->level, natureName(monNature(*m)));
      const int ts = (int)strlen(b) * 12 <= fw - 24 ? 2 : 1;
      gfx->setTextSize(ts);
      gfx->setTextColor(ink);
      gfx->setCursor(CX - (int)strlen(b) * 3 * ts, fy + fh - 26);
      gfx->print(b);
    }
  }
  drawPartyTallClose(L);
  uiChrome();
  gfx->flush();
}

bool forkPartyTap(int16_t x, int16_t y) {
  if (!forkPartyTabsOn()) return false;
  int tx, ty, tw, th;
  forkPartyTabRect(&tx, &ty, &tw, &th);
  if (x >= tx && x <= tx + tw && y >= ty && y <= ty + th) {
    const bool farm = x >= tx + tw / 2;
    if (farm != forkFarmMode) {
      forkFarmMode = farm;
      forkFarmSel = -1;
      boxSwapFrom = 0;   // an armed slot belongs to the party tab
      sfxPlay(SFX_TAP);
    }
    return true;
  }
  if (!forkFarmMode) return false;
  // Everything below is the farm's; nothing falls through to the party's slots
  // or its BOX hub, which are not drawn here.
  if (partyCloseAt(x, y) || y < 34) {
    partyOpen = false;
    sfxPlay(SFX_TAP);
    return true;
  }
  ForkFarmMon out[FORK_FARM_SHOWN];
  uint16_t total;
  const uint8_t n = forkFarmPick(party, pet.lastSeenEpoch / 86400, out, &total);
  const uint32_t now = millis();
  int best = -1, bestD = 56 * 56;   // a finger's reach around its middle
  for (int i = 0; i < n; i++) {
    int cx, feet;
    forkFarmSpot(i, n, now, &cx, &feet, nullptr);
    const int dx = x - cx, dy = y - (feet - 18 * FARM_SCALE);
    if (dx * dx + dy * dy < bestD) { bestD = dx * dx + dy * dy; best = i; }
  }
  if (best >= 0) {
    forkFarmSel = (int8_t)best;
    forkFarmSelAt = now;
    sfxPlay(SFX_TAP);
  }
  return true;
}

// For tests: where creature i stands now (its tap centre), and who was tapped.
bool uiFarmSpot(int i, int *cx, int *cy) {
  ForkFarmMon out[FORK_FARM_SHOWN];
  uint16_t total;
  const uint8_t n = forkFarmPick(party, pet.lastSeenEpoch / 86400, out, &total);
  if (i < 0 || i >= n) return false;
  int feet;
  forkFarmSpot(i, n, millis(), cx, &feet, nullptr);
  *cy = feet - 18 * FARM_SCALE;
  return true;
}
int8_t uiFarmSelected() { return forkFarmSel; }

static void renderPartyTall() {
  if (forkFarmShowing()) { renderForkFarm(); return; }
  uiPanelBg();
  const PartyTallLayout L = partyTall(false);
  char head[24];
  snprintf(head, sizeof(head), T(S_PARTY_FMT), party.count());
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(head) * 9, L.titleY);
  gfx->print(head);
  if (forkPartyTabsOn()) drawForkPartyTabs();   // ANDROID FORK: over the title, which it repeats

  if (boxSel) {
    const PartyMon &b = party.box[boxSel - 1];
    char sw[44];
    snprintf(sw, sizeof(sw), T(S_BOX_SWAP), b.nick[0] ? b.nick : DEX_TBL[b.dex].name);
    drawTallPrompt(sw, L.promptY);
  }
  if (partyPick) drawTallPrompt(T(S_PARTY_FULL), L.promptY);

  for (int i = 0; i < PARTY_SLOTS; i++) {
    int x, y, w, h;
    if (partyCellRect(i, &x, &y, &w, &h)) drawPartyCell(x, y, w, h, party.slots[i], true);
  }

  if (!partyPick) {
    char bl[24];
    snprintf(bl, sizeof(bl), "%u/%u", party.boxCount(), BOX_SLOTS);
    drawTallHub(L, T(S_BOX_BTN), bl, boxSwapFrom != 0);
  }

  const char *ex = partyPick ? T(S_PARTY_LETGO) : T(S_CLOSE);
  uiBoxDraw(L.closeX, L.closeY, L.closeW, L.closeH, 16, partyPick ? UI_BAR_BAD : UI_TRACK);
  gfx->setTextColor(partyPick ? UI_WHITE : UI_INK);
  gfx->setTextSize(strlen(ex) * 18 <= (size_t)L.closeW - 16 ? 3 : 2);
  const int cw = strlen(ex) * 18 <= (size_t)L.closeW - 16 ? 9 : 6;
  gfx->setCursor(CX - (int)strlen(ex) * cw, L.closeY + L.closeH / 2 - (cw == 9 ? 11 : 7));
  gfx->print(ex);
  uiChrome();
  gfx->flush();
}

static void renderBoxTall() {
  uiPanelBg();
  const PartyTallLayout L = partyTall(true);
  char head[32];
  snprintf(head, sizeof(head), T(S_BOX_FMT), party.boxCount(), BOX_SLOTS);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(head) * 9, L.titleY);
  gfx->print(head);
  if (boxSwapFrom) {
    const PartyMon &p = party.slots[boxSwapFrom - 1];
    char sub[40];
    snprintf(sub, sizeof(sub), T(S_BOX_SWAP),
             p.empty() ? "-" : (p.nick[0] ? p.nick : DEX_TBL[p.dex].name));
    drawTallPrompt(sub, L.promptY);
  }
  const uint8_t perView = boxPerView(), first = boxViewPage();
  for (uint8_t i = 0; i < perView; i++) {
    const uint16_t visual = (uint16_t)first * BOX_PER_PAGE + i;   // the box is 1200 slots
    if (visual >= BOX_SLOTS) break;
    int x, y, w, h;
    if (partyCellRect(i, &x, &y, &w, &h))
      drawPartyCell(x, y, w, h, party.box[boxSlotFor(visual)], false);
  }
  // the hub keeps its job: the order, tapped to cycle it, and where you are
  char rng[16];
  const unsigned lo = first * BOX_PER_PAGE + 1;
  unsigned hi = lo + perView - 1;
  if (hi > BOX_SLOTS) hi = BOX_SLOTS;
  snprintf(rng, sizeof(rng), "%u-%u", lo, hi);
  drawTallHub(L, boxSortName(), rng, boxSwapFrom != 0);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  // no "tap: back": this is the phone's box, which has its back arrow

  uiChrome();
  gfx->flush();
}

// ---------------------------------------------------------------------------
// The filter, as four small functions. THE draw path and THE tap path both go
// through galleryAt(), which is the whole point: with a filter on, the grid is no
// longer contiguous, so the cell arithmetic that used to be repeated in both
// places would put a tap on a different creature than the one drawn.

// ALL, HATCHED and CAUGHT draw the whole region classic-style (members in colour,
// missing entries as silhouettes) so gaps in the hatched/caught dex are visible.
// SHINY stays compact so shinies don't hide across 65 pages of silhouettes.
bool galleryPass(int16_t dex) {
  if (galleryFilter == GFILT_SHINY) return pet.inDex(DEXV_COMPLETE, true, dex);
  (void)dex;
  return true;
}

uint16_t galleryCount() {
  uint16_t n = 0;
  for (int16_t d = GAL_LO; d <= GAL_HI && d <= DEX_COUNT; d++)
    if (galleryPass(d)) n++;
  return n;
}

// The dex number at a visual grid position, or 0 past the end.
int16_t galleryAt(uint16_t visual) {
  uint16_t n = 0;
  for (int16_t d = GAL_LO; d <= GAL_HI && d <= DEX_COUNT; d++) {
    if (!galleryPass(d)) continue;
    if (n == visual) return d;
    n++;
  }
  return 0;
}

// At least one page even when the filter matches nothing, so the screen can SAY
// so rather than drawing an empty grid that reads as a crash.
uint8_t galleryPages() {
  const uint16_t n = galleryCount();
  const uint16_t per = galleryPerPage();
  const uint8_t p = (uint8_t)((n + per - 1) / per);
  return p ? p : 1;
}

static const StrId GAL_VIEW_LABEL[GAL_VIEWS] = {
  S_FILT_ALL, S_FILT_HATCHED, S_FILT_CAUGHT, S_FILT_SHINY
};

const char *galleryFilterName() {
  return T(GAL_VIEW_LABEL[galleryFilter % GAL_VIEWS]);
}

static int galleryViewW(uint8_t i) {
  const int w = (int)strlen(T(GAL_VIEW_LABEL[i % GAL_VIEWS])) * 6 + 10;
  return w < 56 ? 56 : w;
}

// ANDROID FORK: the phone's view labels are text size 2 (the proportional
// font) when the four fit across the list with GAL_TALL_PAD to spare each, and
// the board's size 1 when they do not (AUFGEZOGEN, UITGEKOMEN). The width is
// what is drawn at that size; galleryViewRect() and tall_test read it.
#define GAL_TALL_GAP 8
#define GAL_TALL_PAD 16
static int galleryViewTextW(uint8_t i, int size) {
  const char *l = T(GAL_VIEW_LABEL[i % GAL_VIEWS]);
  if (size <= 1) return (int)strlen(l) * 6;
  return UiCanvas::measureUi(UIF_SMALL, (const uint8_t *)l, strlen(l));
}
int uiGalleryViewTextSize() {
  int sum = 0;
  for (uint8_t k = 0; k < GAL_VIEWS; k++) sum += galleryViewTextW(k, 2) + GAL_TALL_PAD;
  return sum + (GAL_VIEWS - 1) * GAL_TALL_GAP <= TL_W ? 2 : 1;
}
int uiGalleryViewLabelW(uint8_t i) { return galleryViewTextW(i, uiGalleryViewTextSize()); }
void galleryViewRect(uint8_t i, int *x, int *w) {
  if (uiTallFor(SCR_GALLERY)) {
    // ANDROID FORK: across the list's width, each as wide as its label plus an
    // equal share of what is left -- HATCHED is twice ALL, so equal buttons
    // squeezed it to the edges. uiGalleryViewLabelW() is the measure.
    int sum = 0;
    for (uint8_t k = 0; k < GAL_VIEWS; k++) sum += uiGalleryViewLabelW(k);
    const int extra = (TL_W - (GAL_VIEWS - 1) * GAL_TALL_GAP - sum) / GAL_VIEWS;
    int at = TL_X;
    for (uint8_t k = 0; k < i; k++) at += uiGalleryViewLabelW(k) + extra + GAL_TALL_GAP;
    *x = at; *w = uiGalleryViewLabelW(i) + extra;
    return;
  }
  int total = (GAL_VIEWS - 1) * GAL_VBTN_GAP;
  for (uint8_t k = 0; k < GAL_VIEWS; k++) total += galleryViewW(k);
  int at = CX - total / 2;
  for (uint8_t k = 0; k < i; k++) at += galleryViewW(k) + GAL_VBTN_GAP;
  *x = at; *w = galleryViewW(i);
}

int8_t galleryViewAt(int16_t x, int16_t y) {
  int vt, vb;
  uiGalleryFilterBand(&vt, &vb);
  if (y < vt - 2 || y > vb + 1) return -1;
  for (uint8_t i = 0; i < GAL_VIEWS; i++) {
    int bx, bw; galleryViewRect(i, &bx, &bw);
    if (x >= bx - 2 && x < bx + bw + 2) return (int8_t)i;
  }
  return -1;
}

// Cycling the filter can leave the page past the end of a shorter result, and a
// page number beyond the count draws nothing at all. One place fixes it, called
// by everything that changes either the filter or the region.
void galleryClampPage() {
  const uint8_t n = galleryPages();
  if (galleryPage >= n) galleryPage = n - 1;
}

void renderGallery() {
  if (galleryDetail) {  // vista detalle: se redibuja siempre (animada)
    const DexEntryLayout L = dexEntryLayout();
    uiPanelBg();
    const DexEntry &d = DEX_TBL[galleryDetail];
    bool reg = galleryMember(galleryDetail);
    bool sh = reg && pet.inDex(gvWhich(), true, galleryDetail);
    char head[24];
    snprintf(head, sizeof(head), "N.%03d %s%s", galleryDetail,
             sh ? "*" : "", reg ? d.name : "???");
    gfx->setTextColor(reg ? d.accent : UI_INK);
    int glen = strlen(head);
    int gts = (glen <= 13) ? 3 : 2;  // auto-encoge nombres largos (no caben a t3)
    if (L.tall) { gts = 3; while (gts > 2 && glen * 6 * gts > 466 - 40) gts--; }
    gfx->setTextSize(gts);
    gfx->setCursor(CX - glen * 3 * gts, L.tall ? L.headY : (gts == 3 ? 56 : 60));
    gfx->print(head);
    // The phone has room for what the board leaves out: the typing and the
    // six base stats -- for a registered entry only, as with the cry.
    if (L.tall && reg) {
      char ty[24];
      if (d.type2 == T_NONE) snprintf(ty, sizeof(ty), "%s", typeName(d.type1));
      else snprintf(ty, sizeof(ty), "%s/%s", typeName(d.type1), typeName(d.type2));
      gfx->setTextColor(UI_INK_SOFT);
      gfx->setTextSize(2);
      gfx->setCursor(CX - (int)strlen(ty) * 6, L.typeY);
      gfx->print(ty);
      char st[2][32];
      snprintf(st[0], sizeof(st[0]), "HP %u  ATK %u  DEF %u", d.bHp, d.bAtk, d.bDef);
      snprintf(st[1], sizeof(st[1]), "SPA %u  SPD %u  SPE %u", d.bSpA, d.bSpD, d.bSpe);
      gfx->setTextColor(UI_INK);
      for (int i = 0; i < 2; i++) {
        gfx->setCursor(CX - (int)strlen(st[i]) * 6, L.statY + i * 28);
        gfx->print(st[i]);
      }
    } else if (L.tall) {
      // ANDROID FORK: an unearned mythical says how to earn it (fork.h section 21)
      char hint[40];
      if (forkMythicalHint(pet, galleryDetail, hint, sizeof(hint))) {
        gfx->setTextColor(UI_INK_SOFT);
        gfx->setTextSize(2);
        gfx->setCursor(CX - (int)strlen(hint) * 6, L.typeY);
        gfx->print(hint);
      }
    }
    if (galleryPmd.loaded) {
      // animado y a color si esta registrado; silueta estatica si no (estilo "?")
      if (L.tall) {   // as big as its box allows, its feet-to-head span centred in it
        const PmdAct &ia = galleryPmd.acts[PMD_IDLE];
        // and never wider than the canvas: the scale is chosen by height
        int maxS = L.maxS;
        if (ia.w && (466 - 40) / ia.w < maxS) maxS = (466 - 40) / ia.w;
        // ANDROID FORK: sized by what it paints and its place in its line, as
        // the pet screen does, so an evolution never reads smaller. In the pet
        // screen's box, too: in this taller one the panel's WIDTH capped the
        // wide forms first (CHARIZARD drew under CHARMELEON).
        gFitLine = forkFeatures();
        const int fitH = gFitLine && L.fitH > 230 ? 230 : L.fitH;
        const int rows = gFitLine ? pmdActSpan(ia) : (ia.base ? ia.base : ia.h);
        const int span = rows * pmdFitScale(galleryPmd, (uint8_t)maxS, fitH);
        int gy = L.groundY - L.boxH / 2 + span / 2;
        if (gy > L.groundY) gy = L.groundY;
        drawPmdActFit(galleryPmd, PMD_IDLE, CX, gy, reg ? millis() : 0, true, !reg,
                      (uint8_t)maxS, fitH, L.boxH);
        gFitLine = false;
      }
      else
        drawPmdActM(galleryPmd, PMD_IDLE, CX, L.groundY, reg ? millis() : 0, true, !reg, 6);
    } else {
      const uint8_t *t = thumbs.get(galleryDetail);
      if (t) {
        if (L.tall) drawThumb(t, CX - GAL_CELL / 2, L.thumbCy - GAL_CELL / 2, L.thumbScale, !reg);
        else drawThumb(t, CX - GAL_CELL, 135, 4, !reg);
      }
    }
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(CX - strlen(T(S_DETAIL_BACK)) * 6, L.backY);
    if (gPanelRound) gfx->print(T(S_DETAIL_BACK));   // the phone has its back arrow
    uiChrome();
    gfx->flush();
    return;
  }

  if (!galleryDirty) return;  // la rejilla es estatica
  galleryDirty = false;

  const GalLayout GL = galLayout();
  const bool tall = uiTallFor(SCR_GALLERY);
  uiPanelBg();
  // the region's own name and its own tally for the active Pokedex view
  char head[32];
  const RegionInfo &grg = REGIONS[galleryRegion % GAL_REGIONS];
  snprintf(head, sizeof(head), "%s %u/%u", grg.name,
           pet.dexCountIn(gvWhich(), gvShiny(), grg.lo, grg.hi), (unsigned)GAL_SPAN);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(head) * 9, GL.titleY);
  gfx->print(head);
  // Four view buttons under the tally: ALL / HATCHED / CAUGHT / SHINY.
  // The chosen one is filled so a view left on is unmistakable. At full height
  // they share the width and are a finger tall (uiGalleryFilterBand()).
  {
    int vt, vb;
    uiGalleryFilterBand(&vt, &vb);
    const int ts = tall ? uiGalleryViewTextSize() : 1;
    for (uint8_t i = 0; i < GAL_VIEWS; i++) {
      int bx, bw; galleryViewRect(i, &bx, &bw);
      const bool on = galleryFilter == i;
      uiBoxDraw(bx, vt, bw, vb - vt, tall ? 12 : 6, on ? UI_INK : UI_WHITE);
      const char *l = T(GAL_VIEW_LABEL[i]);
      gfx->setTextColor(on ? UI_WHITE : UI_INK);
      gfx->setTextSize(ts);
      gfx->setCursor(bx + bw / 2 - (int)strlen(l) * 3 * ts, (vt + vb) / 2 - 4 * ts);
      gfx->print(l);
    }
  }

  if (galleryCount() == 0) {
    // SAY SO. An empty grid is indistinguishable from a crash, and the filter
    // that caused it is one tap away.
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(2);
    gfx->setCursor(CX - strlen(T(S_FILT_NONE)) * 6, tall ? GL.y + 120 : 220);
    gfx->print(T(S_FILT_NONE));
  }
  const uint16_t per = (uint16_t)(GL.cols * GL.rows);
  for (int r = 0; r < GL.rows; r++) {
    for (int c = 0; c < GL.cols; c++) {
      const uint16_t visual = (uint16_t)galleryPage * per + r * GL.cols + c;
      const int16_t dex = galleryAt(visual);
      if (!dex) break;                 // past the end of the filtered list
      // drawThumb() centres in a GAL_CELL box; a wider cell centres that box
      const int pad = (GL.cell - GAL_CELL) / 2;
      int x = GL.x + c * GL.cell + pad, y = GL.y + r * GL.cell + pad;
      const uint8_t *t = thumbs.get(dex);
      if (t) {
        const bool member = galleryMember(dex);
        drawThumb(t, x, y, 2, !member);
        if (member && pet.inDex(gvWhich(), true, dex)) {
          gfx->setTextColor(UI_BAR_WARN);
          gfx->setTextSize(2);
          gfx->setCursor(x + 62, y + 4);
          gfx->print("*");
        }
      } else {
        char num[6];
        snprintf(num, sizeof(num), "%d", dex);
        gfx->setTextColor(UI_INK_SOFT);
        gfx->setTextSize(2);
        gfx->setCursor(x + 24, y + 32);
        gfx->print(num);
      }
    }
  }
  // A page number, not a row of dots. 25 dots do not fit across the bottom of
  // a round panel -- the chord at that height is only ~228 px -- and counting
  // them to find where you are is worse than reading the number.
  char pg[12];
  snprintf(pg, sizeof(pg), "%d/%d", galleryPage + 1, (int)galleryPages());
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(pg) * 6, GL.pgY);
  gfx->print(pg);
  uiChrome();
  gfx->flush();
}

void galleryOpenEntry(int16_t dex);
void galleryTap(int16_t x, int16_t y) {
  if (galleryDetail) {  // volver a la rejilla
    galleryDetail = 0;
    galleryPmd.unload();
    galleryDirty = true;
    return;
  }
  // The view buttons, BEFORE the exit band: the title above them still exits.
  const GalLayout GL = galLayout();
  const int8_t v = galleryViewAt(x, y);
  if (v >= 0) {
    galleryFilter = (uint8_t)v;
    galleryClampPage();
    galleryDirty = true;
    sfxPlay(SFX_TAP);
    return;
  }
  // Dead space does nothing. The title used to exit on tap, which a thumb aiming
  // for the view buttons below it hit by accident (issue #24). Swipe down goes back.
  if (y < GL.y) return;
  int c = (x - GL.x) / GL.cell, r = (y - GL.y) / GL.cell;
  if (c < 0 || c >= GL.cols || r < 0 || r >= GL.rows) return;
  // The SAME function the grid was drawn from, so a tap cannot land on a
  // different creature than the one under the finger.
  const int16_t dex = galleryAt((uint16_t)(galleryPage * GL.cols * GL.rows + r * GL.cols + c));
  if (!dex) return;
  galleryOpenEntry(dex);
}
// Opens one entry's detail; also the emulator's `--shot dexentry`.
void galleryOpenEntry(int16_t dex) {
  galleryDetail = dex;
  const bool member = galleryMember(dex);
  galleryPmd.load(dex, member && pet.inDex(gvWhich(), true, dex));
  // Only for an entry the player has actually filled in. Playing the cry of a
  // silhouette would hand over the one thing the "???" is withholding.
  if (member) audioCry(dex);
}

void drawBattery() {
  int pc = batPercent();
  if (pc < 0) return;  // sin bateria conectada
  int x = CX - 14, y = 12, w = 24, h = 11;
  bool charging = batCharging();
  uint16_t col = charging ? UI_BAR_OK
                 : (pc >= 40) ? inkColor()
                 : (pc >= 15) ? UI_BAR_WARN
                              : UI_BAR_BAD;
  gfx->drawRoundRect(x, y, w, h, 2, col);
  gfx->fillRect(x + w, y + 3, 3, 5, col);  // borne
  if (charging) {
    // rayo de carga (zigzag) en vez de la barra de nivel
    uint16_t bolt = C565(0xff, 0xd9, 0x4a);
    int bx = x + w / 2;
    gfx->fillTriangle(bx + 3, y + 1, bx - 4, y + 6, bx + 1, y + 6, bolt);
    gfx->fillTriangle(bx - 1, y + 5, bx + 4, y + 5, bx - 3, y + 10, bolt);
  } else {
    int fw = (w - 4) * pc / 100;
    if (fw > 0) gfx->fillRect(x + 2, y + 2, fw, h - 4, col);
  }
}

// Drawn beside the battery when Pet::saveHealthy() goes false (NVS would not
// open, or it has refused three writes in a row) OR when gNvsLow is set (the
// partition itself is close to full).
//
// The low-space case matters just as much: a full partition is erased WHOLE by
// the Arduino core on the NEXT BOOT (see nvsinfo.cpp), so a save can still be
// succeeding right up until a restart wipes every badge and every save on the
// device. `nvsLowOnSpace()` existed only in the serial HEALTH log before this,
// which is exactly how a player found out: by getting wiped, with no earlier
// sign on the one screen they were actually looking at.
//
// Deliberately not a dialog. The condition persists, so a modal would be
// dismissed once and then forgotten, and it is not actionable in the moment --
// what the player needs is to know before they put in another week, so they can
// EXPORT. The firmware could not say this at all before: the only symptom was a
// line on a serial port no player has attached.
void drawSaveWarning() {
  if (pet.saveHealthy() && party.saveHealthy() && !gNvsLow && !focusBlocked) return;
  const int x = CX - 40, y = 11, w = 13, h = 13;
  gfx->fillTriangle(x + w / 2, y, x, y + h, x + w, y + h, UI_BAR_BAD);
  gfx->fillRect(x + w / 2, y + 5, 2, 4, RGB565_BLACK);   // the "!"
  gfx->fillRect(x + w / 2, y + 10, 2, 2, RGB565_BLACK);
}

void drawHeader(const char *name, uint16_t nameColor, const char *msg) {
  drawBattery();
  drawSaveWarning();
  gfx->setTextColor(nameColor);
  gfx->setTextSize(3);
  gfx->setCursor(CX - strlen(name) * 9, HEADER_NAME_Y);
  gfx->print(name);
  gfx->setTextColor(gHdrPlate ? UI_INK : inkColor());   // ANDROID FORK: on the phone's plate
  gfx->setTextSize(2);
  gfx->setCursor(CX - strlen(msg) * 6, 90);
  gfx->print(msg);
}

// animacion de la ceremonia (10s): despedida = reverencia con corazones y se
// aleja caminando; escapada = se asusta y sale corriendo. Sustituye al idle.
void drawCeremony() {
  if (!pmd.loaded) { drawPet(); return; }  // respaldo si no hay sprite PMD
  uint32_t now = millis();
  float t = pet.ceremonyT();               // 0..1 a lo largo de los 10s
  bool panic = (pet.ceremony == CER_RUNAWAY);
  int x = CX, y = PET_GROUND;
  uint8_t act = PMD_IDLE;

  if (panic) {
    // final triste: penumbra azulada + lluvia
    for (int i = 0; i < 46; i++) {
      int rx = (i * 47 + now / 3) % 466;
      int ry = uiCanvasTop() + (int)((i * 91 + now / 2) % (uiCanvasBot() - uiCanvasTop() + 4));
      gfx->drawLine(rx, ry, rx - 3, ry + 12, C565(0x6a, 0x84, 0xb0));
    }
    bool fade = false;
    if (t < 0.30f) {                       // cabizbajo, temblando
      act = pmd.has(PMD_HURT) ? PMD_HURT : PMD_IDLE;
      x = CX + (int)(4 * sinf(now * 0.04f));
    } else {                               // se aleja despacio y se desvanece
      act = pmd.has(PMD_WALKL) ? PMD_WALKL : PMD_IDLE;
      x = CX - (int)(((t - 0.30f) / 0.70f) * (CX + 120));
      fade = (t > 0.6f) && ((now / 160) % 2 == 0);  // parpadea hacia la silueta
    }
    drawPmdAct(act, x, y, now, true, fade, 5);  // fade=silueta: se difumina al irse
    // lagrima cayendo del bicho
    if (t < 0.55f) {
      int ty = y - 150 + (int)((now / 6) % 40);
      gfx->fillRect(x + 6, ty, 3, 6, C565(0x9a, 0xc4, 0xe8));
    }
    return;
  }

  // despedida epica: halo dorado pulsante + chispas y corazones que ascienden
  int gcy = PET_GROUND - 96;
  for (int k = 0; k < 4; k++) {
    int r = 60 + k * 34 + (int)(10 * sinf(now * 0.02f));
    gfx->drawCircle(CX, gcy, r, C565(0xff, 0xdf, 0x8a));
  }
  for (int i = 0; i < 16; i++) {
    int px = (i * 71 + 28) % 466;
    int py = 410 - (int)((now / 8 + i * 70) % 360);   // suben y reaparecen abajo
    if (py < 30) continue;
    if (i % 4 == 0) drawMap(SPR_HEART, 32, px - 8, py - 8, 1, false);  // corazoncito
    else gfx->fillRect(px, py, 4, 4, (i % 2) ? C565(0xff, 0xe7, 0x9f) : C565(0xff, 0x9a, 0xc0));
  }

  if (t < 0.45f) {                         // reverencia / pose de despedida
    act = pmd.has(PMD_POSE) ? PMD_POSE : (pmd.has(PMD_NOD) ? PMD_NOD : PMD_IDLE);
  } else {                                 // se aleja por la derecha
    act = pmd.has(PMD_WALKR) ? PMD_WALKR : PMD_IDLE;
    x = CX + (int)(((t - 0.45f) / 0.55f) * (CX + 140));
  }
  drawPmdAct(act, x, y, now, true, false, 5);
  if (pet.showHeart())                     // corazon grande siguiendo al bicho
    drawMap(SPR_HEART, 32, x + 50, y - 190, 2, false);
}

// dialogo de decision (2 botones apilados): evolucionar/mantener o despedirse/quedaros
// The two confirm buttons' hit areas, so a test can hold them to UI_TAP_MIN and
// prove they do not overlap without restating the numbers.
void uiConfirmRects(int *b1Top, int *b1Bot, int *b2Top, int *b2Bot) {
  *b1Top = CONFIRM_B1_Y;
  *b1Bot = CONFIRM_B1_Y + CONFIRM_BTN_H;
  *b2Top = CONFIRM_B2_Y;
  *b2Bot = CONFIRM_B2_Y + CONFIRM_BTN_H;
}

// Draws the panel and its two buttons. sub1/sub2 are optional lines between the
// question and the buttons -- what the choice COSTS, which for anything
// irreversible has to be on screen before the tap, not after it.
void drawConfirmPanel(const char *q, const char *sub1, const char *sub2,
                      uint16_t subCol, const char *o1, uint16_t c1, uint16_t t1,
                      const char *o2, uint16_t c2, uint16_t t2) {
  uiBoxDraw(CONFIRM_X, CONFIRM_Y, CONFIRM_W, CONFIRM_H, 16, UI_WHITE);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(q) * 6, 176);
  gfx->print(q);
  if (sub1 || sub2) {
    gfx->setTextSize(1);
    gfx->setTextColor(subCol);
    if (sub1) {
      gfx->setCursor(CX - (int)strlen(sub1) * 3, sub2 ? 188 : 194);
      gfx->print(sub1);
    }
    if (sub2) {
      gfx->setCursor(CX - (int)strlen(sub2) * 3, 197);
      gfx->print(sub2);
    }
    gfx->setTextSize(2);
    gfx->setTextColor(UI_INK);
  }
  gfx->fillRoundRect(CONFIRM_BTN_X, CONFIRM_B1_Y, CONFIRM_BTN_W, CONFIRM_BTN_H, 12, c1);
  gfx->setTextColor(t1);
  gfx->setCursor(CX - (int)strlen(o1) * 6, CONFIRM_B1_Y + 18);
  gfx->print(o1);
  gfx->fillRoundRect(CONFIRM_BTN_X, CONFIRM_B2_Y, CONFIRM_BTN_W, CONFIRM_BTN_H, 12, c2);
  gfx->setTextColor(t2);
  gfx->setCursor(CX - (int)strlen(o2) * 6, CONFIRM_B2_Y + 18);
  gfx->print(o2);
}

struct ChoiceText {
  const char *q, *sub1, *sub2, *o1, *o2;
  uint16_t c1, c2, t1, t2;
};
static ChoiceText choiceText() {
  ChoiceText ct;
  const char *&q = ct.q, *&o1 = ct.o1, *&o2 = ct.o2, *&sub1 = ct.sub1, *&sub2 = ct.sub2;
  uint16_t &c1 = ct.c1, &c2 = ct.c2, &t1 = ct.t1, &t2 = ct.t2;
  sub1 = sub2 = nullptr;
  if (choiceKind == 1) {  // evolucion
    q = T(S_EVO_Q); o1 = T(S_EVO_TAP); o2 = T(S_EVO_KEEP);
    c1 = UI_BAR_BAD; t1 = UI_WHITE; c2 = UI_TRACK; t2 = UI_INK;
  } else if (choiceKind == 3) {   // retirada a peticion
    q = T(S_RETIRE_Q); o1 = T(S_FAR_GO); o2 = T(S_FAR_STAY);
    c1 = UI_BAR_WARN; t1 = UI_INK; c2 = UI_BAR_OK; t2 = UI_WHITE;
    // The price, spelled out, and only when there is one: retiring a creature
    // that has already earned its farewell costs nothing and must not claim to.
    // An EARLY one now costs TWO things and says both -- the creature is not
    // banked at all, which is the half a player would not otherwise discover
    // until the party screen came up empty.
    if (!pet.retireIsFree()) { sub1 = T(S_RETIRE_COST); sub2 = T(S_RETIRE_GONE); }
  } else {                // despedida
    q = T(S_FAR_Q); o1 = T(S_FAR_GO); o2 = T(S_FAR_STAY);
    c1 = UI_BAR_WARN; t1 = UI_INK; c2 = UI_BAR_OK; t2 = UI_WHITE;
  }
  return ct;
}
void drawChoiceDialog() {
  const ChoiceText c = choiceText();
  drawConfirmPanel(c.q, c.sub1, c.sub2, UI_BAR_BAD, c.o1, c.c1, c.t1, c.o2, c.c2, c.t2);
}

// THE PHONE'S CONFIRM DIALOG, shared by every yes/no popup on a tall canvas:
// the choice (retire, evolve, farewell), releasing from a party or box sheet,
// the long-press release on the pet, and the settings reset. The board's panel
// is laid out for the square -- its size-2 question runs into its size-1
// price lines 9 px below -- and on the phone it sat low over whatever was
// under it. This one is centred on the canvas over the whole screen dimmed:
// the question at size 3 and the price at size 2, each wrapped to the card,
// then two finger-sized buttons, the action first. Canvas coordinates; the
// drawing and every tap handler read phoneDlgLayout(), so they cannot drift.
struct PhoneDlg {
  const char *q, *sub1, *sub2;
  uint16_t subCol;
  const char *o1; uint16_t c1, t1;
  const char *o2; uint16_t c2, t2;
};
#define CHOICE_W 446
#define CHOICE_PAD 22
#define CHOICE_BTN_H 88
#define CHOICE_BTN_GAP 14
#define CHOICE_LINES 4
// Word-wraps `t` at text size `ts` into lines no wider than maxW. Something
// that fits on two lines is split at the space nearest its middle, so it does
// not leave one word dangling on the second.
static int choiceWrap(const char *t, int ts, int maxW, char out[][64], int maxLines) {
  int n = 0;
  const int perLine = maxW / (6 * ts);
  while (t && *t && n < maxLines) {
    int len = (int)strlen(t);
    int take = len;
    if (len > perLine) {
      take = -1;
      if (len <= 2 * perLine)   // two lines will do: the most even split that fits
        for (int i = 1; i < len; i++)
          if (t[i] == ' ' && i <= perLine && len - i - 1 <= perLine &&
              (take < 0 || abs(len - 2 * i) < abs(len - 2 * take))) take = i;
      if (take < 0) {
        take = perLine;
        while (take > 0 && t[take] != ' ') take--;
        if (take == 0) take = perLine;   // one word wider than the card: cut it
      }
    }
    if (take > 63) take = 63;
    memcpy(out[n], t, take);
    out[n][take] = 0;
    n++;
    t += take;
    while (*t == ' ') t++;
  }
  return n;
}
struct PhoneDlgLayout {
  int x, y, w, h, qY, subY, btnX, btnW, b1Y, b2Y;
  int nq, ns, ns1;
  char q[CHOICE_LINES][64], sub[CHOICE_LINES][64];
};
#define CHOICE_SUB_GAP 12
static void phoneDlgLayout(const PhoneDlg &d, PhoneDlgLayout &L) {
  L.w = CHOICE_W; L.x = (466 - L.w) / 2;
  const int inner = L.w - 2 * CHOICE_PAD;
  L.nq = choiceWrap(d.q, 3, inner, L.q, 2);
  L.ns = 0;
  if (d.sub1) L.ns += choiceWrap(d.sub1, 2, inner, L.sub + L.ns, 2);
  L.ns1 = L.ns;   // where the second statement starts: a little gap before it
  if (d.sub2) L.ns += choiceWrap(d.sub2, 2, inner, L.sub + L.ns, CHOICE_LINES - L.ns);
  const int qH = L.nq * 24 + (L.nq - 1) * 8;
  const int gap2 = (L.ns1 > 0 && L.ns > L.ns1) ? CHOICE_SUB_GAP : 0;
  const int sH = L.ns ? 14 + L.ns * 16 + (L.ns - 1) * 8 + gap2 : 0;
  L.h = CHOICE_PAD + qH + sH + 26 + 2 * CHOICE_BTN_H + CHOICE_BTN_GAP + CHOICE_PAD;
  L.y = (gPanelH - L.h) / 2;
  L.qY = L.y + CHOICE_PAD;
  L.subY = L.qY + qH + 14;
  L.btnX = L.x + CHOICE_PAD; L.btnW = L.w - 2 * CHOICE_PAD;
  L.b1Y = L.y + L.h - CHOICE_PAD - 2 * CHOICE_BTN_H - CHOICE_BTN_GAP;
  L.b2Y = L.b1Y + CHOICE_BTN_H + CHOICE_BTN_GAP;
}
static void phoneDlgRect(const PhoneDlg &d, int i, int *x, int *y, int *w, int *h) {
  PhoneDlgLayout L;
  phoneDlgLayout(d, L);
  *x = L.btnX; *w = L.btnW; *h = CHOICE_BTN_H;
  *y = i ? L.b2Y : L.b1Y;
}
// Which button a canvas tap is on: 0 the action, 1 the other, -1 neither.
static int phoneDlgHit(const PhoneDlg &d, int x, int y) {
  for (int i = 0; i < 2; i++) {
    int bx, by, bw, bh;
    phoneDlgRect(d, i, &bx, &by, &bw, &bh);
    if (x >= bx && x <= bx + bw && y >= by && y <= by + bh) return i;
  }
  return -1;
}
static void drawPhoneDlg(const PhoneDlg &d) {
  PhoneDlgLayout L;
  phoneDlgLayout(d, L);
  const int16_t oy = gGfxOriginY;   // drawn on the canvas, whatever the caller's origin
  uiOrigin(0);
  uiDimRows(0, gPanelH, MENU_DIM);
  uiBoxDraw(L.x, L.y, L.w, L.h, 24, UI_WHITE);
  for (int i = 0; i < L.nq; i++) menuCentred(L.q[i], CX, L.qY + i * 32, 3, L.btnW, UI_INK);
  for (int i = 0; i < L.ns; i++)
    menuCentred(L.sub[i], CX, L.subY + i * 24 + (i >= L.ns1 && L.ns1 > 0 ? CHOICE_SUB_GAP : 0), 2, L.btnW, d.subCol);
  const char *o[2] = { d.o1, d.o2 };
  const uint16_t bg[2] = { d.c1, d.c2 }, fg[2] = { d.t1, d.t2 };
  for (int i = 0; i < 2; i++) {
    const int by = i ? L.b2Y : L.b1Y;
    gfx->fillRoundRect(L.btnX, by, L.btnW, CHOICE_BTN_H, 16, bg[i]);
    menuCentred(o[i], CX, by + CHOICE_BTN_H / 2 - 12, 3, L.btnW - 24, fg[i]);
  }
  uiOrigin(oy);
}

// The choice dialog's text on the phone. Retiring early says what it costs in
// plain words (fork strings): the board's two lines -- "the next one evolves a
// day later", "it will not join your party" -- did not say who "the next one"
// was, or that the creature is gone for good.
static PhoneDlg choicePhoneDlg() {
  const ChoiceText c = choiceText();
  PhoneDlg d = { c.q, c.sub1, c.sub2, UI_BAR_BAD, c.o1, c.c1, c.t1, c.o2, c.c2, c.t2 };
  if (choiceKind == 3 && c.sub1) { d.sub1 = FT(FS_RETIRE_GONE); d.sub2 = FT(FS_RETIRE_LATE); }
  return d;
}
bool uiChoiceTall() { return uiPetTall(); }
// Button i (0 the action, 1 the keep) in canvas coordinates, on either shape.
void uiChoiceRect(int i, int *x, int *y, int *w, int *h) {
  if (!uiChoiceTall()) {   // the board's, in scene coordinates moved onto the canvas
    int c1t, c1b, c2t, c2b;
    uiConfirmRects(&c1t, &c1b, &c2t, &c2b);
    *x = CONFIRM_BTN_X; *w = CONFIRM_BTN_W;
    *y = (i ? c2t : c1t) + uiSceneOy();
    *h = (i ? c2b - c2t : c1b - c1t);
    return;
  }
  phoneDlgRect(choicePhoneDlg(), i, x, y, w, h);
}
void drawChoiceDialogTall() { drawPhoneDlg(choicePhoneDlg()); }

// The long-press "release?" on the pet screen. YES lets it go -- into the
// party, as on the board -- so it is the action, first.
static PhoneDlg releasePetPhoneDlg(char *q, size_t n) {
  snprintf(q, n, T(S_RELEASE_FMT), DEX_TBL[pet.speciesId].name);
  PhoneDlg d = { q, nullptr, nullptr, UI_BAR_BAD,
                 T(S_YES), UI_BAR_OK, UI_WHITE, T(S_NO), UI_BAR_BAD, UI_WHITE };
  return d;
}
void uiReleasePetRect(int i, int *x, int *y, int *w, int *h) {
  char q[40];
  phoneDlgRect(releasePetPhoneDlg(q, sizeof(q)), i, x, y, w, h);
}
void drawReleasePetTall() {
  char q[40];
  drawPhoneDlg(releasePetPhoneDlg(q, sizeof(q)));
}

// Releasing a banked creature from its party or box sheet: nothing gets it back.
static PhoneDlg sheetReleasePhoneDlg(const PartyMon &m, char *q, size_t n) {
  snprintf(q, n, T(S_RELEASE_FMT), m.nick[0] ? m.nick : DEX_TBL[m.dex].name);
  PhoneDlg d = { q, T(S_RELEASE_GONE), nullptr, UI_BAR_BAD,
                 T(S_RELEASE_BTN), UI_BAR_BAD, UI_WHITE, T(S_NO), UI_TRACK, UI_INK };
  return d;
}
static const PartyMon &sheetMon(bool fromBox) {
  return fromBox ? party.box[boxDetail - 1] : party.slots[partyDetail - 1];
}
void uiSheetReleaseRect(bool fromBox, int i, int *x, int *y, int *w, int *h) {
  char q[40];
  phoneDlgRect(sheetReleasePhoneDlg(sheetMon(fromBox), q, sizeof(q)), i, x, y, w, h);
}

// Wiping the save, from settings.
static PhoneDlg resetPhoneDlg() {
  PhoneDlg d = { T(S_RESET_Q), T(S_RESET_COST), nullptr, UI_BAR_BAD,
                 T(S_RESET), UI_BAR_BAD, UI_WHITE, T(S_NO), UI_BAR_OK, UI_WHITE };
  return d;
}
void uiResetRect(int i, int *x, int *y, int *w, int *h) { phoneDlgRect(resetPhoneDlg(), i, x, y, w, h); }
void drawResetTall() { drawPhoneDlg(resetPhoneDlg()); }
void drawSheetReleaseTall(const PartyMon &m) {
  char q[40];
  drawPhoneDlg(sheetReleasePhoneDlg(m, q, sizeof(q)));
}

// boton-CTA rojo y grande para evolucionar (pulsa para llamar la atencion)
void drawEvolveButton() {
  uint32_t now = millis();
  int p = (int)(5 * sinf(now * 0.006f));  // late: -5..5
  int x = EVO_BTN_X - p, y = EVO_BTN_Y - p, w = EVO_BTN_W + 2 * p, h = EVO_BTN_H + 2 * p;
  gfx->fillRoundRect(x, y, w, h, 18, UI_BAR_BAD);
  gfx->drawRoundRect(x, y, w, h, 18, UI_WHITE);
  gfx->drawRoundRect(x + 2, y + 2, w - 4, h - 4, 16, UI_WHITE);
  gfx->setTextColor(UI_WHITE);
  gfx->setTextSize(3);
  const char *t = T(S_EVO_TAP);
  gfx->setCursor(CX - (int)strlen(t) * 9, y + h / 2 - 11);
  gfx->print(t);
}

// boton-CTA dorado de despedida: "<nombre> quiere decirte algo..."
void drawFarewellButton() {
  uint32_t now = millis();
  int p = (int)(4 * sinf(now * 0.005f));
  int x = FAR_BTN_X - p, y = FAR_BTN_Y - p, w = FAR_BTN_W + 2 * p, h = FAR_BTN_H + 2 * p;
  uiBoxDraw(x, y, w, h, 16, UI_BAR_WARN);
  char buf[52];
  const char *nm = pet.nick[0] ? pet.nick : DEX_TBL[pet.speciesId].name;
  snprintf(buf, sizeof(buf), T(S_FAREWELL_BTN), nm);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(buf) * 6, y + h / 2 - 8);
  gfx->print(buf);
}

// boton-CTA sombrio de escapada por abandono: "<nombre> se siente abandonado..."
// (final triste: azul-gris oscuro, latido lento y apagado)
void drawRunawayButton() {
  uint32_t now = millis();
  int p = (int)(3 * sinf(now * 0.003f));
  int x = FAR_BTN_X - p, y = FAR_BTN_Y - p, w = FAR_BTN_W + 2 * p, h = FAR_BTN_H + 2 * p;
  gfx->fillRoundRect(x, y, w, h, 16, C565(0x3a, 0x44, 0x5a));
  gfx->drawRoundRect(x, y, w, h, 16, C565(0x70, 0x80, 0x98));
  char buf[52];
  const char *nm = pet.nick[0] ? pet.nick : DEX_TBL[pet.speciesId].name;
  snprintf(buf, sizeof(buf), T(S_RUNAWAY_BTN), nm);
  gfx->setTextColor(C565(0xc8, 0xd2, 0xe0));
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(buf) * 6, y + h / 2 - 8);
  gfx->print(buf);
}

// animacion epica de evolucion: halo radial + rayos giratorios + parpadeo del
// sprite acelerando + chispas que salen disparadas + fogonazo final
void drawEvolveFX(uint32_t now) {
  float t = pet.evolveT();          // 0..1
  int cx = CX, cy = PET_GROUND - 96;

  // halo radial que crece y pulsa
  int halo = 36 + (int)(t * 150) + (int)(8 * sinf(now * 0.02f));
  for (int k = 0; k < 4; k++) {
    int r = halo - k * 7;
    if (r > 0) gfx->drawCircle(cx, cy, r, UI_WHITE);
  }
  // rayos giratorios desde el centro del bicho
  float base = now * 0.004f;
  for (int i = 0; i < 12; i++) {
    float a = base + i * (float)(PI / 6);
    int len = 90 + (int)(70 * (0.5f + 0.5f * sinf(now * 0.012f + i)));
    gfx->drawLine(cx, cy, cx + (int)(cosf(a) * len), cy + (int)(sinf(a) * len), UI_WHITE);
  }
  // parpadeo entre la forma ANTERIOR y la NUEVA (siluetas), acelerando; al
  // final (t>0.9) se queda fija en la nueva para el fogonazo de revelado
  int period = 60 + (int)(220 * (1.0f - t));
  bool showOld = t < 0.9f && evoPmd.loaded && ((now / period) % 2) == 0;
  if (showOld) drawPmdActM(evoPmd, PMD_IDLE, cx, PET_GROUND, 0, true, true, 5);
  else drawPmdAct(PMD_IDLE, cx, PET_GROUND, 0, true, true, 5);
  // chispas que salen disparadas
  for (int i = 0; i < 10; i++) {
    float a = i * (float)(PI / 5) + t * 4.0f;
    int d = (int)((now / 14 + i * 33) % 200);
    int sx = cx + (int)(cosf(a) * d), sy = cy + (int)(sinf(a) * d);
    gfx->fillRect(sx - 2, sy - 2, 5, 5, (i & 1) ? C565(0xff, 0xe0, 0x70) : UI_WHITE);
  }
  // fogonazo final antes de revelar la forma nueva
  if (t > 0.9f) gfx->fillCircle(cx, cy, (int)(300 * (t - 0.9f) / 0.1f), UI_WHITE);
}

void drawPet() {
  if (forkAway(pet)) { drawForkAway(); return; }   // ANDROID FORK: out on an expedition
  if (pmd.loaded) {
    drawPetPMD();
    return;
  }
  if (mon.loaded) {
    drawPetSD();
    return;
  }
  int fi = flashIdxForDex(pet.speciesId);
  if (fi < 0) {
    // sin SD y sin sprite de flash: aviso claro de que faltan sprites
    gfx->setTextColor(inkColor());
    gfx->setTextSize(6);
    gfx->setCursor(CX - 18, PET_CY - 80);
    gfx->print("?");
    gfx->setTextSize(2);
    const char *l1 = T(S_NO_SPRITES);
    gfx->setCursor(CX - (int)strlen(l1) * 6, PET_CY - 4);
    gfx->print(l1);
    const char *l2 = T(S_LOAD_SPRITES);
    gfx->setCursor(CX - (int)strlen(l2) * 6, PET_CY + 20);
    gfx->print(l2);
    return;
  }
  const Species &sp = SPECIES[fi];
  int s = sp.scale;
  int x = CX - 16 * s;
  int y = PET_CY - 16 * s;

  // animacion de evolucion: alterna la silueta de la forma anterior y la nueva
  if (pet.evolving()) {
    bool flash = (millis() / 300) % 2;
    int16_t showDex = (flash && pet.prevSpeciesId >= 0) ? pet.prevSpeciesId : pet.speciesId;
    int sfi = flashIdxForDex(showDex);
    if (sfi >= 0) {
      const Species &show = SPECIES[sfi];
      drawMap(show.sprite, SPRITE_H, CX - 16 * show.scale, PET_CY - 16 * show.scale, show.scale, flash);
    }
    return;
  }

  PetMood m = pet.mood();
  if (m == MOOD_HAPPY && (millis() / 500) % 2) y -= 6;  // saltito

  drawMap(sp.sprite, SPRITE_H, x, y, s, false);

  // expresiones superpuestas usando las anclas de la especie
  bool blink = (millis() % 3500 < 300);
  if (m == MOOD_SLEEPING || blink) {
    overlayEye(sp, x, y, s, sp.eyeColL);
    overlayEye(sp, x, y, s, sp.eyeColR);
  }
  if (m == MOOD_EATING) overlayMouth(sp, x, y, s, true);
  else if (m == MOOD_SAD) overlayMouth(sp, x, y, s, false);

  if (pet.showHeart()) drawMap(SPR_HEART, 32, x + 20 * s, y - 2 * s, 2, false);
}

// ---------- escena de bano ----------

// ANDROID FORK: the scale the pet screen draws its idle frame at, asked the
// same way whether or not a draw is in progress (a tap's head test is not).
static uint8_t petIdleScale() {
  const bool tall = uiPetTall(), was = gFitLine;
  gFitLine = tall && forkFeatures();
  const uint8_t s = pmdFitScale(pmd, tall ? 7 : 5, tall ? 230 : 170);
  gFitLine = was;
  return s;
}
// ANDROID FORK: the scrub (fork.h section 17). Dirt spots on the creature's
// own pixels, as offsets from its feet (beh.x, PET_GROUND) at the scale the pet
// screen draws its idle frame. With no sprite, around the flash sprite's box.
static uint8_t scrubPlaceSpots(int16_t *dx, int16_t *dy, uint8_t want) {
  const PmdAct &a = pmd.acts[PMD_IDLE];
  const bool sprite = pmd.loaded && a.w && a.h && a.frames && a.data;
  const uint8_t s = sprite ? petIdleScale() : 1;
  const int base = sprite ? (a.base ? a.base : a.h) : 0;
  uint8_t n = 0;
  for (int tries = 0; tries < 400 && n < want; tries++) {
    int16_t x, y;
    if (sprite) {
      const int c = random(a.w), r = random(a.h);
      if (a.data[(uint32_t)r * a.w + c] == 0xFF) continue;   // on the creature, not the air
      x = (int16_t)((c - a.w / 2) * s + s / 2);
      y = (int16_t)(-(base - r) * s + s / 2);
    } else {
      x = (int16_t)(random(140) - 70);
      y = (int16_t)(PET_CY - PET_GROUND - 60 + random(120));
    }
    // apart from each other, so each is its own job (relaxed late on, for a small creature)
    const int apart = tries < 300 ? 36 : 16;
    bool near = false;
    for (uint8_t k = 0; k < n && !near; k++)
      near = abs(dx[k] - x) < apart && abs(dy[k] - y) < apart;
    if (near) continue;
    dx[n] = x; dy[n] = y; n++;
  }
  return n;
}

void startBath() {
  if (pet.isEgg() || pet.sleeping || pet.ceremony || bathUntil) return;
  // ANDROID FORK: with the switch on the bath is a scrub first; winning it
  // comes back here with gScrubPass set and runs the bath below, unchanged.
  if (forkScrubActive()) return;
  if (!gScrubPass && forkScrubWanted(pet)) {
    int16_t dx[FORK_SCRUB_MAX], dy[FORK_SCRUB_MAX];
    const uint8_t n = scrubPlaceSpots(dx, dy, forkScrubSpotsFor(pet.hygiene));
    if (forkScrubBegin(pet, dx, dy, n, millis())) return;
  }
  gScrubPass = false;
  bathUntil = deadlineIn(3000);
  bathPending = true;
  int cx = (int)beh.x;
  for (auto &b : bubbles) {
    b.x = cx - 70 + random(140);
    b.y = PET_GROUND - random(150);
    b.r = 8 + random(16);
    b.ph = random(64);
  }
}

// ANDROID FORK: the scrub's dirt (fork.h section 17), on the creature, in the
// scene's coordinates. A splat that shrinks as it is wiped. Nothing on the board.
void drawForkScrub() {
  const uint8_t n = forkScrubCount();
  const uint16_t mud = C565(0x7a, 0x55, 0x30), dark = C565(0x55, 0x3a, 0x20);
  for (uint8_t i = 0; i < n; i++) {
    int16_t dx, dy;
    uint8_t dirt;
    if (!forkScrubSpot(i, &dx, &dy, &dirt) || !dirt) continue;
    const int x = (int)beh.x + dx, y = PET_GROUND + dy;
    // small beside the creature: at 16 px six of them hid a Kyurem on the S24
    const int r = 3 + dirt * 6 / FORK_SCRUB_DIRT;
    gfx->fillCircle(x, y, r, mud);
    // three drops around it, placed by the spot's number so they never jump
    for (int k = 0; k < 3; k++) {
      const float ang = (i * 2.1f) + k * 2.09f;
      const int ox = (int)(cosf(ang) * (r + 2)), oy = (int)(sinf(ang) * (r + 2));
      gfx->fillCircle(x + ox, y + oy, r / 3 + 1, mud);
    }
    gfx->fillCircle(x - r / 3, y - r / 3, r / 3 + 1, dark);
  }
}

// Where the creature stands, for tests (smaller_test: still while scrubbed).
int uiPetX() { return (int)beh.x; }

// Where scrub spot i is on the canvas, for tests: they aim with this rather
// than restating the anchor. False past the end.
bool uiScrubSpotAt(uint8_t i, int *x, int *y) {
  int16_t dx, dy;
  if (!forkScrubSpot(i, &dx, &dy, nullptr)) return false;
  *x = (int)beh.x + dx;
  *y = PET_GROUND + dy + uiSceneOy();
  return true;
}

// ---------- ANDROID FORK: the type ritual (fork_ritual.h, section 19) ----------
//
// The game logic lives in fork_ritual.cpp and works in offsets from the
// creature's feet (beh.x, PET_GROUND); everything here only measures the scene
// for it and draws what it reads back. Phone only: the sparkle asks uiPetTall(),
// so the board -- and every board shot -- never sees any of it.

// The creature's half-width at the scale the pet screen draws it, from the
// columns its idle frame paints. Cached per species, like uiPetTopY().
static int petBodyHalf() {
  const PmdAct &a = pmd.acts[PMD_IDLE];
  if (!pmd.loaded || !a.w || !a.h || !a.frames || !a.data) return 60;
  static int16_t cachedDex = -1;
  static int half = 0;
  if (cachedDex != pmd.dex) {
    cachedDex = pmd.dex;
    int lo = a.w, hi = -1;
    for (int r = 0; r < a.h; r++)
      for (int c = 0; c < a.w; c++)
        if (a.data[(uint32_t)r * a.w + c] != 0xFF) { if (c < lo) lo = c; if (c > hi) hi = c; }
    half = hi < 0 ? 0 : max(a.w / 2 - lo, hi - a.w / 2);
  }
  return max(20, half * petIdleScale());
}

// The rows of the screen the ritual's fingers belong to: under the header,
// above the lower panel. Screen coordinates.
static void ritZone(int *top, int *bot) {
  int hbTop, hbBot;
  uiHeaderBand(&hbTop, &hbBot);
  *top = hbBot;
  *bot = uiPetTall() ? petTall().panelTop : 312;
}

#define RIT_HUD_GAP 34   // the header's chevron hangs this far below its band
#define RIT_HUD_H   56   // the ritual's name, its progress and its clock
static ForkRitGeom ritGeom() {
  int top, bot;
  ritZone(&top, &bot);
  ForkRitGeom g;
  g.head = (int16_t)(uiPetTopY() - PET_GROUND);
  // room under the header (and its chevron) for the ritual's name and bars
  g.sky = (int16_t)(top + RIT_HUD_GAP + RIT_HUD_H - uiSceneOy() - PET_GROUND);
  g.half = (int16_t)(min((int)beh.x, LCD_WIDTH - (int)beh.x) - 16);
  g.bodyHalf = (int16_t)petBodyHalf();
  return g;
}

// The sparkle: at the creature's left, half way up -- the speech bubble and the
// reactions use the space above its head, and banners its middle. In scene
// coordinates. Shown only while today's ritual waits.
#define RIT_SPARK_R 48   // the hit radius: a finger's width across (UI_TAP_FINGER)
bool uiRitualSparkleOn() {
  return uiPetTall() && uiCurrentScreen() == SCR_MAIN && forkRitualAvailable(pet) &&
         !forkScrubActive() && !bathUntil && !pet.evolving() && !pet.eating() && !feedMenuUntil &&
         !choiceUntil && !confirmUntil;
}
static void ritSparkPos(int *x, int *y) {
  int sx = (int)beh.x - petBodyHalf() - 34;
  if (sx < 50) sx = (int)beh.x + petBodyHalf() + 34;
  *x = max(50, min(LCD_WIDTH - 50, sx));
  *y = (uiPetTopY() + PET_GROUND) / 2;
}
// For tests: where the sparkle is, in screen coordinates.
bool uiRitualSparkleAt(int *x, int *y) {
  if (!uiRitualSparkleOn()) return false;
  ritSparkPos(x, y);
  *y += uiSceneOy();
  return true;
}
// A ritual's offsets to the screen, for tests.
void uiRitualToScreen(float dx, float dy, int *x, int *y) {
  *x = (int)beh.x + (int)lroundf(dx);
  *y = PET_GROUND + (int)lroundf(dy) + uiSceneOy();
}

// A tap on the sparkle starts the day's ritual. True if it took the tap.
static bool ritSparkTap(int x, int sy) {
  if (!uiRitualSparkleOn()) return false;
  int px, py;
  ritSparkPos(&px, &py);
  const int dx = x - px, dy = sy - py;
  if (dx * dx + dy * dy > RIT_SPARK_R * RIT_SPARK_R) return false;
  // to the middle, so both sides have room; it stands still from here
  beh.x = beh.targetX = CX;
  beh.mode = 0;
  if (!forkRitualBegin(pet, ritGeom(), millis())) return false;
  sfxPlay(SFX_MEDAL);
  uiHaptic(HAPTIC_TICK);
  return true;
}

// Once a loop: moves the ritual on, with a sound for each beat, a buzz for a
// miss, and the bath's happy pose when it is done.
void ritualLoop(uint32_t now) {
  static uint32_t lastEv = 0;
  if (forkRitualActive()) {
    const ForkRit &R = forkRitual();
    if (R.evT && R.evT != lastEv) {
      lastEv = R.evT;
      if (R.ev == FORK_RIT_EV_GOOD) { sfxPlay(SFX_PLAY); uiHaptic(HAPTIC_TICK); }
      else if (R.ev == FORK_RIT_EV_BAD) { sfxPlay(SFX_DENY); uiHaptic(HAPTIC_DENY); }
      else sfxPlay(SFX_TAP);
    }
  }
  const uint8_t r = forkRitualPoll(pet, !screenOff && uiCurrentScreen() == SCR_MAIN, now);
  if (r == FORK_RIT_DONE) {
    sfxPlay(SFX_MEDAL);
    uiHaptic(HAPTIC_CONFIRM);
    if (pmd.has(PMD_POSE)) {
      beh.mode = 2;
      beh.act = PMD_POSE;
      beh.t0 = now;
      beh.until = now + pmdActTotalMs(pmd.acts[PMD_POSE]) * 2;
    }
  } else if (r == FORK_RIT_FAILED) {
    sfxPlay(SFX_DENY);
  }
}

// A four-pointed twinkle.
static void ritStar(int x, int y, int r, uint16_t c) {
  if (r < 1) r = 1;
  gfx->fillTriangle(x, y - r, x - r / 3 - 1, y, x + r / 3 + 1, y, c);
  gfx->fillTriangle(x, y + r, x - r / 3 - 1, y, x + r / 3 + 1, y, c);
  gfx->fillTriangle(x - r, y, x, y - r / 3 - 1, x, y + r / 3 + 1, c);
  gfx->fillTriangle(x + r, y, x, y - r / 3 - 1, x, y + r / 3 + 1, c);
}

static void drawRitualSparkle(uint32_t now) {
  if (!uiRitualSparkleOn()) return;
  int x, y;
  ritSparkPos(&x, &y);
  const uint8_t t = forkRitualType(pet);
  const uint16_t c = typeColor(t);
  const int pulse = (int)(4 * sinf(now / 180.0f));
  gfx->fillCircle(x, y, 24 + pulse / 2, C565(0x20, 0x20, 0x30));
  gfx->drawCircle(x, y, 24 + pulse / 2, c);
  gfx->drawCircle(x, y, 25 + pulse / 2, c);
  ritStar(x, y, 17 + pulse, c);
  ritStar(x, y, 8 + pulse / 2, UI_WHITE);
  // two small ones circling it
  for (int k = 0; k < 2; k++) {
    const float a = now / 400.0f + k * 3.14159f;
    ritStar(x + (int)(34 * cosf(a)), y + (int)(34 * sinf(a)), 5, c);
  }
}

// The glow: the creature that did today's ritual has its type's twinkles
// circling it for the rest of the day.
static void drawRitualGlow(uint32_t now) {
  if (!uiPetTall() || forkRitualActive() || !forkRitualGlowing(pet)) return;
  const uint8_t t = forkRitualType(pet);
  if (t >= TYPE_COUNT) return;
  const uint16_t c = typeColor(t);
  const int half = petBodyHalf() + 14, top = uiPetTopY(), mid = (top + PET_GROUND) / 2;
  const int rh = (PET_GROUND - top) / 2 + 6;
  for (int k = 0; k < 4; k++) {
    const float a = now / 900.0f + k * 1.5708f;
    const int x = (int)beh.x + (int)(half * cosf(a));
    const int y = mid + (int)(rh * sinf(a) * 0.8f);
    const int r = 5 + (int)(3 * (1 + sinf(now / 200.0f + k)));
    ritStar(x, y, r + 3, c);
    ritStar(x, y, r / 2 + 1, UI_WHITE);
  }
}

static inline int RX(float dx) { return (int)beh.x + (int)lroundf(dx); }
static inline int RY(float dy) { return PET_GROUND + (int)lroundf(dy); }

// Dims every pixel of the scene outside a circle (the lantern), in place.
static void ritDarken(int cx, int cy, int r, int y0, int y1) {
  uint16_t *fb = gfx->getFramebuffer();
  const int W = LCD_WIDTH, oy = gGfxOriginY;
  y0 = max(0, y0 + oy);
  y1 = min((int)gPanelH, y1 + oy);
  cy += oy;
  const int r2 = r * r, soft = (r + 26) * (r + 26);
  for (int y = y0; y < y1; y++) {
    uint16_t *row = fb + (size_t)y * W;
    const int dy = y - cy;
    for (int x = 0; x < W; x++) {
      const int dx = x - cx, d = dx * dx + dy * dy;
      if (r > 0 && d <= r2) continue;
      const uint16_t p = row[x];
      // a quarter of the light, or half at the lantern's soft edge
      const int sh = (r > 0 && d <= soft) ? 1 : 2;
      const uint16_t rr = ((p >> 11) & 31) >> sh, gg = ((p >> 5) & 63) >> sh, bb = (p & 31) >> sh;
      row[x] = (uint16_t)((rr << 11) | (gg << 5) | bb);
    }
  }
}

static void ritWisp(int x, int y, uint16_t c) {
  gfx->fillCircle(x, y, 11, c);
  gfx->fillTriangle(x - 11, y, x + 11, y, x, y - 26, c);
  gfx->fillCircle(x - 4, y - 1, 3, UI_WHITE);
  gfx->fillCircle(x + 4, y - 1, 3, UI_WHITE);
  gfx->fillCircle(x - 4, y, 1, UI_INK);
  gfx->fillCircle(x + 4, y, 1, UI_INK);
}

static void ritFlame(int x, int y, int h, bool hot) {
  if (h < 6) h = 6;
  const int w = h / 2 + 4;
  gfx->fillTriangle(x - w, y, x + w, y, x, y - h, C565(0xf0, 0x60, 0x20));
  gfx->fillCircle(x, y - w / 2, w - 1, C565(0xf0, 0x60, 0x20));
  gfx->fillTriangle(x - w * 2 / 3, y, x + w * 2 / 3, y, x, y - h * 2 / 3, C565(0xff, 0xc0, 0x30));
  gfx->fillCircle(x, y - w / 3, w * 2 / 3, C565(0xff, 0xc0, 0x30));
  if (hot) gfx->fillCircle(x, y - w / 3, w / 3, UI_WHITE);
}

// The HUD's close button, at the end of the progress bar, in screen
// coordinates. A finger that goes down on it stops the ritual when it lifts.
#define RIT_CLOSE_R 30   // hit radius; the drawn chip is smaller
void uiRitualClose(int *x, int *y) {
  int top, bot;
  ritZone(&top, &bot);
  *x = CX + 150 + 34;
  *y = top + RIT_HUD_GAP + 4 + 22 + 7;
}
static bool ritCloseHit(int x, int y) {
  int cx, cy;
  uiRitualClose(&cx, &cy);
  return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= RIT_CLOSE_R * RIT_CLOSE_R;
}
// The top half of a disc: a mound standing on y. Nothing below the ground,
// where the lower panel has already been drawn.
static void ritMound(int x, int y, int r, uint16_t c) {
  for (int dy = 0; dy <= r; dy++) {
    const int hw = (int)sqrtf((float)(r * r - dy * dy));
    gfx->drawFastHLine(x - hw, y - dy, 2 * hw + 1, c);
  }
}

// The name, the progress and the time, under the header.
static void drawRitualHud(const ForkRit &R, uint32_t now) {
  const int top = RY(R.g.sky) - RIT_HUD_H + 4;
  const uint16_t c = typeColor(R.type);
  const char *name = forkRitualName(R.type);
  gfx->setTextSize(2);
  gfx->setTextColor(inkColor());
  gfx->setCursor(CX - (int)strlen(name) * 6, top);
  gfx->print(name);
  const int bw = 300, bx = CX - bw / 2, by = top + 22;
  gfx->fillRoundRect(bx, by, bw, 14, 7, UI_TRACK);
  const int fw = (int)(bw * R.prog / 100.0f);
  if (fw > 0) gfx->fillRoundRect(bx, by, max(14, fw), 14, 7, c);
  gfx->drawRoundRect(bx, by, bw, 14, 7, inkColor());
  const uint32_t left = forkRitualMsLeft(now);
  const int tw = (int)((uint64_t)bw * left / FORK_RIT_MS);
  gfx->fillRect(bx, by + 18, bw, 4, UI_TRACK);
  gfx->fillRect(bx, by + 18, tw, 4, left < FORK_RIT_MS / 4 ? UI_BAR_WARN : inkColor());
  // the close button: a cross in a ring
  int cx, cy;
  uiRitualClose(&cx, &cy);
  cy -= uiSceneOy();
  gfx->fillCircle(cx, cy, 16, UI_TRACK);
  gfx->drawCircle(cx, cy, 16, inkColor());
  for (int k = -1; k <= 1; k++) {
    gfx->drawLine(cx - 6 + k, cy - 6, cx + 6 + k, cy + 6, inkColor());
    gfx->drawLine(cx + 6 + k, cy - 6, cx - 6 + k, cy + 6, inkColor());
  }
}

void drawForkRitual(uint32_t now) {
  drawRitualGlow(now);
  drawRitualSparkle(now);
  if (!forkRitualActive()) return;
  const ForkRit &R = forkRitual();
  const uint16_t c = typeColor(R.type);
  const bool recent = R.evT && now - R.evT < 350;
  const uint16_t brown = C565(0x8a, 0x5a, 0x30), dark = C565(0x30, 0x24, 0x40);
  switch (R.type) {
    case T_NORMAL: {   // fetch: a ball to flick away, and back it comes
      const ForkRitProp &b = R.p[0];
      if (b.st == 2) {
        // off after it: dust where it went
        for (int k = 0; k < 3; k++) gfx->fillCircle(RX(b.x) + k * 9 - 9, RY(b.y), 4 + k, C565(0xc8, 0xb8, 0x98));
        break;
      }
      const int x = RX(b.x), y = RY(b.y);
      gfx->fillCircle(x, y, 17, UI_INK);
      gfx->fillCircle(x, y, 15, C565(0xe0, 0x30, 0x30));
      gfx->fillRect(x - 15, y + 1, 31, 15, UI_INK);
      gfx->fillCircle(x, y, 15, UI_WHITE);
      gfx->fillRect(x - 15, y - 16, 31, 16, UI_INK);
      {
        // the top half red again, over the white disc
        for (int dy = 1; dy <= 15; dy++) {
          const int hw = (int)sqrtf((float)(225 - dy * dy));
          gfx->drawFastHLine(x - hw, y - dy, 2 * hw + 1, C565(0xe0, 0x30, 0x30));
        }
      }
      gfx->drawFastHLine(x - 16, y, 33, UI_INK);
      gfx->fillCircle(x, y, 5, UI_INK);
      gfx->fillCircle(x, y, 3, UI_WHITE);
      for (int k = 0; k < 4; k++)   // the four throws
        gfx->fillCircle(x - 18 + k * 12, y + 24, 4, k < R.count ? c : UI_TRACK);
      break;
    }
    case T_FIRE: {   // stoke: keep the heat in the band
      const ForkRitProp &f = R.p[0];
      const int x = RX(f.x), y = RY(f.y);
      gfx->fillRect(x - 22, y - 6, 44, 8, brown);
      gfx->fillRect(x - 16, y - 12, 32, 7, C565(0x6a, 0x40, 0x20));
      const bool hot = R.a >= FORK_RIT_FIRE_LO && R.a <= FORK_RIT_FIRE_HI;
      ritFlame(x, y - 10, 10 + (int)(R.a * 0.75f), hot);
      if (recent && R.ev == FORK_RIT_EV_BAD)   // a flare: sparks everywhere
        for (int k = 0; k < 8; k++) ritStar(x + (int)(50 * cosf(k * 0.785f)), y - 50 + (int)(40 * sinf(k * 0.785f)), 6, C565(0xff, 0xc0, 0x30));
      // the thermometer, with its band
      const int tx = x + 40, th = 110, ty = y - th;
      gfx->fillRoundRect(tx, ty, 14, th, 7, UI_TRACK);
      const int lo = ty + th - (int)(th * FORK_RIT_FIRE_HI / 100), hi = ty + th - (int)(th * FORK_RIT_FIRE_LO / 100);
      gfx->fillRect(tx, lo, 14, hi - lo, C565(0x70, 0xc0, 0x70));
      const int fh = (int)(th * min(100.0f, R.a) / 100);
      gfx->fillRect(tx + 4, ty + th - fh, 6, fh, hot ? C565(0xff, 0x80, 0x20) : C565(0xd0, 0x40, 0x30));
      gfx->drawRoundRect(tx, ty, 14, th, 7, inkColor());
      break;
    }
    case T_WATER:   // bubbles rising
      for (uint8_t i = 0; i < R.n; i++) {
        const ForkRitProp &b = R.p[i];
        const int x = RX(b.x), y = RY(b.y);
        if (b.st == 1) {
          gfx->drawCircle(x, y, 17, C565(0x60, 0xb0, 0xf0));
          gfx->drawCircle(x, y, 16, C565(0xa0, 0xd8, 0xff));
          gfx->fillCircle(x - 6, y - 6, 4, UI_WHITE);
        } else if (b.st == 2) {
          const int r = 14 + (int)((now - b.t) / 12);
          for (int k = 0; k < 6; k++) {
            const float a = k * 1.047f;
            gfx->drawLine(x + (int)(r * 0.6f * cosf(a)), y + (int)(r * 0.6f * sinf(a)),
                          x + (int)(r * cosf(a)), y + (int)(r * sinf(a)), C565(0xa0, 0xd8, 0xff));
          }
        }
      }
      break;
    case T_GRASS: {   // the can over it, and a flower on its head
      const int hx = RX(0), hy = RY(R.g.head);
      const int stem = (int)(R.prog * 0.4f);
      if (stem > 0) {
        gfx->fillRect(hx - 1, hy - stem, 3, stem, C565(0x40, 0xa0, 0x40));
        if (R.prog > 30) gfx->fillTriangle(hx, hy - stem / 2, hx + 12, hy - stem / 2 - 6, hx + 2, hy - stem / 2 + 2, C565(0x50, 0xc0, 0x50));
        if (R.prog > 60) gfx->fillTriangle(hx, hy - stem / 3, hx - 12, hy - stem / 3 - 6, hx - 2, hy - stem / 3 + 2, C565(0x50, 0xc0, 0x50));
        const int bloom = R.prog > 70 ? (int)((R.prog - 70) / 3) + 3 : 0;
        if (bloom) {
          for (int k = 0; k < 5; k++) {
            const float a = k * 1.2566f;
            gfx->fillCircle(hx + (int)(bloom * cosf(a)), hy - stem + (int)(bloom * sinf(a)), bloom * 2 / 3 + 1, C565(0xf0, 0x80, 0xb0));
          }
          gfx->fillCircle(hx, hy - stem, bloom / 2 + 1, C565(0xff, 0xd0, 0x40));
        }
      }
      const ForkRitProp &k = R.p[0];
      const int x = RX(k.x), y = RY(k.y);
      if (R.a > 0)   // pouring
        for (int d = 0; d < 4; d++) {
          const int yy = y + 12 + (int)((now / 6 + d * 17) % 60);
          gfx->fillCircle(x - 26 + d * 3, yy, 2, C565(0x60, 0xb0, 0xf0));
        }
      gfx->fillRoundRect(x - 4, y - 14, 28, 24, 5, C565(0x70, 0x90, 0xa8));
      gfx->drawRoundRect(x - 4, y - 14, 28, 24, 5, UI_INK);
      gfx->drawLine(x - 4, y - 4, x - 24, y + 8, UI_INK);
      gfx->drawLine(x - 4, y - 2, x - 24, y + 10, UI_INK);
      gfx->drawCircle(x + 10, y - 18, 8, UI_INK);
      break;
    }
    case T_ELECTRIC: {   // rub fast: a battery fills, sparks fly
      const int bx = RX(R.g.bodyHalf + 46), by = RY(R.g.head * 0.6f);
      gfx->fillRoundRect(bx - 16, by - 40, 32, 80, 6, UI_TRACK);
      gfx->fillRect(bx - 6, by - 46, 12, 6, inkColor());
      const int fh = (int)(72 * R.a / 100);
      gfx->fillRect(bx - 12, by + 36 - fh, 24, fh, c);
      gfx->drawRoundRect(bx - 16, by - 40, 32, 80, 6, inkColor());
      for (int i = 0; i < FORK_RIT_TRAIL; i++) {
        if (!R.trT[i] || now - R.trT[i] > 300) continue;
        const int x = RX(R.trX[i]), y = RY(R.trY[i]);
        gfx->drawLine(x - 6, y - 8, x + 2, y, C565(0xff, 0xf0, 0x40));
        gfx->drawLine(x + 2, y, x - 3, y + 2, C565(0xff, 0xf0, 0x40));
        gfx->drawLine(x - 3, y + 2, x + 6, y + 10, C565(0xff, 0xf0, 0x40));
      }
      break;
    }
    case T_ICE: {   // pat the snow into a friend
      const ForkRitProp &s = R.p[0];
      const int x = RX(s.x), y = RY(s.y), n = R.count;
      const uint16_t snow = UI_WHITE, edge = C565(0xa0, 0xc0, 0xe0);
      if (n == 0) { ritMound(x, y + 4, 30, edge); ritMound(x, y + 4, 27, snow); break; }   // a heap of snow
      const int r1 = min(26, 14 + n * 3);
      gfx->fillCircle(x, y - r1 + 4, r1, edge);
      gfx->fillCircle(x, y - r1 + 4, r1 - 2, snow);
      if (n > 4) {
        const int r2 = min(19, 8 + (n - 4) * 3);
        gfx->fillCircle(x, y - 2 * r1 - r2 + 10, r2, edge);
        gfx->fillCircle(x, y - 2 * r1 - r2 + 10, r2 - 2, snow);
        if (n > 8) {
          const int r3 = min(14, 6 + (n - 8) * 2), hy = y - 2 * r1 - 2 * r2 - r3 + 16;
          gfx->fillCircle(x, hy, r3, edge);
          gfx->fillCircle(x, hy, r3 - 2, snow);
          if (n >= 12) {
            gfx->fillCircle(x - 4, hy - 2, 2, UI_INK);
            gfx->fillCircle(x + 4, hy - 2, 2, UI_INK);
            gfx->fillTriangle(x, hy + 1, x, hy + 5, x + 10, hy + 3, C565(0xf0, 0x80, 0x20));
          }
        }
      }
      break;
    }
    case T_FIGHTING:   // spar: hit the pad that lights
      for (uint8_t k = 0; k < 2; k++) {
        const ForkRitProp &p = R.p[k];
        const int x = RX(p.x), y = RY(p.y);
        const bool lit = R.lit == (int8_t)k;
        gfx->fillCircle(x, y, 38, lit ? c : C565(0x60, 0x60, 0x70));
        gfx->fillCircle(x, y, 26, lit ? UI_WHITE : C565(0x80, 0x80, 0x90));
        gfx->fillCircle(x, y, 14, lit ? c : C565(0x60, 0x60, 0x70));
        gfx->drawCircle(x, y, 38, inkColor());
        if (recent && R.evProp == (int8_t)k) {
          if (R.ev == FORK_RIT_EV_GOOD) for (int s = 0; s < 6; s++) ritStar(x + (int)(48 * cosf(s * 1.047f)), y + (int)(48 * sinf(s * 1.047f)), 7, C565(0xff, 0xd0, 0x40));
          else { gfx->drawLine(x - 14, y - 14, x + 14, y + 14, UI_BAR_WARN); gfx->drawLine(x + 14, y - 14, x - 14, y + 14, UI_BAR_WARN); }
        }
      }
      break;
    case T_POISON: {   // stir the brew
      const ForkRitProp &p = R.p[0];
      const int x = RX(p.x), y = RY(p.y);
      for (int k = 0; k < 24; k++) {   // where to circle, dotted
        const float a = k * 0.2618f;
        gfx->fillCircle(x + (int)(70 * cosf(a)), y + (int)(70 * sinf(a)), 2, UI_TRACK);
      }
      gfx->fillCircle(x, y + 2, 28, UI_INK);
      gfx->fillRect(x - 32, y - 10, 64, 8, UI_INK);
      gfx->fillRect(x - 28, y - 8, 56, 6, C565(0x90, 0x40, 0xc0));
      for (int k = 0; k < 3; k++) {
        const int bt = (int)((now / 8 + k * 40) % 120);
        gfx->drawCircle(x - 16 + k * 16, y - 8 - bt / 4, 3 + bt / 40, C565(0xc0, 0x80, 0xf0));
      }
      const float a = R.sum;
      gfx->drawLine(x + (int)(20 * cosf(a)), y - 4 + (int)(8 * sinf(a)), x + (int)(36 * cosf(a)), y - 44, brown);
      gfx->drawLine(x + 1 + (int)(20 * cosf(a)), y - 4 + (int)(8 * sinf(a)), x + 1 + (int)(36 * cosf(a)), y - 44, brown);
      break;
    }
    case T_GROUND: {   // dig: a mound, a hole getting deeper, treasure
      const ForkRitProp &p = R.p[0];
      const int x = RX(p.x), y = RY(p.y);
      ritMound(x, y + 6, 42, brown);
      ritMound(x, y + 6, 34, C565(0x9a, 0x6a, 0x3a));
      const int hole = (int)(R.prog * 0.26f);
      if (hole > 0) ritMound(x, y + 6, hole, C565(0x40, 0x28, 0x18));
      if (R.prog >= 80) ritStar(x, y, 6 + (int)(3 * sinf(now / 120.0f)), C565(0xff, 0xd0, 0x40));
      const int ay = y - 70 + (int)((now / 10) % 24);   // an arrow: dig down
      gfx->fillRect(x - 3, ay, 6, 18, inkColor());
      gfx->fillTriangle(x - 9, ay + 18, x + 9, ay + 18, x, ay + 28, inkColor());
      break;
    }
    case T_FLYING: {   // a pinwheel spun by side flicks
      const ForkRitProp &p = R.p[0];
      const int x = RX(p.x), y = RY(p.y);
      gfx->fillRect(x - 2, y, 4, 90, brown);
      const uint16_t cols[4] = { C565(0xe0, 0x40, 0x40), C565(0x40, 0x90, 0xe0), C565(0xf0, 0xd0, 0x40), C565(0x50, 0xc0, 0x60) };
      for (int k = 0; k < 4; k++) {
        const float a = R.b + k * 1.5708f;
        const int x1 = x + (int)(34 * cosf(a)), y1 = y + (int)(34 * sinf(a));
        const int x2 = x + (int)(28 * cosf(a + 0.6f)), y2 = y + (int)(28 * sinf(a + 0.6f));
        gfx->fillTriangle(x, y, x1, y1, x2, y2, cols[k]);
      }
      gfx->fillCircle(x, y, 4, UI_WHITE);
      if (R.a > 40)
        for (int k = 0; k < 3; k++) {
          const int ly = y - 30 + k * 30, lx = x + 50 + (int)((now / 3 + k * 40) % 80);
          gfx->drawFastHLine(lx, ly, 26, UI_WHITE);
        }
      break;
    }
    case T_PSYCHIC:   // repeat the orbs' order
      for (uint8_t k = 0; k < 4; k++) {
        const ForkRitProp &p = R.p[k];
        const int x = RX(p.x), y = RY(p.y);
        uint16_t col = C565(0x50, 0x30, 0x70);
        if (R.lit == (int8_t)k) col = c;
        if (p.st == 1) col = C565(0x60, 0xd0, 0x80);
        if (p.st == 2) col = UI_BAR_WARN;
        if (R.lit == (int8_t)k || p.st) gfx->fillCircle(x, y, 38, C565(0x80, 0x50, 0xa0));
        gfx->fillCircle(x, y, 30, col);
        gfx->fillCircle(x - 9, y - 9, 6, UI_WHITE);
        gfx->drawCircle(x, y, 30, inkColor());
      }
      if (R.phase == FORK_RIT_PH_INPUT)
        for (uint8_t i = 0; i < R.len; i++)
          gfx->fillCircle(CX - (R.len - 1) * 9 + i * 18, RY(R.g.sky) + 10, 5, i < R.pos ? c : UI_TRACK);
      break;
    case T_BUG: {   // join the fireflies in order
      for (uint8_t i = 1; i < R.count && i < 5; i++)
        gfx->drawLine(RX(R.p[i - 1].x), RY(R.p[i - 1].y), RX(R.p[i].x), RY(R.p[i].y), C565(0xff, 0xf0, 0x80));
      if (R.down && R.count > 0 && R.count <= 5)
        gfx->drawLine(RX(R.p[R.count - 1].x), RY(R.p[R.count - 1].y), RX(R.fx), RY(R.fy), C565(0xff, 0xf0, 0x80));
      for (uint8_t i = 0; i < 5; i++) {
        const ForkRitProp &p = R.p[i];
        const int x = RX(p.x), y = RY(p.y);
        const int glow = 12 + (int)(3 * sinf(now / 150.0f + i));
        gfx->fillCircle(x, y, glow, i < R.count ? C565(0xd0, 0xd0, 0x40) : C565(0x50, 0x60, 0x30));
        gfx->fillCircle(x, y, 7, C565(0xff, 0xf8, 0x90));
        char d[2] = { (char)('1' + i), 0 };
        gfx->setTextSize(2);
        gfx->setTextColor(inkColor());
        gfx->setCursor(x + 14, y - 22);
        gfx->print(d);
      }
      break;
    }
    case T_ROCK: {   // stones onto the pile
      const ForkRitProp &pile = R.p[3];
      const int px = RX(pile.x), py = RY(pile.y);
      gfx->fillRoundRect(px - 34, py - 4, 68, 10, 4, C565(0x70, 0x68, 0x60));
      if (R.count < 3) {
        const int gy = py - 16 - 24 * R.count;
        gfx->drawRoundRect(px - 22, gy - 10, 44, 22, 10, UI_TRACK);
      }
      for (uint8_t i = 0; i < 3; i++) {
        const ForkRitProp &s = R.p[i];
        const int x = RX(s.x), y = RY(s.y);
        const int w = 24 - i * 3;
        gfx->fillRoundRect(x - w, y - 11, 2 * w, 22, 11, C565(0x90, 0x88, 0x80));
        gfx->fillRoundRect(x - w + 4, y - 8, w, 6, 3, C565(0xb8, 0xb0, 0xa8));
        gfx->drawRoundRect(x - w, y - 11, 2 * w, 22, 11, UI_INK);
      }
      break;
    }
    case T_GHOST: {   // a lantern in the dark
      int top, bot;
      ritZone(&top, &bot);
      const int y0 = top - uiSceneOy(), y1 = bot - uiSceneOy();
      for (uint8_t i = 0; i < R.n; i++)
        if (!R.p[i].st) ritWisp(RX(R.p[i].x), RY(R.p[i].y), C565(0xa0, 0x80, 0xe0));
      ritDarken(RX(R.fx), RY(R.fy), R.down ? 90 : 0, y0, y1);
      for (uint8_t i = 0; i < R.n; i++)
        if (R.p[i].st) ritWisp(RX(R.p[i].x), RY(R.p[i].y), c);
      if (R.down) gfx->drawCircle(RX(R.fx), RY(R.fy), 90, C565(0xff, 0xe0, 0x90));
      break;
    }
    case T_DRAGON: {   // hold, and let go in the band
      const int gx = RX(R.g.bodyHalf + 50), gh = 140, gy = RY(R.g.head * 0.5f) - gh / 2;
      gfx->fillRoundRect(gx - 9, gy, 18, gh, 9, UI_TRACK);
      const int lo = gy + gh - (int)(gh * FORK_RIT_ROAR_HI / 100), hi = gy + gh - (int)(gh * FORK_RIT_ROAR_LO / 100);
      gfx->fillRect(gx - 9, lo, 18, hi - lo, C565(0x70, 0xc0, 0x70));
      const float lvl = forkRitualRoarLevel(now);
      const int fh = (int)(gh * lvl / 100);
      if (fh > 0) gfx->fillRect(gx - 5, gy + gh - fh, 10, fh, c);
      gfx->drawRoundRect(gx - 9, gy, 18, gh, 9, inkColor());
      if (recent || (R.evT && now - R.evT < 700 && R.ev == FORK_RIT_EV_GOOD)) {
        const int hx = RX(0), hy = RY(R.g.head) + 20;
        if (R.ev == FORK_RIT_EV_GOOD) {
          const int len = 60 + (int)((now - R.evT) / 5);
          gfx->fillTriangle(hx, hy, hx - len / 2, hy - len, hx + len / 2, hy - len, C565(0xf0, 0x70, 0x30));
          gfx->fillTriangle(hx, hy, hx - len / 4, hy - len, hx + len / 4, hy - len, C565(0xff, 0xd0, 0x40));
        } else {
          for (int k = 0; k < 3; k++) gfx->drawCircle(hx - 10 + k * 10, hy - 20 - k * 8, 4 + k, UI_TRACK);   // a puff
        }
      }
      for (int k = 0; k < 3; k++) gfx->fillCircle(gx - 12 + k * 12, gy + gh + 16, 4, k < R.count ? c : UI_TRACK);
      break;
    }
    case T_DARK: {   // which shadow is it under?
      for (uint8_t i = 0; i < 3; i++) {
        const ForkRitProp &s = R.p[i];
        const int x = RX(s.x), y = RY(s.y);
        gfx->fillCircle(x - 18, y, 26, dark);
        gfx->fillCircle(x + 18, y, 26, dark);
        gfx->fillCircle(x, y - 12, 30, dark);
        const bool eyes = i == (uint8_t)R.b && (R.phase == FORK_RIT_PH_SHOW || R.phase == FORK_RIT_PH_REVEAL);
        if (eyes) {
          gfx->fillCircle(x - 10, y - 6, 5, C565(0xff, 0xe0, 0x40));
          gfx->fillCircle(x + 10, y - 6, 5, C565(0xff, 0xe0, 0x40));
          gfx->fillRect(x - 11, y - 8, 2, 4, UI_INK);
          gfx->fillRect(x + 9, y - 8, 2, 4, UI_INK);
        }
        if (R.phase == FORK_RIT_PH_REVEAL && R.lit == (int8_t)i && i != (uint8_t)R.b) {
          gfx->drawLine(x - 14, y - 14, x + 14, y + 14, UI_BAR_WARN);
          gfx->drawLine(x + 14, y - 14, x - 14, y + 14, UI_BAR_WARN);
        }
      }
      for (int k = 0; k < 3; k++) gfx->fillCircle(CX - 12 + k * 12, RY(R.g.sky) + 10, 4, k < R.round ? c : UI_TRACK);
      break;
    }
    case T_STEEL: {   // polish: dull smudges fade, glints where it was rubbed
      for (int k = 0; k < 4; k++) {
        const int sxk = RX(R.g.bodyHalf * (k & 1 ? 0.35f : -0.35f)), syk = RY(R.g.head * (k < 2 ? 0.35f : 0.65f));
        const int rr = (int)(12 * (100 - R.prog) / 100);
        if (rr > 1) gfx->fillCircle(sxk, syk, rr, C565(0x80, 0x80, 0x88));
      }
      for (int i = 0; i < FORK_RIT_TRAIL; i++) {
        if (!R.trT[i] || now - R.trT[i] > 600) continue;
        ritStar(RX(R.trX[i]), RY(R.trY[i]), 4 + (int)((600 - (now - R.trT[i])) / 120), UI_WHITE);
      }
      const int shine = (int)(R.prog / 12);
      for (int k = 0; k < shine; k++) {
        const float a = k * 2.4f + now / 1500.0f;
        ritStar(RX(R.g.bodyHalf * 0.7f * cosf(a)), RY(R.g.head * (0.3f + 0.25f * (1 + sinf(a * 1.7f)))),
                3 + (int)(3 * (1 + sinf(now / 150.0f + k))), C565(0xe0, 0xf0, 0xff));
      }
      break;
    }
    case T_FAIRY: {   // stardust across the sky
      for (int i = 0; i < FORK_RIT_TRAIL; i++) {
        if (!R.trT[i] || now - R.trT[i] > 1500) continue;
        const int age = (int)(now - R.trT[i]);
        const uint16_t col = (i & 1) ? C565(0xff, 0xb0, 0xe0) : C565(0xff, 0xf0, 0x90);
        ritStar(RX(R.trX[i]), RY(R.trY[i]), 8 - age / 220, col);
      }
      const int line = RY(R.g.head - 5);   // paint above here
      for (int x = 30; x < LCD_WIDTH - 30; x += 18) gfx->drawFastHLine(x, line, 8, inkColor());
      for (int k = 0; k < 7; k++) {   // faint stars, waiting to be joined by the trail
        const int x = 50 + (k * 61) % (LCD_WIDTH - 100), y = RY(R.g.sky) + 30 + (k * 47) % max(40, (int)(R.g.head - R.g.sky) - 60);
        ritStar(x, y, 4 + (int)(2 * (1 + sinf(now / 300.0f + k))), C565(0xff, 0xe0, 0xf0));
      }
      break;
    }
    default: break;
  }
  drawRitualHud(R, now);
}

void drawBath() {
  uint32_t now = millis();
  if (!deadlinePending(bathUntil)) {
    bathUntil = 0;
    if (bathPending) {
      bathPending = false;
      pet.clean();
      // pose de alegria al quedar limpio
      if (pmd.has(PMD_POSE)) {
        beh.mode = 2;
        beh.act = PMD_POSE;
        beh.t0 = now;
        beh.until = deadlineIn(pmdActTotalMs(pmd.acts[PMD_POSE]) * 2);
      }
    }
    return;
  }
  uint32_t left = deadlineLeft(bathUntil);
  if (left > 800) {
    // espuma: pompas meciendose y subiendo poco a poco
    float t = now / 220.0f;
    for (auto &b : bubbles) {
      int bx = b.x + (int)(sinf(t + b.ph) * 6);
      int by = b.y - (int)((3000 - left) / 90);
      gfx->fillCircle(bx, by, b.r, UI_WHITE);
      gfx->drawCircle(bx, by, b.r, 0x7E3D);
      gfx->fillCircle(bx - b.r / 3, by - b.r / 3, b.r / 4, UI_BG_DAY);
    }
  } else {
    // las pompas revientan: destellos
    for (int i = 0; i < 8; i++) {
      auto &b = bubbles[i];
      int sx = b.x + (i % 3) * 6 - 6, sy = b.y - 18;
      uint16_t col = (i % 2) ? UI_BAR_WARN : UI_WHITE;
      gfx->fillRect(sx - 6, sy - 1, 13, 3, col);
      gfx->fillRect(sx - 1, sy - 6, 3, 13, col);
    }
  }
}

// ---------- mascota PMD: comportamiento ----------

uint32_t pmdActTotalMs(const PmdAct &a) {
  uint32_t t = 0;
  for (uint8_t i = 0; i < a.frames; i++) t += a.ms[i];
  return t ? t : 100;
}

uint8_t pmdFrameAt(const PmdAct &a, uint32_t t, bool loop) {
  uint32_t total = pmdActTotalMs(a);
  if (!loop && t >= total) return a.frames - 1;
  t %= total;
  uint8_t i = 0;
  while (t >= a.ms[i]) {
    t -= a.ms[i];
    i = (i + 1) % a.frames;
  }
  return i;
}

// dibuja una accion anclada por la base (centro-x, suelo) y devuelve su escala
// dibuja una accion de un PmdMon concreto (m); drawPmdAct usa el global pmd
void drawPmdActM(PmdMon &m, uint8_t actId, int cx, int groundY, uint32_t t, bool loop, bool sil, uint8_t maxS) {
  // gPetBoost: the full-height pet screen has room for a bigger creature.
  const int fitH = gPetBoost ? 230 : 170, capH = gPetBoost ? 330 : 250;
  if (gPetBoost) maxS += 2;
  drawPmdActFit(m, actId, cx, groundY, t, loop, sil, maxS, fitH, capH);
}
// The same, sized to a box of the caller's: the idle frame is scaled to about
// fitH (at most maxS), and an action whose frame is larger shrinks to capH.
// The scale drawPmdActFit() gives the idle frame for a fitH box.
// ANDROID FORK: draws a sprite frame as drawPmdActFit() always has, a block of
// s x s per pixel, but with its OUTLINE smoothed: Scale2x (EPX) applied only
// where the creature meets the background. Each pixel is split into quadrants,
// and a quadrant at a staircase step in the silhouette takes the outside's
// value -- a corner sticking out is cut off, a notch is filled in. Inside the
// outline nothing changes, so a face, its eye highlights and the shading are
// the art's own pixels; full Scale2x/Scale3x reshaped those and looked wrong.
// No colour is ever invented: a filled notch takes its neighbours' colour.
// fill >= 0 paints every pixel that colour (a silhouette).
static void forkDrawSmoothEdge(const uint8_t *fr, int w, int h, const uint16_t *pal,
                               int x0, int y0, int s, int32_t fill) {
  const uint8_t T = 0xFF;
  auto at = [&](int r, int c) -> uint8_t {
    return r >= 0 && r < h && c >= 0 && c < w ? fr[r * w + c] : T;
  };
  const int hl = s / 2, hr = s - hl;   // an odd s splits unevenly, never leaving a gap
  for (int r = 0; r < h; r++)
    for (int c = 0; c < w; c++) {
      const uint8_t P = fr[r * w + c];
      const uint8_t A = at(r - 1, c), B = at(r, c + 1), C = at(r, c - 1), D = at(r + 1, c);
      // A quadrant changes only across the edge: the neighbour it would take
      // must be background when P is not, or the other way round.
      auto edge = [&](uint8_t n) { return (n == T) != (P == T); };
      uint8_t q[4] = { P, P, P, P };   // top-left, top-right, bottom-left, bottom-right
      if (C == A && C != D && A != B && edge(A)) q[0] = A;
      if (A == B && A != C && B != D && edge(B)) q[1] = B;
      if (D == C && D != B && C != A && edge(C)) q[2] = C;
      if (B == D && B != A && D != C && edge(D)) q[3] = D;
      const int x = x0 + c * s, y = y0 + r * s;
      if (q[0] == P && q[1] == P && q[2] == P && q[3] == P) {
        if (P != T) gfx->fillRect(x, y, s, s, fill >= 0 ? (uint16_t)fill : pal[P]);
        continue;
      }
      for (int k = 0; k < 4; k++) {
        if (q[k] == T) continue;
        const bool right = k & 1, bottom = k & 2;
        gfx->fillRect(right ? x + hl : x, bottom ? y + hl : y, right ? hr : hl, bottom ? hr : hl,
                      fill >= 0 ? (uint16_t)fill : pal[q[k]]);
      }
    }
}
// ANDROID FORK: the first row an action paints in any frame. With a.base, the
// rows a creature actually covers; the canvas above it is padding, and how much
// differs by species, so the canvas height is no measure of the creature.
// No cache: it reads only the empty rows above the creature, a few hundred
// bytes a frame, and a cache keyed by the buffer was stale whenever the next
// species' sprite was allocated at the same address.
static uint8_t pmdActTop(const PmdAct &a) {
  uint8_t top = a.h;
  for (uint8_t f = 0; f < a.frames; f++) {
    const uint8_t *fr = a.data + (uint32_t)f * a.w * a.h;
    for (uint8_t r = 0; r < top; r++) {
      const uint8_t *row = fr + (uint32_t)r * a.w;
      int c = 0;
      while (c < a.w && row[c] == 0xFF) c++;
      if (c < a.w) { top = r; break; }
    }
  }
  return top;
}
// ANDROID FORK: how many rows an action's creature covers, feet to head.
static int pmdActSpan(const PmdAct &a) {
  const int base = a.base ? a.base : a.h;
  const int top = a.data ? pmdActTop(a) : 0;
  return base > top ? base - top : a.h;
}
// ANDROID FORK: the share of the box a species gets by where it stands in its
// line: a first form 70%, a middle one 85%, a last one the whole box. A species
// with no line at all sits in the middle, unless it is legendary or mythical:
// those get the whole box, as big as a final evolution (KYUREM drew at 156 px
// beside a 203 px CHARIZARD). A creature then never draws smaller
// than what it evolved from: fitting the canvas made 235 of the 458 evolutions
// shrink (CHARMANDER into a smaller CHARMELEON); this leaves the two that are
// a crowd (MAUSHOLD, CETITAN) at the 230 px box.
static int forkLineBoxPct(int16_t dex) {
  if (dex < 1 || dex > DEX_COUNT) return 85;
  int16_t pre[PRE_EVO_MAX];
  const bool after = preEvolutions(dex, pre, PRE_EVO_MAX) > 0;
  bool evolves = DEX_TBL[dex].evolvesTo != 0 || dex == 133;
  for (uint8_t i = 0; !evolves && i < EVO_BRANCH_COUNT; i++)
    evolves = EVO_BRANCHES[i].from == dex;
  if (!evolves) return after || DEX_TBL[dex].rarity == R_LEGENDARIO ? 100 : 85;
  return after ? 85 : 70;
}
// The smallest painted height that may fill a box. Below it a creature stops
// growing, so a tiny one is not all blocks; and the cap grows with the box, so
// a last form is never held below its middle one (a fixed cap of 9 drew
// CHARIZARD under CHARMELEON in the Pokedex entry's taller box).
#define PMD_LINE_MIN_ROWS 24
// ANDROID FORK: the idle frame's scale on a phone screen (gFitLine): its
// painted height fitted to the line's share of a fitH box, as wide as the
// panel allows. The caller's maxS is the board's cap and is not consulted.
static uint8_t pmdLineScale(PmdMon &m, int fitH) {
  const PmdAct &a = m.acts[PMD_IDLE];
  if (!a.h) return 5;
  int s = fitH * forkLineBoxPct(m.dex) / 100 / pmdActSpan(a);
  if (s > fitH / PMD_LINE_MIN_ROWS) s = fitH / PMD_LINE_MIN_ROWS;
  if (a.w && s > (LCD_WIDTH - 40) / a.w) s = (LCD_WIDTH - 40) / a.w;
  if (s < 2) s = 2;
  return (uint8_t)s;
}
uint8_t pmdFitScale(PmdMon &m, uint8_t maxS, int fitH) {
  if (gFitLine) return pmdLineScale(m, fitH);   // ANDROID FORK: a phone screen
  uint8_t sBase = m.acts[PMD_IDLE].h ? fitH / m.acts[PMD_IDLE].h : 5;
  if (sBase < 2) sBase = 2;
  if (sBase > maxS) sBase = maxS;
  return sBase;
}
void drawPmdActFit(PmdMon &m, uint8_t actId, int cx, int groundY, uint32_t t, bool loop, bool sil,
                   uint8_t maxS, int fitH, int capH) {
  const PmdAct &a = m.acts[actId];
  if (!a.frames) return;
  const uint8_t sBase = pmdFitScale(m, maxS, fitH);
  uint8_t s = sBase;
  // ANDROID FORK: on a phone screen an action is measured as the idle frame was,
  // by what it paints, or a canvas padded for a jump shrinks the creature.
  const int actH = gFitLine ? pmdActSpan(a) : a.h;
  while (s > 2 && actH * s > capH) s--;  // acciones con frame grande (ataque)
  uint8_t fi = pmdFrameAt(a, t, loop);
  const uint8_t *fr = a.data + (uint32_t)fi * a.w * a.h;
  // anclar por los pies (a.base), no por el alto del lienzo: asi las acciones
  // con padding distinto (Hurt, Eat...) quedan todas a la misma altura de suelo
  int x0 = cx - a.w * s / 2, y0 = groundY - (a.base ? a.base : a.h) * s;
  if (forkFeatures()) {   // ANDROID FORK: a smoother silhouette (fork.h)
    // The silhouette's colour is the caller's (gPmdSilCol: the transform's
    // white), as in the board's path below; a black one turned it black.
    forkDrawSmoothEdge(fr, a.w, a.h, m.pal, x0, y0, s,
                       sil ? (gPmdSilCol >= 0 ? gPmdSilCol : (int32_t)INK_K) : -1);
  } else {
  for (int r = 0; r < a.h; r++) {
    const uint8_t *row = fr + r * a.w;
    forRuns(a.w, [&](int c) { return indexedKey(row[c], sil); },
            [&](int c0, int len, int k) {
              gfx->fillRect(x0 + c0 * s, y0 + r * s, len * s, s,
                            sil ? (gPmdSilCol >= 0 ? (uint16_t)gPmdSilCol : INK_K) : m.pal[k]);
            });
  }
  }
  // ANDROID FORK: where this frame's head is, for an accessory (fork.h
  // section 14). Draws nothing; skipped on the board.
  if (forkFeatures()) forkHeadNote(fr, a.w, a.h, x0, y0, s);
}
// Upstream's scenery creatures (the biomes' birds, bugs and walkers): a fixed
// fit like the board's, then zoomed. Separate from drawPmdActFit() on purpose --
// they are background, so the fork's sizing and outline rules do not apply.
void drawPmdActZ(PmdMon &m, uint8_t actId, int cx, int groundY, uint32_t t, bool loop, bool sil,
                 uint8_t maxS, uint16_t zoom100, uint16_t maxPx) {
  const PmdAct &a = m.acts[actId];
  if (!a.frames) return;
  uint8_t sBase = m.acts[PMD_IDLE].h ? 170 / m.acts[PMD_IDLE].h : 5;
  if (sBase < 2) sBase = 2;
  if (sBase > maxS) sBase = maxS;
  uint8_t s = sBase;
  while (s > 2 && a.h * s > 250) s--;  // acciones con frame grande (ataque)
  uint32_t sc = (uint32_t)s * zoom100;
  if (zoom100 > 100 && a.h * sc > (uint32_t)maxPx * 100) sc = (uint32_t)maxPx * 100 / a.h;
  uint8_t fi = pmdFrameAt(a, t, loop);
  const uint8_t *fr = a.data + (uint32_t)fi * a.w * a.h;
  int x0 = cx - (int)(a.w * sc / 200), y0 = groundY - (int)((a.base ? a.base : a.h) * sc / 100);
  for (int r = 0; r < a.h; r++) {
    const uint8_t *row = fr + r * a.w;
    int ya = y0 + (int)(r * sc / 100), yb = y0 + (int)((r + 1) * sc / 100);
    forRuns(a.w, [&](int c) { return indexedKey(row[c], sil); },
            [&](int c0, int len, int k) {
              int xa = x0 + (int)(c0 * sc / 100), xb = x0 + (int)((c0 + len) * sc / 100);
              gfx->fillRect(xa, ya, xb - xa, yb - ya, sil ? INK_K : m.pal[k]);
            });
  }
}
void drawPmdAct(uint8_t actId, int cx, int groundY, uint32_t t, bool loop, bool sil, uint8_t maxS) {
  drawPmdActM(pmd, actId, cx, groundY, t, loop, sil, maxS);
}

// ANDROID FORK: the planner's own choices (fork.h section 10). A nap is mode 3,
// which loops its action until `until`; the board never sets it. gBehFork marks
// an action the fork chose, drawn at the idle frame's scale like a reaction.
static bool gBehFork = false;
static bool forkBehStart(uint32_t now) {
  gBehFork = false;
  const uint8_t b = forkBehNext(pet);   // FORK_BEH_NONE on the board, with no random()
  if (b == FORK_BEH_NAP && pmd.has(PMD_SLEEP)) {
    beh.mode = 3;
    beh.act = PMD_SLEEP;
    beh.until = now + FORK_NAP_MS;
  } else if (b == FORK_BEH_HOP && pmd.has(PMD_HOP)) {
    beh.mode = 2;
    beh.act = PMD_HOP;
    beh.until = now + pmdActTotalMs(pmd.acts[PMD_HOP]);
  } else if (b == FORK_BEH_MESS && (pmd.has(PMD_WALKL) || pmd.has(PMD_WALKR))) {
    beh.mode = 1;          // a walk to the poops, which lie on the left
    beh.targetX = 150;     // the left end of upstream's walking range
    beh.until = now + 15000;
  } else {
    return false;
  }
  gBehFork = true;
  return true;
}

// elige el siguiente capricho del bicho cuando esta contento
void behNext() {
  uint32_t now = millis();
  beh.t0 = now;
  if (forkBehStart(now)) return;   // ANDROID FORK: false on the board
  int r = random(100);
  if (r < 35 && (pmd.has(PMD_WALKL) || pmd.has(PMD_WALKR))) {
    beh.mode = 1;  // paseo
    beh.targetX = 150 + random(176);
    beh.until = deadlineIn(15000);
  } else if (r < 60) {
    // gesto aleatorio entre los disponibles
    // (Hop fuera: salta demasiado alto; Sit fuera: mira hacia atras)
    static const uint8_t flair[] = { PMD_POSE, PMD_NOD, PMD_BREATH };
    uint8_t pick[3], n = 0;
    for (uint8_t f : flair)
      if (pmd.has(f)) pick[n++] = f;
    if (n) {
      beh.mode = 2;
      beh.act = pick[random(n)];
      beh.until = deadlineIn(pmdActTotalMs(pmd.acts[beh.act]));
      return;
    }
    beh.mode = 0;
    beh.until = deadlineIn(2000 + random(3000));
  } else {
    beh.mode = 0;  // mirar al frente
    beh.until = deadlineIn(2000 + random(3000));
  }
}

void drawPetPMD() {
  uint32_t now = millis();

  if (pet.evolving()) {
    drawEvolveFX(now);
    return;
  }
  if (evoPmd.loaded) evoPmd.unload();  // termino la evolucion: libera la forma anterior

  PetMood m = pet.mood();
  uint8_t act;
  bool loop = true;
  if (m == MOOD_SLEEPING && pmd.has(PMD_SLEEP)) {
    act = PMD_SLEEP;
    beh.mode = 0;
  } else if (m == MOOD_EATING && pmd.has(PMD_EAT)) {
    act = PMD_EAT;
    beh.t0 = 0;
  } else if (m == MOOD_SAD && pmd.has(PMD_HURT)) {
    act = PMD_HURT;
  } else if (pet.musicOn) {
    // dancing to the jukebox: hops in place on the beat
    act = pmd.has(PMD_HOP) ? PMD_HOP : pmd.has(PMD_NOD) ? PMD_NOD : PMD_IDLE;
    int bob = (int)(fabsf(sinf(now * 3.14159f / JUKE_BEAT_MS)) * 10);
    drawPmdAct(act, (int)beh.x, PET_GROUND - bob, now, true, false, 5);
    drawMusicNotes(now);
    if (pet.showHeart()) drawMap(SPR_HEART, 32, (int)beh.x + 50, PET_GROUND - 190, 2, false);
    return;
  } else {
    // contento: el planificador decide (idle / paseo / gesto)
    // ANDROID FORK: it stands still while it is scrubbed (fork.h section 17)
    if (forkScrubActive() || forkRitualActive()) { beh.mode = 0; beh.until = deadlineIn(500); }
    if (!deadlinePending(beh.until)) behNext();
    if (beh.mode == 1) {
      float d = beh.targetX - beh.x;
      if (fabsf(d) < 4) {
        behNext();
        act = PMD_IDLE;
      } else {
        // 3 px a frame on the board; on the phone the same speed per ms, so
        // drawing at 60 fps does not make it walk six times as fast
        beh.x += (d > 0 ? 1.0f : -1.0f) * uiWalkStep(now);
        act = (d > 0) ? PMD_WALKR : PMD_WALKL;
      }
    } else {
      act = (beh.mode >= 2) ? beh.act : PMD_IDLE;
      loop = beh.mode == 3;   // ANDROID FORK: a nap loops (fork.h section 10); never 3 on the board
    }
    if (!pmd.has(act)) act = PMD_IDLE;
  }

  // ANDROID FORK: a gesture's reaction (fork.h section 9) moves it and may
  // borrow an action. forkReact() is FORK_REACT_NONE on the board, so all of
  // this is 0 and `act` is untouched there.
  const uint8_t fr = forkReact(now);
  bool borrowed = false;   // a borrowed action plays from its own start
  if (fr == FORK_REACT_HOP && pmd.has(PMD_HOP)) { act = PMD_HOP; borrowed = loop = true; }
  else if ((fr == FORK_REACT_DIZZY || fr == FORK_REACT_ANNOYED) && pmd.has(PMD_HURT)) { act = PMD_HURT; borrowed = loop = true; }
  const int fdx = forkReactDx(now), fdy = forkReactDy(now);

  forkHeadClear();   // ANDROID FORK: the accessory follows THIS frame's head (section 14)
  if (borrowed || (gBehFork && beh.mode >= 2 && act == beh.act)) {
    // ANDROID FORK: a borrowed action, or one the planner chose, keeps the idle frame's scale. Its frame is
    // taller (a hop's canvas holds the jump), and capping it to the usual box
    // shrank the creature for the length of the hop on the S24. There is sky
    // above it to spare.
    drawPmdActFit(pmd, act, (int)beh.x + fdx, PET_GROUND - fdy,
                  borrowed ? forkReactAge(now) : now - beh.t0, borrowed || loop, false,
                  gPetBoost ? 7 : 5, gPetBoost ? 230 : 170, 0x7FFF);
  } else {
    drawPmdAct(act, (int)beh.x + fdx, PET_GROUND - fdy, now - beh.t0,
               loop || act == PMD_IDLE, false, 5);
  }

  drawForkAcc(forkAccWorn(pet));   // ANDROID FORK: NONE on the board
  if (pet.showHeart()) drawMap(SPR_HEART, 32, (int)beh.x + 50, PET_GROUND - 190, 2, false);
  drawForkReact((int)beh.x + fdx, uiPetTopY() - fdy, now);   // ANDROID FORK: nothing on the board
  drawForkSay((int)beh.x + fdx, uiPetTopY() - fdy, now);     // ANDROID FORK: nothing on the board
}

// ANDROID FORK: a speech bubble above the creature's head (fork.h section 10),
// its tail pointing down at it. forkSaying() is null on the board.
void drawForkSay(int cx, int topY, uint32_t now) {
  const char *t = forkSaying(now);
  if (!t) return;
  const int n = (int)strlen(t), w = n * 12 + 24, h = 34;
  int x = cx - w / 2;
  if (x < 8) x = 8;
  if (x + w > 466 - 8) x = 466 - 8 - w;
  int y = topY - h - 22;
  if (y < 8) y = 8;
  const int tx = cx < x + 20 ? x + 20 : cx > x + w - 20 ? x + w - 20 : cx;
  uiBoxDraw(x, y, w, h, 12, UI_WHITE);
  gfx->fillTriangle(tx - 8, y + h - 1, tx + 8, y + h - 1, tx, y + h + 12, UI_WHITE);
  gfx->drawLine(tx - 8, y + h - 1, tx, y + h + 12, UI_INK);
  gfx->drawLine(tx + 8, y + h - 1, tx, y + h + 12, UI_INK);
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(x + 12, y + 10);
  gfx->print(t);
}

// ANDROID FORK: where the creature's head is, for a tap's head-or-belly and the
// reaction marks (fork.h section 9). Its idle frame's first opaque row, at the
// scale drawPmdActM() gives it, anchored by the feet as drawPmdActFit() does --
// not the frame's own top, which carries padding (on the S24 that put the marks
// a third of a creature above its head). With no PMD sprite, the flash
// sprite's box around PET_CY.
int uiPetTopY() {
  const PmdAct &a = pmd.acts[PMD_IDLE];
  if (!pmd.loaded || !a.h || !a.frames || !a.data) return PET_CY - 64;
  static int16_t cachedDex = -1;
  static uint8_t firstRow = 0;
  if (cachedDex != pmd.dex) {
    cachedDex = pmd.dex;
    firstRow = 0;
    while (firstRow < a.h) {
      const uint8_t *row = a.data + (uint32_t)firstRow * a.w;
      int c = 0;
      while (c < a.w && row[c] == 0xFF) c++;
      if (c < a.w) break;
      firstRow++;
    }
  }
  const uint8_t s = petIdleScale();
  const int base = a.base ? a.base : a.h;
  return PET_GROUND - (base - firstRow) * s;
}
int uiPetMidY() { return (uiPetTopY() + PET_GROUND) / 2; }

// ANDROID FORK: the marks a reaction draws above the creature's head: stars
// circling while dizzy, a vein while annoyed, notes for a stroke or a tickle, a
// spark for a poke. Returns before drawing a pixel on the board.
void drawForkReact(int cx, int topY, uint32_t now) {
  const uint8_t r = forkReact(now);
  if (r == FORK_REACT_NONE || r == FORK_REACT_HOP) return;
  const uint32_t t = forkReactAge(now);
  const int hy = topY + 10;
  if (r == FORK_REACT_DIZZY) {
    for (int k = 0; k < 3; k++) {
      const float a = (float)t * 0.008f + k * 2.094f;
      const int sx = cx + (int)(46 * cosf(a)), sy = hy + (int)(12 * sinf(a));
      const uint16_t c = C565(0xff, 0xd8, 0x40);
      gfx->fillRect(sx - 2, sy - 7, 4, 14, c);
      gfx->fillRect(sx - 7, sy - 2, 14, 4, c);
    }
  } else if (r == FORK_REACT_ANNOYED) {
    // the anger mark: four corners whose points meet near the middle
    const int x = cx + 44, y = hy - 6, g = 4, arm = 14, w = 5;
    const uint16_t c = C565(0xe0, 0x30, 0x30);
    for (int k = 0; k < 4; k++) {
      const int sx = (k & 1) ? 1 : -1, sy = (k & 2) ? 1 : -1;
      const int px = x + sx * g, py = y + sy * g;   // the corner
      gfx->fillRect(sx > 0 ? px : px - arm, sy > 0 ? py : py - w, arm, w, c);
      gfx->fillRect(sx > 0 ? px : px - w, sy > 0 ? py : py - arm, w, arm, c);
    }
  } else if (r == FORK_REACT_STROKE || r == FORK_REACT_TICKLE) {
    const int n = r == FORK_REACT_TICKLE ? 3 : 2;
    for (int k = 0; k < n; k++) {   // notes drifting up
      const int x = cx - 40 + k * 40, y = hy - (int)((t / 30 + k * 17) % 50);
      gfx->fillCircle(x, y, 6, inkColor());
      gfx->fillRect(x + 4, y - 22, 3, 22, inkColor());
      gfx->fillRect(x + 4, y - 22, 10, 3, inkColor());
    }
  } else if (t < 700) {   // a poke: a spark where it was touched
    const int y = r == FORK_REACT_HEAD ? hy - 6 : (hy + PET_GROUND) / 2;
    const int x = cx + 56, len = 8 + (int)(t / 60);
    const uint16_t c = C565(0xff, 0xff, 0xff);
    gfx->drawLine(x - len, y, x + len, y, c);
    gfx->drawLine(x, y - len, x, y + len, c);
    gfx->drawLine(x - len / 2, y - len / 2, x + len / 2, y + len / 2, c);
    gfx->drawLine(x - len / 2, y + len / 2, x + len / 2, y - len / 2, c);
  }
}

static void drawQuaver(int x, int y, uint16_t col) {
  gfx->fillCircle(x, y, 5, col);
  gfx->fillRect(x + 3, y - 18, 3, 18, col);
  gfx->fillTriangle(x + 6, y - 18, x + 6, y - 9, x + 13, y - 11, col);
}
void drawMusicNotes(uint32_t now) {
  for (int k = 0; k < 3; k++) {
    float p = ((now + k * 600) % 1800) / 1800.0f;
    if (p > 0.9f) continue;
    int side = (k & 1) ? -1 : 1;
    int x = (int)beh.x + side * (46 + (int)(p * 24)) + (int)(sinf(p * 9.0f) * 5);
    int y = PET_GROUND - 115 - (int)(p * 75);
    drawQuaver(x, y, inkColor());
  }
}

// sprite animado desde la SD: zoom entero por pixel, frames a su ritmo
void drawPetSD() {
  int s = mon.scale;
  int w = mon.w * s, h = mon.h * s;
  int x = CX - w / 2;
  int y = PET_CY - h / 2;

  bool sil = false;
  if (pet.evolving()) {
    sil = (millis() / 300) % 2;
  } else if (pet.mood() == MOOD_HAPPY && (millis() / 500) % 2) {
    y -= 6;  // saltito
  }

  uint16_t fm = mon.frameMs ? mon.frameMs : 100;
  uint16_t fi = pet.sleeping ? 0 : (millis() / fm) % mon.frames;
  const uint8_t *fr = mon.data + (uint32_t)fi * mon.w * mon.h;
  for (int r = 0; r < mon.h; r++) {
    const uint8_t *row = fr + r * mon.w;
    forRuns(mon.w, [&](int c) { return indexedKey(row[c], sil); },
            [&](int c0, int len, int k) { gfx->fillRect(x + c0 * s, y + r * s, len * s, s, sil ? INK_K : mon.pal[k]); });
  }

  // emotes en vez de expresiones (los sprites importados no tienen anclas)
  if (pet.showHeart()) drawMap(SPR_HEART, 32, x + w - 30, y - 50, 2, false);
}

// ojo cerrado: borra el ojo 3x4 y dibuja el parpado
void overlayEye(const Species &sp, int x, int y, int s, int col) {
  gfx->fillRect(x + col * s, y + sp.eyeRow * s, 3 * s, 4 * s, sp.bodyColor);
  gfx->fillRect(x + col * s, y + (sp.eyeRow + 2) * s, 3 * s, s, INK_K);
}

// borra la sonrisa base y pinta boca abierta (comer) o ceno (triste)
void overlayMouth(const Species &sp, int x, int y, int s, bool open) {
  int mc = sp.mouthCol, mr = sp.mouthRow;
  gfx->fillRect(x + (mc - 3) * s, y + mr * s, 7 * s, 2 * s, sp.bodyColor);
  if (open) {
    gfx->fillRect(x + (mc - 2) * s, y + mr * s, 5 * s, 2 * s, INK_K);
  } else {
    gfx->fillRect(x + (mc - 2) * s, y + mr * s, 5 * s, s, INK_K);
    gfx->fillRect(x + (mc - 3) * s, y + (mr + 1) * s, s, s, INK_K);
    gfx->fillRect(x + (mc + 3) * s, y + (mr + 1) * s, s, s, INK_K);
  }
}

void drawPoops() {
  for (int i = 0; i < pet.poops; i++) {
    drawMap(SPR_POOP, 32, 36 + i * 46, 244, 2, false);
  }
  drawSickMark();
}

// ANDROID FORK: a sick creature wears a pulsing bubble with a medical cross,
// on the right where the poops are on the left. Nothing on the board: forkSick()
// is false there, so this returns before drawing a pixel.
void drawSickMark() {
  if (!forkSick(pet)) return;
  const int x = 466 - 36 - 32, y = 244 + 32;
  const int r = 26 + (int)((millis() / 300) % 2) * 3;
  gfx->fillCircle(x, y, r, 0x9A7F);          // a sickly violet
  gfx->drawCircle(x, y, r, UI_INK);
  gfx->fillRect(x - 5, y - 16, 10, 32, UI_WHITE);
  gfx->fillRect(x - 16, y - 5, 32, 10, UI_WHITE);
}

// The four care stats, on the panel's RIM.
//
// They were 2x2 bars across y 318..361 -- four 100 px tracks laid over the
// widest part of the circle, which is the one place a round panel has room to
// spare, while the home row below them had to make do with 60 px icons. An arc
// lives where no rectangular layout can put anything at all.
//
// Colour still means SEVERITY, exactly as the bars did; the label says which
// stat it is. The gap at 12 o'clock is for the name, and the arcs stop short of
// +-102 degrees so the ends stay clear of the poop row on the left.
#define CARE_R 216        // the track's radius
#define CARE_W 12         // and its thickness
#define CARE_LBL_R 190    // labels hug the track rather than floating mid-field
static const int16_t CARE_ARC[4][2] = {
  { -108, -82 }, { -78, -52 }, { 52, 78 }, { 82, 108 },
};
// One hue each. Four arcs in the same colour are four arcs you have to read the
// labels of; and the severity colours they used to share were 1.64:1 against
// their own groove, so the filled part barely differed from the empty part.
static const uint16_t CARE_COL[4] = {
  UI_CARE_FOOD, UI_CARE_JOY, UI_CARE_ENE, UI_CARE_HYG,
};
#define CARE_LOW 25       // below this the LABEL carries the warning

int uiCareArcTop(int i) {
  if (i < 0 || i >= 4) return -1;
  int top = 466;
  for (int a = CARE_ARC[i][0]; a <= CARE_ARC[i][1]; a++) {
    float rad = ((float)a - 90.0f) * 0.01745329f;
    int y = CY + (int)(sinf(rad) * CARE_R) - CARE_W / 2;
    if (y < top) top = y;
  }
  return top;
}

int uiHeaderNameBottom() { return HEADER_NAME_Y + HEADER_NAME_H; }

static void drawCareArc(int i, const char *label, uint8_t val) {
  int a0 = CARE_ARC[i][0], a1 = CARE_ARC[i][1];
  uiArc(CX, CY, CARE_R, a0, a1, CARE_W, UI_TRACK);
  if (val) {
    int span = (a1 - a0) * (int)val / 100;
    int fa0 = (i < 2) ? a0 : (a1 - span);
    int fa1 = (i < 2) ? (a0 + span) : a1;
    uiArc(CX, CY, CARE_R, fa0, fa1, CARE_W, CARE_COL[i]);
  }
  float mid = ((float)(a0 + a1) / 2.0f - 90.0f) * 0.01745329f;
  int ly = CY + (int)(sinf(mid) * CARE_LBL_R);
  const int innerR = CARE_R - CARE_W / 2;
  int dy0 = abs((ly - 9) - CY), dy1 = abs((ly + 9) - CY);
  int maxDy = dy0 > dy1 ? dy0 : dy1;
  int dxIn = (maxDy < innerR) ? (int)sqrtf((float)(innerR * innerR - maxDy * maxDy)) : 0;
  size_t len = strlen(label);
  int monoW = (int)len * 12;
  int propW = UiCanvas::measureUi(UIF_SMALL, (const uint8_t *)label, len);
  int pad = (monoW - propW) / 2;
  const int gap = 12;
  int visualLeft = (i < 2) ? (CX - dxIn + gap) : (CX + dxIn - gap - propW);
  gfx->setTextColor(val < CARE_LOW ? UI_BAR_BAD : inkColor());
  gfx->setTextSize(2);
  gfx->setCursor(visualLeft - pad, ly - 8);
  gfx->print(label);
}

void drawBars() {
  drawCareArc(0, T(S_BAR_FOOD), pet.fullness);
  drawCareArc(1, T(S_BAR_JOY), pet.joy);
  drawCareArc(2, T(S_BAR_ENE), pet.energy);
  drawCareArc(3, T(S_BAR_HYG), pet.hygiene);
}

void drawButtons() {
  // Soft pastel tile per icon (indexed by BTN_*), a darker ring of the same hue
  // and a drop shadow, so the row reads as raised buttons (from crenberries428/TamaPoke, MIT).
  const uint16_t tint[BTN_COUNT]   = { C565(255, 230, 224), C565(255, 244, 204),
                                       C565(220, 238, 255), C565(226, 232, 248) };
  const uint16_t accent[BTN_COUNT] = { C565(232, 110, 96), C565(232, 180, 60),
                                       C565(90, 160, 220), C565(110, 128, 190) };
  for (int i = 0; i < BTN_COUNT; i++) {
    bool off = uiButtonDisabled(i);   // durmiendo solo funciona LUZ
    int cx, cy, half;
    uiButtonAt(i, &cx, &cy, &half);
    const int is = 3;
    int bx = cx - half, by = cy - half;
    // ANDROID FORK: out on an expedition the icons stay, greyed, so the row does
    // not read as broken (asleep, upstream's empty outlines say "night").
    const bool away = forkAway(pet);
    if (uiPetTall()) { drawButtonPhone(i, off, away, cx, cy, half, is); continue; }   // ANDROID FORK
    const int bs = 2 * half;
    if (!pet.sleeping) {
      gfx->fillRoundRect(bx + 1, by + 4, bs, bs, 16, gNight ? C565(8, 10, 20) : C565(150, 144, 128));
      gfx->fillRoundRect(bx, by, bs, bs, 16, away ? UI_TRACK : tint[i]);
      gfx->fillRoundRect(bx + 4, by + 3, bs - 8, bs / 2 - 4, 12, UI_WHITE);   // gloss
      gfx->drawRoundRect(bx + 1, by + 1, bs - 2, bs - 2, 15, accent[i]);
    }
    gfx->drawRoundRect(bx, by, bs, bs, 16, inkColor());
    if (!off) drawMap(buttons[i].icon, 16, cx - 8 * is, cy - 8 * is, is, false);
    else if (away) drawMap(buttons[i].icon, 16, cx - 8 * is, cy - 8 * is, is, true);
  }
}

// ANDROID FORK: a home button on the phone (polish Tier 2). Pressed, it sinks
// into a darker well; asleep it keeps its icon, faded towards the panel with a
// "Zz" in the corner, rather than the board's empty outline, which read as
// broken; tapped while it cannot act, it shakes (uiButtonDenied()).
static void drawMapFaded(const char *const *map, int n, int x, int y, int s, uint16_t bg) {
  for (int r = 0; r < n; r++)
    for (int c = 0; c < n; c++) {
      const char ch = map[r][c];
      if (ch == '.') continue;
      gfx->fillRect(x + c * s, y + r * s, s, s, lerp565(spriteColor(ch), bg, 3, 5));
    }
}
void drawButtonPhone(int i, bool off, bool away, int cx, int cy, int half, int is) {
  cx += uiButtonShakeDx(i);
  int16_t px, py;
  bool pressed = false;
  if (!off && uiPressAt(&px, &py)) {
    const int hr = uiButtonHitR(), dx = px - cx, dy = py - cy;
    pressed = dx * dx + dy * dy <= hr * hr;
  }
  const int in = pressed ? 3 : 0, bx = cx - half + in, by = cy - half + in, sz = 2 * (half - in);
  const int ix = cx - 8 * is, iy = cy - 8 * is + in;
  const uint16_t panelBg = gNight ? UI_BG_NIGHT : (forkFeatures() ? UI_WHITE : UI_BG_DAY);
  if (away) {
    gfx->fillRoundRect(bx, by, sz, sz, 16, UI_TRACK);
    gfx->drawRoundRect(bx, by, sz, sz, 16, inkColor());
    drawMap(buttons[i].icon, 16, ix, iy, is, true);
  } else if (off) {   // asleep: the light alone still works
    gfx->drawRoundRect(bx, by, sz, sz, 16, lerp565(inkColor(), panelBg, 1, 2));
    drawMapFaded(buttons[i].icon, 16, ix, iy, is, panelBg);
    gfx->setTextColor(lerp565(inkColor(), panelBg, 1, 3));
    gfx->setTextSize(2);
    gfx->setCursor(bx + sz - 30, by + 8);
    gfx->print("Zz");
  } else if (forkFeatures()) {
    // ANDROID FORK (2026-12 redesign): a raised, tinted tile that drops onto its
    // shadow when pressed, and a "!" on the one that answers the most urgent need.
    static const uint16_t TINT[BTN_COUNT] = { C565(255, 236, 222), C565(222, 244, 238),
                                              C565(224, 235, 252), C565(236, 233, 252) };
    const int x0 = cx - half, y0 = cy - half, s0 = 2 * half;
    uiChunkyBox(x0, y0, s0, s0, 20, pressed ? lerp565(TINT[i], UI_INK, 1, 6) : TINT[i], pressed);
    const int dy = pressed ? UI_CHUNK_SHADOW - 1 : 0;
    drawMap(buttons[i].icon, 16, cx - 8 * is, cy - 8 * is + dy, is, false);
    if (uiButtonNudge() == i) {
      const int nx = x0 + s0 - 6, ny = y0 + 6 + dy;
      gfx->fillCircle(nx, ny, 15, UI_WHITE);
      gfx->fillCircle(nx, ny, 12, UI_BAR_BAD);
      gfx->setTextColor(UI_WHITE);
      gfx->setTextSize(2);
      gfx->setCursor(nx - 5, ny - 7);
      gfx->print("!");
    }
  } else {
    gfx->fillRoundRect(bx, by, sz, sz, 16, pressed ? UI_TRACK : UI_WHITE);
    gfx->drawRoundRect(bx, by, sz, sz, 16, inkColor());
    drawMap(buttons[i].icon, 16, ix, iy, is, false);
  }
}

// ANDROID FORK (2026-12 redesign): which home button the "!" sits on -- the one
// that answers the lowest of the needs a button can fix (food, rest, a bath),
// once that need is under the level evolution asks for. -1: none. Joy has no
// button of its own (play and petting raise it), so it never takes the mark.
#define UI_NUDGE_BELOW 40
int uiButtonNudge() {
  if (pet.isEgg() || pet.sleeping || forkAway(pet)) return -1;
  const int btn[3] = { BTN_FOOD, BTN_LIGHT, BTN_BATH };
  const uint8_t val[3] = { pet.fullness, pet.energy, pet.hygiene };
  int best = -1;
  for (int k = 0; k < 3; k++)
    if (val[k] < UI_NUDGE_BELOW && (best < 0 || val[k] < val[best])) best = k;
  return best < 0 ? -1 : btn[best];
}

// The four care stats as labelled horizontal bars, for the full-height layout:
// a rectangle has no rim to wrap them round, and a bar with its name over it
// reads at a glance. Same hues and the same low-value warning as the arcs.
void drawBarsTall(int top) {
  static const StrId LBL[4] = { S_BAR_FOOD, S_BAR_JOY, S_BAR_ENE, S_BAR_HYG };
  const uint8_t val[4] = { pet.fullness, pet.joy, pet.energy, pet.hygiene };
  float shown[4];
  uiCareEase(val, shown);   // ANDROID FORK: a bar slides to a new value
  const int margin = 24, gap = 22;
  const int w = (466 - 2 * margin - gap) / 2;
  for (int i = 0; i < 4; i++) {
    int x = margin + (i % 2) * (w + gap);
    int y = top + (i / 2) * (PT_BAR_ROW + PT_BAR_GAP);
    if (forkFeatures()) {
      // ANDROID FORK (2026-12 redesign): a colour key, the name, and an
      // outlined bar under it.
      gfx->fillRoundRect(x, y + 2, 12, 12, 3, CARE_COL[i]);
      gfx->setTextColor(val[i] < CARE_LOW ? UI_BAR_BAD : inkColor());
      gfx->setTextSize(2);
      const char *lb = T(LBL[i]);
      const int pad = ((int)strlen(lb) * 12 - UiCanvas::measureUi(UIF_SMALL, (const uint8_t *)lb, strlen(lb))) / 2;
      gfx->setCursor(x + 20 - pad, y);
      gfx->print(lb);
      uiChunkyBar(x, y + PT_BAR_ROW - PT_BAR_H - 4, w, PT_BAR_H + 4, shown[i], CARE_COL[i]);
      continue;
    }
    gfx->setTextColor(val[i] < CARE_LOW ? UI_BAR_BAD : inkColor());
    gfx->setTextSize(2);
    gfx->setCursor(x, y);
    gfx->print(T(LBL[i]));
    int by = y + PT_BAR_ROW - PT_BAR_H;
    gfx->fillRoundRect(x, by, w, PT_BAR_H, PT_BAR_H / 2, UI_TRACK);
    int fw = (int)(w * shown[i] / 100.0f + 0.5f);
    if (fw > 0) gfx->fillRoundRect(x, by, fw < PT_BAR_H ? PT_BAR_H : fw, PT_BAR_H, PT_BAR_H / 2, CARE_COL[i]);
  }
}

// The food, held in front of the creature and eaten in EAT_BITES bites. Each
// bite takes a round chunk out of the icon, the food jolts and a few crumbs
// fly; the last bite takes what is left. Progress comes from the pet's own
// eat timer, so the animation can never outlive or undershoot the eating mood.
// (From crenberries428/TamaPoke, MIT.)
#define EAT_BITES 4
void drawEatFood() {
  if (!pet.eating()) return;
  static const char *const *const ICONS[4] = { SPR_ICON_FOOD, SPR_ICON_BERRY_B,
                                               SPR_ICON_BERRY_G, SPR_ICON_CANDY };
  const char *const *ic = ICONS[eatItem < 4 ? eatItem : 0];
  uint32_t el = EAT_ANIM_MS - pet.eatLeftMs();
  // bite k lands at BITE_AT[k] ms and the food jolts for 160 ms after it
  static const uint16_t BITE_AT[EAT_BITES] = { 350, 900, 1450, 2000 };
  // chunk taken by each bite: centre and radius, in icon pixels
  static const int8_t BITE_X[EAT_BITES] = { 13, 3, 12, 8 };
  static const int8_t BITE_Y[EAT_BITES] = { 5, 7, 12, 8 };
  static const uint8_t BITE_R[EAT_BITES] = { 5, 5, 6, 10 };
  uint8_t bites = 0;
  int jolt = 0;
  for (uint8_t k = 0; k < EAT_BITES; k++) {
    if (el >= BITE_AT[k]) {
      bites = k + 1;
      uint32_t since = el - BITE_AT[k];
      if (since < 160) jolt = (since < 80) ? 3 : 1;
    }
  }
  if (bites >= EAT_BITES) return;   // the last bite finished it
  int cx = pmd.loaded ? (int)beh.x : CX;
  const int S = 4, x0 = cx - 8 * S, y0 = PET_GROUND - 88 + jolt;
  for (int r = 0; r < 16; r++)
    for (int c = 0; c < 16; c++) {
      char ch = ic[r][c];
      if (ch == '.') continue;
      bool gone = false;
      for (uint8_t k = 0; k < bites && !gone; k++) {
        int dx = c - BITE_X[k], dy = r - BITE_Y[k];
        gone = dx * dx + dy * dy <= BITE_R[k] * BITE_R[k];
      }
      if (!gone) gfx->fillRect(x0 + c * S, y0 + r * S, S, S, spriteColor(ch));
    }
  // crumbs: a short spray from the bite that just landed
  for (uint8_t k = 0; k < bites; k++) {
    uint32_t since = el - BITE_AT[k];
    if (since >= 380) continue;
    int bx = x0 + BITE_X[k] * S, by = y0 + BITE_Y[k] * S;
    for (int i = 0; i < 3; i++) {
      int dx = (i - 1) * (6 + (int)(since / 14)) + (BITE_X[k] > 8 ? 6 : -6);
      int dy = -4 + (int)(since * since / 3600) - i * 3;
      gfx->fillRect(bx + dx, by + dy, 3, 3, spriteColor(ic[8][8] == '.' ? 'w' : ic[8][8]));
    }
  }
}

const char *eggMsg() {
  switch (pet.eggCracks()) {
    case 0: return T(S_EGG_TOUCH);
    case 1: return T(S_EGG_MOVES);
    default: return T(S_EGG_ALMOST);
  }
}

const char *statusMsg() {
  if (pet.evolving()) return T(S_EVOLVING);
  if (forkAway(pet)) return FT(FS_EXP_AWAY);   // ANDROID FORK: false on the board
  if (forkScrubActive()) return FT(FS_SCRUB_SAY);   // ANDROID FORK: never on the board
  if (forkRitualActive()) return forkRitualSay(forkRitual().type);   // ANDROID FORK: nor this
  if (bathUntil) return "Splish splash!";  // onomatopeya universal
  if (pet.sleeping) return "Zzz...";
  if (pet.eating()) return T(S_EATING);
  if (pet.tuneToast()) {
    static char tuneBuf[40];
    snprintf(tuneBuf, sizeof(tuneBuf), T(S_NEW_TUNE_FMT), tuneName(pet.tuneToastId));
    return tuneBuf;
  }
  if (gStepCounterEnabled && pet.stepToast()) {
    static char stepBuf[40];
    if (pet.stepToastItem != ITEM_NONE && deadlineLeft(pet.stepToastUntil) <= 3000)
      snprintf(stepBuf, sizeof(stepBuf), T(S_FOUND_ITEM), itemEntry(pet.stepToastItem).name);
    else
      snprintf(stepBuf, sizeof(stepBuf), T(S_STEP_GOAL_FMT), pet.stepToastSteps);
    return stepBuf;
  }
  if (pet.showHeart()) return T(S_LIKES);
  if (forkSick(pet)) return FT(FS_FEELS_SICK);   // ANDROID FORK: false on the board
  if (pet.fullness < 25) return T(S_HUNGRY);
  if (pet.hygiene < 25) return T(S_NEEDS_BATH);
  if (pet.energy < 25) return T(S_EXHAUSTED);
  if (pet.joy < 25) return T(S_SAD);
  if (pet.weight > 60) return T(S_CHUBBY);
  if (pet.shiny && pet.realAgeMin < 15) return T(S_IS_SHINY);   // its first 15 real minutes
  return T(S_HAPPY);
}

// dibuja un mapa de n x n pixeles escalado; silhouette=true lo pinta en tinta
// An 8bpp indexed avatar, same shape as the badge art: 0xFF is transparent.
void drawAvatar(uint8_t which, int x, int y, int s) {
  const AvatarArt &a = AVATARS[which % AVATAR_COUNT];
  for (int r = 0; r < AVATAR_PX; r++) {
    const uint8_t *row = a.idx + r * AVATAR_PX;
    forRuns(AVATAR_PX, [&](int c) { return indexedKey(row[c], false); },
            [&](int c0, int len, int k) { gfx->fillRect(x + c0 * s, y + r * s, len * s, s, a.pal[k]); });
  }
}

void drawMap(const char *const *map, int n, int x, int y, int s, bool silhouette) {
  for (int r = 0; r < n; r++) {
    const char *row = map[r];
    forRuns(n, [&](int c) { return charKey(row[c], silhouette); },
            [&](int c0, int len, int k) { gfx->fillRect(x + c0 * s, y + r * s, len * s, s, silhouette ? INK_K : spriteColor((char)k)); });
  }
}

// ---------- smooth scrolling, on a rectangle ----------
//
// A phone's list follows the finger and coasts when let go; flipping a whole
// view per swipe read as "scrolling does not work". The paged screens already
// know how to draw any VIEW, so this does not lay each one out again as one
// long column. A list scrolls inside a BAND -- its rows, between the fixed
// title above and the page number, buttons and dots below -- and the views
// stack in that band end to end. Resting partway, the frame is view v moved up
// by `frac` with the top of view v+1 under it: render the two and splice the
// band (uiScrollRender). A tap there goes to whichever view is under the
// finger, at that view's own coordinates (uiScrollTap), so every screen's tap
// handler is untouched.
//
// The page variables keep their meaning: they hold the view at the TOP of the
// band. Anything else that moves the page (onRim, opening a screen at page 0)
// simply resets the scroll, because scrollSync() sees the view or the screen
// change under it.
//
// None of it runs on the round board: scrollBand() is false there.
#define SCROLL_SLOP 12          // px a finger moves before a press becomes a scroll
#define SCROLL_TAU_MS 325.0f    // a fling's velocity decays by 1/e this often
#define SCROLL_STOP 0.02f       // px/ms: slower than this, it has stopped

struct ScrollState {
  float frac = 0;               // px of view `view` scrolled off the top of the band
  float vel = 0;                // px/ms of fling, positive scrolls forward
  uint8_t scr = 0xFF, view = 0; // what frac belongs to
  bool candidate = false;       // this press may become a scroll
  bool engaged = false;         // it has: taps and swipes are off
  int16_t y0 = 0, x0 = 0;       // where the press started
  int16_t grabY = 0;            // where the finger was when the scroll engaged
  float grabPos = 0;            // and the position then
  int16_t yPrev = 0;            // the last sample, for the release velocity
  uint32_t tPrev = 0, tStep = 0;
};
static ScrollState gScroll;
// True while uiScrollRender() borrows the page variable to draw the next view.
// Everything that reads the scroll during those renders (the scroll bar, via
// uiScrollFrac) would otherwise see the page move under it and reset it.
static bool gScrollComposing = false;

// The band that scrolls, in canvas rows, for the screen that is up. Its height
// is a whole number of row pitches, so views laid end to end keep the pitch
// across the seam. False when nothing scrolls: the board, a square screen, or
// one view.
static bool scrollBand(int *top, int *bot) {
  if (uiStackColumn()) return uiStackBand(top, bot);   // by the pixel, see uiStackColumn()
  if (gPanelRound || !uiTall() || uiRimPages() < 2) return false;
  int t = 0, h = 0;
  const uint8_t mode = rpickModeNow();
  if (mode != 0xFF) {
    const TallList R = rpickTallLayout(mode).rows;
    t = R.top; h = R.rows * R.pitch;
  } else {
    switch (uiCurrentScreen()) {
      case SCR_GYM:      { const TallList R = gymTall().rows;      t = R.top; h = R.rows * R.pitch; break; }
      case SCR_BAGSCR:   { const TallList R = bagTall().rows;      t = R.top; h = R.rows * R.pitch; break; }
      case SCR_MOVEPICK: { const TallList R = movePickTall().rows; t = R.top; h = R.rows * R.pitch; break; }
      case SCR_GALLERY:  { const GalLayout L = galLayout(); t = L.y; h = L.rows * L.cell; break; }
      case SCR_BOX:      { const PartyTallLayout L = partyTall(true); t = L.gridTop; h = L.rows * (L.cellH + L.gapY); break; }
      case SCR_PICK:     { const PickTallLayout L = pickTall(); t = L.gridTop; h = L.rows * (L.cellH + L.gapY); break; }
      default: return false;
    }
  }
  if (h <= 0) return false;
  *top = t;
  *bot = t + h;
  return true;
}

// frac belongs to one screen at one view. If either moved by other means, the
// list is back at the top of its view.
static void scrollSync() {
  if (gScrollComposing) return;
  if (uiStackColumn()) {   // the column keeps its own position (uiStackSync())
    const uint8_t scr = uiCurrentScreen();
    if (scr != gScroll.scr) {
      gScroll.scr = scr; gScroll.view = 0xFF;
      gScroll.vel = 0;
      gScroll.engaged = gScroll.candidate = false;
    }
    gScroll.frac = 0;   // never spliced: renderStackColumn() draws any position
    return;
  }
  const uint8_t scr = uiCurrentScreen(), v = uiRimPage();
  if (scr != gScroll.scr || v != gScroll.view) {
    gScroll.scr = scr; gScroll.view = v;
    gScroll.frac = 0; gScroll.vel = 0;
    gScroll.engaged = gScroll.candidate = false;
  }
}

static float scrollPos(int bandH) {
  if (uiStackColumn()) return uiStackScrollPos();
  return gScroll.view * (float)bandH + gScroll.frac;
}

// Move to `pos` px down the whole stacked list, clamped to its ends. False if
// it hit an end, which is what stops a fling.
static bool scrollSetPos(float pos, int bandH) {
  if (uiStackColumn()) {   // false at either end, which stops a fling
    uiStackScrollSet(pos);
    return uiStackScrollPos() == pos;
  }
  const int n = uiRimPages();
  const float maxPos = (float)(n - 1) * bandH;
  bool inside = true;
  if (pos <= 0) { pos = 0; inside = false; }
  if (pos >= maxPos) { pos = maxPos; inside = false; }
  int v = (int)(pos / bandH);
  if (v > n - 1) v = n - 1;
  float f = pos - (float)v * bandH;
  if (v == n - 1) f = 0;
  if (v != gScroll.view) uiRimSetView(v);
  gScroll.view = (uint8_t)uiRimPage();
  gScroll.frac = f;
  if (uiCurrentScreen() == SCR_GALLERY) galleryDirty = true;
  return inside;
}

bool uiScrollBandRect(int *top, int *bot) { return scrollBand(top, bot); }   // for tall_test

float uiScrollFrac() {
  if (gScrollComposing) return 0;   // the bar is redrawn after the splice
  int top, bot;
  if (!scrollBand(&top, &bot)) return 0;
  scrollSync();
  return gScroll.frac / (float)(bot - top);
}

void uiScrollGrab(int16_t x, int16_t y, bool swallow) {
  int top, bot;
  gScroll.engaged = false;
  gScroll.candidate = false;
  if (!scrollBand(&top, &bot)) return;
  scrollSync();
  gScroll.vel = 0;                        // a finger on a coasting list stops it
  if (swallow) return;
  gScroll.candidate = true;
  gScroll.x0 = x; gScroll.y0 = y;
  gScroll.yPrev = y; gScroll.tPrev = millis();
}

void uiScrollMove(int16_t x, int16_t y) {
  if (!gScroll.candidate) return;
  int top, bot;
  if (!scrollBand(&top, &bot)) { gScroll.candidate = gScroll.engaged = false; return; }
  const int H = bot - top;
  if (!gScroll.engaged) {
    const int dx = x - gScroll.x0, dy = y - gScroll.y0;
    if (abs(dy) < SCROLL_SLOP || abs(dy) < 2 * abs(dx)) return;
    // Pulling DOWN at the very top has nothing to scroll: leave it to the
    // swipe, where down is BACK, exactly as on a screen with one view.
    const bool atTop = uiStackColumn() ? uiStackScrollPos() <= 0 : (gScroll.view == 0 && gScroll.frac == 0);
    if (dy > 0 && atTop) { gScroll.candidate = false; return; }
    gScroll.engaged = true;
    // measured from the slop's edge, so the list neither jumps by the slop
    // nor lags it for the rest of the drag
    gScroll.grabY = (int16_t)(gScroll.y0 + (dy > 0 ? SCROLL_SLOP : -SCROLL_SLOP));
    gScroll.grabPos = scrollPos(H);
    gScroll.vel = 0;
  }
  scrollSetPos(gScroll.grabPos - (float)(y - gScroll.grabY), H);
  // release velocity: smoothed over the last few samples
  const uint32_t now = millis();
  const uint32_t dt = now - gScroll.tPrev;
  if (dt > 0) {
    const float inst = -(float)(y - gScroll.yPrev) / (float)dt;
    gScroll.vel = 0.6f * inst + 0.4f * gScroll.vel;
  }
  gScroll.yPrev = y; gScroll.tPrev = now;
}

// True if the gesture just ended was a scroll, which then owns it entirely.
bool uiScrollRelease() {
  const bool was = gScroll.engaged;
  gScroll.engaged = gScroll.candidate = false;
  if (!was) { gScroll.vel = 0; return false; }
  // a finger that stopped before lifting does not fling
  if (millis() - gScroll.tPrev > 80) gScroll.vel = 0;
  gScroll.tStep = millis();
  return true;
}

void uiScrollStep() {
  if (gScroll.engaged || gScroll.vel == 0) return;
  int top, bot;
  if (!scrollBand(&top, &bot)) { gScroll.vel = 0; return; }
  const uint32_t now = millis();
  const float dt = (float)(now - gScroll.tStep);
  gScroll.tStep = now;
  if (dt <= 0) return;
  if (!scrollSetPos(scrollPos(bot - top) + gScroll.vel * dt, bot - top)) { gScroll.vel = 0; return; }
  gScroll.vel *= expf(-dt / SCROLL_TAU_MS);
  if (fabsf(gScroll.vel) < SCROLL_STOP) gScroll.vel = 0;
}

bool uiScrollAnimating() { return gScroll.engaged || gScroll.vel != 0; }

void uiScrollTap(int16_t x, int16_t y) {
  if (uiTabBarTap(x, y)) return;   // below every band, and it never scrolls
  if (uiBackArrowTap(x, y)) return;  // above a scrolled band: it floats, and wins
  int top, bot;
  if (!scrollBand(&top, &bot)) { onTap(x, y); return; }
  scrollSync();
  const int f = (int)gScroll.frac;
  if (f < 1 || y < top || y >= bot) { onTap(x, y); return; }
  // the band shows view v from `top + f` down, then view v+1 from its top
  const uint8_t scr = uiCurrentScreen();
  const int v = gScroll.view;
  int yy = y + f, vv = v;
  if (yy >= bot) { yy -= bot - top; vv = v + 1; }
  if (vv != v) uiRimSetView(vv);
  onTap(x, (int16_t)yy);
  // still here and still on the borrowed view: put the list back where it was
  if (vv != v && uiCurrentScreen() == scr && uiRimPage() == vv) {
    uiRimSetView(v);
    gScroll.view = (uint8_t)uiRimPage();
  }
}

// The frame for a list resting between two views. False when there is
// nothing to splice, and render() draws as usual.
bool uiScrollRender() {
  int top, bot;
  if (!scrollBand(&top, &bot)) return false;
  scrollSync();
  const int f = (int)gScroll.frac;
  if (f < 1 || gScroll.view + 1 >= uiRimPages()) return false;
  const int W = LCD_WIDTH, H = bot - top, v = gScroll.view;
  static uint16_t *tmp = nullptr;
  static size_t tmpN = 0;
  const size_t need = (size_t)W * H;
  if (tmpN < need) {
    free(tmp);
    tmp = (uint16_t *)malloc(need * sizeof(uint16_t));
    tmpN = tmp ? need : 0;
    if (!tmp) return false;
  }
  // the top f rows of the next view's band...
  gScrollComposing = true;
  uiRimSetView(v + 1);
  galleryDirty = true;
  renderScreen();
  uint16_t *fb = gfx->getFramebuffer();
  // Only the content's columns: the scroll bar's lane at the right edge
  // (x 449..455) belongs to the frame, not to either view, and splicing it
  // left a piece of view v+1's bar in the band. Every scrolling screen's
  // content ends by x 444 (TL_X, PT_GRID_X and PKT_X margins are 22..24).
  const int XS = LCD_WIDTH - 20;
  for (int r = 0; r < f; r++)
    memcpy(tmp + (size_t)r * XS, fb + (size_t)(top + r) * W, (size_t)XS * sizeof(uint16_t));
  // ...under this view's band moved up by f. This view is drawn last, so the
  // chrome around the band -- titles, page number, buttons -- is its own.
  uiRimSetView(v);
  galleryDirty = true;
  renderScreen();
  gScrollComposing = false;
  for (int r = 0; r < H - f; r++)
    memmove(fb + (size_t)(top + r) * W, fb + (size_t)(top + f + r) * W, (size_t)XS * sizeof(uint16_t));
  for (int r = 0; r < f; r++)
    memcpy(fb + (size_t)(bot - f + r) * W, tmp + (size_t)r * XS, (size_t)XS * sizeof(uint16_t));
  uiDrawRimBar();   // the bar sits in the band; redraw it at the true position
  gfx->flush();
  return true;
}

// ---------------------------------------------------------------------------
// ANDROID FORK: POLISH TIER 2 (android/README.md § "Motion and feel").
//
// The board draws at 10 fps and every change lands in one frame. A phone runs
// at 120 Hz and is read up close, so there the game draws at 60 fps while
// something moves or a finger was just on it, bars and the tab pill slide to
// where they are going, a button sinks under the finger, and a tap that cannot
// act says why. All of it asks uiPolishOn() -- false on the round board -- and
// answers the board's own value there, so no board shot changes.
//
// TIME, NOT FRAMES. Two things the board moved by a fixed step per frame --
// the creature's walk and the battle's HP drain -- would run six times as fast
// at 60 fps. On the phone both move by the clock instead, at the board's speed.
// ---------------------------------------------------------------------------

#define UI_ACTIVE_MS 4000     // after a touch, the pet screen stays at 60 fps this long
#define UI_EASE_TAU_MS 110.0f // a care bar's ease: 95% of the way in a third of a second
#define BTL_EASE_TAU_MS 300.0f   // the HP drain, near the board's diff/5 per 100 ms
#define TAB_PILL_MS 220       // the tab pill's slide, with the screens' own slide
#define BTN_SHAKE_MS 360
#define ASLEEP_NOTE_MS 1600

bool uiPolishOn() { return !gPanelRound && gPanelH > LCD_HEIGHT; }

// Moves `cur` toward `target` as a first-order ease over dt ms, landing exactly
// once within half a unit.
static float easeToward(float cur, float target, uint32_t dt, float tau) {
  const float d = target - cur;
  if (fabsf(d) < 0.5f) return target;
  return cur + d * (1.0f - expf(-(float)dt / tau));
}

// Something on the screen is moving by itself, so it wants every frame.
static bool gCareMoving = false;
static uint32_t gPillAt = 0, gShakeAt = 0;
static bool uiPolishAnimating(uint32_t now) {
  if (gCareMoving) return true;
  if (gPillAt && now - gPillAt < TAB_PILL_MS) return true;
  if (gShakeAt && now - gShakeAt < BTN_SHAKE_MS) return true;
  return false;
}

// The render period. The board's own on the board; on the phone 16 ms while a
// finger is down anywhere, through a fight, during a polish animation, and on
// the pet screen while it was touched in the last few seconds or the creature
// is busy (walking, eating, bathing, reacting). Idle, the board's 10 fps: a pet
// left open on a desk should not cost a game's worth of battery.
uint32_t uiPhonePeriod(uint32_t period, uint32_t now) {
  if (!uiPolishOn() || period <= 16) return period;
  if (gBrightNow == 0 || dimStage > 0 || screenOff || transferMode()) return period;
  if (wasPressed || uiPolishAnimating(now)) return 16;
  const uint8_t scr = uiCurrentScreen();
  if (scr == SCR_BATTLE) return 16;
  if (scr == SCR_MAIN) {
    if (now - lastInteract < UI_ACTIVE_MS) return 16;
    if (beh.mode == 1 || bathUntil || forkScrubActive() || pet.eating() || pet.showHeart() || pet.evolving() ||
        pet.ceremony || forkReact(now) != FORK_REACT_NONE)
      return 16;
  }
  return period;
}

// How far the creature walks this frame: the board's 3 px a frame there, and
// the same 3 px per 100 ms by the clock on the phone.
float uiWalkStep(uint32_t now) {
  static uint32_t last = 0;
  if (!uiPolishOn()) return 3.0f;
  uint32_t dt = now - last;
  last = now;
  if (dt > 100) dt = 100;   // the first step after a pause is one board frame
  return 0.03f * dt;
}

// The battle's HP bars by the clock. Anything else that sets btlHpShown (a new
// fight, a switch) snaps the bar, so a value that changed under us is adopted.
uint16_t btlShowHpOf(uint8_t who);
bool uiBtlEaseSmooth() {
  if (!uiPolishOn()) return false;
  static float f[2];
  static uint16_t mine[2] = { 0xFFFF, 0xFFFF };
  static uint32_t last = 0;
  const uint32_t now = millis();
  uint32_t dt = now - last;
  last = now;
  if (dt > 200) dt = 100;
  const uint16_t real[2] = { btlShowHpOf(0), btlShowHpOf(1) };   // the turn as played back so far
  for (int i = 0; i < 2; i++) {
    if (btlHpShown[i] != mine[i]) f[i] = btlHpShown[i];
    f[i] = easeToward(f[i], real[i], dt, BTL_EASE_TAU_MS);
    btlHpShown[i] = mine[i] = (uint16_t)lroundf(f[i]);
  }
  return true;
}

// The care bars' drawn values. On the board, or after the bars were last drawn
// more than half a second ago (a different screen, a shot), they are the real
// ones; otherwise each slides toward its value.
void uiCareEase(const uint8_t real[4], float shown[4]) {
  static float f[4];
  static uint32_t last = 0;
  const uint32_t now = millis();
  const uint32_t dt = now - last;
  const bool snap = !uiPolishOn() || last == 0 || dt > 500;
  last = now ? now : 1;
  gCareMoving = false;
  for (int i = 0; i < 4; i++) {
    f[i] = snap ? real[i] : easeToward(f[i], real[i], dt, UI_EASE_TAU_MS);
    if (f[i] != real[i]) gCareMoving = true;
    shown[i] = f[i];
  }
}

// Where the tab bar's pill is drawn: sliding from the stop it was on to `tab`
// (at targetX) over TAB_PILL_MS. A bar not drawn for a moment (a fight, the
// first frame) starts where it should be.
int uiTabPillX(int tab, int targetX) {
  static int toTab = -1, fromX = 0, toX = 0;
  static uint32_t drawn = 0;
  const uint32_t now = millis();
  if (!uiPolishOn() || toTab < 0 || now - drawn > 400) {
    toTab = tab; fromX = toX = targetX; gPillAt = 0;
  } else if (tab != toTab) {
    const float t = gPillAt ? (float)(now - gPillAt) / TAB_PILL_MS : 1.0f;
    const float u = t >= 1.0f ? 0.0f : 1.0f - t;
    fromX = toX + (int)((fromX - toX) * u * u * u);   // where it is right now
    toTab = tab; toX = targetX; gPillAt = now ? now : 1;
  }
  drawn = now;
  toX = targetX;
  if (!gPillAt) return toX;
  const float t = (float)(now - gPillAt) / TAB_PILL_MS;
  if (t >= 1.0f) return toX;
  const float u = 1.0f - t;
  return toX + (int)((fromX - toX) * u * u * u);   // ease out
}

// The finger that is down and still a tap: where it went down. False once it
// has moved, become a scroll or a pull, been held, or on the board.
bool uiPressAt(int16_t *x, int16_t *y) {
  if (!uiPolishOn() || !wasPressed || swallowGesture || holdFired || rimActive) return false;
  if (gScroll.engaged || menuPullOn) return false;
  if (choiceKind || confirmUntil) return false;   // under a dialog nothing beneath it sinks
  if (abs(tXl - tX0) >= 40 || abs(tYl - tY0) >= 40 || millis() - tStart >= 1500) return false;
  *x = tX0;
  *y = tY0;
  return true;
}

// A home button that could not act was tapped: it shakes, the phone buzzes
// twice, and asleep, a note says why.
static int8_t gShakeBtn = -1;
static uint32_t gAsleepNoteAt = 0;
void uiButtonDenied(int i) {
  uiHaptic(HAPTIC_DENY);
  if (!uiPolishOn()) return;
  gShakeBtn = (int8_t)i;
  gShakeAt = millis() ? millis() : 1;
  if (pet.sleeping && !forkAway(pet)) gAsleepNoteAt = gShakeAt;
}
int uiButtonShakeDx(int i) {
  if (i != gShakeBtn || !gShakeAt) return 0;
  const uint32_t t = millis() - gShakeAt;
  if (t >= BTN_SHAKE_MS) return 0;
  const float k = 1.0f - (float)t / BTN_SHAKE_MS;
  return (int)(8.0f * k * sinf((float)t * 0.06f));
}
void drawAsleepNote(int y) {
  if (!gAsleepNoteAt || millis() - gAsleepNoteAt >= ASLEEP_NOTE_MS || !pet.sleeping) return;
  const char *t = FT(FS_ASLEEP_TAP);
  const int w = (int)strlen(t) * 12 + 32, h = 36;
  gfx->fillRoundRect(CX - w / 2, y, w, h, h / 2, UI_SCROLL_NIGHT);
  gfx->setTextColor(UI_INK_NIGHT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(t) * 6, y + h / 2 - 8);
  gfx->print(t);
}

// The settings' buzz switch: the right half of the sound row, on the phone
// with the fork on. False on the board, which keeps its full-width sound row.
// In the options page's own coordinates, as clockTap() sees them.
bool uiBuzzRect(int *x, int *y, int *w, int *h) {
  if (!forkFeatures() || !uiTallFor(SCR_CLOCK)) return false;
  int rx, ry, rw, rh;
  setRowRect(SET_SOUND, &rx, &ry, &rw, &rh);
  const int half = (rw - UI_SPLIT_GAP) / 2;
  if (x) *x = rx + rw - half;
  if (y) *y = ry;
  if (w) *w = half;
  if (h) *h = rh;
  return true;
}

// The next trainer to beat on a region's easy ladder -- a gym leader, then the
// Elite 4 and the champion -- or -1 once the champion has fallen. Asks
// hasBadge(), as the ladder's own gymUnlocked() does.
int8_t uiNextLeader(uint8_t region) {
  for (int i = 0; i < TRAINER_COUNT; i++)
    if (!pet.hasBadge(region, i, false)) return (int8_t)i;
  return -1;
}

// For polish_test: the creature's position on the pet screen, and a walk to
// start. A test that drives the real drawPetPMD() needs both.
float uiBehX() { return beh.x; }
void uiBehWalk(float from, float to) {
  beh.x = from; beh.targetX = to; beh.mode = 1;
  beh.t0 = millis(); beh.until = millis() + 60000;
}

// ---------------------------------------------------------------------------
// ANDROID FORK: THE WORLD FROM THE CLOCK (fork.h section 11). The maths is in
// fork.cpp; this is only its drawing. Every function here draws nothing, or
// answers the board's own value, with the switch off -- the board's shots are
// byte-identical because none of it runs there.

// Tonight's moon, lit as it really is: the terminator is the ellipse w*cos(t)
// on every row, lit to its right while waxing and to its left while waning,
// mirrored south of the equator where the moon is seen upside down. Under the
// lit part, a faint disc, so even a new moon is a shape against the stars.
// False (and nothing drawn) without a place: the board's crescent stays.
bool forkDrawMoon(int cx, int cy, int r, uint16_t sky) {
  float lat, lon;
  int32_t zone;
  if (!forkFeatures() || !pet.lastSeenEpoch || !forkPlace(&lat, &lon, &zone)) return false;
  const float t = forkMoonAge(pet.lastSeenEpoch, zone) / 29.530588853f * 6.2831853f;
  const uint16_t lit = C565(0xe8, 0xee, 0xf5);
  gfx->fillCircle(cx, cy, r, lerp565(sky, lit, 1, 5));
  const bool waxing = t < 3.1415927f;
  const bool mirror = lat < 0;
  const float c = cosf(t);
  for (int dy = -r; dy <= r; dy++) {
    const float w = sqrtf((float)(r * r - dy * dy));
    float a = waxing ? w * c : -w, b = waxing ? w : -w * c;
    if (mirror) { const float na = -b, nb = -a; a = na; b = nb; }
    const int x0 = (int)lroundf(a), x1 = (int)lroundf(b);
    if (x1 > x0) gfx->drawFastHLine(cx + x0, cy + dy, x1 - x0 + 1, lit);
  }
  return true;
}

// The ground takes the season: rust in autumn, a frost in winter. Not on the
// snowfield, which is already white, nor the volcano, which is too hot for it.
uint16_t forkSeasonSoil(uint16_t soil, uint8_t biome) {
  if (!forkFeatures()) return soil;
  const uint8_t se = forkSeason(pet.lastSeenEpoch);
  if (se == FORK_AUTUMN && biome != 5 && biome != 1) return lerp565(soil, C565(0xc8, 0x7a, 0x34), 5, 16);
  if (se == FORK_WINTER && biome != 5 && biome != 3) return lerp565(soil, C565(0xee, 0xf2, 0xf6), 7, 16);
  return soil;
}

// A small heart, as the caress draws them.
static void worldHeart(int x, int y, int s, uint16_t c) {
  gfx->fillCircle(x - s, y, s, c);
  gfx->fillCircle(x + s, y, s, c);
  gfx->fillTriangle(x - 2 * s, y + 1, x + 2 * s, y + 1, x, y + 3 * s, c);
}

// Things drifting down the sky (petals, leaves, snow, confetti), each on its
// own column and speed so they never fall in step.
static void worldFall(uint32_t now, int n, int top, int bot, int size, const uint16_t *cols, int ncol,
                      int speed, bool sway) {
  for (int k = 0; k < n; k++) {
    const int span = bot - top;
    const int fy = top + (int)((k * 97 + now / (uint32_t)(speed + k % 3 * 4)) % (uint32_t)span);
    int fx = (k * 71 + 23 + (int)(now / 90) % 466) % 466;
    if (sway) fx += (int)(10.0f * sinf((float)now / 600.0f + k));
    gfx->fillRect(fx, fy, size + (k % 2), size, cols[k % ncol]);
  }
}

void forkDrawWorld(uint8_t biome, uint32_t now, bool night, uint16_t hill) {
  if (!forkFeatures()) return;
  const uint32_t e = pet.lastSeenEpoch;
  const int sky0 = uiCanvasTop();
  const uint8_t se = forkSeason(e);
  const uint8_t hol = forkHoliday(pet, e);
  const auto dim = [night](uint16_t c) { return night ? lerp565(c, C565(0x0c, 0x12, 0x24), 9, 16) : c; };

  // --- the season ---
  if (se == FORK_SPRING) {
    static const uint16_t P[] = { C565(0xf6, 0xb8, 0xc8), C565(0xff, 0xe0, 0xe8) };
    if (!night) worldFall(now, 9, sky0, HORIZON + 40, 3, P, 2, 30, true);
    // flowers in the grass
    static const int FX[] = { 40, 118, 206, 268, 342, 430 };
    for (int i = 0; i < 6; i++) {
      const uint16_t c = dim(i % 2 ? C565(0xf2, 0x7c, 0xa8) : C565(0xff, 0xd8, 0x4a));
      const int fy = HORIZON + 22 + (i % 3) * 9;
      gfx->fillCircle(FX[i], fy, 3, c);
      gfx->fillRect(FX[i] - 1, fy - 1, 2, 2, dim(UI_WHITE));
    }
  } else if (se == FORK_SUMMER && night) {
    for (int k = 0; k < 7; k++) {   // fireflies, each on its own blink
      if ((now / 300 + k * 3) % 7 >= 4) continue;
      const int fx = (k * 67 + 30 + (int)(12.0f * sinf((float)now / 900.0f + k))) % 466;
      const int fy = HORIZON - 70 + (k * 29) % 90 + (int)(6.0f * cosf((float)now / 700.0f + k));
      gfx->fillRect(fx, fy, 3, 3, C565(0xe4, 0xf8, 0x6a));
    }
  } else if (se == FORK_AUTUMN && !night) {
    static const uint16_t L[] = { C565(0xd8, 0x6a, 0x2a), C565(0xc4, 0x3c, 0x28), C565(0xa8, 0x74, 0x30) };
    worldFall(now, 8, sky0, HORIZON + 40, 4, L, 3, 26, true);
  } else if (se == FORK_WINTER) {
    if (biome != 3) gfx->fillRoundRect(-60, HORIZON - 14, 586, 9, 4, dim(C565(0xf4, 0xf8, 0xfc)));   // snow on the hill
    static const uint16_t W[] = { UI_WHITE };
    // with a weather report it snows when the report says so (forkDrawWeather())
    if (biome != 5 && biome != 3 && !forkWeatherKnown()) worldFall(now, 10, sky0, HORIZON + 60, 3, W, 1, 22, false);
  }

  // --- the day's holiday ---
  switch (hol) {
    case FORK_HOL_NEWYEAR:
      if (night) {   // fireworks: three bursts, each growing and fading in turn
        static const uint16_t FW[] = { C565(0xff, 0xd0, 0x4a), C565(0x6a, 0xd8, 0xff), C565(0xff, 0x6a, 0xa8) };
        static const int16_t BX[] = { 330, 120, 250 }, BY[] = { 40, 80, 130 };
        for (int k = 0; k < 3; k++) {
          const uint32_t t = (now + k * 700) % 2100;
          const int bx = BX[k], by = BY[k] + sky0 * 2 / 5;   // up in the open sky
          const int rr = 6 + (int)(t / 28);
          const uint16_t c = lerp565(FW[(now / 2100 + k) % 3], C565(0x0c, 0x12, 0x24), (int)(t * 12 / 2100), 16);
          for (int a = 0; a < 12; a++) {
            const float ang = a * 0.5235988f;
            gfx->fillRect(bx + (int)(rr * cosf(ang)) - 2, by + (int)(rr * sinf(ang)) - 2, 5, 5, c);
            gfx->fillRect(bx + (int)(rr * 0.6f * cosf(ang + 0.26f)) - 1, by + (int)(rr * 0.6f * sinf(ang + 0.26f)) - 1, 3, 3, c);
          }
        }
      } else {
        static const uint16_t C[] = { C565(0xff, 0xd0, 0x4a), C565(0x6a, 0xb8, 0xff), C565(0xff, 0x6a, 0xa8), C565(0x7a, 0xd8, 0x7a) };
        worldFall(now, 14, sky0, HORIZON + 40, 3, C, 4, 18, true);
      }
      break;
    case FORK_HOL_VALENTINE:
      for (int k = 0; k < 5; k++) {   // hearts rising
        const int span = HORIZON - sky0;
        const int hy = HORIZON - (int)((k * 131 + now / 40) % (uint32_t)span);
        const int hx = 40 + k * 96 + (int)(8.0f * sinf((float)now / 500.0f + k));
        worldHeart(hx, hy, 5, dim(k % 2 ? C565(0xf0, 0x5a, 0x7a) : C565(0xff, 0x9a, 0xb4)));
      }
      break;
    case FORK_HOL_EASTER: {   // painted eggs in the grass
      static const int EX[] = { 70, 150, 330, 400 };
      static const uint16_t EC[] = { C565(0x8a, 0xc8, 0xf0), C565(0xf6, 0xb8, 0xc8), C565(0xff, 0xe0, 0x7a), C565(0xb4, 0xe0, 0x9a) };
      for (int i = 0; i < 4; i++) {
        const int ex = EX[i], ey = HORIZON + 30 + (i % 2) * 8;
        gfx->fillRoundRect(ex - 8, ey - 11, 16, 22, 8, dim(EC[i]));
        gfx->fillRect(ex - 7, ey - 1, 14, 3, dim(UI_WHITE));
      }
      break;
    }
    case FORK_HOL_HALLOWEEN: {
      static const int PX[] = { 80, 390 };
      for (int i = 0; i < 2; i++) {   // jack-o'-lanterns, lit after dark
        const int px = PX[i], py = HORIZON + 30;
        gfx->fillCircle(px, py, 14, C565(0xe8, 0x80, 0x24));
        gfx->fillRect(px - 2, py - 18, 4, 6, C565(0x4a, 0x7a, 0x2a));
        const uint16_t eye = night ? C565(0xff, 0xe0, 0x6a) : C565(0x3a, 0x22, 0x10);
        gfx->fillTriangle(px - 8, py - 2, px - 3, py - 2, px - 5, py - 7, eye);
        gfx->fillTriangle(px + 3, py - 2, px + 8, py - 2, px + 5, py - 7, eye);
        gfx->fillRect(px - 6, py + 4, 12, 3, eye);
      }
      if (night)
        for (int k = 0; k < 3; k++) {   // bats
          const int bx = (int)((k * 160 + now / 20) % 560) - 40;
          const int by = 60 + k * 30 - sky0 / 3 + (int)(8.0f * sinf((float)now / 300.0f + k));
          const int flap = (now / 150 + k) % 2 ? 6 : 2;
          const uint16_t c = C565(0x28, 0x22, 0x34);
          gfx->fillTriangle(bx - 10, by - flap, bx, by, bx - 3, by + 3, c);
          gfx->fillTriangle(bx + 10, by - flap, bx, by, bx + 3, by + 3, c);
        }
      break;
    }
    case FORK_HOL_CHRISTMAS: {   // a tree with blinking lights, and snow
      const int tx = 64, ty = HORIZON + 34;
      const uint16_t g = dim(C565(0x2a, 0x7a, 0x44));
      gfx->fillRect(tx - 4, ty - 6, 8, 10, dim(C565(0x6a, 0x44, 0x2a)));
      gfx->fillTriangle(tx, ty - 76, tx - 20, ty - 40, tx + 20, ty - 40, g);
      gfx->fillTriangle(tx, ty - 58, tx - 28, ty - 18, tx + 28, ty - 18, g);
      gfx->fillTriangle(tx, ty - 38, tx - 34, ty - 4, tx + 34, ty - 4, g);
      static const int8_t BL[][2] = { { -8, -48 }, { 9, -36 }, { -15, -24 }, { 14, -14 }, { -4, -12 }, { 2, -60 } };
      static const uint16_t BC[] = { C565(0xff, 0x4a, 0x4a), C565(0xff, 0xd0, 0x4a), C565(0x6a, 0xb8, 0xff) };
      for (int i = 0; i < 6; i++) {
        const bool on = (now / 500 + i) % 3 != 0;
        gfx->fillCircle(tx + BL[i][0], ty + BL[i][1], 3, on ? BC[i % 3] : g);
      }
      gfx->fillCircle(tx, ty - 78, 5, C565(0xff, 0xe0, 0x4a));
      if (se != FORK_WINTER) {
        static const uint16_t W[] = { UI_WHITE };
        worldFall(now, 10, sky0, HORIZON + 60, 3, W, 1, 22, false);
      }
      break;
    }
    case FORK_HOL_BIRTHDAY:
    case FORK_HOL_HATCHDAY: {   // bunting across the sky, and two balloons
      static const uint16_t FL[] = { C565(0xff, 0x6a, 0x6a), C565(0xff, 0xd0, 0x4a), C565(0x6a, 0xb8, 0xff), C565(0x7a, 0xd8, 0x7a) };
      const int by = 22 - sky0 / 4;
      for (int i = 0; i < 9; i++) {
        const int fx = 18 + i * 54, sag = (int)(14.0f * sinf(3.1415927f * (float)fx / 466.0f));
        if (i < 8) gfx->drawLine(fx, by + sag, fx + 54, by + (int)(14.0f * sinf(3.1415927f * (fx + 54) / 466.0f)), dim(UI_INK_SOFT));
        gfx->fillTriangle(fx + 6, by + sag + 2, fx + 26, by + sag + 4, fx + 15, by + sag + 22, dim(FL[i % 4]));
      }
      for (int k = 0; k < 2; k++) {
        const int bx = k ? 412 : 54, byy = 150 + (int)(6.0f * sinf((float)now / 800.0f + k * 2));
        gfx->drawLine(bx, byy + 16, bx + (k ? -4 : 4), byy + 56, dim(UI_INK_SOFT));
        gfx->fillCircle(bx, byy, 15, dim(FL[k * 2]));
        gfx->fillRect(bx - 6, byy - 8, 4, 4, dim(UI_WHITE));
      }
      break;
    }
    default: break;
  }
  (void)hill;
}

// --- the standby clock ---------------------------------------------------------

static bool gStandby = false;
bool uiStandby() { return gStandby; }

// Entered on the pet screen only: it has no state that only advances while it
// is drawn (render()'s comment lists those), and a fight or a minigame left
// running on a charger must keep its frames. Left by anything that makes it
// unwanted -- a touch (lastInteract), unplugging, the setting, another screen.
void uiStandbyPoll(uint32_t now) {
  const bool want = forkFeatures() && uiTallFor(SCR_MAIN) && forkStandbyOn() && forkCharging() &&
                    !screenOff && uiCurrentScreen() == SCR_MAIN && !transferMode() &&
                    now - lastInteract >= FORK_STANDBY_IDLE_MS;
  if (want == gStandby) return;
  gStandby = want;
  // Asleep at night as with the screen off (fork.h section 11). Leaving
  // because the phone went face down keeps that screen-off: it said so itself.
  if (want) pet.setScreenOff(true);
  else if (!screenOff) pet.setScreenOff(false);
  Serial.printf("fork: standby %s\n", want ? "on" : "off");
}

void renderStandby() {
  crumbDrop();          // a crash on it names the screen under it, as any frame does
  gFrameSquareY = -1;   // the whole canvas is ours: nothing for the host to letterbox
  uiOrigin(0);
  gfx->fillRect(0, 0, 466, gPanelH, 0x0000);
  uint32_t e = rtcEpoch();
  if (!e) e = pet.lastSeenEpoch;
  // The whole layout wanders a few pixels each minute, so no pixel of an OLED
  // shows the same thing all night.
  static const int8_t DRIFT[8][2] = { { 0, 0 }, { 8, -10 }, { -6, 12 }, { 10, 6 },
                                      { -10, -6 }, { 4, 14 }, { -8, -14 }, { 6, -4 } };
  const int8_t *d = DRIFT[(e / 60 / FORK_STANDBY_DRIFT_MIN) % 8];
  const int cy = gPanelH / 2 - 60 + d[1], dx = d[0];
  const uint16_t ink = C565(0xa8, 0xa4, 0x9a), soft = C565(0x5c, 0x5a, 0x54);

  char b[32];
  const ForkDate dt = forkDate(e);
  snprintf(b, sizeof(b), "%02u:%02u", (unsigned)(e / 3600 % 24), (unsigned)(e / 60 % 60));
  gfx->setTextColor(ink);
  gfx->setTextSize(14);
  gfx->setCursor(CX - (int)strlen(b) * 42 + dx, cy - 56);
  gfx->print(b);

  snprintf(b, sizeof(b), "%s %u %s", forkWeekdayName(dt.wday), (unsigned)dt.day, forkMonthName(dt.month));
  gfx->setTextSize(3);
  gfx->setCursor(CX - (int)strlen(b) * 9 + dx, cy + 80);
  gfx->print(b);

  // today's sunrise and sunset, a small sun on the horizon beside each
  int16_t rise, set;
  int y = cy + 130;
  if (forkSunToday(e, &rise, &set) && rise >= 0 && set < 1440) {
    char r[8], s2[8];
    snprintf(r, sizeof(r), "%02d:%02d", rise / 60, rise % 60);
    snprintf(s2, sizeof(s2), "%02d:%02d", set / 60, set % 60);
    const int w = 2 * (26 + 60) + 40, x0 = CX - w / 2 + dx;
    for (int k = 0; k < 2; k++) {
      const int x = x0 + k * (26 + 60 + 40);
      gfx->fillCircle(x + 9, y + 12, 8, k ? C565(0xb0, 0x5a, 0x3a) : C565(0xc8, 0xa0, 0x4a));
      gfx->fillRect(x - 2, y + 12, 22, 9, 0x0000);   // half under the horizon
      gfx->drawFastHLine(x - 2, y + 12, 22, soft);
      gfx->fillTriangle(x + 9, y + (k ? 18 : 0), x + 4, y + (k ? 13 : 5), x + 14, y + (k ? 13 : 5), soft);
      gfx->setTextColor(soft);
      gfx->setTextSize(2);
      gfx->setCursor(x + 26, y + 2);
      gfx->print(k ? s2 : r);
    }
    y += 40;
  }
  // ANDROID FORK: the weather, when it is on and known (fork.h section 12)
  int16_t temp;
  char unit;
  if (forkWeatherTemp(&temp, &unit)) {
    snprintf(b, sizeof(b), "%s  %d%c", forkWeatherName(forkWeather()), (int)temp, unit);
    gfx->setTextColor(ink);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(b) * 6 + dx, y + 4);
    gfx->print(b);
    y += 34;
  }
  const uint8_t hol = forkHoliday(pet, e);
  if (hol) {
    const char *t = forkHolidayTitle(hol);
    gfx->setTextColor(C565(0xc8, 0x8a, 0x5a));
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(t) * 6 + dx, y + 4);
    gfx->print(t);
  }

  // the creature, small, asleep or idle, under it all
  if (!pet.isEgg() && pmd.loaded && !forkAway(pet)) {
    // an action with no frames in memory draws nothing, so fall back to idle
    const uint8_t act = pet.sleeping && pmd.acts[PMD_SLEEP].frames ? PMD_SLEEP : PMD_IDLE;
    drawPmdAct(act, CX + dx, gPanelH - gInsetBot - 130 + d[1] / 2, millis(), true, false, 3);
    // OLED-kind: the sprite is dimmed rather than drawn at full brightness
    for (int yy = gPanelH - gInsetBot - 260; yy < gPanelH - gInsetBot - 120; yy += 2)
      gfx->drawFastHLine(0, yy, 466, 0x0000);
  }

  // charging, and how full
  const int pct = batPercent();
  if (pct >= 0) {
    snprintf(b, sizeof(b), "%d%%", pct);
    const int w = 14 + 8 + (int)strlen(b) * 12, x = CX - w / 2 + dx, yy = gInsetTop + 30;
    gfx->fillTriangle(x + 8, yy, x, yy + 10, x + 7, yy + 10, soft);   // a bolt
    gfx->fillTriangle(x + 6, yy + 8, x + 14, yy + 8, x + 5, yy + 20, soft);
    gfx->setTextColor(soft);
    gfx->setTextSize(2);
    gfx->setCursor(x + 22, yy + 3);
    gfx->print(b);
  }
  gfx->flush();
}

// --- the help (fork.h section 18) -----------------------------------------------

// Page 0 is the gestures; page 1 + i is tile i of the axis. The help keeps its
// own order of tiles (fork.cpp), and smaller_test fails if it ever disagrees with
// TILE[], so the page a tile opens on is always that tile's.
uint8_t uiHelpPageForTile(int tile) { return tile < 0 ? 0 : (uint8_t)(1 + tile); }

// Opens on the page of the tile underneath: the pet's from the menu. A new
// save's first look starts on the gestures instead.
void openForkHelp() {
  if (!forkFeatures()) return;
  helpOpen = true;
  helpPage = pet.awaitingStarter() || pet.isEgg() ? 0 : uiHelpPageForTile(uiTileNamed("pet"));
}
void closeForkHelp() {
  helpOpen = false;
  forkHelpMarkSeen();
}

// Four arrows round a dot: the gestures page's picture.
static void helpGestureIcon(int cx, int cy) {
  gfx->fillCircle(cx, cy, 10, UI_INK);
  for (int k = 0; k < 4; k++) {
    const int ox = k == 0 ? 1 : k == 1 ? -1 : 0, oy = k == 2 ? 1 : k == 3 ? -1 : 0;
    const int tx = cx + ox * 44, ty = cy + oy * 44;
    gfx->drawLine(cx + ox * 18, cy + oy * 18, tx, ty, UI_INK);
    gfx->drawLine(cx + ox * 18 + oy, cy + oy * 18 + ox, tx + oy, ty + ox, UI_INK);
    gfx->fillTriangle(tx + ox * 10, ty + oy * 10, tx - oy * 9, ty - ox * 9, tx + oy * 9, ty + ox * 9, UI_INK);
  }
}

void renderForkHelp() {
  uiPanelBg();
  const uint8_t pg = helpPage < FORK_HELP_PAGES ? helpPage : FORK_HELP_PAGES - 1;
  const int top = gInsetTop + 24;
  const int iconY = top + 70;
  if (pg == 0) helpGestureIcon(CX, iconY);
  else {
    gfx->fillCircle(CX, iconY, 50, UI_WHITE);
    gfx->drawCircle(CX, iconY, 50, UI_INK);
    tabIcon(pg - 1, CX, iconY);
  }
  const char *title = forkHelpTitle(pg);
  int ts = 4;
  while (ts > 2 && (int)strlen(title) * 6 * ts > 466 - 48) ts--;
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(ts);
  gfx->setCursor(CX - (int)strlen(title) * 3 * ts, iconY + 72);
  gfx->print(title);

  // The lines, in a sheet, each centred; a line too wide for size 2 never
  // happens (fork_i18n.h holds them to 30), and smaller_test checks it.
  const int sheetY = iconY + 72 + 8 * ts + 24;
  const int pitch = 46;
  int shown = 0;
  for (uint8_t k = 0; k < FORK_HELP_LINES; k++) shown += forkHelpLine(pg, k)[0] ? 1 : 0;
  uiBoxDraw(20, sheetY, 466 - 40, shown * pitch + 20, 18, UI_WHITE);
  int row = 0;
  for (uint8_t k = 0; k < FORK_HELP_LINES; k++) {
    const char *l = forkHelpLine(pg, k);
    if (!l[0]) continue;
    gfx->setTextColor(UI_INK);
    gfx->setTextSize(2);
    gfx->setCursor(CX - (int)strlen(l) * 6, sheetY + 18 + row * pitch);
    gfx->print(l);
    row++;
  }

  // the page, as dots, and its number
  const int dotY = gPanelH - gInsetBot - 70;
  for (int k = 0; k < FORK_HELP_PAGES; k++) {
    const int dx = CX + (k * 2 - (FORK_HELP_PAGES - 1)) * 12;
    if (k == pg) gfx->fillCircle(dx, dotY, 6, UI_INK);
    else gfx->drawCircle(dx, dotY, 5, UI_INK_SOFT);
  }
  char b[8];
  snprintf(b, sizeof(b), "%u/%u", (unsigned)(pg + 1), (unsigned)FORK_HELP_PAGES);
  gfx->setTextColor(UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(CX - (int)strlen(b) * 6, dotY + 20);
  gfx->print(b);
  uiChrome();
  gfx->flush();   // without this the panel never updates
}

// --- the card frame (fork.h section 16) -----------------------------------------

// A ring of `t` px in colour c, its outer edge the rounded rect (x, y, w, h).
static void frameRing(int x, int y, int w, int h, int r, int t, uint16_t c) {
  for (int k = 0; k < t; k++) gfx->drawRoundRect(x + k, y + k, w - 2 * k, h - 2 * k, r > k ? r - k : 0, c);
}
static void frameGem(int cx, int cy, int r, uint16_t c) {
  gfx->fillTriangle(cx, cy - r, cx + r, cy, cx, cy + r, c);
  gfx->fillTriangle(cx, cy - r, cx - r, cy, cx, cy + r, c);
  gfx->drawLine(cx - r / 2, cy - r / 2, cx, cy - r, UI_WHITE);
}
static uint16_t frameColour(uint8_t f) {
  switch (f) {
    case FORK_FRAME_BRONZE:  return C565(0xb0, 0x6a, 0x30);
    case FORK_FRAME_SILVER:  return C565(0xa8, 0xb0, 0xbc);
    case FORK_FRAME_GOLD:    return C565(0xe8, 0xb0, 0x20);
    case FORK_FRAME_CRYSTAL: return C565(0x58, 0xc8, 0xe8);
    case FORK_FRAME_MASTER:  return C565(0x9a, 0x5c, 0xd8);
    default:                 return UI_TRACK;
  }
}
// The border round the header, then the chip under it.
void drawForkFrame() {
  int cx, cy, cw, ch;
  if (!uiFrameChipRect(&cx, &cy, &cw, &ch)) return;
  const uint16_t reg = pet.registeredCount();
  const uint8_t f = forkFrameShown(reg);
  int x, y, w, h;
  playerFrameBox(&x, &y, &w, &h);
  const uint16_t c = frameColour(f);
  switch (f) {
    case FORK_FRAME_BRONZE:
      frameRing(x, y, w, h, 16, 4, c);
      break;
    case FORK_FRAME_SILVER:
      frameRing(x, y, w, h, 16, 4, c);
      gfx->drawRoundRect(x + 7, y + 7, w - 14, h - 14, 10, c);
      break;
    case FORK_FRAME_GOLD:
      frameRing(x, y, w, h, 18, 6, c);
      for (int k = 0; k < 4; k++)   // a stud in each corner
        gfx->fillCircle(k % 2 ? x + w - 12 : x + 12, k / 2 ? y + h - 12 : y + 12, 6, C565(0xff, 0xe0, 0x70));
      break;
    case FORK_FRAME_CRYSTAL:
      frameRing(x, y, w, h, 18, 5, c);
      gfx->drawRoundRect(x + 8, y + 8, w - 16, h - 16, 10, C565(0xb8, 0xf0, 0xff));
      for (int k = 0; k < 4; k++)
        frameGem(k % 2 ? x + w - 10 : x + 10, k / 2 ? y + h - 10 : y + 10, 9, c);
      frameGem(x + w / 2, y + 2, 8, c);
      frameGem(x + w / 2, y + h - 3, 8, c);
      break;
    case FORK_FRAME_MASTER: {
      // the rainbow, a band of six, with a star at each corner
      static const uint16_t BOW[6] = { C565(0xe8, 0x40, 0x40), C565(0xf0, 0x90, 0x30), C565(0xf0, 0xd0, 0x30),
                                       C565(0x50, 0xc0, 0x50), C565(0x40, 0x90, 0xe0), C565(0x9a, 0x5c, 0xd8) };
      for (int k = 0; k < 6; k++) gfx->drawRoundRect(x + k, y + k, w - 2 * k, h - 2 * k, 18 - k, BOW[k]);
      for (int k = 0; k < 4; k++) {
        const int sx = k % 2 ? x + w - 12 : x + 12, sy = k / 2 ? y + h - 12 : y + 12;
        gfx->fillTriangle(sx, sy - 9, sx - 8, sy + 5, sx + 8, sy + 5, UI_BAR_WARN);
        gfx->fillTriangle(sx, sy + 9, sx - 8, sy - 5, sx + 8, sy - 5, UI_BAR_WARN);
      }
      break;
    }
    default: break;   // NONE: no border
  }

  // The chip: FRAME and its name, a swatch, and what the next one needs.
  uiBoxDraw(cx, cy, cw, ch, 14, UI_WHITE);
  uiBoxDraw(cx + 12, cy + ch / 2 - 12, 24, 24, 6, c);
  char b[32];
  snprintf(b, sizeof(b), "%s: %s", FT(FS_FRAME), forkFrameName(f));
  gfx->setTextColor(UI_INK);
  gfx->setTextSize(2);
  gfx->setCursor(cx + 48, cy + ch / 2 - 8);
  gfx->print(b);
  const int used = 48 + (int)strlen(b) * 12;
  uint8_t next = FORK_FRAME_NONE;
  for (uint8_t k = 1; k < FORK_FRAME_COUNT && !next; k++)
    if (!forkFrameOpen(k, reg)) next = k;
  if (next) {
    snprintf(b, sizeof(b), FT(FS_FRAME_NEXT_FMT), (unsigned)forkFrameNeed(next));
    int ts = 2;
    if ((int)strlen(b) * 12 > cw - used - 24) ts = 1;
    gfx->setTextColor(UI_INK_SOFT);
    gfx->setTextSize(ts);
    gfx->setCursor(cx + cw - 14 - (int)strlen(b) * 6 * ts, cy + ch / 2 - 4 * ts);
    gfx->print(b);
  }
}

// --- the birthday chip ------------------------------------------------------------

void drawBdayChip() {
  int x, y, w, h;
  if (!uiBdayChipRect(&x, &y, &w, &h)) return;
  uint8_t m, d;
  char b[16];
  const bool set = forkBirthday(&m, &d);
  if (set) snprintf(b, sizeof(b), "%u %s", (unsigned)d, forkMonthName(m));
  else snprintf(b, sizeof(b), "%s", FT(FS_BDAY_ASK));
  const int tw = (int)strlen(b) * 12, iw = 18;
  const int right = x + w - 4;
  // a little cake: two layers and a candle
  const int cx = right - tw - 8 - iw, cy = y + h / 2 + 7;
  gfx->fillRect(cx, cy - 8, iw, 8, set ? C565(0xf2, 0x9a, 0xb4) : UI_TRACK);
  gfx->fillRect(cx + 2, cy - 14, iw - 4, 6, set ? C565(0xff, 0xe0, 0xc8) : UI_TRACK);
  gfx->fillRect(cx + iw / 2 - 1, cy - 20, 2, 6, set ? UI_BAR_WARN : UI_INK_SOFT);
  gfx->setTextColor(set ? UI_INK : UI_INK_SOFT);
  gfx->setTextSize(2);
  gfx->setCursor(right - tw, y + h / 2 - 8);
  gfx->print(b);
}

// ---------------------------------------------------------------------------
// ANDROID FORK: THE WEATHER (fork.h section 12). Drawing only; the rules are
// in fork.cpp. With forkWeather() NONE every function here changes nothing,
// which is the board and the phone with the setting off.

// The settings' weather switch: the right half of the language row, on the
// phone with the fork on. False on the board, which keeps its full-width row.
// In the options page's own coordinates, as clockTap() sees them.
bool uiWeatherRect(int *x, int *y, int *w, int *h) {
  if (!forkFeatures() || !uiTallFor(SCR_CLOCK)) return false;
  int rx, ry, rw, rh;
  setRowRect(SET_LANG, &rx, &ry, &rw, &rh);
  const int half = (rw - UI_SPLIT_GAP) / 2;
  if (x) *x = rx + rw - half;
  if (y) *y = ry;
  if (w) *w = half;
  if (h) *h = rh;
  return true;
}

// The sky leans to the weather's grey, and a storm's flash lights it.
void forkWeatherSky(uint16_t *top, uint16_t *bot, bool night, uint32_t now) {
  if (!forkFeatures()) return;
  const uint8_t k = forkWeather();
  if (k == FORK_WX_NONE || k == FORK_WX_CLEAR) return;
  uint16_t to;
  int n;   // how far towards it, out of 16
  switch (k) {
    case FORK_WX_CLOUDY: to = night ? C565(0x22, 0x26, 0x30) : C565(0xa8, 0xb0, 0xb8); n = 7; break;
    case FORK_WX_FOG:    to = night ? C565(0x30, 0x34, 0x3c) : C565(0xd0, 0xd4, 0xd6); n = 11; break;
    case FORK_WX_RAIN:   to = night ? C565(0x16, 0x1c, 0x26) : C565(0x78, 0x84, 0x92); n = 10; break;
    case FORK_WX_SNOW:   to = night ? C565(0x2a, 0x30, 0x3c) : C565(0xc8, 0xd0, 0xd8); n = 9; break;
    default:             to = night ? C565(0x10, 0x12, 0x1c) : C565(0x4a, 0x50, 0x5e); n = 12; break;
  }
  *top = lerp565(*top, to, n, 16);
  *bot = lerp565(*bot, to, n, 16);
  if (forkWeatherFlash(now)) {
    *top = lerp565(*top, C565(0xe8, 0xec, 0xff), 10, 16);
    *bot = lerp565(*bot, C565(0xe8, 0xec, 0xff), 8, 16);
  }
}

// A low ceiling of cloud across the top of the sky, drifting. `overcast`: the
// taller sky above it is all cloud too; otherwise it is broken cloud.
static void wxCloudBand(uint32_t now, uint16_t col, bool overcast) {
  const int sky0 = uiCanvasTop();
  const int lift = sky0 < 0 ? -sky0 / 2 : 0;
  for (int row = 0; row < 2; row++) {
    const int cy = 54 + row * 36 - lift;
    for (int k = 0; k < 6; k++) {
      const int cx = (int)((now / (70 + row * 30) + k * 110 + row * 55) % 660) - 100;
      gfx->fillCircle(cx, cy, 22 - row * 4, col);
      gfx->fillCircle(cx + 26, cy + 4, 18 - row * 3, col);
      gfx->fillCircle(cx - 24, cy + 6, 16 - row * 3, col);
    }
  }
  if (overcast && sky0 < 0) gfx->fillRect(0, sky0, 466, 54 - lift - sky0, col);
}

// Rain: slanted streaks, each on its own column and pace.
static void wxRain(uint32_t now, int n, uint16_t col) {
  const int top = uiCanvasTop(), span = HORIZON + 120 - top;
  for (int k = 0; k < n; k++) {
    const int y = top + (int)((k * 137 + now / (2 + k % 3)) % (uint32_t)span);
    const int x = (k * 71 + 13 + (y - top) / 4) % 466;
    gfx->drawLine(x, y, x - 4, y + 14, col);
    gfx->drawLine(x + 1, y, x - 3, y + 14, col);
  }
}

// ANDROID FORK: a banked creature wandering past behind the live one (fork.h
// section 13). Its thumbnail, smaller than the pet so it reads as further off,
// facing the way it walks, with a step's bob and its name over it.
#define VISIT_FEET_Y (HORIZON + 26)
void drawForkThumbFacing(const uint8_t *b, int cx, int cy, int s, bool flip) {
  const uint8_t w = b[0], h = b[1], n = b[2];
  const uint8_t *pal = b + 3;
  const uint8_t *d = pal + n * 2;
  const int ox = cx - w * s / 2, oy = cy - h * s / 2;
  if (drawThumbHdAt(b, ox, oy, s, flip, -1)) return;
  for (int r = 0; r < h; r++)
    for (int c = 0; c < w; c++) {
      const uint8_t idx = d[r * w + (flip ? w - 1 - c : c)];
      if (idx == 0xFF) continue;
      gfx->fillRect(ox + c * s, oy + r * s, s, s, (uint16_t)(pal[idx * 2] | (pal[idx * 2 + 1] << 8)));
    }
}

// ANDROID FORK: smooth icons. thumbs.bin is 40 px nearest-neighbour art, and
// the phone draws it at uneven ratios (1.9x in the tab bar, 8x in an
// adventure), which doubles some pixel rows and not others. thumbshd.bin and
// formthumbshd.bin (tools/make_thumbs_hd.py, in the forms pack) hold the same
// creatures cropped and Scale4x'd, and drawThumbHd() resamples them to the box
// with coverage blended into the canvas. Every thumbnail draw tries this first
// and keeps its own nearest-neighbour code as the fallback, so the board --
// where forkFeatures() is off and the files never load -- draws exactly as
// before.
SdThumbs thumbsHd, formThumbsHd;

// Which slot of `t` the blob `b` is. Offsets ascend (every blob is at least
// 3 bytes), so a binary search over the header finds it, or -1.
static int thumbSlotOf(const SdThumbs &t, const uint8_t *b) {
  if (!t.loaded || b < t.data) return -1;
  const uint32_t off = (uint32_t)(b - t.data);
  int lo = 0, hi = (int)t.count - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    uint32_t o;
    memcpy(&o, t.data + 6 + 4 * mid, 4);
    if (o == off) return mid;
    if (o < off) lo = mid + 1; else hi = mid - 1;
  }
  return -1;
}

// The HD twin of a thumbs.bin / formthumbs.bin blob, or nullptr. Keyed on the
// blob itself, so it follows creatureThumb()'s choice without a second copy of
// it (CLAUDE.md trap 1).
const uint8_t *thumbHdFor(const uint8_t *b) {
  if (!forkFeatures() || !b) return nullptr;
  static bool tried = false;
  if (!tried && thumbs.loaded) {
    tried = true;
    thumbsHd.load("thumbshd.bin");
    formThumbsHd.load("formthumbshd.bin");
  }
  const SdThumbs *hd = &thumbsHd;
  int i = thumbSlotOf(thumbs, b);
  if (i < 0) { i = thumbSlotOf(formThumbs, b); hd = &formThumbsHd; }
  if (i < 0 || !hd->loaded) return nullptr;
  const uint8_t *h = hd->get((int16_t)(i + 1));
  return (h && h[0] && h[1]) ? h : nullptr;
}

// The painted pixels' box inside a low-res blob; false if it has none.
static bool thumbBBox(const uint8_t *b, int *x0, int *y0, int *bw, int *bh) {
  const int w = b[0], h = b[1];
  const uint8_t *d = b + 3 + b[2] * 2;
  int l = w, t = h, r = -1, btm = -1;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (d[y * w + x] != 0xFF) {
        if (x < l) l = x;
        if (x > r) r = x;
        if (y < t) t = y;
        if (y > btm) btm = y;
      }
  if (r < 0) return false;
  *x0 = l; *y0 = t; *bw = r - l + 1; *bh = btm - t + 1;
  return true;
}

// Paints an indexed image (W x H, 0xFF clear, `pal` RGB565) so it fills
// (dx, dy, dw, dh) on the canvas. Area-averaged when shrinking, bilinear when
// growing, both with premultiplied coverage so the edge blends into whatever
// is behind it. `sil` >= 0 paints that colour instead (the silhouettes).
// Integer maths, and a clear source pixel costs four byte reads: a float
// version was slow enough per frame to show in raidscreen_test's real-time
// deadline.
static void blitSmooth(const uint8_t *d, int W, int H, const uint16_t *pal, bool flip, int32_t sil,
                       int dx, int dy, int dw, int dh) {
  uint16_t *fb = gfx->getFramebuffer();
  if (!fb || W <= 0 || H <= 0 || dw <= 0 || dh <= 0) return;
  const bool shrink = W > dw || H > dh;
  int32_t pr, pg, pb, pa;   // premultiplied sums: colour x weight
  auto take = [&](int c, int r, int32_t wgt) {
    if (flip) c = W - 1 - c;
    const uint8_t idx = d[r * W + c];
    if (idx == 0xFF || wgt <= 0) return;
    const uint16_t col = sil >= 0 ? (uint16_t)sil : pal[idx];
    pr += wgt * ((col >> 11) & 31);
    pg += wgt * ((col >> 5) & 63);
    pb += wgt * (col & 31);
    pa += wgt;
  };
  for (int j = 0; j < dh; j++) {
    const int cy = dy + j + gGfxOriginY;
    if (cy < 0 || cy >= gPanelH) continue;
    uint16_t *row = fb + (size_t)cy * 466;
    // source rows, 16.16 fixed point
    const int64_t v0 = (int64_t)j * H * 65536 / dh, v1 = (int64_t)(j + 1) * H * 65536 / dh;
    int64_t vc = ((int64_t)(2 * j + 1) * H * 65536 / (2 * dh)) - 32768;
    if (vc < 0) vc = 0;
    const int r0 = (int)(vc >> 16), r1 = r0 + 1 < H ? r0 + 1 : r0, fv = (int)((vc >> 8) & 255);
    for (int i = 0; i < dw; i++) {
      const int cx = dx + i;
      if (cx < 0 || cx >= 466) continue;
      pr = pg = pb = pa = 0;
      int32_t total;
      if (shrink) {                        // the source area under this pixel, in 1/256ths
        const int64_t u0 = (int64_t)i * W * 65536 / dw, u1 = (int64_t)(i + 1) * W * 65536 / dw;
        total = 0;
        for (int r = (int)(v0 >> 16); r < H && ((int64_t)r << 16) < v1; r++) {
          const int64_t top = (int64_t)r << 16, bot = top + 65536;
          const int32_t wy = (int32_t)(((bot < v1 ? bot : v1) - (top > v0 ? top : v0)) >> 8);
          for (int c = (int)(u0 >> 16); c < W && ((int64_t)c << 16) < u1; c++) {
            const int64_t lft = (int64_t)c << 16, rgt = lft + 65536;
            const int32_t wx = (int32_t)(((rgt < u1 ? rgt : u1) - (lft > u0 ? lft : u0)) >> 8);
            take(c, r, wy * wx >> 8);
            total += wy * wx >> 8;
          }
        }
      } else {                             // bilinear between four
        int64_t uc = ((int64_t)(2 * i + 1) * W * 65536 / (2 * dw)) - 32768;
        if (uc < 0) uc = 0;
        const int c0 = (int)(uc >> 16), c1 = c0 + 1 < W ? c0 + 1 : c0, fu = (int)((uc >> 8) & 255);
        const int s0 = flip ? W - 1 - c0 : c0, s1 = flip ? W - 1 - c1 : c1;
        if (d[r0 * W + s0] == 0xFF && d[r0 * W + s1] == 0xFF &&
            d[r1 * W + s0] == 0xFF && d[r1 * W + s1] == 0xFF) continue;
        take(c0, r0, (256 - fu) * (256 - fv));
        take(c1, r0, fu * (256 - fv));
        take(c0, r1, (256 - fu) * fv);
        take(c1, r1, fu * fv);
        total = 65536;
      }
      if (total <= 0 || pa * 32 < total) continue;   // under 1/32 covered: leave it
      uint16_t &p = row[cx];
      const int64_t a = (int64_t)pa * 256 / total, k = 256 - a;
      const int r = (int)(((int64_t)pr * 256 / total + k * ((p >> 11) & 31) + 128) >> 8);
      const int g = (int)(((int64_t)pg * 256 / total + k * ((p >> 5) & 63) + 128) >> 8);
      const int b = (int)(((int64_t)pb * 256 / total + k * (p & 31) + 128) >> 8);
      p = (uint16_t)(((r > 31 ? 31 : r) << 11) | ((g > 63 ? 63 : g) << 5) | (b > 31 ? 31 : b));
    }
  }
}

// Draws the HD twin of `lo` so its creature fills (dx, dy, dw, dh) -- the
// rect the low-res creature's painted pixels would have covered. False if
// there is no HD art, and the caller draws the old way.
bool drawThumbHd(const uint8_t *lo, int dx, int dy, int dw, int dh, bool flip, int32_t sil) {
  const uint8_t *hd = thumbHdFor(lo);
  if (!hd || dw <= 0 || dh <= 0 || !gfx->getFramebuffer()) return false;
  uint16_t pal[256];
  for (int i = 0; i < hd[2]; i++) pal[i] = (uint16_t)(hd[3 + i * 2] | (hd[4 + i * 2] << 8));
  blitSmooth(hd + 3 + hd[2] * 2, hd[0], hd[1], pal, flip, sil, dx, dy, dw, dh);
  return true;
}

// drawThumbHd() for a low-res blob drawn at (ox, oy) and scale `s`, the way
// drawThumb() and drawForkThumbFacing() place it: its creature's box lands
// where those would have painted it.
bool drawThumbHdAt(const uint8_t *b, int ox, int oy, int s, bool flip, int32_t sil) {
  if (!thumbHdFor(b)) return false;
  int x0, y0, bw, bh;
  if (!thumbBBox(b, &x0, &y0, &bw, &bh)) return true;   // nothing painted: nothing to draw
  if (flip) x0 = b[0] - x0 - bw;
  return drawThumbHd(b, ox + x0 * s, oy + y0 * s, bw * s, bh * s, flip, sil);
}

// A thumbnail's lowest opaque row + 1: where its feet are, under the padding
// the thumbnails carry, so a creature stands ON its shadow or the horizon.
int forkThumbFeet(const uint8_t *b) {
  const uint8_t w = b[0], h = b[1], n = b[2];
  const uint8_t *d = b + 3 + n * 2;
  for (int r = h - 1; r >= 0; r--)
    for (int c = 0; c < w; c++)
      if (d[r * w + c] != 0xFF) return r + 1;
  return h;
}

void drawForkVisitor() {
  ForkVisitor v;
  int x;
  const uint32_t now = millis();
  if (!forkVisitor(now, &v, &x)) return;
  const uint8_t *th = creatureThumb(v.dex, v.key);
  if (!th) return;   // no art: nobody to see, rather than a walking number
  const int s = FORK_VISIT_SCALE;
  const int bob = ((now / 240) & 1) ? 2 * s : 0;
  const int cy = VISIT_FEET_Y - (forkThumbFeet(th) - th[1] / 2) * s - bob;
  // thumbnails face left: walking right is the mirror image
  drawForkThumbFacing(th, x, cy, s, v.dir > 0);
  char b[16];
  snprintf(b, sizeof(b), "%s%s", v.shiny ? "*" : "", v.name);
  gfx->setTextSize(1);
  gfx->setTextColor(gNight ? UI_INK_NIGHT : UI_INK);
  gfx->setCursor(x - (int)strlen(b) * 3, cy - th[1] * s / 2 - 12);
  gfx->print(b);
}

void forkDrawWeather(uint8_t biome, uint32_t now, bool night) {
  if (!forkFeatures()) return;
  const uint8_t k = forkWeather();
  if (k == FORK_WX_NONE || k == FORK_WX_CLEAR) return;
  const auto dim = [night](uint16_t c) { return night ? lerp565(c, C565(0x0c, 0x12, 0x24), 10, 16) : c; };
  const int sky0 = uiCanvasTop();
  switch (k) {
    case FORK_WX_CLOUDY:
      wxCloudBand(now, dim(C565(0xec, 0xee, 0xf0)), false);
      break;
    case FORK_WX_FOG:   // banks lying over the hills, drifting
      for (int row = 0; row < 3; row++) {
        const int y = HORIZON - 54 + row * 32;
        const int off = (int)((now / (120 + row * 40)) % 466);
        for (int j = -1; j < 2; j++)
          gfx->fillRoundRect(j * 466 + off - row * 90, y, 330, 24, 12, dim(C565(0xdc, 0xe0, 0xe0)));
      }
      break;
    case FORK_WX_RAIN:
      wxCloudBand(now, dim(C565(0x9a, 0xa2, 0xac)), true);
      wxRain(now, 44, dim(C565(0xe0, 0xec, 0xfa)));
      break;
    case FORK_WX_SNOW: {
      wxCloudBand(now, dim(C565(0xe4, 0xe8, 0xec)), true);
      static const uint16_t W[] = { UI_WHITE };
      worldFall(now, 34, sky0, HORIZON + 100, 3, W, 1, 20, true);
      break;
    }
    case FORK_WX_STORM: {
      wxCloudBand(now, dim(C565(0x5a, 0x60, 0x6c)), true);
      wxRain(now, 70, dim(C565(0xc4, 0xd4, 0xe8)));
      if (forkWeatherFlash(now)) {   // the bolt, somewhere new each time
        const uint32_t idx = now / FORK_WX_FLASH_EVERY_MS;
        int x = 70 + (int)(idx * 137 % 320), y = 40 - (sky0 < 0 ? -sky0 / 2 : 0);
        const uint16_t c = C565(0xff, 0xf6, 0xc8);
        for (int seg = 0; seg < 5 && y < HORIZON - 10; seg++) {
          const int nx = x + ((seg + (int)idx) % 2 ? 18 : -14), ny = y + 34;
          for (int t = -1; t <= 1; t++) gfx->drawLine(x + t, y, nx + t, ny, c);
          x = nx;
          y = ny;
        }
      }
      break;
    }
  }
  (void)biome;
}
