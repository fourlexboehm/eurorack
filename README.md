Mutable Instruments' Eurorack Modules.

* [Blades](http://mutable-instruments.net/modules/blades): Dual multimode filter.
* [Blinds](http://mutable-instruments.net/modules/blinds): Quad VC-polarizer.
* [Braids](http://mutable-instruments.net/modules/braids): Macro-oscillator.
* [Branches](http://mutable-instruments.net/modules/branches): Dual Bernoulli gate.
* [Clouds](http://mutable-instruments.net/modules/clouds): Texture synthesizer.
* [Ears](http://mutable-instruments.net/modules/ears): Contact microphone.
* [Edges](http://mutable-instruments.net/modules/edges): Quad chiptune digital oscillator.
* [Elements](http://mutable-instruments.net/modules/elements): Modal synthesizer.
* [Frames](http://mutable-instruments.net/modules/frames): Keyframer/mixer.
* [Grids](http://mutable-instruments.net/modules/grids): Topographic drum sequencer.
* [Kinks](http://mutable-instruments.net/modules/kinks): Utility module - rectifier, analog logic, S&H, noise.
* [Links](http://mutable-instruments.net/modules/links): Utility module - buffer, mixer.
* [Marbles](http://mutable-instruments.net/modules/marbles): Random sampler.
* [Peaks](http://mutable-instruments.net/modules/peaks): Dual trigger converter.
* [Plaits](http://mutable-instruments.net/modules/plaits): Macro oscillator.
* [Rings](http://mutable-instruments.net/modules/rings): Resonator.
* [Ripples](http://mutable-instruments.net/modules/ripples): Liquid 2-pole BP, 2-pole LP and 4-pole LP filter.
* [Shades](http://mutable-instruments.net/modules/shades): Triple attenuverter.
* [Shelves](http://mutable-instruments.net/modules/shelves): EQ filter.
* [Stages](http://mutable-instruments.net/modules/stages): Segment generator.
* [Streams](http://mutable-instruments.net/modules/streams): Dual dynamics gate.
* [Tides](http://mutable-instruments.net/modules/tides): Tidal modulator.
* [Veils](http://mutable-instruments.net/modules/veils): Quad VCA.
* [Volts](http://mutable-instruments.net/modules/volts): +5V power module.
* [Warps](http://mutable-instruments.net/modules/warps): Meta-modulator.
* [Yarns](http://mutable-instruments.net/modules/yarns): MIDI interface.

Brains port (Plaits on Behringer Brains hardware)
=================================================

This repo also carries a community port of Plaits to Brains hardware
(STM32H750 MCU, PCM5100A DAC, SSD1306 OLED, 74HC595 LED chain, USB MIDI).
The synthesis DSP is unchanged from upstream Plaits; only the
hardware-facing drivers are Brains-specific. Details and pin map:
`plaits/BRAINS_PORT.md`, `plaits/brains/PIN_MAPPING.md`.

Prerequisites
-------------

- ARM GCC toolchain. On macOS: `brew install osx-cross/arm/arm-gcc-bin@10`
  (the Brains profile defaults to `TOOLCHAIN_PATH=/opt/homebrew/`).
- Submodules: `git submodule update --init` (stmlib fork, TinyUSB, bootloaders).

1. Install the bootloader (one time only).

   Brains can't boot third-party code on its own, so the first step is
   replacing its bootloader with [brain_surgery](https://github.com/rj1804/brain_surgery),
   a separate open-source project flashed once over SWD with a hardware
   debugger (e.g. ST-Link) — follow that repo's README. From then on the
   module boots our images from QSPI flash and exposes the flash chip as a
   USB drive for easy updates. If your brain_surgery build still enforces
   the older 256KB app limit, reflash it before continuing.

2. Build the app.

   ```sh
   make -C plaits brains
   ```

   (`make -C plaits` alone still builds original Plaits; `HARDWARE=brains`
   from the repo root works too.)

3. Package a flashable image.

   The bootloader expects a 16-byte header (size + checksum) on every
   image. The tool that stamps it, `chksum`, lives in the brain_surgery
   repo, so clone that next to this repo, build the tool with
   `make -C /path/to/brain_surgery chksum`, then run:

   ```sh
   make -C plaits brains-package BRAIN_SURGERY_DIR=/path/to/brain_surgery
   ```

4. Flash it.

   Unplug USB, hold LEFT, plug USB back in, write the `.qspi.bin` image to
   the device, then press RIGHT to boot.

   Or do steps 3–4 in one go (auto-detects the USB disk;
   `FLASH_DEVICE=/dev/rdiskX` overrides it):

   ```sh
   make -C plaits brains-flash BRAIN_SURGERY_DIR=/path/to/brain_surgery
   ```

`plaits/makefile.brains` is kept only as a compatibility shim. New work should
use `plaits/makefile` with `HARDWARE=brains`, so the Brains build settings do
not drift from the main Plaits build entry point.

License
=======

Code (AVR projects): GPL3.0.

Code (STM32F projects): MIT license.

Hardware: cc-by-sa-3.0

By: Emilie Gillet (emilie.o.gillet@gmail.com)

Guidelines for derivative works
===============================

**Mutable Instruments is a registered trademark.**

The name "Mutable Instruments" should not be used on any of the derivative works you create from these files.

We do not recommend you to keep the original name of the Mutable Instruments module for your derivative works.

For example, your 5U adaptation of Mutable Instruments Clouds can be called "Foobar Modular - Particle Generator".
