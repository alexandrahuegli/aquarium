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
monitor prints the IP. The page supports Feed now (which skips the next
automatic feed), Skip next automatic feed, Cancel skip, start/stop automatic
feeding, manual forward/backward steps, and a portion setting of 1–200 full
steps. Portion changes last until restart; the default is 64 for our
32-compartment carousel. The page is embedded in the sketch: there is no
separate hotspot or SPIFFS upload. Its
controls have no login, so keep the ESP on a trusted local network and do not
forward its port to the internet.

The skip choice is saved across reboots and consumed by the next automatic
feed slot. Feed now remains available while a skip is pending. The status JSON
at `/status.json` reports whether the clock is ready, whether a skip is
pending, and the feeder's current state. After boot, the ESP waits for Wi-Fi
and valid NTP time, then applies the light schedule immediately and waits for
the next 09:30 or 18:30 feed slot. It does not feed early to catch up after an
outage.

## Over-the-air updates

Set a unique `OTA_PASSWORD` in the ignored `secrets.h` file. The first sketch
with OTA support must be uploaded over USB. Later updates can use the ESP's
network port from Arduino IDE while the controller is on the same trusted
network. OTA uses the default partition scheme and requires working Wi-Fi.
Do updates outside feeding times; an update restarts the controller. Keep the
OTA password private and do not expose the ESP to the internet.

## Home Assistant

The ESP keeps the schedules itself; Home Assistant is optional. Once the ESP
has a stable local IP address, Home Assistant can read `/status.json` and send
POST requests to `/feed`, `/skip`, `/unskip`, `/start`, and `/stop`. For example,
add this to Home Assistant's `configuration.yaml`, replacing the IP address:

```yaml
sensor:
  - platform: rest
    name: Aquarium feeder
    resource: http://192.168.0.183/status.json
    value_template: "{{ 'feeding' if value_json.feeding else 'ready' }}"
    json_attributes:
      - active
      - clockReady
      - skipNext
      - steps
    scan_interval: 30

rest_command:
  aquarium_feed_now:
    url: http://192.168.0.183/feed
    method: POST
  aquarium_skip_next:
    url: http://192.168.0.183/skip
    method: POST
```

The ESP endpoints have no web authentication, so use these only on a trusted
local network. Home Assistant's [REST sensor](https://www.home-assistant.io/integrations/sensor.rest/)
and [REST command](https://www.home-assistant.io/integrations/rest_command/)
documentation cover adding dashboard entities and buttons.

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
3. Mark the motor shaft and carousel. Watch the first feed after power-up as
   well as later feeds. Confirm the shaft and carousel both advance; a turning
   shaft with a stationary carousel means the coupling slips. A shaft that
   stops only when attached points to mechanical load.
4. Measure the ULN2003 supply during the first feed and later movements. If
   it sags, fix the supply or connections before relying on the feeder.
5. Choose the number of compartments, then calibrate full steps per portion
   on the assembled print. Our 32-compartment carousel starts at 64 full
   steps per portion (2048 nominal steps per revolution divided by 32).
   The actual gearbox ratio and missed steps can change where it lands.
   At two feeds per day, 32 compartments last 16 days.
6. Set `TEST_MODE = false`, compile, and upload before filling the hopper.
   Check several real portions and the carousel's alignment over a full turn.

The feeder runs on the ESP itself. A Raspberry Pi or Home Assistant can be
added later for monitoring and manual control without taking over the daily
schedule.
