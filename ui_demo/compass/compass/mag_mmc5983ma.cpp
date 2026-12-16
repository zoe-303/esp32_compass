// mag_mmc5983ma.cpp - see mag_mmc5983ma.h.
// Register map from the MEMSIC MMC5983MA datasheet (Rev A).
// Not part of any LCD Wizard export: an export never overwrites this file.

#include "mag_mmc5983ma.h"

#define REG_XOUT0     0x00   // 0x00..0x05: X, Y, Z bits 17..2; 0x06: the two low bits of each
#define REG_STATUS    0x08   // bit 0: magnetic reading done (write 1 to clear)
#define REG_CTRL0     0x09   // bit 0 TM_M (take a reading), bit 3 SET, bit 4 RESET
#define REG_CTRL1     0x0A   // bits 1..0 bandwidth, bit 7 software reset
#define REG_CTRL2     0x0B   // continuous mode (off here)
#define REG_PRODUCT   0x2F   // reads 0x30

#define CTRL0_TM_M    0x01
#define CTRL0_SET     0x08
#define CTRL0_RESET   0x10
#define CTRL1_SW_RST  0x80
#define CTRL1_BW_100  0x00   // 8 ms a reading, the least noisy

#define SETTLE_US     1000u  // after a SET or RESET pulse
#define MEAS_TIMEOUT_US 40000u
#define BRIDGE_EVERY_MS 1000u

#define COUNTS_ZERO   131072.0f
#define COUNTS_PER_UT 163.84f   // 16384 counts per gauss, 100 uT per gauss

bool MMC5983MA::write(uint8_t reg, uint8_t val)
{
    wire_->beginTransmission(addr_);
    wire_->write(reg);
    wire_->write(val);
    return wire_->endTransmission() == 0;
}

bool MMC5983MA::read(uint8_t reg, uint8_t * buf, uint8_t n)
{
    wire_->beginTransmission(addr_);
    wire_->write(reg);
    if (wire_->endTransmission(false) != 0) return false;
    if (wire_->requestFrom(addr_, n) != n) return false;
    for (uint8_t i = 0; i < n; i++) buf[i] = (uint8_t)wire_->read();
    return true;
}

bool MMC5983MA::begin(TwoWire & wire, uint8_t addr)
{
    wire_ = &wire;
    addr_ = addr;
    present_ = false;
    step_ = IDLE;
    haveBridge_ = false;
    if (!write(REG_CTRL1, CTRL1_SW_RST)) return false;
    delay(15);   // the chip reloads its trim after a reset
    uint8_t id = 0;
    if (!read(REG_PRODUCT, &id, 1) || id != 0x30) {
        Serial.printf("MMC5983MA: product ID 0x%02X, expected 0x30\n", id);
        return false;
    }
    if (!write(REG_CTRL1, CTRL1_BW_100) || !write(REG_CTRL2, 0x00)) return false;
    present_ = true;
    return true;
}

bool MMC5983MA::readField(float out[3])
{
    uint8_t b[7];
    if (!read(REG_XOUT0, b, 7)) return false;
    uint32_t x = ((uint32_t)b[0] << 10) | ((uint32_t)b[1] << 2) | ((b[6] >> 6) & 3);
    uint32_t y = ((uint32_t)b[2] << 10) | ((uint32_t)b[3] << 2) | ((b[6] >> 4) & 3);
    uint32_t z = ((uint32_t)b[4] << 10) | ((uint32_t)b[5] << 2) | ((b[6] >> 2) & 3);
    out[0] = ((float)x - COUNTS_ZERO) / COUNTS_PER_UT;
    out[1] = ((float)y - COUNTS_ZERO) / COUNTS_PER_UT;
    out[2] = ((float)z - COUNTS_ZERO) / COUNTS_PER_UT;
    return true;
}

bool MMC5983MA::done()
{
    uint8_t s = 0;
    return read(REG_STATUS, &s, 1) && (s & 0x01);
}

bool MMC5983MA::poll()
{
    if (!present_) return false;
    uint32_t us = micros();
    uint32_t since = us - stepAt_;
    bool fail = false, fresh = false;

    switch (step_) {
    case IDLE: {
        uint32_t ms = millis();
        if ((uint32_t)(ms - lastStart_) < interval_) break;
        lastStart_ = ms;
        bool bridge = !haveBridge_ || (uint32_t)(ms - lastBridge_) >= BRIDGE_EVERY_MS;
        fail = !write(REG_CTRL0, CTRL0_SET);
        step_ = bridge ? SET_SETTLE : NORM_SETTLE;
        stepAt_ = us;
        break;
    }
    case SET_SETTLE:
    case RESET_SETTLE:
    case NORM_SETTLE:
        if (since < SETTLE_US) break;
        fail = !write(REG_STATUS, 0x01) || !write(REG_CTRL0, CTRL0_TM_M);
        step_ = (Step)(step_ + 1);
        stepAt_ = us;
        break;
    case SET_MEAS:
        if (!done()) { fail = since > MEAS_TIMEOUT_US; break; }
        fail = !readField(set_) || !write(REG_CTRL0, CTRL0_RESET);
        step_ = RESET_SETTLE;
        stepAt_ = us;
        break;
    case RESET_MEAS: {
        if (!done()) { fail = since > MEAS_TIMEOUT_US; break; }
        float r[3];
        if (!readField(r)) { fail = true; break; }
        // After SET a reading is +H + offset, after RESET -H + offset.
        for (int i = 0; i < 3; i++) {
            bridge_[i] = 0.5f * (set_[i] + r[i]);
            field_[i] = 0.5f * (set_[i] - r[i]);
        }
        haveBridge_ = true;
        lastBridge_ = millis();
        at_ = lastBridge_;
        step_ = IDLE;
        fresh = true;
        break;
    }
    case NORM_MEAS: {
        if (!done()) { fail = since > MEAS_TIMEOUT_US; break; }
        float f[3];
        if (!readField(f)) { fail = true; break; }
        for (int i = 0; i < 3; i++) field_[i] = f[i] - bridge_[i];
        at_ = millis();
        step_ = IDLE;
        fresh = true;
        break;
    }
    }
    if (fail) {
        errors_++;
        step_ = IDLE;
    }
    return fresh;
}
