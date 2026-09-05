#include "plaits/dsp/poly_voice.h"

#include "stmlib/utils/buffer_allocator.h"

#if defined(PLAITSHW_BRAINS)
#include <stm32h7xx.h>
#endif

namespace plaits {

volatile uint32_t g_poly_voice_diag[8] = {0};

namespace {

const float kVoiceNormalization[kMidiAllocatorHardMaxVoices + 1] = {
  0.0f,
  1.0f,
  0.70710678f,
  0.57735027f,
  0.5f,
  0.44721359f,
  0.40824829f,
  0.37796447f,
  0.35355339f,
};

#if defined(PLAITSHW_BRAINS)
inline void EnableCycleCounter() {
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

inline uint32_t ReadCycleCounter() {
  return DWT->CYCCNT;
}
#else
inline void EnableCycleCounter() {
}

inline uint32_t ReadCycleCounter() {
  return 0;
}
#endif

}  // namespace

PolyVoice::PolyVoice()
    : pitch_bend_semitones_(0.0f),
      mod_wheel_(0.0f),
      channel_filter_(-1),
      effective_voice_limit_(kHardMaxVoices),
      under_budget_counter_(0),
      over_budget_counter_(0),
      render_cycles_average_(0),
      active_engine_(0) {
}

PolyVoice::~PolyVoice() {
}

void PolyVoice::Init() {
  stmlib::BufferAllocator mono_allocator(
      mono_voice_memory_, sizeof(mono_voice_memory_));
  mono_voice_.Init(&mono_allocator);

  for (int i = 0; i < kHardMaxVoices; ++i) {
    stmlib::BufferAllocator voice_allocator(
        voice_memory_[i], sizeof(voice_memory_[i]));
    voices_[i].Init(&voice_allocator);
  }

  allocator_.Init(kHardMaxVoices);
  effective_voice_limit_ = kHardMaxVoices;
  allocator_.set_voice_limit(effective_voice_limit_);

  pitch_bend_semitones_ = 0.0f;
  mod_wheel_ = 0.0f;
  channel_filter_ = -1;
  under_budget_counter_ = 0;
  over_budget_counter_ = 0;
  render_cycles_average_ = 0;
  active_engine_ = 0;

  EnableCycleCounter();
}

void PolyVoice::ReloadUserData() {
  mono_voice_.ReloadUserData();
  for (int i = 0; i < kHardMaxVoices; ++i) {
    voices_[i].ReloadUserData();
  }
}

void PolyVoice::ProcessMidiEvent(const MidiEvent& event) {
  ++g_poly_voice_diag[0];
  if (!AcceptChannel(event.channel)) {
    ++g_poly_voice_diag[1];
    return;
  }

  switch (event.type) {
    case MIDI_EVENT_NOTE_ON:
      ++g_poly_voice_diag[2];
      allocator_.NoteOn(event.data_1, static_cast<uint8_t>(event.data_2));
      break;

    case MIDI_EVENT_NOTE_OFF:
      ++g_poly_voice_diag[3];
      allocator_.NoteOff(event.data_1);
      break;

    case MIDI_EVENT_PITCH_BEND:
      {
        const int32_t centered = static_cast<int32_t>(event.data_2) - 8192;
        pitch_bend_semitones_ = (centered / 8192.0f) * 2.0f;
      }
      break;

    case MIDI_EVENT_MOD_WHEEL:
      mod_wheel_ = event.data_1 / 127.0f;
      break;

    case MIDI_EVENT_SUSTAIN:
      allocator_.SetSustain(event.data_1 != 0);
      break;
  }
}

void PolyVoice::Render(
    const Patch& patch,
    const Modulations& modulations,
    Voice::Frame* frames,
    size_t size) {
  g_poly_voice_diag[4] = allocator_.active_voice_count();
  if (!allocator_.HasActiveVoices()) {
    mono_voice_.Render(patch, modulations, frames, size);
    active_engine_ = mono_voice_.active_engine();
    UpdateAdaptiveLimit(0, size);
    return;
  }

  uint32_t cycle_start = ReadCycleCounter();

  for (size_t i = 0; i < size; ++i) {
    mix_out_[i] = 0;
    mix_aux_[i] = 0;
  }

  size_t active_count = 0;
  for (size_t i = 0; i < allocator_.size(); ++i) {
    const MidiVoiceSlot& slot = allocator_.slot(i);
    if (!slot.active) {
      continue;
    }

    Modulations voice_modulations;
    BuildVoiceModulations(modulations, slot, &voice_modulations);
    voices_[i].Render(patch, voice_modulations, voice_frames_, size);
    active_engine_ = voices_[i].active_engine();

    for (size_t j = 0; j < size; ++j) {
      mix_out_[j] += voice_frames_[j].out;
      mix_aux_[j] += voice_frames_[j].aux;
    }
    ++active_count;
  }

  if (active_count == 0) {
    mono_voice_.Render(patch, modulations, frames, size);
    active_engine_ = mono_voice_.active_engine();
    UpdateAdaptiveLimit(0, size);
    return;
  }

  size_t normalized_count = active_count;
  if (normalized_count > kMidiAllocatorHardMaxVoices) {
    normalized_count = kMidiAllocatorHardMaxVoices;
  }
  const float norm = kVoiceNormalization[normalized_count];
  for (size_t i = 0; i < size; ++i) {
    int32_t mixed_out = static_cast<int32_t>(mix_out_[i] * norm);
    int32_t mixed_aux = static_cast<int32_t>(mix_aux_[i] * norm);
    frames[i].out = stmlib::Clip16(mixed_out);
    frames[i].aux = stmlib::Clip16(mixed_aux);
  }

  allocator_.AdvanceBlock();

  const uint32_t cycle_end = ReadCycleCounter();
  UpdateAdaptiveLimit(cycle_end - cycle_start, size);
}

void PolyVoice::RenderSilence(Voice::Frame* frames, size_t size) {
  ++g_poly_voice_diag[5];
  for (size_t i = 0; i < size; ++i) {
    frames[i].out = 0;
    frames[i].aux = 0;
  }
}

bool PolyVoice::midi_active() const {
  return allocator_.HasActiveVoices();
}

int PolyVoice::active_engine() const {
  return active_engine_;
}

uint8_t PolyVoice::effective_voice_limit() const {
  return effective_voice_limit_;
}

bool PolyVoice::AcceptChannel(uint8_t channel) const {
  return channel_filter_ < 0 || channel_filter_ == static_cast<int>(channel);
}

void PolyVoice::BuildVoiceModulations(
    const Modulations& base_modulations,
    const MidiVoiceSlot& slot,
    Modulations* voice_modulations) const {
  *voice_modulations = base_modulations;

  voice_modulations->note = static_cast<float>(slot.note) - 60.0f + pitch_bend_semitones_;
  voice_modulations->frequency = 0.0f;
  voice_modulations->frequency_patched = false;
  voice_modulations->trigger = (slot.gate && slot.rearm_blocks == 0) ? 1.0f : 0.0f;
  voice_modulations->trigger_patched = true;

  // Use velocity as accent depth for MIDI-triggered notes.
  voice_modulations->level_patched = true;
  voice_modulations->level = slot.velocity / 127.0f;
  CONSTRAIN(voice_modulations->level, 0.0f, 1.0f);
  g_poly_voice_diag[6] = slot.note;
  g_poly_voice_diag[7] = slot.velocity;

  // CC1 mod wheel adds a global harmonics modulation depth.
  voice_modulations->harmonics += 0.35f * mod_wheel_;
}

void PolyVoice::UpdateAdaptiveLimit(uint32_t render_cycles, size_t block_size) {
  if (render_cycles_average_ == 0) {
    render_cycles_average_ = render_cycles;
  } else {
    render_cycles_average_ =
        (render_cycles_average_ * 15 + render_cycles) >> 4;
  }

#if defined(PLAITSHW_BRAINS)
  const uint32_t budget_cycles = static_cast<uint32_t>(
      (static_cast<uint64_t>(SystemCoreClock) * block_size) / kSampleRate);
#else
  const uint32_t budget_cycles = 0;
#endif

  if (budget_cycles == 0) {
    return;
  }

  const uint32_t high_watermark = (budget_cycles * 82) / 100;
  const uint32_t low_watermark = (budget_cycles * 58) / 100;

  if (render_cycles_average_ > high_watermark) {
    ++over_budget_counter_;
    under_budget_counter_ = 0;
    if (over_budget_counter_ >= 12 && effective_voice_limit_ > 1) {
      --effective_voice_limit_;
      allocator_.set_voice_limit(effective_voice_limit_);
      over_budget_counter_ = 0;
    }
  } else if (render_cycles_average_ < low_watermark) {
    ++under_budget_counter_;
    over_budget_counter_ = 0;
    if (under_budget_counter_ >= 180 &&
        effective_voice_limit_ < kHardMaxVoices) {
      ++effective_voice_limit_;
      allocator_.set_voice_limit(effective_voice_limit_);
      under_budget_counter_ = 0;
    }
  } else {
    if (under_budget_counter_) {
      --under_budget_counter_;
    }
    if (over_budget_counter_) {
      --over_budget_counter_;
    }
  }
}

}  // namespace plaits
