// Host versions of the three hardware modules. The sprite loader is the real
// TPK2/TPTH parser, just reading from a directory instead of the SD card.
#include "Arduino.h"
#include "sdmon.h"
#include "rtcbat.h"
#include "audio.h"
#include "linknow.h"
#include "link_radio.h"
#include "../../adpcm.h"
#include <cstdio>
#include <string>

// Baked in by build.sh from the repo location; --sprites <dir> overrides it.
#ifndef SPRITE_DIR
#define SPRITE_DIR "../sdcard/mons"
#endif
static std::string g_spriteDir = SPRITE_DIR;
void emuSetSpriteDir(const char *d) { g_spriteDir = d; }

bool sdReady = true;
bool sdDirty = false;
// The firmware rescans region art when a pack lands over PUT. There is no card
// here and no PUT path, so the flag never sets and the scan is a no-op -- but both
// symbols are referenced from loop(), so they have to exist to link.
bool sdArtDirty = false;
#ifndef TAMA_HOST_FILES
void sdScanRegionArt(bool) {}
#endif
// Nothing sets it here, as there is no PUT; transfer_test sets it by hand.
bool sdThumbsDirty = false;
// No PUT path here either; transfer_test sets sdTransferAt to stand in for one.
uint32_t sdTransferAt = 0;
uint16_t sdTransferFiles = 0;
SdThumbs thumbs;

#ifdef TAMA_HOST_FILES
// The platform layer owns file access (Android: sprites read out of the .pak
// bundles inside the APK, which are not files at all). Everything below --
// the TPK2/TPTH parsers -- stays shared, so there is one copy of each.
uint8_t *hostSlurp(const std::string &path, uint32_t *size);
static uint8_t *slurp(const std::string &path, uint32_t *size) { return hostSlurp(path, size); }
#else
static uint8_t *slurp(const std::string &path, uint32_t *size) {
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) return nullptr;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n <= 0) { fclose(f); return nullptr; }
  uint8_t *b = (uint8_t *)malloc(n);
  if (!b || fread(b, 1, n, f) != (size_t)n) { free(b); fclose(f); return nullptr; }
  fclose(f);
  *size = (uint32_t)n;
  return b;
}
#endif

// Two bugs lived in the first four lines of this, and both were INVISIBLE:
//
// 1. The path went into `char p[64]`. g_spriteDir is an ABSOLUTE path baked in at
//    compile time, so on a normal checkout the result is ~69 characters --
//    snprintf truncated it, fopen failed, and every sprite silently did not load.
//    The only symptom was creatures drawn as bare dex numbers, which looks
//    exactly like "no sprites installed". It is a std::string now, the same as
//    SdThumbs::load() below, so there is no length to get wrong.
//
// 2. `dexNum > 999` -- a literal that did not grow with the dex. DEX_COUNT is
//    1025, so the last 26 species could never load however long the buffer was.
//    CLAUDE.md § "uint8_t with a dex of 386" is a list of exactly this, and this
//    is the same mistake wearing a different width.
//
// sprite_test catches both, and could not run at all until unpack_bundle.py
// existed -- so a test written to catch a sprite-truncation bug was skipped on
// every machine while a sprite-truncation bug sat two lines away from it.
static bool pmdParse(PmdMon &m, uint32_t size);

bool PmdMon::load(int16_t dexNum, bool shiny) {
  if (dexNum < 1 || dexNum > DEX_COUNT) return false;
  unload();
  char name[24];
  snprintf(name, sizeof(name), "/p%s%03u.bin", shiny ? "s" : "", (unsigned)dexNum);
  uint32_t size = 0;
  blob = slurp(g_spriteDir + name, &size);
  if (!blob && shiny) {
    // No shiny variant packed: fall back to the normal one, as the firmware does.
    snprintf(name, sizeof(name), "/p%03u.bin", (unsigned)dexNum);
    blob = slurp(g_spriteDir + name, &size);
  }
  if (!blob) return false;
  if (!pmdParse(*this, size)) return false;
  dex = dexNum;
  form = 0;
  loaded = true;
  return true;
}

