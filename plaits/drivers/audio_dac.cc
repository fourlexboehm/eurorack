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
// Drivers for the PCM5100 DAC.
// Original Plaits: SPI2/I2S on PA8/PA10/PA11 (F373)
// Brains: SPI3/I2S3 on PA15(WS)/PC10(CK)/PC12(SD) (H750)
// Hardware-verified: SAI is NOT used; audio goes through SPI3/I2S3.

#include "plaits/drivers/audio_dac.h"

#if defined(PLAITSHW_BRAINS)
#include <string.h>
#include <stm32h7xx.h>
#include <stm32h7xx_hal.h>
#else
#include <stm32f37x_conf.h>
#endif

namespace plaits {

/* static */
AudioDac* AudioDac::instance_;

#if defined(PLAITSHW_BRAINS)

// -----------------------------------------------------------------------------
// STM32H750 implementation using SPI3/I2S3
// Confirmed pins from live hardware: PA15=WS, PC10=CK, PC12=SD
// DMA: DMA2 Stream1, DMAMUX1 Channel9, request 62 (SPI3_TX)
// -----------------------------------------------------------------------------

static I2S_HandleTypeDef hi2s_tx;

// CPU-side stereo frames (what FillBuffer / OLED scope use).
static AudioDac::Frame render_buffer[kMaxCodecBlockSize * 2];

// The DAC interface expects each 32-bit channel slot as two DMA halfwords:
// [signed 16-bit sample, zero padding]. On little-endian ARM this is a 32-bit
// word with the sample in the low half.
static uint32_t wire_buffer[kMaxCodecBlockSize * 2 * 2]
    __attribute__((section(".dma_buffer"), aligned(32)));

static void PackToWire(const AudioDac::Frame* in, uint32_t* out, size_t n) {
  while (n--) {
    *out++ = static_cast<uint16_t>(in->l);
    *out++ = static_cast<uint16_t>(in->r);
    ++in;
  }
}

// DMA runtime diagnostics (read via debugger).
volatile uint32_t g_dma2_irq_count = 0;
volatile uint32_t g_dma2_ht_count = 0;
volatile uint32_t g_dma2_tc_count = 0;
volatile uint32_t g_dma2_both_flags_count = 0;
volatile uint32_t g_dma2_error_flags_count = 0;
volatile uint32_t g_spi3_udr_count = 0;
volatile uint32_t g_spi3_ovr_count = 0;
volatile uint32_t g_spi3_tifre_count = 0;

void AudioDac::Init(int sample_rate, size_t block_size) {
  instance_ = this;
  block_size_ = block_size;
  callback_ = NULL;
  InitializeGPIO();
  InitializeAudioInterface(sample_rate);
  InitializeDMA(block_size);
}

void AudioDac::InitializeGPIO() {
  RCC->AHB4ENR |= RCC_AHB4ENR_GPIOAEN | RCC_AHB4ENR_GPIOCEN;
  __DSB();

  // PA15: AF6 = I2S3_WS (LRCK)
  GPIOA->MODER   = (GPIOA->MODER   & ~(3u << 30)) | (2u << 30);
  GPIOA->OTYPER  &= ~(1u << 15);
  GPIOA->OSPEEDR = (GPIOA->OSPEEDR & ~(3u << 30)) | (2u << 30);
  GPIOA->PUPDR   &= ~(3u << 30);
  GPIOA->AFR[1]  = (GPIOA->AFR[1]  & ~(0xFu << 28)) | (6u << 28);

  // PC10: AF6 = I2S3_CK (BCK)
  GPIOC->MODER   = (GPIOC->MODER   & ~(3u << 20)) | (2u << 20);
  GPIOC->OTYPER  &= ~(1u << 10);
  GPIOC->OSPEEDR = (GPIOC->OSPEEDR & ~(3u << 20)) | (2u << 20);
  GPIOC->PUPDR   &= ~(3u << 20);
  GPIOC->AFR[1]  = (GPIOC->AFR[1]  & ~(0xFu << 8))  | (6u << 8);

  // PC12: AF6 = I2S3_SD (DIN)
  GPIOC->MODER   = (GPIOC->MODER   & ~(3u << 24)) | (2u << 24);
  GPIOC->OTYPER  &= ~(1u << 12);
  GPIOC->OSPEEDR = (GPIOC->OSPEEDR & ~(3u << 24)) | (2u << 24);
  GPIOC->PUPDR   &= ~(3u << 24);
  GPIOC->AFR[1]  = (GPIOC->AFR[1]  & ~(0xFu << 16)) | (6u << 16);

  // PC7: AF6 = I2S3_MCK. The fitted DAC variant is clocked from MCK.
  GPIOC->MODER   = (GPIOC->MODER   & ~(3u << 14)) | (2u << 14);
  GPIOC->OTYPER  &= ~(1u << 7);
  GPIOC->OSPEEDR = (GPIOC->OSPEEDR & ~(3u << 14)) | (2u << 14);
  GPIOC->PUPDR   &= ~(3u << 14);
  GPIOC->AFR[0]  = (GPIOC->AFR[0]  & ~(0xFu << 28)) | (6u << 28);
}

void AudioDac::InitializeAudioInterface(int sample_rate) {
  // Enable SPI3 clock and hard-reset the peripheral
  RCC->APB1LENR |= RCC_APB1LENR_SPI3EN;
  __DSB();
  RCC->APB1LRSTR |= RCC_APB1LRSTR_SPI3RST;
  __DSB();
  RCC->APB1LRSTR &= ~RCC_APB1LRSTR_SPI3RST;
  __DSB();

  // Ensure PLL1Q is enabled (I2S clock source)
  RCC->PLLCFGR |= RCC_PLLCFGR_DIVQ1EN;
  __DSB();

  memset(&hi2s_tx, 0, sizeof(hi2s_tx));
  hi2s_tx.Instance = SPI3;
  hi2s_tx.Init.Mode = I2S_MODE_MASTER_TX;
  hi2s_tx.Init.Standard = I2S_STANDARD_MSB;
  hi2s_tx.Init.DataFormat = I2S_DATAFORMAT_32B;
  hi2s_tx.Init.MCLKOutput = I2S_MCLKOUTPUT_ENABLE;
  hi2s_tx.Init.AudioFreq = sample_rate;
  hi2s_tx.Init.CPOL = I2S_CPOL_LOW;
  hi2s_tx.Init.FirstBit = I2S_FIRSTBIT_MSB;
  hi2s_tx.Init.WSInversion = I2S_WS_INVERSION_DISABLE;
  hi2s_tx.Init.Data24BitAlignment = I2S_DATA_24BIT_ALIGNMENT_LEFT;
  hi2s_tx.Init.MasterKeepIOState = I2S_MASTER_KEEP_IO_STATE_ENABLE;

  if (HAL_I2S_Init(&hi2s_tx) != HAL_OK) {
    while (1) { }
  }

  // Match the stock FIFO access width and two-halfword TX threshold.
  MODIFY_REG(SPI3->CFG1,
             SPI_CFG1_DSIZE | SPI_CFG1_FTHLV,
             (7u << SPI_CFG1_DSIZE_Pos) | (1u << SPI_CFG1_FTHLV_Pos));
}

void AudioDac::InitializeDMA(size_t block_size) {
  RCC->AHB1ENR |= RCC_AHB1ENR_DMA2EN;
  // D2 SRAM1/2 clocks (0x30000000) — required for .dma_buffer section.
  RCC->AHB2ENR |= RCC_AHB2ENR_D2SRAM1EN | RCC_AHB2ENR_D2SRAM2EN;
  __DSB();

  // DMAMUX1 Channel9 → DMA2 Stream1 → SPI3_TX (request 62)
  DMAMUX1_Channel9->CCR = 62;

  DMA2_Stream1->CR = 0;
  while (DMA2_Stream1->CR & DMA_SxCR_EN);

  DMA2->LIFCR = DMA_LIFCR_CTCIF1 | DMA_LIFCR_CHTIF1 |
                DMA_LIFCR_CTEIF1 | DMA_LIFCR_CDMEIF1 | DMA_LIFCR_CFEIF1;

  // Memory → peripheral, circular, halfword→halfword, high priority.
  DMA2_Stream1->CR = (1u << DMA_SxCR_DIR_Pos) |
                     DMA_SxCR_CIRC |
                     DMA_SxCR_MINC |
                     (1u << DMA_SxCR_PSIZE_Pos) |
                     (1u << DMA_SxCR_MSIZE_Pos) |
                     (2u << DMA_SxCR_PL_Pos) |
                     DMA_SxCR_TCIE |
                     DMA_SxCR_HTIE |
                     DMA_SxCR_TEIE |
                     DMA_SxCR_DMEIE;

  // Buffer a full four-halfword burst before feeding TXDR.
  DMA2_Stream1->FCR = DMA_SxFCR_DMDIS |
                      DMA_SxFCR_FTH |
                      DMA_SxFCR_FEIE;

  // 2 half-buffers * stereo * 2 halfwords per 32-bit channel slot.
  DMA2_Stream1->NDTR = block_size * 2 * 2 * 2;
  DMA2_Stream1->PAR  = (uint32_t)&SPI3->TXDR;
  DMA2_Stream1->M0AR = (uint32_t)wire_buffer;

  NVIC_SetPriority(DMA2_Stream1_IRQn, 0);
  NVIC_EnableIRQ(DMA2_Stream1_IRQn);
}

void AudioDac::Start(FillBufferCallback callback) {
  callback_ = callback;
  Fill(0);
  Fill(1);

  DMA2_Stream1->CR |= DMA_SxCR_EN;
  while (!(DMA2_Stream1->CR & DMA_SxCR_EN));

  SPI3->CFG1 |= SPI_CFG1_TXDMAEN;
  SPI3->CR1 |= SPI_CR1_SSI;
  SPI3->CR1 |= SPI_CR1_SPE;
  SPI3->CR1 |= SPI_CR1_CSTART;
}

void AudioDac::Stop() {
  SPI3->CR1 |= SPI_CR1_CSUSP;
  while (!(SPI3->SR & SPI_SR_SUSP));
  SPI3->CR1 &= ~SPI_CR1_SPE;

  DMA2_Stream1->CR &= ~DMA_SxCR_EN;
  while (DMA2_Stream1->CR & DMA_SxCR_EN);
}

void AudioDac::Fill(size_t offset) {
  if (callback_) {
    const size_t frame_offset = offset * block_size_;
    (*callback_)(&render_buffer[frame_offset], block_size_);
    PackToWire(&render_buffer[frame_offset],
               &wire_buffer[frame_offset * 2],
               block_size_);
    __DMB();
  }
}

#else

// -----------------------------------------------------------------------------
// Original STM32F373 implementation using SPI2/I2S
// -----------------------------------------------------------------------------

void AudioDac::Init(int sample_rate, size_t block_size) {
  instance_ = this;
  block_size_ = block_size;
  callback_ = NULL;
  InitializeGPIO();
  InitializeAudioInterface(sample_rate);
  InitializeDMA(block_size);
}

void AudioDac::InitializeGPIO() {
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_GPIOA, ENABLE);

