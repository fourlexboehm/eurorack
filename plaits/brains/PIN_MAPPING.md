# Brains Hardware Pin Mapping

Hardware pin reference for the Brains port, verified by hardware bring-up
and cross-checked against the brain_surgery bootloader sources.

## Status

| Category | Status |
|----------|--------|
| SSD1306 OLED | ✅ verified on hardware |
| Buttons | ✅ verified on hardware |
| QSPI Flash | ✅ verified on hardware |
| Debug UART | ✅ verified on hardware |
| I2C EEPROM (24256) | ⚠️ IDENTIFIED - PB6/PB7, needs I2C addr verification |
| Audio DAC (SPI3/I2S3) | ✅ CONFIRMED - PC10/PC12 + DMA2 Stream1 (SPI3_TX) |
| DAC MCLK | ✅ NOT USED - PCM5100A runs in PLL mode from BCK |
| LED Shift Register | ✅ CONFIRMED - SPI4 (PE6/PE12) + PE4 latch |
| ADC Pins | ✅ verified on hardware - 14 channels identified |
| ADC Channel Mapping | ⚠️ SUGGESTED - sequence order inferred, needs hardware verification |
| Trigger Input | ✅ CONFIRMED - ADC1 DMA index 12 (PB1 / CH5) |

## MCU: STM32H750VBT6

- Cortex-M7 @ 480MHz
- 128KB internal flash (bootloader)
- 1MB SRAM (512KB AXI SRAM + other)
- QSPI flash: 2MB external (Winbond 25Q)

---

## SSD1306 OLED Display (SPI2)

| Signal | Pin | Alternate Function | Notes |
|--------|-----|-------------------|-------|
| SCK    | PB13 | AF5_SPI2 | Clock |
| MOSI   | PB15 | AF5_SPI2 | Data |
| CS     | PB12 | GPIO Output | Directly controlled |
| DC     | PB14 | GPIO Output | Data/Command select |
| RST    | PD8  | GPIO Output | Reset (active low) |

**Interface:** SPI Mode 0 (CPOL=0, CPHA=0), Master, 8-bit
**Display:** 128x64 pixels, monochrome

---

## Buttons

| Button | Pin | Notes |
|--------|-----|-------|
| LEFT   | PD10 | GPIO Input with internal pullup |
| RIGHT  | PD9  | GPIO Input with internal pullup |

**Active:** LOW (buttons pull to ground when pressed)

---

## QSPI Flash (Winbond 25Q16)

| Signal | Pin | Alternate Function |
|--------|-----|-------------------|
| CLK    | PB2  | AF9_QUADSPI |
| NCS    | PB10 | AF9_QUADSPI |
| IO0    | PD11 | AF9_QUADSPI |
| IO1    | PD12 | AF9_QUADSPI |
| IO2    | PE2  | AF9_QUADSPI |
| IO3    | PD13 | AF9_QUADSPI |

**Size:** 2MB (memory-mapped at 0x90000000)

---

## Debug UART (UART7)

| Signal | Pin | Alternate Function |
|--------|-----|-------------------|
| TX     | PB4 | AF11_UART7 |
| RX     | PB3 | AF11_UART7 |

**Baud:** 115200, 8N1
**Note:** TX/RX swapped (UART swap feature enabled)

---

## Audio DAC - PCM5100A (SPI3/I2S3)

**✅ Verified on hardware**

The audio DAC uses **SPI3 in I2S mode** (I2S3). SAI is not used by this port.
WS (LRCK) is generated internally by the SPI3 peripheral; PA4 is in Analog mode (not AF), confirming no external WS pin.

| Signal | Pin | Alternate Function | PCM5100A Pin |
|--------|-----|-------------------|--------------|
| CK (BCK) | **PC10** | AF6_I2S3_CK | BCK |
| SD (Data) | **PC12** | AF6_I2S3_SD | DIN |
| WS (LRCK) | internal | SPI3 generates WS | LRCK |

**DMA:** DMA2 Stream 1, DMAMUX1 Channel 9, request **62 (SPI3_TX)**
**DMA buffer:** AXI SRAM location, double-buffered
**NDTR:** 8 halfwords per half-buffer (4 stereo frames, very low latency)

**Resulting peripheral configuration:**
- SPI3_CR1 = 0x00000201 (SPE=1, SSI=1)
- SPI3_CFG1 = 0x00078027 (DSIZE=7/8-bit frames, MBR=/16, TXDMAEN)
- SPI3_CFG2 = 0x80000000
- GPIOC_AFR1: PC10=AF6, PC12=AF6 ✓
- DMAMUX1_CH9 = 0x3E = 62 = SPI3_TX ✓

---

## LED Shift Register - 74HC595 (SPI4)

**✅ Verified on hardware**

