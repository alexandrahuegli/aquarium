# Fish Feeder

This guide covers the feeder on its own or alongside the light. The original
printed feeder designs and ESP8266 sketch are credited in the [README](README.md).
Our sketch uses an ESP32-C3 Super Mini and shares its Wi-Fi connection with the
light when both are enabled.

## Parts

- ESP32-C3 Super Mini
- 5 V 28BYJ-48 motor and ULN2003 board
- Regulated 5 V supply for the ESP and motor; allow at least 1 A and check its
  voltage while the motor moves
- Printed tray, carousel, mount, and lid sized for the desired food portions

For a feeder-only build, provide regulated 5 V directly. In our combined
build, a 12 V supply feeds an XL4015 buck converter set to 5 V. The light has
its own 12 V branch; see [the light guide](aquarium-light.md).

## Wiring

Disconnect all power before changing connections. Wire the regulated 5 V to
the ESP's **5V** pin and the ULN2003 **+** pin. Wire their grounds together,
including the supply ground. Plug the motor's five-wire connector into the
ULN2003 board, and connect its four inputs as follows:

| ULN2003 | ESP32-C3 GPIO |
|---|---:|
| IN1 | 10 |
| IN2 | 7 |
| IN3 | 6 |
| IN4 | 5 |

These are GPIO numbers, not ESP8266 `D` pin labels. GPIO5–7 also have JTAG
functions, but this sketch configures them as outputs. GPIO3 is used by the
light only when `ENABLE_LIGHT` is `true`. No physical feed button is configured.

On **our** ULN2003 board, the four power-area pins read `-`, `+`, then two
unlabelled jumper pins. Ground goes to `-`, 5 V goes to `+`, and a two-pin
jumper cap (or short female-to-female Dupont wire) bridges only the two
unlabelled pins. The jumper supplies the motor common wire. Never bridge
`-` and `+`. Check your own board's labels; layouts vary. The board's
`5V–12V` marking describes possible supply voltages for different motors;
the motor marked **5VDC** must receive about 5 V.

The ESP32-C3 Super Mini's USB and 5 V pin share a power path. In this build,
do not connect USB and the external supply at the same time. Disconnect the
12 V supply before USB flashing, and disconnect USB before using external
power. A buck converter display can show USB voltage while its input is off;
that does not confirm its output under motor load.

## Firmware and controls

Set `ENABLE_FEEDER = true` near the top of `aquarium.ino`. Set `ENABLE_LIGHT`
for your build; the feeder does not require a light. Configure local Wi-Fi in
the ignored `secrets.h` file as described in the [README](README.md).

In normal mode (`TEST_MODE = false`), the default feed times are **09:30 and
18:30 Europe/Oslo time**. The ESP must obtain a valid clock from NTP before
scheduled feeding. Each scheduled slot is recorded in ESP storage before the
motor moves, preventing another scheduled portion in that minute after a
reboot. An outage spanning a feed time can miss that feed. The feeder has no
position sensor, so a stalled motor or interrupted move can misalign the
carousel; check its position after a power interruption.

Once Wi-Fi connects, open `http://<ESP-IP>/` on the same network. The serial
monitor prints the IP. The page supports Feed now, start/stop automatic
feeding, manual forward/backward steps, and a portion setting of 1–200 full
steps. Portion changes last until restart; the default is 66. The page is
embedded in the sketch: there is no separate hotspot or SPIFFS upload. Its
controls have no login, so keep the ESP on a trusted local network and do not
forward its port to the internet.

`ENABLE_SHAKE` controls the original forward/backward movement after a feed.
It is currently `false` because the first printed carousel resisted it. The
sequence remains in the sketch if a freer carousel makes it useful.

## Calibrate before adding food

1. Check that the carousel turns freely without the motor attached. Remove
   rubbing edges and keep the motor shaft free of side load.
2. With the hopper empty, set `TEST_MODE = true`, compile, and upload. The
   first automatic cycle starts about 30 seconds after boot, then repeats
   every 30 seconds. Stop automatic feeding on the page or disconnect power
   when finished. Test mode is never suitable for a filled hopper.
3. Mark the motor shaft and carousel. Confirm the shaft and carousel both
   advance; a turning shaft with a stationary carousel means the coupling
   slips. A shaft that stops only when attached points to mechanical load.
4. Measure the ULN2003 supply while the motor moves. If it sags, fix the
   supply or connections before relying on the feeder.
5. Choose the number of compartments, then calibrate full steps per portion
   on the assembled print. The 28BYJ-48 is nominally about 2048 full steps
   per output revolution; the actual gearbox ratio and missed steps can
   change where it lands. At two feeds per day, 30 compartments last 15 days.
6. Set `TEST_MODE = false`, compile, and upload before filling the hopper.
   Check several real portions and the carousel's alignment over a full turn.

The feeder runs on the ESP itself. A Raspberry Pi or Home Assistant can be
added later for monitoring and manual control without taking over the daily
schedule.
