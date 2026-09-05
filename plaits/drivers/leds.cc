// Copyright 2016 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
// 
// See http://creativecommons.org/licenses/MIT/ for more information.
//
// -----------------------------------------------------------------------------
//
// Drivers for the column of LEDs.

#include "plaits/drivers/leds.h"

#include <algorithm>
#include <stdio.h>

#if defined(PLAITSHW_BRAINS)
#include <stm32h7xx.h>

// Verified Brains LED wiring:
//   PE6  = SPI4_MOSI / 74HC595 SER
//   PE12 = SPI4_SCK  / 74HC595 SRCLK
//   PE4  = 74HC595 RCLK (low while shifting, rising edge latches the frame)
//   PE11 = board enable/clear (held high)
//
// The port sends three bytes, MSB first, with SPI mode 0. It maps
// ten bicolour LEDs into the low 20 bits and leaves the unused high nibble set.

namespace {
constexpr uint32_t kLedDataPin = (1u << 6);   // PE6
constexpr uint32_t kLedClockPin = (1u << 12); // PE12
constexpr uint32_t kLedLatchPin = (1u << 4);  // PE4
constexpr uint32_t kLedEnablePin = (1u << 11); // PE11

inline void DelayLedClock() {
  // The SPI4 peripheral runs with a /32 baud prescaler. GPIO writes at
  // 400 MHz are otherwise too fast for the shift-register chain and PCB.
  for (volatile uint32_t i = 0; i < 32; ++i) {
    __NOP();
  }
}
}  // namespace

#else
#include <stm32f37x_conf.h>
#endif

namespace plaits {

using namespace std;

void Leds::Init() {
#if defined(PLAITSHW_BRAINS)
  // Enable GPIO clock.
  RCC->AHB4ENR |= RCC_AHB4ENR_GPIODEN | RCC_AHB4ENR_GPIOEEN;
  __DSB();

  // Direct GPIO bit-bang on the Brains LED pins.
  // PE6 = DATA, PE12 = CLOCK, PE4 = LATCH, PE11 = ENABLE/CLEAR held high.
  // PD0-PD3 are also driven low while initializing the LED/display
  // GPIO group; leaving them floating can enable stray LED outputs.
  GPIOD->MODER = (GPIOD->MODER & ~0xffu) | 0x55u;
  GPIOD->OSPEEDR = (GPIOD->OSPEEDR & ~0xffu) | 0xffu;
  GPIOD->OTYPER &= ~0x0fu;
  GPIOD->PUPDR &= ~0xffu;
  GPIOD->BSRR = 0x0fu << 16;

  GPIOE->MODER =
      (GPIOE->MODER & ~((3u << 8) | (3u << 12) | (3u << 22) | (3u << 24))) |
      (1u << 8) | (1u << 12) | (1u << 22) | (1u << 24);
  GPIOE->OSPEEDR =
      (GPIOE->OSPEEDR & ~((3u << 8) | (3u << 12) | (3u << 22) | (3u << 24))) |
      (3u << 8) | (3u << 12) | (3u << 22) | (3u << 24);
  GPIOE->OTYPER &= ~(kLedDataPin | kLedClockPin | kLedLatchPin | kLedEnablePin);
  GPIOE->PUPDR &= ~((3u << 8) | (3u << 12) | (3u << 22) | (3u << 24));

  GPIOE->BSRR = kLedEnablePin | kLedLatchPin;
  GPIOE->BSRR = (kLedDataPin | kLedClockPin) << 16;

  Clear();
#else
  const uint16_t kPinEnable = GPIO_Pin_7;

  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_GPIOF, ENABLE);
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_GPIOA, ENABLE);
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_SPI1, ENABLE);
  
  GPIO_InitTypeDef gpio_init;
  
  // SS
  gpio_init.GPIO_Mode = GPIO_Mode_OUT;
  gpio_init.GPIO_OType = GPIO_OType_PP;
  gpio_init.GPIO_Speed = GPIO_Speed_2MHz;
  gpio_init.GPIO_PuPd = GPIO_PuPd_NOPULL;
  gpio_init.GPIO_Pin = kPinEnable;
  GPIO_Init(GPIOF, &gpio_init);
  
  // MOSI
  gpio_init.GPIO_Mode = GPIO_Mode_AF;
  gpio_init.GPIO_OType = GPIO_OType_PP;
  gpio_init.GPIO_Speed = GPIO_Speed_2MHz;
  gpio_init.GPIO_PuPd = GPIO_PuPd_NOPULL;
  gpio_init.GPIO_Pin = GPIO_Pin_6;
  GPIO_Init(GPIOF, &gpio_init);
  GPIO_PinAFConfig(GPIOF, GPIO_PinSource6, GPIO_AF_5);

  // SCK
  gpio_init.GPIO_Mode = GPIO_Mode_AF;
  gpio_init.GPIO_OType = GPIO_OType_PP;
  gpio_init.GPIO_Speed = GPIO_Speed_2MHz;
  gpio_init.GPIO_PuPd = GPIO_PuPd_NOPULL;
  gpio_init.GPIO_Pin = GPIO_Pin_12;
  GPIO_Init(GPIOA, &gpio_init);
  GPIO_PinAFConfig(GPIOA, GPIO_PinSource12, GPIO_AF_6);
  
  // Initialize SPI
  SPI_InitTypeDef spi_init;
  spi_init.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
  spi_init.SPI_Mode = SPI_Mode_Master;
  spi_init.SPI_DataSize = SPI_DataSize_16b;
  spi_init.SPI_CPOL = SPI_CPOL_Low;
  spi_init.SPI_CPHA = SPI_CPHA_1Edge;
  spi_init.SPI_NSS = SPI_NSS_Soft;
  spi_init.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_256;
  spi_init.SPI_FirstBit = SPI_FirstBit_MSB;
  spi_init.SPI_CRCPolynomial = 7;
  SPI_Init(SPI1, &spi_init);
  SPI_Cmd(SPI1, ENABLE);
  Clear();
