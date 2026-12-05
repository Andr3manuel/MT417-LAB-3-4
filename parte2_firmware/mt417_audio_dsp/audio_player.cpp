#include "audio_player.h"
#include "app_state.h"
#include "dsp_wavelet.h"
#include "ima_adpcm.h"
#include "pinout_config.h"
#include "sd_storage.h"

#include <SD.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/stream_buffer.h>
#include <string.h>

#if __has_include(<libhelix-mp3/pub/mp3dec.h>)
  #include <libhelix-mp3/pub/mp3dec.h>
#elif __has_include(<mp3dec.h>)
  #include <mp3dec.h>
#else
  #error "No se encontro libhelix-mp3/pub/mp3dec.h en el toolchain ESP32"
#endif

enum PlayerFormat : uint8_t {
  PFMT_NONE = 0,
  PFMT_WAV_PCM,
  PFMT_WAV_ADPCM,
  PFMT_MP3,
  PFMT_WVL
};

static constexpr size_t kStreamBufBytes = 24576;
static constexpr size_t kSdReadChunk    = 2048;
static constexpr size_t kMp3BufSize     = MAINBUF_SIZE * 2; // 3880 B
static constexpr size_t kPcmQueueCap    = 2400;             // >= 1152 (MP3) y 1024 (WVL)

static StreamBufferHandle_t s_streamBuf     = nullptr;
static SemaphoreHandle_t    s_playerIoMutex = nullptr;
static HMP3Decoder          s_mp3Dec        = nullptr;
static File                 s_playFile;
static portMUX_TYPE         s_stateMux      = portMUX_INITIALIZER_UNLOCKED;

static volatile PlayerFormat s_fmt            = PFMT_NONE;
static volatile bool         s_active         = false;
static volatile bool         s_paused         = false;
static volatile bool         s_fileEof        = false;
static volatile bool         s_closing        = false;
static volatile uint32_t     s_sampleRate     = 44100;
static volatile uint16_t     s_channels       = 1;
static volatile uint32_t     s_bitrateKbps    = 0;
static volatile uint32_t     s_dataRemaining  = 0;
static volatile uint32_t     s_audioDataBytes = 0;
static volatile uint32_t     s_fileSize       = 0;
static volatile uint32_t     s_fileReadBytes  = 0;
static uint64_t              s_samplesOut     = 0; // Protegido por s_stateMux
static volatile uint32_t     s_totalSec       = 0;
static uint16_t              s_adpcmBlkAlign = IMA_BLOCK_ALIGN;
static WvlFileHeader         s_wvlHdr;

static char s_filename[40]  = "";
static char s_formatTag[12] = "---";

// Buffers exclusivos de Core 0 (lectura SD)
static uint8_t s_sdTmpBuf[kSdReadChunk];

// Buffers exclusivos de Core 1 (decodificacion)
static uint8_t s_mp3InBuf[kMp3BufSize];
static int     s_mp3BytesLeft = 0;
static int16_t s_mp3OutPcm[MAX_NGRAN * MAX_NCHAN * MAX_NSAMP]; // 2304 int16
static float   s_pcmQueue[kPcmQueueCap];
static size_t  s_pcmQueueHead = 0;
static size_t  s_pcmQueueCount = 0;
static uint8_t s_rawDecodeBuf[WVL_FRAME_LEN * 3];
static int16_t s_blockPcm[WVL_FRAME_LEN];
static bool     s_mp3RateApplied = false;
static uint32_t s_accumDecodeUs  = 0;

static inline void record_decode_us(uint32_t dtUs) {
  g_tel.lastDecodeUs = dtUs;
  s_accumDecodeUs += dtUs;
}

