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
// Drivers for the 16-bit SDADC scanning the CVs.

#include "plaits/drivers/cv_adc.h"

#if defined(PLAITSHW_BRAINS)
#include <stm32h7xx.h>
#else
#include <stm32f37x_conf.h>
#endif

namespace plaits {

#if defined(PLAITSHW_BRAINS)

// Hardware-verified ADC configuration:
// ADC1 single 13-channel regular sequence, continuous DMA.
// Sequence: PC0, PC1, PA0, PA1, PA2, PA3, PA4, PA6, PA7, PC4, PC5, PB0, PB1
// Channels: CH10, CH11, CH16, CH17, CH14, CH15, CH18, CH3, CH7, CH4, CH8, CH9, CH5
//
// DMA buffer indices:
//   [0] PC0 = FREQ pot       [4] PA2 = CV input     [9]  PC4 = attenuverter
//   [1] PC1 = HARM pot       [5] PA3 = CV input     [10] PC5 = attenuverter
//   [2] PA0 = TIMBRE pot     [6] PA4 = CV input     [11] PB0 = attenuverter
//   [3] PA1 = MORPH pot      [7] PA6 = CV input     [12] PB1 = attenuverter
//                             [8] PA7 = trigger/CV

#define BRAINS_ADC_TOTAL_CHANNELS 13

// Shared DMA buffer — also read by PotsAdc
volatile uint16_t g_adc1_dma_buffer[BRAINS_ADC_TOTAL_CHANNELS]
    __attribute__((section(".dma_buffer"), aligned(32)));

// Live harmonics pot raw value (ADC3 CH0), shared with PotsAdc.
volatile uint16_t g_harmonics_pot_raw = 32768;

// The Brains hardware exposes five dedicated jack-sense inputs through the
// same external mux. Values are 12-bit ADC samples left-aligned to 16 bits.
// Order: TRIGGER, LEVEL, TIMBRE, FM, MORPH.
volatile uint16_t g_jack_sense_values[5] = { 0, 0, 0, 0, 0 };

namespace {

const uint16_t kJackPatchedThreshold = 0xe000;

uint8_t adc3_sense_index = 0;
bool adc3_reading_harmonics = true;

inline void StartAdc3Conversion(uint32_t channel) {
  ADC3->SQR1 = channel << ADC_SQR1_SQ1_Pos;
  ADC3->ISR = ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_OVR;
  ADC3->CR |= ADC_CR_ADSTART;
}

inline void SelectJackSenseInput(uint8_t index) {
  // The hardware hosts a three-bit external mux on PD0..PD2. Its five
  // selector codes are 3..7; PD3 is the active-low mux enable.
  GPIOD->BSRR = (7u << 16);        // Clear selector bits.
  GPIOD->BSRR = index + 3u;        // Apply selector code.
  GPIOD->BSRR = (1u << (3 + 16));  // Enable mux (PD3 low).
}

}  // namespace

// ADC1 DMA index for each logical CV channel.
// NOTE: V/OCT is on ADC2 (PA5), so it uses -1 here and is filled separately.
// Live-confirmed:
// - MODEL CV      -> DMA index 6
// - HARMONICS CV  -> DMA index 7
// - MORPH CV      -> DMA index 8
// - FM CV         -> DMA index 9
// - TIMBRE CV     -> DMA index 10
// - LEVEL CV      -> DMA index 11
// - TRIGGER       -> DMA index 12
static const int kCvDmaIndex[CV_ADC_CHANNEL_LAST] = {
  6,   // CV_ADC_CHANNEL_MODEL
  -1,  // CV_ADC_CHANNEL_V_OCT     (ADC2 CH19 / PA5)
  9,   // CV_ADC_CHANNEL_FM
  7,   // CV_ADC_CHANNEL_HARMONICS
  10,  // CV_ADC_CHANNEL_TIMBRE
  8,   // CV_ADC_CHANNEL_MORPH
  12,  // CV_ADC_CHANNEL_TRIGGER
  11,  // CV_ADC_CHANNEL_LEVEL
};

static inline void StartAdc2VoctContinuous() {
  ADC2->SQR1 = (19u << ADC_SQR1_SQ1_Pos);
  ADC2->SQR2 = 0;
  ADC2->SQR3 = 0;
  ADC2->ISR = ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_OVR;
  ADC2->CR |= ADC_CR_ADSTART;
}

void CvAdc::Init() {
  for (int i = 0; i < CV_ADC_CHANNEL_LAST; ++i) {
    // On Brains, keep direct indexing in values_ to avoid double-remapping.
    channel_map_[i] = i;
    values_[i] = 0;
  }
  adc2_value_ = 0;

  // Enable clocks
  RCC->AHB4ENR |= RCC_AHB4ENR_GPIOAEN | RCC_AHB4ENR_GPIOBEN |
                  RCC_AHB4ENR_GPIOCEN | RCC_AHB4ENR_GPIODEN |
                  RCC_AHB4ENR_ADC3EN;
  RCC->AHB1ENR |= RCC_AHB1ENR_DMA1EN | RCC_AHB1ENR_ADC12EN;
  __DSB();

  // Reset ADC1/2
  RCC->AHB1RSTR |= RCC_AHB1RSTR_ADC12RST;
  __DSB();
  RCC->AHB1RSTR &= ~RCC_AHB1RSTR_ADC12RST;
  RCC->AHB4RSTR |= RCC_AHB4RSTR_ADC3RST;
  __DSB();
  RCC->AHB4RSTR &= ~RCC_AHB4RSTR_ADC3RST;
  __DSB();

  // Configure analog pins
  GPIOA->MODER |= 0x0000FFFF;   // PA0-PA7 analog
  GPIOB->MODER |= 0x0000000F;   // PB0-PB1 analog
  GPIOC->MODER |= (3u << 0) | (3u << 2) | (3u << 4) |
                  (3u << 8) | (3u << 10);  // PC0,PC1,PC2,PC4,PC5
  // Stock jack-sense mux control: PD0..PD2 select, PD3 active-low enable.
  GPIOD->MODER = (GPIOD->MODER & ~0xffu) | 0x55u;
  GPIOD->OTYPER &= ~0x0fu;
  GPIOD->PUPDR &= ~0xffu;
  GPIOD->BSRR = 0x0fu << 16;

  // ADC1 voltage regulator
  ADC1->CR &= ~ADC_CR_DEEPPWD;
  ADC1->CR |= ADC_CR_ADVREGEN;
  for (volatile int i = 0; i < 100000; ++i) { __NOP(); }

  // ADC clock
  ADC12_COMMON->CCR = (3 << ADC_CCR_CKMODE_Pos);

  // Calibrate
  ADC1->CR &= ~ADC_CR_ADCALDIF;
  ADC1->CR |= ADC_CR_ADCAL;
  while (ADC1->CR & ADC_CR_ADCAL);

  // Configure: 16-bit, DMA circular, continuous, overwrite on overrun
  ADC1->CFGR = ADC_CFGR_DMNGT_0 | ADC_CFGR_DMNGT_1 |
               ADC_CFGR_OVRMOD | ADC_CFGR_CONT;
  ADC1->CFGR2 = 0;

  // Sample time: 640.5 cycles for all channels
  ADC1->SMPR1 = 0x3FFFFFFF;
  ADC1->SMPR2 = 0x07FFFFFF;

  // Preselect all channels used by the regular scan sequence.
  ADC1->PCSEL = ADC_PCSEL_PCSEL_3  | ADC_PCSEL_PCSEL_4  |
                ADC_PCSEL_PCSEL_5  | ADC_PCSEL_PCSEL_7  |
                ADC_PCSEL_PCSEL_8  | ADC_PCSEL_PCSEL_9  |
                ADC_PCSEL_PCSEL_10 | ADC_PCSEL_PCSEL_11 |
                ADC_PCSEL_PCSEL_14 | ADC_PCSEL_PCSEL_15 |
                ADC_PCSEL_PCSEL_16 | ADC_PCSEL_PCSEL_17 |
                ADC_PCSEL_PCSEL_18;

  // 13-channel regular sequence (confirmed from live SQR registers)
  ADC1->SQR1 = (12 << ADC_SQR1_L_Pos) |          // 13 conversions
               (10 << ADC_SQR1_SQ1_Pos) |         // PC0
               (11 << ADC_SQR1_SQ2_Pos) |         // PC1
               (16 << ADC_SQR1_SQ3_Pos) |         // PA0
               (17 << ADC_SQR1_SQ4_Pos);          // PA1

  ADC1->SQR2 = (14 << ADC_SQR2_SQ5_Pos) |         // PA2
               (15 << ADC_SQR2_SQ6_Pos) |         // PA3
               (18 << ADC_SQR2_SQ7_Pos) |         // PA4
               (3  << ADC_SQR2_SQ8_Pos) |         // PA6
               (7  << ADC_SQR2_SQ9_Pos);          // PA7

  ADC1->SQR3 = (4  << ADC_SQR3_SQ10_Pos) |        // PC4
               (8  << ADC_SQR3_SQ11_Pos) |        // PC5
               (9  << ADC_SQR3_SQ12_Pos) |        // PB0
               (5  << ADC_SQR3_SQ13_Pos);         // PB1

  // DMA1 Stream0 for ADC1 (DMAMUX req 9)
  DMAMUX1_Channel0->CCR = 9;

  DMA1_Stream0->CR = 0;
  while (DMA1_Stream0->CR & DMA_SxCR_EN);
  DMA1->LIFCR = DMA_LIFCR_CTCIF0 | DMA_LIFCR_CHTIF0 |
                DMA_LIFCR_CTEIF0 | DMA_LIFCR_CDMEIF0 |
                DMA_LIFCR_CFEIF0;

  DMA1_Stream0->PAR  = (uint32_t)&ADC1->DR;
  DMA1_Stream0->M0AR = (uint32_t)g_adc1_dma_buffer;
  DMA1_Stream0->NDTR = BRAINS_ADC_TOTAL_CHANNELS;

  DMA1_Stream0->CR = DMA_SxCR_CIRC | DMA_SxCR_MINC |
                     (1u << DMA_SxCR_PSIZE_Pos) |
                     (1u << DMA_SxCR_MSIZE_Pos) |
                     (2u << DMA_SxCR_PL_Pos);

  DMA1_Stream0->CR |= DMA_SxCR_EN;

  ADC1->CR |= ADC_CR_ADEN;
  while (!(ADC1->ISR & ADC_ISR_ADRDY));

  ADC1->CR |= ADC_CR_ADSTART;

  // ADC2: single-channel continuous conversion (CH19 / PA5)
  ADC2->CR &= ~ADC_CR_DEEPPWD;
  ADC2->CR |= ADC_CR_ADVREGEN;
  for (volatile int i = 0; i < 100000; ++i) { __NOP(); }

  ADC2->CR &= ~ADC_CR_ADCALDIF;
  ADC2->CR |= ADC_CR_ADCAL;
  while (ADC2->CR & ADC_CR_ADCAL);

  ADC2->CFGR = ADC_CFGR_OVRMOD | ADC_CFGR_CONT;
  ADC2->CFGR2 = 0;
  ADC2->SMPR1 = 0x3FFFFFFF;
  ADC2->SMPR2 = 0x07FFFFFF;
  ADC2->PCSEL = 0x000FFFFFu;  // CH0..CH19
  ADC2->SQR1 = (19u << ADC_SQR1_SQ1_Pos);
  ADC2->SQR2 = 0;
  ADC2->SQR3 = 0;

  ADC2->CR |= ADC_CR_ADEN;
  while (!(ADC2->ISR & ADC_ISR_ADRDY));
  StartAdc2VoctContinuous();

  // ADC3 alternates CH0 (harmonics pot) with CH1 (output of the five-input
  // jack-sense mux). Samples are 12-bit left-aligned to 16 bits.
  ADC3->CR &= ~ADC_CR_DEEPPWD;
  ADC3->CR |= ADC_CR_ADVREGEN;
  for (volatile int i = 0; i < 100000; ++i) { __NOP(); }

  ADC3_COMMON->CCR = (3 << ADC_CCR_CKMODE_Pos);

  ADC3->CR &= ~ADC_CR_ADCALDIF;
  ADC3->CR |= ADC_CR_ADCAL;
  while (ADC3->CR & ADC_CR_ADCAL);

  ADC3->CFGR = ADC_CFGR_OVRMOD | ADC_CFGR_RES_1;
  ADC3->CFGR2 = 0;
  ADC3->SMPR1 = 0x3FFFFFFF;
  ADC3->SMPR2 = 0x07FFFFFF;
  ADC3->PCSEL = (1u << 0) | (1u << 1);
  ADC3->SQR1 = 0;
  ADC3->SQR2 = 0;
  ADC3->SQR3 = 0;

  ADC3->CR |= ADC_CR_ADEN;
  while (!(ADC3->ISR & ADC_ISR_ADRDY));
  adc3_sense_index = 0;
  adc3_reading_harmonics = true;
  StartAdc3Conversion(0);
}

void CvAdc::DeInit() {
  ADC1->CR |= ADC_CR_ADSTP;
  while (ADC1->CR & ADC_CR_ADSTP);
  ADC1->CR &= ~ADC_CR_ADEN;
  while (ADC1->CR & ADC_CR_ADEN);
  DMA1_Stream0->CR &= ~DMA_SxCR_EN;
  ADC1->CR |= ADC_CR_DEEPPWD;

  ADC2->CR |= ADC_CR_ADSTP;
  while (ADC2->CR & ADC_CR_ADSTP);
  ADC2->CR &= ~ADC_CR_ADEN;
  while (ADC2->CR & ADC_CR_ADEN);
  ADC2->CR |= ADC_CR_DEEPPWD;

  ADC3->CR |= ADC_CR_ADSTP;
  while (ADC3->CR & ADC_CR_ADSTP);
  ADC3->CR &= ~ADC_CR_ADEN;
  while (ADC3->CR & ADC_CR_ADEN);
  ADC3->CR |= ADC_CR_DEEPPWD;
}

void CvAdc::Convert() {
  // Read latest ADC2 sample (CH19 / PA5).
  adc2_value_ = static_cast<int16_t>(ADC2->DR - 32768);

  // One ADC3 conversion is completed between UI/audio control ticks. This
  // keeps ISR load at zero while refreshing every sense input within 10 ms.
  if (ADC3->ISR & ADC_ISR_EOC) {
    const uint16_t value = static_cast<uint16_t>(ADC3->DR << 4);
    if (adc3_reading_harmonics) {
      g_harmonics_pot_raw = value;
      adc3_reading_harmonics = false;
      SelectJackSenseInput(adc3_sense_index);
      StartAdc3Conversion(1);
    } else {
      g_jack_sense_values[adc3_sense_index] = value;
      adc3_sense_index = (adc3_sense_index + 1) % 5;
      adc3_reading_harmonics = true;
      StartAdc3Conversion(0);
    }
  }

  for (int i = 0; i < CV_ADC_CHANNEL_LAST; ++i) {
    if (i == CV_ADC_CHANNEL_V_OCT) {
      values_[i] = adc2_value_;
      continue;
    }
    int dma_index = kCvDmaIndex[i];
    values_[i] = dma_index >= 0
        ? static_cast<int16_t>(g_adc1_dma_buffer[dma_index] - 32768)
        : 0;
  }
}

bool CvAdc::jack_patched(CvAdcChannel channel) const {
  int sense_index = -1;
  switch (channel) {
    case CV_ADC_CHANNEL_TRIGGER: sense_index = 0; break;
    case CV_ADC_CHANNEL_LEVEL: sense_index = 1; break;
    case CV_ADC_CHANNEL_TIMBRE: sense_index = 2; break;
    case CV_ADC_CHANNEL_FM: sense_index = 3; break;
    case CV_ADC_CHANNEL_MORPH: sense_index = 4; break;
    default: break;
  }
  return sense_index >= 0 &&
      g_jack_sense_values[sense_index] > kJackPatchedThreshold;
}

#else

struct ChannelConfiguration {
  CvAdcChannel map_to;
  uint32_t channel;
  GPIO_TypeDef* gpio;
  uint16_t pin;
};

struct ConverterConfiguration {
  SDADC_TypeDef* sdadc;
  DMA_Channel_TypeDef* dma_channel;
  int num_channels;
  ChannelConfiguration channel[3];
};

const ConverterConfiguration converter_configuration[3] = {
  {
    SDADC1, DMA2_Channel3, 3, {
      { CV_ADC_CHANNEL_TIMBRE, SDADC_Channel_4, GPIOB, GPIO_Pin_2 },
      { CV_ADC_CHANNEL_MODEL, SDADC_Channel_5, GPIOB, GPIO_Pin_1 },
      { CV_ADC_CHANNEL_TRIGGER, SDADC_Channel_6, GPIOB, GPIO_Pin_0 }
    }
  },
  {
    SDADC2, DMA2_Channel4, 2, {
      { CV_ADC_CHANNEL_FM, SDADC_Channel_7, GPIOE, GPIO_Pin_9 },
      { CV_ADC_CHANNEL_LEVEL, SDADC_Channel_8, GPIOE, GPIO_Pin_8 }
    }
  },
  {
    SDADC3, DMA2_Channel5, 3, {
      { CV_ADC_CHANNEL_HARMONICS, SDADC_Channel_6, GPIOD, GPIO_Pin_8 },
      { CV_ADC_CHANNEL_MORPH, SDADC_Channel_7, GPIOB, GPIO_Pin_15 },
      { CV_ADC_CHANNEL_V_OCT, SDADC_Channel_8, GPIOB, GPIO_Pin_14 }
    }
  },
};

void CvAdc::Init() {
  // Power all the SDADCs.
  RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR, ENABLE);
  PWR_SDADCAnalogCmd(PWR_SDADCAnalog_1, ENABLE);
  PWR_SDADCAnalogCmd(PWR_SDADCAnalog_2, ENABLE);
  PWR_SDADCAnalogCmd(PWR_SDADCAnalog_3, ENABLE);

