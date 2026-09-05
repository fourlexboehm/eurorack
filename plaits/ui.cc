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
// UI and CV processing ("controller" and "view")

#include "plaits/ui.h"

#include <algorithm>

#include "stmlib/dsp/dsp.h"
#include "stmlib/system/system_clock.h"
#include "plaits/resources.h"

#if defined(PLAITSHW_BRAINS)
#include <stm32h7xx_hal.h>
#include <stm32h7xx.h>
#include <stdio.h>

#include "plaits/drivers/brains_oled.h"
#endif

namespace plaits {
  
using namespace std;
using namespace stmlib;

extern bool g_brains_show_audio_debug;
extern volatile uint32_t g_audio_last_cycles;
extern volatile uint32_t g_audio_max_cycles;
extern volatile uint32_t g_audio_over_budget_count;
extern volatile uint32_t g_audio_callback_count;
extern volatile uint32_t g_dma2_both_flags_count;
extern volatile uint32_t g_dma2_error_flags_count;
extern volatile int16_t g_brains_scope_frames[2][128];
extern volatile uint32_t g_brains_scope_ready_frame;

static const int32_t kLongPressTime = 2000;

#if defined(PLAITSHW_BRAINS)
namespace {

BrainsOled brains_oled;

const char* kEngineLabels[kMaxEngines] = {
  "VA VCF",
  "PHASED",
  "6OP A",
  "6OP B",
  "6OP C",
  "WVTERR",
  "STRMCH",
  "CHIP",
  "VIRTUAL",
  "WSHAPE",
  "FM",
  "GRAIN",
  "ADDIT",
  "WAVTBL",
  "CHORD",
  "SPEECH",
  "SWARM",
  "NOISE",
  "PARTCL",
  "STRING",
  "MODAL",
  "BASSDR",
  "SNARE",
  "HIHAT",
};

const char* ModeLabel(UiMode mode) {
  switch (mode) {
    case UI_MODE_CALIBRATION_C1:
      return "CAL C1";
    case UI_MODE_CALIBRATION_C3:
      return "CAL C3";
    case UI_MODE_ERROR:
      return "ERROR";
    case UI_MODE_TEST:
      return "TEST";
    case UI_MODE_DISPLAY_ALTERNATE_PARAMETERS:
      return "ALT PRM";
    case UI_MODE_DISPLAY_OCTAVE:
      return "OCTAVE";
    case UI_MODE_DISPLAY_DATA_TRANSFER_PROGRESS:
      return "XFER";
    default:
      return NULL;
  }
}

int SixOpPatchIndex(float harmonics) {
  harmonics *= 1.02f;
  CONSTRAIN(harmonics, 0.0f, 1.0f);
  int index = static_cast<int>(harmonics * 32.0f);
  CONSTRAIN(index, 0, 31);
  return index;
}

void CopyTrimmedPatchLabel(
    const uint8_t* src,
    size_t src_size,
    char* dst,
    size_t dst_size) {
  if (!dst || !dst_size) {
    return;
  }

  size_t max_copy = min(src_size, dst_size - 1);
  for (size_t i = 0; i < max_copy; ++i) {
    uint8_t c = src[i] & 0x7f;
    dst[i] = (c >= 32 && c <= 126) ? static_cast<char>(c) : ' ';
  }
  dst[max_copy] = '\0';

  while (max_copy && dst[max_copy - 1] == ' ') {
    dst[--max_copy] = '\0';
  }
}

int BuildPatchLabel(
    const Patch& patch,
    const Modulations& modulations,
    UiMode mode,
    float data_transfer_progress,
    char* label,
    size_t label_size) {
  if (mode == UI_MODE_DISPLAY_DATA_TRANSFER_PROGRESS) {
    if (data_transfer_progress < 0.0f) {
      snprintf(label, label_size, "ERR");
      return -2;
    }
    if (data_transfer_progress >= 1.0f) {
      snprintf(label, label_size, "DONE");
      return 100;
    }
    int percent = static_cast<int>(data_transfer_progress * 100.0f + 0.5f);
    CONSTRAIN(percent, 0, 99);
    snprintf(label, label_size, "%02d%%", percent);
    return percent;
  }

  int engine = patch.engine;
  CONSTRAIN(engine, 0, kMaxEngines - 1);
  if (engine < 2 || engine > 4) {
    snprintf(label, label_size, "N/A");
    return -1;
  }

  const uint8_t* bank = fm_patches_table[engine - 2];
  if (!bank) {
    snprintf(label, label_size, "N/A");
    return -1;
  }

  float harmonics = patch.harmonics + modulations.harmonics;
  int patch_index = SixOpPatchIndex(harmonics);
  const uint8_t* patch_data = bank + patch_index * 128;
  CopyTrimmedPatchLabel(&patch_data[118], 10, label, label_size);

  if (!label[0]) {
    snprintf(label, label_size, "N/A");
  }
  return patch_index;
}

}  // namespace
#endif

void Ui::Init(Patch* patch, Modulations* modulations, Settings* settings) {
  patch_ = patch;
  modulations_ = modulations;
  settings_ = settings;

  cv_adc_.Init();
  pots_adc_.Init();
  leds_.Init();
  switches_.Init();

  ui_task_ = 0;
  mode_ = UI_MODE_NORMAL;
  
  octave_quantizer_.Init(9, 0.01f, false);
  
  LoadState();
  
  if (switches_.pressed_immediate(SWITCH_ROW_2)) {
    State* state = settings_->mutable_state();
    if (state->color_blind == 1) {
      state->color_blind = 0; 
    } else {
      state->color_blind = 1; 
    }
    settings_->SaveState();
    ignore_release_[0] = ignore_release_[1] = true;
  }
  
  // Bind pots to parameters.
  pots_[POTS_ADC_CHANNEL_FREQUENCY_POT].Init(
      &transposition_, &fine_tune_, 0.005f, 2.0f, -1.0f);
  pots_[POTS_ADC_CHANNEL_HARMONICS_POT].Init(
      &patch->harmonics, &octave_, 0.005f, 1.0f, 0.0f);
  pots_[POTS_ADC_CHANNEL_TIMBRE_POT].Init(
      &patch->timbre, &patch->lpg_colour, 0.01f, 1.0f, 0.0f);
  pots_[POTS_ADC_CHANNEL_MORPH_POT].Init(
      &patch->morph, &patch->decay, 0.01f, 1.0f, 0.0f);
  pots_[POTS_ADC_CHANNEL_TIMBRE_ATTENUVERTER].Init(
      &patch->timbre_modulation_amount, NULL, 0.005f, 2.0f, -1.0f);
  pots_[POTS_ADC_CHANNEL_FM_ATTENUVERTER].Init(
      &patch->frequency_modulation_amount, NULL, 0.005f, 2.0f, -1.0f);
  pots_[POTS_ADC_CHANNEL_MORPH_ATTENUVERTER].Init(
      &patch->morph_modulation_amount, NULL, 0.005f, 2.0f, -1.0f);

#if defined(PLAITSHW_BRAINS)
  // Ensure main pots start tracking immediately (no leftover Lock state).
  RealignPots();
#endif
  
  // Keep track of the agreement between the random sequence sent to the 
  // switch and the value read by the ADC.
  normalization_detection_count_ = 0;
  normalization_probe_state_ = 0;
  normalization_probe_.Init();
  fill(
      &normalization_detection_mismatches_[0],
      &normalization_detection_mismatches_[5],
      0);
  
  pwm_counter_ = 0;
  fill(&press_time_[0], &press_time_[SWITCH_LAST], 0);
  fill(&ignore_release_[0], &ignore_release_[SWITCH_LAST], false);
  
  active_engine_ = 0;
  cv_c1_ = 0.0f;
  pitch_lp_ = 0.0f;
  pitch_lp_calibration_ = 0.0f;
  data_transfer_progress_ = 0.0f;

#if defined(PLAITSHW_BRAINS)
  display_last_engine_ = -1;
  display_last_mode_ = -1;
  display_last_patch_index_ = -1;
  display_last_tick_ = 0;
  brains_oled.Init();
  brains_oled.Clear();
  brains_oled.Update();
#endif
}

void Ui::LoadState() {
  const State& state = settings_->state();
  patch_->engine = state.engine;
  patch_->lpg_colour = static_cast<float>(state.lpg_colour) / 256.0f;
  patch_->decay = static_cast<float>(state.decay) / 256.0f;
  octave_ = static_cast<float>(state.octave) / 256.0f;
  fine_tune_ = static_cast<float>(state.fine_tune) / 256.0f;
  enable_alt_navigation_ = state.engine < 8 || state.enable_alt_navigation;
}

void Ui::SaveState() {
  State* state = settings_->mutable_state();
  state->engine = patch_->engine;
  state->lpg_colour = static_cast<uint8_t>(patch_->lpg_colour * 256.0f);
  state->decay = static_cast<uint8_t>(patch_->decay * 256.0f);
  state->octave = static_cast<uint8_t>(octave_ * 256.0f);
  state->fine_tune = static_cast<uint8_t>(fine_tune_ * 256.0f);
  state->enable_alt_navigation = enable_alt_navigation_;
  settings_->SaveState();
}

uint32_t Ui::BankToColor(int bank, bool color_blind, int pwm_counter) {
  // pwm_counter is between 0 and 15
  if (color_blind) {
    return pwm_counter < (16 >> (2 * bank)) ? LED_COLOR_YELLOW : LED_COLOR_OFF;
  } else {
    uint32_t colors[3] = { LED_COLOR_YELLOW, LED_COLOR_GREEN, LED_COLOR_RED };
    return colors[bank];
  }
}

void Ui::UpdateLEDs() {
  leds_.Clear();
  ++pwm_counter_;

  int pwm_counter = pwm_counter_ & 15;
  int triangle = (pwm_counter_ >> 4) & 31;
  triangle = triangle < 16 ? triangle : 31 - triangle;

  switch (mode_) {
    case UI_MODE_NORMAL:
      {
        const bool color_blind = settings_->state().color_blind == 1;

        // Selected with the buttons
        const int selected_row = patch_->engine % 8;
        const int selected_bank = patch_->engine / 8;
        uint32_t selected_color = pwm_counter < triangle
            ? BankToColor(selected_bank, color_blind, pwm_counter)
            : LED_COLOR_OFF;

        // With the CV modulation applied
        const int active_row = active_engine_ % 8;
        const int active_bank = active_engine_ / 8;
        uint32_t active_color = BankToColor(
            active_bank, color_blind, pwm_counter);

        leds_.set(active_row, active_color);
        leds_.mask(selected_row, selected_color);
      }
      break;
    
    case UI_MODE_DISPLAY_ALTERNATE_PARAMETERS:
      {
        for (int parameter = 0; parameter < 2; ++parameter) {
          float value = parameter == 0
              ? patch_->lpg_colour
              : patch_->decay;
          value -= 0.001f;
          for (int i = 0; i < 4; ++i) {
            leds_.set(
                parameter * 4 + 3 - i,
                value * 64.0f > pwm_counter ? LED_COLOR_YELLOW : LED_COLOR_OFF);
            value -= 0.25f;
          }
        }
      }
      break;
      
    case UI_MODE_DISPLAY_DATA_TRANSFER_PROGRESS:
      {
        if (data_transfer_progress_ == 1.0f) {
          for (int i = 0; i < 8; ++i) {
            leds_.set(
                i, i == (triangle >> 1) ? LED_COLOR_OFF : LED_COLOR_GREEN);
          }
        } else if (data_transfer_progress_ < 0.0f) {
          for (int i = 0; i < 8; ++i) {
            leds_.set(
                i, pwm_counter < triangle ? LED_COLOR_RED : LED_COLOR_OFF);
          }
        } else {
          float value = data_transfer_progress_ - 0.001f;
          for (int i = 0; i < 8; ++i) {
            leds_.set(i, value * 128.0f > pwm_counter
                ? LED_COLOR_GREEN : LED_COLOR_OFF);
            value -= 0.125f;
          }
        }
      }
      if (pwm_counter_ > 3000) {
        mode_ = UI_MODE_NORMAL;
      }
      break;
    
    case UI_MODE_DISPLAY_OCTAVE:
      {
        int octave = static_cast<float>(octave_ * 11.0f);
        for (int i = 0; i < 8; ++i) {
          LedColor color = LED_COLOR_OFF;
          if (octave == 0) {
            color = i == (triangle >> 1) ? LED_COLOR_OFF : LED_COLOR_YELLOW;
          } else if (octave == 10) {
            color = LED_COLOR_YELLOW;
          } else if (octave == 9) {
            color = (i & 1) == ((triangle >> 3) & 1)
                ? LED_COLOR_OFF
                : LED_COLOR_YELLOW;
          } else {
            color = (octave - 1) == i ? LED_COLOR_YELLOW : LED_COLOR_OFF;
          }
          leds_.set(7 - i, color);
        }
      }
      break;
      
    case UI_MODE_CALIBRATION_C1:
      if (pwm_counter < triangle) {
        leds_.set(0, LED_COLOR_GREEN);
      }
      break;

    case UI_MODE_CALIBRATION_C3:
      if (pwm_counter < triangle) {
        leds_.set(0, LED_COLOR_YELLOW);
      }
      break;
    
    case UI_MODE_ERROR:
      if (pwm_counter < triangle) {
        for (int i = 0; i < kNumLEDs; ++i) {
          leds_.set(i, LED_COLOR_RED);
        }
      }
      break;

    case UI_MODE_TEST:
      {
        int color = (pwm_counter_ >> 10) % 3;
        for (int i = 0; i < kNumLEDs; ++i) {
          leds_.set(
              i, pwm_counter > ((triangle + (i * 2)) & 15)
                  ? (color == 0
                     ? LED_COLOR_GREEN
                      : (color == 1 ? LED_COLOR_YELLOW : LED_COLOR_RED))
                  : LED_COLOR_OFF);
        }
      }
      break;
      
  }
  leds_.Write();
}

void Ui::Navigate(int button) {
  ignore_release_[0] = ignore_release_[1] = true;
  RealignPots();
#if defined(PLAITSHW_BRAINS)
  int bank = patch_->engine / 8;
  int model = patch_->engine % 8;
  if (button == 0) {
    bank = (bank + 1) % 3;
  } else {
    model = (model + 1) % 8;
  }
  patch_->engine = bank * 8 + model;
#else
  if (enable_alt_navigation_) {
    uint8_t increment = button == 0 ? 23 : 1;
    patch_->engine = (patch_->engine + increment) % 24;
  } else {
    int new_bank = button + 1;
    int current_bank = patch_->engine / 8;
    int engine = patch_->engine % 8;
    int cycle = new_bank == current_bank ? 1 : 0;
    patch_->engine = new_bank * 8 + (engine + cycle) % 8;
  }
#endif
  
  SaveState();
}

void Ui::ReadSwitches() {
  switches_.Debounce();
  
  switch (mode_) {
    case UI_MODE_NORMAL:
      {
        for (int i = 0; i < SWITCH_LAST; ++i) {
          if (switches_.just_pressed(Switch(i))) {
            press_time_[i] = 0;
            ignore_release_[i] = false;
          }
          if (switches_.pressed(Switch(i))) {
            ++press_time_[i];
          } else {
            press_time_[i] = 0;
          }
        }
        
        // Hold a button while moving its associated pots to edit the hidden
        // parameters. On Brains, BANK + TIMBRE edits LPG colour and
        // BANK + MORPH edits envelope decay/ring time.
        if (switches_.just_pressed(Switch(0))) {
          pots_[POTS_ADC_CHANNEL_TIMBRE_POT].Lock();
          pots_[POTS_ADC_CHANNEL_MORPH_POT].Lock();
        }
        if (switches_.just_pressed(Switch(1))) {
          pots_[POTS_ADC_CHANNEL_FREQUENCY_POT].Lock();
          pots_[POTS_ADC_CHANNEL_HARMONICS_POT].Lock();
        }
        
        if (pots_[POTS_ADC_CHANNEL_MORPH_POT].editing_hidden_parameter() ||
            pots_[POTS_ADC_CHANNEL_TIMBRE_POT].editing_hidden_parameter()) {
          mode_ = UI_MODE_DISPLAY_ALTERNATE_PARAMETERS;
        }
        
        if (pots_[POTS_ADC_CHANNEL_HARMONICS_POT].editing_hidden_parameter() ||
            pots_[POTS_ADC_CHANNEL_FREQUENCY_POT].editing_hidden_parameter()) {
          mode_ = UI_MODE_DISPLAY_OCTAVE;
        }
        
        // Long, double press: enter calibration mode.
        if (press_time_[0] >= kLongPressTime &&
            press_time_[1] >= kLongPressTime) {
          press_time_[0] = press_time_[1] = 0;
          RealignPots();
          StartCalibration();
        }
        
        // Long press or actually editing any hidden parameter: display value
        // of hidden parameters.
        if (press_time_[0] >= kLongPressTime && !press_time_[1]) {
          press_time_[0] = press_time_[1] = 0;
          mode_ = UI_MODE_DISPLAY_ALTERNATE_PARAMETERS;
        }
        if (press_time_[1] >= kLongPressTime && !press_time_[0]) {
          press_time_[0] = press_time_[1] = 0;
          mode_ = UI_MODE_DISPLAY_OCTAVE;
        }

#if !defined(PLAITSHW_BRAINS)
        if ((switches_.released(Switch(0)) && !ignore_release_[0] &&
             press_time_[1] > 0) ||
            (switches_.released(Switch(1)) && !ignore_release_[1] &&
             press_time_[0] > 0)) {
          ignore_release_[0] = ignore_release_[1] = true;
          RealignPots();
          enable_alt_navigation_ = !enable_alt_navigation_;
          SaveState();
        } else if (switches_.released(Switch(0)) && !ignore_release_[0]) {
          Navigate(0);
        } else if (switches_.released(Switch(1)) && !ignore_release_[1]) {
          Navigate(1);
        }
#else
        // Brains uses dedicated BANK and MODEL navigation buttons.
        if (switches_.released(Switch(0)) && !ignore_release_[0]) {
          Navigate(0);
        } else if (switches_.released(Switch(1)) && !ignore_release_[1]) {
          Navigate(1);
        }
#endif
      }
      break;
      
    case UI_MODE_DISPLAY_ALTERNATE_PARAMETERS:
    case UI_MODE_DISPLAY_OCTAVE:
      for (int i = 0; i < SWITCH_LAST; ++i) {
        if (switches_.released(Switch(i))) {
          pots_[POTS_ADC_CHANNEL_TIMBRE_POT].Unlock();
          pots_[POTS_ADC_CHANNEL_MORPH_POT].Unlock();
          pots_[POTS_ADC_CHANNEL_HARMONICS_POT].Unlock();
          pots_[POTS_ADC_CHANNEL_FREQUENCY_POT].Unlock();
          press_time_[i] = 0;
          mode_ = UI_MODE_NORMAL;
        }
      }
      break;
    
    case UI_MODE_DISPLAY_DATA_TRANSFER_PROGRESS:
      break;
    
    case UI_MODE_CALIBRATION_C1:
      for (int i = 0; i < SWITCH_LAST; ++i) {
        if (switches_.just_pressed(Switch(i))) {
          press_time_[i] = 0;
          ignore_release_[i] = true;
          CalibrateC1();
          break;
        }
      }
      break;
      
    case UI_MODE_CALIBRATION_C3:
      for (int i = 0; i < SWITCH_LAST; ++i) {
        if (switches_.just_pressed(Switch(i))) {
          press_time_[i] = 0;
          ignore_release_[i] = true;
          CalibrateC3();
          break;
        }
      }
      break;

    case UI_MODE_TEST:
    case UI_MODE_ERROR:
      for (int i = 0; i < SWITCH_LAST; ++i) {
        if (switches_.just_pressed(Switch(i))) {
          press_time_[i] = 0;
          ignore_release_[i] = true;
          mode_ = UI_MODE_NORMAL;
        }
      }
      break;
  }
}

void Ui::ProcessPotsHiddenParameters() {
  for (int i = 0; i < POTS_ADC_CHANNEL_LAST; ++i) {
    pots_[i].ProcessUIRate();
  }
}

/* static */
const CvAdcChannel Ui::normalized_channels_[] = {
  CV_ADC_CHANNEL_FM,
  CV_ADC_CHANNEL_TIMBRE,
  CV_ADC_CHANNEL_MORPH,
  CV_ADC_CHANNEL_TRIGGER,
  CV_ADC_CHANNEL_LEVEL,
};

void Ui::DetectNormalization() {
#if defined(PLAITSHW_BRAINS)
  // Brains hardware provides five dedicated ADC3 sense inputs classified
  // at 0xe000. Sense order is TRIGGER, LEVEL, TIMBRE, FM, MORPH.
  modulations_->frequency_patched = cv_adc_.jack_patched(CV_ADC_CHANNEL_FM);
  modulations_->timbre_patched = cv_adc_.jack_patched(CV_ADC_CHANNEL_TIMBRE);
  modulations_->morph_patched = cv_adc_.jack_patched(CV_ADC_CHANNEL_MORPH);
  modulations_->trigger_patched = cv_adc_.jack_patched(CV_ADC_CHANNEL_TRIGGER);
  modulations_->level_patched = cv_adc_.jack_patched(CV_ADC_CHANNEL_LEVEL);
  return;
#endif

  bool expected_value = normalization_probe_state_ >> 31;
  for (int i = 0; i < kNumNormalizedChannels; ++i) {
    CvAdcChannel channel = normalized_channels_[i];
    bool read_value = cv_adc_.value(channel) < \
        settings_->calibration_data(channel).normalization_detection_threshold;
    if (expected_value != read_value) {
      ++normalization_detection_mismatches_[i];
    }
  }
  
  ++normalization_detection_count_;
  if (normalization_detection_count_ == kProbeSequenceDuration) {
    normalization_detection_count_ = 0;
    bool* destination = &modulations_->frequency_patched;
    for (int i = 0; i < kNumNormalizedChannels; ++i) {
      destination[i] = normalization_detection_mismatches_[i] >= 2;
      normalization_detection_mismatches_[i] = 0;
    }
  }

  normalization_probe_state_ = 1103515245 * normalization_probe_state_ + 12345;
  normalization_probe_.Write(normalization_probe_state_ >> 31);
}

void Ui::Poll() {
  for (int i = 0; i < POTS_ADC_CHANNEL_LAST; ++i) {
    pots_[i].ProcessControlRate(pots_adc_.float_value(PotsAdcChannel(i)));
  }
  
  float* destination = &modulations_->engine;
  for (int i = 0; i < CV_ADC_CHANNEL_LAST; ++i) {
    destination[i] = settings_->calibration_data(i).Transform(
        cv_adc_.float_value(CvAdcChannel(i)));
  }

  ONE_POLE(pitch_lp_, modulations_->note, 0.7f);
  modulations_->note = pitch_lp_;
  
  ONE_POLE(
      pitch_lp_calibration_, cv_adc_.float_value(CV_ADC_CHANNEL_V_OCT), 0.1f);
  
  ui_task_ = (ui_task_ + 1) % 4;
  switch (ui_task_) {
    case 0:
      UpdateLEDs();
      break;
    
    case 1:
      ReadSwitches();
      break;
    
    case 2:
      ProcessPotsHiddenParameters();
      break;
      
    case 3:
      DetectNormalization();
      break;
  }
  
  cv_adc_.Convert();
  pots_adc_.Convert();

  const int octave = static_cast<int>(octave_ * 11.0f);
  if (octave == 0) {
    patch_->note = -48.37f + transposition_ * 60.0f;
  } else if (octave == 9) {
    patch_->note = 53.0f + fine_tune_ * 14.0f + 12.0f * static_cast<float>(
        octave_quantizer_.Process(0.5f * transposition_ + 0.5f) - 4);
  } else if (octave == 10) {
    patch_->note = 60.0f + transposition_ * 48.0f;
  } else {
    const float fine = transposition_ * 7.0f;
    patch_->note = fine + static_cast<float>(octave) * 12.0f;
  }
}

#if defined(PLAITSHW_BRAINS)
void Ui::UpdateDisplay() {
  const uint32_t now = HAL_GetTick();
  if ((now - display_last_tick_) < 40) {
    return;
  }
  display_last_tick_ = now;

  if (g_brains_show_audio_debug) {
    char line0[16];
    char line1[16];
    char line2[16];
    snprintf(
        line0,
        sizeof(line0),
        "MX %luk",
        static_cast<unsigned long>(g_audio_max_cycles / 1000u));
    snprintf(
        line1,
        sizeof(line1),
        "OV %lu C%lu",
        static_cast<unsigned long>(g_audio_over_budget_count),
        static_cast<unsigned long>(g_audio_callback_count / 1000u));
    snprintf(
        line2,
        sizeof(line2),
        "B%lu E%lu",
        static_cast<unsigned long>(g_dma2_both_flags_count),
        static_cast<unsigned long>(g_dma2_error_flags_count));

    brains_oled.Clear();
    brains_oled.DrawText(0, 0, line0);
    brains_oled.DrawText(0, 24, line1);
    brains_oled.DrawText(0, 48, line2);
    brains_oled.Update();
    return;
  }

  int engine = patch_->engine;
  CONSTRAIN(engine, 0, kMaxEngines - 1);

  char model_label[16];
  const char* mode_label = ModeLabel(mode_);
  if (mode_label) {
    snprintf(model_label, sizeof(model_label), "%s", mode_label);
  } else {
    snprintf(model_label, sizeof(model_label), "%s", kEngineLabels[engine]);
  }

  char patch_label[16];
  int patch_index = BuildPatchLabel(
      *patch_,
      *modulations_,
      mode_,
      data_transfer_progress_,
      patch_label,
      sizeof(patch_label));

  int16_t scope_samples[128];
  int16_t triggered_scope_samples[128];
  const uint32_t scope_frame = g_brains_scope_ready_frame & 1u;
  __DMB();
  for (size_t i = 0; i < 128; ++i) {
    scope_samples[i] = g_brains_scope_frames[scope_frame][i];
  }

  size_t trigger = 0;
  for (size_t i = 1; i < 128; ++i) {
    if (scope_samples[i - 1] < 0 && scope_samples[i] >= 0) {
      trigger = i;
      break;
    }
  }
  for (size_t i = 0; i < 128; ++i) {
    triggered_scope_samples[i] = scope_samples[(trigger + i) & 127u];
  }

  if (engine == display_last_engine_ &&
      mode_ == display_last_mode_ &&
      patch_index == display_last_patch_index_) {
    brains_oled.Clear();
    brains_oled.DrawWaveform(triggered_scope_samples, 128, 0, 46);
    brains_oled.DrawText(0, 48, model_label);
    brains_oled.DrawTextRight(48, patch_label);
    brains_oled.Update();
    return;
  }

  display_last_engine_ = engine;
  display_last_mode_ = mode_;
  display_last_patch_index_ = patch_index;

  brains_oled.Clear();
  brains_oled.DrawWaveform(triggered_scope_samples, 128, 0, 46);
  brains_oled.DrawText(0, 48, model_label);
  brains_oled.DrawTextRight(48, patch_label);
  brains_oled.Update();
}
#endif

void Ui::StartCalibration() {
  mode_ = UI_MODE_CALIBRATION_C1;
  normalization_probe_.Disable();
}

void Ui::CalibrateC1() {
  // Acquire offsets for all channels.
  for (int i = 0; i < CV_ADC_CHANNEL_LAST; ++i) {
    if (i != CV_ADC_CHANNEL_V_OCT) {
      ChannelCalibrationData* c = settings_->mutable_calibration_data(i);
      c->offset = -cv_adc_.float_value(CvAdcChannel(i)) * c->scale;
    }
  }
  cv_c1_ = pitch_lp_calibration_;
  mode_ = UI_MODE_CALIBRATION_C3;
}

void Ui::CalibrateC3() {
  // (-33/100.0*1 + -33/140.0 * -10.0) / 3.3 * 2.0 - 1 = 0.228
  float c1 = cv_c1_;

  // (-33/100.0*1 + -33/140.0 * -10.0) / 3.3 * 2.0 - 1 = -0.171
  float c3 = pitch_lp_calibration_;
  float delta = c3 - c1;
  
  if (delta > -0.6f && delta < -0.2f) {
    ChannelCalibrationData* c = settings_->mutable_calibration_data(
        CV_ADC_CHANNEL_V_OCT);
    c->scale = 24.0f / delta;
    c->offset = 12.0f - c->scale * c1;
    settings_->SavePersistentData();
    mode_ = UI_MODE_NORMAL;
  } else {
    mode_ = UI_MODE_ERROR;
  }
  normalization_probe_.Init();
}

uint8_t Ui::HandleFactoryTestingRequest(uint8_t command) {
  uint8_t argument = command & 0x1f;
  command = command >> 5;
  uint8_t reply = 0;
  switch (command) {
    case FACTORY_TESTING_READ_POT:
      reply = pots_adc_.value(PotsAdcChannel(argument)) >> 8;
      break;
      
    case FACTORY_TESTING_READ_CV:
      reply = (cv_adc_.value(CvAdcChannel(argument)) + 32768) >> 8;
      break;
    
    case FACTORY_TESTING_READ_NORMALIZATION:
      reply = (&modulations_->frequency_patched)[argument] ? 0 : 255;
      break;      
    
    case FACTORY_TESTING_READ_GATE:
      reply = switches_.pressed(Switch(argument));
      break;
      
    case FACTORY_TESTING_GENERATE_TEST_SIGNAL:
      if (argument) {
        mode_ = UI_MODE_TEST;
      } else {
        mode_ = UI_MODE_NORMAL;
      }
      break;
      
    case FACTORY_TESTING_CALIBRATE:
      {
        switch (argument) {
          case 0:
            patch_->engine = 0;
            StartCalibration();
            break;
          
          case 1:
            CalibrateC1();
            break;
          
          case 2:
            CalibrateC3();
            SaveState();
            break;
        }
      }
      break;
  }
  return reply;
}

}  // namespace plaits
