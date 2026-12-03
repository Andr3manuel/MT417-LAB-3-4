#include <Arduino.h>
#include "pinout_config.h"
#include "audio_i2s.h"
#include "audio_synth.h"
#include "ui_display.h"

static bool s_i2sOk = false;
static float s_audioBlock[AUDIO_BLOCK_FRAMES];

// Nucleo 0: Interfaz de Usuario (Pantalla ST7789 + Encoder Rotativo)
static void task_ui(void* pvParameters) {
  (void)pvParameters;
  ui_display_init();
  Serial.println("[Core 0] task_ui iniciada (ST7789 + Encoder)");

  for (;;) {
    ui_display_update();
    vTaskDelay(pdMS_TO_TICKS(15));
  }
}

// Nucleo 1: Procesamiento DSP y Salida I2S1 en Tiempo Real (44.1 kHz)
static void task_dsp(void* pvParameters) {
  (void)pvParameters;
  Serial.println("[Core 1] task_dsp iniciada (Sintesis + I2S1 TX)");

  for (;;) {
    if (!s_i2sOk) {
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }

    bool active = audio_synth_render_block(s_audioBlock, AUDIO_BLOCK_FRAMES, AUDIO_SAMPLE_RATE);
    if (active) {
      audio_i2s_write_mono(s_audioBlock, AUDIO_BLOCK_FRAMES);
    } else {
      audio_i2s_write_silence(AUDIO_BLOCK_FRAMES);
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println("\n=== MT417 Lab 3-4: ESP32-S3 Audio DSP (Hito Base) ===");
  Serial.printf("Heap libre: %u bytes | PSRAM libre: %u bytes\n",
                ESP.getFreeHeap(), ESP.getFreePsram());

  audio_synth_init();
  s_i2sOk = audio_i2s_init(AUDIO_SAMPLE_RATE);
  if (!s_i2sOk) {
    Serial.println("[ERROR] No se pudo inicializar I2S1 TX!");
  } else {
    Serial.println("[OK] I2S1 TX inicializado a 44100 Hz (MAX98357A)");
  }

  // Arquitectura dual-core conforme a Codigo 2 de la guia
  xTaskCreatePinnedToCore(task_ui,  "task_ui",  4096, nullptr, 2, nullptr, 0);
  xTaskCreatePinnedToCore(task_dsp, "task_dsp", 4096, nullptr, 4, nullptr, 1);
}

void loop() {
  // La ejecucion esta distribuida en las tareas FreeRTOS de Core 0 y Core 1
  vTaskDelay(pdMS_TO_TICKS(1000));
}
