// TamaPoke desktop emulator: runs the real sketch, draws the real framebuffer,
// and feeds mouse clicks in as touch events. Serial commands come from stdin.
#include <map>
#include <chrono>
#include <SDL.h>   // sdl2-config puts the SDL2 dir on the include path
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "battle.h"
#include "fork.h"
#include "fork_adv.h"
#include "fork_denrun.h"
#include "fork_tower.h"   // the Battle Tower shots
#include "fork_ritual.h"   // the "ritual" shot picks its type
#include "fork_town.h"     // the cafe shots
#include "fork_fishing.h"   // the park games shots
#include "fork_rhythm.h"
#include "fork_townhit.h"
#include "fork_card.h"     // the trainer-card shots
#include "fork_friends.h"  // the friend shots
#include "fork_held.h"     // the held-item shots
void uiDenOpen(uint8_t what);
extern bool denLobbyRaid;
void uiDenShowTurn(const DenTurn &t);
#include "link_radio.h"
#include "phone_net.h"   // android/app/src/main/cpp: the app's own UDP transport
#include "audio.h"
void openJukebox();
// ANDROID FORK: trainer cards (fork_cardui.h)
extern bool studioOpen;
void openCardStudio();
void openCardSheet(const TrainerCard &c, const char *caption, const char *foot);
void uiStudioTabRect(int i, int *x, int *y, int *w, int *h);
void cardStudioTap(int px, int py);
extern uint8_t jukePage;
#include <chrono>
#include <string>
#include <deque>
#include <unistd.h>
#include <sys/select.h>

// --- Arduino runtime globals ---
uint32_t g_seed = 0xC0FFEE;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;

// millis() lives in clock.cpp so the headless tests share it
void FakeESP::restart() { Serial.println("emu: ESP.restart() -> exiting"); exit(0); }

// --- stdin-backed serial ---
static std::deque<std::string> g_lines;
static std::string g_partial;
static void pumpStdin() {
  fd_set fds;
  FD_ZERO(&fds);
  FD_SET(0, &fds);
  struct timeval tv = { 0, 0 };
  while (select(1, &fds, nullptr, nullptr, &tv) > 0) {
    char buf[512];
    ssize_t n = read(0, buf, sizeof(buf));
    if (n <= 0) break;
    for (ssize_t i = 0; i < n; i++) {
      if (buf[i] == '\n') { g_lines.push_back(g_partial); g_partial.clear(); }
      else g_partial += buf[i];
    }
    FD_ZERO(&fds); FD_SET(0, &fds); tv = { 0, 0 };
  }
}
// --- simulating a crash ---
//
// The board keeps its breadcrumb in RTC memory, which survives a panic but not
// a power cycle. A process has no such thing, so the emulator parks the crumb
// in a file beside the save and re-execs itself: the window closes and reopens
// reporting the crash, which is exactly what a player sees.
//
// PANIC is handled HERE and never reaches the firmware, because a serial
// command that fakes a crash has no business existing on real hardware.
static std::string g_crashFile;
void emuSetResetReason(int r);
extern uint32_t gCrumbMagic, gCrumbScreen, gCrumbHeap;
static char **g_argv = nullptr;

static void crashArmAndReexec(int reason) {
  FILE *f = fopen(g_crashFile.c_str(), "wb");
  if (f) {
    fprintf(f, "%d %u %u %u\n", reason, gCrumbMagic, gCrumbScreen, gCrumbHeap);
    fclose(f);
  }
  printf("\nemu: simulating a %s -- restarting the way the board would\n\n",
         reason == ESP_RST_PANIC ? "PANIC" : "TASK WATCHDOG");
  fflush(stdout);
  execv("/proc/self/exe", g_argv);      // linux
  execv(g_argv[0], g_argv);             // macos and anything else
  perror("emu: could not re-exec");
  exit(1);
}

// Reads back what the "crash" left behind, so the firmware's bootReport() sees
// exactly the state a real panic would have left in RTC memory.
static void crashRestore() {
  FILE *f = fopen(g_crashFile.c_str(), "rb");
  if (!f) return;
  unsigned magic = 0, screen = 0, heap = 0; int reason = 0;
  if (fscanf(f, "%d %u %u %u", &reason, &magic, &screen, &heap) == 4) {
    emuSetResetReason(reason);
    gCrumbMagic = magic; gCrumbScreen = screen; gCrumbHeap = heap;
  }
  fclose(f);
  remove(g_crashFile.c_str());
}

// --- a phone's step counter, for trying the fork's Phase 4 with --fork ---
//
// The phone's sensor stands here as a console command: `STEPS <n>` walks n
// steps today. It starts as "not allowed", and the steps page's ask grants it,
// so the permission path can be tried too. Like PANIC it never reaches the
// firmware: the board has no sensor and no such command.
static uint32_t g_fakeSteps = 0;
static uint8_t g_fakeStepsStatus = FORK_STEPS_OFF;
uint32_t rtcEpoch();
static uint8_t fakeTakeSteps(ForkStepBucket *out, uint8_t max) {
  if (!g_fakeSteps || !max || g_fakeStepsStatus != FORK_STEPS_ON) return 0;
  out[0] = ForkStepBucket{ rtcEpoch() / 86400, g_fakeSteps };
  g_fakeSteps = 0;
  return 1;
}
static uint8_t fakeStepsStatus() { return g_fakeStepsStatus; }
static void fakeAskSteps(bool) {
  printf("emu: step counting allowed\n");
  g_fakeStepsStatus = FORK_STEPS_ON;
}

// ...and a charger, for Phase 7's self-care: `CHARGE 1` plugs in, `CHARGE 0`
// unplugs. Never reaches the firmware either.
static bool g_fakeCharging = false;
static bool fakeCharging() { return g_fakeCharging; }

// ...and a place, for Phase 8a's sun and seasons: `--place LAT LON ZONE_HOURS`.
// Without it the emulator knows nowhere, which is the fixed hours, as on a
// phone whose time zone has no coordinates.
static float g_placeLat = 0, g_placeLon = 0;
static int32_t g_placeZone = 0;
static bool fakePlace(float *lat, float *lon, int32_t *zone) {
  *lat = g_placeLat; *lon = g_placeLon; *zone = g_placeZone;
  return true;
}
static void fakeAskBirthday(uint8_t m, uint8_t d) {
  printf("emu: the birthday picker would open at %u/%u (type BDAY M D)\n", (unsigned)m, (unsigned)d);
}
// ...and the phone's network link, for plan step 12e: `--net` plugs in the
// app's own UDP transport (phone_net.cpp), so two emulators -- or an emulator
// and a phone -- can fight a LAN battle. There is no NSD here, so a guest joins
// by address: `JOIN 192.168.1.20` on the console, which also answers the LAN
// screen's TYPE AN ADDRESS. Never reaches the firmware.
static void emuNetRole(bool host, const char *name, uint8_t kind) {
  netRole(host, name, kind);
  if (host) {
    char ip[24];
    printf("emu: hosting on %s:%d\n", netMyAddress(ip, sizeof(ip)) ? ip : "?", NET_PORT);
  } else {
    printf("emu: joining: type JOIN <address> on the console\n");
  }
}
static uint8_t emuNetHosts(ForkNetHost *out, uint8_t max) {
  NetHost hs[NET_HOSTS_MAX];
  int n = netHosts(hs, max < NET_HOSTS_MAX ? max : NET_HOSTS_MAX);
  for (int i = 0; i < n; i++) {
    snprintf(out[i].name, sizeof(out[i].name), "%s", hs[i].name);
    snprintf(out[i].addr, sizeof(out[i].addr), "%s", hs[i].addr);
  }
  return (uint8_t)n;
}
static void emuNetAsk(const char *) { printf("emu: type JOIN <address> on the console\n"); }
static bool emuNetMine(char *out, uint8_t n) { return netMyAddress(out, n); }
static void emuNetEnd() { netEnd(); }
// A visit listens on NET_PORT, or on any port when a second emulator on this
// machine already has it: say which, since that is the address to JOIN.
static bool emuVisitBegin(VisitNet *v) {
  if (!netVisitBegin(v)) return false;
  char ip[24];
  printf("emu: open for a visit on %s:%u (the friend types JOIN <that>)\n",
         netMyAddress(ip, sizeof(ip)) ? ip : "127.0.0.1", (unsigned)netVisitPort());
  return true;
}
// The adventure's player number: beside the save, so two emulators with two
// saves are two players and one restarted is the same one (it can rejoin).
static std::string g_idPath = "tamapoke.nvs.id";
static uint32_t emuDeviceId() { return netDeviceId(g_idPath.c_str()); }
static void emuPlugNet() {
  gForkHost.raidBegin = netRaidBegin;
  gForkHost.pvpBegin = netPvpBegin;          // the link room: battle and trade (Phase 15)
  gForkHost.pvpPoll = netPoll;
  gForkHost.pvpEnd = emuNetEnd;
  gForkHost.raidPoll = netRaidPoll;
  gForkHost.raidEnd = emuNetEnd;
  gForkHost.visitBegin = emuVisitBegin;      // the Town's live visits (phase 9)
  gForkHost.visitPoll = netVisitPoll;
  gForkHost.visitEnd = emuNetEnd;
  gForkHost.deviceId = emuDeviceId;
  gLinkRadio.begin = netBegin;
  gLinkRadio.end = emuNetEnd;
  gLinkRadio.up = netUp;
  gLinkRadio.poll = netPoll;
  gForkHost.netRole = emuNetRole;
  gForkHost.netHosts = emuNetHosts;
  gForkHost.netJoin = netJoin;
  gForkHost.netTargeted = netTargeted;
  gForkHost.netLocked = netLocked;
  gForkHost.netAskAddress = emuNetAsk;
  gForkHost.netMyAddress = emuNetMine;
}