  // Enable SDADC clock.
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_SDADC1, ENABLE);
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_SDADC2, ENABLE);
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_SDADC3, ENABLE);
  RCC_SDADCCLKConfig(RCC_SDADCCLK_SYSCLK_Div12);
  
  // Enable DMA2 clock.
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA2, ENABLE);
  
  // Enable GPIO clock.
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_GPIOB, ENABLE);
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_GPIOD, ENABLE);
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_GPIOE, ENABLE);
  
  // Init SDADC
  SDADC_VREFSelect(SDADC_VREF_Ext);
  
  DMA_InitTypeDef dma_init;
  GPIO_InitTypeDef gpio_init;
  SDADC_AINStructTypeDef sdadc_ain;
  
  // Fill structures with the settings common to all channels/pins.
  gpio_init.GPIO_PuPd = GPIO_PuPd_NOPULL;
  gpio_init.GPIO_OType = GPIO_OType_PP;
  gpio_init.GPIO_Mode = GPIO_Mode_AN;

  sdadc_ain.SDADC_InputMode = SDADC_InputMode_SEZeroReference;
  sdadc_ain.SDADC_Gain = SDADC_Gain_1;
  sdadc_ain.SDADC_CommonMode = SDADC_CommonMode_VDDA_2;
  sdadc_ain.SDADC_Offset = 0;
  
  int current_channel = 0;
  
  // Configure all SDADCs, all their input channels, and all the DMA channels.
  for (int i = 0; i < 3; ++i) {
    const ConverterConfiguration& config = converter_configuration[i];

    // Wait for SDADC to stabilize.
    SDADC_Cmd(config.sdadc, ENABLE);
    while (SDADC_GetFlagStatus(config.sdadc, SDADC_FLAG_STABIP) == SET);
  
    // Configure GPIO pins.
    for (int j = 0; j < config.num_channels; ++j) {
      gpio_init.GPIO_Pin = config.channel[j].pin;
      GPIO_Init(config.channel[j].gpio, &gpio_init);
    }
    
    // SDADC enters initialization mode.
    SDADC_InitModeCmd(config.sdadc, ENABLE);
    while (SDADC_GetFlagStatus(config.sdadc, SDADC_FLAG_INITRDY) == RESET);
    
    // Configure DMA to read injected values into a slice of the
    // values_ array.
    dma_init.DMA_PeripheralBaseAddr = (uint32_t)&(config.sdadc->JDATAR);
    dma_init.DMA_MemoryBaseAddr = (uint32_t)(&values_[current_channel]);
    dma_init.DMA_DIR = DMA_DIR_PeripheralSRC;
    dma_init.DMA_BufferSize = config.num_channels;
    dma_init.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    dma_init.DMA_MemoryInc = DMA_MemoryInc_Enable;
    dma_init.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;
    dma_init.DMA_MemoryDataSize = DMA_MemoryDataSize_HalfWord;
    dma_init.DMA_Mode = DMA_Mode_Circular;
    dma_init.DMA_Priority = DMA_Priority_High;
    dma_init.DMA_M2M = DMA_M2M_Disable;
    DMA_Init(config.dma_channel, &dma_init);

    // Create a configuration and assign it to all channels used by this SDADC.
    SDADC_AINInit(config.sdadc, SDADC_Conf_0, &sdadc_ain);
    uint32_t channels = 0;
    for (int j = 0; j < config.num_channels; ++j) {
      channel_map_[config.channel[j].map_to] = current_channel++;
      channels |= config.channel[j].channel;
      SDADC_ChannelConfig(
          config.sdadc, config.channel[j].channel, SDADC_Conf_0);
    }
    
    // Select injected channels.
    SDADC_InjectedChannelSelect(config.sdadc, channels);
    
    // Disable continuous mode - the conversions are restarted every time
    // we render a block of samples.
    SDADC_InjectedContinuousModeCmd(config.sdadc, DISABLE);
    
    // Terminate initialization sequence.
    SDADC_CalibrationSequenceConfig(config.sdadc, SDADC_CalibrationSequence_3);
    SDADC_InitModeCmd(config.sdadc, DISABLE);
    while (SDADC_GetFlagStatus(config.sdadc, SDADC_FLAG_INITRDY) == SET);
    
    // Run calibration sequence.
    SDADC_StartCalibration(config.sdadc);
    while (SDADC_GetFlagStatus(config.sdadc, SDADC_FLAG_EOCAL) == RESET);

    // Enable DMA.
    DMA_Cmd(config.dma_channel, ENABLE);
    SDADC_DMAConfig(config.sdadc, SDADC_DMATransfer_Injected, ENABLE);
  }
  Convert();
}

void CvAdc::DeInit() {
  for (int i = 0; i < 3; ++i) {
    const ConverterConfiguration& config = converter_configuration[i];
    SDADC_Cmd(config.sdadc, DISABLE);
    SDADC_DMAConfig(config.sdadc, SDADC_DMATransfer_Injected, DISABLE);
    DMA_Cmd(config.dma_channel, DISABLE);
  }
}

void CvAdc::Convert() {
  SDADC_SoftwareStartInjectedConv(SDADC1);
  SDADC_SoftwareStartInjectedConv(SDADC2);
  SDADC_SoftwareStartInjectedConv(SDADC3);
}

#endif  // PLAITSHW_BRAINS

}  // namespace plaits
