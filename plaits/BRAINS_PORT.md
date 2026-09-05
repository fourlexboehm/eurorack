# Porting Plaits to Behringer Brains

## Overview

Behringer released "Brains", a clone of Mutable Instruments Plaits with different hardware. This document outlines the porting effort required to run the open-source Plaits firmware on Brains hardware.

## Hardware Comparison

| Component | Plaits (Original) | Brains (Clone) |
|-----------|-------------------|----------------|
| MCU | STM32F373C8T6 (Cortex-M4 @ 72MHz) | STM32H750 (Cortex-M7 @ 480MHz) |
| Flash | 256KB internal | 128KB internal + Winbond 25Q64 QSPI (8MB) |
| RAM | 32KB | 1MB |
| Crystal | 8MHz | 8MHz |
| Audio DAC | PCM5100A (I2S) | PCM5100A (I2S) |
| CV ADC | 3x 16-bit Sigma-Delta (SDADC) | Internal 16-bit SAR ADC |
| Pots ADC | 12-bit SAR (ADC1) | Internal ADC |
| LEDs | 8x bi-color via 74HC595 (SPI) | 10x bi-color via 3x 74HC595 (SPI) |
| Display | None | SSD1306 OLED 128x64 (SPI) |
| Buttons | 2x GPIO | 2x GPIO |
| Op-amps | TL074 | NJM4580 (CV buffering) |

## Brains-Specific Components

### OLED Display (SSD1306)
- Interface: SPI (7-wire ribbon cable)
- Pins: VCC, GND, MOSI, SCK, CS, DC, RST
- Function: Displays oscilloscope waveform and patch name
- Resolution: 128x64 monochrome

### External Flash (Winbond 25Q64JVNIQ)
- Capacity: 64Mbit (8MB)
- Interface: QSPI
- Purpose: Firmware storage (H750 only has 128KB internal)
- Boot mode: Execute-in-place (XIP) or copy-to-RAM

### LED Shift Register (74HC595)
- 3x cascaded 74HC595
- 10 bi-color LEDs (eight model LEDs and two button LEDs)

## Pin Mapping (To Be Determined)

### I2S (PCM5100A DAC)
| Signal | H750 Pin | Notes |
|--------|----------|-------|
| BCK (bit clock) | TBD | |
| DIN (data) | TBD | |
| LRCK (word select) | TBD | |

### SPI - OLED (SSD1306)
| Signal | H750 Pin | Notes |
|--------|----------|-------|
| MOSI | TBD | |
| SCK | TBD | |
| CS | TBD | |
| DC | TBD | |
| RST | TBD | |

### SPI - LEDs (74HC595)
| Signal | H750 Pin | Notes |
|--------|----------|-------|
| MOSI | PE6 | SPI4 MOSI / AF5 |
| SCK | PE12 | SPI4 SCK / AF5 |
| LATCH | PE4 | Low during transfer, rising edge latches |
| ENABLE/CLEAR | PE11 | Held high |

### ADC - CV Inputs
| Input | H750 ADC Channel | Notes |
|-------|------------------|-------|
| V/OCT | TBD | |
| FM | TBD | |
| TIMBRE | TBD | |
| MORPH | TBD | |
| HARMONICS | TBD | |
| LEVEL | TBD | |
| TRIGGER | TBD | |
| MODEL | TBD | |

### ADC - Potentiometers
| Pot | H750 ADC Channel | Notes |
|-----|------------------|-------|
| FREQUENCY | TBD | |
| HARMONICS | TBD | |
| TIMBRE | TBD | |
| MORPH | TBD | |
| TIMBRE atten | TBD | |
| FM atten | TBD | |
| MORPH atten | TBD | |

### GPIO - Switches
| Button | H750 Pin | Notes |
|--------|----------|-------|
| Button 1 | TBD | |
| Button 2 | TBD | |

## Code Structure

### Portable (No Changes Needed) - ~95%
```
dsp/
├── engine/          # 14 synthesis engines
├── engine2/         # 6 newer synthesis engines
├── oscillator/      # Core waveform generators
├── physical_modelling/
├── speech/
├── noise/
├── chords/
├── drums/
├── fx/
├── voice.h/cc       # Main synthesis voice
└── envelope.h
```
All DSP code is pure C++ with no hardware dependencies.