// ...and a weather report, for Phase 8b: `--weather WMO TEMP`, or `WX WMO TEMP`
// on the console (`WX OFF` takes it away). The phone's fetch is never made: the
// report is simply there, as the phone's last good fetch would be. Shown only
// once the WEATHER setting is on, as on the phone (--weather turns it on).
static bool g_wxHave = false, g_wxFetching = false;
static uint8_t g_wxWmo = 0;
static int16_t g_wxTemp = 0;
static bool fakeWeather(uint8_t *wmo, int16_t *temp, char *unit) {
  if (!g_wxHave || !g_wxFetching) return false;
  *wmo = g_wxWmo; *temp = g_wxTemp; *unit = 'C';
  return true;
}
static void fakeWeatherFetch(bool on, float lat, float lon) {
  g_wxFetching = on;
  if (on) printf("emu: the phone would fetch the weather for %.1f, %.1f\n", lat, lon);
  else printf("emu: weather fetching stopped\n");
}

// The phone's BACK UP / RESTORE buttons, so a --fork settings screen is laid
// out as the phone's is. The emulator's backup is the console's EXPORT.
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
static void fakeSaveButton() { printf("emu: the phone's backup buttons; use EXPORT / IMPORT here\n"); }
static void fakeCheckUpdate() { printf("emu: CHECK FOR UPDATES (the app asks GitHub)\n"); }
static void fakeFeedback(const char *diag) { printf("emu: SEND FEEDBACK, with:\n%s\n", diag); }

int FakeSerial::available() {
  // intercept the emulator-only commands before the firmware ever sees them
  while (!g_lines.empty()) {
    const std::string &l = g_lines.front();
    if (l.rfind("STEPS ", 0) == 0) {
      g_fakeSteps += (uint32_t)strtoul(l.c_str() + 6, nullptr, 10);
      g_fakeStepsStatus = FORK_STEPS_ON;
      printf("emu: walked; %u steps waiting for the next poll\n", (unsigned)g_fakeSteps);
      g_lines.pop_front();
    }
    else if (l.rfind("CHARGE ", 0) == 0) {
      g_fakeCharging = l[7] == '1';
      printf("emu: %s\n", g_fakeCharging ? "plugged in" : "unplugged");
      g_lines.pop_front();
    }
    else if (l.rfind("BDAY ", 0) == 0) {
      unsigned m = 0, d = 0;
      sscanf(l.c_str() + 5, "%u %u", &m, &d);
      forkSetBirthday((uint8_t)m, (uint8_t)d);
      printf("emu: birthday %u/%u\n", m, d);
      g_lines.pop_front();
    }
    else if (l.rfind("WX ", 0) == 0) {
      unsigned w = 0;
      int t = 0;
      g_wxHave = sscanf(l.c_str() + 3, "%u %d", &w, &t) == 2;
      g_wxWmo = (uint8_t)w; g_wxTemp = (int16_t)t;
      if (g_wxHave) printf("emu: weather code %u, %d C (kind %u)\n", w, t, (unsigned)forkWeatherKind(g_wxWmo));
      else printf("emu: no weather report\n");
      g_lines.pop_front();
    }
    else if (l.rfind("ACC ", 0) == 0) {
      extern Pet pet;
      // ANDROID FORK (--fork): give accessory N and put it on; ACC 0 gives all
      // of them (fork.h section 14). A player earns them; this is for trying them.
      const int a = atoi(l.c_str() + 4);
      if (a == 0) for (uint8_t i = 1; i < FORK_ACC_COUNT; i++) forkAccGive(i);
      else if (a > 0 && a < FORK_ACC_COUNT) { forkAccGive((uint8_t)a); forkAccWear(pet, (uint8_t)a); }
      printf("emu: accessories owned 0x%04x, worn %u\n", (unsigned)forkData.st.accOwned, (unsigned)forkAccWorn(pet));
      g_lines.pop_front();
    }
    else if (l.rfind("BADGE ", 0) == 0) {
      extern Pet pet;
      // `BADGE <region> <trainer> [1]`: win that badge (1 = hard) and save, to
      // reach what a beaten ladder opens (the Tower, rematches) without playing
      // thirteen fights. Trainer 12 is the champion. Never reaches the firmware.
      unsigned r = 0, i = 0, h = 0;
      if (sscanf(l.c_str() + 6, "%u %u %u", &r, &i, &h) >= 2 && r < GYM_REGIONS && i < TRAINER_COUNT) {
        pet.winBadge((uint8_t)r, (uint8_t)i, h != 0);
        printf("emu: badge %u of region %u%s won\n", i, r, h ? " (hard)" : "");
      }
      g_lines.pop_front();
    }
    else if (l.rfind("JOIN ", 0) == 0) {
      printf("emu: %s\n", netJoin(l.c_str() + 5) ? "joining" : "JOIN needs an address, and not while hosting");
      g_lines.pop_front();
    }
    else if (l.rfind("FLICK", 0) == 0) {
      // ANDROID FORK (--fork): the phone's accelerometer as a console command,
      // `FLICK <m/s^2>` -- one jolt that far past 1 g, then still again (fork.h
      // section 9). Default 20, a firm flick. Never reaches the firmware.
      const float d = l.size() > 6 ? (float)atof(l.c_str() + 6) : 20.0f;
      forkMotionSample(0, 0, 9.81f + d, millis());
      forkMotionSample(0, 0, 9.81f, millis());
      printf("emu: flick %.1f\n", d);
      g_lines.pop_front();
    }
    else if (l == "PANIC") { g_lines.pop_front(); crashArmAndReexec(ESP_RST_PANIC); }
    else if (l == "WDT") { g_lines.pop_front(); crashArmAndReexec(ESP_RST_TASK_WDT); }
    else break;
  }
  return g_lines.empty() ? 0 : 1;
}
String FakeSerial::readStringUntil(char) {
  if (g_lines.empty()) return String("");
  String s(g_lines.front());
  g_lines.pop_front();
  return s;
}

// the sketch
void emuSetSpriteDir(const char *);
void startBattle(int16_t dex, uint8_t lvl);
extern Combatant btlYou, btlFoe;
extern uint64_t btlLungeUntil[2], btlHitUntil[2];
extern uint64_t btlEnterUntil[2];   // ANDROID FORK: see the shot below
extern uint8_t btlMenu;
void startTrainerBattle(uint8_t idx, bool hard);
uint8_t currentExploreRegion();
bool startWildBattle(uint8_t region, bool hard);
void onTap(int16_t x, int16_t y);   // the first-boot shots tap their way in
void uiAdvRect(uint8_t what, uint8_t i, int *x, int *y, int *w, int *h);   // advlobby taps START
extern bool exploreOpen, gymOpen, playerOpen, medalsOpen;
extern bool forkExpMode; extern uint8_t forkExpSite;   // ANDROID FORK: the expedition shots
extern bool forkAdvMode;   // ANDROID FORK: the adventure shots
// ANDROID FORK: the box shots (fork_boxui.h)
void forkBoxReset(); void forkBoxGo(uint8_t view, int box); void forkBoxSelectForTest(uint16_t slot);
void forkBoxSetFilter(const char *q, uint32_t types, bool shiny, bool legend, uint8_t lo, uint8_t hi);
bool forkBoxSetName(uint8_t b, const char *name); bool forkBoxSetWall(uint8_t b, int w);
void forkBoxOpenForTrade(); void forkBoxTradeForTest();
#include "inventory.h"
extern bool bagOpen;
extern uint8_t choiceKind; extern uint64_t choiceUntil;   // the choice dialog shots
extern bool resetConfirm, releaseConfirm; extern uint8_t partyDetail; extern uint64_t confirmUntil;   // the other confirm shots
extern uint8_t clockPage;
void openKeyboardFor(uint8_t target);
extern bool galleryDirty;
extern uint8_t galleryRegion;
extern uint8_t gymRegion;
extern bool gymPick, galleryPick;
void galleryOpenEntry(int16_t dex);
int uiRegionRowCenterY(int row);
int uiRegionRowX();
int wavMain(const char *path, const char *demo);
extern bool lanOpen;
extern uint8_t btlMyAct;
extern uint8_t btlTrainGain, btlTrainWhich;
extern bool lanWantHost;
extern bool gShowAllAvatars;
// Unlocks the emulator-only console commands (MAX). The firmware compiles them
// and never sets this; see the note beside it in TamaPoke.ino.
extern bool gEmuDebug;
#define PICK_LAN 0xFF
uint8_t squadCap(uint8_t, bool);
#include "link.h"
#include "fork.h"
extern Link lan;
extern uint32_t sdTransferAt;
extern uint16_t sdTransferFiles;
void emuAdvanceMs(uint32_t ms);
void startLinkBattle();
extern uint8_t playerPage, medalsPage;
extern bool gymHard, pickOpen;
extern uint8_t partyDetail;
extern bool boxOpen; extern uint8_t boxSwapFrom;
extern bool btlNewBadge; extern uint64_t btlWinUntil;
extern uint8_t pickTrainer, pickPage;
void pickDefault(uint8_t cap);
extern bool pickHard;
void startSpeedGame();
void startGame();
void startSack();
void startMemoGame();
extern uint64_t gameOverUntil, sackOverUntil, spdOverUntil; extern uint32_t memoOverAt;
extern bool memoOver;
extern uint8_t gameScore, sackGain, spdGain, memoBest, memoGain;
extern uint16_t sackHits, spdHits;
void setup();
void loop();
void render();
extern Arduino_Canvas *gfx;
extern Pet pet;
extern bool cardOpen, galleryOpen, clockOpen, kbOpen, menuOpen, partyOpen, partyPick, trainOpen, movePickOpen;
extern uint32_t lastInteract;   // ANDROID FORK: the standby shot leaves the phone untouched
void uiStandbyPoll(uint32_t now);
void rtcSetEpoch(uint32_t e);
extern bool evoPickOpen;
extern uint8_t cardPage;

#define PANEL 466
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound;

// --tall H [--inset TOP BOT]: the phone's canvas, so a full-height layout can be
// developed and screenshotted on a desktop (android/PHONE_LAYOUT_PLAN.md). The
// canvas becomes 466 x H and rectangular, exactly as android_main.cpp makes it.
static void setTall(int h, int top, int bot) {
  if (h <= PANEL) return;
  gfx->resize(PANEL, h);
  gPanelH = h;
  gPanelRound = false;
  gInsetTop = top;
  gInsetBot = bot;
  gGfxOriginY = gFrameSquareY = (h - PANEL) / 2;
}

