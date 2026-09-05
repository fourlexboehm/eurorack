// Minimal SSD1306 OLED driver for Brains (SPI2).

#ifndef PLAITS_DRIVERS_BRAINS_OLED_H_
#define PLAITS_DRIVERS_BRAINS_OLED_H_

#include <stddef.h>
#include <stdint.h>

namespace plaits {

class BrainsOled {
 public:
  void Init();
  void Clear();
  void DrawText(int x, int y, const char* text);
  void DrawTextRight(int y, const char* text);
  void DrawTextBottomCentered(const char* text);
  void DrawWaveform(const int16_t* samples, size_t count, int y, int height);
  void Update();

 private:
  void WriteCommand(uint8_t command);
  void SetPixel(int x, int y, bool on);
  int CharWidth(int c) const;
  int TextWidth(const char* text) const;
};

}  // namespace plaits

#endif  // PLAITS_DRIVERS_BRAINS_OLED_H_
