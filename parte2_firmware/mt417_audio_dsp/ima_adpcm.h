#pragma once
#include <stddef.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4 (Problema 10c)
// Codificador y decodificador IMA ADPCM puro en C (sin bibliotecas externas).
// Formato estandar Microsoft WAVE_FORMAT_IMA_ADPCM (wFormatTag = 0x0011):
//   nBlockAlign = 256 bytes -> 4 B cabecera + 252 B datos = 505 muestras/bloque
//   Razon de compresion exacta = (505 * 2) / 256 = 3.9453:1
// =============================================================================

static constexpr size_t IMA_BLOCK_ALIGN       = 256;
static constexpr size_t IMA_HEADER_BYTES      = 4;
static constexpr size_t IMA_DATA_BYTES        = IMA_BLOCK_ALIGN - IMA_HEADER_BYTES; // 252
static constexpr size_t IMA_SAMPLES_PER_BLOCK = 1 + IMA_DATA_BYTES * 2;             // 505

struct ImaAdpcmState {
  int32_t predictor;
  int8_t  stepIndex;
};

void   ima_adpcm_init(ImaAdpcmState* st);
size_t ima_adpcm_encode_block(const int16_t* pcmIn, size_t numSamples,
                              uint8_t* blockOut, ImaAdpcmState* st);
size_t ima_adpcm_decode_block(const uint8_t* blockIn, size_t blockBytes,
                              int16_t* pcmOut);
void   ima_adpcm_run_benchmark();