// The Android fork's adventure forms (sdmon.h). The same parser as load(), so
// a form is held to every check a species is.
bool PmdMon::loadForm(int16_t dexNum, uint8_t sub, bool shiny) {
  if (dexNum < 1 || dexNum > DEX_COUNT || sub == 0) return false;
  unload();
  char name[24];
  snprintf(name, sizeof(name), "/f%s%04u_%02u.bin", shiny ? "s" : "", (unsigned)dexNum, (unsigned)sub);
  uint32_t size = 0;
  blob = slurp(g_spriteDir + name, &size);
  if (!blob && shiny) {
    // No shiny art for this form: the plain form, never the species' sprite.
    snprintf(name, sizeof(name), "/f%04u_%02u.bin", (unsigned)dexNum, (unsigned)sub);
    blob = slurp(g_spriteDir + name, &size);
  }
  if (!blob) return false;
  if (!pmdParse(*this, size)) return false;
  dex = dexNum;
  form = sub;
  loaded = true;
  return true;
}

// TPK2 into m.acts, from m.blob. Unloads and returns false on anything short
// or malformed.
static bool pmdParse(PmdMon &m, uint32_t size) {
  uint8_t *blob = m.blob;
  if (size < 7 || memcmp(blob, "TPK2", 4) != 0) { m.unload(); return false; }

  uint8_t nActs = blob[4];
  memcpy(&m.palCount, blob + 5, 2);
  if (m.palCount > 256 || (uint32_t)7 + m.palCount * 2 > size) { m.unload(); return false; }
  memcpy(m.pal, blob + 7, m.palCount * 2);

  const uint8_t *q = blob + 7 + m.palCount * 2, *end = blob + size;
  for (uint8_t i = 0; i < nActs && q + 4 <= end; i++) {
    uint8_t id = q[0], w = q[1], h = q[2], nf = q[3];
    q += 4;
    if (id >= PMD_NACTS || nf > 24) { m.unload(); return false; }
    uint32_t bytes = (uint32_t)nf * 2 + (uint32_t)w * h * nf;
    if (w == 0 || h == 0 || nf == 0 || q + bytes > end) { m.unload(); return false; }
    PmdAct &a = m.acts[id];
    a.w = w; a.h = h; a.frames = nf;
    for (uint8_t k = 0; k < nf; k++) { a.ms[k] = q[0] | (q[1] << 8); q += 2; }
    a.data = q;
    q += (uint32_t)w * h * nf;
    uint8_t base = 1;
    for (uint8_t f = 0; f < nf; f++) {
      const uint8_t *fr = a.data + (uint32_t)f * w * h;
      for (int r = h - 1; r >= 0; r--) {
        bool any = false;
        for (int c = 0; c < w && !any; c++) if (fr[r * w + c] != 0xFF) any = true;
        if (any) { if (r + 1 > base) base = r + 1; break; }
      }
    }
    a.base = base;
  }
  return true;
}

void PmdMon::unload() {
  if (blob) { free(blob); blob = nullptr; }
  for (auto &a : acts) { a.w = a.h = a.frames = a.base = 0; a.data = nullptr; }
  loaded = false;
}

bool SdThumbs::load(const char *file) {
  uint32_t size = 0;
  // The firmware's twin reads into a fresh buffer too, so a failed reload keeps the old one.
  uint8_t *next = slurp(g_spriteDir + "/" + file, &size);
  if (!next) { Serial.printf("emu: no %s\n", file); return false; }
  if (size < 6 || memcmp(next, "TPTH", 4) != 0) { free(next); return false; }
  free(data);
  data = next;
  memcpy(&count, data + 4, 2);
  loaded = true;
  Serial.printf("emu: thumbnails loaded: %u\n", count);
  return true;
}

const uint8_t *SdThumbs::get(int16_t dex) const {
  if (!loaded || dex < 1 || dex > count) return nullptr;
  uint32_t off;
  memcpy(&off, data + 6 + 4 * (dex - 1), 4);
  return data + off;
}

bool SdMon::load(int16_t, bool) { return false; }   // legacy TPK1 path unused
void SdMon::unload() { if (data) { free(data); data = nullptr; } loaded = false; }
bool sdBegin(bool) {
  Serial.printf("emu: sprites from %s\n", g_spriteDir.c_str());
#ifdef TAMA_HOST_FILES
  sdScanRegionArt();   // the platform may ship only some packs, as a card may
#endif
  return true;
}
bool sdSerialCommand(const String &) { return false; }

