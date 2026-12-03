#include "audio_synth.h"
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

struct NoteEvent {
  float freqHz;     // 0.0 = silencio
  uint16_t durMs;   // duracion de la nota en ms
};

// Notas musicales en Hz
static constexpr float N_REST = 0.0f;
static constexpr float N_C4   = 261.63f;
static constexpr float N_D4   = 293.66f;
static constexpr float N_E4   = 329.63f;
static constexpr float N_F4   = 349.23f;
static constexpr float N_FS4  = 369.99f;
static constexpr float N_G4   = 392.00f;
static constexpr float N_GS4  = 415.30f;
static constexpr float N_A4   = 440.00f;
static constexpr float N_AS4  = 466.16f;
static constexpr float N_B4   = 493.88f;
static constexpr float N_C5   = 523.25f;
static constexpr float N_D5   = 587.33f;
static constexpr float N_E5   = 659.25f;
static constexpr float N_F5   = 698.46f;
static constexpr float N_G5   = 783.99f;

// 1) Himno a la Alegria (Beethoven)
static const NoteEvent MELODY_ODE_TO_JOY[] = {
  {N_E4, 360}, {N_E4, 360}, {N_F4, 360}, {N_G4, 360},
  {N_G4, 360}, {N_F4, 360}, {N_E4, 360}, {N_D4, 360},
  {N_C4, 360}, {N_C4, 360}, {N_D4, 360}, {N_E4, 360},
  {N_E4, 540}, {N_D4, 180}, {N_D4, 720},
  {N_E4, 360}, {N_E4, 360}, {N_F4, 360}, {N_G4, 360},
  {N_G4, 360}, {N_F4, 360}, {N_E4, 360}, {N_D4, 360},
  {N_C4, 360}, {N_C4, 360}, {N_D4, 360}, {N_E4, 360},
  {N_D4, 540}, {N_C4, 180}, {N_C4, 720},
  {N_REST, 400}
};

// 2) Estrellita (Twinkle Twinkle)
static const NoteEvent MELODY_TWINKLE[] = {
  {N_C4, 380}, {N_C4, 380}, {N_G4, 380}, {N_G4, 380},
  {N_A4, 380}, {N_A4, 380}, {N_G4, 760},
  {N_F4, 380}, {N_F4, 380}, {N_E4, 380}, {N_E4, 380},
  {N_D4, 380}, {N_D4, 380}, {N_C4, 760},
  {N_G4, 380}, {N_G4, 380}, {N_F4, 380}, {N_F4, 380},
  {N_E4, 380}, {N_E4, 380}, {N_D4, 760},
  {N_C4, 380}, {N_G4, 380}, {N_E4, 380}, {N_C5, 760},
  {N_REST, 400}
};

// 3) Tema Retro 8-bit (Chiptune clasico)
static const NoteEvent MELODY_RETRO[] = {
  {N_E5, 160}, {N_E5, 160}, {N_REST, 150}, {N_E5, 160},
  {N_REST, 150}, {N_C5, 160}, {N_E5, 300}, {N_G5, 340},
  {N_REST, 300}, {N_G4, 340}, {N_REST, 300},
  {N_C5, 260}, {N_REST, 140}, {N_G4, 260}, {N_REST, 140},
  {N_E4, 260}, {N_REST, 140}, {N_A4, 240}, {N_B4, 240},
  {N_AS4, 160}, {N_A4, 260},
  {N_G4, 200}, {N_E5, 200}, {N_G5, 200}, {N_A4, 260},
  {N_F5, 180}, {N_G5, 180}, {N_REST, 140}, {N_E5, 260},
  {N_C5, 180}, {N_D5, 180}, {N_B4, 360},
  {N_REST, 500}
};

// 4) Escala Do Mayor (Ascendente y descendente)
static const NoteEvent MELODY_SCALE[] = {
  {N_C4, 320}, {N_D4, 320}, {N_E4, 320}, {N_F4, 320},
  {N_G4, 320}, {N_A4, 320}, {N_B4, 320}, {N_C5, 520},
  {N_B4, 320}, {N_A4, 320}, {N_G4, 320}, {N_F4, 320},
  {N_E4, 320}, {N_D4, 320}, {N_C4, 620}, {N_REST, 350}
};

