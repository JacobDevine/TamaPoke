// TamaPoke on Android: the desktop emulator's platform layer, for a phone.
//
// Same arrangement as tools/emu/main_sdl.cpp -- the firmware sources compile
// UNMODIFIED against the stubs in tools/emu/, and only the edges are replaced:
//
//   window/input   SDL2 (its Android backend), finger events as the touch INT
//   NVS            the emulator's file-backed store, in the app's private dir
//   SD card        the committed web/sprites-*.pak bundles, read in place
//                  out of the APK -- the shared TPK2 parser in host_impl.cpp
//                  does the rest via hostSlurp()
//   RTC            the phone's wall clock (TAMA_HOST_WALLCLOCK)
//   serial         stdout piped to logcat, tag "TamaPoke"
//
// Backgrounding the app is treated as switching the board OFF: the save is
// flushed, and on return the gap goes through Pet::syncClock() -- the offline
// catch-up path with its floors -- exactly as a power cycle would. See
// emuClockSkipGap() in clock.cpp for why the gap must not ALSO reach millis().
#include <SDL.h>
#include <GLES2/gl2.h>   // part 10c: the 16-bit upload into SDL's own texture
#include <jni.h>
#include <android/log.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/resource.h>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <deque>
#include <thread>
#include <chrono>
#include <algorithm>
#include <map>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <string>
#include <vector>
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "dex.h"
#include "pet.h"
#include "rtcbat.h"
#include "save.h"
#include "i18n.h"
#include "phone_save.h"
#include "phone_frame.h"
#include "phone_motion.h"
#include "phone_remind.h"
#include "phone_clock.h"
#include "phone_net.h"
#include "link_radio.h"
#include "fork.h"
#include "fork_i18n.h"

// --- Arduino runtime globals (main_sdl.cpp's twins) ---
uint32_t g_seed = 0xC0FFEE;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;

static std::string g_savePath;

static void saveNow() {
  if (g_savePath.empty()) return;
  // NVS on the board commits key by key; here the whole store is one file, so
  // make that file's replacement atomic. A kill mid-write leaves the old save.
  std::string tmp = g_savePath + ".tmp";
  nvsSave(tmp.c_str());
  if (rename(tmp.c_str(), g_savePath.c_str()) != 0)
    __android_log_print(ANDROID_LOG_ERROR, "TamaPoke", "save: rename failed");
}

// --- calling MainActivity, from this (the SDL) thread ---
static jobject activityRef(JNIEnv **env) {
  *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  return *env ? (jobject)SDL_AndroidGetActivity() : nullptr;
}
static jmethodID activityMethod(JNIEnv *env, jobject act, const char *name, const char *sig) {
  jclass cls = env->GetObjectClass(act);
  jmethodID m = env->GetMethodID(cls, name, sig);
  env->DeleteLocalRef(cls);
  if (!m) {
    env->ExceptionClear();
    __android_log_print(ANDROID_LOG_ERROR, "TamaPoke", "MainActivity.%s%s missing", name, sig);
  }
  return m;
}
// Strings are passed as jstrings built here; ints and longs as they are.
static void callVoid(const char *name, const char *sig, ...) {
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return;
  if (jmethodID m = activityMethod(env, act, name, sig)) {
    va_list ap;
    va_start(ap, sig);
    env->CallVoidMethodV(act, m, ap);
    va_end(ap);
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
  }
  env->DeleteLocalRef(act);
}

// ESP.restart() ends a WIPE, a RESET GAME and a restore. The store holds what
// the next boot must find, so persisting it is what makes each one stick; the
// app then starts afresh, as the board would reboot.
void FakeESP::restart() {
  Serial.println("android: ESP.restart() -> relaunching");
  saveNow();
  callVoid("relaunch", "()V");
  exit(0);
}

// --- serial in: none yet. The board's console is a debug tool; a phone has no
// stdin. Kept as an empty queue so handleSerial() runs its ordinary path.
static std::deque<std::string> g_lines;
int FakeSerial::available() { return g_lines.empty() ? 0 : 1; }
String FakeSerial::readStringUntil(char) {
  if (g_lines.empty()) return String("");
  String s(g_lines.front());
  g_lines.pop_front();
  return s;
}

// --- serial out -> logcat. Serial.printf is std::printf in the stub, and an
// Android process's stdout goes nowhere, so pipe it into the log a line at a time.
static void *logPump(void *fdp) {
  int fd = *(int *)fdp;
  char buf[1024];
  std::string line;
  ssize_t n;
  while ((n = read(fd, buf, sizeof(buf))) > 0) {
    for (ssize_t i = 0; i < n; i++) {
      if (buf[i] == '\n') { __android_log_write(ANDROID_LOG_INFO, "TamaPoke", line.c_str()); line.clear(); }
      else line += buf[i];
    }
  }
  return nullptr;
}
static void redirectStdio() {
  static int fds[2];
  if (pipe(fds) != 0) return;
  setvbuf(stdout, nullptr, _IOLBF, 0);
  setvbuf(stderr, nullptr, _IONBF, 0);
  dup2(fds[1], 1);
  dup2(fds[1], 2);
  pthread_t t;
  pthread_create(&t, nullptr, logPump, &fds[0]);
  pthread_detach(t);
}

// --- sprites: an index over the .pak bundles inside the APK ---
//
// TPAK, little-endian (tools/pack_bundle.py):
//   "TPAK" u16 count, count x { u8 nameLen, name, u32 size }, then the data
// The bundles are stored uncompressed (noCompress in build.gradle), so a seek
// into one is a seek, not a re-inflate from the start.
struct PakEntry { int pak; uint32_t offset, size; };
static std::vector<SDL_RWops *> g_paks;
static std::map<std::string, PakEntry> g_pakIndex;

static bool readExact(SDL_RWops *rw, void *dst, size_t n) {
  return SDL_RWread(rw, dst, 1, n) == n;
}

static void indexPak(const std::string &asset) {
  SDL_RWops *rw = SDL_RWFromFile(asset.c_str(), "rb");
  if (!rw) return;   // this build did not ship the region: it stays locked
  char magic[4];
  uint16_t count = 0;
  if (!readExact(rw, magic, 4) || memcmp(magic, "TPAK", 4) != 0 || !readExact(rw, &count, 2)) {
    SDL_RWclose(rw);
    return;
  }
  std::vector<std::pair<std::string, uint32_t>> names;
  for (uint16_t i = 0; i < count; i++) {
    uint8_t len = 0;
    if (!readExact(rw, &len, 1)) { SDL_RWclose(rw); return; }
    std::string name(len, '\0');
    uint32_t size = 0;
    if ((len && !readExact(rw, &name[0], len)) || !readExact(rw, &size, 4)) { SDL_RWclose(rw); return; }
    names.push_back({ name, size });
  }
  const int pak = (int)g_paks.size();
  g_paks.push_back(rw);
  uint32_t at = (uint32_t)SDL_RWtell(rw);
  for (auto &n : names) {
    g_pakIndex[n.first] = { pak, at, n.second };
    at += n.second;
  }
  printf("android: %s -> %u files\n", asset.c_str(), (unsigned)count);
}

static void indexAllPaks() {
  // Derived from REGIONS, never a second list of region names, which
  // drifts the moment a region is added.
  for (uint8_t r = 0; r < REGION_COUNT; r++) {
    if (r == REGION_ALL) continue;
    std::string name = REGIONS[r].name;
    for (auto &c : name) c = (char)tolower((unsigned char)c);
    indexPak("sprites-" + name + ".pak");
  }
  // The adventure forms (PmdMon::loadForm), packed by tools/pack_forms.py.
  // Not a region, so it unlocks nothing: without it a form draws as its species.
  indexPak("sprites-forms.pak");
  // Upstream's cries (sdLoadCry() in host_impl.cpp), entries "cries/cNNN.adp".
  indexPak("cries.pak");
  // The item icons (tools/gen_item_icons.py), entry "items/items.bin", which
  // the sketch asks for as "mons/../items/items.bin". Optional: not committed.
  indexPak("items.pak");
  // The portraits for card and list icons (tools/pack_portraits.py), entries
  // "mons/portraits.bin" and "mons/formportraits.bin". Without it, sprites.
  indexPak("portraits.pak");
}

// host_impl.cpp asks for "<spriteDir>/pNNN.bin"; spriteDir is "mons", which is
// exactly how the bundles name their entries.
// sdLoadCry() asks for "<spriteDir>/../cries/cNNN.adp", a path the board's SD
// resolves; the index holds plain names, so each "dir/../" is collapsed first.
static std::string collapseDots(std::string p) {
  for (size_t at; (at = p.find("/../")) != std::string::npos;) {
    const size_t seg = p.rfind('/', at ? at - 1 : 0);
    const size_t from = (seg == std::string::npos || seg >= at) ? 0 : seg + 1;
    p.erase(from, at + 4 - from);
  }
  return p;
}

uint8_t *hostSlurp(const std::string &rawPath, uint32_t *size) {
  const std::string path = collapseDots(rawPath);
  auto it = g_pakIndex.find(path);
  if (it == g_pakIndex.end() || it->second.size == 0) return nullptr;
  const PakEntry &e = it->second;
  SDL_RWops *rw = g_paks[e.pak];
  if (SDL_RWseek(rw, e.offset, RW_SEEK_SET) < 0) return nullptr;
  uint8_t *b = (uint8_t *)malloc(e.size);
  if (!b) return nullptr;
  if (!readExact(rw, b, e.size)) { free(b); return nullptr; }
  *size = e.size;
  return b;
}

// The firmware's sdScanRegionArt() (sdmon.cpp), asking the index instead of
// SD_MMC. The probe species come from the same regionArtProbe() in pet.cpp,
// so a region is unlocked here on exactly the evidence a card would need.
void sdScanRegionArt(bool verbose) {
  uint16_t mask = 0;
  for (uint8_t r = 0; r < REGION_COUNT; r++) {
    if (r == REGION_ALL) continue;
    bool all = true;
    for (int i = 0; i < 3 && all; i++) {
      int16_t probe = regionArtProbe(r, (uint8_t)i);
      if (!probe) { all = false; break; }
      char path[24];
      snprintf(path, sizeof(path), "mons/p%03u.bin", (unsigned)probe);
      if (!g_pakIndex.count(path)) all = false;
    }
    if (all) mask |= (uint16_t)(1u << r);
    if (verbose) printf("art: %-6s %s\n", REGIONS[r].name, all ? "yes" : "NO (pack not in this build)");
  }
  gRegionArt = mask;
}

// --- the battery: the phone's own, read through SDL (host_impl.cpp leaves
// these to us under TAMA_HOST_BATTERY). Polled at most every 30 s.
static int g_batPct = -1;
static bool g_batChg = false;
static void batRefresh() {
  static uint32_t last = 0;
  if (last && SDL_GetTicks() - last < 30000) return;
  last = SDL_GetTicks();
  int pct = -1;
  SDL_PowerState st = SDL_GetPowerInfo(nullptr, &pct);
  g_batPct = (st == SDL_POWERSTATE_NO_BATTERY || st == SDL_POWERSTATE_UNKNOWN) ? -1 : pct;
  g_batChg = st == SDL_POWERSTATE_CHARGING || st == SDL_POWERSTATE_CHARGED;
}
int batPercent() { batRefresh(); return g_batPct; }
bool batCharging() { batRefresh(); return g_batChg; }

