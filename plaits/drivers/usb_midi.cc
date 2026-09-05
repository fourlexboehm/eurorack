// USB MIDI IN service on top of TinyUSB.

#include "plaits/drivers/usb_midi.h"

#include <string.h>

#if defined(PLAITSHW_BRAINS)
#include <stm32h7xx.h>
#include <stm32h7xx_hal.h>
#include "tusb.h"
#endif

namespace plaits {

UsbMidi::UsbMidi()
    : read_index_(0),
      write_index_(0),
      initialized_(false) {
  memset(queue_, 0, sizeof(queue_));
}

UsbMidi::~UsbMidi() {
}

#if defined(PLAITSHW_BRAINS)

extern "C" void TinyUsbPortInit(void);
extern "C" {
volatile uint32_t g_usb_midi_diag[16] = {0};
}

namespace {

enum {
  ITF_NUM_MIDI = 0,
  ITF_NUM_MIDI_STREAMING,
  ITF_NUM_TOTAL
};

enum {
  STRID_LANGID = 0,
  STRID_MANUFACTURER,
  STRID_PRODUCT,
  STRID_SERIAL,
};

enum {
  USB_VID = 0x1397,
  USB_PID = 0x123d,
  USB_BCD = 0x0100
};

#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_MIDI_DESC_LEN)
#define EPNUM_MIDI_OUT   0x01
#define EPNUM_MIDI_IN    0x81

static const tusb_desc_device_t kDeviceDescriptor = {
  sizeof(tusb_desc_device_t),
  TUSB_DESC_DEVICE,
  0x0200,
  0x00,
  0x00,
  0x00,
  CFG_TUD_ENDPOINT0_SIZE,
  USB_VID,
  USB_PID,
  USB_BCD,
  STRID_MANUFACTURER,
  STRID_PRODUCT,
  STRID_SERIAL,
  0x01
};

static const uint8_t kConfigurationDescriptor[] = {
  TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 100),
  TUD_MIDI_DESCRIPTOR(ITF_NUM_MIDI, 0, EPNUM_MIDI_OUT, EPNUM_MIDI_IN, 64),
};

static const char* kStringDescriptors[] = {
  "\x09\x04",
  "Mutable Instruments",
  "Brains USB MIDI",
  "",
};

static uint16_t g_string_descriptor[32 + 1];

inline bool UsbVbusPresent() {
  return true;
}

inline void MemoryBarrier() {
  __DMB();
}

inline char HexNibble(uint8_t v) {
  return v < 10 ? ('0' + v) : ('A' + (v - 10));
}

void AppendHex32(uint32_t value, char* dst) {
  for (int i = 0; i < 8; ++i) {
    uint8_t nibble = static_cast<uint8_t>((value >> (28 - 4 * i)) & 0x0f);
    dst[i] = HexNibble(nibble);
  }
}

void BuildSerial(char* serial, size_t size) {
  if (size < 25) {
    if (size) {
      serial[0] = '\0';
    }
    return;
  }

  const volatile uint32_t* uid = reinterpret_cast<const volatile uint32_t*>(UID_BASE);
  AppendHex32(uid[0], &serial[0]);
  AppendHex32(uid[1], &serial[8]);
  AppendHex32(uid[2], &serial[16]);
  serial[24] = '\0';
}

}  // namespace

extern "C" uint8_t const* tud_descriptor_device_cb(void) {
  return reinterpret_cast<uint8_t const*>(&kDeviceDescriptor);
}

extern "C" uint8_t const* tud_descriptor_configuration_cb(uint8_t index) {
  (void)index;
  return kConfigurationDescriptor;
}

extern "C" uint16_t const* tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
  (void)langid;
  uint8_t chr_count = 0;

  if (index == STRID_LANGID) {
    g_string_descriptor[1] = 0x0409;
    chr_count = 1;
  } else {
    const char* src = NULL;
    char serial[25];

    if (index == STRID_SERIAL) {
      BuildSerial(serial, sizeof(serial));
      src = serial;
    } else if (index < (sizeof(kStringDescriptors) / sizeof(kStringDescriptors[0]))) {
      src = kStringDescriptors[index];
    }

    if (!src) {
      return NULL;
    }

    while (src[chr_count] && chr_count < 32) {
      g_string_descriptor[1 + chr_count] = static_cast<uint16_t>(src[chr_count]);
      ++chr_count;
    }
  }

  g_string_descriptor[0] = static_cast<uint16_t>(
      (TUSB_DESC_STRING << 8) | (2 * chr_count + 2));
  return g_string_descriptor;
}

extern "C" void tud_mount_cb(void) {
  ++g_usb_midi_diag[8];
}

