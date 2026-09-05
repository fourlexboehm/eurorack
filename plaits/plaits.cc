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

#if defined(PLAITSHW_BRAINS)
#include <stm32h7xx_hal.h>
#include "tusb.h"
#else
#include <stm32f37x_conf.h>
#endif

#include "plaits/drivers/audio_dac.h"
#if defined(PLAITSHW_BRAINS)
#include "plaits/drivers/usb_midi.h"
#endif
#if !defined(PLAITSHW_BRAINS)
#include "plaits/drivers/debug_pin.h"
#include "plaits/drivers/debug_port.h"
#endif

#include "plaits/dsp/dsp.h"
#if defined(PLAITSHW_BRAINS)
#include "plaits/dsp/poly_voice.h"
#endif
#include "plaits/dsp/voice.h"
#include "plaits/settings.h"
#include "plaits/ui.h"
#include "plaits/user_data.h"
#include "plaits/user_data_receiver.h"

using namespace plaits;
using namespace stm_audio_bootloader;
using namespace stmlib;

// #define PROFILE_INTERRUPT 1

const bool test_adc_noise = false;
#if defined(PLAITSHW_BRAINS)
const bool kBrainsEnableDisplayDiagnostic = true;
const bool kBrainsDisableSysTickDiagnostic = false;
const bool kBrainsForceSilenceDiagnostic = false;
const bool kBrainsForceSquareDiagnostic = false;
const bool kBrainsAlternateSquareAndVoiceDiagnostic = false;
const bool kBrainsMirrorMainOutToBothDacChannels = true;
// Digital headroom before the PCM5100 / output stage. Shift 1 was ~4x too hot
// and hard-clipped everything into a square. 3 matches the earlier bring-up.
const int kBrainsOutputAttenuationShift = 3;
const bool kBrainsForceHardcodedParams = false;
#endif

#if defined(PLAITSHW_BRAINS)
namespace plaits {
bool g_brains_show_audio_debug = false;
volatile uint32_t g_audio_last_cycles = 0;
volatile uint32_t g_audio_max_cycles = 0;
volatile uint32_t g_audio_over_budget_count = 0;
volatile uint32_t g_audio_callback_count = 0;
volatile int16_t g_brains_scope_frames[2][128];
volatile uint32_t g_brains_scope_ready_frame = 0;
}  // namespace plaits
#endif

AudioDac audio_dac;
#if !defined(PLAITSHW_BRAINS)
DebugPort debug_port;
#endif
Modulations modulations;
Patch patch;
Settings settings;
Ui ui;
UserData user_data;
UserDataReceiver user_data_receiver;
#if defined(PLAITSHW_BRAINS)
UsbMidi usb_midi;
PolyVoice poly_voice;
#else
Voice voice;
#endif

char shared_buffer[16384];
uint32_t test_ramp;

#if defined(PLAITSHW_BRAINS)
inline void RecordAudioCycles(uint32_t start_cycles) {
  const uint32_t elapsed_cycles = DWT->CYCCNT - start_cycles;
  g_audio_last_cycles = elapsed_cycles;
  ++g_audio_callback_count;
  if (elapsed_cycles > g_audio_max_cycles) {
    g_audio_max_cycles = elapsed_cycles;
  }
  if (elapsed_cycles > 120000u) {
    ++g_audio_over_budget_count;
  }
}

void CaptureScopeSamples(const AudioDac::Frame* output, size_t size) {
  static uint32_t decimation = 0;
  static uint32_t capture_index = 0;
  static int16_t capture_frame[128];
  for (size_t i = 0; i < size; ++i) {
    if (++decimation >= 32u) {
      decimation = 0;
      capture_frame[capture_index++] = output[i].l;
      if (capture_index >= 128u) {
        const uint32_t ready_frame = g_brains_scope_ready_frame & 1u;
        const uint32_t next_frame = ready_frame ^ 1u;
        for (size_t j = 0; j < 128; ++j) {
          g_brains_scope_frames[next_frame][j] = capture_frame[j];
        }
        __DMB();
        g_brains_scope_ready_frame = next_frame;
        capture_index = 0;
      }
    }
  }
}

#endif