This port uses **SPI4** for LED data, NOT SPI3. SPI3 is used for audio (I2S3).

| Signal | Pin | Alternate Function | 74HC595 Pin |
|--------|-----|-------------------|-------------|
| SRCLK (Clock) | **PE12** | AF5_SPI4_SCK | Pin 11 (SRCLK) |
| SER (Data) | **PE6** | AF5_SPI4_MOSI | Pin 14 (SER) |
| RCLK (Latch) | **PE4** | GPIO Output | Pin 12 (RCLK) |
| Enable/clear | **PE11** | GPIO Output | Held high |

**Resulting peripheral configuration:**
- GPIOE_MODER: PE4=Output, PE6=AF, PE11=Output, PE12=AF ✓
- GPIOE_AFR0: PE6=AF5 (SPI4_MOSI) ✓
- GPIOE_AFR1: PE12=AF5 (SPI4_SCK) ✓

**LEDs:** 10 bi-color total (eight model + two button LEDs) via 3x 74HC595
**Protocol:** Three bytes are shifted MSB-first while PE4 is low, then latched
by raising PE4. PE11 remains high.

**Previous incorrect assumption:** PC10/PC12 (SPI3) — those pins are used for I2S3 audio.

---

## ADC - CV Inputs & Potentiometers

**✅ Verified on hardware**

ADC1 uses a **single 13-channel regular sequence**, continuous mode, DMA circular.
There are **no injected conversions** — everything runs in one scan.

**ADC1_CFGR = 0x80003003:** DMAEN=1, DMACFG=1 (circular), CONT=1 (continuous)

### ADC1 Sequence (verified)

| SQ | CH | Pin | Suggested Function |
|----|----|-----|--------------------|
| 1  | 10 | PC0 | FREQUENCY pot |
| 2  | 11 | PC1 | TIMBRE attenuverter (verified) |
| 3  | 16 | PA0 | TIMBRE pot |
| 4  | 17 | PA1 | MORPH pot |
| 5  | 14 | PA2 | CV input (provisional) |
| 6  | 15 | PA3 | CV input (provisional, not V/OCT) |
| 7  | 18 | PA4 | CV input (provisional) |
| 8  | 3  | PA6 | HARMONICS CV IN (verified) |
| 9  | 7  | PA7 | MORPH CV IN (verified) |
| 10 | 4  | PC4 | FM CV IN (verified) |
| 11 | 8  | PC5 | TIMBRE CV IN (verified) |
| 12 | 9  | PB0 | LEVEL CV IN (verified) |
| 13 | 5  | PB1 | TRIG IN (verified) |

**ADC2:** single channel, CH19 → PA5 (**V/OCT verified by hardware bring-up**)

**ADC3:** CH12 is used for **HARMONICS pot** (verified on hardware)

**All analog pins confirmed by hardware bring-up (all set to analog mode).**

**Previous incorrect assumption:** separate regular + injected sequences — verification shows it is one flat 13-channel regular sequence.

### Hardware Verification Control Mapping

The following logical control mapping was verified from OLED ADC diagnostics
while turning controls on hardware:

| Logical Control | Source | Status |
|----------------|--------|--------|
| TIMBRE pot | ADC1 DMA index 0 | ✅ verified |
| TIMBRE attenuverter | ADC1 DMA index 1 | ✅ verified |
| MORPH pot | ADC1 DMA index 2 | ✅ verified |
| MORPH attenuverter | ADC1 DMA index 3 | ✅ verified |
| FREQUENCY pot | ADC1 DMA index 4 | ✅ verified |
| FM attenuverter | ADC1 DMA index 5 | ✅ verified |
| HARMONICS pot | ADC3 CH12 | ✅ verified |

This mapping is reflected in `drivers/pots_adc.cc` and `drivers/cv_adc.cc`.

### Hardware Verification CV Finding

- `V/OCT` is on **ADC2 CH19 / PA5** (shown as `A2` on OLED diagnostics).
- Higher pitch CV gives lower raw ADC counts (inverted slope), which is expected
  and handled by Plaits calibration.
- `MODEL CV IN` maps to **ADC1 DMA index 6**.
- `HARMONICS CV IN` maps to **ADC1 DMA index 7**.
- `MORPH CV IN` maps to **ADC1 DMA index 8**.
- `FM CV IN` maps to **ADC1 DMA index 9**.
- `TIMBRE CV IN` maps to **ADC1 DMA index 10**.
- `LEVEL CV IN` maps to **ADC1 DMA index 11**.
- `TRIG IN` maps to **ADC1 DMA index 12**.

---

## Trigger Input

**✅ CONFIRMED - ADC-based**

`TRIG IN` maps to **ADC1 DMA index 12** (`PB1 / ADC1 CH5`).

---