// The bands around a SQUARE frame on a tall canvas are each one colour, the
// commonest in the square's edge row -- what the Android host does.
static uint16_t g_bandTop, g_bandBot;
static uint16_t dominantRow(const uint16_t *row) {
  std::map<uint16_t, int> n;
  uint16_t best = row[0];
  int bestN = 0;
  for (int x = 0; x < PANEL; x++) {
    int c = ++n[row[x]];
    if (c > bestN) { bestN = c; best = row[x]; }
  }
  return best;
}
static void tallBands(const uint16_t *fb) {
  int sq = gFrameSquareY;
  if (gPanelH <= PANEL || sq < 0) return;
  g_bandTop = dominantRow(fb + (size_t)sq * PANEL);
  g_bandBot = dominantRow(fb + (size_t)(sq + PANEL - 1) * PANEL);
}
static uint16_t tallPixel(const uint16_t *fb, int x, int y) {
  int sq = gFrameSquareY;
  if (gPanelH > PANEL && sq >= 0) {
    if (y < sq) return g_bandTop;
    if (y >= sq + PANEL) return g_bandBot;
  }
  return fb[y * PANEL + x];
}

// Headless capture, so the layout can be checked without a display. Writes a
// PPM (no image library needed); convert with `sips -s format png`.
// ANDROID FORK (android/REDESIGN_PLAN.md, part 9): a canvas drawing at a
// phone's own size (--grid W) is written at that size. A square frame's bands
// are continued from its edge rows as above, in grid rows.
static void writePPMGrid(const char *path) {
  const uint16_t *fb = gfx->buffer();
  const int W = gfx->pw, H = gfx->ph;
  FILE *f = fopen(path, "wb");
  if (!f) { fprintf(stderr, "cannot write %s\n", path); return; }
  fprintf(f, "P6\n%d %d\n255\n", W, H);
  int g0 = -1, g1 = -1;
  uint16_t top = 0, bot = 0;
  const int sq = gFrameSquareY;
  if (gPanelH > PANEL && sq >= 0) {
    g0 = gfx->X(sq);
    g1 = gfx->X(sq + PANEL);
    auto dom = [&](int y) {
      std::map<uint16_t, int> n;
      uint16_t best = fb[(size_t)y * W];
      int bestN = 0;
      for (int x = 0; x < W; x++) {
        int c = ++n[fb[(size_t)y * W + x]];
        if (c > bestN) { bestN = c; best = fb[(size_t)y * W + x]; }
      }
      return best;
    };
    top = dom(g0);
    bot = dom(g1 - 1);
  }
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      uint16_t c = fb[(size_t)y * W + x];
      if (g0 >= 0 && y < g0) c = top;
      if (g1 >= 0 && y >= g1) c = bot;
      fputc(((c >> 11) & 31) * 255 / 31, f);
      fputc(((c >> 5) & 63) * 255 / 63, f);
      fputc((c & 31) * 255 / 31, f);
    }
  fclose(f);
}

static void writePPM(const char *path) {
  if (gfx->scaled()) { writePPMGrid(path); return; }
  const uint16_t *fb = gfx->buffer();
  FILE *f = fopen(path, "wb");
  if (!f) { fprintf(stderr, "cannot write %s\n", path); return; }
  fprintf(f, "P6\n%d %d\n255\n", PANEL, gPanelH);
  tallBands(fb);
  for (int i = 0; i < PANEL * gPanelH; i++) {
    int x = i % PANEL, y = i / PANEL, dx = x - 233, dy = y - 233;
    uint16_t c = tallPixel(fb, x, y);
    uint8_t r = ((c >> 11) & 31) * 255 / 31;
    uint8_t g = ((c >> 5) & 63) * 255 / 63;
    uint8_t b = (c & 31) * 255 / 31;
    if (gPanelRound && dx * dx + dy * dy > 233 * 233) { r /= 4; g /= 4; b /= 4; }  // off-panel
    fputc(r, f); fputc(g, f); fputc(b, f);
  }
  fclose(f);
  printf("wrote %s\n", path);
}

