// compass_math.cpp - see compass_math.h. Plain C++, no Arduino.
// Not part of any LCD Wizard export: an export never overwrites this file.

#include "compass_math.h"
#include <string.h>
#include <stdio.h>

// ---- small helpers --------------------------------------------------------
float cm_wrap360(float d)
{
    d = fmodf(d, 360.0f);
    if (d < 0.0f) d += 360.0f;
    if (d >= 360.0f) d -= 360.0f;
    return d;
}

float cm_wrap180(float d)
{
    d = cm_wrap360(d + 180.0f) - 180.0f;
    return d;
}

static inline float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static inline void cross3(const float a[3], const float b[3], float o[3])
{
    float x = a[1] * b[2] - a[2] * b[1];
    float y = a[2] * b[0] - a[0] * b[2];
    float z = a[0] * b[1] - a[1] * b[0];
    o[0] = x; o[1] = y; o[2] = z;
}
static inline float norm3(const float a[3]) { return sqrtf(dot3(a, a)); }
static inline bool normalize3(float a[3])
{
    float n = norm3(a);
    if (!(n > 1e-9f)) return false;
    a[0] /= n; a[1] /= n; a[2] /= n;
    return true;
}
static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

// ---- magnetometer axes ------------------------------------------------------
static const uint8_t PERMS[6][3] = { {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0} };

cm_axes_t cm_axes_from_index(int index)
{
    cm_axes_t a;
    if (index < 0 || index >= 48) index = 0;
    int p = index / 8, s = index % 8;
    for (int i = 0; i < 3; i++) {
        a.src[i] = PERMS[p][i];
        a.sign[i] = (s >> i) & 1 ? -1 : 1;
    }
    return a;
}

void cm_axes_apply(const cm_axes_t * a, const float in[3], float out[3])
{
    float t[3];
    for (int i = 0; i < 3; i++) t[i] = a->sign[i] * in[a->src[i]];
    out[0] = t[0]; out[1] = t[1]; out[2] = t[2];
}

const char * cm_axes_name(int index, char * buf, size_t len)
{
    cm_axes_t a = cm_axes_from_index(index);
    snprintf(buf, len, "X=%c%c Y=%c%c Z=%c%c",
             a.sign[0] < 0 ? '-' : '+', 'X' + a.src[0],
             a.sign[1] < 0 ? '-' : '+', 'X' + a.src[1],
             a.sign[2] < 0 ? '-' : '+', 'X' + a.src[2]);
    return buf;
}

bool cm_axes_right_handed(int index)
{
    cm_axes_t a = cm_axes_from_index(index);
    float ex[3] = {1, 0, 0}, ey[3] = {0, 1, 0}, ez[3] = {0, 0, 1};
    float bx[3], by[3], bz[3], c[3];
    cm_axes_apply(&a, ex, bx);
    cm_axes_apply(&a, ey, by);
    cm_axes_apply(&a, ez, bz);
    cross3(bx, by, c);
    return dot3(c, bz) > 0.0f;
}

// ---- magnetometer calibration -----------------------------------------------
void cm_magcal_identity(cm_magcal_t * c)
{
    memset(c, 0, sizeof(*c));
    c->scale[0] = c->scale[1] = c->scale[2] = 1.0f;
    c->axes = -1;
}

void cm_magcal_apply(const cm_magcal_t * c, const float raw[3], float out[3])
{
    for (int i = 0; i < 3; i++) out[i] = (raw[i] - c->off[i]) * c->scale[i];
}

#define CAL_SPACING_UT 4.0f   // a reading is kept when it is this far from the last kept

void cm_calrun_begin(cm_calrun_t * r, cm_calsample_t * buf, int cap)
{
    memset(r, 0, sizeof(*r));
    r->buf = buf;
    r->cap = cap;
    for (int i = 0; i < 3; i++) { r->lo[i] = 1e9f; r->hi[i] = -1e9f; }
}