// Default interrupt handlers.
extern "C" {

void NMI_Handler() { }
void HardFault_Handler() { while (1); }
void MemManage_Handler() { while (1); }
void BusFault_Handler() { while (1); }
void UsageFault_Handler() { while (1); }
void SVC_Handler() { }
void DebugMon_Handler() { }
void PendSV_Handler() { }
void __cxa_pure_virtual() { while (1); }

#if defined(PLAITSHW_BRAINS)
// SysTick handler - required for HAL_Delay to work
void SysTick_Handler() { HAL_IncTick(); }

// Clear spurious interrupts from uninitialized peripherals
void ADC_IRQHandler() { ADC1->ISR = ADC1->ISR; }
void ADC3_IRQHandler() { ADC3->ISR = ADC3->ISR; }
void BDMA_Channel1_IRQHandler() { BDMA_Channel1->CCR &= ~1; }
void BDMA_Channel2_IRQHandler() { BDMA_Channel2->CCR &= ~1; }
// DMA2_Stream1_IRQHandler is in audio_dac.cc (I2S3 audio output)
void DMA2_Stream0_IRQHandler() { DMA2->LIFCR = 0x3F; }
extern volatile uint32_t g_usb_midi_diag[16];
void OTG_FS_IRQHandler() {
  ++g_usb_midi_diag[15];
  tud_int_handler(0);
}
#endif

}

void FillBuffer(AudioDac::Frame* output, size_t size) {
#ifdef PROFILE_INTERRUPT
  TIC
#endif  // PROFILE_INTERRUPT

#if defined(PLAITSHW_BRAINS)
  const uint32_t start_cycles = DWT->CYCCNT;
#endif

#if !defined(PLAITSHW_BRAINS)
  IWDG_ReloadCounter();
#endif

  ui.Poll();

#if defined(PLAITSHW_BRAINS)
  MidiEvent midi_event;
  while (usb_midi.Dequeue(&midi_event)) {
    poly_voice.ProcessMidiEvent(midi_event);
  }
#endif

#if defined(PLAITSHW_BRAINS)
  if (kBrainsForceSilenceDiagnostic) {
    while (size--) {
      output->l = 0;
      output->r = 0;
      ++output;
    }
    RecordAudioCycles(start_cycles);
    return;
  }
  static uint32_t diagnostic_callback_counter = 0;
  const bool play_square =
      kBrainsForceSquareDiagnostic ||
      (kBrainsAlternateSquareAndVoiceDiagnostic &&
       ((diagnostic_callback_counter / 2000u) & 1u) == 0u);
  ++diagnostic_callback_counter;

  if (play_square) {
    // Transport test with a continuously varying waveform, no DSP involved.
    static uint32_t phase = 0;
    const uint32_t kIncrement = 39370534u;  // ~440 Hz @ 48 kHz
    for (size_t i = 0; i < size; ++i) {
      phase += kIncrement;
      uint32_t triangle = (phase & 0x80000000u) ? ~phase : phase;
      int16_t sample = static_cast<int16_t>(
          static_cast<int32_t>(triangle >> 16) - 16384);
      output[i].l = output[i].r = sample;
    }
    CaptureScopeSamples(output, size);
    RecordAudioCycles(start_cycles);
    return;
  }
#endif

  if (test_adc_noise) {
    static float note_lp = 0.0f;
    float note = modulations.note;
    ONE_POLE(note_lp, note, 0.0001f);
    float cents = (note - note_lp) * 100.0f;
    CONSTRAIN(cents, -8.0f, +8.0f);
    while (size--) {
      output->r = output->l = static_cast<int16_t>(cents * 4040.0f);
      ++output;
    }
  } else if (ui.test_mode()) {
    // 100 Hz ascending and descending ramps.
    while (size--) {
      output->l = ~test_ramp >> 16;
      output->r = test_ramp >> 16;
      test_ramp += 8947848;
      ++output;
    }
  } else {
    if (modulations.timbre_patched) {
      PacketDecoderState state = \
          user_data_receiver.Process(modulations.timbre);
      if (state == PACKET_DECODER_STATE_END_OF_TRANSMISSION) {
        if (user_data_receiver.progress() == 1.0f) {
#if defined(PLAITSHW_BRAINS)
          int slot = poly_voice.active_engine();
#else
          int slot = voice.active_engine();
#endif
          bool success = user_data.Save(user_data_receiver.rx_buffer(), slot);
          if (success) {
#if defined(PLAITSHW_BRAINS)
            poly_voice.ReloadUserData();
#else
            voice.ReloadUserData();
#endif
          } else {
            ui.DisplayDataTransferProgress(-1.0f);
          }
        }
        user_data_receiver.Reset();
      } else if (state == PACKET_DECODER_STATE_OK) {
        ui.DisplayDataTransferProgress(user_data_receiver.progress());
      } else if (state == PACKET_DECODER_STATE_ERROR_CRC) {
        ui.DisplayDataTransferProgress(-1.0f);
      }
    }
#if defined(PLAITSHW_BRAINS)
    if (kBrainsForceHardcodedParams) {
      // Simplest continuous voice path: FM with zero modulation index and no
      // feedback should collapse to a clean carrier.
      patch.engine = 10;
      patch.note = 60.0f;
      patch.harmonics = 0.0f;
      patch.timbre = 0.0f;
      patch.morph = 0.5f;
      patch.frequency_modulation_amount = 0.0f;
      patch.timbre_modulation_amount = 0.0f;
      patch.morph_modulation_amount = 0.0f;
      patch.decay = 0.5f;
      patch.lpg_colour = 0.5f;

      modulations.engine = 0.0f;
      modulations.note = 0.0f;
      modulations.frequency = 0.0f;
      modulations.harmonics = 0.0f;
      modulations.timbre = 0.0f;
      modulations.morph = 0.0f;
      modulations.trigger = 0.0f;
      modulations.level = 0.0f;
      modulations.frequency_patched = false;
      modulations.timbre_patched = false;
      modulations.morph_patched = false;
      modulations.trigger_patched = false;
      modulations.level_patched = false;
    }
#endif
#if defined(PLAITSHW_BRAINS)
    poly_voice.Render(patch, modulations, (Voice::Frame*)(output), size);
#else
    voice.Render(patch, modulations, (Voice::Frame*)(output), size);
#endif
#if defined(PLAITSHW_BRAINS)
    for (size_t i = 0; i < size; ++i) {
      output[i].l >>= kBrainsOutputAttenuationShift;
      output[i].r >>= kBrainsOutputAttenuationShift;
      if (kBrainsMirrorMainOutToBothDacChannels) {
        output[i].r = output[i].l;
      }
    }
    CaptureScopeSamples(output, size);
#endif
#if defined(PLAITSHW_BRAINS)
    ui.set_active_engine(poly_voice.active_engine());
#else
    ui.set_active_engine(voice.active_engine());
#endif
  }
  
#if !defined(PLAITSHW_BRAINS)
  if (debug_port.readable()) {
    uint8_t command = debug_port.Read();
    uint8_t response = ui.HandleFactoryTestingRequest(command);
    debug_port.Write(response);
  }
#endif
  
#ifdef PROFILE_INTERRUPT
  TOC
#endif  // PROFILE_INTERRUPT

#if defined(PLAITSHW_BRAINS)
  RecordAudioCycles(start_cycles);
#endif
}

