# Parte II Firmware Completo (ESP32-S3) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the complete, flicker-free, dual-core FreeRTOS audio DSP firmware (Problems 7–13) and companion MATLAB/Python support scripts for the ESP32-S3-DevKitC N16R8 prototype matching `Schematic_PDS-PCB_2026-12-03.pdf`.

**Architecture:** Single modular Arduino-ESP32 project (`parte2_firmware/mt417_audio_dsp/`) split cleanly by responsibility across Core 0 (`task_i2s_rx`, `task_sd_io`, `task_ui`, `task_cli`) and Core 1 (`task_dsp` at highest priority for codecs, `esp-dsp` filters, double-buffered 3-band EQ, limiter, and lifting DWT/IDWT). The 240×240 ST7789 UI renders into a full-screen RGB565 sprite in OPI PSRAM (`PsramCanvas16`, 115.2 KB) flushed in a single big-endian SPI burst at 40 MHz for 30+ FPS zero-flicker visuals.

**Tech Stack:** Arduino-ESP32 `3.3.12` (ESP-IDF v5.5.5), `espressif__esp-dsp` 1.8.0, `chmorgan__esp-libhelix-mp3` 1.0.3, `Adafruit_GFX` + `Adafruit_ST7789`, `ESP32Encoder`, `SD` (SPI3), `arduino-cli 1.6.0`, Python 3 (`numpy`, `scipy`), MATLAB.

**Spec:** [docs/superpowers/specs/2026-12-03-parte2-firmware-completo-design.md](../../docs/superpowers/specs/2026-12-03-parte2-firmware-completo-design.md)

## Global Constraints

- **Target board & build command:** ESP32-S3-DevKitC N16R8 (`esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,USBMode=hwcdc,CDCOnBoot=cdc`) compiled via `"C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"`.
- **Verified PCB pinout (`Schematic_PDS-PCB_2026-12-03.pdf`):** TFT ST7789 SPI2 (`SCK=12, MOSI=11, CS=10, DC=9, RST=8, BL=7`); Encoder KY-040 (`CLK=1, DT=2, SW=42`); MAX98357A I²S1 TX (`BCLK=39, LRC=40, DIN=41`); INMP441 I²S0 RX (`SCK=15, WS=16, SD=17`); MicroSD SPI3 (`CLK=14, MISO=13, MOSI=21, CS=47`); EQ Pots ADC1 (**`S1=6` Bass, `S2=5` Mid, `S3=4` Treble**); GPIO 18 unused.
- **No external library edits:** Keep the display 100% self-contained using `Adafruit_ST7789` + PSRAM framebuffer sprite (no `TFT_eSPI` `User_Setup.h`).
- **`esp-dsp` S3 SIMD alignment:** FIR coefficients and delay buffers must be `alignas(16)`, `coeffs_len % 4 == 0` (`68` taps = 65 Hamming taps + 3 zero pad), `delay` length = `coeffs_len + 4` (`72`).
- **No internal 8-bit DAC on ESP32-S3:** Problem 11(e) comparison uses software 8-bit uniform quantization on the 1 kHz tone routed to `MAX98357A`.
- **Dual-core division:** Core 1 runs `task_dsp` (filtering, 3-band EQ, ADPCM encode/decode, MP3 decode, DWT/IDWT); Core 0 runs `task_i2s_rx`, `task_sd_io`, `task_ui`, and `task_cli`.

## Review Focus

1. **Missing or unmounted MicroSD card at boot or mid-operation:** Every SD operation must fail gracefully without crashing, show `SD: NO` in the header, and allow Monitor, 6-s PSRAM Record/Play, Wavelet RAM Denoise, and Synth/Test Tone modes to keep working normally.
2. **Dynamic sample-rate switching (`44.1 kHz` MP3 ↔ `22.05 / 16 kHz` WAV/ADPCM) and `fs = 16 kHz` EQ Nyquist guard:** Switching `I2S1` rate must mute/ramp cleanly, clamp the High-Shelf EQ center from `8000 Hz` to `6000 Hz` when `fs <= 16000 Hz` so $\omega_0 < \pi$ and $\alpha > 0$, and swap biquad coefficients atomically at block boundaries without NaNs or clicks.
3. **Corrupt/short MP3 files, ID3v2 tags, or truncated WAV/ADPCM files:** `audio_player` must skip arbitrary-size ID3v2 headers, resync on `MP3FindSyncWord`, handle EOF/short reads cleanly without infinite loops, and reject non-PCM/non-ADPCM WAV tags gracefully.
4. **PSRAM allocation fallback & ring-buffer overrun during slow SD writes:** `ps_malloc` checks must guard against `nullptr`; `PsramCanvas16` falls back cleanly if PSRAM is disabled in IDE settings; the 256 KB PSRAM recording ring buffer tracks dropped frames instead of overwriting memory or deadlocking `task_i2s_rx`.
5. **Acoustic feedback & clipping at `+12 dB` EQ boost or in `MODE_MONITOR`:** Output stage must apply optional `-6 dB` headroom + `tanhf` soft limiter; `MODE_MONITOR` initializes at conservative gain (`35%`) with `-48 dBFS` noise gate so the shared 3D-printed enclosure does not howl on entry.

