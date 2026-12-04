#pragma once

#include <Arduino.h>
#include <LovyanGFX.hpp>
#include "config/BoardConfig.h"

#ifdef RETIA_BADGE
// LovyanGFX display configuration for the Retia DEF CON badge.
// Hardware panel is ILI9341 (240x320 portrait), driven landscape as 320x240.
// It shares the SPI bus with LoRa/SD/touch, so every other CS must be parked
// high before a flush (see the radio driver + board init). Backlight is
// hardwired to 3.3 V, so there is no Light_PWM object.
class LGFX_RetiaBadge : public lgfx::LGFX_Device {
    lgfx::Panel_ILI9341 _panel;
    lgfx::Bus_SPI _bus;

public:
    LGFX_RetiaBadge() {
        auto cfg_bus = _bus.config();
        cfg_bus.spi_host = SPI2_HOST;        // ESP32-S3 FSPI
        cfg_bus.spi_mode = 0;
        cfg_bus.freq_write = TFT_SPI_FREQ;   // 27 MHz — reliable on the shared bus
        cfg_bus.freq_read  = 16000000;
        cfg_bus.pin_sclk = SPI_SCK;
        cfg_bus.pin_miso = SPI_MISO;
        cfg_bus.pin_mosi = SPI_MOSI;
        cfg_bus.pin_dc   = TFT_DC;
        _bus.config(cfg_bus);
        _panel.setBus(&_bus);

        auto cfg_panel = _panel.config();
        cfg_panel.pin_cs   = TFT_CS;
        cfg_panel.pin_rst  = TFT_RST;
        cfg_panel.panel_width  = 240;
        cfg_panel.panel_height = 320;
        cfg_panel.offset_x = 0;
        cfg_panel.offset_y = 0;
        cfg_panel.invert = false;            // ILI9341 default; flip on-bench if needed
        cfg_panel.rgb_order = false;
        cfg_panel.memory_width  = 240;
        cfg_panel.memory_height = 320;
        _panel.config(cfg_panel);

        setPanel(&_panel);
    }
};
typedef LGFX_RetiaBadge LGFX_Panel;
#elif defined(WIO_TRACKER_L2)
#include <Wire.h>

// Backlight for the Wio Tracker L2: an LP5814 4-channel LED driver on I2C, not
// a PWM pin. Register sequence follows Meshtastic device-ui's
// LGFX_WIO_TRACKER_L2.h (the stock firmware for this board).
class Light_LP5814 : public lgfx::ILight {
    static constexpr uint8_t REG_DEVICE_CONFIG0 = 0x00;
    static constexpr uint8_t REG_MAX_CURRENT    = 0x01;
    static constexpr uint8_t REG_ENABLE_CONTROL = 0x02;
    static constexpr uint8_t REG_DIM_MODE       = 0x04;
    static constexpr uint8_t REG_ENGINE_MODE    = 0x05;
    static constexpr uint8_t REG_UPDATE         = 0x0F;
    static constexpr uint8_t REG_LED0_DC        = 0x14;
    static constexpr uint8_t REG_LED0_PWM       = 0x18;

public:
    bool init(uint8_t brightness) override {
        bool ok = configure();
        setBrightness(brightness);
        return ok;
    }

    void setBrightness(uint8_t brightness) override {
        // Configure on first use: the chip must be set up before PWM writes
        // take effect, whichever of init()/setBrightness() LovyanGFX calls first.
        if (!_configured && !configure()) return;
        for (uint8_t i = 0; i < 4; i++) writeReg(REG_LED0_PWM + i, brightness);
    }

private:
    bool configure() {
        Wire.beginTransmission((uint8_t)BACKLIGHT_I2C_ADDR);
        if (Wire.endTransmission() != 0) {
            Serial.printf("[DISPLAY] LP5814 backlight driver not found at 0x%02X\n", BACKLIGHT_I2C_ADDR);
            return false;
        }
        bool ok = true;
        ok &= writeReg(REG_DEVICE_CONFIG0, 0x01);   // chip enable
        ok &= writeReg(REG_MAX_CURRENT, 0x01);      // 51 mA range
        ok &= writeReg(REG_ENABLE_CONTROL, 0x00);   // outputs off while configuring
        ok &= writeReg(REG_DIM_MODE, 0x4E);
        ok &= writeReg(REG_ENGINE_MODE, 0xF0);
        for (uint8_t i = 0; i < 4; i++) ok &= writeReg(REG_LED0_DC + i, 200);
        ok &= writeReg(REG_ENABLE_CONTROL, 0x0F);   // all four channels on
        ok &= writeReg(REG_UPDATE, 0x55);           // latch
        delay(5);
        _configured = ok;
        return ok;
    }

