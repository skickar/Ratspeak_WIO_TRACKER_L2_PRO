// Audio output for T-Deck Plus via I2S speaker amplifier
#include "AudioNotify.h"
#include "config/BoardConfig.h"
#include <driver/i2s.h>
#include <math.h>

#define AUDIO_SAMPLE_RATE  16000
#define I2S_PORT           I2S_NUM_0

#ifdef RETIA_BADGE
// =============================================================================
// Retia badge: piezo buzzer on GPIO9 ("MIDI SPEAKER"). The piezo is loudest
// near its ~4 kHz resonance, so notification chimes are pitched into 3-5 kHz.
// Square-wave tones via the Arduino tone()/noTone() (LEDC-backed) API.
// =============================================================================
void AudioNotify::begin() {
    pinMode(BADGE_BUZZER_PIN, OUTPUT);
    digitalWrite(BADGE_BUZZER_PIN, LOW);
    _i2sReady = true;   // reused as "buzzer ready"
    Serial.println("[AUDIO] Piezo buzzer (badge) ready on GPIO9");
}

void AudioNotify::end() {
    noTone(BADGE_BUZZER_PIN);
    _i2sReady = false;
}

void AudioNotify::writeTone(uint16_t freq, uint16_t durationMs) {
    if (!_enabled) return;
    if (freq == 0) { writeSilence(durationMs); return; }
    tone(BADGE_BUZZER_PIN, freq);
    delay(durationMs);
    noTone(BADGE_BUZZER_PIN);
}

void AudioNotify::writeSilence(uint16_t durationMs) {
    noTone(BADGE_BUZZER_PIN);
    if (durationMs) delay(durationMs);
}

void AudioNotify::playBoot() {                 // rising 3-note startup chime
    if (!_enabled) return;
    writeTone(3200, 70); writeSilence(20);
    writeTone(4000, 70); writeSilence(20);
    writeTone(4600, 110);
}

void AudioNotify::playMessage() {              // two bright chirps — new message
    if (!_enabled) return;
    writeTone(3800, 45); writeSilence(35); writeTone(4300, 60);
}

void AudioNotify::playAnnounce() {             // quick ascending blip — announced
    if (!_enabled) return;
    writeTone(4000, 35); writeSilence(25); writeTone(4500, 45);
}

void AudioNotify::playError() {                // descending buzzes — error
    if (!_enabled) return;
    writeTone(2600, 90); writeSilence(45);
    writeTone(2000, 90); writeSilence(45);
    writeTone(1500, 130);
}

void AudioNotify::requestMessage() { if (_enabled) _messagePending = true; }

void AudioNotify::loop() {
    if (!_messagePending) return;
    _messagePending = false;
    playMessage();
}

#else

#ifdef WIO_TRACKER_L2
// =============================================================================
// Wio Tracker L2: the I2S data goes to an ES8311 mono codec (I2C 0x18) feeding
// a speaker amplifier whose enable is on the I/O expander. The codec is an I2S
// slave clocked from the ESP32's MCLK pin (256 x 16 kHz = 4.096 MHz).
// Register sequence and divider values follow Espressif's esp-bsp es8311
// component (Apache-2.0), reduced to this one clock/format configuration.
// =============================================================================
#include <Wire.h>
#include "hal/IOExpander.h"

static bool es8311Write(uint8_t reg, uint8_t value) {
    Wire.beginTransmission((uint8_t)AUDIO_CODEC_I2C_ADDR);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

static bool es8311Read(uint8_t reg, uint8_t& value) {
    Wire.beginTransmission((uint8_t)AUDIO_CODEC_I2C_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)AUDIO_CODEC_I2C_ADDR, (uint8_t)1) != 1) return false;
    value = Wire.read();
    return true;
}

