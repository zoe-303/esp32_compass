// compass_config.h - the settings for the home-pointing compass.
// Not part of any LCD Wizard export: an export never overwrites this file.

#pragma once

// ---- home: where the needle points ------------------------------------------
// The permanent address in Toronto. These are Toronto City Hall's coordinates:
// put the address's own in (right-click it in Google Maps to copy them).
// West longitudes are negative.
#define HOME_NAME   "Toronto"
#define HOME_LAT    43.6532f
#define HOME_LON    (-79.3832f)

// ---- where the compass is: IP geolocation ---------------------------------
// Looked up over Wi-Fi when it connects, then every GEO_REFRESH_MIN minutes.
// The last answer is kept in flash, so the needle still works offline.
// Accurate to the city, roughly - enough to point across a continent.
#define GEO_URL_1        "http://ip-api.com/json/?fields=status,lat,lon,city,regionName,countryCode"
#define GEO_URL_2        "http://ipwho.is/?fields=success,latitude,longitude,city,region,country_code"
#define GEO_REFRESH_MIN  30
#define GEO_RETRY_S      60

// ---- the magnetometer -------------------------------------------------------
// MMC5983MA on the daughterboard, on the board's I2C bus (SDA 15, SCL 14).
#define MAG_I2C_ADDR     0x30
#define MAG_INTERVAL_MS  20      // a reading every 20 ms (50 Hz)

// How the magnetometer's axes sit against the IMU's. Calibration works this out
// from the gyro by itself (it prints "axes found ..." on the serial port); until
// the first calibration, or if it cannot tell, MAG_AXES_DEFAULT is used.
// Index into the 48 swaps and flips of compass_math.cpp: 0 = as is,
// 5 = X and Z flipped (the chip on the back of the board, facing away).
// MAG_AXES_FORCE >= 0 uses that index always and ignores what calibration finds.
#define MAG_AXES_DEFAULT 5
#define MAG_AXES_FORCE   (-1)

// ---- the IMU (QMI8658 on the main board) ------------------------------------
// Turn its axes into the compass's: +X to the right edge of the screen, +Y to
// the top of the screen, +Z out of the screen. Check with "raw" on the serial
// port: lying flat, screen up, accel Z reads about +1; top edge tipped up, accel
// Y goes positive; right edge tipped up, accel X goes positive.
// Each line takes the IMU's three readings as v[0], v[1], v[2].
#define IMU_MAP_X(v)  ( (v)[0])
#define IMU_MAP_Y(v)  ( (v)[1])
#define IMU_MAP_Z(v)  ( (v)[2])

// ---- the needle ---------------------------------------------------------------
// The needle shapes on the compass screen (ui_needle, ui_needle1,
// ui_needle_highlight) are turned from compass_user.cpp. 1 turns them
// clockwise for a bearing clockwise of where the top of the screen faces;
// -1 if your needle turns the other way.
#define NEEDLE_SIGN      1

// ---- calibration ----------------------------------------------------------------
#define CAL_MAX_SAMPLES  400
#define CAL_MIN_S        8       // at least this long
#define CAL_MAX_S        60      // then it fits what it has
#define CAL_DONE_COVER   0.80f   // share of directions reached to finish early
#define CAL_MIN_COVER    0.50f   // fewer than this and it fails

// ---- the sleep button ---------------------------------------------------------
// A short press sleeps the device (panel off, CPU in light sleep); a press wakes
// it. PWR is GPIO 3 and reads high when pressed; for BOOT instead use pin 0, 0.
// Held longer than SLEEP_BUTTON_MAX_MS it does nothing, so holding PWR to
// switch the board off still works.
#define SLEEP_BUTTON_PIN         3
#define SLEEP_BUTTON_ACTIVE_HIGH 1
#define SLEEP_BUTTON_MAX_MS      1500

// ---- screen changes ---------------------------------------------------------------
#define TOUCH_READ_MS        10    // LVGL's default is 30: swipes are seen sooner
#define TRANSITION_MAX_MS    250   // a screen change no longer than this (0 = instant)