    bool writeReg(uint8_t reg, uint8_t value) {
        Wire.beginTransmission((uint8_t)BACKLIGHT_I2C_ADDR);
        Wire.write(reg);
        Wire.write(value);
        return Wire.endTransmission() == 0;
    }
    bool _configured = false;
};

// LovyanGFX display configuration for the Seeed Wio Tracker L2 / L2 Pro.
// NV3031B panel (240x320 native) on a QSPI bus of its own (SPI3), driven
// landscape as 320x240. Reset and the LCD rail are on the I/O expander and are
// sequenced by IOExpander::powerUpBoard() before init(). Touch is read by
// TouchInput over Wire, so no lgfx touch object is attached here.
class LGFX_WioTrackerL2 : public lgfx::LGFX_Device {
    lgfx::Panel_NV3031B _panel;
    lgfx::Bus_SPI _bus;
    Light_LP5814 _light;

public:
    LGFX_WioTrackerL2() {
        auto cfg_bus = _bus.config();
        cfg_bus.spi_host = SPI3_HOST;
        cfg_bus.spi_mode = 3;
        cfg_bus.freq_write = TFT_SPI_FREQ;
        cfg_bus.freq_read  = 16000000;
        cfg_bus.pin_sclk = TFT_QSPI_SCK;
        cfg_bus.pin_io0  = TFT_QSPI_D0;
        cfg_bus.pin_io1  = TFT_QSPI_D1;
        cfg_bus.pin_io2  = TFT_QSPI_D2;
        cfg_bus.pin_io3  = TFT_QSPI_D3;
        _bus.config(cfg_bus);
        _panel.setBus(&_bus);

        auto cfg_panel = _panel.config();
        cfg_panel.pin_cs   = TFT_CS;
        cfg_panel.pin_rst  = -1;             // on the expander
        cfg_panel.pin_busy = -1;
        cfg_panel.panel_width   = 240;
        cfg_panel.panel_height  = 320;
        cfg_panel.memory_width  = 240;
        cfg_panel.memory_height = 320;
        cfg_panel.offset_x = 0;
        cfg_panel.offset_y = 0;
        cfg_panel.offset_rotation = 1;       // rotation 0 = landscape 320x240
        cfg_panel.invert = true;
        cfg_panel.rgb_order = true;
        cfg_panel.dlen_16bit = false;
        cfg_panel.bus_shared = false;
        _panel.config(cfg_panel);

        _panel.setLight(&_light);
        setPanel(&_panel);
    }
};
typedef LGFX_WioTrackerL2 LGFX_Panel;
#else
// LovyanGFX display configuration for T-Deck Plus
// Hardware panel is ST7789V (240x320)
class LGFX_TDeck : public lgfx::LGFX_Device {
    lgfx::Panel_ST7789 _panel;
    lgfx::Bus_SPI _bus;
    lgfx::Light_PWM _light;

public:
    LGFX_TDeck() {
        // SPI bus config
        auto cfg_bus = _bus.config();
        cfg_bus.spi_host = SPI2_HOST;
        cfg_bus.spi_mode = 0;
        cfg_bus.freq_write = 27000000;  // 27MHz — reliable on shared SPI bus
        cfg_bus.freq_read = 16000000;
        cfg_bus.pin_sclk = SPI_SCK;
        cfg_bus.pin_miso = SPI_MISO;
        cfg_bus.pin_mosi = SPI_MOSI;
        cfg_bus.pin_dc = TFT_DC;
        _bus.config(cfg_bus);
        _panel.setBus(&_bus);

        // Panel config — native orientation is 240x320 portrait
        auto cfg_panel = _panel.config();
        cfg_panel.pin_cs = TFT_CS;
        cfg_panel.pin_rst = -1;
        cfg_panel.panel_width = 240;
        cfg_panel.panel_height = 320;
        cfg_panel.offset_x = 0;
        cfg_panel.offset_y = 0;
        cfg_panel.invert = true;
        cfg_panel.rgb_order = false;
        cfg_panel.memory_width = 240;
        cfg_panel.memory_height = 320;
        _panel.config(cfg_panel);

        // Backlight config
        auto cfg_light = _light.config();
        cfg_light.pin_bl = TFT_BL;
        cfg_light.invert = false;
        cfg_light.freq = 12000;
        cfg_light.pwm_channel = 0;
        _light.config(cfg_light);
        _panel.setLight(&_light);

        setPanel(&_panel);
    }
};
typedef LGFX_TDeck LGFX_Panel;
#endif // RETIA_BADGE

class Display {
public:
    bool begin();

    // Initialize LVGL display driver with double-buffered DMA flush
    bool beginLVGL();

    // Backlight
    void setBrightness(uint8_t level);
    void sleep();
    void wakeup();

    LGFX_Panel& gfx() { return _gfx; }

private:
    LGFX_Panel _gfx;
};
