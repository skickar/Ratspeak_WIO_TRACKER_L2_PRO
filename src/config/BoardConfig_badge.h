#pragma once

// =============================================================================
// rsDeck — Retia DEF CON Badge (2024) Pin Definitions
// ESP32-S3-WROOM-1, 8 MB flash, 2 MB quad PSRAM, native USB.
// Selected via -DRETIA_BADGE (see BoardConfig.h).
//
// Source of truth: DefconBadge2026/docs/pinout.md. Read the "hardware quirks"
// section before touching the SPI bus:
//   * ONE shared SPI bus (SCK13/MOSI11/MISO12) serves TFT, LoRa, SD, touch.
//     Every non-active CS must be driven HIGH or the bus corrupts.
//   * Touch (XPT2046) and the display-module SD slot have their data lines
//     CROSSED — hardware SPI can't reach them (bit-bang only). Use the
//     dedicated micro-SD slot (CS 10), which is wired correctly.
//   * Display backlight is hardwired to 3.3 V — not software-controllable.
//   * LoRa is an RFM95W (SX127x). DIO1/BUSY are NOT routed — RF95 driver only.
//   * No battery voltage sense.
// =============================================================================

// --- Power Control ---
// The badge has no peripheral power-enable rail; everything is always on.
// (GPIO10 on this board is the SD chip-select, NOT a power pin.)
#define BOARD_POWER_PIN     -1

// --- RFM95W / SX127x LoRa Radio (shared SPI bus) ---
#define LORA_CS             48
#define LORA_IRQ            21   // DIO0 (RxDone/TxDone) — SX127x has no DIO1/BUSY here
#define LORA_RST            38
#define LORA_BUSY           -1   // Not routed (SX127x)
#define LORA_RXEN           -1
#define LORA_TXEN           -1

// --- SX127x Radio Configuration ---
// RFM95W has no TCXO and no DIO2 RF switch; it drives PA_BOOST directly.
#define LORA_HAS_TCXO           false
#define LORA_DIO2_AS_RF_SWITCH  false
#define LORA_TCXO_VOLTAGE       0x00
#define LORA_USE_DCDC_REGULATOR false
#define LORA_OCP_TUNED          0x00
// Operator "house channel" — matches the fleet's RNodes so the badge
// interoperates out of the box (SIGINT.md / [[Nickles]] RNodeInterface).
#define LORA_DEFAULT_FREQ       914875000
#define LORA_DEFAULT_BW         125000
#define LORA_DEFAULT_SF         7
#define LORA_DEFAULT_CR         8
#define LORA_DEFAULT_TX_POWER   17       // homebrew RNode model caps at 17 dBm
#define LORA_DEFAULT_PREAMBLE   18

// --- Shared SPI Bus (display + LoRa + SD + touch) ---
#define SPI_SCK             13
#define SPI_MISO            12
#define SPI_MOSI            11

// --- Display (ILI9341 via LovyanGFX) ---
#define TFT_CS              47
#define TFT_DC              40
#define TFT_RST             41
#define TFT_BL              -1   // Backlight hardwired to 3.3 V (always on)
#define TFT_WIDTH           320  // Landscape (native panel is 240x320 portrait)
#define TFT_HEIGHT          240
#define TFT_SPI_FREQ        27000000  // 27 MHz — reliable on the shared bus

// --- Buttons (active-low, external 10k pull-ups) ---
// D-pad + A/B map onto rsDeck's "trackball" HAL (see Trackball/InputManager).
#define BADGE_BTN_LEFT       3
#define BADGE_BTN_UP         4
#define BADGE_BTN_DOWN       5
#define BADGE_BTN_RIGHT      6
#define BADGE_BTN_B          7   // Back / ESC
#define BADGE_BTN_A          8   // Select / click
#define BADGE_BTN_BOOT       0   // Also the ROM download strap

// --- Trackball HAL mapping (d-pad) ---
#define TBALL_UP            BADGE_BTN_UP
#define TBALL_DOWN          BADGE_BTN_DOWN
#define TBALL_LEFT          BADGE_BTN_LEFT
#define TBALL_RIGHT         BADGE_BTN_RIGHT
#define TBALL_CLICK         BADGE_BTN_A

// --- Piezo Buzzer / NeoPixels ---
#define BADGE_BUZZER_PIN     9   // Square wave ~4 kHz is loudest (piezo resonance)
#define BADGE_NEOPIXEL_PIN  17   // 10x WS2812B-2020 (right ear then left ear)
#define BADGE_NEOPIXEL_COUNT 10

// --- I2C Bus (SAO / QWIIC accessory headers) ---
#define I2C_SDA             35
#define I2C_SCL             36

// --- Keyboard: NOT PRESENT on the badge (HAS_KEYBOARD=false). ---
// Placeholders so the (unused) Keyboard HAL still compiles.
#define KB_I2C_ADDR         0x55
#define KB_INT              -1

// --- Touch: XPT2046 resistive, crossed SPI (HAS_TOUCH=false, deferred). ---
// Placeholders so the (unused) GT911 TouchInput HAL still compiles.
#define TOUCH_INT           42   // XPT2046 PENIRQ (active low)
#define TOUCH_CS            14
#define TOUCH_I2C_ADDR_1    0x5D
#define TOUCH_I2C_ADDR_2    0x14

// --- SD Card (dedicated slot, shared SPI bus) ---
#define SD_CS               10
// Other CS lines on the shared bus that MUST be parked high before any transfer.
#define MODULE_SD_CS        39   // Display-module SD (crossed lines, unusable)
#define ACCESSORY_SPI_CS    37   // J3 unpopulated header

// --- GPS: NOT PRESENT (HAS_GPS=false). Placeholders for the unused HAL. ---
#define GPS_TX              43
#define GPS_RX              44
#define GPS_BAUD            38400

// --- Battery ADC: no sense circuit on the badge (GPIO4 is the UP button). ---
#define BAT_ADC_PIN         -1

// --- Audio: piezo buzzer, NOT the T-Deck ES7210 I2S codec (HAS_AUDIO=false). ---
// Placeholders so the (unused) I2S AudioNotify HAL still compiles.
#define I2S_WS              -1
#define I2S_DOUT            -1
#define I2S_BCK             -1
#define I2S_DIN             -1
#define I2S_SCK             -1
#define I2S_MCLK            -1

// --- Hardware Constants ---
#define MAX_PACKET_SIZE     255
#define SPI_FREQUENCY       8000000   // 8 MHz SPI clock for SX127x
