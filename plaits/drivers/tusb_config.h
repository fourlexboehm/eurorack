// TinyUSB configuration for Brains (STM32H750).

#ifndef PLAITS_DRIVERS_TUSB_CONFIG_H_
#define PLAITS_DRIVERS_TUSB_CONFIG_H_

#ifdef __cplusplus
extern "C" {
#endif

#if defined(PLAITSHW_BRAINS)

#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS OPT_OS_NONE
#endif

#ifndef CFG_TUSB_DEBUG
#define CFG_TUSB_DEBUG 0
#endif

#define CFG_TUD_ENABLED 1
#define CFG_TUH_ENABLED 0

#define CFG_TUD_MAX_SPEED OPT_MODE_FULL_SPEED
#define CFG_TUD_ENDPOINT0_SIZE 64

// Brains FS wiring does not provide a reliable VBUS-sense signal.
#define CFG_TUD_VBUS_DETECT_HW 0

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif

#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))
#endif

// Only USB MIDI class is enabled.
#define CFG_TUD_CDC 0
#define CFG_TUD_MSC 0
#define CFG_TUD_HID 0
#define CFG_TUD_MIDI 1
#define CFG_TUD_VENDOR 0

#define CFG_TUD_MIDI_EP_BUFSIZE 64
#define CFG_TUD_MIDI_RX_BUFSIZE 64
#define CFG_TUD_MIDI_TX_BUFSIZE 64

#endif  // defined(PLAITSHW_BRAINS)

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // PLAITS_DRIVERS_TUSB_CONFIG_H_
