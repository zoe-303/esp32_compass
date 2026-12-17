// compass_user.cpp - the home-pointing compass: MMC5983MA magnetometer, fused
// with the QMI8658 IMU, pointing from where IP geolocation says the compass is
// to the home address in compass_config.h.
//
// This file holds the sketch's user_setup() and user_loop() (see the README,
// "Your own code"). It is not part of any LCD Wizard export, so an export
// never overwrites it. If you write user hooks of your own, call
// compass_setup() and compass_loop() from them and delete the two at the end.
//
// On the compass screen: press and hold to calibrate. The first time the
// screen is shown with no calibration, calibration starts by itself.
//
// Serial port (115200), one command a line:
//   status            what it knows
//   cal               calibrate now          cal clear   forget the calibration
//   raw               start/stop printing the sensors 10 times a second
//   perf              start/stop printing how long the screen takes to draw
//   gyro              measure the gyro's bias now (keep it still)
//   here <lat> <lon>  where it is, overriding IP geolocation; "here ip" to go back
//   geo               look up IP geolocation now
//   decl <deg>        magnetic declination, east positive; "decl auto" for the table

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include "src/ui/ui.h"
#include "src/ui/lw_parts.h"   // ui_shape_set_rotation(): the needle shapes
#include "app_logic.h"
#include "hardware.h"
#include "compass_config.h"
#include "compass_math.h"
#include "mag_mmc5983ma.h"
#include "display_tune.h"
#include "power_button.h"

extern SensorQMI8658 per_IMU;   // hardware.cpp's, on the same bus

// ---- state -------------------------------------------------------------------
static MMC5983MA mag;
static Preferences prefs;
static cm_magcal_t cal;
static cm_fusion_t fus;
static float gbias[3] = {0, 0, 0};
static bool have_gbias = false;
static int axes_index = MAG_AXES_DEFAULT;

static float decl_manual = NAN;          // NAN: from the table
static float here_lat = NAN, here_lon = NAN;
static char here_src[24] = "none";       // "manual", "ip", "ip (saved)"
static char here_city[48] = "";
static bool here_manual = false;

static float acc[3] = {0, 0, 1}, gyr[3] = {0, 0, 0};   // body frame, g and deg/s (bias removed)
static bool imu_ok = false;
static uint32_t last_fuse_us = 0;
static bool raw_print = false;

// The last few readings, for calibration's pairs (a reading and the one
// ~100 ms before it, with the gyro between them).
#define HIST 8
#define PAIR_BACK 5
static float hist_m[HIST][3], hist_w[HIST][3];
static uint32_t hist_us[HIST];
static uint32_t hist_n = 0;

// ---- flash ---------------------------------------------------------------------
#define CAL_VERSION 1
static void save_cal(void)
{
    prefs.putUChar("calv", CAL_VERSION);
    prefs.putBytes("cal", &cal, sizeof(cal));
}

static void load_all(void)
{
    cm_magcal_identity(&cal);
    if (prefs.getUChar("calv", 0) == CAL_VERSION && prefs.getBytesLength("cal") == sizeof(cal)) {
        prefs.getBytes("cal", &cal, sizeof(cal));
        if (!cal.valid) cm_magcal_identity(&cal);
    }
    if (prefs.getBytesLength("gbias") == sizeof(gbias)) {
        prefs.getBytes("gbias", gbias, sizeof(gbias));
        have_gbias = true;
    }
    decl_manual = prefs.getFloat("decl", NAN);
    if (prefs.isKey("man_lat")) {
        here_lat = prefs.getFloat("man_lat", NAN);
        here_lon = prefs.getFloat("man_lon", NAN);
        here_manual = true;
        snprintf(here_src, sizeof(here_src), "manual");
    } else if (prefs.isKey("ip_lat")) {
        here_lat = prefs.getFloat("ip_lat", NAN);
        here_lon = prefs.getFloat("ip_lon", NAN);
        prefs.getString("ip_city", here_city, sizeof(here_city));
        snprintf(here_src, sizeof(here_src), "ip (saved)");
    }
}

static void choose_axes(void)
{
    if (MAG_AXES_FORCE >= 0) axes_index = MAG_AXES_FORCE;
    else if (cal.valid && cal.axes >= 0) axes_index = cal.axes;
    else axes_index = MAG_AXES_DEFAULT;
}