// --- RTC / battery / PMU ---
#ifdef TAMA_HOST_WALLCLOCK
// A phone has a real, network-set clock, which is the whole point of offline
// progression: the board's RTC is a stand-in for exactly this.
//
// The board's "epoch" is LOCAL wall-clock seconds, not UTC: the RTC is set by
// hand to the time on the player's wall, and Pet::isNightHour() and the scene
// read the hour as epoch % 86400. So the phone's UTC offset is added here, or a
// player in Brisbane sees midnight at noon (which is how this was found).
// RTCSET still works, as an offset on top, so the clock commands behave the same.
//
// The offset is phoneClockZone(), not the system's read fresh: a zone change
// between two readings would otherwise count as time passing. See
// android/app/src/main/cpp/phone_clock.h.
#include <ctime>
int32_t phoneClockZone();
static int64_t g_epochOffset = 0;
static int64_t localWallSeconds() {
  return (int64_t)time(nullptr) + phoneClockZone();
}
bool rtcBegin() { return true; }
uint32_t rtcEpoch() { return (uint32_t)(localWallSeconds() + g_epochOffset); }
void rtcSetEpoch(uint32_t e) { g_epochOffset = (int64_t)e - localWallSeconds(); }
#else
static uint32_t g_epoch = 0;
bool rtcBegin() { return true; }
uint32_t rtcEpoch() { return g_epoch + millis() / 1000; }
void rtcSetEpoch(uint32_t e) { g_epoch = e - millis() / 1000; }
#endif
bool batBegin() { return true; }
void pmuEnablePanel() {}
#ifndef TAMA_HOST_BATTERY   // a phone host reports its own (android_main.cpp)
int batPercent() { return 87; }
bool batCharging() { return false; }
#endif
bool usbPresent() { return true; }
bool usbPresentNow() { return true; }
void cpuLightSleep(uint32_t) {}
bool batShouldShutdown() { return false; }
void batPowerOff() {}
void batSetPollMs(uint32_t) {}
void pwrSetup() {}
void pwrPoll() {}
bool pwrShortPressed() { return false; }
// There is no PMU here, so neither of these can ever fire. What the firmware
// does when they do is a hardware path -- see the flush in loop() -- and faking
// it from a stub would only prove the stub. powerloss_test drives the same
// flush through Pet directly instead.
bool pwrLongPressed() { return false; }
bool batLowWarning() { return false; }
uint32_t pmuReadErrors() { return 0; }

// --- IMU (stubbed; steps_test drives StepDetector directly) ---
#include "../../imu.h"
bool imuBegin() { return false; }
bool imuPresent() { return false; }
void imuSetEnabled(bool) {}
bool imuReadAccel(float &, float &, float &) { return false; }

// --- NVS headroom (nvsinfo.cpp on the board) ---
// The emulator's NVS is a std::map in Preferences.h: there is no partition to
// exhaust, so this reports a healthy, fixed figure rather than pretending to
// model page accounting it does not have.
bool nvsEntryStats(uint32_t *used, uint32_t *available, uint32_t *total) {
  if (used) *used = 0;
  if (available) *available = 630;   // ~5 pages of a stock 20 KB nvs
  if (total) *total = 630;
  return true;
}
bool nvsLowOnSpace() { return false; }
void nvsReport(const char *) {}

