# Home-pointing compass: magnetometer, IMU and location

The needle on the **compass** screen points to the home address in Toronto
(`HOME_LAT` / `HOME_LON` in `compass_config.h`). The firmware works out where the
compass is from IP geolocation, and which way it faces from the MMC5983MA
magnetometer on the daughterboard, combined with the QMI8658 accelerometer and gyro.

None of these files are written by LCD Wizard, so an export unzipped over this
folder leaves them alone:

| File | What it does |
|---|---|
| `compass_config.h` | Home coordinates, geolocation URLs, axis settings, calibration limits |
| `compass_user.cpp` | `user_setup()` / `user_loop()`: sensors, fusion, needle, calibration screen, IP lookup, serial commands |
| `compass_math.h/.cpp` | Plain C++ math: calibration fit, axis detection, tilt-compensated heading, bearing, declination table |
| `mag_mmc5983ma.h/.cpp` | MMC5983MA driver with SET/RESET offset removal, non-blocking |
| `display_tune.h/.cpp` | Panel transfers on the other core, faster swipes, the brightness slider fix |
| `power_button.h/.cpp` | The PWR button puts the device to sleep and wakes it |

No new libraries: `HTTPClient`, `WiFi` and `Preferences` are part of the ESP32 core.

## How it works

- **Magnetometer.** Readings come in at 50 Hz over the shared I2C bus (GPIO 15/14, address 0x30).
  Every second a SET/RESET pair measures the sensor's own bridge offset and removes it.
- **Calibration.** Hard iron and soft iron are fitted as an ellipsoid along the
  sensor's axes. The battery, speaker magnet and aluminium case all bend the field,
  so calibrate **after final assembly, in the case**. The fit is saved in flash.
- **Axis matching.** During calibration the gyro's rotation is compared with how
  the magnetic field turns, and the firmware picks which of the 24 possible
  orientations the daughterboard is mounted in. The serial port prints `axes found ...`.
  You don't have to know how the chip sits.
- **Fusion.** The accelerometer gives "up" (corrected by the gyro while the compass is moving),
  so the heading stays right when it's tilted. The gyro keeps the heading
  smooth, and the magnetometer pulls it back to the true value. A reading that
  doesn't match the calibrated field strength (a magnet or steel nearby) is trusted less,
  and the gyro carries the heading through it. The gyro's bias is re-measured each time
  the compass lies still for 2 seconds.
- **Location.** When Wi-Fi connects, the firmware looks up `ip-api.com` (or `ipwho.is` as a fallback)
  and checks again every 30 minutes and on every new connection. The last answer is saved,
  so the needle still works offline. City-level accuracy is plenty for pointing across
  a continent, but a VPN or some mobile hotspots report somewhere else. Check with `status`.
  `compass_set_here(lat, lon)` (C, callable from anywhere) overrides IP geolocation,
  for pasted coordinates or phone GPS from the setup page later.
- **True north.** The magnetic heading is corrected by the local declination. The firmware
  estimates it from a built-in table of North American cities, to within about a degree or two.
  Use `decl <deg>` to set it exactly, for example from NOAA's calculator.

## First run

1. Build and upload as usual, then open the serial monitor at 115200. You should see
   `compass: MMC5983MA found at 0x30`.
2. **Check the IMU axes once.** Type `raw`. Lying flat with the screen up, `acc` Z should be
   about +1. Tip the top edge up and Y goes positive; tip the right edge up and X goes
   positive. If not, swap or negate lines in `IMU_MAP_X/Y/Z` in `compass_config.h`.
   Type `raw` again to stop.
3. Open the compass screen. Calibration starts by itself the first time. Turn the
   compass slowly through every direction (rolls, flips, spins) until the ring fills.
   Hold the screen to calibrate again at any time.
4. Type `status`. It shows the location, the distance and bearing to home, the declination,
   the heading and the needle angle.

## Serial commands

`status`, `cal`, `cal clear`, `raw`, `perf` (frames per second and draw time), `gyro` (re-measure gyro bias), `geo` (look up the
location now), `here <lat> <lon>` / `here ip`, `decl <deg>` / `decl auto`.

## Drawing speed

- The compass face (`S:/basic_compass.bin`, 434 KB) is read into PSRAM once. LVGL has no
  image cache in this `lv_conf.h`, so before this every frame read the pixels under the
  needle back out of flash.
- The needle isn't redrawn for changes under 0.4° (`NEEDLE_DEADBAND`), so a compass lying
  still doesn't keep redrawing the needle from sensor flicker.
- `display_tune.cpp` sends each strip to the panel from a task on core 0 while LVGL draws
  the next strip on core 1. The generated flush waited for every strip, so the second draw
  buffer was never used. This applies to every screen.
- Swipes: touch is read every 10 ms instead of every 30 (`TOUCH_READ_MS`), and every screen
  change is cut to 250 ms (`TRANSITION_MAX_MS`) instead of the designer's 500.
- Most screen changes in the design are **fades**. A fade is the slowest change LVGL has: every
  frame it draws both whole screens into a separate layer and blends them. In LCD Wizard, change
  them to a slide (Move or Over, in any direction) for much smoother swipes.
- `perf` on the serial port prints frames per second and the time each frame takes.

## Sleep button

A short press of PWR (GPIO 3) turns the screen off, puts the panel to sleep, and puts the ESP32
into light sleep. Another press wakes it at the brightness it had. While it sleeps, nothing
runs, so moving it or touching the screen doesn't wake it. Wi-Fi drops and reconnects on waking.
Holding PWR for longer than 1.5 s does nothing here, so holding it to switch the board off still
works. To use BOOT instead, set `SLEEP_BUTTON_PIN 0` and `SLEEP_BUTTON_ACTIVE_HIGH 0` in
`compass_config.h`.

## Notes

- The brightness slider's event is set to `LV_EVENT_INSERT` (an event only text areas send),
  so the slider did nothing. `display_tune.cpp` adds the same action on value changed. Change
  the event's trigger to "Value changed" in LCD Wizard as well.

- The needle is the three shapes `ui_needle`, `ui_needle1` and `ui_needle_highlight` on the
  compass screen; `compass_user.cpp` turns them with `ui_shape_set_rotation()`. If you
  rename them in LCD Wizard, rename them in `set_needle_rotation()` too.
- The designer's `latitude` / `longitude` variables (Toronto, with the longitude
  typed as `79.3832`, which is missing its minus sign) are not used for the needle. Home comes
  from `compass_config.h`.