---

### Task 1: Core Configuration, Shared State & Support Scripts

**Files:**
- Modify: `parte2_firmware/mt417_audio_dsp/pinout_config.h`
- Create: `parte2_firmware/mt417_audio_dsp/app_state.h`
- Create: `parte2_firmware/mt417_audio_dsp/filter_coeffs.h`
- Create: `parte2_firmware/scripts_apoyo/export_filter_coeffs.m`
- Create: `parte2_firmware/scripts_apoyo/ima_adpcm_ref.py`
- Create: `parte2_firmware/scripts_apoyo/ima_adpcm_ref.m`
- Create: `parte2_firmware/scripts_apoyo/analyze_parte2.py`

**Interfaces:**
- Produces in `pinout_config.h`: exact verified pin macros (`PIN_POT_BASS 6`, `PIN_POT_MID 5`, `PIN_POT_TREBLE 4`, `PIN_MIC_SCK 15`, `PIN_MIC_WS 16`, `PIN_MIC_SD 17`, `PIN_SD_SCK 14`, `PIN_SD_MISO 13`, `PIN_SD_MOSI 21`, `PIN_SD_CS 47`, plus TFT/Encoder/I2S1 TX), `AUDIO_BLOCK_FRAMES 256`, `AUDIO_MAX_BLOCK_FRAMES 512`, `DEFAULT_REC_SAMPLE_RATE 22050`, `RAM_REC_SECONDS 6`.
- Produces in `app_state.h`:
  - `enum AppMode { MODE_MENU, MODE_PLAYER_SD, MODE_RECORD_SD, MODE_RECORD_RAM, MODE_MONITOR, MODE_WAVELET, MODE_TEST_TONE, MODE_CONFIG_DSP };`
  - `enum DspFilterType { FLT_BYPASS = 0, FLT_FIR_LPF64, FLT_IIR_BUTTER_LPF, FLT_IIR_CHEBY_HPF, FLT_IIR_BANDPASS, FLT_IIR_NOTCH60, FLT_COUNT };`
  - `enum RecFormat { REC_FMT_WAV_PCM = 0, REC_FMT_IMA_ADPCM = 1 };`
  - `enum WaveletType { WVL_HAAR = 0, WVL_DB2 = 1 };`
  - `enum WaveletSubMode { WVL_SUB_SPECTRUM = 0, WVL_SUB_DENOISE, WVL_SUB_COMPRESS, WVL_SUB_BENCH };`
  - `struct AppTelemetry` (volatile stats: `cpuDspPct`, `i2sUnderruns`, `rxOverruns`, `sdErrors`, `sdLatencyAvgMs`, `sdLatencyMaxMs`, `lastDecodeUs`, `lastDspUs`, `monitorLatencyMs`, `micPeakDbfs`, `outPeak`, `octaveDb[6]`, `eqGainDb[3]`, `activeFs`, `sdMounted`, `psramReady`).
  - `struct AppConfig` (`eqEnabled`, `recFxEnabled`, `preAtten6dB`, `monitorNoiseGate`, `quant8BitSim`, `filterType`, `recFormat`, `recSampleRate`, `waveletType`, `waveletSubMode`, `monitorGainPct`).
  - Global accessors `extern volatile AppMode g_appMode;`, `extern AppConfig g_cfg;`, `extern AppTelemetry g_tel;`.
- Produces in `filter_coeffs.h`: `alignas(16)` `FIR_LPF64_TAPS = 68` coefficient arrays for `16000`, `22050`, and `44100 Hz` (`fc = 4 kHz`, Hamming, 65 real taps + 3 zero pad) and `BUTTER_LPF2_16K[5]` reference biquad coefficients (`b0, b1, b2, a1, a2`).

- [ ] **Step 1: Write `parte2_firmware/scripts_apoyo/ima_adpcm_ref.py` and self-test**
  Implement standard Microsoft IMA ADPCM (`wFormatTag = 0x0011`, `nBlockAlign = 256`, `505` samples/block, LSN-first nibble packing, `fact` chunk) encoder/decoder and WAV reader/writer, with `--self-test` flag that encodes/decodes a 1 kHz sine + speech-like chirp and asserts exact block alignment (`256 B`), `505` samples/block, compression ratio `3.945 ± 0.01`, and `SNR > 35 dB` on 1 kHz sine.

- [ ] **Step 2: Run Python self-test for `ima_adpcm_ref.py`**
  Run: `python parte2_firmware/scripts_apoyo/ima_adpcm_ref.py --self-test`
  Expected: `PASS` printing compression ratio `3.945:1` and `SNR > 35 dB`.

- [ ] **Step 3: Write `export_filter_coeffs.m`, `ima_adpcm_ref.m`, and `analyze_parte2.py`**
  - `export_filter_coeffs.m`: designs `N=64` Hamming FIR LPF (`fc=4 kHz`) at `16 / 22.05 / 44.1 kHz` and 2nd-order Butterworth LPF (`fc=4 kHz`, `fs=16 kHz`), plots magnitude/phase/group delay, and exports `filter_coeffs.h`.
  - `ima_adpcm_ref.m`: MATLAB reference matching `ima_adpcm_ref.py` bit-for-bit.
  - `analyze_parte2.py`: CLI analysis helper for Welch PSD + A-weighting (Prob. 7d), $\hat{H}(f) = \hat{S}_{xy}/\hat{S}_{xx}$ from stereo `[x, y]` WAV (Prob. 8e/9d), THD from 1 kHz WAV (Prob. 11e), and Wavelet vs ADPCM rate-distortion table (Prob. 13e), with `--self-test` mode.

