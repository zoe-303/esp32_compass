# Image assets

Images were converted to the LVGL binary format by LCD Wizard - there is
no separate conversion step. Everything in this folder goes onto the board.

## Files for the LittleFS filesystem

| File | Source | Size | Format | Referenced as |
|---|---|---|---|---|
| `pickle_logo_smaller.bin` | pickle_logo_smaller.png | 75x75 | RGB565A8 | `S:/pickle_logo_smaller.bin` |
| `purple_compass.bin` | purple_compass.png | 466x466 | RGB565 | `S:/purple_compass.bin` |

Total: **440.6 KB** of roughly 3.88 MB available.

## Uploading

The files must sit in a folder named `data/` next to the `.ino`, then be
flashed as a filesystem image - they are **not** part of the sketch upload.

### PlatformIO

```bash
pio run -t uploadfs
```

### Arduino IDE

Arduino IDE 2 uploads a `data/` folder through a plugin:

1. Download the `.vsix` from [arduino-littlefs-upload](https://github.com/earlephilhower/arduino-littlefs-upload/releases) into
   `C:\Users\<you>\.arduinoIDE\plugins\` on Windows, or `~/.arduinoIDE/plugins/` on macOS and
   Linux (make the `plugins` folder if it is not there), and restart the IDE.
2. Close the Serial Monitor, then press **Ctrl+Shift+P** and run **Upload LittleFS to Pico/ESP8266/ESP32**.

It reads `partitions.csv` from the sketch folder, so the image is built to the size of this
project's filesystem partition and written to the right place whatever Tools says.

It builds a 3.9 MB LittleFS image from `data/` and writes it at `0xC10000`.

The filesystem partition is set by `partitions.csv` in the project folder -
choose a layout with more room for files on the Hardware tab if these do not fit.

## How it is wired up

`ui_fs.cpp` registers LittleFS with LVGL as drive `S:`, so a widget
refers to an image by path:

```c
lv_image_set_src(ui_Image1, "S:/pickle_logo_smaller.bin");
```

`ui_fs_init()` runs from `setup()` before the UI is built, and prints a warning
for any file it cannot find so a missing image is obvious on the serial monitor.

## Changing an image

Re-import it in LCD Wizard and export again. Editing these files by hand means
the header and the pixel data can disagree, which shows up as a garbled image.
