#include "plaits/dsp/midi_voice_allocator.h"

namespace plaits {

MidiVoiceAllocator::MidiVoiceAllocator()
    : max_voices_(1),
      voice_limit_(1),
      age_counter_(0),
      sustain_pedal_(false) {
  Init(1);
}

MidiVoiceAllocator::~MidiVoiceAllocator() {
}

void MidiVoiceAllocator::Init(size_t max_voices) {
  if (max_voices < 1) {
    max_voices = 1;
  } else if (max_voices > kMidiAllocatorHardMaxVoices) {
    max_voices = kMidiAllocatorHardMaxVoices;
  }

  max_voices_ = max_voices;
  voice_limit_ = max_voices;
  age_counter_ = 0;
  sustain_pedal_ = false;

  for (size_t i = 0; i < kMidiAllocatorHardMaxVoices; ++i) {
    slots_[i].active = false;
    slots_[i].gate = false;
    slots_[i].sustained = false;
    slots_[i].note = 0;
    slots_[i].velocity = 0;
    slots_[i].rearm_blocks = 0;
    slots_[i].release_blocks = 0;
    slots_[i].age = 0;
  }
}

void MidiVoiceAllocator::set_voice_limit(size_t limit) {
  if (limit < 1) {
    limit = 1;
  } else if (limit > max_voices_) {
    limit = max_voices_;
  }

  if (limit < voice_limit_) {
    for (size_t i = limit; i < max_voices_; ++i) {
      if (slots_[i].active) {
        StartRelease(&slots_[i]);
      }
    }
  }

  voice_limit_ = limit;
}

size_t MidiVoiceAllocator::voice_limit() const {
  return voice_limit_;
}

size_t MidiVoiceAllocator::size() const {
  return max_voices_;
}

int MidiVoiceAllocator::NoteOn(uint8_t note, uint8_t velocity) {
  if (velocity == 0) {
    NoteOff(note);
    return -1;
  }

  int slot_index = FindActiveSlotByNote(note);
  if (slot_index < 0) {
    slot_index = FindFreeSlot();
  }
  if (slot_index < 0) {
    slot_index = FindOldestSlot();
  }
  if (slot_index < 0) {
    return -1;
  }

  MidiVoiceSlot* slot = &slots_[slot_index];
  slot->active = true;
  slot->gate = true;
  slot->sustained = false;
  slot->note = note;
  slot->velocity = velocity;
  slot->rearm_blocks = 1;
  slot->release_blocks = 0;
  slot->age = ++age_counter_;
  return slot_index;
}

void MidiVoiceAllocator::NoteOff(uint8_t note) {
  for (size_t i = 0; i < max_voices_; ++i) {
    MidiVoiceSlot* slot = &slots_[i];
    if (!slot->active || slot->note != note) {
      continue;
    }

    if (sustain_pedal_) {
      slot->sustained = true;
      slot->gate = true;
    } else {
      StartRelease(slot);
    }
  }
}

void MidiVoiceAllocator::SetSustain(bool down) {
  if (sustain_pedal_ == down) {
    return;
  }

  sustain_pedal_ = down;
  if (sustain_pedal_) {
    return;
  }

  for (size_t i = 0; i < max_voices_; ++i) {
    MidiVoiceSlot* slot = &slots_[i];
    if (slot->active && slot->sustained) {
      StartRelease(slot);
    }
  }
}

void MidiVoiceAllocator::AllNotesOff() {
  for (size_t i = 0; i < max_voices_; ++i) {
    if (slots_[i].active) {
      StartRelease(&slots_[i]);
    }
  }
}

void MidiVoiceAllocator::AdvanceBlock() {
  for (size_t i = 0; i < max_voices_; ++i) {
    MidiVoiceSlot* slot = &slots_[i];
    if (!slot->active) {
      continue;
    }

    if (slot->rearm_blocks) {
      --slot->rearm_blocks;
    }

    if (slot->gate) {
      slot->release_blocks = 0;
      continue;
    }

    if (slot->release_blocks) {
      --slot->release_blocks;
      if (slot->release_blocks == 0) {
        slot->active = false;
        slot->sustained = false;
      }
    } else {
      slot->active = false;
      slot->sustained = false;
    }
  }
}

bool MidiVoiceAllocator::HasActiveVoices() const {
  for (size_t i = 0; i < max_voices_; ++i) {
    if (slots_[i].active) {
      return true;
    }
  }
  return false;
}

size_t MidiVoiceAllocator::active_voice_count() const {
  size_t count = 0;
  for (size_t i = 0; i < max_voices_; ++i) {
    if (slots_[i].active) {
      ++count;
    }
  }
  return count;
}

const MidiVoiceSlot& MidiVoiceAllocator::slot(size_t index) const {
  return slots_[index];
}

void MidiVoiceAllocator::StartRelease(MidiVoiceSlot* slot) {
  slot->gate = false;
  slot->sustained = false;
  if (!slot->release_blocks) {
    slot->release_blocks = kMidiAllocatorReleaseBlocks;
  }
}

int MidiVoiceAllocator::FindFreeSlot() const {
  for (size_t i = 0; i < voice_limit_; ++i) {
    if (!slots_[i].active) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

int MidiVoiceAllocator::FindOldestSlot() const {
  int oldest_index = -1;
  uint32_t oldest_age = 0xffffffffu;
  for (size_t i = 0; i < voice_limit_; ++i) {
    if (!slots_[i].active) {
      continue;
    }
    if (slots_[i].age < oldest_age) {
      oldest_age = slots_[i].age;
      oldest_index = static_cast<int>(i);
    }
  }
  return oldest_index;
}

int MidiVoiceAllocator::FindActiveSlotByNote(uint8_t note) const {
  for (size_t i = 0; i < voice_limit_; ++i) {
    if (slots_[i].active && slots_[i].note == note) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

}  // namespace plaits