- [ ] **Step 4: Run `--self-test` on `analyze_parte2.py`**
  Run: `python parte2_firmware/scripts_apoyo/analyze_parte2.py --self-test`
  Expected: `PASS` verifying A-weighted Welch PSD, $\hat{H}(f)$ recovery error `< 0.2 dB`, and THD measurement `< 0.05%` on pure synthetic 1 kHz sine.

- [ ] **Step 5: Update `pinout_config.h`, create `app_state.h`, and generate `filter_coeffs.h`**
  Compute exact float32 Hamming FIR (`N=64`, 65 taps normalized to unit DC gain + 3 zero pad = 68 taps) for `16000`, `22050`, and `44100 Hz` via Python script matching `export_filter_coeffs.m` identically, and write `filter_coeffs.h` with `alignas(16)`. Verify `PIN_POT_BASS 6`, `PIN_POT_MID 5`, `PIN_POT_TREBLE 4`.

- [ ] **Step 6: Verify `filter_coeffs.h` properties via Python check**
  Run a quick one-liner verifying 68 taps per rate, DC sum `≈ 1.0000`, and `-6 dB` cutoff near `4000 Hz`.

---

### Task 2: Pure-C IMA ADPCM Codec, `esp-dsp` Filter Bank & 3-Band Parametric EQ

**Files:**
- Create: `parte2_firmware/mt417_audio_dsp/ima_adpcm.h`
- Create: `parte2_firmware/mt417_audio_dsp/ima_adpcm.cpp`
- Create: `parte2_firmware/mt417_audio_dsp/dsp_filters.h`
- Create: `parte2_firmware/mt417_audio_dsp/dsp_filters.cpp`
- Create: `parte2_firmware/mt417_audio_dsp/dsp_eq.h`
- Create: `parte2_firmware/mt417_audio_dsp/dsp_eq.cpp`

**Interfaces:**
- `ima_adpcm.h`:
  - `static constexpr size_t IMA_BLOCK_ALIGN = 256;`
  - `static constexpr size_t IMA_SAMPLES_PER_BLOCK = 505;`
  - `struct ImaAdpcmState { int32_t predictor; int8_t stepIndex; };`
  - `void ima_adpcm_init(ImaAdpcmState* st);`
  - `size_t ima_adpcm_encode_block(const int16_t* pcmIn, size_t numSamples, uint8_t* blockOut, ImaAdpcmState* st);` (writes 4-byte header + 252 nibble bytes, LSN first, pads trailing samples if `< 505`)
  - `size_t ima_adpcm_decode_block(const uint8_t* blockIn, size_t blockBytes, int16_t* pcmOut);` (returns decoded sample count `<= 505`)
  - `void ima_adpcm_run_benchmark();` (prints cycles/sample, SNR, segSNR over Serial)
- `dsp_filters.h`:
  - `void dsp_filters_init(uint32_t sampleRate);`
  - `void dsp_filters_set_rate(uint32_t sampleRate);`
  - `void dsp_filters_set_type(DspFilterType type);`
  - `void dsp_filters_reset_state();`
  - `void dsp_filters_process(const float* in, float* out, size_t len);` (uses `dsps_fir_f32` / `dsps_biquad_f32`)
  - `void dsp_filters_benchmark();` (compares `dsps_fir_f32_aes3` vs `dsps_fir_f32_ansi` and `dsps_biquad_f32_aes3` vs `dsps_biquad_f32_ansi` using `esp_cpu_get_cycle_count()`)
  - `const char* dsp_filter_name(DspFilterType type);`
- `dsp_eq.h`:
  - `void dsp_eq_init(uint32_t sampleRate);`
  - `void dsp_eq_set_rate(uint32_t sampleRate);` (auto-shifts High-Shelf from `8000 Hz` to `6000 Hz` if `sampleRate <= 16000`, preventing $\omega_0 = \pi, \alpha = 0$ degeneration)
  - `void dsp_eq_update_gains(float bassDb, float midDb, float trebleDb);` (called from Core 0 `task_ui`; writes inactive `eq_bank_t` and sets atomic `pendingSwap`)
  - `void dsp_eq_process(float* buf, size_t len, bool eqEnabled, bool preAtten6dB);` (called from Core 1 `task_dsp`; swaps active bank at block start preserving continuous `w[3][2]`, runs 3 cascaded `dsps_biquad_f32`, applies headroom + `tanhf` soft limiter)
  - `float dsp_eq_eval_mag_db(float freqHz);` (evaluates current cascade magnitude $|H(e^{j\omega})|$ in dB for live TFT EQ curve!)

- [ ] **Step 1: Implement `ima_adpcm.h / .cpp`**
  Pure C tables (`kImaStepTable[89]`, `kImaIndexTable[16]`), exact nibble quantization matching `ima_adpcm_ref.py`, 256-byte block framing, and `esp_cpu_get_cycle_count()` benchmark.

