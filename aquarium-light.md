# Aquarium Light

## Overview
This guide covers the dimmable light on its own or alongside the feeder. Set
`ENABLE_LIGHT = true` in `aquarium.ino`, and set `ENABLE_FEEDER` according to
your build. The ESP32-C3 uses NTP time, PWM, and a MOSFET switching stage.
The parts below describe our 12 V light; check your strip's actual power draw
and component datasheets when adapting it.

## Hardware

| Component | Role |
|---|---|
| ESP32 C3 Mini | Controller, WiFi, NTP, PWM |
| XL4015 buck converter | 12V → 5V for ESP32 |
| IRFB7545 MOSFET | Switches 12V LED strip |
| BC337 NPN transistor | Level shifts 3.3V GPIO to 5V gate drive |
| 12V 24W PSU | Power supply used in our build |
| 2835 double row LED strip | Grow light output |

## Wiring

### Power
- 12V PSU → XL4015 IN+ / IN- (set output to 5V)
- XL4015 OUT+ → ESP32 5V pin
- XL4015 OUT- → ESP32 GND
- 12V PSU → LED strip positive
- Common GND throughout
- If the feeder is also fitted, its ULN2003 board uses the same regulated 5 V
  and common ground; see [feeder wiring](feeder.md).

### Gate drive (inverted logic)
- ESP32 GPIO3 → 10kΩ → BC337 base
- BC337 emitter → GND
- BC337 collector → 100Ω → MOSFET gate
- 5V → 10kΩ pullup → MOSFET Gate

### LED switching
- LED strip negative → MOSFET Drain (middle pin)
- MOSFET Source (right pin) → GND

## Component Pinouts

### BC337
- Base → 10kΩ → GPIO3
- Emitter → GND
- Collector → 100Ω → MOSFET gate + 10kΩ pullup to 5V

BC337 lead order varies by manufacturer and package. Identify the base,
collector, and emitter from the datasheet for the exact part in hand rather
than copying a left-to-right drawing. For example, [onsemi's BC337
datasheet](https://www.onsemi.com/pdf/datasheet/bc337-fsc-d.pdf) identifies
its own package pins.

### IRFB7545 (flat face toward you, legs down)
- Left → Gate
- Middle → Drain → LED strip negative
- Right → Source → GND

Check the pinout and gate-drive requirements for your exact MOSFET. The
[IRFB7545 datasheet](https://www.infineon.com/dgdl/Infineon-IRFB7545-DataSheet-v01_01-EN.pdf?fileId=5546d462533600a401535619e1ca1e66)
specifies its low on-resistance at 10 V gate drive; the 5 V drive in this
build needs a load and temperature check before being copied to a different
strip.

## Logic (inverted)
| GPIO3 | BC337 | MOSFET | LEDs |
|---|---|---|---|
| HIGH (3.3V) | ON | OFF | OFF |
| LOW (0V) | OFF | ON | ON |

## Firmware
- Connect to WiFi and synchronize time via NTP
- Use Europe/Oslo local time, including daylight-saving changes
- Ramp the light from 0% to 20% between 09:00 and 10:00
- Hold the light at 20% PWM from 10:00 to 18:00
- Ramp the light from 20% to 0% between 18:00 and 19:00
- Keep the light off outside 09:00–19:00
- Fail dark until time synchronization succeeds

`MAX_BRIGHTNESS_PERCENT` is the maximum PWM duty cycle, not a measurement of
the light level reaching the aquarium. The current value is intentionally
limited to 20% of the strip's configured PWM range.

## Power Budget
Measure or calculate the strip's actual 12 V power draw. Size the PSU for
that load plus the buck converter's input power, with headroom. If the feeder
is present, include the ESP and motor current. Do not infer a safe strip
length from LED count alone; strips of the same type can differ in current.

## Notes
- Logic is inverted — account for this in firmware
- XL4015 has onboard voltage display — set to exactly 5.0V before connecting ESP32
- Common GND shared between 12V and 5V systems
- Do not connect USB and the external supply at the same time on this board.
