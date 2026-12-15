// mag_mmc5983ma.h - MEMSIC MMC5983MA magnetometer on I2C, read without waiting.
//
// Every reading is taken after a SET pulse; every so often a SET/RESET pair
// measures the sensor's own bridge offset (which drifts with temperature) and
// it is taken off every reading after it. INT is not used: the status register
// says when a reading is done.
// Not part of any LCD Wizard export: an export never overwrites this file.

#pragma once

#include <Arduino.h>
#include <Wire.h>

class MMC5983MA {
public:
    static const uint8_t ADDR = 0x30;

    // Reset the chip and check it is there. Blocks ~15 ms.
    bool begin(TwoWire & wire = Wire, uint8_t addr = ADDR);
    bool ok() const { return present_; }

    // Call often (every pass of loop()). Returns true when a new reading is ready.
    bool poll();

    // The last reading, microtesla, in the chip's own axes, bridge offset removed.
    const float * field() const { return field_; }
    uint32_t readingAt() const { return at_; }   // millis() of the last reading
    float bridgeOffset(int axis) const { return bridge_[axis]; }

    void setInterval(uint16_t ms) { interval_ = ms; }   // between readings (>= 10)
    uint32_t errors() const { return errors_; }

private:
    enum Step : uint8_t { IDLE, SET_SETTLE, SET_MEAS, RESET_SETTLE, RESET_MEAS, NORM_SETTLE, NORM_MEAS };

    bool write(uint8_t reg, uint8_t val);
    bool read(uint8_t reg, uint8_t * buf, uint8_t n);
    bool readField(float out[3]);   // raw, uT, offset not removed
    bool done();

    TwoWire * wire_ = nullptr;
    uint8_t addr_ = ADDR;
    bool present_ = false;
    Step step_ = IDLE;
    uint32_t stepAt_ = 0;     // micros() when the step began
    uint32_t lastStart_ = 0;  // millis() when the last reading began
    uint32_t lastBridge_ = 0; // millis() of the last offset measurement
    uint16_t interval_ = 20;
    float set_[3] = {0, 0, 0};
    float bridge_[3] = {0, 0, 0};
    bool haveBridge_ = false;
    float field_[3] = {0, 0, 0};
    uint32_t at_ = 0;
    uint32_t errors_ = 0;
};