- [ ] **Step 2: Implement `dsp_filters.h / .cpp`**
  `alignas(16)` FIR delay buffer (`72` floats) + active 68-tap pointer selected for `16 / 22.05 / 44.1 kHz`; 4 dynamic bilinear-transformed 2nd-order biquads (Butterworth LPF `4 kHz`, Chebyshev Type I HPF `300 Hz / 1 dB ripple`, Bandpass `1 kHz Q=1.5`, Notch `60 Hz Q=10.0`); `dsps_fir_f32` / `dsps_biquad_f32` calls + cycle benchmark vs `_ansi`.

- [ ] **Step 3: Implement `dsp_eq.h / .cpp`**
  Bristow-Johnson formulas (`A = powf(10.0f, db/40.0f)`, `Q = 0.70710678f`, normalized to `a0 = 1`), double-buffered `eq_bank_t bank[2]` with `volatile int activeBank` and `volatile bool pendingSwap`, `fs <= 16000` High-Shelf clamp (`6000 Hz`), `tanhf` soft limiter, and `dsp_eq_eval_mag_db()`.

- [ ] **Step 4: Compile-check firmware with `arduino-cli`**
  Run: `& "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" compile --fqbn esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,USBMode=hwcdc,CDCOnBoot=cdc parte2_firmware/mt417_audio_dsp`
  Expected: Compiles with 0 errors.

---

### Task 3: Embedded Wavelet Engine (`dsp_wavelet.h / .cpp`, Problem 13)

**Files:**
- Create: `parte2_firmware/mt417_audio_dsp/dsp_wavelet.h`
- Create: `parte2_firmware/mt417_audio_dsp/dsp_wavelet.cpp`

**Interfaces:**
- `static constexpr size_t WVL_FRAME_LEN = 1024;`
- `static constexpr uint8_t WVL_LEVELS = 5;`
- `void dsp_wavelet_forward_lifting(float* data, size_t n, uint8_t levels, WaveletType type);` (in-place lifting DWT for Haar and Daubechies-4 `db2` with exact 4-step lifting: predict $\sqrt{3}$, update $(\sqrt{3}/4, (\sqrt{3}-2)/4)$, predict $-1$, normalize $(\sqrt{3}+1)/\sqrt{2}$ and $(\sqrt{3}-1)/\sqrt{2}$)
- `void dsp_wavelet_inverse_lifting(float* data, size_t n, uint8_t levels, WaveletType type);` (exact inverse lifting steps)
- `void dsp_wavelet_forward_conv(const float* in, float* out, size_t n, uint8_t levels, WaveletType type);` (convolution reference for cycle comparison)
- `void dsp_wavelet_feed_spectrum(const float* samples, size_t len, WaveletType type);` (accumulates `1024` samples from live playback tap, runs 5-level lifting DWT, updates `g_tel.octaveDb[0..5]` corresponding to `a5, d5, d4, d3, d2, d1`)
- `bool dsp_wavelet_denoise_buffer(const int16_t* srcPcm, int16_t* dstPcm, size_t totalSamples, WaveletType type, float* outSigmaEst, float* outLambda);` (50% OLA with Hann window, `N=1024`, $\hat{\sigma} = \text{MAD}(d_1)/0.6745$, $\lambda = \hat{\sigma}\sqrt{2\ln 1024}$, soft thresholding on `d1..d5`)
- `struct WvlCompStats { uint32_t rawBytes; uint32_t compBytes; float bitrateKbps; float ratio; float snrDb; };`
- `bool dsp_wavelet_compress_to_file(const int16_t* srcPcm, size_t totalSamples, uint32_t sampleRate, WaveletType type, float quantStep, const char* path, WvlCompStats* stats);` (writes `.wvl` header `"WVL1"` + RLE-compressed quantized frames, also reconstructs to compute exact SNR)
- `bool dsp_wavelet_decode_frame(const uint8_t* frameData, size_t frameBytes, float quantStep, WaveletType type, int16_t* outPcm1024);` (used by `audio_player` to play `.wvl` files directly!)
- `void dsp_wavelet_run_benchmark();` (verifies perfect reconstruction MSE `< 1e-10` for Haar and `db2`, compares lifting vs convolution cycle counts via `esp_cpu_get_cycle_count()`)

- [ ] **Step 1: Implement `dsp_wavelet.h / .cpp`**
  Implement Haar & `db2` lifting DWT/IDWT with periodic boundary wrap (exact perfect reconstruction), convolution reference, live 6-band spectrum accumulator, OLA 50% Hann Donoho-Johnstone denoiser with exact median-of-absolute-deviation (`MAD`) on `d1` (512 coeffs), `.wvl` RLE zero-run encoder/decoder, and benchmark function.

- [ ] **Step 2: Compile-check with `arduino-cli`**
  Run: `& "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" compile --fqbn esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,USBMode=hwcdc,CDCOnBoot=cdc parte2_firmware/mt417_audio_dsp`
  Expected: Compiles with 0 errors.

---

### Task 4: Hardware Audio Drivers (`audio_i2s`, `audio_mic`, `audio_synth`, `ui_pots`)