### Hardware-Specific (Needs Rewrite) - ~5%
```
drivers/
├── audio_dac.cc     # I2S + DMA → Rewrite for H750
├── cv_adc.cc        # SDADC → Rewrite for H750 SAR ADC
├── pots_adc.cc      # ADC1 → Minor changes
├── leds.cc          # 74HC595 → Pin changes only
├── switches.cc      # GPIO → Pin changes only
└── oled.cc          # NEW: SSD1306 driver
```

## Porting Tasks

### 1. System Initialization (Medium)
- [ ] H750 clock tree configuration (480MHz from 8MHz crystal)
- [ ] QSPI flash initialization for XIP boot
- [ ] Power domain configuration (H7-specific)
- [ ] Vector table relocation

### 2. Audio Driver (Medium)
- [x] Configure **SPI3 in I2S mode** (I2S3)
  - PC10 = CK (BCK), PC12 = SD (DIN), WS (LRCK) generated internally
- [x] Set up DMA2 for double-buffered audio output
- [x] Maintain 48kHz sample rate, 12-sample blocks
- [x] Interrupt handler for buffer filling

### 3. ADC Driver (High Complexity)
- [x] Replace SDADC code with H750 ADC1/2/3
- [x] Configure DMA for continuous conversion
- [ ] Implement oversampling if needed for resolution
- [x] Calibration routine (uses existing firmware calibration)
- [ ] Verify actual ADC pin mapping with hardware (currently placeholders)

### 4. LED Driver (Medium)
- [x] Latch pin identified: **PE4** (GPIO)
- [x] SCK and MOSI identified: **PE12** and **PE6**
- [x] Recover the 24-bit frame format
- [x] Update driver with correct pins and frame format

See **LED Shift Register** section below for details.

### 5. OLED Driver (New - Medium)
- [ ] SPI initialization for SSD1306
- [ ] Framebuffer (128x64 = 1KB)
- [ ] Basic drawing primitives
- [ ] 5x7 font for patch names
- [ ] Oscilloscope waveform rendering

### 6. QSPI Flash Driver (Medium)
- [ ] Initialize QUADSPI peripheral
- [ ] Memory-mapped mode for XIP
- [ ] Or: copy-to-RAM bootloader

### 7. Persistent Storage (Medium)
- [ ] Replace DummyChunkStorage with working implementation
- [ ] Store calibration data (PersistentData) to QSPI or internal flash
- [ ] Store state (engine, octave, etc.) across power cycles
- [ ] Implement wear leveling if using flash directly

## OLED Display Implementation

Simple scope and patch name display:

```cpp
class Oled {
public:
    void Init();
    void Clear();
    void DrawString(int x, int y, const char* str);
    void DrawWaveform(const int16_t* samples, size_t count);
    void Update();  // Send framebuffer to display

private:
    uint8_t framebuffer_[1024];  // 128x64 / 8
    void SendCommand(uint8_t cmd);
    void SendData(const uint8_t* data, size_t len);
};

// In main loop (not audio interrupt)
void UpdateDisplay() {
    static uint8_t frame_counter = 0;
    if (++frame_counter < 3) return;  // ~30fps
    frame_counter = 0;

    oled.Clear();
    oled.DrawString(0, 0, engine_names[patch.engine]);
    oled.DrawWaveform(audio_buffer, 128);
    oled.Update();
}
```

## LED Shift Register (74HC595)

10 bi-color LEDs driven by three cascaded 74HC595 shift registers.

### Pins

| Signal | Pin | Status |
|--------|-----|--------|
| LATCH (RCLK) | **PE4** | ✅ Verified on hardware |
| SCK (SRCLK) | **PE12** | ✅ Confirmed (SPI4 SCK) |
| MOSI (SER) | **PE6** | ✅ Confirmed (SPI4 MOSI) |
| ENABLE/CLEAR | **PE11** | ✅ Held high (verified on hardware) |

### Continuity Test Results

LEDs traced to area: `PE0, PB9, PB8, BOOT0, PB7, PB6, PB5, PB4, PB3`

Note: PB6/PB7 are I2C1 (EEPROM), not LEDs.

### SPI Options

