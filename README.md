# ESP32-CAM test firmware

For the AI-Thinker ESP32-CAM, with an optional MLX90614 contactless temperature
sensor. At boot it tests PSRAM, the temperature sensor, camera init and every
resolution up to UXGA, then serves live video and temperature in the browser.

## Flashing

With an ESP32-CAM-MB (USB base board), just plug it in. With a USB-serial
adapter:

| Adapter | ESP32-CAM |
|---------|-----------|
| 5V      | 5V        |
| GND     | GND       |
| TX      | U0R       |
| RX      | U0T       |

Connect IO0 to GND and press reset to enter flash mode. After uploading, remove
that jumper and press reset again.

```sh
pio run -t upload
pio device monitor
```

### From the browser

The GitHub Pages site built from this repository installs the firmware with no
tools, using Chrome or Edge on a computer. Every push to `main` or `master`
rebuilds it (`.github/workflows/flasher.yml`). In the repository settings, Pages must have
**Source** set to **GitHub Actions**.

## Viewer over USB

The same page shows the camera stream, takes full-size photos and displays the
temperature. Keep the board on USB and press **Connect board**. Close other
serial monitors first, because only one program can use the port.

To try it without publishing:

```sh
python3 -m http.server -d web 8000   # then open http://localhost:8000
```

Brave blocks USB serial by default; enable
`brave://flags/#brave-web-serial-api`. The serial speed is 921600 baud.

## MLX90614 wiring

| MLX90614 | ESP32-CAM |
|----------|-----------|
| VIN      | 3V3       |
| GND      | GND       |
| SCL      | IO14      |
| SDA      | IO13      |

- This is for 3 V sensor boards such as the common GY-906. A bare 5 V version of
  the chip needs 5 V and a level shifter.
- These pins are shared with the SD card slot, so take the card out.
- Don't use IO12 or IO2: the sensor's pull-ups would stop booting or flashing.
- The common MLX90614 has a wide 90° view. Hold the target a few centimetres
  away, or the reading mixes in the background.
- It is not a medical thermometer.

## Preview

Join the `ESP32-CAM-Test` Wi-Fi (password `esp32cam123`) and open
<http://192.168.4.1/>. To use your own network, copy
`include/secrets.example.h` to `include/secrets.h` and fill it in; the address
is printed on serial. The browser-flashed build always uses the access point.

The stream serves one viewer at a time.

## Serial commands

| Key | Action                |
|-----|-----------------------|
| `t` | Run self-test         |
| `i` | Board and sensor info |
| `m` | Read temperature      |
| `f` | Toggle flash LED      |
| `c` | Toggle color bars     |
| `r` | Reboot                |
| `h` | Help and URL          |

## Troubleshooting

- **Camera init failed:** reseat the ribbon cable.
- **MLX90614 skipped:** nothing answered. Check the four wires and that SDA and
  SCL are not swapped.
- **Brownout resets:** use a stronger 5V supply and a short cable.
- **PSRAM fails:** the module has no PSRAM or it is faulty.
- **Bad picture:** turn on color bars. Clean bars mean the data path is fine, so
  suspect the lens or focus. Broken bars point to the sensor or its connection.
- The flash LED gets hot, so don't leave it on for long.