**Files:**
- Modify: `parte2_firmware/mt417_audio_dsp/audio_i2s.h`
- Modify: `parte2_firmware/mt417_audio_dsp/audio_i2s.cpp`
- Create: `parte2_firmware/mt417_audio_dsp/audio_mic.h`
- Create: `parte2_firmware/mt417_audio_dsp/audio_mic.cpp`
- Modify: `parte2_firmware/mt417_audio_dsp/audio_synth.h`
- Modify: `parte2_firmware/mt417_audio_dsp/audio_synth.cpp`
- Create: `parte2_firmware/mt417_audio_dsp/ui_pots.h`
- Create: `parte2_firmware/mt417_audio_dsp/ui_pots.cpp`

**Interfaces:**
- `audio_i2s.h`: adds `bool audio_i2s_set_sample_rate(uint32_t sampleRate);` (disables/reconfigures/re-enables `s_tx_chan` with smooth fade-out/fade-in ramp so zero clicks), `uint32_t audio_i2s_get_sample_rate();`, `void audio_i2s_set_quant8_sim(bool enable);`, `uint32_t audio_i2s_get_underruns();`, `void audio_i2s_reset_underruns();`.
- `audio_mic.h`:
  - `bool audio_mic_init(uint32_t sampleRate);` (`I2S_NUM_0` RX, 32-bit slot, Left channel, `SCK=15, WS=16, SD=17`)
  - `bool audio_mic_set_sample_rate(uint32_t sampleRate);`
  - `size_t audio_mic_read_block(float* outMono, size_t numFrames, uint32_t timeoutMs);` (24-bit left-justified in 32-bit → `>> 8` → `float / 8388608.0f`, applies 1st-order DC HPF `fc = 20 Hz`, updates `g_tel.micPeakDbfs`)
  - `float audio_mic_get_peak_dbfs();`
- `audio_synth.h`: adds `void audio_synth_set_tone_freq(float hz);`, `void audio_synth_set_mode_white_noise();`, `void audio_synth_set_mode_log_sweep(float fStart, float fEnd, float durationSec);`, `void audio_synth_render_sweep_block(float* outMono, size_t numFrames, uint32_t sampleRate, bool* finished);`.
- `ui_pots.h`:
  - `void ui_pots_init();` (`analogReadResolution(12)`, `analogSetAttenuation(ADC_11db)` on GPIO `6, 5, 4`)
  - `bool ui_pots_update(float* bassDb, float* midDb, float* trebleDb);` (reads `analogReadMilliVolts` with 4x oversampling + EMA $\alpha=0.22$ + `0.25 dB` hysteresis deadband + center detent snap within `±0.6 dB` to `0.0 dB`; returns `true` when any band changed; maps `PIN_POT_BASS=6`, `PIN_POT_MID=5`, `PIN_POT_TREBLE=4` linearly across calibrated `120 mV..3100 mV` → `[-12.0, +12.0] dB`)
  - `void ui_pots_get_db(float* bassDb, float* midDb, float* trebleDb);`
  - `uint32_t ui_pots_last_change_ms();` (triggers live EQ overlay on TFT!)

- [ ] **Step 1: Upgrade `audio_i2s.h / .cpp`**
  Support dynamic `i2s_channel_reconfig_std_clock()` under ESP-IDF v5.5, fade-out/fade-in anti-click ramp, 8-bit uniform quantization toggle (`roundf(x * 127.0f) / 127.0f`), and underrun detection when `bytesWritten < bytesToWrite`.

- [ ] **Step 2: Implement `audio_mic.h / .cpp`**
  Configure `I2S_NUM_0` RX in standard Philips 32-bit mono-left mode (`I2S_DATA_BIT_WIDTH_32BIT`, `I2S_SLOT_MODE_MONO`, `I2S_STD_SLOT_LEFT`), extract signed 24-bit (`raw32 >> 8`), scale to `[-1, 1]`, run 1st-order DC HPF (`R = expf(-2*pi*20/fs)`), and compute peak dBFS (`20 * log10f(peak + 1e-6f)`).

- [ ] **Step 3: Extend `audio_synth.h / .cpp` and implement `ui_pots.h / .cpp`**
  Add configurable pure tone (100 Hz–8 kHz), deterministic white noise (LCG/xorshift), and finite log chirp sweep to `audio_synth`; implement calibrated ADC1 potentiometer reader for `S1=6` (Bass), `S2=5` (Mid), `S3=4` (Treble).

- [ ] **Step 4: Compile-check with `arduino-cli`**
  Run: `& "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" compile --fqbn esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,USBMode=hwcdc,CDCOnBoot=cdc parte2_firmware/mt417_audio_dsp`
  Expected: Compiles with 0 errors.

---

### Task 5: MicroSD Storage, Buffered WAV/ADPCM Recording & 6-Second PSRAM Recorder

**Files:**
- Create: `parte2_firmware/mt417_audio_dsp/sd_storage.h`
- Create: `parte2_firmware/mt417_audio_dsp/sd_storage.cpp`