static bool es8311Init() {
    bool ok = true;
    uint8_t v = 0;

    // Reset, then power on
    ok &= es8311Write(0x00, 0x1F);
    delay(20);
    ok &= es8311Write(0x00, 0x00);
    ok &= es8311Write(0x00, 0x80);

    // Clocks: all on, MCLK from the MCLK pin, SCLK not inverted
    ok &= es8311Write(0x01, 0x3F);
    ok &= es8311Read(0x06, v);
    ok &= es8311Write(0x06, v & ~0x20);

    // Dividers for MCLK 4.096 MHz at 16 kHz (table row {4096000, 16000}):
    // pre-divider 1, multiplier x1, ADC/DAC divider 1, OSR 0x10, LRCK divider
    // 0x00FF, BCLK divider 4
    ok &= es8311Read(0x02, v);
    ok &= es8311Write(0x02, v & 0x07);
    ok &= es8311Write(0x03, 0x10);
    ok &= es8311Write(0x04, 0x10);
    ok &= es8311Write(0x05, 0x00);
    ok &= es8311Read(0x06, v);
    ok &= es8311Write(0x06, (v & 0xE0) | 0x03);
    ok &= es8311Read(0x07, v);
    ok &= es8311Write(0x07, v & 0xC0);
    ok &= es8311Write(0x08, 0xFF);

    // Format: I2S slave, 16-bit in and out
    ok &= es8311Read(0x00, v);
    ok &= es8311Write(0x00, v & 0xBF);
    ok &= es8311Write(0x09, 0x0C);
    ok &= es8311Write(0x0A, 0x0C);

    // Analog power-up, DAC on, output drive enabled, equalizers bypassed
    ok &= es8311Write(0x0D, 0x01);
    ok &= es8311Write(0x0E, 0x02);
    ok &= es8311Write(0x12, 0x00);
    ok &= es8311Write(0x13, 0x10);
    ok &= es8311Write(0x1C, 0x6A);
    ok &= es8311Write(0x37, 0x08);

    // DAC volume 0xBF = 0 dB; loudness is set by the sample amplitude (_volume)
    ok &= es8311Write(0x32, 0xBF);
    return ok;
}

// The speaker amp is only powered while there is something to play.
static bool s_ampOn = false;
static unsigned long s_ampLastUseMs = 0;
static constexpr unsigned long AMP_SETTLE_MS = 250;   // as the stock firmware waits
static constexpr unsigned long AMP_IDLE_OFF_MS = 2000;

static void ampWake() {
    if (!s_ampOn) {
        IOExpander::speakerAmp(true);
        s_ampOn = true;
        delay(AMP_SETTLE_MS);
    }
    s_ampLastUseMs = millis();
}

static void ampIdle() {
    if (s_ampOn && millis() - s_ampLastUseMs > AMP_IDLE_OFF_MS) {
        IOExpander::speakerAmp(false);
        s_ampOn = false;
    }
}
#else
static inline void ampWake() {}
static inline void ampIdle() {}
#endif  // WIO_TRACKER_L2

void AudioNotify::begin() {
    i2s_config_t i2s_config = {};
    i2s_config.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
    i2s_config.sample_rate = AUDIO_SAMPLE_RATE;
    i2s_config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    i2s_config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    i2s_config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    i2s_config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    i2s_config.dma_buf_count = 4;
    i2s_config.dma_buf_len = 256;
    i2s_config.use_apll = false;
    i2s_config.tx_desc_auto_clear = true;

    i2s_pin_config_t pin_config = {};
    pin_config.mck_io_num = I2S_MCLK;
    pin_config.bck_io_num = I2S_BCK;
    pin_config.ws_io_num = I2S_WS;
    pin_config.data_out_num = I2S_DOUT;
    pin_config.data_in_num = I2S_PIN_NO_CHANGE;

    esp_err_t err = i2s_driver_install(I2S_PORT, &i2s_config, 0, NULL);
    if (err != ESP_OK) {
        Serial.printf("[AUDIO] I2S install failed: %d\n", err);
        return;
    }

    err = i2s_set_pin(I2S_PORT, &pin_config);
    if (err != ESP_OK) {
        Serial.printf("[AUDIO] I2S pin config failed: %d\n", err);
        i2s_driver_uninstall(I2S_PORT);
        return;
    }

    i2s_zero_dma_buffer(I2S_PORT);
#ifdef WIO_TRACKER_L2
    // MCLK is running now, so the codec can be configured.
    if (!es8311Init()) {
        Serial.println("[AUDIO] ES8311 codec init failed");
        i2s_driver_uninstall(I2S_PORT);
        return;
    }
    Serial.println("[AUDIO] ES8311 codec configured");
#endif
    _i2sReady = true;
    Serial.println("[AUDIO] I2S initialized");
}