void Init() {
#if defined(PLAITSHW_BRAINS)
  // Minimal init — set VTOR first, disable IRQs, then HAL
  SCB->VTOR = 0x24000000;
  __DSB();
  __ISB();

  // Keep I-cache enabled: this build runs code from AXI SRAM and the audio ISR
  // fires at 4 kHz, so turning it off makes xrun-style artifacts much more likely.
  SCB_EnableICache();

  // FPU: flush denormals to zero + default NaN mode.
  // Without this, decaying filters produce denormals that are ~100x slower.
  FPU->FPDSCR |= FPU_FPDSCR_FZ_Msk | FPU_FPDSCR_DN_Msk;
  uint32_t fpscr = __get_FPSCR();
  fpscr |= (1u << 24) | (1u << 25);  // FZ | DN
  __set_FPSCR(fpscr);

  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

  for (int i = 0; i < 8; i++) {
    NVIC->ICER[i] = 0xFFFFFFFF;
    NVIC->ICPR[i] = 0xFFFFFFFF;
  }

  // Kill ALL DMA channels left running by the previous firmware.
  // DMA engines run independently of the CPU — disabling IRQs doesn't stop them.
  RCC->AHB1ENR |= RCC_AHB1ENR_DMA1EN | RCC_AHB1ENR_DMA2EN;
  RCC->AHB4ENR |= RCC_AHB4ENR_BDMAEN;
  __DSB();
  for (int i = 0; i < 8; i++) {
    // DMA1 streams
    (&DMA1_Stream0->CR)[i * (sizeof(DMA_Stream_TypeDef)/4)] &= ~DMA_SxCR_EN;
    // DMA2 streams
    (&DMA2_Stream0->CR)[i * (sizeof(DMA_Stream_TypeDef)/4)] &= ~DMA_SxCR_EN;
    // BDMA channels
    (&BDMA_Channel0->CCR)[i * (sizeof(BDMA_Channel_TypeDef)/4)] &= ~1u;
  }
  // Wait for all streams to actually stop
  __DSB();

  HAL_Init();

  // Configure system clocks
  {
    HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

    // Brains has a confirmed 8 MHz crystal. Use HSE rather than HSI so the
    // PCM5100A bit clock is derived from a stable reference.
    // Pre-enable PLL1Q output for I2S clock (must be done before PLL starts)
    __HAL_RCC_PLLCLKOUT_ENABLE(RCC_PLL1_DIVQ);

    RCC_OscInitTypeDef osc = {0};
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState = RCC_HSE_ON;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM = 4;   // HSE=8MHz / 4 = 2MHz to PLL
    osc.PLL.PLLN = 400; // VCO = 2MHz * 400 = 800MHz
    osc.PLL.PLLP = 2;   // SYSCLK = 800/2 = 400MHz
    osc.PLL.PLLQ = 4;   // PLL1Q = 800/4 = 200MHz (for SPI/I2S)
    osc.PLL.PLLR = 2;
    osc.PLL.PLLRGE = RCC_PLL1VCIRANGE_2;  // 2-4MHz input range
    osc.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
    osc.PLL.PLLFRACN = 0;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
      while (1) { }
    }

    RCC_ClkInitTypeDef clk = {0};
    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                  | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2
                  | RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.SYSCLKDivider = RCC_SYSCLK_DIV1;
    clk.AHBCLKDivider = RCC_HCLK_DIV2;
    clk.APB3CLKDivider = RCC_APB3_DIV2;
    clk.APB1CLKDivider = RCC_APB1_DIV2;
    clk.APB2CLKDivider = RCC_APB2_DIV2;
    clk.APB4CLKDivider = RCC_APB4_DIV2;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK) {
      while (1) { }
    }

    // Configure SPI1/2/3 clock source from PLL1Q (200MHz) for I2S3 audio
    RCC_PeriphCLKInitTypeDef periph = {0};
    periph.PeriphClockSelection = RCC_PERIPHCLK_SPI123;
    periph.Spi123ClockSelection = RCC_SPI123CLKSOURCE_PLL;
    if (HAL_RCCEx_PeriphCLKConfig(&periph) != HAL_OK) {
      while (1) { }
    }
  }