**Interfaces:**
- `struct MediaFileEntry { char path[64]; char name[40]; uint8_t kind; uint32_t sizeBytes; };` (`kind`: 0=WAV, 1=MP3, 2=WVL)
- `bool sd_storage_init();` (mounts `SD` on `SPIClass(HSPI)` with `SCK=14, MISO=13, MOSI=21, CS=47` @ 20 MHz, creates `/rec` dir if absent, sets `g_tel.sdMounted`)
- `bool sd_storage_is_mounted();`
- `size_t sd_storage_scan_files(MediaFileEntry* outList, size_t maxFiles);` (scans `/` and `/rec` for `.mp3`, `.wav`, `.wvl`)
- **Recording Ring Buffer (256 KB PSRAM) + SD Writer:**
  - `bool sd_rec_start(RecFormat fmt, uint32_t sampleRate, char* outPath, size_t outPathLen);` (writes placeholder 44-byte PCM or 60-byte IMA ADPCM `RIFF/WAV` header including `fact` chunk, resets latency stats)
  - `size_t sd_rec_push_bytes(const uint8_t* data, size_t len);` (lock-free SPSC push into 256 KB PSRAM ring; increments `g_tel.rxOverruns` on full)
  - `void sd_rec_service_io();` (called from Core 0 `task_sd_io`: drains ring in exact `512`-byte multiples, measures per-write latency via `esp_timer_get_time()`, updates avg/max ms)
  - `bool sd_rec_stop(uint32_t* outTotalBytes, uint32_t* outDurationMs);` (drains residual bytes, seeks to 0, patches RIFF/fact/data sizes, closes file)
  - `bool sd_rec_is_active();`
  - `uint32_t sd_rec_elapsed_ms();`
- **6-Second PSRAM Recorder (Prob. 10e + Prob. 13d A/B):**
  - `bool ram_rec_init();` (allocates two `int16_t` buffers in PSRAM: `rawBuf` and `procBuf` for denoised A/B comparison, `44100 * 6` samples max each = 529 KB × 2 ≈ 1.06 MB out of 8 MB PSRAM)
  - `bool ram_rec_start(uint32_t sampleRate);`
  - `bool ram_rec_push_samples(const float* mono, size_t count);` (returns `false` when 6 s full)
  - `void ram_rec_stop();`
  - `bool ram_rec_is_recording();`
  - `bool ram_rec_has_audio();`
  - `const int16_t* ram_rec_get_raw(size_t* outCount, uint32_t* outRate);`
  - `int16_t* ram_rec_get_proc_buf();` (destination for Wavelet denoising)
  - `void ram_rec_set_proc_valid(bool valid);`
  - `bool ram_rec_has_proc();`
  - `bool sd_storage_save_stereo_wav(const char* path, const int16_t* interleavedLR, size_t frames, uint32_t sampleRate);` (used by `sweep` to write `/rec/SWEEP_XY.wav`)

- [ ] **Step 1: Implement `sd_storage.h / .cpp`**
  Implement SPI3 SD mount with safe no-card handling, `/rec` auto-numbering (`REC_001.wav`, `ADP_001.wav`), exact Microsoft RIFF/WAV headers for PCM (`0x0001`) and IMA ADPCM (`0x0011` with `cbSize=2, wSamplesPerBlock=505` + `fact` chunk), lock-free 256 KB PSRAM SPSC ring buffer, 512-byte-aligned flush with microsecond write-latency tracking, and dual 6-second PSRAM recording buffers (`raw` + `denoised`).

- [ ] **Step 2: Compile-check with `arduino-cli`**
  Run: `& "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" compile --fqbn esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,USBMode=hwcdc,CDCOnBoot=cdc parte2_firmware/mt417_audio_dsp`
  Expected: Compiles with 0 errors.

---

### Task 6: Multi-Format Real-Time Audio Player (`audio_player.h / .cpp`, Problem 11)

**Files:**
- Create: `parte2_firmware/mt417_audio_dsp/audio_player.h`
- Create: `parte2_firmware/mt417_audio_dsp/audio_player.cpp`

**Interfaces:**
- `struct PlayerInfo { char filename[40]; char formatTag[12]; uint32_t sampleRate; uint16_t channels; uint32_t bitrateKbps; uint32_t elapsedSec; uint32_t totalSec; bool playing; bool paused; };`
- `bool audio_player_init();` (initializes `libhelix-mp3` decoder handle `MP3InitDecoder()`, allocates SD read buffer in PSRAM/SRAM)
- `bool audio_player_open(const char* path);` (detects `.mp3`, `.wav` [PCM `0x0001` or IMA ADPCM `0x0011`], or `.wvl`; skips ID3v2 on MP3; parses header; triggers dynamic `audio_i2s_set_sample_rate()`, `dsp_filters_set_rate()`, `dsp_eq_set_rate()`)
- `void audio_player_close();`
- `void audio_player_set_paused(bool paused);`
- `bool audio_player_is_playing();`
- `bool audio_player_is_paused();`
- `void audio_player_service_sd_read();` (Core 0 `task_sd_io`: refills pre-read ring buffer from SD in 4 KB chunks so Core 1 never touches SPI3!)
- `size_t audio_player_decode_block(float* outMono, size_t maxFrames);` (Core 1 `task_dsp`: decodes MP3 via `MP3Decode`, WAV PCM, IMA ADPCM via `ima_adpcm_decode_block`, or `.wvl` via `dsp_wavelet_decode_frame`; mixes stereo to mono `(L+R)*0.5f` before DSP; updates `g_tel.lastDecodeUs`)
- `PlayerInfo audio_player_get_info();`
- `float audio_player_get_progress();`

