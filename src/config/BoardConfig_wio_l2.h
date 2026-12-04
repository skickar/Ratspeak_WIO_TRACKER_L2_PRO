#pragma once

// =============================================================================
// rsDeck — Seeed Studio Wio Tracker L2 / L2 Pro Pin Definitions
// Wio-S3 module: ESP32-S3, 16 MB flash, 8 MB octal PSRAM, SX1262, native USB.
// Selected via -DWIO_TRACKER_L2 (see BoardConfig.h).
//
// Sources (read, not measured): the Meshtastic variant
// variants/esp32s3/seeed_wio_tracker_L2 + device-ui LGFX_WIO_TRACKER_L2.h, and
// the Seeed wiki pin table. Where the two disagree on expander bits, the
// Meshtastic variant wins because it is the firmware that ships on the device.
//
// How this board differs from the T-Deck Plus and the Retia badge:
//   * NO shared SPI bus. LoRa has its own SPI (SCK4/MISO5/MOSI6), the display
//     is QSPI on SPI3, and the SD card is 1-bit SDMMC.
//   * Most rails and resets hang off a PCA9555 I2C expander (0x21): LCD power
//     and reset, touch reset, GNSS power and reset, SD power, speaker amp,
//     battery-sense enable. Nothing on the screen works until it is set up
//     (see hal/IOExpander).
//   * The backlight is an LP5814 I2C LED driver (0x2C), not a PWM pin.
//   * Battery voltage comes from an ADS1115 I2C ADC (0x48), not an ESP32 ADC.
//   * Input is the GT911 touchscreen plus two buttons: USER (GPIO0, also the
//     ROM download strap) and WAKE (expander P0). No keyboard, no trackball.
// =============================================================================

// --- Power Control ---
// No single power-enable GPIO: rails are on the expander (Power::enablePeripherals).
#define BOARD_POWER_PIN     -1

// --- I2C bus 0: expander, touch, backlight driver, battery ADC, audio codec ---
#define I2C_SDA             47
#define I2C_SCL             48
// 100 kHz, as the stock firmware pins it: five devices share these pull-ups.
#define I2C_FREQ            100000

// --- PCA9555 / TCA9535 I/O expander ---
#define EXPANDER_I2C_ADDR   0x21
#define EXPANDER_INT        45   // Active low, cleared by reading the input port
// Expander bit numbers (P00..P07 = 0..7, P10..P17 = 8..15)
#define EXP_BTN_WAKE         0   // in:  WAKE button, active low
#define EXP_I2C_INT          1   // in
#define EXP_SD_DETECT        2   // in
#define EXP_TP_INT           3   // out: held low (selects GT911 address 0x5D)
#define EXP_LCD_CS           4   // out: parked high (panel CS is GPIO46)
#define EXP_LCD_PWR_EN       5   // out: LCD rail
#define EXP_LCD_RST          6   // out: LCD reset, active low
#define EXP_GROVE_PWR_EN     7   // out: Grove connector rail
#define EXP_TP_RST           8   // out: touch reset, active low
#define EXP_GNSS_RST         9   // out: GNSS reset, active HIGH
#define EXP_LED_USER        10   // out
#define EXP_OTG_EN          11   // out
#define EXP_PA_PWR_EN       12   // out: speaker amplifier
#define EXP_GNSS_PWR_EN     13   // out: GNSS rail
#define EXP_SD_PWR_EN       14   // out: SD card rail
#define EXP_BAT_ADC_EN      15   // out: battery divider enable

// --- SX1262 LoRa Radio (dedicated SPI bus) ---
#define LORA_CS             21
#define LORA_IRQ             9   // DIO1
#define LORA_RST             7
#define LORA_BUSY            8
#define LORA_RXEN           -1   // RF switch is driven by DIO2
#define LORA_TXEN           -1

// --- SX1262 Radio Configuration ---
#define LORA_HAS_TCXO           true
#define LORA_DIO2_AS_RF_SWITCH  true
#define LORA_TCXO_VOLTAGE       0x06   // 3.0 V, as the Meshtastic variant sets it
#define LORA_USE_DCDC_REGULATOR true
#define LORA_OCP_TUNED          0x38   // 140 mA
// Operator "house channel", the same defaults as the Retia badge build, so an
// L2 talks to the badges and the fleet RNodes out of the box. Changeable in Setup.
#define LORA_DEFAULT_FREQ       914875000
#define LORA_DEFAULT_BW         125000
#define LORA_DEFAULT_SF         7
#define LORA_DEFAULT_CR         8
#define LORA_DEFAULT_TX_POWER   17
#define LORA_DEFAULT_PREAMBLE   18

// --- LoRa SPI bus (named "shared" in main.cpp; on this board LoRa is alone on it) ---
#define SPI_SCK              4
#define SPI_MISO             5
#define SPI_MOSI             6

// --- Display (NV3031B, 240x320 native, QSPI on SPI3, via LovyanGFX) ---
#define TFT_QSPI_SCK        42
#define TFT_QSPI_D0         41
#define TFT_QSPI_D1         40
#define TFT_QSPI_D2         39
#define TFT_QSPI_D3         38
#define TFT_CS              46
#define TFT_DC              -1   // QSPI panel: no D/C line
#define TFT_BL              -1   // Backlight is the LP5814 below
#define TFT_WIDTH           320  // Landscape
#define TFT_HEIGHT          240
#define TFT_SPI_FREQ        75000000

// --- Backlight (LP5814 4-channel LED driver) ---
#define BACKLIGHT_I2C_ADDR  0x2C

// --- Touchscreen (GT911 capacitive; reset and INT are on the expander) ---
#define TOUCH_INT           -1
#define TOUCH_I2C_ADDR_1    0x5D
#define TOUCH_I2C_ADDR_2    0x14

// --- Buttons ---
#define BTN_USER             0   // USER / BOOT, active low. Back; hold = long-press

// --- Keyboard / trackball: NOT PRESENT. Placeholders for the unused HALs. ---
#define KB_I2C_ADDR         0x55
#define KB_INT              -1
#define TBALL_UP            -1
#define TBALL_DOWN          -1
#define TBALL_LEFT          -1
#define TBALL_RIGHT         -1
#define TBALL_CLICK         -1

// --- SD Card (1-bit SDMMC, not SPI) ---
#define SD_CS               -1
#define SD_MMC_CLK           2
#define SD_MMC_CMD           3
#define SD_MMC_D0            1

// --- GNSS (Quectel L76K UART, 9600 baud) ---
#define GPS_TX              17   // ESP TX -> GNSS RX
#define GPS_RX              18   // GNSS TX -> ESP RX
#define GPS_BAUD            9600

// --- Battery (ADS1115 channel 0 behind a 1:2 divider) ---
#define BAT_ADC_PIN         -1
#define BAT_ADC_I2C_ADDR    0x48
#define BAT_ADC_MULTIPLIER  2.0f

// --- Audio (ES8311 codec + speaker amplifier, I2S) ---
#define AUDIO_CODEC_I2C_ADDR 0x18
#define I2S_MCLK            10
#define I2S_BCK             11
#define I2S_WS              12
#define I2S_DOUT            16   // ESP -> codec
#define I2S_DIN             15   // codec -> ESP (unused)
#define I2S_SCK             -1

// --- Mesh LED ---
#define LED_MESH            43

// --- Hardware Constants ---
#define MAX_PACKET_SIZE     255
#define SPI_FREQUENCY       8000000   // 8 MHz SPI clock for SX1262