static const SynthTrackInfo TRACKS[] = {
  { "1. Tono Puro 1 kHz",   "Seno 1000 Hz (Lab THD)",     TIMBRE_PURE_SINE },
  { "2. Barrido 100-8kHz",  "Chirp logaritmico (4s)",     TIMBRE_LOG_SWEEP },
  { "3. Himno Alegria",     "Beethoven - Timbre calido",  TIMBRE_WARM_BELL },
  { "4. Estrellita",        "Arpegio suave tipo piano",   TIMBRE_WARM_BELL },
  { "5. Tema Retro 8-Bit",  "Sintesis Chiptune clasica",  TIMBRE_RETRO_CHIP },
  { "6. Escala Do Mayor",   "C4 a C5 (Test acustico)",    TIMBRE_WARM_BELL }
};

static constexpr uint8_t NUM_TRACKS = sizeof(TRACKS) / sizeof(TRACKS[0]);

// Estado compartido entre Core 0 (UI) y Core 1 (DSP)
static volatile uint8_t s_reqTrack = 2;      // Inicia apuntando a Himno a la Alegria
static volatile bool s_reqReset = false;
static volatile bool s_isPlaying = false;
static volatile float s_progress = 0.0f;

// Estado interno del motor DSP (exclusivo Core 1)
static uint8_t s_curTrack = 2;
static double s_phase = 0.0;
static uint32_t s_sampleCounter = 0;
static uint16_t s_noteIdx = 0;
static uint32_t s_noteSample = 0;
static float s_envFade = 0.0f;

static void get_melody(uint8_t trackIdx, const NoteEvent** outNotes, uint16_t* outLen) {
  switch (trackIdx) {
    case 2: *outNotes = MELODY_ODE_TO_JOY; *outLen = sizeof(MELODY_ODE_TO_JOY) / sizeof(NoteEvent); break;
    case 3: *outNotes = MELODY_TWINKLE;    *outLen = sizeof(MELODY_TWINKLE) / sizeof(NoteEvent); break;
    case 4: *outNotes = MELODY_RETRO;      *outLen = sizeof(MELODY_RETRO) / sizeof(NoteEvent); break;
    case 5: *outNotes = MELODY_SCALE;      *outLen = sizeof(MELODY_SCALE) / sizeof(NoteEvent); break;
    default: *outNotes = nullptr;          *outLen = 0; break;
  }
}

void audio_synth_init() {
  s_reqTrack = 2;
  s_curTrack = 2;
  s_isPlaying = false;
  s_reqReset = true;
  s_progress = 0.0f;
}

uint8_t audio_synth_get_track_count() {
  return NUM_TRACKS;
}

const SynthTrackInfo& audio_synth_get_track_info(uint8_t index) {
  if (index >= NUM_TRACKS) index = 0;
  return TRACKS[index];
}

void audio_synth_play_track(uint8_t index) {
  if (index >= NUM_TRACKS) index = 0;
  s_reqTrack = index;
  s_reqReset = true;
  s_isPlaying = true;
}

void audio_synth_toggle_pause() {
  s_isPlaying = !s_isPlaying;
}

void audio_synth_stop() {
  s_isPlaying = false;
  s_reqReset = true;
}

uint8_t audio_synth_get_current_track() {
  return s_reqTrack;
}

bool audio_synth_is_playing() {
  return s_isPlaying;
}

float audio_synth_get_progress() {
  return s_progress;
}

