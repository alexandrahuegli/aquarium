# Aquarium Light Controller

An ESP32-C3 Mini controller for a dimmable 12 V LED-strip aquarium light and
a 28BYJ-48 fish feeder. Normal operation uses Oslo local time from NTP for
both schedules; the light uses PWM through a MOSFET stage.

## Project files

- [`aquarium.ino`](aquarium.ino) — firmware and light schedule.
- [`aquarium-light.md`](aquarium-light.md) — hardware, wiring, pinouts, and power notes.
- [`secrets.h.example`](secrets.h.example) — safe template for local Wi-Fi credentials.
- `secrets.h` — local credentials; ignored by Git and must not be committed.
- [`.gitignore`](.gitignore) — keeps `secrets.h` out of Git.

## Current light schedule

The firmware uses Europe/Oslo local time:

| Time | Output |
|---|---|
| 09:00–10:00 | Gradual ramp from 0% to 30% PWM |
| 10:00–18:00 | 30% PWM |
| 18:00–19:00 | Gradual ramp from 30% to 0% PWM |
| 19:00–09:00 | Off |

`30%` is the maximum PWM duty cycle configured in the firmware. It is not a
measurement of the light reaching the plants. The light stays off until the
clock has successfully synchronized with NTP after startup.

## Setup

The commands below assume that `arduino-cli` and the ESP32 board package are
already installed.

1. Create the local credentials file and edit the placeholders:

   ```sh
   cp secrets.h.example secrets.h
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

## Fish feeder

This feeder is adapted from Rospakos's MakerWorld designs:

- [30-Day ESP8266 Fish Feeder for aquarium](https://makerworld.com/en/models/1596873-30-day-esp8266-fish-feeder-for-aquarium)
- [30-Day ESP8266 Fish Feeder V2](https://makerworld.com/en/models/2969208-30-day-esp8266-fish-feeder-v2#profileId-3329675)

Connect the **5 V** 28BYJ-48 motor to its ULN2003 board. Connect ULN2003
`+` and `-` directly to the buck converter's 5 V and ground outputs. Connect
ULN2003 inputs to the ESP32-C3:

| ULN2003 | ESP32-C3 |
|---|---|
| IN1 | GPIO10 |
| IN2 | GPIO7 |
| IN3 | GPIO6 |
| IN4 | GPIO5 |

GPIO3 remains the light output. GPIO5–7 can be used as GPIOs, though they also
serve the chip's external JTAG interface. No physical feed button is configured;
the original sketch's `D5` pin label does not refer to GPIO5 on this board.

The feeder page is at `http://<ESP-IP>/` after the existing Wi-Fi connection
succeeds. Read the IP from the serial monitor. It supports feeding, pausing or
starting automatic feeding, manual steps, and portion size. The default is
66 steps per feed. Portion changes are held in memory and return to 66 after
restart.

`TEST_MODE` near the top of `aquarium.ino` is currently `true`. In this
mode the light stays on at the existing 30% maximum and the feeder starts a
cycle every 30 seconds. Test with the hopper empty. At 66 main steps per cycle,
a nominal 2048-step motor revolution takes about 31 cycles (about 15.5 minutes).
`ENABLE_SHAKE` is currently `false` because the original carousel resisted
the small back-and-forth movement. Set it to `true` after confirming the new
carousel turns freely if you want to try that movement again. Use **Stop automatic
feeding** on the page to halt further test cycles.

After testing, set `TEST_MODE` to `false`, compile, and upload again. Normal
mode restores the existing light schedule and feeds at **09:30 and 18:30
Europe/Oslo time**. Both schedules use the ESP's NTP-synchronized clock. The
feeder does not start a scheduled cycle until that clock is valid. Each daily
feed slot is recorded in ESP storage before the motor starts, so a reboot in
the same minute will not dispense a second portion. A power outage spanning
the scheduled minute will miss that feed; there is no catch-up cycle.

There is no separate `FishFeeder` hotspot or SPIFFS upload. The page is served
from the sketch itself. Anyone on the same local network who can reach the
ESP's IP can control the feeder, so keep this on a trusted network.

Before relying on it, check the buck output at 5.0 V with a meter while the
motor is running, and check that the 12 V PSU and buck have enough capacity for
the light, ESP, and motor together. A motor voltage dip can reboot the ESP.
Test the carousel direction and portion with
the hopper empty first. GPIO outputs do not power the motor directly.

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