| SPI | SCK | MOSI | AF |
|-----|-----|------|-----|
| SPI1 | PB3 | PB5 | AF5 |
| SPI3 | PB3 | PB5 | AF6 |

### Protocol

The LED frame format is:
- 24-bit shift (3 bytes for 3x 74HC595)
- SPI mode 0, 8-bit words, MSB first
- Hold PE4 low while shifting, then raise PE4 to latch
- LEDs 0-3 in byte 2, LEDs 4-7 in byte 1, extra LEDs 8-9 in the low nibble of byte 0
- Keep the unused high nibble of byte 0 set (`0xf0` when the extra LEDs are off)

```cpp
LATCH = LOW;
for (int byte = 0; byte < 3; ++byte) {
  for (int bit = 7; bit >= 0; --bit) {
    MOSI = (frame[byte] >> bit) & 1;
    SCK = HIGH; SCK = LOW;
  }
}
LATCH = HIGH;
```

### Current Driver State

`drivers/leds.cc` implements the 24-bit frame using direct GPIO
bit-banging. The two extra button LEDs are kept off by the Plaits UI.

## Key Differences: SDADC vs SAR ADC

The original Plaits uses STM32F373's Sigma-Delta ADCs which provide:
- 16-bit resolution with built-in sinc filtering
- Excellent noise rejection for CV inputs
- Lower sample rate but higher effective resolution

The H750's SAR ADCs:
- 16-bit resolution but faster
- May need software oversampling for equivalent noise performance
- More flexible channel configuration

## Resources

### Datasheets
- STM32H750 Reference Manual (RM0433)
- STM32H750 Datasheet
- PCM5100A Datasheet
- SSD1306 Datasheet
- 74HC595 Datasheet

### Original Plaits Code
- https://github.com/pichenettes/eurorack/tree/master/plaits

### Hardware Discovery Methods
1. Continuity testing from known components to H750 pins
2. Hardware bring-up with register inspection on our own unit
3. PCB trace following from high-res photos

## Firmware Image & Flashing

### Memory Map

```
0x08000000 - 0x0801FFFF : Internal Flash (128KB) - Bootloader
0x24000000 - 0x2407FFFF : AXI SRAM (512KB) - Program code runs here
0x90000000 - 0x90FFFFFF : QSPI Flash (memory-mapped) - Wavetables/samples
```

### QSPI Image Format

Header at offset 0x00 (16 bytes):
```
Bytes 0-3:  Firmware size (max 512KB / 0x80000)
Bytes 4-7:  Checksum (sum of all firmware bytes)
Bytes 8-15: Reserved
```

Firmware at offset 0x10:
- Copied to AXI SRAM at 0x24000000
- First word: Initial stack pointer (must point into valid RAM)
- Second word: Reset vector (must point into the AXI SRAM app region)

### Building & Packaging

```sh
make -C plaits brains          # build the app image
make -C plaits brains-package  # wrap it as a QSPI image (needs brain_surgery)
```