extern "C" void tud_umount_cb(void) {
  ++g_usb_midi_diag[9];
}

extern "C" void tud_suspend_cb(bool remote_wakeup_en) {
  (void)remote_wakeup_en;
  ++g_usb_midi_diag[10];
}

extern "C" void tud_resume_cb(void) {
  ++g_usb_midi_diag[11];
}

void UsbMidi::Init() {
  ++g_usb_midi_diag[0];
  if (initialized_) {
    ++g_usb_midi_diag[1];
    return;
  }

  if (!UsbVbusPresent()) {
    ++g_usb_midi_diag[2];
    return;
  }
  ++g_usb_midi_diag[3];

  TinyUsbPortInit();
  ++g_usb_midi_diag[4];

  tud_configure_dwc2_t dwc2_cfg = CFG_TUD_CONFIGURE_DWC2_DEFAULT;
  dwc2_cfg.vbus_sensing = false;
  tud_configure(0, TUD_CFGID_DWC2, &dwc2_cfg);

  tusb_rhport_init_t rh_init;
  rh_init.role = TUSB_ROLE_DEVICE;
  rh_init.speed = TUSB_SPEED_FULL;
  initialized_ = tusb_init(0, &rh_init);
  if (initialized_) {
    tud_disconnect();
    HAL_Delay(100);
    tud_connect();
  }
  g_usb_midi_diag[5] = initialized_ ? 1 : 0;
}

void UsbMidi::Poll() {
  ++g_usb_midi_diag[6];
  if (!initialized_) {
    Init();
    return;
  }

  tud_task();
  ++g_usb_midi_diag[7];

  uint8_t packet[4];
  while (tud_midi_packet_read(packet)) {
    ++g_usb_midi_diag[12];
    HandleMidiPacket(packet);
  }
}

bool UsbMidi::mounted() const {
  return initialized_ && tud_mounted();
}

bool UsbMidi::Dequeue(MidiEvent* event) {
  if (!event) {
    return false;
  }

  const uint16_t read = read_index_;
  const uint16_t write = write_index_;
  if (read == write) {
    return false;
  }

  *event = queue_[read];
  MemoryBarrier();
  read_index_ = (read + 1) & kEventQueueMask;
  return true;
}

void UsbMidi::PushEvent(const MidiEvent& event) {
  const uint16_t write = write_index_;
  const uint16_t next = (write + 1) & kEventQueueMask;
  if (next == read_index_) {
    return;
  }

  queue_[write] = event;
  MemoryBarrier();
  write_index_ = next;
}

void UsbMidi::HandleMidiPacket(const uint8_t packet[4]) {
  const uint8_t status = packet[1];
  if ((status & 0x80) == 0) {
    return;
  }

  const uint8_t message = status & 0xf0;
  const uint8_t channel = status & 0x0f;
  const uint8_t data_1 = packet[2];
  const uint8_t data_2 = packet[3];

  MidiEvent event;
  event.channel = channel;
  event.data_1 = data_1;
  event.data_2 = data_2;

  switch (message) {
    case 0x80:
      event.type = MIDI_EVENT_NOTE_OFF;
      event.data_2 = 0;
      PushEvent(event);
      break;

    case 0x90:
      if (data_2 == 0) {
        event.type = MIDI_EVENT_NOTE_OFF;
        event.data_2 = 0;
      } else {
        event.type = MIDI_EVENT_NOTE_ON;
      }
      PushEvent(event);
      break;

    case 0xb0:
      if (data_1 == 1) {
        event.type = MIDI_EVENT_MOD_WHEEL;
        event.data_1 = data_2;
        event.data_2 = 0;
        PushEvent(event);
      } else if (data_1 == 64) {
        event.type = MIDI_EVENT_SUSTAIN;
        event.data_1 = data_2 >= 64 ? 1 : 0;
        event.data_2 = 0;
        PushEvent(event);
      }
      break;

    case 0xe0:
      event.type = MIDI_EVENT_PITCH_BEND;
      event.data_1 = 0;
      event.data_2 = static_cast<uint16_t>(data_1 | (data_2 << 7));
      PushEvent(event);
      break;

    default:
      break;
  }
}

#else

void UsbMidi::Init() {
}

void UsbMidi::Poll() {
}

bool UsbMidi::Dequeue(MidiEvent* event) {
  (void)event;
  return false;
}

void UsbMidi::PushEvent(const MidiEvent& event) {
  (void)event;
}

void UsbMidi::HandleMidiPacket(const uint8_t packet[4]) {
  (void)packet;
}

#endif  // defined(PLAITSHW_BRAINS)

}  // namespace plaits
