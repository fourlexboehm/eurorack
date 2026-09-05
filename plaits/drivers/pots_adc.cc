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
// Drivers for the 12-bit ADC scanning pots.

#include "plaits/drivers/pots_adc.h"

#include <algorithm>

#if defined(PLAITSHW_BRAINS)
#include <stm32h7xx.h>
#else
#include <stm32f37x_conf.h>
#endif

namespace plaits {

using namespace std;

#if defined(PLAITSHW_BRAINS)

// Pots are read from the shared ADC1 13-channel DMA buffer (owned by cv_adc.cc).
// NOTE (live Brains bring-up):
// Mapping below reflects bench-verified logical control mapping from OLED ADC
extern volatile uint16_t g_adc1_dma_buffer[];
extern volatile uint16_t g_harmonics_pot_raw;

// Map PotsAdcChannel enum to DMA buffer index
static const int kPotsDmaIndex[POTS_ADC_CHANNEL_LAST] = {
  4,   // POTS_ADC_CHANNEL_FREQUENCY_POT       -> ADC index 4 (user verified)
  -1,  // POTS_ADC_CHANNEL_HARMONICS_POT       -> ADC3 CH0 (handled separately)
  0,   // POTS_ADC_CHANNEL_TIMBRE_POT          -> ADC index 0 (user verified)
  2,   // POTS_ADC_CHANNEL_MORPH_POT           -> ADC index 2 (user verified)
  1,   // POTS_ADC_CHANNEL_TIMBRE_ATTENUVERTER -> ADC index 1 (user verified)
  5,   // POTS_ADC_CHANNEL_FM_ATTENUVERTER     -> ADC index 5 (user verified)
  3,   // POTS_ADC_CHANNEL_MORPH_ATTENUVERTER  -> ADC index 3 (user verified)
};

void PotsAdc::Init() {
  fill(&values_[0], &values_[POTS_ADC_CHANNEL_LAST], 32768);
  // ADC hardware is initialized by CvAdc::Init() — nothing else needed here.
}

void PotsAdc::Convert() {
  // Read from shared ADC1 DMA buffer (16-bit unsigned).
  for (int i = 0; i < POTS_ADC_CHANNEL_LAST; ++i) {
    if (i == POTS_ADC_CHANNEL_HARMONICS_POT) {
      values_[i] = g_harmonics_pot_raw;
      continue;
    }
    int dma_index = kPotsDmaIndex[i];
    values_[i] = dma_index >= 0 ? g_adc1_dma_buffer[dma_index] : 32768;
  }
}

#else

void PotsAdc::Init() {
  // Enable ADC clock.
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC1, ENABLE);
  RCC_ADCCLKConfig(RCC_PCLK2_Div8);
  
  // Enable GPIO clock.
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_GPIOA, ENABLE);
  
  // Enable DMA1 clock.
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);
  
  DMA_InitTypeDef dma_init;
  ADC_InitTypeDef adc_init;
  GPIO_InitTypeDef gpio_init;
  
  // Configure the two analog inputs.
  gpio_init.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_2 | GPIO_Pin_3 | \
      GPIO_Pin_4 | GPIO_Pin_5 | GPIO_Pin_6;
  gpio_init.GPIO_PuPd = GPIO_PuPd_NOPULL;
  gpio_init.GPIO_OType = GPIO_OType_PP;
  gpio_init.GPIO_Mode = GPIO_Mode_AN;
  GPIO_Init(GPIOA, &gpio_init);

  // Use DMA to automatically copy ADC data register to values_ buffer.
  dma_init.DMA_PeripheralBaseAddr = (uint32_t)&ADC1->DR;
  dma_init.DMA_MemoryBaseAddr = (uint32_t)&values_[0];
  dma_init.DMA_DIR = DMA_DIR_PeripheralSRC;
  dma_init.DMA_BufferSize = POTS_ADC_CHANNEL_LAST;
  dma_init.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
  dma_init.DMA_MemoryInc = DMA_MemoryInc_Enable;
  dma_init.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;
  dma_init.DMA_MemoryDataSize = DMA_MemoryDataSize_HalfWord;
  dma_init.DMA_Mode = DMA_Mode_Circular;
  dma_init.DMA_Priority = DMA_Priority_High;
  dma_init.DMA_M2M = DMA_M2M_Disable;
  DMA_Init(DMA1_Channel1, &dma_init);
  DMA_Cmd(DMA1_Channel1, ENABLE);
  
  // Init ADC1.
  adc_init.ADC_ScanConvMode = ENABLE;
  adc_init.ADC_ContinuousConvMode = DISABLE;
  adc_init.ADC_ExternalTrigConv = ADC_ExternalTrigConv_None;
  adc_init.ADC_DataAlign = ADC_DataAlign_Left;
  adc_init.ADC_NbrOfChannel = POTS_ADC_CHANNEL_LAST;
  ADC_Init(ADC1, &adc_init);
  
  // Sample rate: 5.10 kHz > 4kHz
  // 72000 / 8 / ((12.5 + 239.5) * 7)
  ADC_RegularChannelConfig(ADC1, ADC_Channel_0, 1, ADC_SampleTime_239Cycles5);
  ADC_RegularChannelConfig(ADC1, ADC_Channel_2, 2, ADC_SampleTime_239Cycles5);
  ADC_RegularChannelConfig(ADC1, ADC_Channel_3, 3, ADC_SampleTime_239Cycles5);
  ADC_RegularChannelConfig(ADC1, ADC_Channel_1, 4, ADC_SampleTime_239Cycles5);
  ADC_RegularChannelConfig(ADC1, ADC_Channel_6, 5, ADC_SampleTime_239Cycles5);
  ADC_RegularChannelConfig(ADC1, ADC_Channel_5, 6, ADC_SampleTime_239Cycles5);
  ADC_RegularChannelConfig(ADC1, ADC_Channel_4, 7, ADC_SampleTime_239Cycles5);
  
  // Enable and calibrate ADC1.
  ADC_Cmd(ADC1, ENABLE);
  ADC_ResetCalibration(ADC1);
  while (ADC_GetResetCalibrationStatus(ADC1));
  ADC_StartCalibration(ADC1);
  while (ADC_GetCalibrationStatus(ADC1));
  ADC_DMACmd(ADC1, ENABLE);
  
  fill(&values_[0], &values_[POTS_ADC_CHANNEL_LAST], 32768);
  Convert();
}

void PotsAdc::Convert() {
  ADC_SoftwareStartConv(ADC1);
}

#endif  // PLAITSHW_BRAINS

}  // namespace plaits