static int g_shotHour = -1;   // --hour H: the scene's time of day in a shot
static uint32_t g_shotDay = 0;   // --date YYYY-MM-DD: the day of a shot (fork.h section 11)
static unsigned g_shotBdayM = 0, g_shotBdayD = 0;   // --bday M-D: the player's birthday in a shot
static bool g_shotWeather = false;   // --weather: the setting on, and the fetch already made
static int shotMode(const char *screen, const char *out, int lvl, int iv, int dex) {
  setup();
  for (int i = 0; i < 4; i++) loop();          // let the sketch settle
  bool firstBoot = !strcmp(screen, "starter") || !strcmp(screen, "starterj") ||
                   !strcmp(screen, "region");
  if (pet.awaitingStarter() && !firstBoot) pet.chooseStarter(4);
  if (!strcmp(screen, "egg")) {
    // a few species registered, so the lottery is past the starter case and the
    // region pill has something to switch between
    for (int d = 1; d <= 40; d++) pet.dbgHatchAs(d, false);
    pet.newEgg();
  }
  // dbgHatchAs() clears starterPick, so hatching here would skip the very
  // screen the first-boot shots are trying to photograph.
  if (pet.isEgg() && !firstBoot && strcmp(screen, "egg")) pet.dbgHatchAs(dex, false);
  if (lvl > 0) pet.ageMinutes = (uint32_t)(lvl - 1) * MINUTES_PER_LEVEL;
  if (iv >= 0) {
    pet.ivAtk = pet.ivDef = pet.ivSpe = pet.ivHp = iv;
    pet.trAtk = pet.trMaxAtk(); pet.trDef = pet.trMaxDef(); pet.trSpe = pet.trMaxSpe();
  }
  // The learn prompt is modal and would cover whatever screen was asked for.
  // It started firing for every shot once dex_moves.py gained the cheap early
  // attacks, because a creature now genuinely has moves waiting.
  while (pet.hasLearnOffer()) pet.declineLearn();
  pet.lastSeenEpoch = 1767225600 + 13 * 3600;   // 13:00 daylight for screenshots
  // "region" is step one of the first boot and "starter" is step two, so the
  // second one gets there the way a player does: by tapping a region.
  // Aimed through the chooser's own layout, so it lands at either shape.
  if (!strcmp(screen, "starter")) onTap(uiRegionRowX(), uiRegionRowCenterY(0));   // KANTO
  if (!strcmp(screen, "starterj")) onTap(uiRegionRowX(), uiRegionRowCenterY(1));  // JOHTO
  for (int i = 0; i < 2; i++) loop();          // pick up the sprite for the new species
  if (!strcmp(screen, "main") || !strncmp(screen, "sick", 4) || !strncmp(screen, "eat", 3) || !strcmp(screen, "dance") ||
      !strcmp(screen, "steps") || !strcmp(screen, "stepsoff") || !strcmp(screen, "scrub") ||
      !strcmp(screen, "ritual")) {   // let the hatch/level medal toast expire
    emuSetTimeScale(5000);
    uint32_t t0 = millis();
    while (millis() - t0 < 4500) {}
    emuSetTimeScale(1);
  }
  cardOpen = galleryOpen = clockOpen = kbOpen = false;
  menuOpen = partyOpen = partyPick = trainOpen = movePickOpen = false;
  if (!strcmp(screen, "battle"))      { cardOpen = true; cardPage = 1; }
  else if (!strcmp(screen, "profile")){ cardOpen = true; cardPage = 0; }
  // ANDROID FORK, with --fork: the wardrobe with every accessory owned
  else if (!strcmp(screen, "wardrobe")) {
    extern uint8_t uiCardWardrobePage();
    for (uint8_t a = 1; a < FORK_ACC_COUNT; a++) forkAccBitSet(forkData.st, a);
    cardOpen = true; cardPage = uiCardWardrobePage();
  }
  else if (!strcmp(screen, "today"))  { medalsOpen = true; medalsPage = 0; }
  else if (!strcmp(screen, "medals") || !strcmp(screen, "medals2")) {
    pet.medals = 0x5B; pet.totalMedals = 12; medalsOpen = true; medalsPage = 1;
  }
  else if (!strcmp(screen, "progress")){cardOpen = true; cardPage = 4; }
  else if (!strcmp(screen, "gallery")) {
    // The grid is static and guarded by galleryDirty, so setting galleryOpen
    // alone leaves the screenshot black -- the real UI sets both.
    galleryOpen = true;
    galleryDirty = true;
    for (int d = 1; d <= 200; d++) pet.dbgHatchAs(d, false);
  }
  else if (!strcmp(screen, "gallery2")) {   // the second region
    galleryOpen = true;
    galleryDirty = true;
    galleryRegion = 1;
    for (int d = 1; d <= 200; d++) pet.dbgHatchAs(d, false);
  }
  else if (!strcmp(screen, "settings")) {
    extern uint8_t clockPage;
    clockOpen = true; clockPage = 0;
  }
  else if (!strcmp(screen, "clock")) {
    extern uint8_t clockPage;
    clockOpen = true; clockPage = 1;
  }
  else if (!strcmp(screen, "game")) {
    extern uint8_t clockPage;
    clockOpen = true; clockPage = 2; levelSpeedSet(20); farewellLevelSet(60);
  }
  else if (!strcmp(screen, "menu"))    menuOpen = true;
  else if (!strcmp(screen, "jukebox")) {
    pet.tunes = (uint16_t)((1u << TUNE_COUNT) - 1) & ~(1u << TUNE_ROUTE1) & ~(1u << TUNE_WILD);
    openJukebox();
    audioPlayTrack(TUNE_PALLET);
  }
  else if (!strcmp(screen, "jukebox2")) {
    pet.tunes = (uint16_t)((1u << TUNE_COUNT) - 1) & ~(1u << TUNE_WILD);
    openJukebox();
    jukePage = 1;
  }
  else if (!strcmp(screen, "dance")) {
    audioPlayTrack(TUNE_PALLET);
    pet.musicOn = true;
  }
  else if (!strcmp(screen, "steps")) {
    stepCounterSet(true);
    pet.setStepsToday(4321);
  }
  else if (!strcmp(screen, "stepsoff")) {
    stepCounterSet(false);
    pet.setStepsToday(4321);
  }
  // one Pokedex entry, registered; TAMA_SHOT_DEX picks another species
  else if (!strcmp(screen, "dexentry")) {
    galleryOpen = true;
    for (int d = 1; d <= 200; d++) pet.dbgHatchAs(d, false);
    galleryOpenEntry(getenv("TAMA_SHOT_DEX") ? atoi(getenv("TAMA_SHOT_DEX")) : 25);
  }
  else if (!strcmp(screen, "keyboard")) { openKeyboardFor(0); }   // naming the pet
  // ANDROID FORK: the bath scrub and a type ritual, each left idle long enough
  // for the ghost finger (fork_hint.h) to show. TAMA_SHOT_RIT picks the ritual's
  // type (a PkType number) and TAMA_SHOT_MS how long after it began to shoot.
  else if (!strcmp(screen, "scrub") || !strcmp(screen, "ritual")) {
    extern void startBath();
    extern bool uiRitualSparkleAt(int *x, int *y);
    pet.hygiene = 25;
    if (screen[0] == 's') {
      startBath();
    } else {
      forkRitualTestType(getenv("TAMA_SHOT_RIT") ? atoi(getenv("TAMA_SHOT_RIT")) : -1);
      int sx, sy;
      if (uiRitualSparkleAt(&sx, &sy)) onTap(sx, sy);
    }
    const uint32_t wait = getenv("TAMA_SHOT_MS") ? (uint32_t)atoi(getenv("TAMA_SHOT_MS")) : 2300;
    extern void emuAdvanceMs(uint32_t ms);   // the shot's clock does not run by itself
    for (uint32_t t = 0; t < wait; t += 20) { emuAdvanceMs(20); loop(); }
  }
  else if (!strcmp(screen, "helpitems")) {   // ANDROID FORK: the help's items page (section 22)
    extern bool helpOpen; extern uint8_t helpPage;
    helpOpen = true; helpPage = 8;
  }
  else if (!strcmp(screen, "helptown")) {    // ANDROID FORK: the help's town page
    extern bool helpOpen; extern uint8_t helpPage;
    helpOpen = true; helpPage = 9;
  }
  else if (!strcmp(screen, "shop")) {     // ANDROID FORK (fork.h section 22), with --fork
    extern uint8_t bagShop;
    forkData.st.coins = 45;              // enough for some rows and not others
    bagOpen = true; bagShop = 2;
  }
  else if (!strcmp(screen, "bag")) {      // a mixed bag, some of it not usable here
    for (ItemKey k = IT_POKEBALL; k < ITEM_COUNT; k++) bag.add(k, (uint8_t)(k * 3 % 7 + 1));
    bagOpen = true;
  }
  // The choice dialog over the pet screen: RETIRE (with its price, since the
  // shot's creature retires early) and EVOLVE.
  else if (!strcmp(screen, "retire"))  { choiceKind = 3; choiceUntil = deadlineIn(60000); }
  // ANDROID FORK: the sick mark, and the medicine prompt a tap on it opens
  else if (!strcmp(screen, "sick") || !strcmp(screen, "sickask")) {
    forkData.st.sickKey = forkCreatureKey(pet);
    forkData.st.medicine = 2;
    if (!strcmp(screen, "sickask")) { choiceKind = 4; choiceUntil = deadlineIn(60000); }
  }
  else if (!strcmp(screen, "evolveq")) { choiceKind = 1; choiceUntil = deadlineIn(60000); }
  else if (!strcmp(screen, "releaseq")) confirmUntil = deadlineIn(60000);   // the long press on the pet
  else if (!strcmp(screen, "resetq"))  { clockOpen = true; clockPage = 0; resetConfirm = true; }
  else if (!strcmp(screen, "train"))   trainOpen = true;
  else if (!strcmp(screen, "moves"))   { cardOpen = true; cardPage = 2; }
  else if (!strcmp(screen, "movepick")) {
    if (lvl <= 1) pet.ageMinutes = 49UL * MINUTES_PER_LEVEL;
    while (pet.hasLearnOffer()) pet.declineLearn();
    movePickOpen = true;
  }
  else if (!strcmp(screen, "evopick")) {
    pet.dbgHatchAs(133, false);
    pet.ageMinutes = 40UL * MINUTES_PER_LEVEL;
    pet.fullness = pet.joy = pet.energy = pet.hygiene = 100;
    evoPickOpen = true;
  }
  else if (!strcmp(screen, "battle2")) { startBattle(9, 50); }
  else if (!strcmp(screen, "wild")) { startWildBattle(currentExploreRegion(), false); }
  else if (!strcmp(screen, "btlmenu")) { startTrainerBattle(3, false); }
  else if (!strcmp(screen, "btlbag") || !strcmp(screen, "btlbag2")) {   // more battle items than one page holds
    for (ItemKey k = IT_POKEBALL; k < ITEM_COUNT; k++) bag.add(k, (uint8_t)(k * 3 % 7 + 1));
    startWildBattle(currentExploreRegion(), false); btlMenu = 3;
    extern uint8_t btlMsgCount; btlMsgCount = 0;   // past "A wild X appeared!"
    extern uint8_t btlBagPage; if (!strcmp(screen, "btlbag2")) btlBagPage = 1;
  }
  else if (!strcmp(screen, "btlflick")) {   // ANDROID FORK: the bag with a ball ready to flick
    for (ItemKey k = IT_POKEBALL; k < ITEM_COUNT; k++) bag.add(k, (uint8_t)(k * 3 % 7 + 1));
    forkMotionSample(0, 0, 9.81f, millis());   // a phone with a sensor
    startWildBattle(currentExploreRegion(), false); btlMenu = 3;
    extern uint8_t btlMsgCount; btlMsgCount = 0;
  }
  else if (!strcmp(screen, "btlswitch")) { startTrainerBattle(3, false); btlMenu = 2; }
  else if (!strcmp(screen, "btlmoves")) { startTrainerBattle(3, false); btlMenu = 1; }
  else if (!strcmp(screen, "btlbag")) {   // the battle bag: medicine (balls need a wild foe)
    for (ItemKey k = IT_POKEBALL; k <= IT_FULLHEAL; k++) bag.add(k, 3);
    startTrainerBattle(3, false);
    btlMenu = 3;
  }
  else if (!strcmp(screen, "battleanim")) {
    startBattle(9, 50);
    btlFoe.hp = btlFoe.maxHp / 3;      // bar mid-drain
    btlLungeUntil[0] = deadlineIn(130); // you mid-lunge
    btlHitUntil[1] = deadlineIn(300);  // foe flinching
  }
  else if (!strncmp(screen, "eat", 3) && screen[3] >= '0' && screen[3] <= '3') {   // eatN_MS: item N, MS in
    onTap(92, 352);                               // open the picker...
    onTap(101 + (screen[3] - '0') * 66 + 30, 268); // ...and pick the item (FEED_MENU_Y=236..300)
    usleep((screen[4] == '_' ? atoi(screen + 5) : 0) * 1000);
  }
  else if (!strcmp(screen, "explore")) exploreOpen = true;
  // ANDROID FORK (android/TOWN_PLAN.md), with --fork: the town map, the pet
  // inside place N after an outing there, and the shop opened at the Mart.
  else if (!strcmp(screen, "town")) { extern void townOpenMap(); townOpenMap(); }
  // the stamp card, with a few stamps earned (phase 6)
  else if (!strcmp(screen, "stamps")) {
    extern void stampsShow();
    gTown.visits[TOWN_MART] = 12; gTown.martBuys = 2; gTown.visits[TOWN_CAFE] = 3; gTown.treats = 4;
    gTown.visits[TOWN_PARK] = 2; gTown.fetches = 11; gTown.met[0] = 0x7E;
    stampsShow();
  }
  else if (!strcmp(screen, "martshop")) {
    extern void townShowPlace(uint8_t); extern void townOpenShop();
    townShowPlace(0); townOpenShop();
  }
  // The cafe (phase 3): its menu open with coins to spend, the moment after
  // eating its favourite treat (found just then, so the chip shows), and the
  // creature's card once it is known.
  else if (!strcmp(screen, "cafemenu") || !strcmp(screen, "cafetreat") || !strcmp(screen, "cafecard")) {
    extern void townShowPlace(uint8_t); extern void townTap(int16_t, int16_t);
    extern bool uiTownHit(uint8_t, uint8_t, int *, int *, int *, int *);
    extern void renderTown();
    forkData.st.coins = 120;
    townShowPlace(TOWN_CAFE);
    int x, y, w, h;
    renderTown();
    if (uiTownHit(TWH_ORDER, 0, &x, &y, &w, &h)) townTap(x + w / 2, y + h / 2);
    if (strcmp(screen, "cafemenu")) {
      const uint8_t t = tasteFromIVs(pet.ivAtk, pet.ivDef, pet.ivSpe, pet.ivHp, pet.shiny);
      const uint8_t f = tasteLikes(t) < FLAVOR_COUNT ? tasteLikes(t) : FLAVOR_SWEET;
      renderTown();
      if (uiTownHit(TWH_TREAT, f, &x, &y, &w, &h)) townTap(x + w / 2, y + h / 2);
    }
    if (!strcmp(screen, "cafecard")) { extern bool townOpen; townOpen = false; cardOpen = true; cardPage = 0; }
  }
  // The park (phase 4): greeting its first wanderer, and the ball in the air.
  else if (!strcmp(screen, "parkhi") || !strcmp(screen, "parkthrow")) {
    extern void townShowPlace(uint8_t); extern void townTap(int16_t, int16_t);
    extern bool uiTownHit(uint8_t, uint8_t, int *, int *, int *, int *);
    extern void renderTown(); extern void townParkRelease(int16_t, int16_t, int16_t, int16_t);
    townShowPlace(TOWN_PARK);
    renderTown();
    int x, y, w, h;
    if (!strcmp(screen, "parkhi")) { if (uiTownHit(TWH_WANDER, 0, &x, &y, &w, &h)) townTap(x + w / 2, y + h / 2); }
    else townParkRelease(150, 640, 330, 600);
  }
  // The park's games (community plan, phase D): the training sheet over the
  // park with their two rows, a bite on the float, a rare catch, a rhythm
  // round nine seconds in with a few notes hit, and a round's result.
  else if (!strcmp(screen, "parkgames") || !strcmp(screen, "fishing") || !strcmp(screen, "fishcatch") ||
           !strcmp(screen, "rhythm") || !strcmp(screen, "parkgameover")) {
    extern void townShowPlace(uint8_t);
    extern FishState &uiParkFishRef(); extern RhythmState &uiParkRhythmRef(); extern void uiParkRewind(uint32_t);
    extern void uiTrainRowRect(int, int *, int *, int *, int *); extern void renderTown();
    townShowPlace(TOWN_PARK);
    renderTown();   // the park under the sheet, as the app has it
    trainOpen = true;
    int x, y, w, h;
    if (!strcmp(screen, "fishing") || !strcmp(screen, "fishcatch")) {
      uiTrainRowRect(4, &x, &y, &w, &h);
      onTap(x + w / 2, y + h / 2);
      FishState &f = uiParkFishRef();
      f.casts = 3; f.score = 3; f.caught = 2;
      f.phase = !strcmp(screen, "fishing") ? FISH_BITE : FISH_RESULT;
      f.result = !strcmp(screen, "fishing") ? FISHRES_NONE : FISHRES_RARE;
      f.phaseMs = 150; f.waitMs = 2000;
    } else if (!strcmp(screen, "rhythm") || !strcmp(screen, "parkgameover")) {
      uiTrainRowRect(5, &x, &y, &w, &h);
      onTap(x + w / 2, y + h / 2);
      RhythmState &r = uiParkRhythmRef();
      uiParkRewind(9000);
      for (uint8_t i = 0; i < r.count && r.notes[i].dueMs < 9000; i++) {
        r.notes[i].state = i % 5 == 3 ? RHY_GOOD : RHY_PERFECT;
        r.score += 2; r.combo++; r.perfects++;
      }
      r.bestCombo = r.combo;
      r.lastJudge = RHY_J_PERFECT; r.lastJudgeMs = 8900; r.lastLane = 1;
      // a PERFECT bursting in the middle lane, a miss fading on the left
      extern void uiParkShotFx(uint8_t, uint8_t, uint32_t);
      extern uint32_t uiParkRhythmNow();
      const uint32_t at = uiParkRhythmNow();
      uiParkShotFx(0, RHY_J_MISS, at - 300);
      uiParkShotFx(1, RHY_J_PERFECT, at - 120);
      if (!strcmp(screen, "parkgameover")) {
        // a round of the notes so far, settled on its card: an A
        extern uint32_t gParkShotOverAge;
        uint8_t judged = 0;
        while (judged < r.count && r.notes[judged].dueMs < 9000) judged++;
        r.count = judged;
        r.goods = 2; r.perfects = (uint8_t)(judged - 2); r.misses = 0;
        r.score = 64; r.endMs = 8000;
        gParkShotOverAge = 2000;
      }
    }
  }
  // The Center (phase 5): a sick pet with today's free cure on offer, and the
  // moment after the cure.
  else if (!strcmp(screen, "centersick") || !strcmp(screen, "centercured")) {
    extern void townShowPlace(uint8_t); extern void townTap(int16_t, int16_t);
    extern bool uiTownHit(uint8_t, uint8_t, int *, int *, int *, int *);
    extern void renderTown();
    forkData.st.sickKey = forkCreatureKey(pet);
    townShowPlace(TOWN_CENTER);
    if (!strcmp(screen, "centercured")) {
      int x, y, w, h;
      renderTown();
      if (uiTownHit(TWH_CURE, 0, &x, &y, &w, &h)) townTap(x + w / 2, y + h / 2);
    }
  }
  // Friends (phase 8): the list with five met, the empty list, and a friend's
  // pet visiting the park, the moment after playing with it. The visitor is
  // chosen by the date, so the shot steps the clock to the next day one comes.
  else if (!strcmp(screen, "friends") || !strcmp(screen, "friendsempty") || !strcmp(screen, "parkfriend")) {
    extern void townOpenMap(); extern void townShowPlace(uint8_t); extern void townTap(int16_t, int16_t);
    extern bool uiTownHit(uint8_t, uint8_t, int *, int *, int *, int *);
    extern void renderTown();
    friendsClear();
    if (strcmp(screen, "friendsempty")) {
      static const char *NM[] = { "MAYA", "KOFI", "RIN", "SOREN", "PIA" };
      static const int16_t LEAD[] = { 25, 133, 4, 258, 393 };
      static const uint8_t PLAYS[] = { 9, 0, 31, 2, 15 };
      const uint32_t day0 = pet.lastSeenEpoch / 86400;
      for (uint8_t i = 0; i < 5; i++) {
        TrainerCard c;
        cardDefaultLook(c, (uint8_t)(i * 3 % TRAINER_BODIES));
        c.tid = 0x1000u + i * 7919u;
        snprintf(c.name, sizeof(c.name), "%s", NM[i]);
        c.banner = (uint8_t)(i * 5 % CARD_COLORS);
        c.base = (uint8_t)((i * 7 + 3) % CARD_COLORS);
        c.title = (uint8_t)(i % CARD_TITLES);
        c.lead = LEAD[i];
        const uint32_t met = day0 - 40 + i * 6;
        const int16_t k = friendMeet(c, 1, met);
        for (uint8_t p = 0; p < PLAYS[i] && k >= 0; p++) friendPlay((uint8_t)k, met + p);
        friendMeet(c, 1, day0 - 10 + i);
      }
    }
    if (!strcmp(screen, "parkfriend")) {
      for (int k = 0; k < 30 && friendVisitor(pet.lastSeenEpoch / 86400) < 0; k++) pet.lastSeenEpoch += 86400;
      townShowPlace(TOWN_PARK);
      renderTown();
      int x, y, w, h;
      if (uiTownHit(TWH_VISITOR, 0, &x, &y, &w, &h)) townTap(x + w / 2, y + h / 2);
    } else {
      townOpenMap();
      renderTown();
      int x, y, w, h;
      if (uiTownHit(TWH_FRIENDS, 0, &x, &y, &w, &h)) townTap(x + w / 2, y + h / 2);
    }
  }
  else if (!strncmp(screen, "town", 4) && screen[4] >= '0' && screen[4] <= '3') {
    extern void townShowPlace(uint8_t); townShowPlace((uint8_t)(screen[4] - '0'));
  }
  // ANDROID FORK (fork.h section 8), meaningful only with --fork: the
  // expedition tab on the volcano, and the pet screen with the creature out.
  else if (!strcmp(screen, "expedition")) { exploreOpen = true; forkExpMode = true; forkExpSite = FORK_EXP_VOLCANO; }
  else if (!strcmp(screen, "away")) forkExpSend(pet, FORK_EXP_COAST, 1, rtcEpoch());
  // ANDROID FORK (android/ROGUELIKE_PLAN.md, phase 8), with --fork: the Deep
  // Den's pages, from a fixed seed so the shots are the same every time. A
  // shot is a picture, not a run: the node under the first step is set to
  // the kind wanted, and the team is filled out with raidMon()'s creatures.
  else if (!strncmp(screen, "den", 3)) {
    exploreOpen = true;
    forkAdvMode = true;
    randomSeed(5);
    gAdv = AdvRun();
    gDen = DenRun();
    if (strcmp(screen, "den")) {
      denStart(1, 20261209u, 0);
      if (strcmp(screen, "denpartner")) {
        denPickPartner(0);
        static const int16_t MATES[3] = { 134, 571, 0 };   // VAPOREON, ZOROARK
        for (uint8_t i = 0; i < 2; i++) {
          DenMember &t = gDen.team[i + 1];
          t.m = AdvMon();
          t.m.dex = MATES[i];
          for (uint8_t k = 0; k < 4; k++) t.m.iv[k] = 15;
          advBuild(t.c, t.m, (uint8_t)(DEN_START_LEVEL + 2), false);
        }
        gDen.dust = 56;
        gDen.charms[0] = 1;
        uint8_t kind = DN_FIGHT;
        if (!strcmp(screen, "dencamp")) kind = DN_CAMP;
        if (!strcmp(screen, "denmart")) kind = DN_MART;
        if (!strcmp(screen, "denevent")) kind = DN_EVENT;
        if (!strcmp(screen, "denalpha") || !strcmp(screen, "denstats")) kind = DN_ALPHA;
        if (!strcmp(screen, "denboss") || !strcmp(screen, "denover")) {
          gDen.floor = DEN_FLOORS - 1;
          gDen.col = 0;
          gDen.phase = DR_MAP;
          denGo(0);
        } else if (strcmp(screen, "denmap")) {
          gDen.map[0][0].kind = kind;
          denGo(0);
        } else {   // the map a few floors down
          for (uint8_t f = 0; f < 3 && gDen.phase == DR_MAP; f++) {
            uint8_t c = 0;
            while (!(denChoices(gDen) >> c & 1)) c++;
            gDen.map[f][c].kind = DN_CAMP;
            denGo(c);
            if (gDen.phase == DR_CAMP) denCamp(DEN_CAMP_DIG);
          }
          while (denLearnAnswer(DEN_LEARN_SKIP)) {}   // a level-up move would cover the map
        }
        if (!strcmp(screen, "denspoils")) {   // a fight won, one hit from the end
          DenTurn t;
          for (int k = 0; k < 30 && gDen.phase == DR_FIGHT; k++) {
            gDen.fight.foe.mon.hp = 1; gDen.fight.foe.shields = 0;
            for (uint8_t m = 0; m < MOVE_SLOTS; m++) if (denRunAct(DEN_ACT_MOVE, m, t)) break;
          }
        }
        if (!strcmp(screen, "denstats") || !strcmp(screen, "denalpha") || !strcmp(screen, "denboss")) {
          DenTurn t;   // a turn in, so the bars and the last line have something to say
          for (uint8_t m = 0; m < MOVE_SLOTS; m++) if (denRunAct(DEN_ACT_MOVE, m, t)) break;
          gDen.fight.team[gDen.fight.active].mon.stage[SI_ATK] = 2;
          gDen.fight.foe.mon.stage[SI_DEF] = -1;
          uiDenShowTurn(t);
        }
        if (!strcmp(screen, "denstats")) uiDenOpen(1);
        if (!strcmp(screen, "denswap")) uiDenOpen(2);
        if (!strcmp(screen, "denover")) denForfeit();
      }
    }
  }
  // ANDROID FORK (fork_adv.h, plan Phase 12c), with --fork: the adventure tab
  // in each phase of a run, which is rolled from a fixed seed so the shots
  // are the same every time. advstage5 is the boss fight.
  else if (!strncmp(screen, "adv", 3)) {
    exploreOpen = true;
    forkAdvMode = true;
    denLobbyRaid = true;   // the raid's lobby, not the Deep Den's (fork_denui.h)
    randomSeed(5);
    gAdv = AdvRun();
    if (!strcmp(screen, "advlobby")) {   // hosting: the loans, the seats, START and the address (needs --net)
      render();
      int x, y, w, h;
      uiAdvRect(1, 0, &x, &y, &w, &h);
      onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
    } else if (strcmp(screen, "adventure")) {
      advStart(RAID_NORMAL, 1);
      if (strcmp(screen, "advloan")) advPickLoan(0);
      if (strcmp(screen, "advloan") && strcmp(screen, "advdoor")) advPickDoor(0);
      if (!strcmp(screen, "advfight")) { RaidTurn t; advTurn(0, false, t); }
      if (!strcmp(screen, "advcatch") || !strcmp(screen, "advstage5") || !strcmp(screen, "advkeep")) {
        for (int s = 0; s < ADV_STAGES; s++) {
          if (gAdv.phase == ADV_DOOR) advPickDoor(0);
          if (gAdv.phase != ADV_FIGHT) break;
          RaidBoss &k = gAdv.battle.boss;   // a shot, not a fight: put it one hit from the end
          k.shields = 0; k.barrier = RAID_BARRIERS_MAX; k.mon.hp = 1;
          for (int t = 0; t < 20 && gAdv.phase == ADV_FIGHT; t++) { RaidTurn r; advTurn(0, false, r); k.mon.hp = k.mon.hp ? 1 : 0; }
          if (!strcmp(screen, "advcatch")) break;
          if (gAdv.phase == ADV_CATCH) advCatch(s == 0);
          if (!strcmp(screen, "advstage5") && gAdv.phase == ADV_FIGHT && gAdv.battle.boss.final) break;
        }
      }
    }
  }
  else if (!strcmp(screen, "gyms")) { gymOpen = true; }
  else if (!strcmp(screen, "gympick")) { gymOpen = true; gymPick = true; }
  else if (!strcmp(screen, "dexpick")) {
    for (int d = 1; d <= 200; d++) pet.dbgHatchAs(d, false);
    galleryOpen = true; galleryPick = true;
  }
  else if (!strcmp(screen, "gymsj")) { gymOpen = true; gymRegion = 1; }
  else if (!strcmp(screen, "gymsh")) { gymOpen = true; gymRegion = 2; }
  // ANDROID FORK, with --fork: the Battle Tower (locked, then open with a run
  // going) and the gym rematches (the ladder, and a rematch's win screen)
  else if (!strcmp(screen, "towerlock") || !strcmp(screen, "tower") || !strcmp(screen, "rematch") ||
           !strcmp(screen, "rmwin")) {
    extern bool gymTower, gymRematch;
    extern void rematchStartBattle(uint8_t idx);
    extern void rematchBattleWon();
    extern bool btlWon, btlOver;
    const bool lock = !strcmp(screen, "towerlock");
    if (!lock) pet.winBadge(0, TRAINER_COUNT - 1, false);
    gymOpen = true;
    if (!strcmp(screen, "tower")) { for (int i = 0; i < 4; i++) towerWin(nullptr); }
    if (lock || !strcmp(screen, "tower")) gymTower = true;
    else { gymRematch = true; gymRegion = 0; }
    if (!strcmp(screen, "rmwin")) {
      rematchStartBattle(0);
      btlWon = btlOver = true;
      rematchBattleWon();
      btlTrainGain = 4; btlTrainWhich = 0;
      btlWinUntil = deadlineIn(60000);
    }
  }
  else if (!strcmp(screen, "lan")) { lanOpen = true; lan.state = LINK_OFF; }
  else if (!strcmp(screen, "transfer")) {
    // a sprite pack mid-stream over USB: transferMode() is a recent PUT
    // (0 means "no transfer", and a shot's clock may still read 0)
    emuAdvanceMs(1);
    sdTransferAt = millis();
    sdTransferFiles = 137;
  }
  else if (!strcmp(screen, "lanpick")) {
    static const int f[]={9,25,143,94,131,3};
    for(int i=0;i<6;i++){ PartyMon m; m.dex=f[i]; m.level=40+i*5;
      m.ivAtk=m.ivDef=m.ivSpe=m.ivHp=25; party.replaceAt(i,m); }
    lanWantHost = true;
    pickTrainer = PICK_LAN; pickHard = false; pickPage = 0;
    pickDefault(squadCap(PICK_LAN, false));
    pickOpen = true;
  }
  else if (!strcmp(screen, "lanlost")) { lanOpen = true; lan.begin(true,"D"); lan.state = LINK_LOST; }
  else if (!strcmp(screen, "lanready") || !strcmp(screen, "lanbattle") ||
           !strcmp(screen, "landone") || !strcmp(screen, "lanwait")) {
    // No radio here, so the pairing is faked at the point the radio would have
    // finished it: both squads present, state READY. Everything past this --
    // layout, the battle screen, the guest's restrictions -- is the real code.
    pet.renameTrainer("DYLAN");
    lan.begin(true, "DYLAN");
    snprintf(lan.peerName, sizeof(lan.peerName), "%s", "MISTY");
    static const int mineDex[] = {9, 25, 143}, theirDex[] = {6, 65, 131};
    for (int i = 0; i < 3; i++) {
      Pet t; t.dbgHatchAs(mineDex[i], false);
      t.ivAtk = t.ivDef = t.ivSpe = t.ivHp = 25;
      t.ageMinutes = 49UL * MINUTES_PER_LEVEL; t.relearnFromLevel();
      PartyMon m; m.dex = mineDex[i]; m.level = 50;
      m.ivAtk = m.ivDef = m.ivSpe = m.ivHp = 25;
      for (int k = 0; k < MOVE_SLOTS; k++) m.moves[k] = t.moves[k];
      party.replaceAt(i, m);
      Combatant mc; combatantFromParty(mc, m);
      LinkMon mine; linkMonFrom(mine, mc); lan.addMon(mine);

      Pet u; u.dbgHatchAs(theirDex[i], false);
      u.ivAtk = u.ivDef = u.ivSpe = u.ivHp = 25;
      u.ageMinutes = 49UL * MINUTES_PER_LEVEL; u.relearnFromLevel();
      Combatant c; combatantFromPet(c, u);
      LinkMon lm; linkMonFrom(lm, c);
      lan.theirs[i] = lm;
    }
    lan.theirsN = 3;
    lan.state = LINK_READY;
    if (!strcmp(screen, "lanbattle")) { startLinkBattle(); }
    else if (!strcmp(screen, "landone")) { lan.state = LINK_DONE; lan.youWon = true; lanOpen = true; }
    else if (!strcmp(screen, "lanwait")) {
      startLinkBattle();
      btlMyAct = LINK_ACT_MOVE(0);      // tapped, rival has not chosen yet
    }
    else lanOpen = true;
  }
  // ANDROID FORK: the phone's box (fork_boxui.h): a box, the list, the search,
  // "move to", name and wallpaper, and the trade room's picker. A filled box 3
  // with a name, a sort of creatures across others, one shiny.
  else if (!strncmp(screen, "bx", 2)) {
    static const int f[] = { 6, 94, 25, 68, 131, 143, 65, 12, 9, 3, 150, 149, 130, 59, 248, 38, 445, 282 };
    for (int i = 0; i < 4; i++) { PartyMon m; m.dex = f[i * 3]; m.level = 30 + i * 8;
      m.ivAtk = m.ivDef = m.ivSpe = m.ivHp = 25; party.replaceAt(i, m); }
    static const uint16_t at[] = { 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 72, 73, 75, 76, 79, 81, 84,
                                   0, 1, 2, 3, 30, 31, 95, 130, 131, 200, 201, 202, 203, 204 };
    for (unsigned i = 0; i < sizeof(at) / sizeof(at[0]); i++) {
      PartyMon m; m.dex = f[(i * 5) % 18]; m.level = 12 + (i * 7) % 80;
      m.ivAtk = m.ivDef = m.ivSpe = m.ivHp = 20; m.shiny = (i == 5 || i == 11);
      if (i == 0) snprintf(m.nick, sizeof(m.nick), "BLAZE");
      party.box[at[i]] = m;
    }
    party.boxSave();
    forkBoxSetName(0, "STARTERS"); forkBoxSetWall(0, 0);
    forkBoxSetName(1, "SHINIES");  forkBoxSetWall(1, 5);
    forkBoxSetName(2, "FIRE-TEAM"); forkBoxSetWall(2, 2);
    forkBoxSetName(3, "WATER");    forkBoxSetWall(3, 1);
    partyOpen = true; boxOpen = true;
    forkBoxReset();
    if (!strcmp(screen, "bxbox"))  { forkBoxGo(0, 2); forkBoxSelectForTest(60); }
    if (!strcmp(screen, "bxlist")) { forkBoxGo(1, 2); }
    if (!strcmp(screen, "bxmove")) { forkBoxGo(0, 2); forkBoxSelectForTest(60); forkBoxGo(2, 2); }
    if (!strcmp(screen, "bxedit")) { forkBoxGo(3, 2); }
    if (!strcmp(screen, "bxfind")) { forkBoxSetFilter("CHAR", 1u << 1, false, false, 10, 100); forkBoxGo(4, 2); }
    if (!strcmp(screen, "bxtrade")) {
      partyOpen = boxOpen = false;
      forkBoxOpenForTrade();
      forkBoxGo(0, 2); forkBoxSelectForTest(61);
      forkBoxTradeForTest();
    }
  }
  else if (!strcmp(screen, "box")) {
    static const int f[]={9,25,143,94,131,3};
    for(int i=0;i<6;i++){ PartyMon m; m.dex=f[i]; m.level=40+i*5;
      m.ivAtk=m.ivDef=m.ivSpe=m.ivHp=25; party.replaceAt(i,m); }
    static const int b[]={6,65,68,143,12,131,94,25};
    for(int i=0;i<8;i++){ PartyMon m; m.dex=b[i]; m.level=30+i*4;
      m.ivAtk=m.ivDef=m.ivSpe=m.ivHp=20; m.shiny=(i==3);
      party.box[i]=m; }
    party.boxSave();
    partyOpen=true; boxOpen=true; boxSwapFrom=1;
  }
  else if (!strcmp(screen, "win")) {
    extern ItemKey btlWinItem;
    startTrainerBattle(2, true);
    btlNewBadge = true; btlWinUntil = deadlineIn(60000); pet.badgesHard = 0x07;
    btlTrainGain = 8; btlTrainWhich = 2; btlWinItem = IT_ULTRABALL;
  }
  else if (!strcmp(screen, "pmon")) {
    Pet t; t.dbgHatchAs(131,false); t.ivAtk=t.ivDef=t.ivSpe=t.ivHp=27;
    t.ageMinutes=53UL*MINUTES_PER_LEVEL; t.relearnFromLevel();
    PartyMon m; m.dex=131; m.level=54; m.shiny=1;
    m.ivAtk=m.ivDef=m.ivSpe=m.ivHp=27; m.trAtk=m.trDef=m.trSpe=40;
    for(int k=0;k<MOVE_SLOTS;k++) m.moves[k]=t.moves[k];
    snprintf(m.nick,sizeof(m.nick),"NESSIE");
    party.replaceAt(0,m);
    partyOpen = true; partyDetail = 1;
  }
  // ANDROID FORK: held items (fork_heldui.h), with --fork. A bag of a few;
  // the pet holds LEFTOVERS; the sheet's NESSIE a FOCUS SASH.
  else if (!strncmp(screen, "held", 4)) {
    heldClear();
    heldAdd(1, 1); heldAdd(3, 2); heldAdd(5, 1); heldAdd(7, 1); heldAdd(10, 1); heldAdd(2, 1);
    heldGive(forkCreatureKey(pet), pet.speciesId, 1);
    if (!strcmp(screen, "heldsheet")) {
      PartyMon m; m.dex = 131; m.level = 54;
      m.ivAtk = m.ivDef = m.ivSpe = m.ivHp = 27;
      Pet t; t.dbgHatchAs(131, false); t.ageMinutes = 53UL * MINUTES_PER_LEVEL; t.relearnFromLevel();
      for (int k = 0; k < MOVE_SLOTS; k++) m.moves[k] = t.moves[k];
      snprintf(m.nick, sizeof(m.nick), "NESSIE");
      party.replaceAt(0, m);
      heldGive(forkKeyOf(27, 27, 27, 27, false), 131, 2);
      partyOpen = true; partyDetail = 1;
    } else if (!strcmp(screen, "heldmoves")) {
      cardOpen = true; cardPage = 2;
    } else if (!strcmp(screen, "heldmart")) {
      extern uint8_t bagShop;
      forkData.st.coins = 75;
      bagOpen = true; bagShop = 3;
    } else {   // heldpick
      extern void heldPickOpenFor(uint32_t key, int16_t dex, const char *name);
      heldPickOpenFor(forkCreatureKey(pet), pet.speciesId, "");
    }
  }
  else if (!strcmp(screen, "pick")) {
    static const int fill[]={9,25,143,94,131,3};
    static const int fill6[]={9,25,143,94,131,3};
    for(int i=0;i<6;i++){ PartyMon m; m.dex=fill6[i]; m.level=40+i*6;
      m.ivAtk=m.ivDef=m.ivSpe=m.ivHp=25; party.replaceAt(i,m); }
    pickTrainer = 7; pickHard = false; pickPage = 0;
    pickDefault(6); pickOpen = true;
  }
  else if (!strcmp(screen, "gymshard")) { gymOpen = true; gymHard = true; pet.badgesHard = 0x03; }
  else if (!strcmp(screen, "speed")) { startSpeedGame(); }
  else if (!strcmp(screen, "game"))  { startGame(); }       // the ball game
  else if (!strcmp(screen, "sack"))  { startSack(); }       // the punching bag
  else if (!strcmp(screen, "memo"))  { startMemoGame(); }   // the type quiz (it took the memory game's place)
  // and their results screens
  else if (!strcmp(screen, "gameover"))  { startGame(); gameScore = 12; gameOverUntil = deadlineIn(4000); }
  else if (!strcmp(screen, "sackover"))  { startSack(); sackHits = 34; sackGain = 3; sackOverUntil = deadlineIn(3500); }
  else if (!strcmp(screen, "speedover")) { startSpeedGame(); spdHits = 21; spdGain = 2; spdOverUntil = deadlineIn(3500); }
  else if (!strcmp(screen, "memoover"))  { startMemoGame(); memoBest = 7; memoGain = 5; memoOver = true; memoOverAt = millis(); }
  else if (!strcmp(screen, "quiz")) { startMemoGame(); }
  else if (!strcmp(screen, "avatars")) {
    pet.renameTrainer("DYLAN");
    playerOpen = true;
    gShowAllAvatars = true;
  }
  else if (!strcmp(screen, "player")) { pet.renameTrainer("DYLAN"); pet.badges = 0xBF; pet.badgesHard = 0x0A; pet.streak = 5; playerOpen = true; }
  else if (!strncmp(screen, "tc", 2)) {   // ANDROID FORK: trainer cards
    pet.renameTrainer("DYLAN"); pet.badges = 0xBF; pet.badgesHard = 0x0A; pet.streak = 5;
    static const int16_t reg[] = { 1, 4, 7, 25, 133, 6, 9, 3, 94, 130, 131, 143, 149, 150, 151,
                                   152, 155, 158, 196, 197, 248, 249, 252, 255, 258, 445 };
    for (int16_t d : reg) pet.dexReg[(d - 1) >> 3] |= (uint8_t)(1u << ((d - 1) & 7));
    pet.dexShinyReg[(6 - 1) >> 3] |= (uint8_t)(1u << ((6 - 1) & 7));
    TrainerCard &c = forkCardEdit();
    cardDefaultLook(c, 0);
    c.banner = 7; c.base = 9; c.pattern = CARD_PAT_DOTS; c.bannerStyle = CARD_BANNER_RIBBON;
    c.title = CARD_TITLE_BADGE;
    const int16_t fav[CARD_FAVS] = { 6, 25, 133, 94, 445, 151 };
    for (int i = 0; i < CARD_FAVS; i++) c.fav[i] = fav[i];
    c.favShiny = 0x3F;
    c.sticker[0] = CARD_STK_STAR; c.spot[0] = 0;
    c.sticker[1] = CARD_STK_BOLT; c.spot[1] = 2;
    c.sticker[2] = CARD_STK_HEART; c.spot[2] = 5;
    snprintf(c.motto, sizeof(c.motto), "GOTTA HATCH EM ALL");
    forkCardSave();
    playerOpen = true;
    if (strcmp(screen, "tcplayer")) openCardStudio();
    int tx, ty, tw, th;
    if (!strcmp(screen, "tccard"))  { uiStudioTabRect(1, &tx, &ty, &tw, &th); cardStudioTap(tx + 4, ty + 4); }
    if (!strcmp(screen, "tcfavs"))  { uiStudioTabRect(2, &tx, &ty, &tw, &th); cardStudioTap(tx + 4, ty + 4); }
    if (!strcmp(screen, "tcextra")) { uiStudioTabRect(3, &tx, &ty, &tw, &th); cardStudioTap(tx + 4, ty + 4); }
    if (!strcmp(screen, "tcsheet")) {
      studioOpen = false;
      TrainerCard o;
      o.tid = 4242; snprintf(o.name, sizeof(o.name), "MAYA");
      cardDefaultLook(o, 4);
      o.banner = 4; o.base = 10; o.pattern = CARD_PAT_CHECKER; o.bannerStyle = CARD_BANNER_SPLIT;
      o.title = CARD_TITLE_SHINY; o.frame = 3; o.dexCount = 612; o.badges = 31;
      const int16_t of[CARD_FAVS] = { 131, 197, 282, 445, 700, 0 };
      for (int i = 0; i < CARD_FAVS; i++) o.fav[i] = of[i];
      o.favShiny = 0x01;
      o.sticker[0] = CARD_STK_SPARKLE; o.spot[0] = 1;
      o.sticker[1] = CARD_STK_CROWN; o.spot[1] = 4;
      snprintf(o.motto, sizeof(o.motto), "SHINE ON");
      openCardSheet(o, "ORIGINAL TRAINER", "RECEIVED 2026-12-11");
    }
  }
  else if (!strcmp(screen, "player2")) {
    pet.renameTrainer("DYLAN");
    pet.badgesX[0] = 0x3F; pet.badgesHardX[0] = 0x05;   // Johto
    playerOpen = true; playerPage = 1;
  }
  else if (!strcmp(screen, "gymfight")) { startTrainerBattle(0, false); }
  else if (!strcmp(screen, "learn")) {
    // fill the four slots, then cross a gate so the offer has to be answered
    pet.relearnFromLevel();
    pet.lastLearnLevel = 0;
    pet.checkLearnGates();
  }
  else if (!strcmp(screen, "party") || !strcmp(screen, "partyfull") || !strcmp(screen, "sheetrelease")) {
    partyOpen = true;
    static const int fill[] = { 6, 25, 149, 94, 143, 131 };
    static const char *nk[] = { "EMBER", "SPARK", "", "SPOOK", "", "" };
    int n = !strcmp(screen, "partyfull") ? 6 : 3;
    for (int i = 0; i < n; i++) {
      PartyMon m;
      m.dex = fill[i]; m.level = 40 + i * 7; m.shiny = (i == 2);
      m.ivAtk = m.ivDef = m.ivSpe = m.ivHp = 25;
      snprintf(m.nick, sizeof(m.nick), "%s", nk[i]);
      party.replaceAt(i, m);
    }
    if (!strcmp(screen, "partyfull")) partyPick = true;
    if (!strcmp(screen, "sheetrelease")) { partyDetail = 1; releaseConfirm = true; }
  }
  else if (!strcmp(screen, "standby")) {   // ANDROID FORK: plugged in and left (fork.h section 11)
    g_fakeCharging = true;
    lastInteract = millis() - FORK_STANDBY_IDLE_MS - 1000;
  }
  else if (strcmp(screen, "main") && strcmp(screen, "region") &&
           strcmp(screen, "starter") && strcmp(screen, "starterj") && strcmp(screen, "egg")) {
    fprintf(stderr, "unknown screenshot: %s\n", screen);
    return 1;
  }
  // ANDROID FORK: a fight on the phone opens with both creatures sliding in;
  // a shot shows the fight, not its first frame. Never set on the board.
  btlEnterUntil[0] = btlEnterUntil[1] = 0;
  if (g_shotBdayM) forkSetBirthday((uint8_t)g_shotBdayM, (uint8_t)g_shotBdayD);
  if (g_shotWeather) forkSetWeather(true);   // which asks the fake host to fetch
  if (g_shotDay) pet.lastSeenEpoch = g_shotDay * 86400 + pet.lastSeenEpoch % 86400;
  if (g_shotHour >= 0) pet.lastSeenEpoch = (pet.lastSeenEpoch / 86400) * 86400 + g_shotHour * 3600;
  if (!strcmp(screen, "standby")) {   // the clock reads the RTC, so it moves there too
    rtcSetEpoch(pet.lastSeenEpoch);
    uiStandbyPoll(millis());
  }
  render();
  writePPM(out);
  // ANDROID FORK (REDESIGN_PLAN part 10f): TAMA_SHOT_BENCH=N redraws the shot N
  // more times after writing it and prints the mean draw time, so a change to
  // the canvas primitives can be timed on the host at the phone's resolution.
  // The picture written is the first frame, before any of this.
  if (const char *b = getenv("TAMA_SHOT_BENCH")) {
    const int n = atoi(b) > 0 ? atoi(b) : 50;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; i++) { galleryDirty = true; render(); }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    fprintf(stderr, "bench %s: %.2f ms a frame over %d\n", screen, ms / n, n);
  }
  return 0;
}

