#include "TouchInput.h"

TouchInput* TouchInput::_instance = nullptr;

#ifdef RETIA_BADGE
// -----------------------------------------------------------------------------
// Retia badge touch: XPT2046 resistive controller on CROSSED SPI data lines
// (schematic bug RN5) — the chip's DIN is wired to the bus MISO net (GPIO12) and
// its DOUT to the bus MOSI net (GPIO11), so no SPI peripheral can reach it. We
// bit-bang the transaction with the pin roles reversed, then hand the shared
// pins back to the FSPI (SPI2) peripheral so the ILI9341/LoRa never notice.
// MUST run on the loop/LVGL task only (it detours the shared bus). Ported from
// the bench-proven wadamesh RetiaXPT2046Touch driver.
// -----------------------------------------------------------------------------
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"

// Corner-tap calibration (rotation-3 display, 320x240), measured from stylus
// taps at all four corners. rx falls left->right, ry rises top->bottom.
// (Resistive panels vary a little between units; a per-device calibration flow
// could refine this further.)
static constexpr int XPT_RAW_X_LEFT   = 3874;
static constexpr int XPT_RAW_X_RIGHT  = 421;
static constexpr int XPT_RAW_Y_TOP    = 318;
static constexpr int XPT_RAW_Y_BOTTOM = 3791;

// One reversed-role bit-banged 8-bit command + 16-bit response.
static uint16_t xptXfer(uint8_t cmd) {
    digitalWrite(TOUCH_CS, LOW);
    delayMicroseconds(2);
    for (int i = 7; i >= 0; i--) {
        digitalWrite(SPI_MISO, (cmd >> i) & 1);   // chip DIN sits on the MISO net (bug)
        delayMicroseconds(1);
        digitalWrite(SPI_SCK, HIGH); delayMicroseconds(1);
        digitalWrite(SPI_SCK, LOW);  delayMicroseconds(1);
    }
    uint16_t v = 0;
    digitalWrite(SPI_MISO, LOW);
    for (int i = 0; i < 16; i++) {
        digitalWrite(SPI_SCK, HIGH); delayMicroseconds(1);
        v = (v << 1) | digitalRead(SPI_MOSI);      // chip DOUT sits on the MOSI net (bug)
        digitalWrite(SPI_SCK, LOW);  delayMicroseconds(1);
    }
    digitalWrite(TOUCH_CS, HIGH);
    return (v >> 3) & 0x0FFF;
}

// Take the shared pins over as GPIO, read the panel, restore FSPI routing.
static bool xptReadRaw(uint16_t* rx, uint16_t* ry, uint16_t* zout) {
    pinMode(SPI_MOSI, INPUT);    // chip DOUT drives this line
    pinMode(SPI_MISO, OUTPUT);   // we drive chip DIN here
    pinMode(SPI_SCK, OUTPUT);
    digitalWrite(SPI_SCK, LOW);

    uint16_t z1 = xptXfer(0xB0);
    if (zout) *zout = z1;
    bool pressed = z1 > 60;
    uint16_t x = 0, y = 0;
    if (pressed) {
        x = xptXfer(0x90);
        y = xptXfer(0xD0);
        pressed = xptXfer(0xB0) > 40;   // second Z read rejects release transients
    }

    // Hand the pins back to FSPI (SPI2). CRITICAL role restore:
    //   pin 11 -> FSPI MOSI OUT, pin 12 -> FSPI MISO IN. Swapping these kills the bus.
    esp_rom_gpio_connect_out_signal(SPI_SCK,  FSPICLK_OUT_IDX, false, false);
    esp_rom_gpio_connect_out_signal(SPI_MOSI, FSPID_OUT_IDX,  false, false);
    pinMode(SPI_MISO, INPUT);
    esp_rom_gpio_connect_in_signal(SPI_MISO, FSPIQ_IN_IDX, false);

    if (pressed) { *rx = x; *ry = y; }
    return pressed;
}
#endif // RETIA_BADGE

bool TouchInput::begin() {
    _instance = this;

#ifdef RETIA_BADGE
    pinMode(TOUCH_CS, OUTPUT);
    digitalWrite(TOUCH_CS, HIGH);
    pinMode(TOUCH_INT, INPUT_PULLUP);   // XPT2046 PENIRQ is open-drain, active low
    uint16_t rx = 0, ry = 0, z = 0;
    xptReadRaw(&rx, &ry, &z);           // one probe; also restores FSPI pin routing
    Serial.printf("[TOUCH] XPT2046 bit-bang (badge) initialized (idle z=%u)\n", z);
    return true;
#else
    // GT911 INT pin (on the Wio Tracker L2 it is on the I/O expander, not a GPIO)
    if (TOUCH_INT >= 0) pinMode(TOUCH_INT, INPUT);

    // Try GT911 at both possible addresses
    Wire.beginTransmission(TOUCH_I2C_ADDR_1);
    uint8_t err = Wire.endTransmission();
    if (err != 0) {
        Wire.beginTransmission(TOUCH_I2C_ADDR_2);
        err = Wire.endTransmission();
        if (err != 0) {
            Serial.println("[TOUCH] GT911 not found at 0x5D or 0x14");
            return false;
        }
        _i2cAddress = TOUCH_I2C_ADDR_2;
    } else {
        _i2cAddress = TOUCH_I2C_ADDR_1;
    }
    Serial.print("[TOUCH] GT911 found at 0x");
    Serial.println(_i2cAddress, HEX);

    Serial.println("[TOUCH] Touch input registered");
    return true;
#endif // RETIA_BADGE
}

