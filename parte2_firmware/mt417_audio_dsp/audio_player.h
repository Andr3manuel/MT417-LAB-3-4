#pragma once
#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4 (Problema 11: Reproductor MP3, WAV, ADPCM y WVL)
// Decodificador MP3 punto fijo (libhelix-mp3), WAV PCM 16-bit, IMA ADPCM 0x0011
// y Wavelet .wvl. Lectura SD aislada en Core 0 via StreamBuffer -> decodificacion
// y mezcla estereo->mono pre-DSP en Core 1.
// =============================================================================

struct PlayerInfo {
  char     filename[40];
  char     formatTag[12];
  uint32_t sampleRate;
  uint16_t channels;
  uint32_t bitrateKbps;
  uint32_t elapsedSec;
  uint32_t totalSec;
  bool     playing;
  bool     paused;
};

bool       audio_player_init();
bool       audio_player_open(const char* path);
void       audio_player_close();
void       audio_player_set_paused(bool paused);
void       audio_player_toggle_pause();
bool       audio_player_is_playing();
bool       audio_player_is_paused();

// Llamar desde Core 0 (task_sd_io) para rellenar el StreamBuffer sin bloquear Core 1
void       audio_player_service_sd_read();

// Llamar desde Core 1 (task_dsp): entrega hasta maxFrames muestras mono float [-1, 1]
size_t     audio_player_decode_block(float* outMono, size_t maxFrames);
uint32_t   audio_player_take_decode_us();

PlayerInfo audio_player_get_info();
float      audio_player_get_progress();