// --- the sketch ---
void emuSetSpriteDir(const char *);
void emuClockSkipGap();
void setup();
void loop();
uint8_t uiCurrentScreen();
void uiBackKey();
extern const char *const SCREEN_NAME[];
extern Arduino_Canvas *gfx;
extern Arduino_CO5300 *panel;   // its brightness: 0 is the screen switched off
extern Pet pet;
void flushBeforePowerLoss(const char *why);
void render();

#define PANEL 466
// The panel's shape, owned by the sketch (TamaPoke.ino § "the panel's shape").
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound;

// The system UI's insets, in physical pixels, read from MainActivity (which
// takes them off the window's display cutout). They arrive after the window is
// laid out, so this is polled rather than read once.
static void readInsets(int *top, int *bot) {
  *top = *bot = 0;
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject activity = (jobject)SDL_AndroidGetActivity();
  if (!env || !activity) return;
  jclass cls = env->GetObjectClass(activity);
  jfieldID ft = env->GetStaticFieldID(cls, "insetTop", "I");
  jfieldID fb = env->GetStaticFieldID(cls, "insetBottom", "I");
  if (ft && fb) {
    *top = env->GetStaticIntField(cls, ft);
    *bot = env->GetStaticIntField(cls, fb);
  } else {
    env->ExceptionClear();
  }
  env->DeleteLocalRef(cls);
  env->DeleteLocalRef(activity);
}

// --- touch: every state is held long enough to be SEEN ---
//
// handleTouch() polls the panel at most every 20 ms ("50 Hz is plenty for a
// finger") and this loop runs at vsync, ~16 ms. A quick tap delivers DOWN and
// UP inside one SDL_PollEvent batch; applied together, or even one frame apart,
// the press can fall between two polls and the tap simply vanishes. Found with
// `adb shell input tap`, whose press lasts ~17 ms -- a brisk finger is no slower.
// The board never needed this: the CST9217 reports a physical finger, which
// cannot be that brief.
//
// So every touch goes through one queue, and each event carries how long the
// PREVIOUS one must have been visible before it may replace it. A real finger's
// motion waits for nothing; a press change waits TOUCH_HOLD_MS, comfortably over
// the poll interval. One queue, one timing rule -- the Back button's drag below
// first shipped as its own per-frame script and failed for exactly this reason.
#define TOUCH_HOLD_MS 45
struct TouchEv { int x, y; int8_t press; uint16_t afterMs; };   // press: 1 down, 0 up, -1 move
static std::deque<TouchEv> g_touchQ;
// Part 10h: the main thread pushes, the sketch's thread applies.
static std::mutex g_touchMu;

static void touchApply() {
  static uint32_t lastApplied = 0;
  std::lock_guard<std::mutex> lk(g_touchMu);
  while (!g_touchQ.empty()) {
    const TouchEv t = g_touchQ.front();
    if (millis() - lastApplied < t.afterMs) break;
    g_touchQ.pop_front();
    lastApplied = millis();
    g_touchX = t.x; g_touchY = t.y;
    if (t.press == 1) g_touchDown = true;
    else if (t.press == 0) g_touchDown = false;
    emuFireInterrupt();   // the sketch ignores the panel until INT fires
    if (t.afterMs) break;   // a timed event gets at least one loop() to itself
  }
}

// --- the system back button ---
//
// Back leaves the screen; it never turns a page. It used to be played in as a
// downward drag, but on a rectangle a down-swipe pages back first
// (uiSwipePage), so Back on a Pokedex's third view would have shown the second.
// uiBackKey() is the down-swipe's BACK path with the finger's wake rules. On
// the main screen there is nothing to back out of, so Back does what it does in
// any Android app and sends the task to the background.
// Frame timing per screen (REDESIGN_PLAN part 10a). Every loop pass is
// counted; a pass that uploaded a new frame also counts as a FRAME and adds
// its conversion and upload. "present" is RenderCopy..RenderPresent, which
// includes waiting for vsync, so it is a ceiling on GPU cost, not a measure;
// it is reported for frame passes and for the passes between them. "frame
// pass" is the wall time from the end of the previous pass to the end of one
// that showed a new frame.
// "draw" is the sketch's loop() plus an early render(); on a pass with no new
// frame it is mostly the game ticking, so it is averaged over frames only.
struct FrameStat {
  int passes = 0, frames = 0;
  double ms = 0;   // wall time spent on this screen
  double draw = 0, conv = 0, up = 0, pres = 0, presFrame = 0, wallFrame = 0;
  double maxDraw = 0, maxConv = 0, maxUp = 0, maxGap = 0;
  double rows = 0;          // share of the grid's rows uploaded, summed over frames (10b)
  int still = 0;            // frames whose pixels had not changed: nothing uploaded
  int skipped = 0;          // passes that did not present at all (10b)
  int presIdle = 0;         // passes between frames that did present
  uint64_t lastFrame = 0;   // ms of the previous new frame, for the gap
  int gaps[4] = {};         // gaps <= 20 / <= 29 / <= 40 / longer (under 1 s)
};
static std::map<std::string, FrameStat> gFrameStats;
static uint32_t gFrameStatsSince = 0;
// Part 10h: display passes the sketch's thread could not keep up with (it was
// still busy when the next was asked for), and passes it skipped drawing.
static std::atomic<int> gSkMissed{ 0 }, gSkNoDraw{ 0 };

static void frameStatsAdd(const char *screen, bool frame, double wall, double draw,
                          double conv, double up, double pres, double rows, bool presented) {
  FrameStat &s = gFrameStats[screen];
  s.passes++;
  s.ms += wall;
  if (!presented) s.skipped++;
  if (!frame) { if (presented) { s.pres += pres; s.presIdle++; } return; }
  s.rows += rows;
  if (rows <= 0) s.still++;
  s.presFrame += pres;
  s.wallFrame += wall;
  const uint64_t now = SDL_GetTicks();
  if (s.lastFrame && now - s.lastFrame < 1000)   // longer is idle, not a stall
  {
    const uint64_t g = now - s.lastFrame;
    s.maxGap = std::max(s.maxGap, (double)g);
    s.gaps[g <= 20 ? 0 : g <= 29 ? 1 : g <= 40 ? 2 : 3]++;
  }
  s.lastFrame = now;
  s.frames++;
  s.draw += draw; s.conv += conv; s.up += up;
  s.maxDraw = std::max(s.maxDraw, draw);
  s.maxConv = std::max(s.maxConv, conv);
  s.maxUp = std::max(s.maxUp, up);
}

static void frameStatsReport(int gw, int gh) {
  const uint32_t now = SDL_GetTicks();
  if (!gFrameStatsSince) gFrameStatsSince = now;
  if (now - gFrameStatsSince < 10000) return;
  for (auto &kv : gFrameStats) {
    const FrameStat &s = kv.second;
    if (!s.frames) continue;
    const double secs = s.ms / 1000.0;
    printf("android: frames %s %dx%d: %d in %.1fs (%.1f fps, %d passes) draw %.1f (worst %.1f) "
           "convert %.1f (worst %.1f) upload %.1f (worst %.1f) present %.1f (idle pass %.1f) "
           "frame pass %.1f ms, worst gap %.0f ms, gaps %d/%d/%d/%d (<=20/<=29/<=40/more), "
           "rows uploaded %.0f%% (%d unchanged), %d passes not presented, sketch %d passes behind, %d undrawn\n",
           kv.first.c_str(), gw, gh, s.frames, secs, s.frames / secs, s.passes,
           s.draw / s.frames, s.maxDraw, s.conv / s.frames, s.maxConv,
           s.up / s.frames, s.maxUp, s.presFrame / s.frames,
           s.presIdle ? s.pres / s.presIdle : 0.0, s.wallFrame / s.frames, s.maxGap,
           s.gaps[0], s.gaps[1], s.gaps[2], s.gaps[3],
           100.0 * s.rows / s.frames, s.still, s.skipped, gSkMissed.load(), gSkNoDraw.load());
  }
  gSkMissed = 0; gSkNoDraw = 0;
  gFrameStats.clear();
  gFrameStatsSince = now;
}

static bool onMainScreen() { return !strcmp(SCREEN_NAME[uiCurrentScreen()], "main"); }

static void moveTaskToBack() {
  JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
  jobject activity = (jobject)SDL_AndroidGetActivity();
  if (!env || !activity) return;
  jclass cls = env->GetObjectClass(activity);
  jmethodID m = env->GetMethodID(cls, "moveTaskToBack", "(Z)Z");
  if (m) env->CallBooleanMethod(activity, m, JNI_TRUE);
  env->DeleteLocalRef(cls);
  env->DeleteLocalRef(activity);
}

// --- the speaker ---
//
// audio.cpp runs here unchanged: its task renders 16 kHz stereo and writes it
// to "I2S", which audio_host/ESP_I2S.h hands to hostAudioWrite(). On the board
// the write blocks on the codec's DMA; here it blocks while the device already
// holds AUDIO_AHEAD_MS, which paces the task the same way. Short, because an
// effect cuts into the music only after what is already queued has played;
// long enough to ride out the audio thread being scheduled late.
#define AUDIO_RATE 16000        // audio.cpp's SAMPLE_RATE and gbsynth's GB_RATE
#define AUDIO_AHEAD_MS 60
// What lies past SDL's queue before a sound is heard, LESS how long a drawn
// frame takes to reach the glass -- the notes are drawn at the round's time
// but shown a few frames later, so the music is held back by the difference.
// Neither can be asked for from SDL2, and modelling it went wrong twice: the
// AudioTrack's latency as dumpsys reports it (126 ms), with and without SDL's
// device buffer on top, had the sound 101 and then 68 ms AHEAD of the notes.
//
// So it is MEASURED on the S24, with tools/rhythm_sync.py over a scrcpy
// recording of a real round: 126 - 68 = 58. Each recording held its offset to
// within 4 ms over the whole round, so it is a constant, not drift. At 58 the
// sound was on the notes at the mixer and 50 ms after them through the phone's
// microphone, which adds its own input delay; +20 puts the speaker in the
// middle of that, and the owner chose it by ear. Re-measure after changing the
// audio path; another phone differs, and the rhythm game learns the rest from
// the player's own taps (fork_parkgameui.h).
#define AUDIO_TRACK_MS 78
static SDL_AudioDeviceID g_audioDev = 0;

static void audioOpen() {
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
    __android_log_print(ANDROID_LOG_WARN, "TamaPoke", "no audio: %s", SDL_GetError());
    return;
  }
  SDL_AudioSpec want = {}, have = {};
  want.freq = AUDIO_RATE;
  want.format = AUDIO_S16SYS;
  want.channels = 2;
  want.samples = 512;
  want.callback = nullptr;   // queued, not pulled: the task pushes, as to I2S
  // No allowed changes: SDL converts to whatever the phone's output really is.
  g_audioDev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
  if (!g_audioDev) {
    __android_log_print(ANDROID_LOG_WARN, "TamaPoke", "no audio device: %s", SDL_GetError());
    return;
  }
  // SDL's OpenSL ES and AAudio paths both hold two device buffers
  SDL_PauseAudioDevice(g_audioDev, 0);
}