void TouchInput::update() {
#ifdef RETIA_BADGE
    uint16_t rx = 0, ry = 0, z = 0;
    bool pressed = xptReadRaw(&rx, &ry, &z);
    if (pressed) {
        long mx = (long)(XPT_RAW_X_LEFT - (int)rx) * (TFT_WIDTH - 1) /
                  (XPT_RAW_X_LEFT - XPT_RAW_X_RIGHT);
        long my = (long)((int)ry - XPT_RAW_Y_TOP) * (TFT_HEIGHT - 1) /
                  (XPT_RAW_Y_BOTTOM - XPT_RAW_Y_TOP);
        if (mx < 0) mx = 0;
        if (mx > TFT_WIDTH - 1)  mx = TFT_WIDTH - 1;
        if (my < 0) my = 0;
        if (my > TFT_HEIGHT - 1) my = TFT_HEIGHT - 1;
        // The calibration formula already yields screen coordinates directly for
        // this rotation-3 panel (verified from four corner-tap raw captures), so
        // neither axis is inverted here.
        _x = (int16_t)mx;
        _y = (int16_t)my;
        _touched = true;
    } else {
        _touched = false;
    }
    // Diagnostic: log Z (pressure) every ~500ms REGARDLESS of press, so an
    // absent tap and a mis-detected tap look different in the serial log.
    static unsigned long dbg = 0;
    if (millis() > dbg) {
        dbg = millis() + 500;
        Serial.printf("[RTOUCH] z=%u pressed=%d raw=(%u,%u) xy=(%d,%d)\n",
                      z, (int)pressed, rx, ry, _x, _y);
    }
#else
    readGT911();
#endif
}

bool TouchInput::readGT911() {
    // Read touch status register (0x814E)
    Wire.beginTransmission(_i2cAddress);
    Wire.write(0x81);
    Wire.write(0x4E);
    if (Wire.endTransmission() != 0) {
        _touched = false;
        return false;
    }

    Wire.requestFrom(_i2cAddress, (uint8_t)1);
    if (!Wire.available()) {
        _touched = false;
        return false;
    }

    uint8_t status = Wire.read();
    uint8_t touchCount = status & 0x0F;
    bool bufferReady = (status & 0x80) != 0;

    if (!bufferReady || touchCount == 0) {
        _touched = false;
        Wire.beginTransmission(_i2cAddress);
        Wire.write(0x81);
        Wire.write(0x4E);
        Wire.write(0x00);
        Wire.endTransmission();
        return false;
    }

    // Read first touch point (0x814F-0x8155)
    Wire.beginTransmission(_i2cAddress);
    Wire.write(0x81);
    Wire.write(0x4F);
    if (Wire.endTransmission() != 0) {
        _touched = false;
        return false;
    }

    Wire.requestFrom(_i2cAddress, (uint8_t)7);
    if (Wire.available() < 7) {
        _touched = false;
        return false;
    }

    uint8_t trackId = Wire.read();
    (void)trackId;
    // GT911 point record: X low, X high, Y low, Y high, size low, size high.
    uint8_t xl = Wire.read(), xh = Wire.read();
    uint8_t yl = Wire.read(), yh = Wire.read();
    Wire.read(); Wire.read();  // size (unused)
    int16_t gtX = (int16_t)(xl | (xh << 8));
    int16_t gtY = (int16_t)(yl | (yh << 8));
    _touched = true;

#ifdef WIO_TRACKER_L2
    // The L2's GT911 reports the panel's native portrait frame (X 0..239,
    // Y 0..319). Landscape with the USB-C side as mounted: screen X runs
    // against GT911 Y, screen Y runs along GT911 X. This is the same geometry
    // LovyanGFX derives for the stock firmware (panel offset_rotation 1, touch
    // offset_rotation 2). If taps land mirrored through the screen centre,
    // define WIO_L2_TOUCH_ROTATE_180.
#ifdef WIO_L2_TOUCH_ROTATE_180
    _x = gtY;
    _y = (TFT_HEIGHT - 1) - gtX;
#else
    _x = (TFT_WIDTH - 1) - gtY;
    _y = gtX;
#endif
#ifdef WIO_L2_TOUCH_DEBUG
    Serial.printf("[TOUCH] gt=(%d,%d) -> xy=(%d,%d)\n", gtX, gtY, _x, _y);
#endif
#else
    // T-Deck Plus: the touch panel is rotated against the display.
    _y = gtX;
    _x = gtY;
    _y = TFT_HEIGHT - 1 - _y;

    // Remap touchpad coordinates to display bounds
    _x = (_x - TOUCH_X_MIN) * (TFT_WIDTH - 1) / (TOUCH_X_MAX - TOUCH_X_MIN);
    _y = (_y - TOUCH_Y_MIN) * (TFT_HEIGHT - 1) / (TOUCH_Y_MAX - TOUCH_Y_MIN);
#endif

    if (_x < 0) _x = 0;
    if (_x >= TFT_WIDTH) _x = TFT_WIDTH - 1;
    if (_y < 0) _y = 0;
    if (_y >= TFT_HEIGHT) _y = TFT_HEIGHT - 1;

    // Clear buffer status
    Wire.beginTransmission(_i2cAddress);
    Wire.write(0x81);
    Wire.write(0x4E);
    Wire.write(0x00);
    Wire.endTransmission();

    return true;
}
