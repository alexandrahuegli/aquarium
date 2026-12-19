# Aquarium Light and Feeder

One ESP32-C3 sketch can run an aquarium light, a fish feeder, or both. This
repository documents our build; check the wiring and calibrate the feeder for
your own hardware before relying on it. Normal schedules use Europe/Oslo time
from NTP.

## Project files

- [`aquarium.ino`](aquarium.ino) — firmware for either or both devices.
- [`aquarium-light.md`](aquarium-light.md) — light hardware and wiring.
- [`feeder.md`](feeder.md) — feeder hardware, wiring, and calibration.
- [`secrets.h.example`](secrets.h.example) — safe template for local Wi-Fi credentials.
- `secrets.h` — local credentials; ignored by Git and must not be committed.
- [`.gitignore`](.gitignore) — keeps `secrets.h` out of Git.

## Choose a build

Set these constants near the top of `aquarium.ino` before compiling:

| Build | `ENABLE_LIGHT` | `ENABLE_FEEDER` |
|---|---|---|
| Light only | `true` | `false` |
| Feeder only | `false` | `true` |
| Both (this build) | `true` | `true` |

The checked-in defaults enable both and set `TEST_MODE` to `false`. The light
uses GPIO3; the feeder uses GPIO10, GPIO7, GPIO6, and GPIO5. Each hardware
guide can be followed independently. Both schedules run on the ESP, so the
Raspberry Pi and Home Assistant are optional.

## Current light schedule

| Time | Output |
|---|---|
| 09:00–10:00 | Gradual ramp from 0% to 20% PWM |
| 10:00–18:00 | 20% PWM |
| 18:00–19:00 | Gradual ramp from 20% to 0% PWM |
| 19:00–09:00 | Off |

`20%` is the maximum PWM duty cycle configured in the firmware. It is not a
measurement of the light reaching the plants. In normal mode, the light stays
off until the clock has successfully synchronized with NTP after startup.

## Setup

The commands below assume that `arduino-cli` and the ESP32 board package are
already installed.

1. Create the local credentials file and edit the Wi-Fi and unique OTA password
   placeholders. Keep your existing `secrets.h` if you already configured it;
   add `OTA_PASSWORD` from the example instead of overwriting your Wi-Fi details.

   ```sh
   cp -n secrets.h.example secrets.h
   ```

2. Compile the sketch:

   ```sh
   arduino-cli compile \
     --fqbn esp32:esp32:esp32c3 \
     --board-options PartitionScheme=default,CDCOnBoot=cdc \
     .
   ```

3. Upload it to the controller. Replace the port if needed:

   ```sh
   arduino-cli upload \
     --port /dev/ttyACM0 \
     --fqbn esp32:esp32:esp32c3 \
     --board-options PartitionScheme=default,CDCOnBoot=cdc \
     --verify \
     .
   ```

4. Monitor startup and NTP messages:

   ```sh
   arduino-cli monitor \
     --port /dev/ttyACM0 \
     --config baudrate=115200
   ```

   `CDCOnBoot=cdc` keeps the firmware's USB serial output available for
   monitoring. Stop the monitor before uploading, because both commands need
   exclusive access to `/dev/ttyACM0`.

The first upload must use USB. Once the ESP connects to Wi-Fi, its feeder page
is at `http://<ESP-IP>/` and password-protected Arduino OTA is available on
the local network. See [the feeder guide](feeder.md) for controls and Home
Assistant examples. Keep the default partition scheme for OTA updates.

## Fish feeder

This feeder is adapted from Rospakos's MakerWorld designs:

- [30-Day ESP8266 Fish Feeder for aquarium](https://makerworld.com/en/models/1596873-30-day-esp8266-fish-feeder-for-aquarium)
- [30-Day ESP8266 Fish Feeder V2](https://makerworld.com/en/models/2969208-30-day-esp8266-fish-feeder-v2#profileId-3329675)

With `ENABLE_FEEDER` enabled, the default schedule is **09:30 and 18:30
Europe/Oslo time**, after NTP synchronization. The initial portion setting is
64 full steps for our 32-compartment carousel, which must be calibrated for
your print and motor. See [`feeder.md`](feeder.md) for wiring, the power jumper,
web controls, and testing. `ENABLE_SHAKE` is currently `false`; its movement
remains available for a lower-friction carousel.

For an empty-hopper test, set `TEST_MODE` to `true`: the light, if enabled,
stays at its configured 20% maximum and the feeder, if enabled, cycles every
30 seconds. Set `TEST_MODE` back to `false` before loading food or using the
daily schedules.

## Security

Do not commit `secrets.h` or paste its contents into issues, pull requests, or
public logs. If the real credentials are ever committed or exposed, change the
Wi-Fi password.

## Hardware safety

- Do not connect the LED strip directly to an ESP32 GPIO.
- Verify that the XL4015 output is exactly 5.0 V before connecting the ESP32.
- Disconnect power before changing wiring.
- Read [`aquarium-light.md`](aquarium-light.md) before assembling the MOSFET,
  transistor, buck-converter, and common-ground connections.