## DAC Master Clock (MCLK)

**✅ NOT USED - PCM5100A runs in PLL mode from BCK**

No MCLK pin configured. SPI3/I2S3 generates only BCK (PC10) and SD (PC12).
WS/LRCK is generated internally by the SPI3 peripheral — no external pin.

---

## GPIO Ports Summary

| Port | Usage |
|------|-------|
| GPIOA | ADC inputs (PA0-7 analog), ADC2 (PA5), I2S3 WS internal |
| GPIOB | SPI2 (OLED), UART7, QSPI, I2C1 (EEPROM), ADC (PB0-1) |
| GPIOC | I2S3/SPI3 audio (PC10=BCK, PC12=DIN), ADC inputs (PC0-1, PC4-5) |
| GPIOD | Buttons, QSPI, OLED_RST |
| GPIOE | SPI4 LEDs (PE6=MOSI, PE4=latch, PE11=enable, PE12=SCK), QSPI |
| GPIOF | Unused or minimal |
| GPIOG | Unused or minimal |

---

## I2C EEPROM - 24256 (I2C1)

**Chip:** 24256 (M24256 or equivalent) - 256Kbit (32KB) I2C EEPROM

| Signal | Pin | Alternate Function |
|--------|-----|-------------------|
| SCL | PB6 | AF4_I2C1 |
| SDA | PB7 | AF4_I2C1 |

**I2C Address:** 0x50 (typical, verify with A0-A2 pin strapping)

**Specs:**
- 32KB capacity
- 64-byte page writes
- 5ms write cycle
- 1M+ write endurance

**Usage:** Persistent storage for calibration data and state (engine, octave, etc.)

---

## Memory Map

| Address | Size | Description |
|---------|------|-------------|
| 0x08000000 | 128KB | Internal Flash (bootloader) |
| 0x24000000 | 512KB | AXI SRAM (program execution) |
| 0x30000000 | 128KB | SRAM1 |
| 0x30020000 | 128KB | SRAM2 |
| 0x30040000 | 32KB | SRAM3 |
| 0x38000000 | 64KB | SRAM4 (D3 domain - BDMA accessible) |
| 0x90000000 | 2MB | QSPI Flash (memory-mapped) |

---

## Firmware Image Format

QSPI flash header (16 bytes at offset 0x00), as expected by the
brain_surgery bootloader:
```
Bytes 0-3:  Firmware size (little-endian, max 0x80000 = 512KB)
Bytes 4-7:  Checksum (sum of all firmware bytes)
Bytes 8-15: Reserved
```

Firmware starts at offset 0x10:
- Copied to AXI SRAM at 0x24000000 before boot
- First word: initial stack pointer (must point into valid RAM)
- Second word: reset vector (must point into the AXI SRAM app region)

Use `make brains-package` (with `BRAIN_SURGERY_DIR` pointing at a
brain_surgery checkout) to generate a correctly headed image.

---

## Clock Configuration

Reference clock tree (configured by the bootloader; the app inherits it):

- HSE: 8MHz crystal
- PLL: PLLM=4, PLLN=400, PLLP=2 → SYSCLK = 400MHz
- AHB: SYSCLK/2 = 200MHz
- APB1/2/3/4: HCLK/2 = 100MHz

---

## Peripheral Address Reference

| Peripheral | Address | Usage |
|------------|---------|-------|
| SPI2 | 0x40003800 | OLED Display |
| SPI3 / I2S3 | 0x40003C00 | Audio DAC (I2S3, PC10/PC12) |
| SPI4 | 0x40013400 | LED Shift Registers (PE6/PE12, PE4 latch, PE11 enable) |
| SAI1 | 0x40015800 | NOT USED (all registers zero) |
| I2C1 | 0x40005400 | EEPROM |
| ADC1 | 0x40022000 | CV/Pot inputs (13-ch regular sequence) |
| ADC2 | 0x40022100 | PA5 single channel |
| ADC3 | 0x58026000 | HARMONICS pot (CH12) + jack-sense scan |
| DMA1 | 0x40020000 | ADC DMA |
| DMA2 | 0x40020400 | Audio DMA (Stream1 → SPI3_TX) |
| DMAMUX1 CH9 | 0x40020824 | Request 62 = SPI3_TX |
| QUADSPI | 0x52005000 | External Flash |
| GPIOA | 0x58020000 | |
| GPIOB | 0x58020400 | |
| GPIOC | 0x58020800 | |
| GPIOD | 0x58020C00 | |
| GPIOE | 0x58021000 | |

---

## References

- STM32H750 Reference Manual (RM0433)
- STM32H750 Datasheet
- PCM5100A Datasheet
- SSD1306 Datasheet
- 74HC595 Datasheet
- brain_surgery bootloader (external, optional)