uint32_t hostAudioLatencyMs() {
  if (!g_audioDev) return 0;
  const uint32_t queued = SDL_GetQueuedAudioSize(g_audioDev) * 1000u / (AUDIO_RATE * 4);
  return queued + AUDIO_TRACK_MS;
}

size_t hostAudioWrite(const uint8_t *data, size_t length) {
  if (!g_audioDev) {
    // No device: keep the task's timing anyway, or it would spin.
    std::this_thread::sleep_for(std::chrono::microseconds((uint64_t)(length / 4) * 1000000 / AUDIO_RATE));
    return length;
  }
  const Uint32 ahead = AUDIO_RATE * 4 * AUDIO_AHEAD_MS / 1000;
  while (SDL_GetQueuedAudioSize(g_audioDev) > ahead) SDL_Delay(4);
  SDL_QueueAudio(g_audioDev, data, (Uint32)length);
  return length;
}

// Backgrounded is switched off: nothing plays, and what was queued is dropped
// rather than heard as a stale fragment on return. A paused device does not
// drain, so the task simply blocks in hostAudioWrite() until it resumes.
static void audioPause(bool off) {
  if (!g_audioDev) return;
  SDL_PauseAudioDevice(g_audioDev, off ? 1 : 0);
  if (off) SDL_ClearQueuedAudio(g_audioDev);
}

// --- the save backup (phone_save.h): the console's EXPORT, as a file ---
//
// The settings screen's BACK UP and RESTORE call these (gHostSaveBackup and
// gHostSaveRestore in the sketch). The share sheet and the file picker are
// MainActivity's; everything that reads or changes the save happens here, on
// the game's own thread. What the UI thread hands back is only queued.
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
extern bool saveInhibited;
static_assert(LANG_ES == 0 && LANG_EN == 1 && LANG_FR == 2 && LANG_DE == 3 && LANG_IT == 4 &&
              LANG_PT == 5 && LANG_NL == 6 && LANG_COUNT == 7,
              "MainActivity.LANGS lists the languages in this order");
enum { TOAST_BACKUP_FAILED, TOAST_NOT_A_SAVE, TOAST_RESTORE_FAILED, TOAST_NOT_KEPT };   // MainActivity.toast()
static void toast(int which) { callVoid("toast", "(II)V", (jint)gLang, (jint)which); }

static void hostSaveBackup() {
  flushBeforePowerLoss("backup");   // what is on screen is what is backed up
  std::string text, why;
  if (!tpsaveExport(&text, &why)) {
    printf("backup: FAILED: %s\n", why.c_str());
    toast(TOAST_BACKUP_FAILED);
    return;
  }
  const std::string name = tpsaveFileName(pet.trainerName, rtcEpoch());
  printf("backup: %s, %u bytes of text\n", name.c_str(), (unsigned)text.size());
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return;
  if (jmethodID m = activityMethod(env, act, "shareBackup", "(Ljava/lang/String;Ljava/lang/String;I)V")) {
    jstring jn = env->NewStringUTF(name.c_str()), jt = env->NewStringUTF(text.c_str());
    env->CallVoidMethod(act, m, jn, jt, (jint)gLang);
    env->DeleteLocalRef(jn);
    env->DeleteLocalRef(jt);
  }
  env->DeleteLocalRef(act);
}

static void hostSaveRestore() { callVoid("pickRestore", "()V"); }

// Settings' CHECK FOR UPDATES: Updater.checkNow(), past the hourly limit.
static void hostCheckUpdate() { callVoid("checkForUpdateNow", "(I)V", (jint)gLang); }

// Settings' SEND FEEDBACK: MainActivity.sendFeedback(), with the game's lines.
static void hostSendFeedback(const char *diag) {
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return;
  if (jmethodID m = activityMethod(env, act, "sendFeedback", "(ILjava/lang/String;)V")) {
    jstring jd = env->NewStringUTF(diag ? diag : "");
    env->CallVoidMethod(act, m, (jint)gLang, jd);
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
    env->DeleteLocalRef(jd);
  }
  env->DeleteLocalRef(act);
}

// A minigame hit (gameBuzz() in the sketch): MainActivity.haptic().
extern void (*gHostHaptic)(uint8_t kind);
static void hostHaptic(uint8_t kind) { callVoid("haptic", "(I)V", (jint)kind); }

static std::mutex g_restoreMu;
static std::string g_restoreText;
static bool g_restoreOffered = false, g_restoreConfirmed = false;
static std::vector<uint8_t> g_restoreBlob;   // verified, waiting for the player's yes

extern "C" JNIEXPORT void JNICALL
Java_org_tamapoke_app_MainActivity_nativeRestoreOffered(JNIEnv *env, jclass, jstring text) {
  const char *c = text ? env->GetStringUTFChars(text, nullptr) : nullptr;
  std::lock_guard<std::mutex> lock(g_restoreMu);
  g_restoreText = c ? c : "";
  g_restoreOffered = true;
  if (c) env->ReleaseStringUTFChars(text, c);
}
extern "C" JNIEXPORT void JNICALL
Java_org_tamapoke_app_MainActivity_nativeRestoreConfirmed(JNIEnv *, jclass) {
  std::lock_guard<std::mutex> lock(g_restoreMu);
  g_restoreConfirmed = true;
}

// Once a frame. A picked file is verified BEFORE the player is asked anything:
// the dialog must never offer a restore that would then be refused. A yes keeps
// the current save in Downloads first, and does not go ahead if it could not;
// saveImport() then validates the whole blob again before it touches the store.
static void restorePoll() {
  std::string text;
  bool offered, confirmed;
  {
    std::lock_guard<std::mutex> lock(g_restoreMu);
    offered = g_restoreOffered;
    confirmed = g_restoreConfirmed;
    g_restoreOffered = g_restoreConfirmed = false;
    text.swap(g_restoreText);
  }
  if (offered) {
    std::string why;
    g_restoreBlob.clear();
    if (!tpsaveVerify(text, &g_restoreBlob, &why)) {
      printf("restore: refused: %s\n", why.c_str());
      g_restoreBlob.clear();
      toast(TOAST_NOT_A_SAVE);
      return;
    }
    printf("restore: %u-byte save verified, asking\n", (unsigned)g_restoreBlob.size());
    callVoid("confirmRestore", "(I)V", (jint)gLang);
  }
  if (!confirmed || g_restoreBlob.empty()) return;
  std::vector<uint8_t> blob;
  blob.swap(g_restoreBlob);

  flushBeforePowerLoss("restore");
  std::string cur, why;
  bool kept = false;
  if (tpsaveExport(&cur, &why)) {
    const std::string name = tpsaveFileName(pet.trainerName, rtcEpoch(), "tamapoke-replaced");
    JNIEnv *env;
    if (jobject act = activityRef(&env)) {
      if (jmethodID m = activityMethod(env, act, "keepReplaced", "(Ljava/lang/String;Ljava/lang/String;)Z")) {
        jstring jn = env->NewStringUTF(name.c_str()), jt = env->NewStringUTF(cur.c_str());
        kept = env->CallBooleanMethod(act, m, jn, jt);
        env->DeleteLocalRef(jn);
        env->DeleteLocalRef(jt);
      }
      env->DeleteLocalRef(act);
    }
    printf("restore: current save %s as %s\n", kept ? "kept" : "NOT kept", name.c_str());
  } else {
    printf("restore: could not export the current save: %s\n", why.c_str());
  }
  if (!kept) { toast(TOAST_NOT_KEPT); return; }
  if (!saveImport(blob.data(), blob.size())) {
    printf("restore: saveImport refused it\n");
    toast(TOAST_RESTORE_FAILED);
    return;
  }
  // The creature in RAM is the one just replaced: nothing may write it back
  // between here and the relaunch (the console's IMPORT and WIPE, the same).
  printf("restore: done, relaunching\n");
  saveInhibited = true;
  ESP.restart();
}

// --- the care reminder (phone_remind.h) ---
//
// Scheduled when the app leaves, from the state the absence will start from,
// and cancelled when it comes back. Its words are the game's own: the
// creature's name and statusMsg()'s line for the first need, in the game's
// language.
static void reminderSchedule() {
  StrId need = S_HUNGRY;
  const int32_t mins = remindDelayMinutes(pet, rtcEpoch(), &need);
  if (mins < 0) { callVoid("cancelReminder", "()V"); return; }
#ifdef TAMA_REMIND_NOW
  // A testing build (-Ptamapoke.remindNow=true): whenever a reminder is due at
  // all, post it a few seconds after leaving rather than waiting for it.
  const jlong delayMs = 5000;
#else
  const jlong delayMs = (jlong)mins * 60000;
#endif
  const char *name = pet.nick[0] ? pet.nick
                   : (pet.speciesId > 0 && pet.speciesId <= DEX_COUNT) ? DEX_TBL[pet.speciesId].name : "TamaPoke";
  printf("reminder: %s \"%s\" in %d min, posting in %lld s\n", name, T(need), (int)mins, (long long)delayMs / 1000);
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return;
  if (jmethodID m = activityMethod(env, act, "scheduleReminder", "(JLjava/lang/String;Ljava/lang/String;)V")) {
    jstring jn = env->NewStringUTF(name), jt = env->NewStringUTF(T(need));
    env->CallVoidMethod(act, m, delayMs, jn, jt);
    env->DeleteLocalRef(jn);
    env->DeleteLocalRef(jt);
  }
  env->DeleteLocalRef(act);
}

// --- the sick reminder (phone_remind.h, fork.h section 6) ---
//
// Its own notification and channel, so a player can silence one and keep the
// other. Scheduled beside the care reminder, cancelled with it.
static void sickReminderSchedule() {
  const int32_t mins = sickRemindDelayMinutes(pet, rtcEpoch());
  if (mins < 0) { callVoid("cancelSickReminder", "()V"); return; }
#ifdef TAMA_REMIND_NOW
  const jlong delayMs = 8000;   // a few seconds after the care one
#else
  const jlong delayMs = (jlong)mins * 60000;
#endif
  const char *name = pet.nick[0] ? pet.nick
                   : (pet.speciesId > 0 && pet.speciesId <= DEX_COUNT) ? DEX_TBL[pet.speciesId].name : "TamaPoke";
  printf("reminder: %s is sick, posting in %lld s\n", name, (long long)delayMs / 1000);
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return;
  if (jmethodID m = activityMethod(env, act, "scheduleSickReminder", "(JLjava/lang/String;Ljava/lang/String;)V")) {
    jstring jn = env->NewStringUTF(name), jt = env->NewStringUTF(FT(FS_REMIND_SICK));
    env->CallVoidMethod(act, m, delayMs, jn, jt);
    env->DeleteLocalRef(jn);
    env->DeleteLocalRef(jt);
  }
  env->DeleteLocalRef(act);
}

