// display_tune.cpp - a faster way to the panel, and a fix for the brightness
// slider, from outside the generated files (an export never overwrites this).
//
// 1. The panel transfer runs on the other core. The generated flush sends each
//    40-line strip to the CO5300 and waits for it to go before LVGL may draw
//    the next one, so the second draw buffer it allocates is never used. Here
//    the flush hands the strip to a task on core 0 and returns at once: LVGL
//    draws the next strip into the other buffer while this one is sent.
//    Nothing else touches the panel during a refresh, and every refresh waits
//    for its last strip before it ends, so backlight_set() (which writes to the
//    panel too) never meets a transfer halfway.
//
// 2. The brightness slider on the display_settings screen is set to act on
//    LV_EVENT_INSERT, which only text areas send: moving it changed nothing.
//    This adds the same action on LV_EVENT_VALUE_CHANGED. (Fix the event's
//    trigger to "Value changed" in LCD Wizard too; both together do no harm.)

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include "src/ui/ui.h"
#include "src/ui/ui_backlight.h"
#include "display_tune.h"

extern Arduino_GFX * gfx;   // compass.ino's

// ---- the flush, on core 0 -------------------------------------------------------
static TaskHandle_t flush_task_h = nullptr;
static SemaphoreHandle_t flush_go = nullptr;
static volatile bool flush_busy = false;
static struct { lv_display_t * disp; lv_area_t area; uint16_t * px; } job;

static void flush_task(void *)
{
    for (;;) {
        xSemaphoreTake(flush_go, portMAX_DELAY);
        uint32_t w = job.area.x2 - job.area.x1 + 1;
        uint32_t h = job.area.y2 - job.area.y1 + 1;
        gfx->draw16bitRGBBitmap(job.area.x1, job.area.y1, job.px, w, h);
        // LVGL's mark first, then ours: flush_wait() returns on ours, and LVGL
        // must not have started the next strip before its mark is cleared.
        lv_display_flush_ready(job.disp);
        flush_busy = false;
    }
}

static void flush_async(lv_display_t * disp, const lv_area_t * area, uint8_t * px)
{
    // LVGL calls this only once the strip before has been sent (flush_ready).
    job.disp = disp;
    job.area = *area;
    job.px = (uint16_t *)px;
    flush_busy = true;
    xSemaphoreGive(flush_go);
}

// The end of every refresh: wait for the last strip, so that the panel is free
// for anything else (the backlight) outside lv_timer_handler()'s drawing.
static void refresh_done(lv_event_t *)
{
    while (flush_busy) vTaskDelay(1);
}

// While LVGL waits for a strip to go, let other tasks on this core run.
static void flush_wait(lv_display_t *)
{
    while (flush_busy) taskYIELD();
}

static bool start_async_flush(void)
{
    lv_display_t * d = lv_display_get_default();
    if (!d || !gfx) return false;
    flush_go = xSemaphoreCreateBinary();
    if (!flush_go) return false;
    // Core 0, above the Arduino loop's priority and below Wi-Fi's.
    if (xTaskCreatePinnedToCore(flush_task, "lv_flush", 4096, NULL, 5, &flush_task_h, 0) != pdPASS) {
        vSemaphoreDelete(flush_go);
        flush_go = nullptr;
        return false;
    }
    lv_display_set_flush_cb(d, flush_async);
    lv_display_set_flush_wait_cb(d, flush_wait);
    lv_display_add_event_cb(d, refresh_done, LV_EVENT_REFR_READY, NULL);
    return true;
}

// ---- the brightness slider --------------------------------------------------------
static lv_obj_t * hooked_slider = nullptr;

static void brightness_changed(lv_event_t * e)
{
    lv_obj_t * s = (lv_obj_t *)lv_event_get_target_obj(e);
    _ui_backlight_from_widget(s, 10);   // the 10 % floor the design gives it
}

// ---- hooks ---------------------------------------------------------------------------
void display_tune_setup(void)
{
    if (start_async_flush()) Serial.println("display: panel transfers on core 0, drawing overlaps them");
    else Serial.println("display: could not start the transfer task; drawing as before");
}

void display_tune_loop(void)
{
    // The display_settings screen is built when it is first opened: hook its
    // slider when it appears (and again if the screen is ever rebuilt).
    if (ui_display_slider && ui_display_slider != hooked_slider) {
        lv_obj_add_event_cb(ui_display_slider, brightness_changed, LV_EVENT_VALUE_CHANGED, NULL);
        hooked_slider = ui_display_slider;
    }
}