bool cm_calrun_add(cm_calrun_t * r, const float m[3], const float prev[3], const float w[3], float dt)
{
    r->seen++;
    for (int i = 0; i < 3; i++) {
        if (m[i] < r->lo[i]) r->lo[i] = m[i];
        if (m[i] > r->hi[i]) r->hi[i] = m[i];
    }
    if (!r->buf || r->n >= r->cap) return false;
    if (r->n > 0) {
        float d[3] = { m[0] - r->last[0], m[1] - r->last[1], m[2] - r->last[2] };
        if (norm3(d) < CAL_SPACING_UT) return false;
    }
    cm_calsample_t * s = &r->buf[r->n++];
    memcpy(s->m, m, sizeof(s->m));
    if (prev && w && dt > 0.0f) {
        memcpy(s->mp, prev, sizeof(s->mp));
        memcpy(s->w, w, sizeof(s->w));
        s->dt = dt;
    } else {
        memset(s->mp, 0, sizeof(s->mp));
        memset(s->w, 0, sizeof(s->w));
        s->dt = 0.0f;
    }
    memcpy(r->last, m, sizeof(r->last));
    return true;
}

float cm_calrun_coverage(const cm_calrun_t * r)
{
    if (r->n < 4) return 0.0f;
    float c[3], h[3];
    for (int i = 0; i < 3; i++) {
        c[i] = 0.5f * (r->lo[i] + r->hi[i]);
        h[i] = 0.5f * (r->hi[i] - r->lo[i]);
        if (h[i] < 5.0f) h[i] = 5.0f;   // a few uT of spread is not a direction
    }
    uint32_t bins = 0;
    for (int k = 0; k < r->n; k++) {
        float d[3];
        for (int i = 0; i < 3; i++) d[i] = (r->buf[k].m[i] - c[i]) / h[i];
        int ax = 0;
        if (fabsf(d[1]) > fabsf(d[ax])) ax = 1;
        if (fabsf(d[2]) > fabsf(d[ax])) ax = 2;
        int o1 = (ax + 1) % 3, o2 = (ax + 2) % 3;
        int bin = (ax * 2 + (d[ax] < 0 ? 1 : 0)) * 4 + (d[o1] < 0 ? 1 : 0) * 2 + (d[o2] < 0 ? 1 : 0);
        bins |= 1u << bin;
    }
    int hit = 0;
    for (int b = 0; b < 24; b++) hit += (bins >> b) & 1;
    return hit / 24.0f;
}

// Solve the n x n system M x = y in place (Gaussian elimination, partial pivots).
static bool solve_dense(double M[6][6], double y[6], int n, double x[6])
{
    double scale = 0.0;
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) if (fabs(M[i][j]) > scale) scale = fabs(M[i][j]);
    if (!(scale > 0.0)) return false;
    for (int col = 0; col < n; col++) {
        int piv = col;
        for (int r = col + 1; r < n; r++) if (fabs(M[r][col]) > fabs(M[piv][col])) piv = r;
        if (fabs(M[piv][col]) < scale * 1e-10) return false;
        if (piv != col) {
            for (int j = 0; j < n; j++) { double t = M[col][j]; M[col][j] = M[piv][j]; M[piv][j] = t; }
            double t = y[col]; y[col] = y[piv]; y[piv] = t;
        }
        for (int r = col + 1; r < n; r++) {
            double f = M[r][col] / M[col][col];
            if (f == 0.0) continue;
            for (int j = col; j < n; j++) M[r][j] -= f * M[col][j];
            y[r] -= f * y[col];
        }
    }
    for (int i = n - 1; i >= 0; i--) {
        double s = y[i];
        for (int j = i + 1; j < n; j++) s -= M[i][j] * x[j];
        x[i] = s / M[i][i];
    }
    return true;
}