`brains-package` uses the `chksum` header tool from an external
[brain_surgery](https://github.com/rj1804/brain_surgery) checkout. Point
`BRAIN_SURGERY_DIR` at it (default: `plaits/brain_surgery`):

```sh
make -C plaits brains-package BRAIN_SURGERY_DIR=/path/to/brain_surgery
```

### Bootloader Migration Note

If your currently installed `brain_surgery` build still enforces the older
256KB (`0x40000`) app limit, reflash the updated bootloader before flashing
larger Brains app images.

### Flashing via USB Mass Storage

The brain_surgery bootloader exposes QSPI as a raw USB mass storage device:

1. Unplug USB
2. Hold LEFT button
3. Plug in USB while holding
4. Write the `.qspi.bin` image to the device
5. Press RIGHT button to exit and boot firmware

Initial bootloader installation requires SWD (see the brain_surgery repo).

## USB MIDI + Adaptive Polyphony (v1)

The Brains app supports USB MIDI input via TinyUSB (class-compliant MIDI device):

- Core mapped MIDI messages:
  - Note on / note off
  - Velocity
  - Pitch bend (global)
  - Mod wheel CC1
  - Sustain pedal CC64
- Channel mode defaults to omni (all channels accepted).
- CV merge behavior:
  - MIDI drives note/gate.
  - CV modulation paths remain active (FM/timbre/morph/model paths unchanged).
- Polyphony architecture:
  - Wrapper-based (`PolyVoice`) around existing `Voice`.
  - No per-engine polyphonic rewrite required in v1.
  - Hard cap is 8 voices.
- Voice allocation policy:
  - Free voice first.
  - If all voices are busy, steal oldest voice.
  - Sustain pedal holds note-offs until pedal release.
- Adaptive voice cap:
  - Runtime callback load is measured via DWT cycle counter.
  - Effective max voices is reduced under sustained overload and raised again under stable headroom.

## Notes

- Pin mapping was verified by hardware bring-up (see `brains/PIN_MAPPING.md`)
- The H750's performance headroom allows for potential enhancements
- 1MB RAM enables larger wavetables or multiple voices

## Persistent Storage Implementation

The original Plaits uses internal flash for settings storage via stmlib's `ChunkStorage`.
The H750 only has 128KB internal flash (used by bootloader), so we need an alternative.

### Storage Options

| Option | Capacity | Interface | Pros | Cons |
|--------|----------|-----------|------|------|
| **I2C EEPROM (24256)** | 32KB | I2C1 | No erase needed, simple, dedicated | Slower than flash |
| QSPI Flash | 8MB | QUADSPI | Fast, large | Sector erase, shares with firmware |
| Backup SRAM | 4KB | Memory | Instant, no wear | Needs VBAT for power-off |

**Recommended: I2C EEPROM** - Brains has a 24256 (32KB) EEPROM on I2C1.

### I2C EEPROM (24256)

**Chip:** M24256 or equivalent, 256Kbit (32KB)

**I2C1 Pins:**
| Signal | Pin | AF |
|--------|-----|-----|
| SCL | PB6 | AF4_I2C1 |
| SDA | PB7 | AF4_I2C1 |

**I2C Address:** 0x50 (typical for 24xxx series, may have A0-A2 pins)

**Specs:**
- 32KB capacity (way more than needed)
- 64-byte page writes
- 5ms write cycle time
- No sector erase needed (byte/page addressable)
- 1M+ write cycles

### Implementation Tasks

1. **Create I2C driver** in `plaits/drivers/i2c.cc`
2. **Create EepromStorage class** in `plaits/drivers/eeprom_storage.h`:
   ```cpp
   class EepromStorage {
    public:
     bool Init(PersistentData* persistent_data, State* state);
     void SavePersistentData();  // Calibration data
     void SaveState();           // Engine, octave, etc.
    private:
     void Write(uint16_t addr, const uint8_t* data, size_t len);
     void Read(uint16_t addr, uint8_t* data, size_t len);
   };
   ```
3. **Replace DummyChunkStorage** with EepromStorage in `settings.h`
4. **Storage format:** Simple layout with checksums
   ```
   0x0000 - 0x007F : PersistentData (calibration) + checksum
   0x0080 - 0x00FF : State + checksum
   0x0100 - 0x7FFF : Reserved for future use
   ```

### Data Stored

| Data | Size | Update Frequency |
|------|------|------------------|
| PersistentData (calibration) | ~100 bytes | Rarely (calibration only) |
| State (engine, octave, etc.) | 8 bytes | On every settings change |

### QSPI Flash (Alternative)

If EEPROM is not available or for larger storage needs, QSPI can be used.
The external brain_surgery bootloader provides a QSPI driver reference
(see `BRAIN_SURGERY_DIR` above):

```c
int  qspi_flash_init(void);
void qspi_write_data(uint32_t addr, const uint8_t *src, int size);
void qspi_read_data (uint32_t addr,       uint8_t *dst, int size);
```

**QSPI Pins:** PB2 (CLK), PB10 (NCS), PD11 (IO0), PD12 (IO1), PE2 (IO2), PD13 (IO3)

## Next Steps

1. **Persistent storage** - wire up the I2C EEPROM driver for settings
2. **Calibration UI** - expose ADC calibration through the module buttons
3. **Hardware testing** - verify all CV inputs, outputs, and USB MIDI on unit
4. **Upstream sync** - keep DSP sources in line with pichenettes/eurorack
5. **Port Plaits** once we have working firmware reference