static uint16_t read_u16_le(const uint8_t* p) {
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_u32_le(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static size_t read_stream_exact(uint8_t* dst, size_t len) {
  size_t total = 0;
  uint32_t t0 = millis();
  while (total < len) {
    size_t got = xStreamBufferReceive(s_streamBuf, dst + total, len - total, pdMS_TO_TICKS(15));
    total += got;
    if (got == 0) {
      if (s_fileEof || s_closing || (millis() - t0) > 120) break;
    }
  }
  return total;
}

static void pcm_queue_reset() {
  s_pcmQueueHead  = 0;
  s_pcmQueueCount = 0;
}

static void pcm_queue_push_int16(const int16_t* pcm, size_t frames, uint16_t channels) {
  constexpr float kScale = 1.0f / 32768.0f;
  for (size_t i = 0; i < frames; ++i) {
    if (s_pcmQueueCount >= kPcmQueueCap) break;
    float s;
    if (channels == 2) {
      // Mezcla estereo -> mono ANTES del filtrado/EQ (mitad de costo CPU, Prob. 11b)
      s = 0.5f * ((float)pcm[2 * i] + (float)pcm[2 * i + 1]) * kScale;
    } else {
      s = (float)pcm[i] * kScale;
    }
    size_t tail = (s_pcmQueueHead + s_pcmQueueCount) % kPcmQueueCap;
    s_pcmQueue[tail] = s;
    s_pcmQueueCount++;
  }
}

static size_t pcm_queue_pop(float* dst, size_t maxFrames) {
  size_t n = (s_pcmQueueCount < maxFrames) ? s_pcmQueueCount : maxFrames;
  for (size_t i = 0; i < n; ++i) {
    dst[i] = s_pcmQueue[s_pcmQueueHead];
    s_pcmQueueHead = (s_pcmQueueHead + 1) % kPcmQueueCap;
  }
  s_pcmQueueCount -= n;
  return n;
}

bool audio_player_init() {
  if (!s_streamBuf) {
    s_streamBuf = xStreamBufferCreate(kStreamBufBytes, 128);
  }
  if (!s_playerIoMutex) {
    s_playerIoMutex = xSemaphoreCreateMutex();
  }
  if (!s_mp3Dec) {
    s_mp3Dec = MP3InitDecoder();
  }
  return (s_streamBuf != nullptr && s_playerIoMutex != nullptr && s_mp3Dec != nullptr);
}

void audio_player_close() {
  if (!s_active && s_fmt == PFMT_NONE && !s_playFile) {
    return;
  }
  s_closing = true;
  s_active  = false;
  s_paused  = false;

  app_dsp_hold_begin();
  if (s_playerIoMutex) xSemaphoreTake(s_playerIoMutex, portMAX_DELAY);

  sd_storage_lock();
  if (s_playFile) {
    s_playFile.close();
  }
  sd_storage_unlock();

  if (s_streamBuf) {
    xStreamBufferReset(s_streamBuf);
  }
  pcm_queue_reset();
  s_mp3BytesLeft  = 0;
  s_accumDecodeUs = 0;
  s_fmt           = PFMT_NONE;
  s_fileEof      = true;
  s_closing      = false;

  if (s_playerIoMutex) xSemaphoreGive(s_playerIoMutex);
  app_dsp_hold_end();
}

static bool parse_wav_header(File& f, PlayerFormat& fmtOut, uint32_t& fsOut,
                             uint16_t& chOut, uint32_t& dataSizeOut, uint16_t& blkAlignOut) {
  uint8_t riff[12];
  if (f.read(riff, 12) != 12) return false;
  if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) return false;

  uint16_t audioFmt = 0, ch = 1, bits = 16, blkAlign = 2;
  uint32_t sr = 44100;
  bool gotFmt = false;

  while (f.available() >= 8) {
    uint8_t chdr[8];
    if (f.read(chdr, 8) != 8) break;
    uint32_t csz = read_u32_le(chdr + 4);

    if (memcmp(chdr, "fmt ", 4) == 0 && csz >= 16) {
      uint8_t fbuf[24];
      size_t rd = (csz > sizeof(fbuf)) ? sizeof(fbuf) : csz;
      if (f.read(fbuf, rd) != rd) return false;
      if (csz > rd) f.seek(f.position() + (csz - rd));
      audioFmt = read_u16_le(fbuf + 0);
      ch       = read_u16_le(fbuf + 2);
      sr       = read_u32_le(fbuf + 4);
      blkAlign = read_u16_le(fbuf + 12);
      bits     = read_u16_le(fbuf + 14);
      gotFmt   = true;
    } else if (memcmp(chdr, "data", 4) == 0) {
      if (!gotFmt || sr < 8000 || sr > 48000) return false;
      if (audioFmt == 1 && bits == 16 && (ch == 1 || ch == 2)) {
        fmtOut      = PFMT_WAV_PCM;
        fsOut       = sr;
        chOut       = ch;
        dataSizeOut = csz;
        blkAlignOut = blkAlign;
        return true;
      }
      if (audioFmt == 0x0011 && bits == 4 && ch == 1 && blkAlign >= 32 && blkAlign <= IMA_BLOCK_ALIGN) {
        fmtOut      = PFMT_WAV_ADPCM;
        fsOut       = sr;
        chOut       = 1;
        dataSizeOut = csz;
        blkAlignOut = blkAlign;
        return true;
      }
      return false;
    } else {
      f.seek(f.position() + csz + (csz & 1u));
    }
  }
  return false;
}

bool audio_player_open(const char* path) {
  if (!path || !sd_storage_is_mounted() || !s_streamBuf || !s_mp3Dec) return false;

  app_dsp_hold_begin();
  audio_player_close();
  if (s_playerIoMutex) xSemaphoreTake(s_playerIoMutex, portMAX_DELAY);

  sd_storage_lock();
  s_playFile = SD.open(path, FILE_READ);
  if (!s_playFile || s_playFile.isDirectory()) {
    if (s_playFile) s_playFile.close();
    sd_storage_unlock();
    if (s_playerIoMutex) xSemaphoreGive(s_playerIoMutex);
    app_dsp_hold_end();
    return false;
  }

  uint32_t fsize = (uint32_t)s_playFile.size();
  const char* base = strrchr(path, '/');
  base = base ? (base + 1) : path;
  strncpy(s_filename, base, sizeof(s_filename) - 1);
  s_filename[sizeof(s_filename) - 1] = '\0';

  size_t plen = strlen(path);
  const char* ext = (plen >= 4) ? (path + plen - 4) : "";

  PlayerFormat fmt = PFMT_NONE;
  uint32_t fs = 44100;
  uint16_t ch = 1;
  uint32_t dataRem = fsize;
  uint16_t blkAlign = IMA_BLOCK_ALIGN;
  uint32_t totalSec = 0;

  if (strcasecmp(ext, ".wav") == 0) {
    if (!parse_wav_header(s_playFile, fmt, fs, ch, dataRem, blkAlign)) {
      s_playFile.close();
      sd_storage_unlock();
      if (s_playerIoMutex) xSemaphoreGive(s_playerIoMutex);
      app_dsp_hold_end();
      return false;
    }
    if (fmt == PFMT_WAV_PCM) {
      strncpy(s_formatTag, "WAV PCM", sizeof(s_formatTag));
      totalSec = (fs > 0 && ch > 0) ? (dataRem / (fs * ch * 2u)) : 0;
      s_bitrateKbps = (fs * ch * 16u) / 1000u;
    } else {
      strncpy(s_formatTag, "IMA ADPCM", sizeof(s_formatTag));
      uint32_t blocks = dataRem / blkAlign;
      totalSec = (fs > 0) ? ((blocks * IMA_SAMPLES_PER_BLOCK) / fs) : 0;
      s_bitrateKbps = (uint32_t)((float)fs * 4.06f / 1000.0f);
    }
  } else if (strcasecmp(ext, ".mp3") == 0) {
    // Saltar cabecera ID3v2 si existe
    uint8_t id3[10];
    if (s_playFile.read(id3, 10) == 10 && memcmp(id3, "ID3", 3) == 0) {
      uint32_t tagSz = ((uint32_t)(id3[6] & 0x7F) << 21) |
                       ((uint32_t)(id3[7] & 0x7F) << 14) |
                       ((uint32_t)(id3[8] & 0x7F) << 7)  |
                       ((uint32_t)(id3[9] & 0x7F));
      uint32_t skip = 10 + tagSz;
      if (skip < fsize) {
        s_playFile.seek(skip);
        dataRem = fsize - skip;
      } else {
        s_playFile.close();
        sd_storage_unlock();
        if (s_playerIoMutex) xSemaphoreGive(s_playerIoMutex);
        app_dsp_hold_end();
        return false;
      }
    } else {
      s_playFile.seek(0);
    }
    fmt = PFMT_MP3;
    fs  = 44100; // Se actualizara dinamicamente con la primera trama MP3
    ch  = 2;
    strncpy(s_formatTag, "MP3 Helix", sizeof(s_formatTag));
    s_bitrateKbps = 128;
    totalSec = (dataRem * 8u) / 128000u;
  } else if (strcasecmp(ext, ".wvl") == 0) {
    if (s_playFile.read((uint8_t*)&s_wvlHdr, sizeof(s_wvlHdr)) != sizeof(s_wvlHdr) ||
        memcmp(s_wvlHdr.magic, "WVL1", 4) != 0 ||
        s_wvlHdr.frameLen != WVL_FRAME_LEN ||
        s_wvlHdr.sampleRate < 8000 || s_wvlHdr.sampleRate > 48000 ||
        s_wvlHdr.waveletType > (uint8_t)WVL_DB2) {
      s_playFile.close();
      sd_storage_unlock();
      if (s_playerIoMutex) xSemaphoreGive(s_playerIoMutex);
      app_dsp_hold_end();
      return false;
    }
    fmt = PFMT_WVL;
    fs  = s_wvlHdr.sampleRate;
    ch  = 1;
    dataRem = (fsize > sizeof(s_wvlHdr)) ? (fsize - sizeof(s_wvlHdr)) : 0;
    strncpy(s_formatTag, "WVL DWT", sizeof(s_formatTag));
    totalSec = (fs > 0) ? (s_wvlHdr.totalSamples / fs) : 0;
    s_bitrateKbps = (totalSec > 0) ? ((fsize * 8u) / (totalSec * 1000u)) : 0;
  } else {
    s_playFile.close();
    sd_storage_unlock();
    if (s_playerIoMutex) xSemaphoreGive(s_playerIoMutex);
    app_dsp_hold_end();
    return false;
  }

  // Precargar primeros bloques en StreamBuffer antes de arrancar Core 1
  xStreamBufferReset(s_streamBuf);
  s_fileSize       = fsize;
  s_audioDataBytes = dataRem;
  s_fileReadBytes  = (uint32_t)s_playFile.position();
  s_dataRemaining  = dataRem;
  s_fileEof        = (dataRem == 0);

  for (int pre = 0; pre < 4 && !s_fileEof; ++pre) {
    size_t want = (s_dataRemaining < kSdReadChunk) ? s_dataRemaining : kSdReadChunk;
    size_t rd = s_playFile.read(s_sdTmpBuf, want);
    if (rd == 0) {
      s_fileEof = true;
      break;
    }
    xStreamBufferSend(s_streamBuf, s_sdTmpBuf, rd, 0);
    s_dataRemaining = s_dataRemaining - (uint32_t)rd;
    s_fileReadBytes = s_fileReadBytes + (uint32_t)rd;
    if (s_dataRemaining == 0) s_fileEof = true;
  }
  sd_storage_unlock();

  // Reiniciar decodificador Helix para archivo limpio (Core 1 esta pausado)
  if (fmt == PFMT_MP3) {
    MP3FreeDecoder(s_mp3Dec);
    s_mp3Dec = MP3InitDecoder();
    s_mp3BytesLeft = 0;
    s_mp3RateApplied = false;
  }

  pcm_queue_reset();
  s_accumDecodeUs = 0;
  s_sampleRate    = fs;
  s_channels      = ch;
  s_adpcmBlkAlign = blkAlign;
  s_totalSec      = totalSec;
  portENTER_CRITICAL(&s_stateMux);
  s_samplesOut    = 0;
  portEXIT_CRITICAL(&s_stateMux);
  s_fmt           = fmt;
  s_paused        = false;

  // Reconfigurar I2S1 + filtros + EQ a la tasa del archivo sin clics (Prob. 11d)
  if (fmt != PFMT_MP3) {
    app_apply_sample_rate(fs, false);
  }
  s_active = true;
  if (s_playerIoMutex) xSemaphoreGive(s_playerIoMutex);
  app_dsp_hold_end();
  return true;
}

void audio_player_set_paused(bool paused) { s_paused = paused; }
void audio_player_toggle_pause()          { s_paused = !s_paused; }
bool audio_player_is_playing()            { return s_active; }
bool audio_player_is_paused()             { return s_paused; }

void audio_player_service_sd_read() {
  if (!s_active || s_closing || s_fileEof || !s_playerIoMutex) return;
  if (xSemaphoreTake(s_playerIoMutex, 0) != pdTRUE) return;
  if (s_active && !s_closing && !s_fileEof) {
    size_t space = xStreamBufferSpacesAvailable(s_streamBuf);
    if (space >= kSdReadChunk) {
      sd_storage_lock();
      if (!s_playFile || s_dataRemaining == 0) {
        s_fileEof = true;
        sd_storage_unlock();
      } else {
        size_t want = (s_dataRemaining < kSdReadChunk) ? s_dataRemaining : kSdReadChunk;
        size_t rd = s_playFile.read(s_sdTmpBuf, want);
        sd_storage_unlock();
        if (rd == 0) {
          s_fileEof = true;
        } else {
          xStreamBufferSend(s_streamBuf, s_sdTmpBuf, rd, pdMS_TO_TICKS(10));
          s_dataRemaining = s_dataRemaining - (uint32_t)rd;
          s_fileReadBytes = s_fileReadBytes + (uint32_t)rd;
          if (s_dataRemaining == 0) s_fileEof = true;
        }
      }
    }
  }
  xSemaphoreGive(s_playerIoMutex);
}

static bool decode_next_chunk_to_queue() {
  PlayerFormat fmt = s_fmt;
  int64_t t0 = esp_timer_get_time();

  if (fmt == PFMT_WAV_PCM) {
    uint16_t ch = s_channels;
    size_t reqBytes = AUDIO_BLOCK_FRAMES * ch * sizeof(int16_t);
    size_t got = read_stream_exact(s_rawDecodeBuf, reqBytes);
    if (got < ch * sizeof(int16_t)) return false;
    size_t frames = got / (ch * sizeof(int16_t));
    pcm_queue_push_int16((const int16_t*)s_rawDecodeBuf, frames, ch);
    record_decode_us((uint32_t)(esp_timer_get_time() - t0));
    return true;
  }

  if (fmt == PFMT_WAV_ADPCM) {
    size_t got = read_stream_exact(s_rawDecodeBuf, s_adpcmBlkAlign);
    if (got < IMA_HEADER_BYTES) return false;
    size_t nSamp = ima_adpcm_decode_block(s_rawDecodeBuf, got, s_blockPcm);
    if (nSamp == 0) return false;
    pcm_queue_push_int16(s_blockPcm, nSamp, 1);
    record_decode_us((uint32_t)(esp_timer_get_time() - t0));
    return true;
  }

  if (fmt == PFMT_WVL) {
    uint8_t lenBuf[2];
    if (read_stream_exact(lenBuf, 2) < 2) return false;
    uint16_t payLen = read_u16_le(lenBuf);
    if (payLen == 0 || payLen > sizeof(s_rawDecodeBuf)) return false;
    if (read_stream_exact(s_rawDecodeBuf, payLen) < payLen) return false;
    if (!dsp_wavelet_decode_frame(s_rawDecodeBuf, payLen, s_wvlHdr.quantStep,
                                  (WaveletType)s_wvlHdr.waveletType, s_blockPcm)) {
      return false;
    }
    pcm_queue_push_int16(s_blockPcm, WVL_FRAME_LEN, 1);
    record_decode_us((uint32_t)(esp_timer_get_time() - t0));
    return true;
  }

  if (fmt == PFMT_MP3) {
    // Rellenar ventana deslizante MP3 hasta kMp3BufSize
    int guard = 0;
    while (guard++ < 16) {
      if (s_mp3BytesLeft < (int)MAINBUF_SIZE) {
        size_t need = kMp3BufSize - (size_t)s_mp3BytesLeft;
        size_t avail = xStreamBufferBytesAvailable(s_streamBuf);
        if (avail > 0) {
          size_t toGet = (avail < need) ? avail : need;
          size_t got = xStreamBufferReceive(s_streamBuf, s_mp3InBuf + s_mp3BytesLeft, toGet, pdMS_TO_TICKS(5));
          s_mp3BytesLeft += (int)got;
        } else if (!s_fileEof) {
          size_t got = xStreamBufferReceive(s_streamBuf, s_mp3InBuf + s_mp3BytesLeft,
                                            (need > 512) ? 512 : need, pdMS_TO_TICKS(15));
          s_mp3BytesLeft += (int)got;
        }
      }

      if (s_mp3BytesLeft < 4) return false;

      int offset = MP3FindSyncWord(s_mp3InBuf, s_mp3BytesLeft);
      if (offset < 0) {
        // Sin sincronia en el bloque actual: descartar salvo ultimos 3 bytes
        if (s_fileEof && xStreamBufferBytesAvailable(s_streamBuf) == 0) return false;
        int keep = (s_mp3BytesLeft > 3) ? 3 : 0;
        if (keep > 0) memmove(s_mp3InBuf, s_mp3InBuf + s_mp3BytesLeft - keep, keep);
        s_mp3BytesLeft = keep;
        continue;
      }

      if (offset > 0) {
        memmove(s_mp3InBuf, s_mp3InBuf + offset, s_mp3BytesLeft - offset);
        s_mp3BytesLeft -= offset;
      }

      unsigned char* readPtr = s_mp3InBuf;
      int bytesLeft = s_mp3BytesLeft;
      int64_t tDec0 = esp_timer_get_time();
      int err = MP3Decode(s_mp3Dec, &readPtr, &bytesLeft, s_mp3OutPcm, 0);
      int64_t decUs = esp_timer_get_time() - tDec0;

      int consumed = (int)(readPtr - s_mp3InBuf);
      if (consumed > 0 && bytesLeft > 0) {
        memmove(s_mp3InBuf, readPtr, bytesLeft);
      }
      s_mp3BytesLeft = bytesLeft;

      if (err == ERR_MP3_NONE) {
        MP3FrameInfo fi;
        MP3GetLastFrameInfo(s_mp3Dec, &fi);
        if (fi.samprate >= 8000 && fi.samprate <= 48000) {
          if (!s_mp3RateApplied || (uint32_t)fi.samprate != s_sampleRate) {
            s_sampleRate     = (uint32_t)fi.samprate;
            s_channels       = (uint16_t)fi.nChans;
            s_bitrateKbps    = (uint32_t)(fi.bitrate / 1000);
            if (fi.bitrate > 0) {
              s_totalSec = (uint32_t)(((uint64_t)s_audioDataBytes * 8ULL) / (uint64_t)fi.bitrate);
            }
            app_apply_sample_rate((uint32_t)fi.samprate, false);
            s_mp3RateApplied = true;
          }
        }
        size_t frames = (fi.nChans > 0) ? (size_t)(fi.outputSamps / fi.nChans) : 0;
        if (frames > 0) {
          pcm_queue_push_int16(s_mp3OutPcm, frames, (uint16_t)fi.nChans);
          record_decode_us((uint32_t)decUs);
          return true;
        }
      } else if (err == ERR_MP3_INDATA_UNDERFLOW || err == ERR_MP3_MAINDATA_UNDERFLOW) {
        if (s_fileEof && xStreamBufferBytesAvailable(s_streamBuf) == 0) return false;
      } else {
        // Error de trama puntual: avanzar 1 byte para resincronizar
        if (s_mp3BytesLeft > 1) {
          memmove(s_mp3InBuf, s_mp3InBuf + 1, s_mp3BytesLeft - 1);
          s_mp3BytesLeft--;
        } else {
          s_mp3BytesLeft = 0;
        }
      }
    }
    return false;
  }

  return false;
}

size_t audio_player_decode_block(float* outMono, size_t maxFrames) {
  if (!s_active || s_paused || s_closing || !outMono || maxFrames == 0) return 0;

  while (s_pcmQueueCount < maxFrames) {
    if (!decode_next_chunk_to_queue()) {
      break;
    }
  }

  size_t got = pcm_queue_pop(outMono, maxFrames);
  if (got == 0 && s_fileEof && xStreamBufferBytesAvailable(s_streamBuf) == 0) {
    s_active = false;
  }
  portENTER_CRITICAL(&s_stateMux);
  s_samplesOut += got;
  portEXIT_CRITICAL(&s_stateMux);
  return got;
}

uint32_t audio_player_take_decode_us() {
  uint32_t us = s_accumDecodeUs;
  s_accumDecodeUs = 0;
  return us;
}

PlayerInfo audio_player_get_info() {
  PlayerInfo info;
  memset(&info, 0, sizeof(info));
  strncpy(info.filename,  s_filename,  sizeof(info.filename) - 1);
  strncpy(info.formatTag, s_formatTag, sizeof(info.formatTag) - 1);
  info.sampleRate  = s_sampleRate;
  info.channels    = s_channels;
  info.bitrateKbps = s_bitrateKbps;
  portENTER_CRITICAL(&s_stateMux);
  uint64_t sOut = s_samplesOut;
  portEXIT_CRITICAL(&s_stateMux);
  info.elapsedSec  = (s_sampleRate > 0) ? (uint32_t)(sOut / s_sampleRate) : 0;
  info.totalSec    = s_totalSec;
  info.playing     = s_active;
  info.paused      = s_paused;
  return info;
}

float audio_player_get_progress() {
  if (!s_active || s_fileSize == 0) return 0.0f;
  float p = (float)s_fileReadBytes / (float)s_fileSize;
  if (p < 0.0f) p = 0.0f;
  if (p > 1.0f) p = 1.0f;
  return p;
}