static bool fit_once(const cm_calrun_t * r, const uint8_t * use, cm_magcal_t * out, char * why, size_t whylen)
{
    float c0[3], s = 5.0f;
    for (int i = 0; i < 3; i++) {
        c0[i] = 0.5f * (r->lo[i] + r->hi[i]);
        float h = 0.5f * (r->hi[i] - r->lo[i]);
        if (h > s) s = h;
    }
    double M[6][6], y[6], x[6];
    memset(M, 0, sizeof(M));
    memset(y, 0, sizeof(y));
    int used = 0;
    for (int k = 0; k < r->n; k++) {
        if (use && !use[k]) continue;
        double p[3], v[6];
        for (int i = 0; i < 3; i++) p[i] = (r->buf[k].m[i] - c0[i]) / s;
        v[0] = p[0] * p[0]; v[1] = p[1] * p[1]; v[2] = p[2] * p[2];
        v[3] = p[0]; v[4] = p[1]; v[5] = p[2];
        for (int i = 0; i < 6; i++) {
            y[i] += v[i];
            for (int j = 0; j < 6; j++) M[i][j] += v[i] * v[j];
        }
        used++;
    }
    if (used < 30) { snprintf(why, whylen, "too few readings"); return false; }
    if (!solve_dense(M, y, 6, x)) { snprintf(why, whylen, "turn it through more directions"); return false; }
    if (!(x[0] > 0 && x[1] > 0 && x[2] > 0)) { snprintf(why, whylen, "turn it through more directions"); return false; }
    double cp[3] = { -x[3] / (2 * x[0]), -x[4] / (2 * x[1]), -x[5] / (2 * x[2]) };
    double G = 1.0 + x[3] * x[3] / (4 * x[0]) + x[4] * x[4] / (4 * x[1]) + x[5] * x[5] / (4 * x[2]);
    if (!(G > 0)) { snprintf(why, whylen, "the readings fit no ellipsoid"); return false; }
    float rad[3];
    for (int i = 0; i < 3; i++) {
        out->off[i] = c0[i] + (float)(s * cp[i]);
        rad[i] = (float)(s * sqrt(G / x[i]));
    }
    float field = cbrtf(rad[0] * rad[1] * rad[2]);
    float rmax = fmaxf(rad[0], fmaxf(rad[1], rad[2])), rmin = fminf(rad[0], fminf(rad[1], rad[2]));
    for (int i = 0; i < 3; i++) out->scale[i] = field / rad[i];
    out->field = field;
    out->axes = -1;
    if (rmax / rmin > 1.8f) { snprintf(why, whylen, "one axis barely changed: tilt it more"); return false; }
    if (field < 10.0f || field > 150.0f) { snprintf(why, whylen, "field of %.0f uT is not the Earth's", field); return false; }
    return true;
}

bool cm_calrun_solve(const cm_calrun_t * r, cm_magcal_t * out, char * why, size_t whylen)
{
    char tmp[8];
    if (!why) { why = tmp; whylen = sizeof(tmp); }
    why[0] = '\0';
    cm_magcal_identity(out);
    if (r->n < 60) { snprintf(why, whylen, "too few readings: keep turning it"); return false; }
    if (!fit_once(r, NULL, out, why, whylen)) return false;

    // Second pass without the readings furthest off the sphere (a magnet, a
    // jolt), then the error left.
    static uint8_t use[1024];
    int n = r->n < 1024 ? r->n : 1024;
    int dropped = 0;
    for (int k = 0; k < n; k++) {
        float c[3];
        cm_magcal_apply(out, r->buf[k].m, c);
        float e = fabsf(norm3(c) / out->field - 1.0f);
        use[k] = e < 0.15f;
        if (!use[k]) dropped++;
    }
    if (dropped > 0 && dropped < n / 5) {
        cm_magcal_t again;
        cm_magcal_identity(&again);
        if (fit_once(r, use, &again, why, whylen)) *out = again;
        why[0] = '\0';
    }
    double sq = 0;
    for (int k = 0; k < n; k++) {
        float c[3];
        cm_magcal_apply(out, r->buf[k].m, c);
        float e = norm3(c) / out->field - 1.0f;
        sq += (double)e * e;
    }
    out->rms = (float)sqrt(sq / n);
    if (out->rms > 0.10f) {
        snprintf(why, whylen, "readings are %.0f%% off a sphere: move away from metal", out->rms * 100.0f);
        return false;
    }
    out->valid = 1;
    return true;
}

