# ESP32-S3 Clock with animations

A desk clock made of three 64x64 HUB75 LED panels: clock, calendar and looping GIFs, controlled from Home Assistant over MQTT.

![Three LED panels showing the clock with temperature and humidity, a month calendar with highlighted days, and a pixel-art GIF](images/clock.webp)

## Features

- Big clock with seconds and date, synced over NTP
- Month calendar where you can color specific days (holidays, events) from Home Assistant
- Plays 64x64 GIFs from flash, grouped in categories you can switch over MQTT
- Shows temperature and humidity from a sensor published over MQTT
- Night mode with a dim palette, plus power saving and brightness control
- Status icons for MQTT/WiFi (square), ping (triangle) and DNS (circle)

Night mode:

<img src="images/image1.webp" alt="Clock panel in dim night mode" width="256">

## Getting started

You need an ESP32-S3 with 8 MB PSRAM (I use a board with 16 MB flash), three chained 64x64 HUB75 panels, an MQTT broker with TLS, and [PlatformIO](https://platformio.org/).

1. Copy the secrets template and fill in your WiFi, NTP, static IP, MQTT broker and CA certificate:

   ```bash
   cp src/secrets.h.example src/secrets.h
   ```

2. Put your GIFs in `data/<category>/`. Each subfolder becomes an animation category. GIFs must be 64x64.

3. Upload the GIFs, then the firmware:

   ```bash
   pio run -e usb -t uploadfs
   pio run -e usb -t upload
   ```

The clock shows up after it connects to WiFi and gets the time. The square in the top row turns green once MQTT is connected.

Panel pins, panel count and feature flags (`ENABLE_OTA`, `ENABLE_GIFS`, `ENABLE_MQTT`, `ENABLE_NTP`) are at the top of [src/main.cpp](src/main.cpp).

### OTA updates

Set `ENABLE_OTA` to `1`, flash once over USB, then:

```bash
export OTA_IP=<clock-ip> OTA_PASS=<ota-password>
pio run -e ota -t upload
```

## Usage

I control it from a Home Assistant card with MQTT switches, a brightness slider and an animation picker:

![Home Assistant card with power and sleep buttons, a brightness slider and an animation dropdown](images/home-assistant.png)

Everything is controlled by publishing to `home/esp1/*` topics. For example, to switch to night mode:

```bash
mosquitto_pub -h <broker> -t home/esp1/sleep_mode -m on
```

All topics and payloads: [docs/mqtt.md](docs/mqtt.md). How the display code is organized: [DISPLAY_ARCHITECTURE.md](DISPLAY_ARCHITECTURE.md).

## Why

I wanted to build something cool with HUB75 panels, and this is what came out of it. I check the calendar every morning to keep track of my goals. The colors don't need a legend because I set them myself and know what each day is for.

## License

<!-- TODO: no LICENSE file yet -->
