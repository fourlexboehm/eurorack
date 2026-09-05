// USB MIDI ingest service for Brains.

#ifndef PLAITS_DRIVERS_USB_MIDI_H_
#define PLAITS_DRIVERS_USB_MIDI_H_

#include <stdint.h>

namespace plaits {

enum MidiEventType {
  MIDI_EVENT_NOTE_ON,
  MIDI_EVENT_NOTE_OFF,
  MIDI_EVENT_PITCH_BEND,
  MIDI_EVENT_MOD_WHEEL,
  MIDI_EVENT_SUSTAIN,
};

struct MidiEvent {
  MidiEventType type;
  uint8_t channel;
  uint8_t data_1;
  uint16_t data_2;
};

class UsbMidi {
 public:
  UsbMidi();
  ~UsbMidi();

  void Init();
  void Poll();
  bool mounted() const;
  bool Dequeue(MidiEvent* event);

 private:
  static const uint16_t kEventQueueSize = 128;
  static const uint16_t kEventQueueMask = kEventQueueSize - 1;

  void PushEvent(const MidiEvent& event);
  void HandleMidiPacket(const uint8_t packet[4]);

  volatile uint16_t read_index_;
  volatile uint16_t write_index_;
  MidiEvent queue_[kEventQueueSize];
  bool initialized_;
};

}  // namespace plaits

#endif  // PLAITS_DRIVERS_USB_MIDI_H_