int cm_calrun_find_axes(const cm_calrun_t * r, const cm_magcal_t * cal, float * confidence)
{
    if (confidence) *confidence = 0.0f;
    // Enough turning to tell? 30 pairs, turning 10 deg/s on average.
    int pairs = 0;
    float rate = 0.0f;
    for (int k = 0; k < r->n; k++) {
        const cm_calsample_t * s = &r->buf[k];
        if (s->dt <= 0.0f || s->dt > 0.3f) continue;
        pairs++;
        rate += norm3(s->w);
    }
    if (pairs < 30 || rate / pairs < 10.0f) return -1;

    float best = 1e30f, second = 1e30f;
    int best_i = -1;
    // Only right-handed mappings: a mapping and the same one with every sign
    // flipped turn the same way against the gyro, and only one is a rotation.
    for (int idx = 0; idx < 48; idx++) {
        if (!cm_axes_right_handed(idx)) continue;
        cm_axes_t a = cm_axes_from_index(idx);
        double err = 0, sig = 0;
        for (int k = 0; k < r->n; k++) {
            const cm_calsample_t * s = &r->buf[k];
            if (s->dt <= 0.0f || s->dt > 0.3f) continue;
            float c1[3], c0[3], b1[3], b0[3], mid[3], dm[3], wr[3], pred[3];
            cm_magcal_apply(cal, s->m, c1);
            cm_magcal_apply(cal, s->mp, c0);
            cm_axes_apply(&a, c1, b1);
            cm_axes_apply(&a, c0, b0);
            for (int i = 0; i < 3; i++) {
                mid[i] = 0.5f * (b1[i] + b0[i]);
                dm[i] = (b1[i] - b0[i]) / s->dt;
                wr[i] = s->w[i] * CM_DEG2RAD;
            }
            // A vector fixed in the world turns against the body: dv/dt = -w x v.
            cross3(wr, mid, pred);
            for (int i = 0; i < 3; i++) {
                double e = dm[i] + pred[i];
                err += e * e;
                sig += (double)pred[i] * pred[i];
            }
        }
        float rel = (float)(err / (sig > 1e-9 ? sig : 1e-9));
        if (rel < best) { second = best; best = rel; best_i = idx; }
        else if (rel < second) second = rel;
    }
    if (best_i < 0 || best > 0.5f || second < 3.0f * best) return -1;   // nothing fits: the gyro and the magnetometer disagree
    if (confidence) *confidence = second / (best > 1e-6f ? best : 1e-6f);
    return best_i;
}

// ---- heading ----------------------------------------------------------------
#define TAU_ACCEL_S      0.5f    // how fast the accelerometer pulls "up" back, with a gyro
#define TAU_ACCEL_NOGYRO 0.15f
#define TAU_MAG_S        0.8f    // how fast the magnetometer pulls the heading back, with a gyro
#define TAU_MAG_NOGYRO   0.25f
#define ACCEL_BAND_G     0.3f    // |a| this far from 1 g: the accelerometer is not believed
#define FIELD_BAND       0.3f    // |m| this far from field_ref (as a fraction): not believed

void cm_fusion_reset(cm_fusion_t * f, float field_ref)
{
    memset(f, 0, sizeof(*f));
    f->up[2] = 1.0f;
    f->field_ref = field_ref;
}

bool cm_heading_from(const float up[3], const float m[3], float * heading_deg)
{
    float E[3], N[3];
    cross3(m, up, E);               // east: the field points north (and down)
    if (!normalize3(E)) return false;
    cross3(up, E, N);               // north, level
    // The way the compass "faces": the top of the screen, levelled. With the
    // screen nearly on edge, the back of it (or the front, if upside down).
    float F[3] = { -up[1] * up[0], 1.0f - up[1] * up[1], -up[1] * up[2] };
    if (dot3(F, F) < 0.25f) {
        float z = up[1] > 0 ? -1.0f : 1.0f;   // top up: looking through the back
        F[0] = -up[2] * up[0] * z;
        F[1] = -up[2] * up[1] * z;
        F[2] = (1.0f - up[2] * up[2]) * z;
    }
    if (!normalize3(F)) return false;
    *heading_deg = cm_wrap360(atan2f(dot3(F, E), dot3(F, N)) * CM_RAD2DEG);
    return true;
}