int main(int argc, char **argv) {
  int scale = 2;
  g_argv = argv;
  const char *save = "tamapoke.nvs";
  const char *shot = nullptr, *shotOut = "shot.ppm";
  const char *wav = nullptr, *demo = nullptr;
  int shotLvl = 0, shotIv = -1, shotDex = 6;
  int tallH = 0, insetTop = 0, insetBot = 0, gridW = 0;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--fast") && i + 1 < argc) emuSetTimeScale(atoi(argv[++i]));
    else if (!strcmp(argv[i], "--save") && i + 1 < argc) { save = argv[++i]; g_idPath = std::string(save) + ".id"; }
    else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav = argv[++i];
    else if (!strcmp(argv[i], "--demo") && i + 1 < argc) demo = argv[++i];
    else if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
    else if (!strcmp(argv[i], "--out") && i + 1 < argc) shotOut = argv[++i];
    else if (!strcmp(argv[i], "--lvl") && i + 1 < argc) shotLvl = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--iv") && i + 1 < argc) shotIv = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--dex") && i + 1 < argc) shotDex = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--biome") && i + 1 < argc) { extern int8_t gBiomeOverride; gBiomeOverride = (int8_t)atoi(argv[++i]); }
    else if (!strcmp(argv[i], "--sprites") && i + 1 < argc) emuSetSpriteDir(argv[++i]);
    else if (!strcmp(argv[i], "--wipe")) { remove(save); }
    else if (!strcmp(argv[i], "--tall") && i + 1 < argc) tallH = atoi(argv[++i]);
    // ANDROID FORK (REDESIGN_PLAN part 9): draw at a phone's own width, as the
    // app does. Headless shots only; with --tall.
    else if (!strcmp(argv[i], "--grid") && i + 1 < argc) gridW = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--hour") && i + 1 < argc) g_shotHour = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--inset") && i + 2 < argc) { insetTop = atoi(argv[++i]); insetBot = atoi(argv[++i]); }
    // The Android fork's features (fork.h), which only the phone app turns on.
    // Off by default, and make_screens.sh never passes it, so the board's
    // screenshots are unaffected.
    else if (!strcmp(argv[i], "--fork")) {
      forkSetFeatures(true);
      gForkHost.takeSteps = fakeTakeSteps;
      gForkHost.stepsStatus = fakeStepsStatus;
      gForkHost.askSteps = fakeAskSteps;
      gForkHost.charging = fakeCharging;
      gForkHost.askBirthday = fakeAskBirthday;
      gHostSaveBackup = gHostSaveRestore = fakeSaveButton;
      gForkHost.checkUpdate = fakeCheckUpdate;
      gForkHost.sendFeedback = fakeFeedback;
      gForkHost.weather = fakeWeather;
      gForkHost.weatherFetch = fakeWeatherFetch;
    }
    else if (!strcmp(argv[i], "--net")) emuPlugNet();
    else if (!strcmp(argv[i], "--weather") && i + 2 < argc) {
      g_wxHave = true;
      g_wxWmo = (uint8_t)atoi(argv[++i]);
      g_wxTemp = (int16_t)atoi(argv[++i]);
      g_shotWeather = true;
    }
    else if (!strcmp(argv[i], "--place") && i + 3 < argc) {
      g_placeLat = (float)atof(argv[++i]);
      g_placeLon = (float)atof(argv[++i]);
      g_placeZone = (int32_t)(atof(argv[++i]) * 3600);
      gForkHost.place = fakePlace;
    }
    else if (!strcmp(argv[i], "--bday") && i + 1 < argc) {
      sscanf(argv[++i], "%u-%u", &g_shotBdayM, &g_shotBdayD);
    }
    else if (!strcmp(argv[i], "--date") && i + 1 < argc) {
      unsigned y = 0, m = 0, d = 0;
      if (sscanf(argv[++i], "%u-%u-%u", &y, &m, &d) == 3)
        g_shotDay = forkDayNumber((uint16_t)y, (uint8_t)m, (uint8_t)d);
    }
  }
  setTall(tallH, insetTop, insetBot);
  if (gridW > PANEL) {
    if (!shot || tallH <= PANEL) { fprintf(stderr, "--grid needs --shot and --tall\n"); return 2; }
    gfx->setScale(gridW);
    extern bool (*gHiText)(int, const uint8_t *, size_t, int, int, uint16_t);
    extern bool hiTextDraw(int, const uint8_t *, size_t, int, int, uint16_t);
    gHiText = hiTextDraw;   // text from glyphs baked at the grid's size (part 9c)
  }
  // This is the emulator, so the emulator-only console commands are available.
  // Set HERE and nowhere else -- the firmware compiles them and leaves the flag
  // false, which is what keeps both builds compiling the same sources.
  gEmuDebug = true;
  // Audio preview: no SDL, no board -- just a file you can listen to.
  if (wav) return wavMain(wav, demo);
  if (shot) return shotMode(shot, shotOut, shotLvl, shotIv, shotDex);   // headless: no SDL at all
  g_crashFile = std::string(save) + ".crash";
  crashRestore();     // a simulated panic left its breadcrumb here
  nvsLoad(save);

  if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
  SDL_Window *win = SDL_CreateWindow("TamaPoke (emulator)", SDL_WINDOWPOS_CENTERED,
                                     SDL_WINDOWPOS_CENTERED, PANEL * scale, gPanelH * scale,
                                     SDL_WINDOW_ALLOW_HIGHDPI);
  SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB888,
                                       SDL_TEXTUREACCESS_STREAMING, PANEL, gPanelH);

  printf("TamaPoke emulator — click to touch, drag to swipe, hold 3s to release.\n");
  printf("Type serial commands here (STATS, IV 31 31 31 31, EGG 150 1, LVL 73, WIPE...)\n");
  printf("Time scale x%u (suspended while you touch). Ctrl-C or close the window to quit.\n\n",
         emuTimeScale());

  setup();
  forkWeatherSync();   // a saved WEATHER setting starts the (fake) fetch, as the phone does

  bool run = true;
  std::vector<uint32_t> px(PANEL * gPanelH);
  while (run) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT) run = false;
      // Every mouse event pulses the touch INT, the way the CST9217 does on the
      // board. The sketch ignores the panel entirely until that fires.
      else if (e.type == SDL_MOUSEBUTTONDOWN) {
        g_touchX = e.button.x / scale; g_touchY = e.button.y / scale; g_touchDown = true;
        emuFireInterrupt();
      } else if (e.type == SDL_MOUSEBUTTONUP) {
        g_touchDown = false;
        emuFireInterrupt();
      } else if (e.type == SDL_MOUSEMOTION && g_touchDown) {
        g_touchX = e.motion.x / scale; g_touchY = e.motion.y / scale;
        emuFireInterrupt();
      } else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) run = false;
    }
    pumpStdin();
    loop();

    if (gfx && gfx->frameReady) {
      gfx->frameReady = false;
      const uint16_t *fb = gfx->buffer();
      tallBands(fb);
      for (int y = 0; y < gPanelH; y++)
        for (int x = 0; x < PANEL; x++) {
          uint16_t c = tallPixel(fb, x, y);
          uint32_t r = ((c >> 11) & 31) * 255 / 31;
          uint32_t g = ((c >> 5) & 63) * 255 / 63;
          uint32_t b = (c & 31) * 255 / 31;
          // dim what falls outside the round panel: those pixels exist in the
          // framebuffer but are not visible on the real hardware
          int dx = x - 233, dy = y - 233;
          if (gPanelRound && dx * dx + dy * dy > 233 * 233) { r /= 4; g /= 4; b /= 4; }
          px[y * PANEL + x] = (r << 16) | (g << 8) | b;
        }
      SDL_UpdateTexture(tex, nullptr, px.data(), PANEL * 4);
      SDL_RenderCopy(ren, tex, nullptr, nullptr);
      SDL_RenderPresent(ren);
    }
    SDL_Delay(5);
  }

  nvsSave(save);
  printf("\nemu: state saved to %s\n", save);
  SDL_DestroyTexture(tex);
  SDL_DestroyRenderer(ren);
  SDL_DestroyWindow(win);
  SDL_Quit();
  return 0;
}