// --- audio (silent) ---
#ifndef TAMA_REAL_AUDIO
void audioBegin() {}
// Counted, like the cry below: whether the game ASKS for an effect is logic,
// and a screen that asks on every frame is a bug the ear finds long before a
// test does (advscreen_test).
int g_emuSfxCount = 0;
void sfxPlay(uint8_t) { g_emuSfxCount++; }
// The per-species chirp. Counted rather than discarded, so the tests can prove a
// cry was ASKED FOR at the right moments -- the emulator structurally cannot judge
// how one SOUNDS (CLAUDE.md is explicit about that), but whether the game requests
// one is ordinary logic and belongs under test.
int g_emuCryCount = 0;
int16_t g_emuCryDex = 0;
void audioCry(int16_t dex) { g_emuCryDex = dex; g_emuCryCount++; }
#endif
// no radio here; the protocol itself is exercised by tests/link_test.cpp
struct Link;
// No radio here unless one is plugged in (link_radio.h): the phone and the
// desktop emulator's --net plug in UDP. The tests never do, which is why
// lossy_test drives Link directly instead of going through this.
LinkRadio gLinkRadio;
bool linkNowBegin(Link *l) { return gLinkRadio.begin && gLinkRadio.begin(l); }
void linkNowEnd() { if (gLinkRadio.end) gLinkRadio.end(); }
bool linkNowUp() { return gLinkRadio.up && gLinkRadio.up(); }
void linkNowPoll() { if (gLinkRadio.poll) gLinkRadio.poll(); }
static LinkNowStats gNoStats;
const LinkNowStats &linkNowStats() { return gNoStats; }
// audio is silent here, but the sketch calls these, so they have to exist
#ifndef TAMA_REAL_AUDIO
static uint8_t g_emuVol = 7, g_emuMusic = 0;
static bool g_emuSnd = true;
void audioMusic(uint8_t id) { g_emuMusic = id; }
#include "../../music.h"
void audioPlayTrack(uint8_t track) { g_emuMusic = (track < MUSIC_TRACKS) ? 16 + track : 0; }
uint8_t audioTrackCount() { return MUSIC_TRACKS; }
uint8_t audioCurrentTrack() {
  return (g_emuMusic >= 16 && g_emuMusic < 16 + MUSIC_TRACKS) ? (uint8_t)(g_emuMusic - 16) : 0xFF;
}
const char *audioTrackName(uint8_t track) {
  return (track < MUSIC_TRACKS) ? MUSIC_TBL[track].name : "";
}
// ANDROID FORK: the same as audio.cpp's (audio.h).
bool audioTrackChannel(uint8_t track, uint8_t ch, const uint16_t **freq, const uint16_t **ms,
                       uint16_t *n, uint16_t *loop, uint16_t *stride) {
  if (track >= MUSIC_TRACKS || ch > 1) return false;
  const MusicTrack &t = MUSIC_TBL[track];
  const MusicNote *notes = ch ? t.ch2 : t.ch1;
  const uint16_t count = ch ? t.n2 : t.n1, lp = ch ? t.loop2 : t.loop1;
  *freq = &notes[0].freq;
  *ms = &notes[0].ms;
  *n = count;
  *loop = lp < count ? lp : 0;
  *stride = (uint16_t)sizeof(MusicNote);
  return true;
}
bool audioTrackMelody(uint8_t track, const uint16_t **freq, const uint16_t **ms,
                      uint16_t *n, uint16_t *loop, uint16_t *stride) {
  return audioTrackChannel(track, 0, freq, ms, n, loop, stride);
}
// Nothing sounds here, so there is no heard position -- unless a test sets
// one, to play the part of a speaker that runs behind (parkgame_test).
int32_t g_emuMusicPos = AUDIO_POS_NONE;
int g_emuRestarts = 0;
uint32_t audioOutLatencyMs() { return 0; }
void audioRestartTrack(uint8_t track) { g_emuRestarts++; audioPlayTrack(track); }
int32_t audioMusicPosMs() { return audioCurrentTrack() == 0xFF ? AUDIO_POS_NONE : g_emuMusicPos; }
// Counted, like sfxPlay(): whether a hit ASKS for its click is logic.
int g_emuTicks = 0, g_emuStrongTicks = 0;
bool g_emuTickMode = false;
uint16_t g_emuTickFreq = 0;
void audioHitTick(uint16_t gbFreq, bool strong) { g_emuTicks++; g_emuStrongTicks += strong; g_emuTickFreq = gbFreq; }
void audioTickMode(bool on) { g_emuTickMode = on; }
void audioSetVolume(uint8_t v) { g_emuVol = v > 10 ? 10 : v; }
uint8_t audioVolume() { return g_emuVol; }
void audioSetEnabled(bool on) { g_emuSnd = on; }
bool audioEnabled() { return g_emuSnd; }
#endif

// Why the last run ended. The tests link this file but not main_sdl.cpp, so the
// state lives here and the GUI sets it after reading a simulated crash.
static int g_resetReason = ESP_RST_POWERON;
esp_reset_reason_t emuResetReason() { return g_resetReason; }
void emuSetResetReason(int r) { g_resetReason = r; }

bool sdLoadCry(int16_t dexNum, uint8_t **outBuf, uint32_t *outLen) {
  if (!sdReady || !outBuf || !outLen || dexNum < 1 || dexNum > DEX_COUNT) return false;
  char name[28];
  snprintf(name, sizeof(name), "/../cries/c%03u.adp", (unsigned)dexNum);
  uint32_t size = 0;
  uint8_t *buf = slurp(g_spriteDir + name, &size);
  if (!buf) return false;
  if (!adpcmValidHeader(buf, size)) {
    free(buf);
    return false;
  }
  *outBuf = buf;
  *outLen = size;
  return true;
}