// --- the expedition reminder (phone_remind.h, fork.h section 8) ---
//
// "It is back", when the trip ends with the app closed. Scheduled beside the
// other two, cancelled with them.
static void expReminderSchedule() {
  const int32_t mins = expRemindDelayMinutes(pet, rtcEpoch());
  if (mins < 0) { callVoid("cancelExpedReminder", "()V"); return; }
#ifdef TAMA_REMIND_NOW
  const jlong delayMs = 11000;   // after the other two
#else
  const jlong delayMs = (jlong)mins * 60000;
#endif
  const char *name = pet.nick[0] ? pet.nick
                   : (pet.speciesId > 0 && pet.speciesId <= DEX_COUNT) ? DEX_TBL[pet.speciesId].name : "TamaPoke";
  printf("reminder: %s is back from its expedition in %lld s\n", name, (long long)delayMs / 1000);
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return;
  if (jmethodID m = activityMethod(env, act, "scheduleExpedReminder", "(JLjava/lang/String;Ljava/lang/String;)V")) {
    jstring jn = env->NewStringUTF(name), jt = env->NewStringUTF(FT(FS_REMIND_EXP));
    env->CallVoidMethod(act, m, delayMs, jn, jt);
    env->DeleteLocalRef(jn);
    env->DeleteLocalRef(jt);
  }
  env->DeleteLocalRef(act);
}

// --- the step counter (fork.h section 7; Steps.java) ---
//
// Called on this (the SDL) thread by forkStepsPoll(), which the sketch's loop
// runs every 30 s and onForeground() runs on coming back.
static uint8_t hostTakeSteps(ForkStepBucket *out, uint8_t max) {
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return 0;
  uint8_t n = 0;
  if (jmethodID m = activityMethod(env, act, "drainSteps", "(I)[J")) {
    jlongArray arr = (jlongArray)env->CallObjectMethod(act, m, (jint)max);
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); arr = nullptr; }
    if (arr) {
      const jsize len = env->GetArrayLength(arr);
      jlong *v = env->GetLongArrayElements(arr, nullptr);
      // Java hands over at most `max`, oldest first, and keeps the rest.
      const jsize pairs = len / 2 < max ? len / 2 : max;
      for (jsize i = 0; i < pairs; i++) {
        const jlong day = v[2 * i], steps = v[2 * i + 1];
        if (day <= 0 || steps <= 0) continue;
        out[n++] = ForkStepBucket{ (uint32_t)day, (uint32_t)(steps > 0x7FFFFFFF ? 0x7FFFFFFF : steps) };
      }
      env->ReleaseLongArrayElements(arr, v, JNI_ABORT);
      env->DeleteLocalRef(arr);
    }
  }
  env->DeleteLocalRef(act);
  if (n) printf("steps: %u day(s) from the phone\n", (unsigned)n);
  return n;
}
static uint8_t hostStepsStatus() {
  // Asked every frame the counter or the page is drawn, so cached: the answer
  // only changes when the player answers the permission dialog, and a second's
  // lag on that is invisible.
  static uint8_t cached = FORK_STEPS_NONE;
  static uint32_t at = 0;
  const uint32_t now = SDL_GetTicks();
  if (at && now - at < 1000) return cached;
  at = now ? now : 1;
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return cached;
  if (jmethodID m = activityMethod(env, act, "stepsStatus", "()I")) {
    const jint s = env->CallIntMethod(act, m);
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
    else cached = (uint8_t)s;
  }
  env->DeleteLocalRef(act);
  return cached;
}
static void hostAskSteps(bool firstTimeOnly) {
  callVoid("askSteps", "(Z)V", (jboolean)(firstTimeOnly ? JNI_TRUE : JNI_FALSE));
}

// --- the world from the clock (fork.h section 11) ---
//
// Where the phone is, from its time zone's ID (MainActivity.zoneId()) and the
// IANA coordinates of that zone (phonePlaceForZone()). The ID is read again
// every few minutes, so a flight or a changed setting is picked up; the zone
// OFFSET is the one the firmware's clock is read in, phoneClockZone().
static bool hostPlace(float *lat, float *lon, int32_t *zoneSec) {
  static std::string id;
  static uint32_t at = 0;
  const uint32_t now = SDL_GetTicks();
  if (!at || now - at > 300000) {
    at = now ? now : 1;
    JNIEnv *env;
    if (jobject act = activityRef(&env)) {
      if (jmethodID m = activityMethod(env, act, "zoneId", "()Ljava/lang/String;")) {
        jstring js = (jstring)env->CallObjectMethod(act, m);
        if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); js = nullptr; }
        if (js) {
          const char *c = env->GetStringUTFChars(js, nullptr);
          if (c && id != c) { id = c; printf("android: time zone %s\n", c); }
          if (c) env->ReleaseStringUTFChars(js, c);
          env->DeleteLocalRef(js);
        }
      }
      env->DeleteLocalRef(act);
    }
  }
  if (!phonePlaceForZone(id.c_str(), lat, lon)) return false;
  *zoneSec = phoneClockZone();
  return true;
}

static void hostAskBirthday(uint8_t month, uint8_t day) {
  callVoid("askBirthday", "(II)V", (jint)month, (jint)day);
}
// The picker's answer arrives on the UI thread; it is only queued here and
// applied on the game loop (birthdayPoll()), like the restore.
static std::mutex g_bdayMu;
static int g_bdayMonth = -1, g_bdayDay = 0;
extern "C" JNIEXPORT void JNICALL
Java_org_tamapoke_app_MainActivity_nativeBirthday(JNIEnv *, jclass, jint month, jint day) {
  std::lock_guard<std::mutex> lock(g_bdayMu);
  g_bdayMonth = month;
  g_bdayDay = day;
}
static void birthdayPoll() {
  int m, d;
  {
    std::lock_guard<std::mutex> lock(g_bdayMu);
    if (g_bdayMonth < 0) return;
    m = g_bdayMonth; d = g_bdayDay;
    g_bdayMonth = -1;
  }
  forkSetBirthday((uint8_t)m, (uint8_t)d);
  // Today, maybe: the gift should not wait for the next 30 s poll.
  if (forkHolidayPoll(pet, rtcEpoch())) saveNow();
}

// --- phone to phone (fork.h section 15, plan step 12e) ---
//
// The packets go over phone_net.cpp's UDP socket, here on the game loop like
// everything else the sketch touches. Net.java only finds hosts (NSD) and
// advertises one; what it finds arrives on its own thread and goes straight
// into phone_net's locked host list. The address dialog's answer is queued and
// applied on the game loop (netJoinPoll()), like the birthday.
static void hostNetRole(bool host, const char *name, uint8_t kind) {
  netRole(host, name, kind);
  netHostsClear();
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return;
  if (jmethodID m = activityMethod(env, act, "netStart", "(ZLjava/lang/String;II)V")) {
    jstring js = env->NewStringUTF(name ? name : "");
    env->CallVoidMethod(act, m, (jboolean)(host ? JNI_TRUE : JNI_FALSE), js, (jint)NET_PORT, (jint)kind);
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
    env->DeleteLocalRef(js);
  }
  env->DeleteLocalRef(act);
}
static void hostNetEnd() {
  netEnd();
  callVoid("netStop", "()V");
}
static uint8_t hostNetHosts(ForkNetHost *out, uint8_t max) {
  NetHost hs[NET_HOSTS_MAX];
  const int n = netHosts(hs, max < NET_HOSTS_MAX ? max : NET_HOSTS_MAX);
  for (int i = 0; i < n; i++) {
    snprintf(out[i].name, sizeof(out[i].name), "%s", hs[i].name);
    snprintf(out[i].addr, sizeof(out[i].addr), "%s", hs[i].addr);
  }
  return (uint8_t)n;
}
static void hostNetAsk(const char *title) {
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return;
  if (jmethodID m = activityMethod(env, act, "askHostAddress", "(Ljava/lang/String;)V")) {
    jstring js = env->NewStringUTF(title ? title : "");
    env->CallVoidMethod(act, m, js);
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
    env->DeleteLocalRef(js);
  }
  env->DeleteLocalRef(act);
}
static bool hostNetMine(char *out, uint8_t n) { return netMyAddress(out, n); }
// The adventure's player number, in the app's own storage beside the save but
// not in it (ForkHost::deviceId).
static uint32_t hostDeviceId() {
  const std::string dir = g_savePath.substr(0, g_savePath.find_last_of('/') + 1);
  return netDeviceId((dir + "device.id").c_str());
}
static std::mutex g_joinMu;
static std::string g_joinAddr;
static bool g_joinPending = false;
extern "C" JNIEXPORT void JNICALL
Java_org_tamapoke_app_MainActivity_nativeJoinAddress(JNIEnv *env, jclass, jstring addr) {
  const char *c = addr ? env->GetStringUTFChars(addr, nullptr) : nullptr;
  std::lock_guard<std::mutex> lock(g_joinMu);
  g_joinAddr = c ? c : "";
  g_joinPending = true;
  if (c) env->ReleaseStringUTFChars(addr, c);
}
static void netJoinPoll() {
  std::string a;
  {
    std::lock_guard<std::mutex> lock(g_joinMu);
    if (!g_joinPending) return;
    g_joinPending = false;
    a = g_joinAddr;
  }
  printf("net: join %s: %s\n", a.c_str(), netJoin(a.c_str()) ? "ok" : "not an address");
}
extern "C" JNIEXPORT void JNICALL
Java_org_tamapoke_app_Net_nativeHostSeen(JNIEnv *env, jclass, jstring name, jstring ip, jint port) {
  const char *n = name ? env->GetStringUTFChars(name, nullptr) : nullptr;
  const char *i = ip ? env->GetStringUTFChars(ip, nullptr) : nullptr;
  if (n && i) netHostSeen(n, i, (int)port);
  if (n) env->ReleaseStringUTFChars(name, n);
  if (i) env->ReleaseStringUTFChars(ip, i);
}
extern "C" JNIEXPORT void JNICALL
Java_org_tamapoke_app_Net_nativeHostGone(JNIEnv *env, jclass, jstring name) {
  const char *n = name ? env->GetStringUTFChars(name, nullptr) : nullptr;
  if (n) { netHostGone(n); env->ReleaseStringUTFChars(name, n); }
}

// --- the weather (fork.h section 12) ---
//
// Weather.java fetches; the firmware decides when (forkWeatherSync() calls
// hostWeatherFetch() on a change). The report is read over JNI every few
// seconds and cached, since the scene asks for it every frame.
static bool g_wxHave = false;
static uint8_t g_wxWmo = 0;
static int16_t g_wxTemp = 0;
static char g_wxUnit = 'C';
static bool hostWeather(uint8_t *wmo, int16_t *temp, char *unit) {
  if (!g_wxHave) return false;
  *wmo = g_wxWmo; *temp = g_wxTemp; *unit = g_wxUnit;
  return true;
}
// Tenths of a degree as ints: a float through JNI's varargs is a promotion
// away from being read as something else.
static void hostWeatherFetch(bool on, float lat, float lon) {
  callVoid("setWeather", "(ZII)V", (jboolean)(on ? JNI_TRUE : JNI_FALSE),
           (jint)lroundf(lat * 10.0f), (jint)lroundf(lon * 10.0f));
  if (!on) g_wxHave = false;
}
static void weatherPoll() {
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return;
  if (jmethodID m = activityMethod(env, act, "weatherReport", "()I")) {
    const jint r = env->CallIntMethod(act, m);
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
    else if (r < 0) g_wxHave = false;
    else {
      g_wxWmo = (uint8_t)(r & 0xFF);
      g_wxTemp = (int16_t)(((r >> 8) & 0xFFF) - 2048);
      g_wxUnit = (r >> 20) & 1 ? 'F' : 'C';
      g_wxHave = true;
    }
  }
  env->DeleteLocalRef(act);
}