// ---- IP geolocation (its own task: an HTTP request waits) ---------------------
static portMUX_TYPE geo_mux = portMUX_INITIALIZER_UNLOCKED;
static struct { float lat, lon; char city[48]; uint32_t seq; } geo_new = { NAN, NAN, "", 0 };
static volatile bool geo_kick = false;
static uint32_t geo_seen = 0;

static bool json_num(const String & s, const char * key, float * out)
{
    char k[24];
    snprintf(k, sizeof(k), "\"%s\":", key);
    int i = s.indexOf(k);
    if (i < 0) return false;
    const char * p = s.c_str() + i + strlen(k);
    while (*p == ' ') p++;
    char * end = nullptr;
    float v = strtof(p, &end);
    if (end == p) return false;
    *out = v;
    return true;
}

static void json_str(const String & s, const char * key, char * out, size_t len)
{
    char k[24];
    snprintf(k, sizeof(k), "\"%s\":\"", key);
    int i = s.indexOf(k);
    if (i < 0) return;
    i += strlen(k);
    int j = s.indexOf('"', i);
    if (j < 0) return;
    String v = s.substring(i, j);
    snprintf(out, len, "%s", v.c_str());
}

static bool geo_fetch(const char * url, const char * latk, const char * lonk, const char * cityk)
{
    HTTPClient http;
    http.setTimeout(8000);
    http.setConnectTimeout(5000);
    if (!http.begin(url)) return false;
    int code = http.GET();
    bool ok = false;
    if (code == 200) {
        String body = http.getString();
        float lat, lon;
        if (json_num(body, latk, &lat) && json_num(body, lonk, &lon)
            && lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180 && !(lat == 0 && lon == 0)) {
            char city[48] = "";
            json_str(body, cityk, city, sizeof(city));
            portENTER_CRITICAL(&geo_mux);
            geo_new.lat = lat;
            geo_new.lon = lon;
            memcpy(geo_new.city, city, sizeof(city));
            geo_new.seq++;
            portEXIT_CRITICAL(&geo_mux);
            ok = true;
        }
    }
    http.end();
    return ok;
}