bool audio_synth_render_block(float* outMono, size_t numFrames, uint32_t sampleRate) {
  if (s_reqReset || s_curTrack != s_reqTrack) {
    s_curTrack = s_reqTrack;
    s_phase = 0.0;
    s_sampleCounter = 0;
    s_noteIdx = 0;
    s_noteSample = 0;
    s_envFade = 0.0f;
    s_progress = 0.0f;
    s_reqReset = false;
  }

  if (!s_isPlaying) {
    // Rampa suave de apagado si estaba sonando para evitar clic
    if (s_envFade > 0.001f) {
      for (size_t i = 0; i < numFrames; ++i) {
        s_envFade *= 0.985f;
        outMono[i] = 0.0f;
      }
    }
    return false;
  }

  const TrackTimbre timbre = TRACKS[s_curTrack].timbre;

  if (timbre == TIMBRE_PURE_SINE) {
    const double dPhase = (2.0 * M_PI * 1000.0) / (double)sampleRate;
    for (size_t i = 0; i < numFrames; ++i) {
      if (s_envFade < 1.0f) s_envFade += 0.002f;
      if (s_envFade > 1.0f) s_envFade = 1.0f;
      outMono[i] = 0.95f * s_envFade * sinf((float)s_phase);
      s_phase += dPhase;
      if (s_phase >= 2.0 * M_PI) s_phase -= 2.0 * M_PI;
    }
    s_sampleCounter = (s_sampleCounter + numFrames) % sampleRate;
    s_progress = (float)s_sampleCounter / (float)sampleRate;
    return true;
  }

  if (timbre == TIMBRE_LOG_SWEEP) {
    const uint32_t sweepSamples = sampleRate * 4; // 4 segundos por barrido
    const float f0 = 100.0f;
    const float f1 = 8000.0f;
    const float k = logf(f1 / f0);
    for (size_t i = 0; i < numFrames; ++i) {
      float tNorm = (float)s_sampleCounter / (float)sweepSamples;
      float freq = f0 * expf(k * tNorm);
      // Envolvente ventana en los bordes (primeros/ultimos 40ms) para loop sin clics
      float win = 1.0f;
      if (tNorm < 0.01f) win = tNorm / 0.01f;
      else if (tNorm > 0.99f) win = (1.0f - tNorm) / 0.01f;

      outMono[i] = 0.95f * win * sinf((float)s_phase);
      s_phase += (2.0 * M_PI * (double)freq) / (double)sampleRate;
      if (s_phase >= 2.0 * M_PI) s_phase -= 2.0 * M_PI;

      s_sampleCounter++;
      if (s_sampleCounter >= sweepSamples) {
        s_sampleCounter = 0;
        s_phase = 0.0;
      }
    }
    s_progress = (float)s_sampleCounter / (float)sweepSamples;
    return true;
  }

  // Melodias secuenciales (TIMBRE_WARM_BELL o TIMBRE_RETRO_CHIP)
  const NoteEvent* notes = nullptr;
  uint16_t numNotes = 0;
  get_melody(s_curTrack, &notes, &numNotes);
  if (!notes || numNotes == 0) return false;

  for (size_t i = 0; i < numFrames; ++i) {
    const NoteEvent& ev = notes[s_noteIdx];
    uint32_t noteTotalSamples = ((uint32_t)ev.durMs * sampleRate) / 1000;
    if (noteTotalSamples == 0) noteTotalSamples = 1;

    float sampleVal = 0.0f;
    if (ev.freqHz > 1.0f) {
      float tNote = (float)s_noteSample / (float)noteTotalSamples;

      // Envolvente ADSR suave sin clics
      float env = 1.0f;
      if (timbre == TIMBRE_WARM_BELL) {
        // Ataque rapido 15ms + decaimiento natural exponencial + release final
        float attack = (tNote < 0.04f) ? (tNote / 0.04f) : 1.0f;
        float decay = expf(-1.2f * tNote);
        float release = (tNote > 0.92f) ? ((1.0f - tNote) / 0.08f) : 1.0f;
        env = attack * decay * release;

        float p = (float)s_phase;
        sampleVal = 0.68f * sinf(p) + 0.22f * sinf(2.0f * p) + 0.10f * sinf(3.0f * p);
      } else {
        // Chiptune retro: onda pulso suavizada (armonicos impares limitados en banda)
        float attack = (tNote < 0.03f) ? (tNote / 0.03f) : 1.0f;
        float sustain = (tNote > 0.78f) ? ((1.0f - tNote) / 0.22f) : 1.0f;
        env = attack * sustain;

        float p = (float)s_phase;
        sampleVal = 0.60f * sinf(p) + 0.22f * sinf(3.0f * p) + 0.12f * sinf(5.0f * p);
      }

      sampleVal *= (0.95f * env);
      s_phase += (2.0 * M_PI * (double)ev.freqHz) / (double)sampleRate;
      if (s_phase >= 2.0 * M_PI) s_phase -= 2.0 * M_PI;
    }

    outMono[i] = sampleVal;

    s_noteSample++;
    if (s_noteSample >= noteTotalSamples) {
      s_noteSample = 0;
      s_noteIdx++;
      if (s_noteIdx >= numNotes) {
        s_noteIdx = 0;
      }
    }
  }

  s_progress = (float)s_noteIdx / (float)numNotes;
  return true;
}