#else
  NVIC_SetVectorTable(NVIC_VectTab_FLASH, 0x8000);
  IWDG_WriteAccessCmd(IWDG_WriteAccess_Enable);
  IWDG_SetPrescaler(IWDG_Prescaler_16);
#endif
  
  BufferAllocator allocator(shared_buffer, 16384);
#if defined(PLAITSHW_BRAINS)
  poly_voice.Init();
#else
  voice.Init(&allocator);
#endif
  user_data_receiver.Init(
      (uint8_t*)(&shared_buffer[16384 - UserData::SIZE]),
      UserData::SIZE);

  volatile size_t counter = 1000000;
  while (counter--) {
  }

#ifdef PROFILE_INTERRUPT
  settings.Init();
#if !defined(PLAITSHW_BRAINS)
  DebugPin::Init();
#endif
#else
  bool freshly_baked = !settings.Init();
  if (freshly_baked) {
#if !defined(PLAITSHW_BRAINS)
    debug_port.Init();
#endif
  }
#endif  // PROFILE_INTERRUPT

  ui.Init(&patch, &modulations, &settings);

#if defined(PLAITSHW_BRAINS)
  if (kBrainsDisableSysTickDiagnostic) {
    // HAL_Init enables a 1 kHz SysTick. The pure transport test does not use
    // HAL timing after clock setup, so remove it from the runtime equation.
    SysTick->CTRL = 0;
    SysTick->LOAD = 0;
    SysTick->VAL = 0;
  }
#endif

  audio_dac.Init(48000, kBlockSize);
#if defined(PLAITSHW_BRAINS)
  usb_midi.Init();
#endif

#if defined(PLAITSHW_BRAINS)
  if (!kBrainsDisableSysTickDiagnostic) {
    HAL_NVIC_SetPriority(SysTick_IRQn, 1, 0);
  }
#endif

  audio_dac.Start(&FillBuffer);
#if !defined(PLAITSHW_BRAINS)
  IWDG_Enable();
#endif
}

int main(void) {
  Init();
  while (1) {
#if defined(PLAITSHW_BRAINS)
    usb_midi.Poll();
    if (kBrainsEnableDisplayDiagnostic) {
      ui.UpdateDisplay();
    } else {
      __NOP();
    }
#else
    __NOP();
#endif
  }
}
