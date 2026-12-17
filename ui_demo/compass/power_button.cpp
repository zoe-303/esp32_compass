// power_button.cpp - the sleep button (SLEEP_BUTTON_PIN in compass_config.h).
//
// A short press puts the device to sleep: the screen goes dark the way "Screen
// off when idle" does it (so it comes back at the same brightness), the panel
// is put into its own sleep, and the ESP32 goes into light sleep until the
// button is pressed again. In light sleep nothing runs, so moving the compass
// or touching the screen does not wake it, unlike a screen that has only gone
// dark. Wi-Fi drops while asleep and joins again on waking; the needle and
// the IP location carry on where they were.
// Not part of any LCD Wizard export: an export never overwrites this file.

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include "src/ui/ui.h"
#include "app_logic.h"
#include "compass_config.h"
#include "power_button.h"

extern Arduino_DataBus * bus;   // compass.ino's

static bool pressed(void)
{
    int v = digitalRead(SLEEP_BUTTON_PIN);
    return SLEEP_BUTTON_ACTIVE_HIGH ? v == HIGH : v == LOW;
}

static void panel_command(uint8_t c)
{
    bus->beginWrite();
    bus->writeCommand(c);
    bus->endWrite();
}

static void wait_for_release(void)
{
    uint32_t t = millis();
    while (pressed() && millis() - t < 5000) delay(10);
    delay(40);   // let it stop bouncing
}

static void sleep_now(void)
{
    Serial.println("sleep: going to sleep - press the button to wake");
    Serial.flush();
    app_screen_sleep();          // dark, remembering the level it was lit at
    panel_command(0x28);         // display off
    panel_command(0x10);         // panel sleep in
    delay(10);

    gpio_wakeup_enable((gpio_num_t)SLEEP_BUTTON_PIN, SLEEP_BUTTON_ACTIVE_HIGH ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    for (;;) {
        esp_light_sleep_start();
        // Only a real press wakes it: held for 30 ms, not a glitch.
        delay(30);
        if (pressed()) break;
    }
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    gpio_wakeup_disable((gpio_num_t)SLEEP_BUTTON_PIN);

    panel_command(0x11);         // panel sleep out
    delay(120);                  // the CO5300 needs this before the next command
    panel_command(0x29);         // display on
    lv_obj_invalidate(lv_screen_active());   // draw everything fresh
    app_screen_wake();           // light, at the level it had
    Serial.println("sleep: awake");
    wait_for_release();          // the waking press must not sleep it again
}

void power_button_loop(void)
{
    static bool was = false;
    static uint32_t down_at = 0;
    bool now = pressed();
    if (now && !was) down_at = millis();
    if (!now && was) {
        uint32_t held = millis() - down_at;
        if (held >= 30 && held <= SLEEP_BUTTON_MAX_MS) sleep_now();
    }
    was = pressed();
}
