// compass_math.h - the compass's sums, with no Arduino in them (so they can be
// tested on a computer): magnetometer calibration, finding how the magnetometer
// is turned relative to the IMU, tilt-compensated heading fused with the gyro,
// and the great-circle bearing home.
//
// Frames. "Body" is the IMU's frame after IMU_MAP in compass_config.h:
//   +X toward the right edge of the screen, +Y toward the top of the screen,
//   +Z out of the screen, toward your face.
// Accelerometer in g (reads +1 on the axis pointing up at rest), gyro in deg/s,
// magnetometer in microtesla.
// Not part of any LCD Wizard export: an export never overwrites this file.

#pragma once

#include <stdint.h>
#include <stddef.h>
#include <math.h>

#ifndef CM_PI
#define CM_PI 3.14159265358979f
#endif
#define CM_DEG2RAD (CM_PI / 180.0f)
#define CM_RAD2DEG (180.0f / CM_PI)

// ---- small helpers --------------------------------------------------------
float cm_wrap360(float deg);        // to [0, 360)
float cm_wrap180(float deg);        // to [-180, 180)

// ---- magnetometer axes ------------------------------------------------------
// One of the 48 ways three axes can be swapped and flipped. Index 0 is "as is".
// out[i] = sign[i] * in[src[i]].
typedef struct { uint8_t src[3]; int8_t sign[3]; } cm_axes_t;
cm_axes_t cm_axes_from_index(int index);   // 0..47
void cm_axes_apply(const cm_axes_t * a, const float in[3], float out[3]);
const char * cm_axes_name(int index, char * buf, size_t len);   // like "+X -Z +Y"
bool cm_axes_right_handed(int index);

// ---- magnetometer calibration -----------------------------------------------
// Hard iron (offset) and soft iron along the sensor's own axes (scale), in the
// sensor's raw frame - so it stays good if the axis mapping changes.
typedef struct {
    float off[3];      // uT, subtracted first
    float scale[3];    // then multiplied
    float field;       // the field strength it was fitted to, uT
    float rms;         // how far from a sphere what it was fitted on is, fraction
    int8_t axes;       // the axis mapping found against the gyro, -1 = not found
    uint8_t valid;
} cm_magcal_t;

void cm_magcal_identity(cm_magcal_t * c);
void cm_magcal_apply(const cm_magcal_t * c, const float raw[3], float out[3]);

// What calibration collects: magnetometer readings spread over every direction,
// each with the reading just before it and the gyro between them, so the
// magnetometer's axes can be matched to the IMU's afterwards.
typedef struct {
    float m[3];     // raw reading, uT
    float mp[3];    // the raw reading before it
    float w[3];     // gyro between them, body frame, deg/s
    float dt;       // seconds between the two readings
} cm_calsample_t;

typedef struct {
    cm_calsample_t * buf;   // room for cap samples (the caller owns it)
    int cap, n;
    float lo[3], hi[3];     // raw extremes seen
    float last[3];          // last one kept
    uint32_t seen;          // readings offered
} cm_calrun_t;

void cm_calrun_begin(cm_calrun_t * r, cm_calsample_t * buf, int cap);
// Offer a reading; it is kept when it is far enough from the last one kept.
// prev/w/dt may describe the reading before it (dt <= 0 if there is none).
bool cm_calrun_add(cm_calrun_t * r, const float m[3], const float prev[3], const float w[3], float dt);
float cm_calrun_coverage(const cm_calrun_t * r);   // share of 24 directions reached, 0..1

// Fit an ellipsoid along the sensor axes to what was collected. On success
// fills out (axes left at -1) and returns true; otherwise why says what failed.
bool cm_calrun_solve(const cm_calrun_t * r, cm_magcal_t * out, char * why, size_t whylen);

// Which of the 48 axis mappings turns calibrated magnetometer readings into the
// IMU's body frame: the field is fixed in the world, so in the body frame it must
// turn against the gyro. Returns the index, or -1 if the movement was too little
// to tell; confidence is second-best error / best error (bigger is surer).
int cm_calrun_find_axes(const cm_calrun_t * r, const cm_magcal_t * cal, float * confidence);

// ---- heading ----------------------------------------------------------------
typedef struct {
    float up[3];        // which way is up, body frame (unit)
    float heading;      // magnetic heading of the top of the screen, deg
    float field_ref;    // expected field strength, uT (0 = do not check)
    float trust;        // how much the last magnetometer reading was believed, 0..1
    float tilt;         // degrees the screen is from facing straight up
    uint8_t have_up, have_heading;
} cm_fusion_t;

void cm_fusion_reset(cm_fusion_t * f, float field_ref);
// a: accel g, w: gyro deg/s with its bias removed (NULL if no gyro),
// m: calibrated magnetometer in the body frame (NULL if no new reading), dt: s.
void cm_fusion_update(cm_fusion_t * f, const float a[3], const float w[3], const float m[3], float dt);
// The heading a single magnetometer reading gives, tilt-compensated with up.
// Returns false if it cannot be told (the screen is on edge, top straight up).
bool cm_heading_from(const float up[3], const float m[3], float * heading_deg);

// ---- the world ---------------------------------------------------------------
float cm_bearing_deg(float lat1, float lon1, float lat2, float lon2);    // initial, true, deg
float cm_distance_km(float lat1, float lon1, float lat2, float lon2);
// Magnetic declination (east positive), roughly, from a table of North American
// places: within a degree or two between them. *far set if no place is near.
float cm_declination_estimate(float lat, float lon, bool * far);
