// MIDI note -> voice slot allocator for polyphonic wrapper.

#ifndef PLAITS_DSP_MIDI_VOICE_ALLOCATOR_H_
#define PLAITS_DSP_MIDI_VOICE_ALLOCATOR_H_

#include <stddef.h>
#include <stdint.h>

#include "stmlib/stmlib.h"

namespace plaits {

const size_t kMidiAllocatorHardMaxVoices = 8;
const uint16_t kMidiAllocatorReleaseBlocks = 960;

struct MidiVoiceSlot {
  bool active;
  bool gate;
  bool sustained;
  uint8_t note;
  uint8_t velocity;
  uint8_t rearm_blocks;
  uint16_t release_blocks;
  uint32_t age;
};

class MidiVoiceAllocator {
 public:
  MidiVoiceAllocator();
  ~MidiVoiceAllocator();

  void Init(size_t max_voices);
  void set_voice_limit(size_t limit);
  size_t voice_limit() const;
  size_t size() const;

  int NoteOn(uint8_t note, uint8_t velocity);
  void NoteOff(uint8_t note);
  void SetSustain(bool down);
  void AllNotesOff();
  void AdvanceBlock();

  bool HasActiveVoices() const;
  size_t active_voice_count() const;
  const MidiVoiceSlot& slot(size_t index) const;

 private:
  void StartRelease(MidiVoiceSlot* slot);
  int FindFreeSlot() const;
  int FindOldestSlot() const;
  int FindActiveSlotByNote(uint8_t note) const;

  MidiVoiceSlot slots_[kMidiAllocatorHardMaxVoices];
  size_t max_voices_;
  size_t voice_limit_;
  uint32_t age_counter_;
  bool sustain_pedal_;

  DISALLOW_COPY_AND_ASSIGN(MidiVoiceAllocator);
};

}  // namespace plaits

#endif  // PLAITS_DSP_MIDI_VOICE_ALLOCATOR_H_