void cm_fusion_update(cm_fusion_t * f, const float a[3], const float w[3], const float m[3], float dt)
{
    if (!(dt > 0.0f) || dt > 0.5f) dt = 0.02f;
    // Up: turned with the gyro, pulled toward the accelerometer when it reads 1 g.
    if (w && f->have_up) {
        float wr[3] = { w[0] * CM_DEG2RAD, w[1] * CM_DEG2RAD, w[2] * CM_DEG2RAD }, d[3];
        cross3(f->up, wr, d);   // a world vector in the body frame: dv/dt = v x w
        for (int i = 0; i < 3; i++) f->up[i] += d[i] * dt;
        normalize3(f->up);
    }
    if (a) {
        float an[3] = { a[0], a[1], a[2] };
        float g = norm3(an);
        if (normalize3(an)) {
            if (!f->have_up) {
                memcpy(f->up, an, sizeof(an));
                f->have_up = 1;
            } else {
                float wt = clampf(1.0f - fabsf(g - 1.0f) / ACCEL_BAND_G, 0.0f, 1.0f);
                float k = clampf(dt / (w ? TAU_ACCEL_S : TAU_ACCEL_NOGYRO), 0.0f, 1.0f) * wt;
                for (int i = 0; i < 3; i++) f->up[i] += (an[i] - f->up[i]) * k;
                normalize3(f->up);
            }
        }
    }
    f->tilt = acosf(clampf(f->up[2], -1.0f, 1.0f)) * CM_RAD2DEG;

    // Heading: turned with the gyro about "up", pulled toward the magnetometer.
    if (w && f->have_heading) f->heading = cm_wrap360(f->heading - dot3(w, f->up) * dt);
    if (m) {
        f->trust = 1.0f;
        if (f->field_ref > 0.0f) f->trust = clampf(1.0f - fabsf(norm3(m) / f->field_ref - 1.0f) / FIELD_BAND, 0.0f, 1.0f);
        float hm;
        if (cm_heading_from(f->up, m, &hm)) {
            if (!f->have_heading) {
                if (f->trust > 0.3f) { f->heading = hm; f->have_heading = 1; }
            } else {
                float k = clampf(dt / (w ? TAU_MAG_S : TAU_MAG_NOGYRO), 0.0f, 1.0f) * f->trust;
                f->heading = cm_wrap360(f->heading + cm_wrap180(hm - f->heading) * k);
            }
        }
    }
}

// ---- the world ---------------------------------------------------------------
float cm_bearing_deg(float lat1, float lon1, float lat2, float lon2)
{
    double p1 = lat1 * (M_PI / 180), p2 = lat2 * (M_PI / 180), dl = (lon2 - lon1) * (M_PI / 180);
    double y = sin(dl) * cos(p2);
    double x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl);
    return cm_wrap360((float)(atan2(y, x) * (180 / M_PI)));
}