// The standby clock needs the screen kept awake on charge (fork.h section 11).
// Applied only on a change: each call is a hop to the UI thread.
static void keepScreenPoll() {
  static int applied = -1;
  const int want = forkKeepScreenOn() ? 1 : 0;
  if (want == applied) return;
  applied = want;
  callVoid("setKeepScreenOn", "(Z)V", (jboolean)(want ? JNI_TRUE : JNI_FALSE));
}

// The FRAME RATE setting (REDESIGN_PLAN part 10d). What the display can do,
// asked once: the answer does not change while the app runs.
static uint16_t hostMaxHz() {
  static int cached = -1;
  if (cached >= 0) return (uint16_t)cached;
  cached = 60;
  JNIEnv *env;
  jobject act = activityRef(&env);
  if (!act) return (uint16_t)cached;
  if (jmethodID m = activityMethod(env, act, "maxRefreshHz", "()I")) {
    const jint r = env->CallIntMethod(act, m);
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
    else if (r > 0) cached = r;
  }
  env->DeleteLocalRef(act);
  printf("android: display up to %d Hz\n", cached);
  return (uint16_t)cached;
}
// ...and the window asks Android for the fast mode while 120 is chosen.
// Applied only on a change: each call is a hop to the UI thread.
static void frameRatePoll() {
  static int applied = -1;
  const int want = forkFrameRate() == FORK_FPS_120 ? 120 : 0;
  if (want == applied) return;
  applied = want;
  callVoid("setFrameRate", "(I)V", (jint)want);
}

// --- going to the background is switching the board off ---
static void onBackground() {
  audioPause(true);
  phoneClockAdopt(pet);             // the absence starts in today's zone
  pet.lastSeenEpoch = rtcEpoch();   // what syncClock() measures the absence from
  flushBeforePowerLoss("app backgrounded");
  saveNow();
  forkChargeLeave(rtcEpoch());       // on charge as it goes? (fork.h section 10)
  forkFlush();
  reminderSchedule();
  sickReminderSchedule();
  expReminderSchedule();
}
static void onForeground() {
  callVoid("cancelReminder", "()V");
  callVoid("cancelSickReminder", "()V");
  callVoid("cancelExpedReminder", "()V");
  audioPause(false);
  callVoid("checkForUpdate", "(I)V", (jint)gLang);   // at most hourly (Updater.java)
  emuClockSkipGap();
  pet.syncClock(rtcEpoch());         // measured in the zone it left in...
  phoneClockAdopt(pet);              // ...then the new zone, without aging
  forkStepsPoll(pet, pet.lastSeenEpoch);   // what was walked while away
  forkExpPoll(pet, pet.lastSeenEpoch);     // ...then a trip that ended meanwhile, with its walking bonus
  forkChargeReturn(pet, rtcEpoch());       // ...then self-care, if it was on charge throughout
  forkHolidayPoll(pet, rtcEpoch());        // ...and a holiday's gift (section 11)
  forkAccPoll(pet);                        // ...and an accessory already earned (section 14)
  forkFramePoll(pet);                      // ...and a card frame newly open (section 15)
  saveNow();
}