- [ ] **Step 1: Implement `audio_player.h / .cpp`**
  Use `#include <libhelix-mp3/pub/mp3dec.h>` (verify exact include path during compile), separate Core 0 SD file reader (`StreamBufferHandle_t` 16 KB) from Core 1 decoder so SPI3 SD latency never stalls `task_dsp`, handle ID3v2 tags, MP3 sync loss recovery, WAV PCM 16-bit mono/stereo, WAV IMA ADPCM `0x0011`, and `.wvl` Wavelet compressed streams.

- [ ] **Step 2: Compile-check with `arduino-cli`**
  Run: `& "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" compile --fqbn esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,USBMode=hwcdc,CDCOnBoot=cdc parte2_firmware/mt417_audio_dsp`
  Expected: Compiles with 0 errors and links `libhelix-mp3` cleanly.

---

### Task 7: Flicker-Free PSRAM Sprite UI & Encoder Controller (`psram_canvas.h`, `ui_display.h / .cpp`)

**Files:**
- Create: `parte2_firmware/mt417_audio_dsp/psram_canvas.h`
- Modify: `parte2_firmware/mt417_audio_dsp/ui_display.h`
- Modify: `parte2_firmware/mt417_audio_dsp/ui_display.cpp`

**Interfaces:**
- `psram_canvas.h`:
  - `class PsramCanvas16 : public Adafruit_GFX` storing `240 * 240` pre-byte-swapped big-endian RGB565 pixels in PSRAM (`ps_malloc(240*240*2)` with fallback to `malloc` if small/available), fast `fillScreen`, `drawPixel`, `writeFastHLine`, `writeFastVLine`, `fillRect`, and `uint16_t* rawBuffer()`.
- `ui_display.h`:
  - `void ui_display_init();` (initializes `ST7789` at **40 MHz** SPI2, allocates `PsramCanvas16` in PSRAM, configures `ESP32Encoder` PCNT + `SW` button, calls `ui_pots_init()`)
  - `void ui_display_update();` (polls encoder rotation/short-click/long-press, polls `ui_pots_update()` and pushes changes to `dsp_eq_update_gains()`, renders entire active screen into `PsramCanvas16` at ~30 FPS, flushes single zero-copy SPI burst `startWrite(); setAddrWindow(0,0,240,240); writePixels(buf, 57600, true, true); endWrite();`)
  - `void ui_display_toast(const char* msg, uint32_t durationMs = 1500);` (smooth floating status banner!)
  - `void ui_display_notify_sd_changed();` (refreshes file list after new recording)

- [ ] **Step 1: Implement `psram_canvas.h`**
  Write clean, fast `PsramCanvas16` subclassing `Adafruit_GFX` with pre-swapped big-endian RGB565 storage (`swap16(color)`), optimized `fillScreen`, `writeFastHLine`, `writeFastVLine`, `writeFillRect` for blazing-fast rendering into PSRAM.

- [ ] **Step 2: Implement `ui_display.h / .cpp`**
  Build polished, flicker-free interactive dark-theme UI across all 7 modes:
  1. **Menú Principal:** 7 clear items (*Reproducir SD*, *Grabar SD*, *Grabar 6s RAM*, *Monitorear*, *Modo Wavelet*, *Tono / Pruebas*, *Config DSP/Fs*) + top status bar (SD icon, `EQ ON/OFF`, `VOL %`, active `fs`) + bottom mini-EQ strip (`B/M/T`). Long-press on root menu toggles Volume Mode.
  2. **Reproducir SD:** scrollable file list (`.mp3`, `.wav`, `.wvl`) + playback view with format/bitrate/rate badge, progress bar, animated segmented VU with falling peak-hold marker, active filter name.
  3. **Grabar SD:** format toggle (`WAV PCM` / `IMA ADPCM`), big REC indicator, elapsed timer, real-time dBFS bar, ring buffer fill indicator, Start/Stop on short click.
  4. **Grabar 6s RAM:** 4-action menu (`Grabar 6s`, `Reproducir Original+EQ`, `Aplicar Denoise DWT`, `Reproducir Denoised`) with waveform/progress feedback.
  5. **Monitorear:** real-time dual bar (Mic IN dBFS + Speaker OUT VU), estimated latency in ms, Monitor Gain adjuster on rotate, Anti-Acople (Noise Gate + Limiter) indicator.
  6. **Modo Wavelet:** submode selector + **Live 6-Octave Spectrum Analyzer** (`a5, d5, d4, d3, d2, d1` animated bars with frequency labels for current `fs`, peak-hold caps, Haar/`db2` toggle, playing active SD/Synth track) + Denoise / Compress `.wvl` / Benchmark triggers with on-screen result summary.
  7. **Tono / Pruebas & Config DSP:** toggle `EQ ON/OFF`, `Rec FX`, `-6 dB Headroom`, `8-bit Sim`, select Filter (`0..5`), select `fs` (`16 / 22.05 / 44.1 kHz`), launch tones (`100 Hz..8 kHz`), white noise, or log sweep.
  8. **Live Interactive EQ Overlay:** whenever `ui_pots_last_change_ms()` is `< 1800 ms`, draws a sleek translucent-style floating panel with **live plotted frequency-response curve** (computed via `dsp_eq_eval_mag_db()`) and `S1 Graves / S2 Medios / S3 Agudos` dB readouts!

