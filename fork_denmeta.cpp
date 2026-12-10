// The Deep Den's meta progress: Heat, explorer rank, the journal and the
// Daily Dive. See fork_denmeta.h.
#include "fork_denmeta.h"
#include "fork.h"
#include "ckpt.h"
#include "pet.h"
#include "moves.h"
#include "types.h"
#include <Preferences.h>
#include <stdio.h>
#include <string.h>

DenMeta gDenMeta;

// Rank 1 is the base game less what the rows below it open: the story of
// A FALLEN STAR, partners past Hoenn, and three charms. Charms and stories
// are named by their table index (fork_denloot.cpp, fork_denevent.cpp),
// which is append-only.
const DenRankRow DEN_RANK_TBL[DEN_RANKS] = {
  {    0, DU_NONE, 0 },
  {   60, DU_STORY, 4 },       // A FALLEN STAR (JIRACHI)
  {  150, DU_CHARM, 6 },       // QUICK CLAW
  {  270, DU_PARTNERS, 721 },  // partners from Sinnoh, Unova and Kalos
  {  420, DU_CHARM, 11 },      // ROCKY HELMET
  {  600, DU_PARTNERS, 0 },    // partners from every generation (0: no limit)
  {  800, DU_CHARM, 13 },      // ASSAULT VEST
  { 1050, DU_DUST, DEN_RANK_DUST },
  { 1350, DU_REROLL, 1 },
};
static const int16_t DEN_PARTNER_DEX_START = 386;   // Kanto to Hoenn

uint8_t denRankFor(uint32_t xp) {
  uint8_t r = 0;
  for (uint8_t i = 1; i < DEN_RANKS; i++)
    if (xp >= DEN_RANK_TBL[i].xp) r = i;
  return r;
}

// Whether `kind` with `arg` is held back until some rank, and if so which.
static bool lockedUntil(uint8_t kind, uint16_t arg, uint8_t &rank) {
  for (uint8_t i = 1; i < DEN_RANKS; i++)
    if (DEN_RANK_TBL[i].kind == kind && DEN_RANK_TBL[i].arg == arg) { rank = i; return true; }
  return false;
}

bool denStoryOpen(uint8_t rank, uint8_t story) {
  uint8_t at;
  return !lockedUntil(DU_STORY, story, at) || rank >= at;
}

bool denCharmOpen(uint8_t rank, uint8_t charm) {
  uint8_t at;
  return !lockedUntil(DU_CHARM, charm, at) || rank >= at;
}

int16_t denPartnerDexMax(uint8_t rank) {
  int16_t max = DEN_PARTNER_DEX_START;
  for (uint8_t i = 1; i <= rank && i < DEN_RANKS; i++)
    if (DEN_RANK_TBL[i].kind == DU_PARTNERS) max = DEN_RANK_TBL[i].arg ? (int16_t)DEN_RANK_TBL[i].arg : DEX_COUNT;
  return max > DEX_COUNT ? DEX_COUNT : max;
}

uint16_t denStartDust(uint8_t rank) {
  uint16_t d = 0;
  for (uint8_t i = 1; i <= rank && i < DEN_RANKS; i++)
    if (DEN_RANK_TBL[i].kind == DU_DUST) d += DEN_RANK_TBL[i].arg;
  return d;
}

uint8_t denFreeRerolls(uint8_t rank) {
  uint8_t n = 0;
  for (uint8_t i = 1; i <= rank && i < DEN_RANKS; i++)
    if (DEN_RANK_TBL[i].kind == DU_REROLL) n = (uint8_t)(n + DEN_RANK_TBL[i].arg);
  return n;
}

uint8_t denHeatOpen(const DenMeta &m) {
  uint8_t open = 0;
  for (uint8_t h = 0; h < DEN_HEAT_MAX; h++)
    if ((m.heatWon >> h) & 1) open = (uint8_t)(h + 1);
  return open;
}

uint32_t denDailySeed(uint32_t day) {
  // murmur3's finaliser over the day: every player's phone draws the same.
  uint32_t x = day * 0x9E3779B1u + 0xD1E5u;
  x ^= x >> 16; x *= 0x85EBCA6Bu;
  x ^= x >> 13; x *= 0xC2B2AE35u;
  x ^= x >> 16;
  return x ? x : 1;
}

bool denDailyOpen(const DenMeta &m, uint32_t day) { return m.diveDay != day; }

uint32_t denRunXp(const DenRunSummary &s) {
  uint32_t xp = (uint32_t)s.depth * DEN_XP_FLOOR + (uint32_t)s.alphas * DEN_XP_ALPHA +
                (uint32_t)s.bosses * DEN_XP_BOSS + (s.won ? DEN_XP_WIN : 0);
  return xp * denHeatRewardPct(s.heat) / 100;
}