#endif
}

void Leds::Clear() {
  fill(&colors_[0], &colors_[kNumLEDs], LED_COLOR_OFF);
}

/* static */
const int Leds::led_map_[8] = {
  0, 1, 2, 3, 7, 6, 5, 4
};

void Leds::Write() {
#if defined(PLAITSHW_BRAINS)
  // Match the 24-bit LED frame. LEDs 0..3 occupy the last byte
  // shifted, LEDs 4..7 the middle byte. The first byte contains the two extra
  // Brains button LEDs (kept off here) and four unused outputs (kept high).
  uint8_t frame[3] = { 0xf0, 0x00, 0x00 };
  for (int i = 0; i < kNumLEDs; ++i) {
    const uint8_t bits =
        ((colors_[i] & LED_COLOR_RED) ? 1u : 0u) |
        ((colors_[i] & LED_COLOR_GREEN) ? 2u : 0u);
    frame[2 - (i >> 2)] |= bits << ((i & 3) << 1);
  }

  // PE4 stays high between frames. Its low-to-high transition after the last
  // clock is the 74HC595 storage-register latch edge.
  GPIOE->BSRR = kLedLatchPin << 16;
  for (int byte = 0; byte < 3; ++byte) {
    for (uint8_t mask = 0x80; mask; mask >>= 1) {
      GPIOE->BSRR = (frame[byte] & mask)
          ? kLedDataPin
          : (kLedDataPin << 16);
      DelayLedClock();
      GPIOE->BSRR = kLedClockPin;
      DelayLedClock();
      GPIOE->BSRR = kLedClockPin << 16;
      DelayLedClock();
    }
  }
  GPIOE->BSRR = kLedDataPin << 16;
  GPIOE->BSRR = kLedLatchPin | kLedEnablePin;
#else
  const uint16_t kPinEnable = GPIO_Pin_7;

  uint16_t leds_data = 0;
  for (int i = 0; i < kNumLEDs; ++i) {
    int j = led_map_[i];
    leds_data <<= 2;
    leds_data |= (colors_[j] & LED_COLOR_RED) ? 1 : 0;
    leds_data |= (colors_[j] & LED_COLOR_GREEN) ? 2 : 0;
  }
  GPIOF->BSRR = kPinEnable;
  __asm__("nop");
  GPIOF->BRR = kPinEnable;
  __asm__("nop");
  SPI1->DR = leds_data;
#endif
}

}  // namespace plaits
