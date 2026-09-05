// SSD1306 OLED driver for Brains hardware (SPI2).

#include "plaits/drivers/brains_oled.h"

#if defined(PLAITSHW_BRAINS)

#include <string.h>

#include <stm32h7xx_hal.h>

#include "plaits/drivers/brains_font.h"

namespace plaits {

namespace {

const int kOledWidth = 128;
const int kOledHeight = 64;
const int kOledPageHeight = 8;
const int kOledPageCount = kOledHeight / kOledPageHeight;

// Pin assignments
const uint16_t kPinCS = GPIO_PIN_12;   // PB12 - Chip Select
const uint16_t kPinDC = GPIO_PIN_14;   // PB14 - Data/Command
const uint16_t kPinRST = GPIO_PIN_8;   // PD8  - Reset

uint8_t fb[kOledWidth * kOledHeight / 8];
SPI_HandleTypeDef hspi2 = {};
bool spi_initialized = false;

void ConfigureSpiHandle() {
  hspi2.Instance = SPI2;
  hspi2.Init.Mode = SPI_MODE_MASTER;
  hspi2.Init.Direction = SPI_DIRECTION_1LINE;
  hspi2.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi2.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi2.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi2.Init.NSS = SPI_NSS_SOFT;
  hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16;
  hspi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi2.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi2.Init.CRCPolynomial = 0x0;
  hspi2.Init.NSSPMode = SPI_NSS_PULSE_DISABLED;
  hspi2.Init.NSSPolarity = SPI_NSS_POLARITY_LOW;
  hspi2.Init.FifoThreshold = SPI_FIFO_THRESHOLD_01DATA;
  hspi2.Init.TxCRCInitializationPattern =
      SPI_CRC_INITIALIZATION_ALL_ZERO_PATTERN;
  hspi2.Init.RxCRCInitializationPattern =
      SPI_CRC_INITIALIZATION_ALL_ZERO_PATTERN;
  hspi2.Init.MasterSSIdleness = SPI_MASTER_SS_IDLENESS_00CYCLE;
  hspi2.Init.MasterInterDataIdleness = SPI_MASTER_INTERDATA_IDLENESS_00CYCLE;
  hspi2.Init.MasterReceiverAutoSusp = SPI_MASTER_RX_AUTOSUSP_DISABLE;
  hspi2.Init.MasterKeepIOState = SPI_MASTER_KEEP_IO_STATE_DISABLE;
  hspi2.Init.IOSwap = SPI_IO_SWAP_DISABLE;
}

bool InitSpi() {
  ConfigureSpiHandle();
  return HAL_SPI_Init(&hspi2) == HAL_OK;
}

bool RecoverSpi() {
  HAL_SPI_DeInit(&hspi2);
  return InitSpi();
}

bool WriteBytes(const uint8_t* data, size_t size) {
  if (!spi_initialized) {
    return false;
  }
  HAL_StatusTypeDef status = HAL_SPI_Transmit(
      &hspi2,
      const_cast<uint8_t*>(data),
      static_cast<uint16_t>(size),
      5);
  if (status == HAL_OK) {
    return true;
  }
  spi_initialized = RecoverSpi();
  return false;
}

}  // namespace

void BrainsOled::WriteCommand(uint8_t command) {
  if (!spi_initialized) {
    return;
  }
  HAL_GPIO_WritePin(GPIOB, kPinDC, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(GPIOB, kPinCS, GPIO_PIN_RESET);
  WriteBytes(&command, 1);
  HAL_GPIO_WritePin(GPIOB, kPinCS, GPIO_PIN_SET);
}

void BrainsOled::Init() {
  // SPI2 clock source
  RCC_PeriphCLKInitTypeDef periph_clk = {0};
  periph_clk.PeriphClockSelection = RCC_PERIPHCLK_SPI2;
  periph_clk.Spi123ClockSelection = RCC_SPI123CLKSOURCE_PLL;
  HAL_RCCEx_PeriphCLKConfig(&periph_clk);

  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_SPI2_CLK_ENABLE();

  // CS and DC pins (directly controlled)
  GPIO_InitTypeDef gpio = {0};
  gpio.Pin = kPinCS | kPinDC;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &gpio);

  // Reset pin
  gpio.Pin = kPinRST;
  HAL_GPIO_Init(GPIOD, &gpio);

  // SPI pins (SCK=PB13, MOSI=PB15)
  gpio.Pin = GPIO_PIN_13 | GPIO_PIN_15;
  gpio.Mode = GPIO_MODE_AF_PP;
  gpio.Speed = GPIO_SPEED_FREQ_HIGH;
  gpio.Alternate = GPIO_AF5_SPI2;
  HAL_GPIO_Init(GPIOB, &gpio);

  HAL_GPIO_WritePin(GPIOB, kPinCS, GPIO_PIN_SET);

  // Reset pulse
  HAL_GPIO_WritePin(GPIOD, kPinRST, GPIO_PIN_RESET);
  for (volatile int i = 0; i < 100000; ++i) {}
  HAL_GPIO_WritePin(GPIOD, kPinRST, GPIO_PIN_SET);
  for (volatile int i = 0; i < 100000; ++i) {}

  // SPI configuration
  spi_initialized = InitSpi();
  if (!spi_initialized) {
    return;
  }

  // SSD1306 initialization sequence
  WriteCommand(0xAE);  // Display off
  WriteCommand(0x00);  // Low column start
  WriteCommand(0x10);  // High column start
  WriteCommand(0x40);  // Start line 0
  WriteCommand(0x81);  // Contrast
  WriteCommand(0x80);
  WriteCommand(0xA1);  // Segment remap
  WriteCommand(0xC8);  // COM scan direction
  WriteCommand(0xA6);  // Normal display
  WriteCommand(0xA8);  // Multiplex ratio
  WriteCommand(0x3F);  // 64 lines
  WriteCommand(0xD3);  // Display offset
  WriteCommand(0x01);
  WriteCommand(0xD5);  // Clock divide
  WriteCommand(0x80);
  WriteCommand(0xD9);  // Pre-charge period
  WriteCommand(0xF1);
  WriteCommand(0xDA);  // COM pins config
  WriteCommand(0x12);
  WriteCommand(0xDB);  // VCOMH deselect
  WriteCommand(0x40);
  WriteCommand(0x20);  // Memory addressing mode
  WriteCommand(0x10);  // Page addressing
  WriteCommand(0x8D);  // Charge pump
  WriteCommand(0x14);  // Enable
  WriteCommand(0xA4);  // Display from RAM
  WriteCommand(0xA6);  // Normal (not inverted)
  WriteCommand(0xAF);  // Display on

  // Set column and page range
  WriteCommand(0x21);
  WriteCommand(0x00);
  WriteCommand(kOledWidth - 1);
  WriteCommand(0x22);
  WriteCommand(0x00);
  WriteCommand(kOledPageCount - 1);

  Clear();
  Update();
}

void BrainsOled::Clear() {
  memset(fb, 0, sizeof(fb));
}

void BrainsOled::Update() {
  if (!spi_initialized) {
    return;
  }

  HAL_GPIO_WritePin(GPIOB, kPinCS, GPIO_PIN_RESET);
  uint8_t* page = fb;
  for (int i = 0; i < kOledPageCount; ++i) {
    HAL_GPIO_WritePin(GPIOB, kPinDC, GPIO_PIN_RESET);
    uint8_t cmd[3] = { static_cast<uint8_t>(0xB0 + i), 0x10, 0x02 };
    if (!WriteBytes(cmd, sizeof(cmd))) {
      break;
    }
    HAL_GPIO_WritePin(GPIOB, kPinDC, GPIO_PIN_SET);
    if (!WriteBytes(page, kOledWidth)) {
      break;
    }
    page += kOledWidth;
  }
  HAL_GPIO_WritePin(GPIOB, kPinCS, GPIO_PIN_SET);
}

void BrainsOled::SetPixel(int x, int y, bool on) {
  if (x < 0 || x >= kOledWidth || y < 0 || y >= kOledHeight) {
    return;
  }
  uint8_t* cell = &fb[(y / 8) * kOledWidth + x];
  if (on) {
    *cell |= static_cast<uint8_t>(1u << (y & 7));
  } else {
    *cell &= static_cast<uint8_t>(~(1u << (y & 7)));
  }
}

int BrainsOled::CharWidth(int c) const {
  if (c < BrainsFont8.FirstAsciiCode) {
    c = BrainsFont8.FirstAsciiCode;
  }
  return BrainsFont8.GlyphWidth[c - BrainsFont8.FirstAsciiCode];
}

int BrainsOled::TextWidth(const char* text) const {
  int width = 0;
  for (const char* c = text; *c; ++c) {
    width += CharWidth(*c);
  }
  return width;
}

void BrainsOled::DrawText(int x, int y, const char* text) {
  for (const char* c = text; *c; ++c) {
    int glyph = *c;
    if (glyph < BrainsFont8.FirstAsciiCode) {
      glyph = BrainsFont8.FirstAsciiCode;
    }
    int stride = BrainsFont8.GlyphBytesWidth;
    const uint8_t* bitmap = &BrainsFont8.GlyphBitmaps[
        (glyph - BrainsFont8.FirstAsciiCode) * BrainsFont8.GlyphHeight * stride];
    int width = CharWidth(glyph);
    for (int j = 0; j < BrainsFont8.GlyphHeight; ++j) {
      for (int i = 0; i < width; ++i) {
        int bi = i >> 3;
        bool on = ((bitmap[bi] << (i & 7)) & 0x80) != 0;
        if (on) {
          SetPixel(x + i, y + j, true);
        }
      }
      bitmap += stride;
    }
    x += width;
  }
}

void BrainsOled::DrawTextRight(int y, const char* text) {
  int x = kOledWidth - TextWidth(text);
  if (x < 0) {
    x = 0;
  }
  DrawText(x, y, text);
}

void BrainsOled::DrawTextBottomCentered(const char* text) {
  const int y = kOledHeight - kOledPageHeight;
  memset(&fb[(kOledPageCount - 1) * kOledWidth], 0, kOledWidth);
  int width = TextWidth(text);
  int x = (kOledWidth - width) / 2;
  if (x < 0) {
    x = 0;
  }
  DrawText(x, y, text);
}

void BrainsOled::DrawWaveform(
    const int16_t* samples, size_t count, int y, int height) {
  if (!count || height <= 1) {
    return;
  }

  int32_t peak = 1;
  for (size_t i = 0; i < count; ++i) {
    int32_t sample = samples[i];
    if (sample < 0) {
      sample = -sample;
    }
    if (sample > peak) {
      peak = sample;
    }
  }

  const int mid = y + height / 2;
  const int x_scale = count > 1 ? static_cast<int>(count - 1) : 1;
  int previous_y = mid;

  for (size_t i = 0; i < count; ++i) {
    int x = static_cast<int>((i * (kOledWidth - 1)) / x_scale);
    int value = static_cast<int>((samples[i] * (height / 2 - 2)) / peak);
    int py = mid - value;
    if (py < y) {
      py = y;
    } else if (py >= y + height) {
      py = y + height - 1;
    }

    if (i) {
      int y0 = previous_y;
      int y1 = py;
      if (y0 > y1) {
        int t = y0;
        y0 = y1;
        y1 = t;
      }
      for (int yy = y0; yy <= y1; ++yy) {
        SetPixel(x, yy, true);
      }
    } else {
      SetPixel(x, py, true);
    }

    previous_y = py;
  }
}

}  // namespace plaits

#else

namespace plaits {

void BrainsOled::Init() {}
void BrainsOled::Clear() {}
void BrainsOled::DrawText(int, int, const char*) {}
void BrainsOled::DrawTextRight(int, const char*) {}
void BrainsOled::DrawTextBottomCentered(const char*) {}
void BrainsOled::DrawWaveform(const int16_t*, size_t, int, int) {}
void BrainsOled::Update() {}
void BrainsOled::WriteCommand(uint8_t) {}
void BrainsOled::SetPixel(int, int, bool) {}
int BrainsOled::CharWidth(int) const { return 0; }
int BrainsOled::TextWidth(const char*) const { return 0; }

}  // namespace plaits

#endif  // PLAITSHW_BRAINS