bool denMetaLog(const DenRunSummary &s, uint32_t *xpOut) {
  DenMeta &m = gDenMeta;
  if (xpOut) *xpOut = 0;
  // Only a run this record started, and only once.
  if (!s.runNo || s.runNo == m.logged || (int32_t)(s.runNo - m.logged) < 0) return false;
  const uint32_t xp = denRunXp(s);
  m.logged = s.runNo;
  m.xp += xp;
  if (m.runs < 0xFFFF) m.runs++;
  if (s.won && m.wins < 0xFFFF) m.wins++;
  if (s.won && s.heat < 16) m.heatWon |= (uint16_t)(1u << s.heat);
  if (s.won && s.partnerType) m.typeClears |= 1u << (s.partnerType - 1);
  m.alphas = (uint16_t)(m.alphas + s.alphas < 0xFFFF ? m.alphas + s.alphas : 0xFFFF);
  m.bosses = (uint16_t)(m.bosses + s.bosses < 0xFFFF ? m.bosses + s.bosses : 0xFFFF);
  if (s.bestHit > m.bestHit) {
    m.bestHit = s.bestHit;
    m.bestHitDex = s.bestHitDex;
    m.bestHitMv = s.bestHitMv;
  }
  if (s.depth > m.deepest) m.deepest = s.depth;
  if (s.daily) {
    if (s.depth > m.dailyBest) m.dailyBest = s.depth;
    if (s.day == m.diveDay) {
      if (s.depth > m.diveDepth) m.diveDepth = s.depth;
      m.diveWon |= s.won;
    }
  }
  denMetaSave();
  if (xpOut) *xpOut = xp;
  return true;
}

uint32_t denMetaStart(bool daily, uint32_t day) {
  DenMeta &m = gDenMeta;
  m.started++;
  if (!m.started) m.started = 1;   // 0 means "not one of ours"
  if (daily) {
    m.diveDay = day;
    m.diveDepth = 0;
    m.diveWon = false;
  }
  denMetaSave();
  return m.started;
}

// --- the record ---
//
// Body, by offset, APPEND-ONLY: a reader takes the prefix it knows, and a
// shorter record leaves the newer fields at their defaults.
#define DMT_BODY 46   // u32 xp started logged | u16 runs wins heatWon | u32 typeClears |
                      // u16 alphas bosses bestHit bestHitDex | bestHitMv deepest dailyBest diveDepth |
                      // u32 diveDay | diveWon pad

uint16_t denMetaEncode(const DenMeta &m, uint8_t *buf, size_t cap, uint32_t generation) {
  const size_t bodyEnd = CKPT_HDR + DMT_BODY;
  if (cap < bodyEnd + CKPT_CRC) return 0;
  memset(buf, 0, bodyEnd + CKPT_CRC);
  uint8_t *b = buf + CKPT_HDR;
  ckptWr32(b + 0, m.xp);
  ckptWr32(b + 4, m.started);
  ckptWr32(b + 8, m.logged);
  ckptWr16(b + 12, m.runs);
  ckptWr16(b + 14, m.wins);
  ckptWr16(b + 16, m.heatWon);
  ckptWr32(b + 18, m.typeClears);
  ckptWr16(b + 22, m.alphas);
  ckptWr16(b + 24, m.bosses);
  ckptWr16(b + 26, m.bestHit);
  ckptWr16(b + 28, m.bestHitDex);
  b[30] = m.bestHitMv; b[31] = m.deepest; b[32] = m.dailyBest; b[33] = m.diveDepth;
  ckptWr32(b + 34, m.diveDay);
  b[38] = m.diveWon ? 1 : 0;
  return ckptSeal(buf, bodyEnd, DEN_META_MAGIC, DEN_META_VERSION, generation);
}

