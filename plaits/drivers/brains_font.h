// Generated from bmfont2c.py (bootloader font), trimmed for Brains OLED.

#ifndef PLAITS_DRIVERS_BRAINS_FONT_H_
#define PLAITS_DRIVERS_BRAINS_FONT_H_

#include <stdint.h>

typedef struct {
  uint8_t GlyphCount;
  uint8_t FirstAsciiCode;
  uint8_t GlyphBytesWidth;
  uint8_t GlyphHeight;
  uint8_t FixedWidth;
  uint8_t const* GlyphWidth;
  uint8_t const* GlyphBitmaps;
} BrainsFontStyle;

extern BrainsFontStyle BrainsFont8;

#endif  // PLAITS_DRIVERS_BRAINS_FONT_H_
