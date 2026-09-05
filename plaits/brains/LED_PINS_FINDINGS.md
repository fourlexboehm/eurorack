# Brains LED Shift Register Pin Findings

> Confirmed pinout: PE4 is the latch, PE6 is data, PE12 is clock, and PE11
> is held high as enable/clear. The observations below are retained as the
> historical hardware search log.

## Hardware
- 3x 74HC595 shift registers
- 12 LEDs total: 10 bi-color LEDs + 2 button LEDs
- 74HC595 pinout: SER(data)=14, SRCLK(clock)=11, RCLK(latch)=12, OE=13(active-low), SRCLR=10(needs HIGH)

## Confirmed Pins
- **PE11 = Latch (RCLK)** - Toggling PE11 alone causes LEDs to flash/toggle

## Binary Search Results

### Port-level findings:
- All ports (A+B+C+D+E) toggling together: Pattern CHANGES (off→some→more→off)
- Port E alone: Flashing
- PE9,10,11,12: Flashing
- PE11,12: Brief flashes then nothing
- PE11 alone: Flashing (latch confirmed)
- PE12 alone: No effect

### Removal tests (others HIGH, some toggling):
- PE11 + A toggling, B/C/D/E HIGH: Not changing
- PE11 + B toggling, A/C/D/E HIGH: Not changing
- PE11 + A+C toggling: Not changing
- PE11 + A+D toggling: Not changing

### Full removal tests (all toggling):
- Remove A (B+C+D+E toggling): All off
- Remove B (A+C+D+E toggling): All off

## Key Observations
1. Latch (PE11) definitely works - toggling it alone flashes LEDs
2. When ALL pins toggle, pattern changes - clock/data ARE among our pins
3. Removing port A or B breaks everything (all off) - critical pin(s) there
4. Need to find clock and data pins - they're likely on different ports
5. SRCLR might need to stay HIGH - toggling it LOW clears the register

## Next Steps
- Clock and data are likely split across ports (A has one, another port has the other)
- Need to identify which specific pins in A and which other port
- Try: PE11 + half of A + half of other ports systematically