float cm_distance_km(float lat1, float lon1, float lat2, float lon2)
{
    double p1 = lat1 * (M_PI / 180), p2 = lat2 * (M_PI / 180);
    double dp = p2 - p1, dl = (lon2 - lon1) * (M_PI / 180);
    double h = sin(dp / 2) * sin(dp / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
    return (float)(2 * 6371.0 * asin(sqrt(h < 1 ? h : 1)));
}

// Approximate declination around 2025-2027, degrees east positive. Good to a
// degree or two; for exact values see NOAA's calculator and set it with
// "decl <degrees>" on the serial port.
static const struct { float lat, lon, dec; } DECL[] = {
    { 43.65f,  -79.38f,  -9.8f },  // Toronto
    { 45.42f,  -75.70f, -12.8f },  // Ottawa
    { 45.50f,  -73.57f, -13.7f },  // Montreal
    { 46.81f,  -71.21f, -15.5f },  // Quebec City
    { 44.65f,  -63.57f, -16.3f },  // Halifax
    { 47.56f,  -52.71f, -18.0f },  // St. John's
    { 46.49f,  -80.99f,  -9.3f },  // Sudbury
    { 48.38f,  -89.25f,  -2.5f },  // Thunder Bay
    { 49.90f,  -97.14f,   2.2f },  // Winnipeg
    { 50.45f, -104.61f,   7.0f },  // Regina
    { 52.13f, -106.67f,   7.6f },  // Saskatoon
    { 51.05f, -114.07f,  12.6f },  // Calgary
    { 53.55f, -113.49f,  13.0f },  // Edmonton
    { 49.28f, -123.12f,  15.3f },  // Vancouver
    { 48.43f, -123.37f,  15.4f },  // Victoria
    { 49.89f, -119.50f,  14.3f },  // Kelowna
    { 61.22f, -149.90f,  14.5f },  // Anchorage
    { 47.61f, -122.33f,  15.0f },  // Seattle
    { 45.52f, -122.68f,  14.6f },  // Portland
    { 37.77f, -122.42f,  12.9f },  // San Francisco
    { 38.58f, -121.49f,  12.8f },  // Sacramento
    { 34.05f, -118.24f,  11.3f },  // Los Angeles
    { 32.72f, -117.16f,  10.8f },  // San Diego
    { 36.17f, -115.14f,  11.0f },  // Las Vegas
    { 33.45f, -112.07f,   9.8f },  // Phoenix
    { 40.76f, -111.89f,  10.5f },  // Salt Lake City
    { 43.62f, -116.20f,  12.5f },  // Boise
    { 45.78f, -108.50f,  10.0f },  // Billings
    { 39.74f, -104.99f,   7.6f },  // Denver
    { 35.08f, -106.65f,   8.0f },  // Albuquerque
    { 32.78f,  -96.80f,   2.5f },  // Dallas
    { 29.76f,  -95.37f,   1.5f },  // Houston
    { 30.27f,  -97.74f,   3.0f },  // Austin
    { 39.10f,  -94.58f,   1.0f },  // Kansas City
    { 44.98f,  -93.27f,  -0.3f },  // Minneapolis
    { 41.88f,  -87.63f,  -3.6f },  // Chicago
    { 42.33f,  -83.05f,  -7.4f },  // Detroit
    { 39.96f,  -82.99f,  -7.0f },  // Columbus
    { 36.16f,  -86.78f,  -3.8f },  // Nashville
    { 33.75f,  -84.39f,  -5.0f },  // Atlanta
    { 29.95f,  -90.07f,  -0.5f },  // New Orleans
    { 25.76f,  -80.19f,  -6.6f },  // Miami
    { 38.90f,  -77.04f, -10.5f },  // Washington
    { 39.95f,  -75.17f, -11.8f },  // Philadelphia
    { 40.71f,  -74.01f, -12.8f },  // New York
    { 42.36f,  -71.06f, -14.0f },  // Boston
    { 19.43f,  -99.13f,   4.5f },  // Mexico City
};

float cm_declination_estimate(float lat, float lon, bool * far)
{
    const int n = sizeof(DECL) / sizeof(DECL[0]);
    double wsum = 0, vsum = 0;
    float nearest = 1e9f;
    for (int i = 0; i < n; i++) {
        float d = cm_distance_km(lat, lon, DECL[i].lat, DECL[i].lon);
        if (d < nearest) nearest = d;
        if (d < 1.0f) { if (far) *far = false; return DECL[i].dec; }
        if (d > 2500.0f) continue;
        double w = 1.0 / ((double)d * d);
        wsum += w;
        vsum += w * DECL[i].dec;
    }
    if (far) *far = nearest > 1200.0f;
    return wsum > 0 ? (float)(vsum / wsum) : 0.0f;
}