  GPIO_InitTypeDef gpio_init;
  gpio_init.GPIO_Mode = GPIO_Mode_AF;
  gpio_init.GPIO_OType = GPIO_OType_PP;
  gpio_init.GPIO_Speed = GPIO_Speed_2MHz;
  gpio_init.GPIO_PuPd = GPIO_PuPd_NOPULL;
  gpio_init.GPIO_Pin = GPIO_Pin_8 | GPIO_Pin_10 | GPIO_Pin_11;
  GPIO_Init(GPIOA, &gpio_init);
  GPIO_PinAFConfig(GPIOA, GPIO_PinSource8, GPIO_AF_5);
  GPIO_PinAFConfig(GPIOA, GPIO_PinSource10, GPIO_AF_5);
  GPIO_PinAFConfig(GPIOA, GPIO_PinSource11, GPIO_AF_5);
}

void AudioDac::InitializeAudioInterface(int sample_rate) {
  RCC_APB1PeriphClockCmd(RCC_APB1Periph_SPI2, ENABLE);
  SPI_I2S_DeInit(SPI2);
  I2S_InitTypeDef i2s_init;
  i2s_init.I2S_Mode = I2S_Mode_MasterTx;
  i2s_init.I2S_Standard = I2S_Standard_Phillips;
  i2s_init.I2S_DataFormat = I2S_DataFormat_16b;
  i2s_init.I2S_MCLKOutput = I2S_MCLKOutput_Disable;
  i2s_init.I2S_AudioFreq = sample_rate;
  i2s_init.I2S_CPOL = I2S_CPOL_Low;
  I2S_Init(SPI2, &i2s_init);
  I2S_Cmd(SPI2, ENABLE);
}

