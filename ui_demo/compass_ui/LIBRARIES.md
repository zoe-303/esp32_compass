# Libraries for compass_ui

Everything the generated sketch needs, with the exact names to search for.
Generated 2026-12-14 03:13.

## Install these

| Library | Author | Search for this in Arduino Library Manager | Version | Needed by |
|---|---|---|---|---|
| [lvgl](https://github.com/lvgl/lvgl) | LVGL Kft. | `lvgl` | **9.4.0** | The GUI library the whole UI is built on |
| [ESP8266Audio](https://github.com/earlephilhower/ESP8266Audio) | Earle F. Philhower, III | `ESP8266Audio` | **2.4.1** | Decodes and plays the audio stream |
| [GFX Library for Arduino](https://github.com/moononournation/Arduino_GFX) | Moon On Our Nation | `GFX Library for Arduino` | **1.6.9** | Drives the CO5300 panel |
| [XPowersLib](https://github.com/lewisxhe/XPowersLib) | Lewis He | `XPowersLib` | **0.3.3** | "PMIC" (AXP2101 (power and battery)) |
| [SensorLib](https://github.com/lewisxhe/SensorLib) | Lewis He | `SensorLib` | **0.5.1** | "IMU" (QMI8658 (IMU)) |

Where a version is given, install that one: the export was built against it, and a
newer release is not known to compile.

> **lvgl** - Leave the generated lv_conf.h in the sketch folder: the ESP32 core reads it from there, so there is nothing to copy. If your libraries/ folder already has an lv_conf.h beside the lvgl folder, rename it (for example lv_conf.h.bak): it overrides the export's own copy without any error, and the export's settings (fonts, LV_USE_FONT_COMPRESSED) are dropped.

> **ESP8266Audio** - Chosen over ESP32-audioI2S because it decodes on a board with no PSRAM, which is what most of these panels are.

> **SensorLib** - One library covers both the QMI8658 IMU and the PCF85063 RTC.

## Already on your machine

Bundled with the board core - nothing to install.

- **WiFi** - Joining a network - part of the ESP32 Arduino core, nothing to install
- **Wire** - CST9217 / CST9220 is read directly by the generated sketch - no driver library needed
- **LittleFS** - Holds the image assets - bundled with the core. Upload data/ separately (see data/README.md)
- **SPI** - SPI bus - bundled with the core

## Installing

### Arduino IDE

**Sketch > Include Library > Manage Libraries**, then search for each name in the
table above and click Install. Where the table gives a version, pick it from the list beside the Install button first.

### Arduino CLI

```bash
arduino-cli lib install "lvgl@9.4.0"
arduino-cli lib install "ESP8266Audio@2.4.1"
arduino-cli lib install "GFX Library for Arduino@1.6.9"
arduino-cli lib install "XPowersLib@0.3.3"
arduino-cli lib install "SensorLib@0.5.1"

arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=custom,CDCOnBoot=cdc .
```

### PlatformIO

Already written into `platformio.ini`, so `pio run` fetches them for you:

```ini
lib_deps =
    lvgl/lvgl@9.4.0
    earlephilhower/ESP8266Audio@2.4.1
    moononournation/GFX Library for Arduino@1.6.9
    lewisxhe/XPowersLib@0.3.3
    lewisxhe/SensorLib@0.5.1
```

## Versions this project was generated against

| | |
|---|---|
| LVGL | 9.4.0 (API 9.x) |
| Board core | ESP32-S3 - `esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=custom,CDCOnBoot=cdc` |
| Graphics backend | GFX Library for Arduino |

LVGL 8 and 9 are not source compatible. If you switch major version, re-export
from LCD Wizard rather than hand-patching the generated files.
