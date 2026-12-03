#include "audio_synth.h"
#include <math.h>
#include <string.h>

static constexpr float TWO_PI_F = 6.28318530718f;

struct NoteEvent {
  float    freqHz;
  uint16_t durMs;
};

static const NoteEvent kOdeToJoy[] = {
  {329.63f, 260}, {329.63f, 260}, {349.23f, 260}, {392.00f, 260},
  {392.00f, 260}, {349.23f, 260}, {329.63f, 260}, {293.66f, 260},
  {261.63f, 260}, {261.63f, 260}, {293.66f, 260}, {329.63f, 260},
  {329.63f, 390}, {293.66f, 130}, {293.66f, 520},
  {329.63f, 260}, {329.63f, 260}, {349.23f, 260}, {392.00f, 260},
  {392.00f, 260}, {349.23f, 260}, {329.63f, 260}, {293.66f, 260},
  {261.63f, 260}, {261.63f, 260}, {293.66f, 260}, {329.63f, 260},
  {293.66f, 390}, {261.63f, 130}, {261.63f, 520}
};

static const NoteEvent kTetrisTheme[] = {
  {659.25f, 340}, {493.88f, 170}, {523.25f, 170}, {587.33f, 340},
  {523.25f, 170}, {493.88f, 170}, {440.00f, 340}, {440.00f, 170},
  {523.25f, 170}, {659.25f, 340}, {587.33f, 170}, {523.25f, 170},
  {493.88f, 510}, {523.25f, 170}, {587.33f, 340}, {659.25f, 340},
  {523.25f, 340}, {440.00f, 340}, {440.00f, 450}, {0.0f,    150}
};

static const SynthTrackInfo kTracks[] = {
  {"1. Tono Puro (Var)",  "Senoide pura configurable (Prob. 7c/11e)", TIMBRE_PURE_SINE},
  {"2. Barrido Log",      "Chirp 100 Hz - 8 kHz (Prob. 8e/9d)",       TIMBRE_LOG_SWEEP},
  {"3. Ruido Blanco",     "Excitacion banda ancha para EQ/Filtros",   TIMBRE_WHITE_NOISE},
  {"4. Himno Alegria",    "Melodia Beethoven (timbre armonico)",      TIMBRE_WARM_BELL},
  {"5. Tetris 8-Bit",     "Korobeiniki (onda retro rica en agudos)",  TIMBRE_RETRO_CHIP}
};

static constexpr uint8_t kNumTracks = sizeof(kTracks) / sizeof(kTracks[0]);

static volatile uint8_t  s_currentTrack = 0;
static volatile bool     s_isPlaying    = false;
static volatile bool     s_resetPending = true;
static volatile float    s_progress     = 0.0f;
static volatile float    s_toneHz       = 1000.0f;

// Estado interno del sintetizador (Core 1)
static double   s_phase         = 0.0;
static uint32_t s_sweepSample   = 0;
static size_t   s_noteIdx       = 0;
static uint32_t s_noteSamplePos = 0;
static uint32_t s_rngState      = 0x12345678u;

// Estado para barrido logaritmico finito (loopback digital Prob. 8e/9d)
static double   s_finPhase      = 0.0;
static uint32_t s_finPos        = 0;
static uint32_t s_finTotal      = 0;
static float    s_finF0         = 50.0f;
static float    s_finF1         = 8000.0f;

static inline float next_white_noise() {
  uint32_t x = s_rngState;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  s_rngState = x;
  // Rango aproximado [-0.35, +0.35] para headroom seguro en EQ +12 dB
  return ((float)(int32_t)x / 2147483648.0f) * 0.35f;
}

static void get_melody_table(uint8_t idx, const NoteEvent*& tbl, size_t& len) {
  if (idx == 3) {
    tbl = kOdeToJoy;
    len = sizeof(kOdeToJoy) / sizeof(kOdeToJoy[0]);
  } else {
    tbl = kTetrisTheme;
    len = sizeof(kTetrisTheme) / sizeof(kTetrisTheme[0]);
  }
}

void audio_synth_init() {
  s_currentTrack = 0;
  s_isPlaying    = false;
  s_resetPending = true;
  s_progress     = 0.0f;
  s_toneHz       = 1000.0f;
}

uint8_t audio_synth_get_track_count() { return kNumTracks; }

const SynthTrackInfo& audio_synth_get_track_info(uint8_t index) {
  if (index >= kNumTracks) index = 0;
  return kTracks[index];
}

void audio_synth_play_track(uint8_t index) {
  if (index >= kNumTracks) index = 0;
  s_isPlaying    = false;
  s_currentTrack = index;
  s_resetPending = true;
  s_isPlaying    = true;
}

void audio_synth_toggle_pause() { s_isPlaying = !s_isPlaying; }
void audio_synth_stop()         { s_isPlaying = false; s_resetPending = true; s_progress = 0.0f; }
uint8_t audio_synth_get_current_track() { return s_currentTrack; }
bool    audio_synth_is_playing()        { return s_isPlaying; }
float   audio_synth_get_progress()      { return s_progress; }

void audio_synth_set_tone_freq(float hz) {
  if (hz < 50.0f)   hz = 50.0f;
  if (hz > 12000.0f) hz = 12000.0f;
  s_toneHz = hz;
}

float audio_synth_get_tone_freq() { return s_toneHz; }

void audio_synth_start_finite_sweep(float fStart, float fEnd, float durationSec, uint32_t sampleRate) {
  s_finF0    = fStart;
  s_finF1    = fEnd;
  s_finPhase = 0.0;
  s_finPos   = 0;
  s_finTotal = (uint32_t)(durationSec * (float)sampleRate);
  if (s_finTotal < 256) s_finTotal = 256;
}

