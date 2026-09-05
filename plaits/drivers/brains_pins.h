// Copyright 2024
//
// Brains hardware pin map for the STM32H750 port.
// Keep this header minimal and use it from Brains-specific driver paths.

#ifndef PLAITS_DRIVERS_BRAINS_PINS_H_
#define PLAITS_DRIVERS_BRAINS_PINS_H_

#include <stdint.h>

namespace plaits {

// Buttons: PD10 (LEFT), PD9 (RIGHT), active low with pull-ups.
static const uint32_t kBrainsButtonLeftPin = (1u << 10);
static const uint32_t kBrainsButtonRightPin = (1u << 9);

// LED shift register (74HC595) pins.
// Latch confirmed on PE11. SCK/MOSI suspected on PB3/PB5 (SPI1 or SPI3).
// Continuity test traced LEDs to: PE0, PB3-5, PB8-9 area
static const uint32_t kBrainsLedLatchPin = (1u << 11);    // PE11 GPIO - CONFIRMED
static const uint32_t kBrainsLedSckPin = (1u << 3);       // PB3 - SUSPECTED (SPI1/3 SCK)
static const uint32_t kBrainsLedMosiPin = (1u << 5);      // PB5 - SUSPECTED (SPI1/3 MOSI)

// SSD1306 OLED (SPI2).
static const uint32_t kBrainsOledSpiSckPin = (1u << 13);   // PB13 AF5_SPI2
static const uint32_t kBrainsOledSpiMosiPin = (1u << 15);  // PB15 AF5_SPI2
static const uint32_t kBrainsOledCsPin = (1u << 12);       // PB12 GPIO
static const uint32_t kBrainsOledDcPin = (1u << 14);       // PB14 GPIO
static const uint32_t kBrainsOledResetPin = (1u << 8);     // PD8 GPIO

// ============================================================================
// ADC Pin Mapping (ACTIVE - UPDATE WHEN VERIFIED)
// ============================================================================
//
// CV ADC (ADC1) - 8 channels for CV inputs
// Using PA0-PA7 (ADC1_IN0 through ADC1_IN7)
// TODO: Verify actual pin mapping with hardware
//
//   PA0 = ADC1_IN0  = V/OCT
//   PA1 = ADC1_IN1  = FM
//   PA2 = ADC1_IN2  = HARMONICS CV
//   PA3 = ADC1_IN3  = TIMBRE CV
//   PA4 = ADC1_IN4  = MORPH CV
//   PA5 = ADC1_IN5  = MODEL CV
//   PA6 = ADC1_IN6  = TRIGGER
//   PA7 = ADC1_IN7  = LEVEL
//
// Pots ADC (ADC2) - 7 channels for potentiometers
// Using PC0-PC5 (ADC2_IN10-IN15) and PB0 (ADC2_IN8)
// TODO: Verify actual pin mapping with hardware
//
//   PC0 = ADC2_IN10 = FREQUENCY pot
//   PC1 = ADC2_IN11 = HARMONICS pot
//   PC2 = ADC2_IN12 = TIMBRE pot
//   PC3 = ADC2_IN13 = MORPH pot
//   PC4 = ADC2_IN14 = TIMBRE attenuverter
//   PC5 = ADC2_IN15 = FM attenuverter
//   PB0 = ADC2_IN8  = MORPH attenuverter
//
// ============================================================================

// Dedicated jack sensing on Brains hardware: PD0..PD2 select one of
// five sense signals through an external mux, PD3 enables it, and ADC3_IN1
// reads the mux output. ADC3_IN0 reads the harmonics pot between sense samples.
// Sense order is TRIGGER, LEVEL, TIMBRE, FM, MORPH; > 0xE000 means patched.
// These pins do not overlap USB MIDI (PA9, PA11, PA12).

// ============================================================================

}  // namespace plaits

#endif  // PLAITS_DRIVERS_BRAINS_PINS_H_
