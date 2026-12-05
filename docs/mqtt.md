# MQTT topics

The clock subscribes to these topics. Topic names are set at the top of [src/main.cpp](../src/main.cpp).

| Topic | Payload | What it does |
| --- | --- | --- |
| `home/esp1/brightness` | `0` to `255` | Panel brightness |
| `home/esp1/power` | `on` / `off` | `off` enters power saving |
| `home/esp1/sleep_mode` | `on` / `off` | Night mode: dim palette and power saving |
| `home/esp1/animation` | category name | Switches the GIF category (a folder name under `data/`) |
| `home/esp1/animdisable` | `on` / `off` | Stops the GIFs |
| `home/esp1/ledmode` | `on` / `off` | Fills all panels with one solid color, like a lamp |
| `home/esp1/ledcolor` | | Not implemented yet (color for `ledmode`) |
| `home/esp1/animonly` | `on` / `off` | Not implemented yet |
| `home/esp1/calendar` | JSON, see below | Colors days in the calendar |
| `home/rpi_dht22/sensor` | `{"temperature": 21.5, "humidity": 60}` | Temperature and humidity shown in the top row |

The clock publishes its log lines to `home/esp1/log`.

## Calendar

Send a JSON object with dates as keys and a color number as values. Each message replaces the previous one, so send all the days you want highlighted.

```json
{"2026-12-08": 2, "2026-12-25": 2, "2026-12-01": 3}
```

| Value | Color |
| --- | --- |
| `1` | Dark blue |
| `2` | Dark red |
| `3` | Orange |
| anything else | Red |

The message has to fit in the 1024-byte MQTT buffer.