void AudioDac::InitializeDMA(size_t block_size) {
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);

  DMA_Cmd(DMA1_Channel5, DISABLE);
  DMA_DeInit(DMA1_Channel5);

  DMA_InitTypeDef dma_init;
  dma_init.DMA_PeripheralBaseAddr = (uint32_t)&(SPI2->DR);
  dma_init.DMA_MemoryBaseAddr = (uint32_t)(&tx_dma_buffer_[0]);
  dma_init.DMA_DIR = DMA_DIR_PeripheralDST;
  dma_init.DMA_BufferSize = 2 * block_size * 2;  // 2 channels, 2 half blocks.
  dma_init.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
  dma_init.DMA_MemoryInc = DMA_MemoryInc_Enable;
  dma_init.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;
  dma_init.DMA_MemoryDataSize = DMA_MemoryDataSize_HalfWord;
  dma_init.DMA_Mode = DMA_Mode_Circular;
  dma_init.DMA_Priority = DMA_Priority_High;
  dma_init.DMA_M2M = DMA_M2M_Disable;
  DMA_Init(DMA1_Channel5, &dma_init);

  // Enable the interrupts: half transfer and transfer complete.
  DMA_ITConfig(DMA1_Channel5, DMA_IT_TC | DMA_IT_HT, ENABLE);

  // Enable the IRQ.
  NVIC_EnableIRQ(DMA1_Channel5_IRQn);

  SPI_I2S_DMACmd(SPI2, SPI_I2S_DMAReq_Tx, ENABLE);
}