void AudioNotify::end() {
    if (_i2sReady) {
        i2s_driver_uninstall(I2S_PORT);
        _i2sReady = false;
    }
}

void AudioNotify::writeTone(uint16_t freq, uint16_t durationMs) {
    if (!_enabled || !_i2sReady) return;
    ampWake();

    int numSamples = (AUDIO_SAMPLE_RATE * durationMs) / 1000;
    int16_t* buf = (int16_t*)ps_malloc(numSamples * sizeof(int16_t));
    if (!buf) buf = (int16_t*)malloc(numSamples * sizeof(int16_t));
    if (!buf) return;

    float vol = (_volume / 100.0f) * 16000.0f;
    int fadeN = AUDIO_SAMPLE_RATE / 100; // 10ms fade

    for (int i = 0; i < numSamples; i++) {
        float t = (float)i / AUDIO_SAMPLE_RATE;
        // Fundamental + 2nd/3rd harmonics for warmth
        float s = sinf(2.0f * M_PI * freq * t) * 0.70f
                + sinf(2.0f * M_PI * freq * 2.0f * t) * 0.20f
                + sinf(2.0f * M_PI * freq * 3.0f * t) * 0.10f;
        // Fade envelope
        float env = 1.0f;
        if (i < fadeN) env = (float)i / fadeN;
        if (i > numSamples - fadeN) env = (float)(numSamples - i) / fadeN;
        buf[i] = (int16_t)(s * env * vol);
    }

    size_t written = 0;
    i2s_write(I2S_PORT, buf, numSamples * sizeof(int16_t), &written, pdMS_TO_TICKS(200));
    free(buf);
}

void AudioNotify::writeSilence(uint16_t durationMs) {
    if (!_i2sReady) return;
    int numSamples = (AUDIO_SAMPLE_RATE * durationMs) / 1000;
    size_t bufSize = numSamples * sizeof(int16_t);
    int16_t* buf = (int16_t*)ps_malloc(bufSize);
    if (!buf) buf = (int16_t*)malloc(bufSize);
    if (!buf) return;
    memset(buf, 0, bufSize);
    size_t written = 0;
    i2s_write(I2S_PORT, buf, numSamples * sizeof(int16_t), &written, pdMS_TO_TICKS(200));
    free(buf);
}

void AudioNotify::playMessage() {
    if (!_enabled || !_i2sReady) return;
    ampWake();

    const int sr = AUDIO_SAMPLE_RATE;
    const int toneMs = 34;
    const int gapMs = 28;
    const int tailMs = 16;
    const int totalMs = toneMs + gapMs + toneMs + tailMs;
    const int totalSamples = sr * totalMs / 1000;

    int16_t* buf = (int16_t*)ps_malloc(totalSamples * sizeof(int16_t));
    if (!buf) buf = (int16_t*)malloc(totalSamples * sizeof(int16_t));
    if (!buf) return;
    memset(buf, 0, totalSamples * sizeof(int16_t));

    float vol = (_volume / 100.0f) * 12000.0f;
    int pos = 0;

    auto addTone = [&](float freq, int ms) {
        int n = sr * ms / 1000;
        int fadeN = sr * 5 / 1000;
        if (fadeN < 1) fadeN = 1;
        for (int i = 0; i < n && (pos + i) < totalSamples; i++) {
            float t = (float)i / sr;
            float s = sinf(2.0f * M_PI * freq * t) * 0.80f
                    + sinf(2.0f * M_PI * freq * 2.0f * t) * 0.15f
                    + sinf(2.0f * M_PI * freq * 3.0f * t) * 0.05f;
            float env = 1.0f;
            if (i < fadeN) env = (float)i / fadeN;
            if (i > n - fadeN) env = (float)(n - i) / fadeN;
            buf[pos + i] = (int16_t)(s * env * vol);
        }
        pos += n;
    };

    addTone(1000.0f, toneMs);
    pos += sr * gapMs / 1000;
    addTone(1000.0f, toneMs);
    pos += sr * tailMs / 1000;

    size_t written = 0;
    i2s_write(I2S_PORT, buf, totalSamples * sizeof(int16_t), &written, pdMS_TO_TICKS(150));
    free(buf);
}

void AudioNotify::requestMessage() {
    if (!_enabled) return;
    _messagePending = true;
}

void AudioNotify::loop() {
    ampIdle();
    if (!_messagePending) return;
    _messagePending = false;
    playMessage();
}