bool audio_synth_render_finite_sweep(float* outMono, size_t numFrames, uint32_t sampleRate, bool* finished) {
  if (!outMono || numFrames == 0) return false;
  float ratio = s_finF1 / s_finF0;
  for (size_t i = 0; i < numFrames; ++i) {
    if (s_finPos >= s_finTotal) {
      outMono[i] = 0.0f;
    } else {
      float u = (float)s_finPos / (float)s_finTotal;
      float f = s_finF0 * powf(ratio, u);
      s_finPhase += (double)TWO_PI_F * (double)f / (double)sampleRate;
      if (s_finPhase >= (double)TWO_PI_F) s_finPhase -= (double)TWO_PI_F;
      // Ventana breve en extremos para evitar transitorio de arranque
      float env = 1.0f;
      if (s_finPos < 128) env = (float)s_finPos / 128.0f;
      else if (s_finPos + 128 > s_finTotal) env = (float)(s_finTotal - s_finPos) / 128.0f;
      outMono[i] = 0.40f * env * sinf((float)s_finPhase);
      s_finPos++;
    }
  }
  if (finished) *finished = (s_finPos >= s_finTotal);
  return true;
}

bool audio_synth_render_block(float* outMono, size_t numFrames, uint32_t sampleRate) {
  if (!s_isPlaying) {
    memset(outMono, 0, numFrames * sizeof(float));
    return false;
  }

  if (s_resetPending) {
    s_phase         = 0.0;
    s_sweepSample   = 0;
    s_noteIdx       = 0;
    s_noteSamplePos = 0;
    s_progress      = 0.0f;
    s_resetPending  = false;
  }

  uint8_t idx = s_currentTrack;
  TrackTimbre timbre = kTracks[idx].timbre;

  if (timbre == TIMBRE_PURE_SINE) {
    float freq = s_toneHz;
    if (freq > 0.45f * (float)sampleRate) freq = 0.45f * (float)sampleRate;
    double step = (double)TWO_PI_F * (double)freq / (double)sampleRate;
    for (size_t i = 0; i < numFrames; ++i) {
      outMono[i] = 0.90f * sinf((float)s_phase);
      s_phase += step;
      if (s_phase >= (double)TWO_PI_F) s_phase -= (double)TWO_PI_F;
    }
    s_sweepSample = (s_sweepSample + (uint32_t)numFrames) % (sampleRate * 2);
    s_progress = (float)s_sweepSample / (float)(sampleRate * 2);
    return true;
  }

  if (timbre == TIMBRE_LOG_SWEEP) {
    const uint32_t sweepTotal = sampleRate * 5;
    const float f0 = 100.0f;
    const float f1 = (sampleRate <= 16000) ? 7200.0f : 8000.0f;
    const float ratio = f1 / f0;
    for (size_t i = 0; i < numFrames; ++i) {
      float u = (float)s_sweepSample / (float)sweepTotal;
      float f = f0 * powf(ratio, u);
      s_phase += (double)TWO_PI_F * (double)f / (double)sampleRate;
      if (s_phase >= (double)TWO_PI_F) s_phase -= (double)TWO_PI_F;
      outMono[i] = 0.88f * sinf((float)s_phase);
      s_sweepSample++;
      if (s_sweepSample >= sweepTotal) s_sweepSample = 0;
    }
    s_progress = (float)s_sweepSample / (float)sweepTotal;
    return true;
  }

  if (timbre == TIMBRE_WHITE_NOISE) {
    for (size_t i = 0; i < numFrames; ++i) {
      outMono[i] = next_white_noise();
    }
    s_sweepSample = (s_sweepSample + (uint32_t)numFrames) % sampleRate;
    s_progress = (float)s_sweepSample / (float)sampleRate;
    return true;
  }

  // Melodias armonicas
  const NoteEvent* melody = nullptr;
  size_t melodyLen = 0;
  get_melody_table(idx, melody, melodyLen);

  for (size_t i = 0; i < numFrames; ++i) {
    if (s_noteIdx >= melodyLen) {
      s_noteIdx = 0;
      s_noteSamplePos = 0;
    }
    const NoteEvent& ev = melody[s_noteIdx];
    uint32_t noteSamples = (uint32_t)(((uint64_t)ev.durMs * sampleRate) / 1000ULL);
    if (noteSamples < 64) noteSamples = 64;

    float sample = 0.0f;
    if (ev.freqHz > 1.0f) {
      float u = (float)s_noteSamplePos / (float)noteSamples;
      float env = 1.0f;
      if (u < 0.04f)      env = u / 0.04f;
      else if (u > 0.85f) env = (1.0f - u) / 0.15f;
      else                env = 0.65f + 0.35f * expf(-3.0f * (u - 0.04f));

      double step = (double)TWO_PI_F * (double)ev.freqHz / (double)sampleRate;
      s_phase += step;
      if (s_phase >= (double)TWO_PI_F) s_phase -= (double)TWO_PI_F;
      float ph = (float)s_phase;

      if (timbre == TIMBRE_WARM_BELL) {
        sample = (0.72f * sinf(ph) + 0.20f * sinf(2.0f * ph) + 0.08f * sinf(3.0f * ph)) * env * 0.88f;
      } else {
        float sq = (sinf(ph) >= 0.0f ? 1.0f : -1.0f) * 0.55f + 0.30f * sinf(2.0f * ph);
        sample = sq * env * 0.78f;
      }
    }

    outMono[i] = sample;
    s_noteSamplePos++;
    if (s_noteSamplePos >= noteSamples) {
      s_noteSamplePos = 0;
      s_noteIdx++;
      if (s_noteIdx >= melodyLen) s_noteIdx = 0;
    }
  }
  s_progress = (float)s_noteIdx / (float)melodyLen;
  return true;
}
