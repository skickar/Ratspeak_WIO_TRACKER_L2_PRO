#include "IOExpander.h"

#ifdef WIO_TRACKER_L2

#include <Wire.h>
#include "config/BoardConfig.h"

namespace IOExpander {

// PCA9555 register pairs (low byte = port 0, auto-increments to port 1)
static constexpr uint8_t REG_INPUT  = 0x00;
static constexpr uint8_t REG_OUTPUT = 0x02;
static constexpr uint8_t REG_CONFIG = 0x06;   // 1 = input, 0 = output

// Shadows start at the chip's power-on defaults and are replaced by a
// read-back in begin().
static uint16_t s_out = 0xFFFF;
static uint16_t s_cfg = 0xFFFF;
static bool s_ok = false;
static unsigned long s_lcdResetReleasedMs = 0;

// The stock firmware gives the panel 500 ms after reset before talking to it.
static constexpr unsigned long LCD_SETTLE_MS = 500;

static bool writeReg16(uint8_t reg, uint16_t value) {
    for (int attempt = 0; attempt < 3; attempt++) {
        Wire.beginTransmission((uint8_t)EXPANDER_I2C_ADDR);
        Wire.write(reg);
        Wire.write((uint8_t)(value & 0xFF));
        Wire.write((uint8_t)(value >> 8));
        if (Wire.endTransmission() == 0) return true;
        delay(2);
    }
    return false;
}

static bool readReg16(uint8_t reg, uint16_t& value) {
    Wire.beginTransmission((uint8_t)EXPANDER_I2C_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)EXPANDER_I2C_ADDR, (uint8_t)2) != 2) return false;
    uint8_t lo = Wire.read();
    uint8_t hi = Wire.read();
    value = (uint16_t)lo | ((uint16_t)hi << 8);
    return true;
}

bool begin() {
    uint16_t out = 0, cfg = 0;
    s_ok = readReg16(REG_OUTPUT, out) && readReg16(REG_CONFIG, cfg);
    if (s_ok) {
        s_out = out;
        s_cfg = cfg;
    }
    return s_ok;
}

bool ok() { return s_ok; }

bool write(uint8_t bit, bool level) {
    if (!s_ok || bit > 15) return false;
    const uint16_t mask = (uint16_t)1 << bit;
    const uint16_t out = level ? (s_out | mask) : (s_out & ~mask);
    // Latch the level before switching the pin to output, so it never drives
    // the wrong level for an instant.
    if (!writeReg16(REG_OUTPUT, out)) return false;
    s_out = out;
    if (s_cfg & mask) {
        const uint16_t cfg = s_cfg & ~mask;
        if (!writeReg16(REG_CONFIG, cfg)) return false;
        s_cfg = cfg;
    }
    return true;
}

bool setInput(uint8_t bit) {
    if (!s_ok || bit > 15) return false;
    const uint16_t mask = (uint16_t)1 << bit;
    if (s_cfg & mask) return true;
    const uint16_t cfg = s_cfg | mask;
    if (!writeReg16(REG_CONFIG, cfg)) return false;
    s_cfg = cfg;
    return true;
}

bool readInputs(uint16_t& bits) {
    if (!s_ok) return false;
    return readReg16(REG_INPUT, bits);
}

bool powerUpBoard() {
    if (!begin()) return false;

    bool good = true;
    good &= setInput(EXP_BTN_WAKE);
    good &= setInput(EXP_I2C_INT);
    good &= setInput(EXP_SD_DETECT);

    // Rails this firmware does not use stay off; GNSS and the speaker amp are
    // switched on only while they are in use.
    good &= write(EXP_OTG_EN, false);
    good &= write(EXP_PA_PWR_EN, false);
    good &= write(EXP_GROVE_PWR_EN, false);
    good &= write(EXP_LED_USER, false);
    good &= write(EXP_GNSS_RST, false);      // reset is active high: released
    good &= write(EXP_GNSS_PWR_EN, false);
    good &= write(EXP_SD_PWR_EN, true);
    good &= write(EXP_BAT_ADC_EN, true);
    delay(10);

    // LCD: rail up, then a reset pulse.
    good &= write(EXP_LCD_PWR_EN, true);
    delay(50);
    good &= write(EXP_LCD_RST, true);
    delay(5);
    good &= write(EXP_LCD_RST, false);
    delay(10);
    good &= write(EXP_LCD_RST, true);
    s_lcdResetReleasedMs = millis();
    good &= write(EXP_LCD_CS, true);

    // Touch: INT held low through reset selects I2C address 0x5D.
    good &= write(EXP_TP_RST, false);
    good &= write(EXP_TP_INT, false);
    delay(10);
    good &= write(EXP_TP_RST, true);
    delay(60);

    return good;
}

void waitLcdReady() {
    while (millis() - s_lcdResetReleasedMs < LCD_SETTLE_MS) delay(5);
}

void gnssPower(bool on) {
    if (on) {
        write(EXP_GNSS_PWR_EN, true);
        write(EXP_GNSS_RST, true);
        delay(10);
        write(EXP_GNSS_RST, false);
    } else {
        write(EXP_GNSS_PWR_EN, false);
    }
}

void speakerAmp(bool on) {
    write(EXP_PA_PWR_EN, on);
}

bool wakeButtonPressed() {
    uint16_t bits = 0xFFFF;
    if (!readInputs(bits)) return false;
    return (bits & ((uint16_t)1 << EXP_BTN_WAKE)) == 0;
}

}  // namespace IOExpander

#endif  // WIO_TRACKER_L2