void AudioDac::Start(FillBufferCallback callback) {
  callback_ = callback;
  DMA_Cmd(DMA1_Channel5, ENABLE);
}

void AudioDac::Stop() {
  DMA_Cmd(DMA1_Channel5, DISABLE);
}

void AudioDac::Fill(size_t offset) {
  (*callback_)(&tx_dma_buffer_[offset * block_size_], block_size_);
}

#endif  // PLAITSHW_BRAINS

}  // namespace plaits

extern "C" {

#if defined(PLAITSHW_BRAINS)

void DMA2_Stream1_IRQHandler(void) {
  uint32_t flags = DMA2->LISR;
  plaits::g_dma2_irq_count++;
  if ((flags & (DMA_LISR_TCIF1 | DMA_LISR_HTIF1)) ==
      (DMA_LISR_TCIF1 | DMA_LISR_HTIF1)) {
    plaits::g_dma2_both_flags_count++;
  }
  if (flags & (DMA_LISR_TEIF1 | DMA_LISR_DMEIF1 | DMA_LISR_FEIF1)) {
    plaits::g_dma2_error_flags_count++;
  }
  DMA2->LIFCR = DMA_LIFCR_CTCIF1 | DMA_LIFCR_CHTIF1 |
                DMA_LIFCR_CTEIF1 | DMA_LIFCR_CDMEIF1 | DMA_LIFCR_CFEIF1;

  plaits::AudioDac* dac = plaits::AudioDac::GetInstance();
  if (!dac) return;  // Fired before Init() — just clear flags and return

  if (flags & DMA_LISR_TCIF1) {
    plaits::g_dma2_tc_count++;
    dac->Fill(1);
  } else if (flags & DMA_LISR_HTIF1) {
    plaits::g_dma2_ht_count++;
    dac->Fill(0);
  }
}

#else

void DMA1_Channel5_IRQHandler(void) {
  uint32_t flags = DMA1->ISR;
  DMA1->IFCR = DMA1_FLAG_TC5 | DMA1_FLAG_HT5;
  if (flags & DMA1_FLAG_TC5) {
    plaits::AudioDac::GetInstance()->Fill(1);
  } else if (flags & DMA1_FLAG_HT5) {
    plaits::AudioDac::GetInstance()->Fill(0);
  }
}

#endif

}
