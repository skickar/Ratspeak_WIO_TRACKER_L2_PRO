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
