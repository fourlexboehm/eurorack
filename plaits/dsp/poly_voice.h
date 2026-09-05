// Polyphonic wrapper around the existing single-voice Plaits engine stack.

#ifndef PLAITS_DSP_POLY_VOICE_H_
#define PLAITS_DSP_POLY_VOICE_H_

#include <stddef.h>
#include <stdint.h>

#include "plaits/drivers/usb_midi.h"
#include "plaits/dsp/midi_voice_allocator.h"
#include "plaits/dsp/voice.h"

namespace plaits {

class PolyVoice {
 public:
  PolyVoice();
  ~PolyVoice();

  void Init();
  void ReloadUserData();
  void ProcessMidiEvent(const MidiEvent& event);
  void Render(
      const Patch& patch,
      const Modulations& modulations,
      Voice::Frame* frames,
      size_t size);
  void RenderSilence(Voice::Frame* frames, size_t size);

  bool midi_active() const;
  int active_engine() const;
  uint8_t effective_voice_limit() const;

 private:
  enum {
    kHardMaxVoices = 4,
    kVoiceAllocatorBytes = 16384
  };

  bool AcceptChannel(uint8_t channel) const;
  void BuildVoiceModulations(
      const Modulations& base_modulations,
      const MidiVoiceSlot& slot,
      Modulations* voice_modulations) const;
  void UpdateAdaptiveLimit(uint32_t render_cycles, size_t block_size);

  Voice mono_voice_;
  Voice voices_[kHardMaxVoices];

  char mono_voice_memory_[kVoiceAllocatorBytes];
  char voice_memory_[kHardMaxVoices][kVoiceAllocatorBytes];

  MidiVoiceAllocator allocator_;

  float pitch_bend_semitones_;
  float mod_wheel_;
  int channel_filter_;
  uint8_t effective_voice_limit_;
  uint16_t under_budget_counter_;
  uint16_t over_budget_counter_;
  uint32_t render_cycles_average_;

  int active_engine_;

  int32_t mix_out_[kMaxBlockSize];
  int32_t mix_aux_[kMaxBlockSize];
  Voice::Frame voice_frames_[kMaxBlockSize];

  DISALLOW_COPY_AND_ASSIGN(PolyVoice);
};

}  // namespace plaits

#endif  // PLAITS_DSP_POLY_VOICE_H_