void AudioNotify::playAnnounce() {
    if (!_enabled) return;
    writeTone(800, 30);
    writeSilence(20);
}

void AudioNotify::playError() {
    if (!_enabled) return;
    for (int i = 0; i < 3; i++) {
        writeTone(400, 100);
        if (i < 2) writeSilence(50);
    }
    writeSilence(30);
}

void AudioNotify::playBoot() {
    if (!_enabled || !_i2sReady) return;
    ampWake();

    // === RSDECK BOOT SEQUENCE ===
    // Sci-fi computer startup: sweep -> digital arpeggio -> confirmation
    // Total ~550ms

    const int sr = AUDIO_SAMPLE_RATE;
    const int totalMs = 560;
    const int totalSamples = sr * totalMs / 1000;

    int16_t* buf = (int16_t*)ps_malloc(totalSamples * sizeof(int16_t));
    if (!buf) {
        buf = (int16_t*)malloc(totalSamples * sizeof(int16_t));
        if (!buf) return;
    }
    memset(buf, 0, totalSamples * sizeof(int16_t));

    float vol = (_volume / 100.0f) * 16000.0f;
    int pos = 0;

    // Helper: add a tone with harmonics at current position
    auto addTone = [&](float freq, int ms) {
        int n = sr * ms / 1000;
        int fadeN = sr * 8 / 1000; // 8ms fade
        for (int i = 0; i < n && (pos + i) < totalSamples; i++) {
            float t = (float)i / sr;
            float s = sinf(2.0f * M_PI * freq * t) * 0.65f
                    + sinf(2.0f * M_PI * freq * 2.0f * t) * 0.22f
                    + sinf(2.0f * M_PI * freq * 3.0f * t) * 0.13f;
            float env = 1.0f;
            if (i < fadeN) env = (float)i / fadeN;
            if (i > n - fadeN) env = (float)(n - i) / fadeN;
            buf[pos + i] = (int16_t)(s * env * vol);
        }
        pos += n;
    };

    // Helper: frequency sweep with harmonics
    auto addSweep = [&](float startF, float endF, int ms) {
        int n = sr * ms / 1000;
        int fadeN = sr * 8 / 1000;
        float phase = 0;
        for (int i = 0; i < n && (pos + i) < totalSamples; i++) {
            float t = (float)i / n; // 0..1 progress
            float freq = startF + (endF - startF) * t * t; // quadratic sweep (accelerating)
            phase += 2.0f * M_PI * freq / sr;
            float s = sinf(phase) * 0.65f
                    + sinf(phase * 2.0f) * 0.22f
                    + sinf(phase * 3.0f) * 0.08f;
            float env = 1.0f;
            if (i < fadeN) env = (float)i / fadeN;
            if (i > n - fadeN) env = (float)(n - i) / fadeN;
            buf[pos + i] = (int16_t)(s * env * vol);
        }
        pos += n;
    };

    auto addSilence = [&](int ms) {
        pos += sr * ms / 1000;
    };

    // Phase 1: Rising power sweep 300->1200Hz (160ms) — "systems powering up"
    addSweep(300, 1200, 160);
    addSilence(25);

    // Phase 2: Three quick ascending staccato notes — E5, G#5, B5
    // (E major triad in 2nd inversion — bright, triumphant, slightly edgy)
    addTone(659,  45);   // E5
    addSilence(12);
    addTone(831,  45);   // G#5
    addSilence(12);
    addTone(988,  45);   // B5
    addSilence(25);

    // Phase 3: Descending glitch sweep 2400->1600Hz (60ms) — "digital handshake"
    addSweep(2400, 1600, 60);
    addSilence(20);

    // Phase 4: Final confirmation — E6 (1319Hz), 100ms with clean decay — "online"
    addTone(1319, 100);

    // Write entire sequence at once for seamless playback
    size_t written = 0;
    i2s_write(I2S_PORT, buf, pos * sizeof(int16_t), &written, pdMS_TO_TICKS(200));

    // Flush with silence
    memset(buf, 0, 512 * sizeof(int16_t));
    i2s_write(I2S_PORT, buf, 512 * sizeof(int16_t), &written, pdMS_TO_TICKS(200));

    free(buf);
}

#endif // RETIA_BADGE
