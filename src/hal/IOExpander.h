#pragma once

// PCA9555 / TCA9535 16-bit I2C expander on the Seeed Wio Tracker L2. It gates
// the board's rails and resets (LCD, touch, GNSS, SD, speaker amp) and carries
// the WAKE button, so it has to be brought up before anything else.
// Only built for -DWIO_TRACKER_L2. Call from the loop task only (uses Wire).

#ifdef WIO_TRACKER_L2

#include <Arduino.h>

namespace IOExpander {

// Probe the chip and read back its output and direction registers. The chip
// stays powered across an ESP32 reset, so its state is read, not assumed.
bool begin();
bool ok();

// Drive `bit` as an output at `level`. Returns false if the bus write failed.
bool write(uint8_t bit, bool level);
bool setInput(uint8_t bit);
// Read all 16 input bits. Reading also releases the INT line.
bool readInputs(uint16_t& bits);

// Rails on, then the LCD and touch reset sequences. Wire must be started.
bool powerUpBoard();
// Block until the LCD has had its post-reset settling time.
void waitLcdReady();

void gnssPower(bool on);
void speakerAmp(bool on);
bool wakeButtonPressed();

}  // namespace IOExpander

#endif  // WIO_TRACKER_L2