bool denMetaDecode(const uint8_t *buf, uint16_t n, DenMeta &out) {
  out = DenMeta();
  if (n < CKPT_HDR + DMT_BODY + CKPT_CRC) return false;
  const uint8_t *b = buf + CKPT_HDR;
  DenMeta m;
  m.xp = ckptRd32(b + 0);
  m.started = ckptRd32(b + 4);
  m.logged = ckptRd32(b + 8);
  m.runs = ckptRd16(b + 12);
  m.wins = ckptRd16(b + 14);
  m.heatWon = ckptRd16(b + 16);
  m.typeClears = ckptRd32(b + 18);
  m.alphas = ckptRd16(b + 22);
  m.bosses = ckptRd16(b + 24);
  m.bestHit = ckptRd16(b + 26);
  m.bestHitDex = ckptRd16(b + 28);
  m.bestHitMv = b[30]; m.deepest = b[31]; m.dailyBest = b[32]; m.diveDepth = b[33];
  m.diveDay = ckptRd32(b + 34);
  m.diveWon = b[38] & 1;
  if (m.bestHitDex > DEX_COUNT || m.bestHitMv >= MOVE_COUNT || m.wins > m.runs ||
      (m.heatWon >> (DEN_HEAT_MAX + 1)) || (m.typeClears >> TYPE_COUNT))
    return false;
  out = m;
  return true;
}

static Preferences gMetaPrefs;   // its own handle, never copied
static bool gMetaOpen = false;
static uint32_t gMetaGen = 0;

void denMetaBegin() {
  gDenMeta = DenMeta();
  gMetaGen = 0;
  if (!forkFeatures()) return;
  if (!gMetaOpen) gMetaOpen = gMetaPrefs.begin("tamapoke", false);
  if (!gMetaOpen) {
    Serial.println("save: NVS would not open for the Den's meta record");
    return;
  }
  static uint8_t buf[DEN_META_CAP];
  const uint16_t n = ckptReadNewest(gMetaPrefs, "dmtA", "dmtB", DEN_META_MAGIC, buf, sizeof(buf));
  if (!n) return;
  gMetaGen = ckptRd32(buf + 8);
  if (!denMetaDecode(buf, n, gDenMeta)) Serial.println("save: the Den's meta record did not decode");
}

bool denMetaSave() {
  if (!forkFeatures() || !gMetaOpen) return false;
  static uint8_t buf[DEN_META_CAP];
  const uint32_t next = gMetaGen + 1;
  const uint16_t n = denMetaEncode(gDenMeta, buf, sizeof(buf), next);
  if (!n) return false;
  const char *key = ckptSlot(next, "dmtA", "dmtB");
  if (gMetaPrefs.putBytes(key, buf, n) != n) {
    Serial.printf("save: the Den's meta record (%s) did not write\n", key);
    return false;
  }
  gMetaGen = next;
  return true;
}

static const char *const RULE_WORD[DEN_HEAT_MAX + 1] = {
  "base game",
  "alphas twice as common",
  "Kecleon charges 25% more",
  "bosses get a third phase",
  "wild foes and alphas play the matchup",
  "foes +2 levels",
  "camps heal 25%",
  "bosses play the matchup",
  "3 hearts",
  "alphas +1 shield",
  "the last boss is a box legendary, 4 phases",
};

void denMetaPrint() {
  const DenMeta &m = gDenMeta;
  const uint8_t rank = denRankFor(m.xp);
  Serial.printf("den meta: explorer rank %u  xp %lu", rank + 1, (unsigned long)m.xp);
  if (rank + 1 < DEN_RANKS) Serial.printf(" (next at %lu)", (unsigned long)DEN_RANK_TBL[rank + 1].xp);
  Serial.printf("\n  runs %u  wins %u  alphas %u  bosses %u\n", m.runs, m.wins, m.alphas, m.bosses);
  const uint8_t open = denHeatOpen(m);
  Serial.printf("  heat open 0-%u, won:", open);
  for (uint8_t h = 0; h <= DEN_HEAT_MAX; h++)
    if ((m.heatWon >> h) & 1) Serial.printf(" %u", h);
  Serial.printf("\n");
  for (uint8_t h = 0; h <= DEN_HEAT_MAX; h++)
    Serial.printf("  heat %2u: %s%s\n", h, RULE_WORD[h], h > open ? "  (locked)" : "");
  Serial.printf("  partners up to dex %d, start dust %u, free rerolls %u\n", denPartnerDexMax(rank),
                denStartDust(rank), denFreeRerolls(rank));
  Serial.printf("  journal: deepest %u, deepest dive %u, best hit %u", m.deepest, m.dailyBest, m.bestHit);
  if (m.bestHitDex && m.bestHitDex <= DEX_COUNT && m.bestHitMv && m.bestHitMv < MOVE_COUNT)
    Serial.printf(" (%s, %s)", DEX_TBL[m.bestHitDex].name, MOVE_TBL[m.bestHitMv].name);
  Serial.printf("\n  cleared with a partner of type:");
  for (uint8_t t = 0; t < TYPE_COUNT; t++)
    if ((m.typeClears >> t) & 1) Serial.printf(" %s", typeName(t));
  Serial.printf("\n");
}