int main(int argc, char **argv) {
  (void)argc; (void)argv;
  redirectStdio();
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");      // fingers only, no doubled taps
  SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
  SDL_SetHint(SDL_HINT_ORIENTATIONS, "Portrait");

  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
    __android_log_print(ANDROID_LOG_ERROR, "TamaPoke", "SDL: %s", SDL_GetError());
    return 1;
  }
  audioOpen();   // before setup(), whose audioBegin() starts the task
  // The fork's features (android/FEATURES_PLAN.md) exist only here: the board,
  // the desktop emulator and its --shot screenshots all leave this off, which
  // is what keeps the board's shots byte-identical. Before setup(), whose
  // forkData.begin() reads the switch.
  forkSetFeatures(true);

  // The accelerometer, for a shake and for lying face down (fork.h section 9).
  // No sensor is no feature: the game never hears of motion and nothing else
  // changes.
  SDL_Sensor *accel = nullptr;
  if (SDL_InitSubSystem(SDL_INIT_SENSOR) == 0) {
    for (int i = 0; i < SDL_NumSensors() && !accel; i++)
      if (SDL_SensorGetDeviceType(i) == SDL_SENSOR_ACCEL) accel = SDL_SensorOpen(i);
  }
  printf("android: accelerometer %s\n", accel ? "open" : "none");

  const char *dir = SDL_AndroidGetInternalStoragePath();
  g_savePath = std::string(dir ? dir : ".") + "/tamapoke.nvs";
  nvsLoad(g_savePath.c_str());
  phoneClockBegin();   // the zone the save was written in, for setup()'s syncClock()
  emuSetSpriteDir("mons");
  indexAllPaks();
  {
    // Asked the way sdLoadCry() asks, so the log says whether a cry would load.
    uint32_t n = 0;
    uint8_t *c = hostSlurp("mons/../cries/c025.adp", &n);
    printf("cries: %s\n", c ? "yes" : "NO (the synth's generated cries)");
    free(c);
  }

  SDL_Window *win = SDL_CreateWindow("TamaPoke", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                     0, 0, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_ALLOW_HIGHDPI);
  SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  // The canvas: the full width at the board's 466 px, and as tall as the
  // screen's shape allows -- about 1010 on a 1440x3120 phone. Set BEFORE
  // setup(), so the sketch never sees another shape. The board keeps 466x466.
  int outW = PANEL, outH = PANEL;
  SDL_GetRendererOutputSize(ren, &outW, &outH);
  const int canvasH = outH > outW ? (outH * PANEL + outW / 2) / outW : PANEL;
  gfx->resize(PANEL, canvasH);
  // ...and DRAWN at the screen's own width (android/REDESIGN_PLAN.md, part 9).
  // The sketch keeps its 466-wide coordinates; the canvas fills a grid of
  // outW pixels across, so curves and text get the screen's pixels instead
  // of being stretched x3 afterwards. GW x GH is what gets uploaded.
  gfx->setScale(outW);
  {
    extern bool (*gHiText)(int, const uint8_t *, size_t, int, int, uint16_t);
    extern bool hiTextDraw(int, const uint8_t *, size_t, int, int, uint16_t);
    gHiText = hiTextDraw;   // text from glyphs baked at this size (tools/emu/hitext.cpp)
  }
  const int GW = gfx->pw, GH = gfx->ph;
  printf("android: drawing at %dx%d (x%.3f)\n", GW, GH, gfx->S());
  gPanelH = canvasH;
  gPanelRound = false;
  gGfxOriginY = gFrameSquareY = (canvasH - PANEL) / 2;
  int insetPxTop = -1, insetPxBot = -1;
  auto applyInsets = [&]() {
    int t, b;
    readInsets(&t, &b);
    if (t == insetPxTop && b == insetPxBot) return;
    insetPxTop = t; insetPxBot = b;
    // physical px -> canvas px, rounded up: clearing the cutout is the point
    gInsetTop = (int16_t)((t * PANEL + outW - 1) / outW);
    gInsetBot = (int16_t)((b * PANEL + outW - 1) / outW);
    printf("android: insets %d/%d px -> %d/%d canvas\n", t, b, gInsetTop, gInsetBot);
  };
  applyInsets();

  // Part 10c: the framebuffer goes up as it is, 16 bits a pixel. SDL's GLES2
  // renderer only offers 32-bit textures (and converts an RGB565 one in
  // software on every update), so its own texture is bound and given RGB565
  // storage behind its back; SDL still draws it, transitions included. Only
  // on the opengles2 renderer; anything GL refuses drops back, for good, to
  // converting each frame to 32 bits as before.
  //
  // ABGR8888 (RGBA in memory) is the format SDL's GLES2 renderer samples with
  // no swizzle, so RGB565 storage reads back the right way round. The 32-bit
  // fallback fills it in that same byte order.
  bool gl565 = false;
  {
    SDL_RendererInfo ri;
    gl565 = SDL_GetRendererInfo(ren, &ri) == 0 && ri.name && strcmp(ri.name, "opengles2") == 0;
    printf("android: renderer %s\n", gl565 && ri.name ? ri.name : "not opengles2");
  }
  SDL_Texture *tex = nullptr;
  auto makeTex = [&]() {
    if (tex) SDL_DestroyTexture(tex);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, GW, GH);
    SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear); SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    if (gl565) {
      if (SDL_GL_BindTexture(tex, nullptr, nullptr) == 0) {
        while (glGetError() != GL_NO_ERROR) {}
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, GW, GH, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, nullptr);
        const GLenum err = glGetError();
        SDL_GL_UnbindTexture(tex);
        if (err != GL_NO_ERROR) {
          printf("android: no RGB565 texture (GL error 0x%x)\n", err);
          gl565 = false;
          // SDL still believes the storage is RGBA: start again from a clean one
          SDL_DestroyTexture(tex);
          tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, GW, GH);
          SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear); SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        }
      } else {
        printf("android: cannot bind the frame texture (%s)\n", SDL_GetError());
        gl565 = false;
      }
    }
    printf("android: frame upload %s\n", gl565 ? "16-bit (RGB565)" : "32-bit");
  };
  makeTex();
  // Rows y..y+n of a 16-bit frame into the RGB565 texture; false if GL refused.
  auto gl565Upload = [&](const uint16_t *rows, int y, int n) -> bool {
    if (SDL_GL_BindTexture(tex, nullptr, nullptr) != 0) return false;
    while (glGetError() != GL_NO_ERROR) {}
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y, GW, n, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, rows);
    const GLenum err = glGetError();
    SDL_GL_UnbindTexture(tex);
    if (err != GL_NO_ERROR) printf("android: RGB565 upload failed (GL error 0x%x)\n", err);
    return err == GL_NO_ERROR;
  };

  gHostSaveBackup = hostSaveBackup;
  gHostSaveRestore = hostSaveRestore;
  gHostHaptic = hostHaptic;
  gForkHost.takeSteps = hostTakeSteps;
  gForkHost.stepsStatus = hostStepsStatus;
  gForkHost.askSteps = hostAskSteps;
  gForkHost.charging = batCharging;   // self-care while charging (fork.h section 10)
  gForkHost.place = hostPlace;        // the sun and the seasons (section 11)
  gForkHost.askBirthday = hostAskBirthday;
  gForkHost.weather = hostWeather;           // the weather (section 12)
  gForkHost.weatherFetch = hostWeatherFetch;
  gLinkRadio.begin = netBegin;               // phone to phone (section 15)
  gLinkRadio.end = hostNetEnd;
  gLinkRadio.up = netUp;
  gLinkRadio.poll = netPoll;
  gForkHost.netRole = hostNetRole;
  gForkHost.netHosts = hostNetHosts;
  gForkHost.netJoin = netJoin;
  gForkHost.netTargeted = netTargeted;
  gForkHost.netLocked = netLocked;
  gForkHost.netAskAddress = hostNetAsk;
  gForkHost.netMyAddress = hostNetMine;
  gForkHost.raidBegin = netRaidBegin;        // adventures with other players (12e part 3)
  gForkHost.pvpBegin = netPvpBegin;          // the link room: battle and trade (Phase 15)
  gForkHost.pvpPoll = netPoll;
  gForkHost.pvpEnd = hostNetEnd;
  gForkHost.raidPoll = netRaidPoll;
  gForkHost.raidEnd = hostNetEnd;
  gForkHost.visitBegin = netVisitBegin;      // the Town's live visits (phase 9)
  gForkHost.visitPoll = netVisitPoll;
  gForkHost.visitEnd = hostNetEnd;
  gForkHost.deviceId = hostDeviceId;
  gForkHost.checkUpdate = hostCheckUpdate;    // settings' CHECK FOR UPDATES
  gForkHost.sendFeedback = hostSendFeedback;  // settings' SEND FEEDBACK
  gForkHost.maxHz = hostMaxHz;               // the frame-rate setting (part 10d)
  setup();
  forkWeatherSync();   // a saved WEATHER setting starts the fetching; off tells the phone to forget
  phoneClockAdopt(pet);   // setup() has measured the absence; now today's zone
  // A process Android killed in the background comes back through here, not
  // onForeground(): an absence on charge still counts.
  if (forkChargeReturn(pet, rtcEpoch())) saveNow();
  // A reminder left from the last run is moot: the creature is on screen.
  callVoid("cancelReminder", "()V");
  callVoid("checkForUpdate", "(I)V", (jint)gLang);   // at most hourly (Updater.java)

  // The panel is round; the phone is not. The board hides the square's corners
  // behind its bezel, and the first build masked them black here -- which left
  // a small disc floating in a tall black screen. Now the frame is shown
  // square, edge to edge, and the bands above and below continue it (below).
  //
  // The scene screens already paint all 466x466. Most menus do NOT: they clear
  // to black and fill a disc of radius 231, so their corners would show as
  // black wedges. A frame of that shape is recognised and its corners given the
  // disc's own colour. Only black pixels outside the disc change, so anything
  // the firmware draws out there (the rim scrollbar, the axis dots) survives.
  // The square frame is composed here, still 16-bit: corners and bands added.
  // A full-screen frame needs no copy and goes up straight from the canvas.
  std::vector<uint16_t> px((size_t)GW * GH);
  // Grid pixel -> canvas pixel (part 9): canvas pixel centres on whole numbers.
  const float invS = (float)PANEL / GW;
  auto offDisc = [&](int gx, int gy) {   // gy counted from the square's top
    const float dx = (gx + 0.5f) * invS - 0.5f - 233, dy = (gy + 0.5f) * invS - 0.5f - 233;
    return dx * dx + dy * dy > 231.0f * 231.0f;
  };
  // Four points just inside the disc's rim. Chrome can sit on one of them, so
  // the disc colour is whatever at least two agree on.
  auto discColour = [&](const uint16_t *fb, int rows, uint16_t *out) -> bool {
    if (fb[0] != 0 || fb[(size_t)GW * rows - 1] != 0) return false;   // corners not black
    const int r = 226;
    auto at = [&](int x, int y) { return fb[(size_t)gfx->X(y) * GW + gfx->X(x)]; };
    const uint16_t s[4] = { at(233, 233 - r), at(233, 233 + r), at(233 - r, 233), at(233 + r, 233) };
    for (int i = 0; i < 4; i++)
      for (int j = i + 1; j < 4; j++)
        if (s[i] == s[j] && s[i] != 0) { *out = s[i]; return true; }
    return false;
  };
  // The 32-bit fallback (no RGB565 texture): RGB565 -> ABGR8888 by table,
  // into px32, the band at a time. Allocated only if it is ever needed.
  std::vector<uint32_t> lut565, px32;
  auto to32 = [&](const uint16_t *src, int y, int n) {
    if (lut565.empty()) {
      lut565.resize(65536);
      for (uint32_t c = 0; c < 65536; c++) {
        uint32_t r = ((c >> 11) & 31) * 255 / 31;
        uint32_t g = ((c >> 5) & 63) * 255 / 63;
        uint32_t b = (c & 31) * 255 / 31;
        lut565[c] = 0xFF000000 | (b << 16) | (g << 8) | r;
      }
      px32.resize((size_t)GW * GH);
    }
    for (size_t i = (size_t)y * GW, e = (size_t)(y + n) * GW; i < e; i++) px32[i] = lut565[src[i]];
  };

  // Part 10b: only the rows that changed are converted and uploaded. `lastFb`
  // is the framebuffer as it was last uploaded; `fullNext` forces a whole
  // frame -- the first, and after a lost GL context, whose textures come back
  // empty. The square frame's corner colour and band colours are remembered
  // too: when one of those changes, rows the sketch did not touch change on
  // the screen, so the whole frame goes up.
  std::vector<uint16_t> lastFb((size_t)GW * GH);
  bool fullNext = true;
  int lastSq = -1;
  bool lastFill = false;
  uint16_t lastDisc = 0;
  uint16_t lastTop = 0, lastBot = 0;
  // ...and the screen is only presented when something on it changed: a new
  // band, a transition running, the panel going dark or lit, a window event.
  // Presenting an unchanged frame at the display's 120 Hz was the GPU copying
  // the full-size texture for nothing (part 10a).
  bool presentNext = true;
  bool lastLit = true;
  uint32_t lastNewFrame = 0, lastFrameGap = 1000;   // ms: the last uploaded band, and the gap before it

  // The frame is drawn at the screen's width (part 9), so `tex` is shown 1:1,
  // straight to the screen. It used to be copied into a render target first
  // on every new frame, a second full-screen GPU pass, so that a transition
  // had the old frame to hand; now the old frame is copied only when a
  // transition begins (motionBegin), before the new one replaces it. `tex`
  // blends and scales linearly for the transitions' alpha and offsets; at
  // 1:1 neither changes a pixel. `upPrev` is that frame before a change of
  // screen (phone_motion.h).
  SDL_Texture *upPrev = nullptr;
  SDL_Rect dst = { 0, 0, PANEL, canvasH };
  auto layout = [&]() {
    SDL_GetRendererOutputSize(ren, &outW, &outH);
    // the canvas at full width; its height was derived from this shape, so it
    // lands within a pixel of the screen's -- centred, in case of rounding
    const int h = GH * outW / GW;
    dst = { 0, (outH - h) / 2, outW, h };
    if (!upPrev) {
      upPrev = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, GW, GH);
      if (upPrev) {
        SDL_SetTextureScaleMode(upPrev, SDL_ScaleModeLinear);
        // A target texture does not blend by default, and an alpha mod on one
        // that does not blend is ignored: every fade drew as a cut.
        SDL_SetTextureBlendMode(upPrev, SDL_BLENDMODE_BLEND);
      } else {
        printf("android: no render target (%s), no transitions\n", SDL_GetError());
      }
    }
    printf("android: screen %dx%d, canvas %dx%d, grid %dx%d\n", outW, outH, PANEL, canvasH, GW, GH);
  };
  layout();
  uint32_t lastInsetPoll = 0;

  // --- screen transitions (phone_motion.h) ---
  // `shown` is the view the frame in `tex` belongs to. When a frame arrives for
  // a different view, `tex` still holds the old one: it is copied to `upPrev`
  // before the new frame is uploaded over it, and the two are composited until the
  // transition ends. Taps are not held back meanwhile; they already go to the
  // new screen, which is what the firmware is showing.
  MotionView shown, mFrom, mTo;
  bool haveShown = false;
  Motion motion;
  uint32_t motionAt = 0;
  auto motionBegin = [&](const Motion &m, const MotionView &from, const MotionView &to) {
    printf("android: motion %d %s -> %s\n", (int)m.kind, from.scr ? from.scr : "-", to.scr);
    if (!upPrev) return;
    if (SDL_SetRenderTarget(ren, upPrev) != 0) return;
    if (from.scr) {
      SDL_RenderCopy(ren, tex, nullptr, nullptr);   // same size: a copy
    } else {   // nothing before it: fade up from black
      SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
      SDL_RenderClear(ren);
    }
    SDL_SetRenderTarget(ren, nullptr);
    motion = m; mFrom = from; mTo = to;
    motionAt = SDL_GetTicks();
  };
  bool fadeIn = true;   // the first frame, and each return from the background
  // Draws a canvas rectangle of `t` (a grid-sized frame) at an offset in canvas
  // px, with an alpha. Float destinations: a slide moves by fractions of a
  // canvas pixel, which is ~3 of the phone's.
  auto drawPart = [&](SDL_Texture *t, int sx, int sy, int sw, int sh, float dx, float dy, float a) {
    if (sw <= 0 || sh <= 0 || a <= 0.0f) return;
    const float S = (float)dst.w / PANEL;
    const SDL_Rect sr = { gfx->X(sx), gfx->X(sy), gfx->X(sx + sw) - gfx->X(sx), gfx->X(sy + sh) - gfx->X(sy) };
    const SDL_FRect dr = { dst.x + (sx + dx) * S, dst.y + (sy + dy) * S, sw * S, sh * S };
    SDL_SetTextureAlphaMod(t, (Uint8)(a >= 1.0f ? 255 : a * 255.0f));
    SDL_RenderCopyF(ren, t, &sr, &dr);
    SDL_SetTextureAlphaMod(t, 255);
  };
  // What is not the sheet: four rectangles around it.
  auto drawAroundSheet = [&](SDL_Texture *t, const MotionView &v, float a) {
    const int W = PANEL, H = canvasH;
    drawPart(t, 0, 0, W, v.sheetY, 0, 0, a);
    drawPart(t, 0, v.sheetY, v.sheetX, v.sheetH, 0, 0, a);
    drawPart(t, v.sheetX + v.sheetW, v.sheetY, W - v.sheetX - v.sheetW, v.sheetH, 0, 0, a);
    drawPart(t, 0, v.sheetY + v.sheetH, W, H - v.sheetY - v.sheetH, 0, 0, a);
  };
  // One frame of the running transition; false once it has finished.
  auto drawMotion = [&]() -> bool {
    if (motion.kind == MOTION_NONE || !upPrev) return false;
    const uint32_t dur = motionDurationMs(motion.kind);
    const float t = dur ? (float)(SDL_GetTicks() - motionAt) / dur : 1.0f;
    if (t >= 1.0f) { motion = Motion(); return false; }
    const MotionPose P = motionPose(motion, t, PANEL, canvasH, mFrom, mTo);
    const int W = PANEL, H = canvasH;
    switch (motion.kind) {
      case MOTION_SLIDE: {
        // the tab bar stays put; only what is above it moves
        const int ch = (mFrom.tabTop >= 0 && mTo.tabTop >= 0) ? mTo.tabTop : H;
        drawPart(upPrev, 0, 0, W, ch, P.oldX, 0, 1);
        drawPart(tex, 0, 0, W, ch, P.newX, 0, 1);
        drawPart(tex, 0, ch, W, H - ch, 0, 0, 1);
        break;
      }
      case MOTION_SHEET_IN:
        drawPart(upPrev, 0, 0, W, H, 0, 0, 1);
        drawAroundSheet(tex, mTo, P.dimA);
        drawPart(tex, mTo.sheetX, mTo.sheetY, mTo.sheetW, mTo.sheetH, 0, P.newY, 1);
        break;
      case MOTION_SHEET_OUT:
        drawPart(tex, 0, 0, W, H, 0, 0, 1);
        drawAroundSheet(upPrev, mFrom, P.dimA);
        drawPart(upPrev, mFrom.sheetX, mFrom.sheetY, mFrom.sheetW, mFrom.sheetH, 0, P.oldY, 1);
        break;
      default: {   // FADE, DEEPER, SHALLOWER
        // A level in or out within one tile keeps its tab bar still, as a
        // slide does; moving it with the page doubled it for a quarter second.
        const bool pin = motion.kind != MOTION_FADE && mFrom.tabTop >= 0 && mFrom.tabTop == mTo.tabTop;
        const int ch = pin ? mTo.tabTop : H;
        drawPart(upPrev, 0, 0, W, ch, P.oldX, P.oldY, P.oldA);
        drawPart(tex, 0, 0, W, ch, P.newX, P.newY, P.newA);
        if (pin) drawPart(tex, 0, ch, W, H - ch, 0, 0, 1);
        break;
      }
    }
    return true;
  };

  // --- part 10h: the sketch runs on its own thread ---
  //
  // A frame used to be one pass of this loop: the sketch's loop() drew it,
  // then it was uploaded and presented, then vsync. At 120 Hz that is 8.3 ms
  // for all of it, and the draw alone is 4-5 ms on a busy screen. Now the
  // sketch -- input, the game's tick, the drawing -- runs on a thread of its
  // own, one pass for every pass of this loop, and hands each finished frame
  // over; this thread keeps SDL's events, the upload and the present. The two
  // halves overlap: the next frame is drawn while this one is being shown.
  //
  // Everything that touches the game runs on the sketch's thread, so the
  // sketch stays single-threaded exactly as on the board: the saves, the
  // polls, the Back button, going to and coming back from the background.
  // This thread only ever reads what the sketch PUBLISHES under `sk.mu`: the
  // frame, its square offset, its view (for the transitions), its screen name
  // and whether the panel is lit.
  //
  // Buffers: the sketch copies its canvas into `stage` (outside the lock),
  // then swaps it into `sk.fb`. This thread swaps `sk.fb` with `cur`, works
  // from `cur`, and then swaps `cur` with `lastFb` -- which is therefore the
  // frame last uploaded, with no copy (part 10b's comparison needs exactly
  // that). A frame published twice before this thread looks is simply the
  // newer one.
  struct Shared {
    std::mutex mu;
    std::condition_variable go, done, passDone;
    uint64_t ticks = 0;        // passes asked of the sketch
    uint64_t doneTicks = 0;    // ...and the last it finished
    bool quit = false;
    // asked of the sketch, applied at the top of its next pass
    bool wantFrame = false;    // publish the canvas as it is (a lost texture)
    int backs = 0;             // the system Back button
    bool backWithFinger = false;
    int bgCmd = 0;             // 1: going to the background, 2: back from it
    bool bgDone = false;
    bool accelNew = false;
    float accel[3] = { 0, 0, 0 };
    // published by the sketch
    std::vector<uint16_t> fb;
    uint64_t seq = 0;
    int sq = -1;
    MotionView view;
    const char *scr = "main";
    double draw = 0;           // ms: the loop() that drew it
  } sk;
  sk.fb.assign((size_t)GW * GH, 0);
  std::atomic<const char *> skScreen{ "main" };   // for the stats between frames
  std::atomic<bool> skLit{ true };

  std::thread sketchThread([&]() {
    // Android's own display threads run at URGENT_DISPLAY (-8); without it the
    // scheduler sometimes parks this one on a slow core and a frame misses its
    // vsync. Refused is harmless: it runs at the default.
    const int pr = setpriority(PRIO_PROCESS, (id_t)gettid(), -8);
    printf("android: sketch thread %d, priority %s\n", (int)gettid(), pr == 0 ? "-8" : "default");
    std::vector<uint16_t> stage((size_t)GW * GH);
    uint32_t lastSave = SDL_GetTicks();
    uint32_t lastStepPoll = 0;
    MotionView pubView;
    bool havePub = false;
    uint64_t seen = 0;
    for (;;) {
      int backs = 0, bg = 0;
      bool backFinger = false, wantFrame = false, accelNew = false;
      float a[3];
      {
        std::unique_lock<std::mutex> lk(sk.mu);
        sk.go.wait(lk, [&] { return sk.quit || sk.ticks != seen || sk.bgCmd; });
        if (sk.quit) break;
        if (seen && sk.ticks - seen > 1) gSkMissed += (int)(sk.ticks - seen - 1);
        seen = sk.ticks;
        backs = sk.backs; sk.backs = 0; backFinger = sk.backWithFinger;
        bg = sk.bgCmd; sk.bgCmd = 0;
        wantFrame = sk.wantFrame; sk.wantFrame = false;
        accelNew = sk.accelNew; sk.accelNew = false;
        memcpy(a, sk.accel, sizeof(a));
      }
      if (bg == 1) {   // the main thread waits for this before Android pauses it
        onBackground();
        { std::lock_guard<std::mutex> lk(sk.mu); sk.bgDone = true; }
        sk.done.notify_all();
        continue;
      }
      if (bg == 2) onForeground();
      if (wantFrame && gfx) gfx->frameReady = true;
      for (; backs > 0; backs--) {
        bool idle;
        { std::lock_guard<std::mutex> lk(g_touchMu); idle = g_touchQ.empty(); }
        if (!backFinger && !g_touchDown && idle) {
          const bool root = onMainScreen();
          printf("android: back (%s)\n", root ? "to background" : "leave screen");
          if (root) moveTaskToBack();
          else uiBackKey();
        }
      }
      touchApply();
      restorePoll();
      frameRatePoll();
      if (accelNew) forkMotionSample(a[0], a[1], a[2], millis());
      // Frame cost at the grid's size (REDESIGN_PLAN parts 9e and 10a): the
      // sketch's loop (where it draws), logged with the frame it drew.
      const uint64_t tLoop0 = SDL_GetPerformanceCounter();
      loop();
      // A change of screen draws its first frame NOW rather than at the next
      // 100 ms render tick, so the transition starts under the finger.
      if (gfx && !gfx->frameReady && havePub && !motionSameView(motionViewNow(), pubView)) render();
      const uint64_t tLoop1 = SDL_GetPerformanceCounter();

      // The game saves on its own schedule into the in-memory store; this puts
      // that store on disk. Android may kill a backgrounded process without
      // another word, so do not rely on the background hook alone.
      if (SDL_GetTicks() - lastSave > 30000) {
        lastSave = SDL_GetTicks();
        phoneClockAdopt(pet);   // a zone change with the app open (a landing, DST)
        saveNow();
      }
      // The phone's steps (fork.h section 7), every 5 s. The sketch's loop also
      // polls, every 30 s, which on its own left a player back from a walk
      // looking at an unchanged count for up to half a minute. A JNI call that
      // usually finds nothing is cheap.
      birthdayPoll();     // the date picker's answer (fork.h section 11)
      netJoinPoll();      // the address dialog's answer (section 15)
      if (SDL_GetTicks() - lastStepPoll > 5000) {
        lastStepPoll = SDL_GetTicks();
        keepScreenPoll();   // the charger comes and goes (section 11)
        weatherPoll();      // a fresh report, or a stale one dropped (section 12)
        forkStepsPoll(pet, pet.lastSeenEpoch);
        // An expedition due back (fork.h section 8). The game's clock is only
        // refreshed every 30 s, so ask the phone's own: a 15 minute trip should
        // not wait half a minute longer than its countdown says.
        forkExpPoll(pet, rtcEpoch());
      }
      // The cutout's insets arrive once the window is laid out; keep asking for
      // the first few seconds, then rarely.
      if (SDL_GetTicks() - lastInsetPoll > (SDL_GetTicks() < 5000 ? 250u : 5000u)) {
        lastInsetPoll = SDL_GetTicks();
        applyInsets();
      }

      if (!(gfx && gfx->frameReady)) gSkNoDraw++;
      skScreen.store(SCREEN_NAME[uiCurrentScreen()]);
      skLit.store(!panel || panel->brightness);
      if (gfx && gfx->frameReady) {
        gfx->frameReady = false;
        const MotionView v = motionViewNow();
        memcpy(stage.data(), gfx->buffer(), stage.size() * sizeof(uint16_t));
        {
          std::lock_guard<std::mutex> lk(sk.mu);
          std::swap(stage, sk.fb);
          sk.seq++;
          sk.sq = gFrameSquareY;
          sk.view = v;
          sk.scr = SCREEN_NAME[uiCurrentScreen()];
          sk.draw = (tLoop1 - tLoop0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
        }
        pubView = v;
        havePub = true;
      }
      { std::lock_guard<std::mutex> lk(sk.mu); sk.doneTicks = seen; }
      sk.passDone.notify_all();
    }
  });

  // Asks the sketch for one pass.
  auto sketchPass = [&]() {
    { std::lock_guard<std::mutex> lk(sk.mu); sk.ticks++; }
    sk.go.notify_one();
  };
  // Waits, briefly, for the pass asked for last time to finish. A present does
  // not block for the same time every pass, so a short pass used to look for
  // the frame before the sketch had finished it -- shown a refresh late, while
  // its successor replaced it: one frame in thirty. Normally there is no wait.
  auto sketchCatchUp = [&]() {
    std::unique_lock<std::mutex> lk(sk.mu);
    sk.passDone.wait_for(lk, std::chrono::milliseconds(4), [&] { return sk.doneTicks >= sk.ticks; });
  };
  auto wantFrame = [&]() { std::lock_guard<std::mutex> lk(sk.mu); sk.wantFrame = true; };

  std::vector<uint16_t> cur((size_t)GW * GH);
  uint64_t seenSeq = 0;
  SDL_FingerID finger = 0;
  bool haveFinger = false;
  bool run = true;
  while (run) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      switch (e.type) {
        case SDL_QUIT: run = false; break;
        case SDL_APP_WILLENTERBACKGROUND: {
          // The save has to be on disk before Android pauses this thread in
          // SDL_PollEvent (and with it the sketch, which then gets no passes).
          std::unique_lock<std::mutex> lk(sk.mu);
          sk.bgCmd = 1; sk.bgDone = false;
          sk.go.notify_one();
          sk.done.wait_for(lk, std::chrono::seconds(3), [&] { return sk.bgDone; });
          break;
        }
        case SDL_APP_DIDENTERFOREGROUND:
          { std::lock_guard<std::mutex> lk(sk.mu); sk.bgCmd = 2; }
          layout(); fadeIn = true;
          fullNext = presentNext = true;
          wantFrame();
          break;
        case SDL_WINDOWEVENT:
          if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) layout();
          presentNext = true;   // shown, exposed, resized: put the picture back
          break;
        // A GL context lost behind the app's back takes texture contents with
        // it; the next present would show garbage until the screen changed.
        case SDL_RENDER_DEVICE_RESET:
          // the frame texture is gone with the context (and with it part
          // 10c's RGB565 storage): a new one, set up the same way
          makeTex();
          // fall through
        case SDL_RENDER_TARGETS_RESET:
          wantFrame();
          fullNext = presentNext = true;
          break;
        case SDL_KEYDOWN:
          if (e.key.keysym.sym == SDLK_AC_BACK) {
            // judged on the sketch's thread, against its own touch state
            std::lock_guard<std::mutex> lk(sk.mu);
            sk.backs++;
            sk.backWithFinger = haveFinger;
          }
          break;
        // One finger is the panel's one touch point. A second finger is
        // ignored until the first lifts, as the CST9217 reports a single point
        // to this firmware.
        case SDL_FINGERDOWN:
        case SDL_FINGERMOTION:
        case SDL_FINGERUP: {
          if (e.type == SDL_FINGERDOWN && haveFinger) break;
          if (e.type != SDL_FINGERDOWN && (!haveFinger || e.tfinger.fingerId != finger)) break;
          int w = 0, h = 0;
          SDL_GetRendererOutputSize(ren, &w, &h);
          float sx = e.tfinger.x * w, sy = e.tfinger.y * h;
          // canvas coordinates; the sketch maps them for a square screen itself
          int px_ = (int)((sx - dst.x) * PANEL / dst.w);
          int py_ = (int)((sy - dst.y) * canvasH / dst.h);
          px_ = px_ < 0 ? 0 : px_ >= PANEL ? PANEL - 1 : px_;
          py_ = py_ < 0 ? 0 : py_ >= canvasH ? canvasH - 1 : py_;
          int8_t press = -1;
          if (e.type == SDL_FINGERDOWN) { finger = e.tfinger.fingerId; haveFinger = true; press = 1; }
          else if (e.type == SDL_FINGERUP) { haveFinger = false; press = 0; }
          std::lock_guard<std::mutex> lk(g_touchMu);
          g_touchQ.push_back({ px_, py_, press, (uint16_t)(press >= 0 ? TOUCH_HOLD_MS : 0) });
          break;
        }
      }
    }
    if (accel) {   // m/s^2 with gravity, z out of the screen: what fork.cpp expects
      float a[3];
      SDL_SensorUpdate();
      if (SDL_SensorGetData(accel, a, 3) == 0) {
        std::lock_guard<std::mutex> lk(sk.mu);
        memcpy(sk.accel, a, sizeof(a));
        sk.accelNew = true;
      }
    }
    sketchCatchUp();
    // A frame the sketch finished since the last pass?
    bool got = false;
    int frameSq = -1;
    MotionView frameView;
    const char *frameScr = skScreen.load();
    double frameDraw = 0;
    {
      std::lock_guard<std::mutex> lk(sk.mu);
      if (sk.seq != seenSeq) {
        seenSeq = sk.seq;
        std::swap(sk.fb, cur);
        frameSq = sk.sq; frameView = sk.view; frameScr = sk.scr; frameDraw = sk.draw;
        got = true;
      }
    }
    sketchPass();   // the sketch's next pass runs while this one shows a frame
    const uint64_t tLoop1 = SDL_GetPerformanceCounter();
    uint64_t tConv = 0, tUp = 0;   // set only when a new frame is uploaded
    int bandLo = 0, bandHi = 0;    // the grid rows that new frame uploaded

    if (got) {
      const uint16_t *fb = cur.data();
      const int sq = frameSq;
      const bool square = sq >= 0 && sq + PANEL <= canvasH;
      bool full = fullNext || (square ? sq : -1) != lastSq;
      int lo = 0, hi = GH;
      if (square) {
        // A SQUARE frame, centred. Fill a disc-shaped menu's corners in its
        // own colour, then continue the square's first and last rows into the
        // bands above and below: the sky runs up, the ground runs down.
        // In grid rows (part 9): the square is rows g0..g1.
        const int g0 = gfx->X(sq), g1 = gfx->X(sq + PANEL), rows = g1 - g0;
        const uint16_t *sfb = fb + (size_t)g0 * GW;
        uint16_t disc = 0;
        const bool fillCorners = discColour(sfb, rows, &disc);
        full = full || fillCorners != lastFill || (fillCorners && disc != lastDisc);
        lastFill = fillCorners; lastDisc = disc;
        if (full) { lo = g0; hi = g1; }
        else frameChangedBand(lastFb.data(), fb, GW, g0, g1, &lo, &hi);
        for (int y = lo - g0; y < hi - g0; y++)
          for (int x = 0; x < GW; x++) {
            uint16_t c = sfb[(size_t)y * GW + x];
            if (fillCorners && c == 0 && offDisc(x, y)) c = disc;
            px[(size_t)(g0 + y) * GW + x] = c;
          }
        // Each band is ONE colour, the commonest in that edge row. Stretching
        // the row itself turned any lone pixel on it -- a star, a cloud's
        // edge -- into a line running the height of the band.
        auto dominant = [&](size_t row) -> uint16_t {
          std::map<uint16_t, int> n;
          uint16_t best = px[row * GW];
          int bestN = 0;
          for (int x = 0; x < GW; x++) {
            int c = ++n[px[row * GW + x]];
            if (c > bestN) { bestN = c; best = px[row * GW + x]; }
          }
          return best;
        };
        // An edge row outside the band kept its colour, so its band did too.
        // A band that changes colour joins the upload; the band of changed
        // rows already reaches it, as its edge row is one of them.
        const bool any = hi > lo;
        const uint16_t topC = (full || (any && lo == g0)) ? dominant((size_t)g0) : lastTop;
        const uint16_t botC = (full || (any && hi == g1)) ? dominant((size_t)(g1 - 1)) : lastBot;
        if (full || topC != lastTop) {
          std::fill(px.begin(), px.begin() + (size_t)g0 * GW, topC);
          lo = 0;
        }
        if (full || botC != lastBot) {
          std::fill(px.begin() + (size_t)g1 * GW, px.end(), botC);
          hi = GH;
        }
        lastTop = topC; lastBot = botC;
      } else {
        if (!full) frameChangedBand(lastFb.data(), fb, GW, 0, GH, &lo, &hi);
      }
      lastSq = square ? sq : -1;
      fullNext = false;
      bandLo = lo; bandHi = hi;
      // A new view: keep the old frame for the transition before replacing it.
      const MotionView v = frameView;
      const bool lit = skLit.load();
      if (fadeIn && lit) {
        motionBegin(Motion{ MOTION_FADE, 0 }, MotionView(), v);
        fadeIn = false;
      } else if (haveShown && lit && !motionSameView(v, shown)) {
        const Motion m = motionClassify(shown, v);
        if (m.kind != MOTION_NONE) motionBegin(m, shown, v);
      }
      shown = v;
      haveShown = true;
      tConv = SDL_GetPerformanceCounter();
      if (bandHi > bandLo) {
        const uint16_t *src = square ? px.data() : fb;
        bool sent = gl565 && gl565Upload(src + (size_t)bandLo * GW, bandLo, bandHi - bandLo);
        if (gl565 && !sent) {
          // GL refused the 16-bit path: back to 32 bits for good, on a fresh
          // texture, which starts empty -- so this frame goes up whole.
          gl565 = false;
          makeTex();
          bandLo = 0; bandHi = GH;
        }
        if (!sent) {
          to32(src, bandLo, bandHi - bandLo);
          const SDL_Rect band = { 0, bandLo, GW, bandHi - bandLo };
          SDL_UpdateTexture(tex, &band, px32.data() + (size_t)bandLo * GW, GW * 4);
        }
        presentNext = true;
        lastFrameGap = SDL_GetTicks() - lastNewFrame;
        lastNewFrame = SDL_GetTicks();
      }
      tUp = SDL_GetPerformanceCounter();
      // This frame is now the one on the texture: what the next is compared with.
      std::swap(cur, lastFb);
    }
    const uint64_t tPres0 = SDL_GetPerformanceCounter();
    // The board's panel goes dark at brightness 0 (the PWR button; here, the
    // phone lying face down -- fork.h section 9). The dim steps above 0 are
    // left to the phone's own screen timeout. A touch turns it back on.
    const bool lit = skLit.load();
    if (lit != lastLit) { lastLit = lit; presentNext = true; }
    const bool moving = motion.kind != MOTION_NONE;
    // While frames are flowing (60 fps: touched, a fight, a walk) every pass
    // presents, as before part 10b. Skipping the passes between them as well
    // was tried: the display's buffer queue stops absorbing the frame passes'
    // own jitter, and home while dragging fell from 57 to 52 fps. So every
    // pass presents while frames arrive at a 60 fps pace (the last gap under
    // 40 ms) and for 150 ms after the last; otherwise -- the idle 10 fps, the
    // dark panel, standby -- only a new frame presents, which is where 10a
    // found the waste.
    const bool flowing = lastFrameGap < 40 && SDL_GetTicks() - lastNewFrame < 150;
    const bool presented = presentNext || moving || flowing;
    if (presented) {
      presentNext = false;
      SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
      SDL_RenderClear(ren);
      if (lit && !drawMotion())
        SDL_RenderCopy(ren, tex, nullptr, &dst);
      SDL_RenderPresent(ren);   // vsync paces the loop
    } else {
      // Resting: no vsync to wait on, so pace the loop by hand at about the
      // display's 120 Hz. The sketch and the finger still get a pass each
      // time; only the GPU rests.
      SDL_Delay(8);
    }
    {
      const double f = 1000.0 / (double)SDL_GetPerformanceFrequency();
      const uint64_t tEnd = SDL_GetPerformanceCounter();
      static uint64_t tPrevEnd = tLoop1;
      frameStatsAdd(frameScr, tUp != 0, (tEnd - tPrevEnd) * f, frameDraw,
                    tUp ? (tConv - tLoop1) * f : 0, tUp ? (tUp - tConv) * f : 0,
                    (tEnd - tPres0) * f, (double)(bandHi - bandLo) / GH, presented);
      tPrevEnd = tEnd;
      frameStatsReport(GW, GH);
    }
  }

  // The sketch stops before the last save, so nothing writes under it.
  { std::lock_guard<std::mutex> lk(sk.mu); sk.quit = true; }
  sk.go.notify_one();
  sketchThread.join();
  flushBeforePowerLoss("app quit");
  saveNow();
  if (upPrev) SDL_DestroyTexture(upPrev);
  SDL_DestroyTexture(tex);
  SDL_DestroyRenderer(ren);
  SDL_DestroyWindow(win);
  SDL_Quit();
  return 0;
}