- [ ] **Step 3: Compile-check with `arduino-cli`**
  Run: `& "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" compile --fqbn esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,USBMode=hwcdc,CDCOnBoot=cdc parte2_firmware/mt417_audio_dsp`
  Expected: Compiles with 0 errors.

---

### Task 8: Dual-Core FreeRTOS Orchestration & Serial Measurement CLI

**Files:**
- Create: `parte2_firmware/mt417_audio_dsp/serial_cli.h`
- Create: `parte2_firmware/mt417_audio_dsp/serial_cli.cpp`
- Modify: `parte2_firmware/mt417_audio_dsp/mt417_audio_dsp.ino`

**Interfaces:**
- `serial_cli.h`:
  - `void serial_cli_init();`
  - `void serial_cli_poll();` (non-blocking line reader on `Serial`, dispatches `help`, `status`, `bench_filters`, `bench_adpcm`, `bench_wavelet`, `rec_silence [sec]`, `sd_latency [sec]`, `sweep [filter|eq]`, `thd_capture [8bit]`, `tone <hz> [8bit]`, `eq <b_db> <m_db> <t_db>`, `filter <0..5>`, `fs <16000|22050|44100>`, `play <path>`, `stress [min]`, `wvl_denoise`, `wvl_comp <q>`, `stop`)
  - `bool serial_cli_stress_active();`
- `mt417_audio_dsp.ino`:
  - Instantiates `g_appMode`, `g_cfg`, `g_tel`, inter-core `Queue`/`StreamBuffer` (`s_micToDspBuf`), and mode-transition helpers (`app_enter_mode(AppMode)`, `app_start_sd_record()`, `app_stop_sd_record()`, `app_start_ram_record()`, `app_play_ram(bool denoised)`, `app_run_digital_sweep()`, `app_run_thd_capture(bool quant8)`).
  - Spawns exact FreeRTOS tasks pinned per design:
    - Core 1: `task_dsp` (prio 5, stack 8192)
    - Core 0: `task_i2s_rx` (prio 4, stack 4096), `task_sd_io` (prio 3, stack 8192), `task_ui` (prio 2, stack 6144), `task_cli` (prio 1, stack 6144).

- [ ] **Step 1: Implement `serial_cli.h / .cpp`**
  Implement all measurement & control commands printing clean CSV/key-value tables (SRAM/PSRAM free & min, FreeRTOS stack high-water marks via `uxTaskGetStackHighWaterMark`, CPU%, underruns, SD write latency, filter/ADPCM/Wavelet cycle counts) and the automated 30-min multi-mode `stress [min]` sequencer cycling every 2 minutes across Monitor, SD Record (rotating `/rec/_stress.wav`), RAM Record/Play, Player/Synth, and Wavelet Spectrum.

- [ ] **Step 2: Rewrite `mt417_audio_dsp.ino`**
  Wire all modules together cleanly with thread-safe mode transitions, Core 0 RX → Core 1 DSP (ADPCM encode / FX / Monitor / RAM / Player / Wavelet spectrum tap) → Core 0 SD / I²S1 TX, and full-duplex `thd_capture` + digital loopback `sweep` writing `/rec/SWEEP_XY.wav`.

- [ ] **Step 3: Full clean compilation & binary/memory verification**
  Run: `& "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" compile --warnings default --fqbn esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,USBMode=hwcdc,CDCOnBoot=cdc parte2_firmware/mt417_audio_dsp`
  Expected: `0 errors`, clean SRAM/Flash report, zero critical warnings.

---

### Task 9: Documentation Sync & Final End-to-End Verification

**Files:**
- Modify: `parte2_firmware/README.md`
- Modify: `parte2_firmware/scripts_apoyo/README.md`
- Modify: `README.md`

- [ ] **Step 1: Update `parte2_firmware/README.md`, `parte2_firmware/scripts_apoyo/README.md`, and root `README.md`**
  Document the complete module map (Prob. 7–13), exact verified PCB pinout (`S1=6` Graves, `S2=5` Medios, `S3=4` Agudos), PSRAM sprite rendering (`PsramCanvas16`), exact Arduino IDE / `arduino-cli` build settings (`OPI PSRAM`, `16MB Flash`), UI navigation controls, and Serial CLI measurement commands. Update the rubric compliance matrix in root `README.md`.

- [ ] **Step 2: Run full verification suite**
  1. Re-run `arduino-cli compile` on `parte2_firmware/mt417_audio_dsp`
  2. Re-run `python parte2_firmware/scripts_apoyo/ima_adpcm_ref.py --self-test`
  3. Re-run `python parte2_firmware/scripts_apoyo/analyze_parte2.py --self-test`
  4. Verify `git status` shows only clean, intended files (no build artifacts or stray files).
