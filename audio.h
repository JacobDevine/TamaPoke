#pragma once
#include <stdint.h>

// Efectos de sonido del juego (cola, no bloqueante). El orden coincide con la
// tabla SFX de audio.cpp.
enum Sfx : uint8_t {
  SFX_TAP = 0,  // tocar / boton
  SFX_EAT,      // comer
  SFX_PLAY,     // punto del minijuego / golpe
  SFX_HEART,    // le gusta / mimo
  SFX_HATCH,    // eclosion
  SFX_EVOLVE,   // evolucion
  SFX_MEDAL,    // medalla / hito
  SFX_DENY,     // accion no permitida
  SFX_BYE,      // despedida
  SFX_LEVEL,    // sube de nivel
  // battle cues: a fight in silence is what made it feel flat
  SFX_HIT,      // a physical move landing
  SFX_BEAM,     // a special move
  SFX_STATUS,   // a status move or an ailment taking hold
  SFX_SUPER,    // super effective
  SFX_FAINT,    // something goes down
  SFX_VICTORY,  // the fight is won
  SFX_COUNT
};

// Background music. One square-wave voice and a single blocking audio task, so
// this is not mixed with the effects -- the task plays the tune a note at a
// time and hands the voice to any effect that arrives, resuming after. An
// effect therefore always cuts through, which is what you want anyway.
enum Music : uint8_t { MUS_NONE = 0, MUS_BATTLE, MUS_VICTORY };
void audioMusic(uint8_t id);
// Any tune in music.h by its MUSIC_TBL index, looped (the jukebox path).
void audioPlayTrack(uint8_t track);
uint8_t audioTrackCount();
uint8_t audioCurrentTrack();
const char *audioTrackName(uint8_t track);
// ANDROID FORK: a tune's first channel as two strided fields, for the park's
// rhythm game (fork_rhythm.h): note i's frequency register (0 = rest) is at
// (const uint8_t *)freq + i * stride, its length in ms likewise from ms. After
// the last note it restarts at `loop`, as the player does. False past the table.
bool audioTrackMelody(uint8_t track, const uint16_t **freq, const uint16_t **ms,
                      uint16_t *n, uint16_t *loop, uint16_t *stride);
// ANDROID FORK: either channel, 0 the melody and 1 the second voice, in the
// same shape. False past the table or past channel 1.
bool audioTrackChannel(uint8_t track, uint8_t ch, const uint16_t **freq, const uint16_t **ms,
                       uint16_t *n, uint16_t *loop, uint16_t *stride);
// ANDROID FORK: plays `track` from its first note, even if it is the tune
// already playing (audioPlayTrack() leaves that one alone).
void audioRestartTrack(uint8_t track);
// ANDROID FORK: how far into the track the SPEAKER is, in ms -- what the
// player hears now, not what has been rendered -- so the rhythm game can keep
// its notes on the music. AUDIO_POS_NONE when no tune is sounding (sound off,
// no device, the emulator), AUDIO_POS_STARTING while a restart has not reached
// the speaker yet. May run a little below 0 just after a start.
#define AUDIO_POS_NONE ((int32_t)-0x40000000)
#define AUDIO_POS_STARTING ((int32_t)-0x3FFFFFFF)
int32_t audioMusicPosMs();
// ANDROID FORK: what audioMusicPosMs() takes off for the way to the speaker,
// now, in ms (0 on the board). For the rhythm game's log.
uint32_t audioOutLatencyMs();
// ANDROID FORK: the rhythm game's soft blip on a hit, an octave above `gbFreq`
// (the tune's pitch at that note, Game Boy register; 0 for a fixed one), a
// little louder for a PERFECT. It sounds over the music instead of
// interrupting it (sfxPlay() would pause the tune and pull it off the notes).
// audioTickMode(true) for a round makes the audio task check for one every
// 10 ms instead of every 60.
void audioHitTick(uint16_t gbFreq, bool strong);
void audioTickMode(bool on);

// 0..10. Stored, and applied as the square wave's amplitude; 0 is silence
// without disabling the system, which is what a mute expects to do.
void audioSetVolume(uint8_t v);
uint8_t audioVolume();

void audioBegin();          // init ES8311 + I2S + amplificador + tarea de audio
void sfxPlay(uint8_t id);   // encola un efecto (no bloquea el loop)
void audioSetEnabled(bool on);
bool audioEnabled();

// A species' own chirp. SYNTHESISED, not sampled -- see cry.h for how it is
// derived and why there is no recorded audio in this project at all.
//
// It shares the effect queue with sfxPlay(), so it is equally non-blocking and is
// equally dropped when the queue is full. sfxPlay() keeps its one-byte signature:
// the queue element grew to carry a dex number, and that is private to audio.cpp.
void audioCry(int16_t dex);
