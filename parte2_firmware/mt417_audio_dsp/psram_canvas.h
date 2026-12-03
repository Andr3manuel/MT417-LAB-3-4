#pragma once
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <esp_heap_caps.h>
#include <stdint.h>
#include <stdlib.h>

// =============================================================================
// PsramCanvas16: Framebuffer Sprite 240x240 RGB565 alojado en OPI PSRAM
// Almacena pixeles en formato big-endian pre-intercambiado para volcado directo
// en una sola rafaga SPI DMA (writePixels con bigEndian=true) -> 30+ FPS sin parpadeo.
// =============================================================================

class PsramCanvas16 : public Adafruit_GFX {
public:
  PsramCanvas16(int16_t w, int16_t h) : Adafruit_GFX(w, h), m_buf(nullptr) {}

  ~PsramCanvas16() {
    if (m_buf) {
      free(m_buf);
      m_buf = nullptr;
    }
  }

  bool begin() {
    if (m_buf) return true;
    size_t bytes = (size_t)WIDTH * (size_t)HEIGHT * sizeof(uint16_t);
    m_buf = (uint16_t*)ps_malloc(bytes);
    if (!m_buf) {
      // Solo usar SRAM interna si queda al menos 64 KB libres de margen para SD/Helix
      if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >= (bytes + 65536u)) {
        m_buf = (uint16_t*)malloc(bytes);
      }
    }
    if (m_buf) {
      fillScreen(0x0000);
    }
    return (m_buf != nullptr);
  }

  bool ready() const { return m_buf != nullptr; }
  uint16_t* rawBuffer() { return m_buf; }

  static inline uint16_t swap16(uint16_t c) {
    return (uint16_t)((c << 8) | (c >> 8));
  }

  void drawPixel(int16_t x, int16_t y, uint16_t color) override {
    if (!m_buf || x < 0 || y < 0 || x >= _width || y >= _height) return;
    m_buf[(int32_t)y * _width + x] = swap16(color);
  }

  void writePixel(int16_t x, int16_t y, uint16_t color) override {
    drawPixel(x, y, color);
  }

  void fillScreen(uint16_t color) override {
    if (!m_buf) return;
    uint16_t be = swap16(color);
    uint32_t pair = ((uint32_t)be << 16) | (uint32_t)be;
    uint32_t* p32 = (uint32_t*)m_buf;
    size_t count32 = ((size_t)_width * (size_t)_height) >> 1;
    for (size_t i = 0; i < count32; ++i) {
      p32[i] = pair;
    }
  }

  void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override {
    if (!m_buf || y < 0 || y >= _height || w <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (x + w > _width) w = _width - x;
    if (w <= 0) return;
    uint16_t be = swap16(color);
    uint16_t* row = m_buf + (int32_t)y * _width + x;
    for (int16_t i = 0; i < w; ++i) {
      row[i] = be;
    }
  }

  void writeFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override {
    drawFastHLine(x, y, w, color);
  }

  void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override {
    if (!m_buf || x < 0 || x >= _width || h <= 0) return;
    if (y < 0) { h += y; y = 0; }
    if (y + h > _height) h = _height - y;
    if (h <= 0) return;
    uint16_t be = swap16(color);
    uint16_t* p = m_buf + (int32_t)y * _width + x;
    for (int16_t i = 0; i < h; ++i) {
      *p = be;
      p += _width;
    }
  }

  void writeFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override {
    drawFastVLine(x, y, h, color);
  }

  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
    if (!m_buf || w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > _width)  w = _width - x;
    if (y + h > _height) h = _height - y;
    if (w <= 0 || h <= 0) return;
    uint16_t be = swap16(color);
    uint16_t* row = m_buf + (int32_t)y * _width + x;
    for (int16_t yy = 0; yy < h; ++yy) {
      for (int16_t xx = 0; xx < w; ++xx) {
        row[xx] = be;
      }
      row += _width;
    }
  }

  void writeFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
    fillRect(x, y, w, h, color);
  }

private:
  uint16_t* m_buf;
};