static void geo_task(void *)
{
    uint32_t next = 0;
    bool was_up = false;
    for (;;) {
        bool up = WiFi.status() == WL_CONNECTED;
        uint32_t now = millis();
        // A new connection may be a new network somewhere else: look again.
        if (up && (!was_up || geo_kick || (int32_t)(now - next) >= 0)) {
            geo_kick = false;
            bool ok = geo_fetch(GEO_URL_1, "lat", "lon", "city")
                   || geo_fetch(GEO_URL_2, "latitude", "longitude", "city");
            next = millis() + (ok ? GEO_REFRESH_MIN * 60000u : GEO_RETRY_S * 1000u);
            if (!ok) Serial.println("compass: IP geolocation failed, trying again later");
        }
        was_up = up;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

// Take what the task found (in the loop: Preferences and Serial stay here).
static void geo_take(void)
{
    if (geo_new.seq == geo_seen) return;
    float lat, lon;
    char city[48];
    portENTER_CRITICAL(&geo_mux);
    lat = geo_new.lat;
    lon = geo_new.lon;
    memcpy(city, geo_new.city, sizeof(city));
    geo_seen = geo_new.seq;
    portEXIT_CRITICAL(&geo_mux);
    Serial.printf("compass: IP geolocation says %.4f, %.4f (%s)\n", lat, lon, city);
    // Saved only when it moved, so flash is not written every half hour.
    if (!(fabsf(lat - prefs.getFloat("ip_lat", 999)) < 0.01f && fabsf(lon - prefs.getFloat("ip_lon", 999)) < 0.01f)) {
        prefs.putFloat("ip_lat", lat);
        prefs.putFloat("ip_lon", lon);
        prefs.putString("ip_city", city);
    }
    if (here_manual) return;
    here_lat = lat;
    here_lon = lon;
    snprintf(here_city, sizeof(here_city), "%s", city);
    snprintf(here_src, sizeof(here_src), "ip");
}

// C, for the setup page or anything else that learns the location later
// (pasted coordinates, a phone's GPS): it overrides IP geolocation until
// compass_clear_here() is called.
extern "C" void compass_set_here(float lat, float lon)
{
    here_lat = lat;
    here_lon = lon;
    here_manual = true;
    here_city[0] = '\0';
    snprintf(here_src, sizeof(here_src), "manual");
    prefs.putFloat("man_lat", lat);
    prefs.putFloat("man_lon", lon);
}

extern "C" void compass_clear_here(void)
{
    prefs.remove("man_lat");
    prefs.remove("man_lon");
    here_manual = false;
    here_lat = prefs.getFloat("ip_lat", NAN);
    here_lon = prefs.getFloat("ip_lon", NAN);
    prefs.getString("ip_city", here_city, sizeof(here_city));
    snprintf(here_src, sizeof(here_src), isnan(here_lat) ? "none" : "ip (saved)");
    geo_kick = true;
}

static float declination(bool * far)
{
    if (!isnan(decl_manual)) { if (far) *far = false; return decl_manual; }
    if (isnan(here_lat)) { if (far) *far = true; return 0.0f; }
    return cm_declination_estimate(here_lat, here_lon, far);
}

// ---- IMU -------------------------------------------------------------------------
static void read_imu(void)
{
    imu_ok = per_IMU_ok();
    if (!imu_ok) return;
    int16_t r[3];
    float v[3];
    if (per_IMU.readAccelRaw(r[0], r[1], r[2])) {
        float k = per_IMU.getAccelScale();
        v[0] = r[0] * k; v[1] = r[1] * k; v[2] = r[2] * k;
        acc[0] = IMU_MAP_X(v); acc[1] = IMU_MAP_Y(v); acc[2] = IMU_MAP_Z(v);
    }
    if (per_IMU.readGyroRaw(r[0], r[1], r[2])) {
        float k = per_IMU.getGyroScale();
        v[0] = r[0] * k; v[1] = r[1] * k; v[2] = r[2] * k;
        float g[3] = { IMU_MAP_X(v), IMU_MAP_Y(v), IMU_MAP_Z(v) };
        for (int i = 0; i < 3; i++) gyr[i] = g[i] - gbias[i];
    }
}

// The gyro's bias: whenever the compass lies still for 2 s, what the gyro reads
// then is its bias. Kept in flash when it has moved enough to matter.
static struct { float sum[3]; int n; uint32_t since; bool force; } still = { {0, 0, 0}, 0, 0, false };
static uint32_t gbias_saved_at = 0;

static void track_gyro_bias(void)
{
    if (!imu_ok) return;
    float an = sqrtf(acc[0] * acc[0] + acc[1] * acc[1] + acc[2] * acc[2]);
    bool calm = fabsf(an - 1.0f) < 0.05f && fabsf(gyr[0]) < 4.0f && fabsf(gyr[1]) < 4.0f && fabsf(gyr[2]) < 4.0f;
    if (!have_gbias) calm = fabsf(an - 1.0f) < 0.05f;   // no bias yet: it may be large
    uint32_t now = millis();
    if (!calm) { still.n = 0; still.since = now; for (int i = 0; i < 3; i++) still.sum[i] = 0; return; }
    for (int i = 0; i < 3; i++) still.sum[i] += gyr[i] + gbias[i];   // the raw reading
    still.n++;
    if ((uint32_t)(now - still.since) < 2000 || still.n < 50) return;
    float m[3], change = 0;
    for (int i = 0; i < 3; i++) {
        m[i] = still.sum[i] / still.n;
        change = fmaxf(change, fabsf(m[i] - gbias[i]));
    }
    // A still spell whose mean is far off the bias it had was not still (a slow turn).
    if (have_gbias && change > 3.0f && !still.force) { still.n = 0; still.since = now; return; }
    float k = (have_gbias && !still.force) ? 0.3f : 1.0f;
    for (int i = 0; i < 3; i++) gbias[i] += (m[i] - gbias[i]) * k;
    if (!have_gbias || still.force) Serial.printf("compass: gyro bias %.2f %.2f %.2f deg/s\n", gbias[0], gbias[1], gbias[2]);
    have_gbias = true;
    still.force = false;
    still.n = 0;
    still.since = now;
    for (int i = 0; i < 3; i++) still.sum[i] = 0;
    if (change > 0.3f && (gbias_saved_at == 0 || (uint32_t)(now - gbias_saved_at) > 600000u)) {
        prefs.putBytes("gbias", gbias, sizeof(gbias));
        gbias_saved_at = now;
    }
}

// ---- calibration -----------------------------------------------------------------
enum { CAL_IDLE, CAL_RUN, CAL_SHOW };
static uint8_t cal_state = CAL_IDLE;
static cm_calrun_t run;
static cm_calsample_t * run_buf = nullptr;
static uint32_t cal_started = 0, cal_shown_at = 0, cal_show_ms = 0;
static bool auto_cal_done = false;

static lv_obj_t * cal_panel = nullptr;
static lv_obj_t * cal_arc = nullptr;
static lv_obj_t * cal_title = nullptr;
static lv_obj_t * cal_body = nullptr;

static void cal_ui_close(void)
{
    if (cal_panel) lv_obj_delete(cal_panel);
    cal_panel = cal_arc = cal_title = cal_body = nullptr;
}

static void cal_stop(void);

static void cal_panel_event(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_LONG_PRESSED && cal_state == CAL_RUN) { cal_stop(); Serial.println("compass: calibration cancelled"); }
    else if (code == LV_EVENT_CLICKED && cal_state == CAL_SHOW) { cal_state = CAL_IDLE; cal_ui_close(); }
}

static void cal_ui_open(void)
{
    cal_ui_close();
    cal_panel = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(cal_panel);
    lv_obj_set_size(cal_panel, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(cal_panel, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(cal_panel, 215, 0);
    lv_obj_set_style_radius(cal_panel, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(cal_panel, LV_OBJ_FLAG_CLICKABLE);   // touches stop here
    lv_obj_remove_flag(cal_panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(cal_panel, cal_panel_event, LV_EVENT_ALL, NULL);

    cal_arc = lv_arc_create(cal_panel);
    lv_obj_set_size(cal_arc, 400, 400);
    lv_obj_center(cal_arc);
    lv_arc_set_rotation(cal_arc, 270);
    lv_arc_set_bg_angles(cal_arc, 0, 360);
    lv_arc_set_range(cal_arc, 0, 100);
    lv_arc_set_value(cal_arc, 0);
    lv_obj_remove_style(cal_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(cal_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(cal_arc, 14, LV_PART_MAIN);
    lv_obj_set_style_arc_width(cal_arc, 14, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(cal_arc, lv_color_hex(0x3A2A1A), LV_PART_MAIN);
    lv_obj_set_style_arc_color(cal_arc, lv_color_hex(0xEC8209), LV_PART_INDICATOR);

    cal_title = lv_label_create(cal_panel);
    lv_obj_set_style_text_font(cal_title, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(cal_title, lv_color_hex(0xFF9000), 0);
    lv_obj_align(cal_title, LV_ALIGN_CENTER, 0, -70);
    lv_label_set_text(cal_title, "Calibrating");

    cal_body = lv_label_create(cal_panel);
    lv_obj_set_width(cal_body, 300);
    lv_label_set_long_mode(cal_body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(cal_body, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(cal_body, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(cal_body, lv_color_hex(0xFFFFFF), 0);
    lv_obj_align(cal_body, LV_ALIGN_CENTER, 0, 30);
    lv_label_set_text(cal_body, "Turn me slowly\nevery which way");
}

static void cal_show(const char * title, const char * body, uint32_t ms)
{
    cal_state = CAL_SHOW;
    cal_shown_at = millis();
    cal_show_ms = ms;
    if (!cal_panel) cal_ui_open();
    lv_label_set_text(cal_title, title);
    lv_label_set_text(cal_body, body);
}

static void cal_free(void)
{
    if (run_buf) free(run_buf);
    run_buf = nullptr;
}

static void cal_start(void)
{
    if (!mag.ok()) { Serial.println("compass: no magnetometer, nothing to calibrate"); return; }
    cal_free();
    size_t bytes = sizeof(cm_calsample_t) * CAL_MAX_SAMPLES;
    run_buf = (cm_calsample_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!run_buf) run_buf = (cm_calsample_t *)malloc(bytes);
    if (!run_buf) { Serial.println("compass: no memory to calibrate"); return; }
    cm_calrun_begin(&run, run_buf, CAL_MAX_SAMPLES);
    cal_state = CAL_RUN;
    cal_started = millis();
    auto_cal_done = true;
    cal_ui_open();
    app_screen_wake();
    Serial.println("compass: calibrating - turn it slowly through every direction (hold the screen to cancel)");
}

static void cal_stop(void)
{
    cal_state = CAL_IDLE;
    cal_free();
    cal_ui_close();
}

static void cal_finish(void)
{
    static char body[96];
    char why[72];
    cm_magcal_t out;
    float cover = cm_calrun_coverage(&run);
    bool ok = cover >= CAL_MIN_COVER && cm_calrun_solve(&run, &out, why, sizeof(why));
    if (cover < CAL_MIN_COVER) snprintf(why, sizeof(why), "turn it through more directions");
    if (!ok) {
        Serial.printf("compass: calibration failed: %s (%d readings, %.0f%% of directions)\n", why, run.n, cover * 100);
        snprintf(body, sizeof(body), "%s", why);
        cal_free();
        cal_show("Try again", body, 6000);
        return;
    }
    float conf = 0;
    int ax = imu_ok ? cm_calrun_find_axes(&run, &out, &conf) : -1;
    char nm[32];
    if (ax >= 0) Serial.printf("compass: axes found: %s (index %d, %.0fx surer than the next)\n", cm_axes_name(ax, nm, sizeof(nm)), ax, conf);
    else Serial.println("compass: could not tell the magnetometer's axes from the gyro (turn it faster next time); keeping the ones it had");
    out.axes = ax >= 0 ? (int8_t)ax : (cal.valid ? cal.axes : (int8_t)-1);
    if (MAG_AXES_FORCE >= 0 && ax >= 0 && ax != MAG_AXES_FORCE)
        Serial.printf("compass: note: MAG_AXES_FORCE is %d but the gyro says %d\n", MAG_AXES_FORCE, ax);
    cal = out;
    save_cal();
    choose_axes();
    cm_fusion_reset(&fus, cal.field);
    Serial.printf("compass: calibrated: offset %.1f %.1f %.1f uT, scale %.3f %.3f %.3f, field %.1f uT, %.1f%% off a sphere\n",
                  cal.off[0], cal.off[1], cal.off[2], cal.scale[0], cal.scale[1], cal.scale[2], cal.field, cal.rms * 100);
    snprintf(body, sizeof(body), "Field %.0f uT\nwithin %.0f%%", cal.field, cal.rms * 100 + 0.5f);
    cal_free();
    cal_show("Calibrated", body, 3000);
}

static void cal_poll(void)
{
    uint32_t now = millis();
    if (cal_state == CAL_SHOW && (uint32_t)(now - cal_shown_at) > cal_show_ms) { cal_state = CAL_IDLE; cal_ui_close(); }
    if (cal_state != CAL_RUN) return;
    static uint32_t ui_at = 0, wake_at = 0;
    if ((uint32_t)(now - wake_at) > 2000) { app_screen_wake(); wake_at = now; }
    float cover = cm_calrun_coverage(&run);
    uint32_t secs = (now - cal_started) / 1000;
    if ((uint32_t)(now - ui_at) > 200 && cal_arc) {
        ui_at = now;
        int pct = (int)(cover / CAL_DONE_COVER * 100);
        lv_arc_set_value(cal_arc, pct > 100 ? 100 : pct);
    }
    bool enough = cover >= CAL_DONE_COVER && run.n >= 120 && secs >= CAL_MIN_S;
    if (enough || secs >= CAL_MAX_S || run.n >= run.cap) cal_finish();
}

// A magnetometer reading, raw, with the gyro: into calibration's pairs.
static void cal_feed(const float m[3])
{
    uint32_t us = micros();
    uint32_t k = hist_n % HIST;
    memcpy(hist_m[k], m, sizeof(hist_m[k]));
    memcpy(hist_w[k], gyr, sizeof(hist_w[k]));
    hist_us[k] = us;
    hist_n++;
    if (cal_state != CAL_RUN) return;
    if (hist_n > PAIR_BACK && imu_ok) {
        uint32_t b = (hist_n - 1 - PAIR_BACK) % HIST;
        float w[3] = {0, 0, 0};
        for (uint32_t j = 0; j < PAIR_BACK; j++) {   // the gyro over the gap
            uint32_t q = (hist_n - 1 - j) % HIST;
            for (int i = 0; i < 3; i++) w[i] += hist_w[q][i] / PAIR_BACK;
        }
        cm_calrun_add(&run, m, hist_m[b], w, (us - hist_us[b]) * 1e-6f);
    } else {
        cm_calrun_add(&run, m, nullptr, nullptr, 0);
    }
}

// ---- the needle ------------------------------------------------------------------
static float needle_deg = NAN;

// The three shapes that make the needle, turned together (tenths of a degree,
// clockwise). Each turn redraws a large box around the needle, so a change
// smaller than NEEDLE_DEADBAND (the sensors' last flicker) is not drawn.
#define NEEDLE_DEADBAND 4   // tenths of a degree
static int32_t needle_drawn = -1;

static void set_needle_rotation(int32_t tenths)
{
    if (needle_drawn >= 0) {
        int32_t d = tenths - needle_drawn;
        if (d > 1800) d -= 3600;
        if (d < -1800) d += 3600;
        if (d > -NEEDLE_DEADBAND && d < NEEDLE_DEADBAND) return;
    }
    needle_drawn = tenths;
    lv_obj_t * parts[] = { ui_needle, ui_needle1, ui_needle_highlight };
    for (lv_obj_t * o : parts) if (o) ui_shape_set_rotation(o, tenths);
}

// ---- the compass face, in memory ---------------------------------------------------
// The designer sets the compass screen's background to a picture file
// ("S:/basic_compass.bin"). LVGL keeps no image cache here, so every time the
// needle moves it reads the pixels under it back out of flash: most of the time
// a frame takes. Read the file once into PSRAM and draw from there instead.
static lv_image_dsc_t face_dsc;
static uint8_t * face_px = nullptr;

static void preload_background(lv_obj_t * scr)
{
    const void * src = lv_obj_get_style_bg_image_src(scr, LV_PART_MAIN);
    if (!src || lv_image_src_get_type(src) != LV_IMAGE_SRC_FILE) return;   // none, or already in memory
    const char * path = (const char *)src;
    lv_fs_file_t f;
    if (lv_fs_open(&f, path, LV_FS_MODE_RD) != LV_FS_RES_OK) {
        Serial.printf("compass: cannot open %s to keep it in memory\n", path);
        return;
    }
    lv_image_header_t h;
    uint32_t got = 0;
    bool ok = lv_fs_read(&f, &h, sizeof(h), &got) == LV_FS_RES_OK && got == sizeof(h)
           && h.magic == LV_IMAGE_HEADER_MAGIC && !(h.flags & LV_IMAGE_FLAGS_COMPRESSED)
           && h.w > 0 && h.h > 0 && h.stride > 0;
    uint32_t size = ok ? (uint32_t)h.stride * h.h : 0;
    uint8_t * px = nullptr;
    if (ok) {
        px = (uint8_t *)heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        ok = px && lv_fs_read(&f, px, size, &got) == LV_FS_RES_OK && got == size;
    }
    lv_fs_close(&f);
    if (!ok) {
        if (px) heap_caps_free(px);
        Serial.printf("compass: could not load %s into memory; drawing it from flash\n", path);
        return;
    }
    if (face_px) heap_caps_free(face_px);
    face_px = px;
    memset(&face_dsc, 0, sizeof(face_dsc));
    face_dsc.header = h;
    face_dsc.data_size = size;
    face_dsc.data = face_px;
    lv_obj_set_style_bg_image_src(scr, &face_dsc, LV_PART_MAIN | LV_STATE_DEFAULT);
    Serial.printf("compass: %s kept in memory (%ux%u, %lu KB)\n", path, (unsigned)h.w, (unsigned)h.h, (unsigned long)(size / 1024));
}

// ---- how long the screen takes to draw ("perf") ------------------------------------
static bool perf_on = false;
static uint32_t perf_start_us = 0, perf_frames = 0, perf_sum_us = 0, perf_max_us = 0, perf_at = 0;

static void perf_event(lv_event_t * e)
{
    if (!perf_on) return;
    if (lv_event_get_code(e) == LV_EVENT_RENDER_START) { perf_start_us = micros(); return; }
    uint32_t us = micros() - perf_start_us;
    perf_frames++;
    perf_sum_us += us;
    if (us > perf_max_us) perf_max_us = us;
    uint32_t now = millis();
    if ((uint32_t)(now - perf_at) >= 1000) {
        Serial.printf("draw: %lu frames/s, %.1f ms each, slowest %.1f ms\n", (unsigned long)perf_frames,
                      perf_frames ? perf_sum_us / 1000.0f / perf_frames : 0.0f, perf_max_us / 1000.0f);
        perf_frames = perf_sum_us = perf_max_us = 0;
        perf_at = now;
    }
}

static void update_needle(void)
{
    if (!fus.have_heading) return;
    float true_heading = fus.heading + declination(nullptr);
    float target = isnan(here_lat) ? 0.0f   // nowhere known: point at true north
                                   : cm_bearing_deg(here_lat, here_lon, HOME_LAT, HOME_LON);
    needle_deg = cm_wrap360(NEEDLE_SIGN * (target - true_heading));
    set_needle_rotation((int32_t)lroundf(needle_deg * 10.0f) % 3600);
}

// ---- serial ------------------------------------------------------------------------
static void print_status(void)
{
    bool far;
    float d = declination(&far);
    char nm[32];
    Serial.printf("compass: magnetometer %s (%lu I2C errors), IMU %s\n", mag.ok() ? "ok" : "MISSING",
                  (unsigned long)mag.errors(), imu_ok ? "ok" : "MISSING");
    Serial.printf("  calibration %s, field %.1f uT, axes %s (index %d%s)\n", cal.valid ? "yes" : "NO",
                  cal.field, cm_axes_name(axes_index, nm, sizeof(nm)), axes_index,
                  MAG_AXES_FORCE >= 0 ? ", forced" : (cal.valid && cal.axes >= 0 ? ", found" : ", default"));
    Serial.printf("  gyro bias %.2f %.2f %.2f deg/s%s\n", gbias[0], gbias[1], gbias[2], have_gbias ? "" : " (not measured yet)");
    Serial.printf("  here %.4f, %.4f (%s%s%s)\n", here_lat, here_lon, here_src, here_city[0] ? ", " : "", here_city);
    if (!isnan(here_lat))
        Serial.printf("  home %s is %.0f km away, bearing %.1f deg true\n", HOME_NAME,
                      cm_distance_km(here_lat, here_lon, HOME_LAT, HOME_LON), cm_bearing_deg(here_lat, here_lon, HOME_LAT, HOME_LON));
    Serial.printf("  declination %.1f deg (%s)\n", d, !isnan(decl_manual) ? "set" : (far ? "table, far from any place in it - set it" : "table"));
    Serial.printf("  heading %.1f magnetic, tilt %.0f deg, field trusted %.0f%%, needle %.1f\n",
                  fus.heading, fus.tilt, fus.trust * 100, needle_deg);
}

static void serial_poll(void)
{
    static char line[64];
    static uint8_t len = 0;
    while (Serial.available()) {
        int c = Serial.read();
        if (c == '\r') continue;
        if (c != '\n') { if (len < sizeof(line) - 1) line[len++] = (char)c; continue; }
        line[len] = '\0';
        len = 0;
        float a, b;
        if (!strcmp(line, "status")) print_status();
        else if (!strcmp(line, "cal")) cal_start();
        else if (!strcmp(line, "cal clear")) {
            cm_magcal_identity(&cal); save_cal(); choose_axes(); cm_fusion_reset(&fus, 0);
            Serial.println("compass: calibration forgotten");
        }
        else if (!strcmp(line, "raw")) raw_print = !raw_print;
        else if (!strcmp(line, "perf")) {
            static bool hooked = false;
            lv_display_t * d = lv_display_get_default();
            if (!hooked && d) {
                lv_display_add_event_cb(d, perf_event, LV_EVENT_RENDER_START, NULL);
                lv_display_add_event_cb(d, perf_event, LV_EVENT_RENDER_READY, NULL);
                hooked = true;
            }
            perf_on = !perf_on;
            perf_frames = perf_sum_us = perf_max_us = 0;
            perf_at = millis();
        }
        else if (!strcmp(line, "gyro")) { still.force = true; Serial.println("compass: keep it still for 2 s"); }
        else if (!strcmp(line, "geo")) { geo_kick = true; Serial.println("compass: looking up IP geolocation"); }
        else if (!strcmp(line, "here ip")) { compass_clear_here(); Serial.println("compass: using IP geolocation"); }
        else if (sscanf(line, "here %f %f", &a, &b) == 2) { compass_set_here(a, b); print_status(); }
        else if (!strcmp(line, "decl auto")) { decl_manual = NAN; prefs.remove("decl"); print_status(); }
        else if (sscanf(line, "decl %f", &a) == 1) { decl_manual = a; prefs.putFloat("decl", a); print_status(); }
        else if (line[0]) Serial.println("compass: status | cal | cal clear | raw | perf | gyro | geo | here <lat> <lon> | here ip | decl <deg> | decl auto");
    }
}

// ---- setup and loop ---------------------------------------------------------------
static lv_obj_t * hooked_screen = nullptr;

static void compass_screen_event(lv_event_t * e)
{
    if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED && cal_state == CAL_IDLE) cal_start();
}

void compass_setup(void)
{
    display_tune_setup();
    prefs.begin("compass", false);
    load_all();
    choose_axes();
    cm_fusion_reset(&fus, cal.valid ? cal.field : 0.0f);
    if (mag.begin(Wire, MAG_I2C_ADDR)) {
        mag.setInterval(MAG_INTERVAL_MS);
        Serial.println("compass: MMC5983MA found at 0x30");
    } else {
        Serial.println("compass: MMC5983MA not answering at 0x30 - check the daughterboard's SDA/SCL/3V3");
    }
    if (!cal.valid) Serial.println("compass: not calibrated yet - hold the compass screen, or type cal");
    xTaskCreatePinnedToCore(geo_task, "compass_geo", 6144, NULL, 1, NULL, 0);
    print_status();
}

void compass_loop(void)
{
    display_tune_loop();
    power_button_loop();
    serial_poll();
    geo_take();

    if (ui_compass && ui_compass != hooked_screen) {
        lv_obj_add_event_cb(ui_compass, compass_screen_event, LV_EVENT_LONG_PRESSED, NULL);
        preload_background(ui_compass);
        hooked_screen = ui_compass;
    }

    if (mag.poll()) {
        read_imu();
        track_gyro_bias();
        const float * raw = mag.field();
        cal_feed(raw);

        float c[3], m[3];
        cm_magcal_apply(&cal, raw, c);
        cm_axes_t ax = cm_axes_from_index(axes_index);
        cm_axes_apply(&ax, c, m);

        uint32_t us = micros();
        float dt = last_fuse_us ? (us - last_fuse_us) * 1e-6f : MAG_INTERVAL_MS * 1e-3f;
        last_fuse_us = us;
        static const float flat[3] = {0, 0, 1};
        // Uncalibrated, the heading is wrong but still moves: better than a frozen needle.
        cm_fusion_update(&fus, imu_ok ? acc : flat, (imu_ok && have_gbias) ? gyr : nullptr, m, dt);
        update_needle();

        static uint32_t raw_at = 0;
        if (raw_print && (uint32_t)(millis() - raw_at) >= 100) {
            raw_at = millis();
            Serial.printf("acc %6.3f %6.3f %6.3f  gyr %7.2f %7.2f %7.2f  mag %7.2f %7.2f %7.2f  body %7.2f %7.2f %7.2f  hdg %6.1f\n",
                          acc[0], acc[1], acc[2], gyr[0], gyr[1], gyr[2], raw[0], raw[1], raw[2], m[0], m[1], m[2], fus.heading);
        }
    }

    cal_poll();

    // First time on the compass screen with no calibration: calibrate.
    static uint32_t on_compass_since = 0;
    if (ui_compass && lv_screen_active() == ui_compass) {
        if (!on_compass_since) on_compass_since = millis();
        if (!cal.valid && !auto_cal_done && mag.ok() && cal_state == CAL_IDLE && millis() - on_compass_since > 1500) cal_start();
    } else {
        on_compass_since = 0;
    }
}

// The sketch's hooks (compass.ino calls them; lw_user.cpp's empty ones give way).
void user_setup(void) { compass_setup(); }
void user_loop(void) { compass_loop(); }
