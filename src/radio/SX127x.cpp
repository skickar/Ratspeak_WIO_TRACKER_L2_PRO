// =============================================================================
// SX127x (RFM95W / SX1276) LoRa driver for the Retia DEF CON badge.
// Register logic ported from the bench-proven RNode badge driver
// (RetiaLLC/RNode_Firmware sx127x.cpp, MIT). API/behaviour matches rsDeck's
// SX1262 driver so the Reticulum stack is unchanged. See SX127x.h.
// =============================================================================

#include "SX127x.h"

// --- SX1276 register map ---
#define REG_FIFO_7X                   0x00
#define REG_OP_MODE_7X                0x01
#define REG_FRF_MSB_7X                0x06
#define REG_FRF_MID_7X                0x07
#define REG_FRF_LSB_7X                0x08
#define REG_PA_CONFIG_7X              0x09
#define REG_OCP_7X                    0x0b
#define REG_LNA_7X                    0x0c
#define REG_FIFO_ADDR_PTR_7X          0x0d
#define REG_FIFO_TX_BASE_ADDR_7X      0x0e
#define REG_FIFO_RX_BASE_ADDR_7X      0x0f
#define REG_FIFO_RX_CURRENT_ADDR_7X   0x10
#define REG_IRQ_FLAGS_7X              0x12
#define REG_RX_NB_BYTES_7X            0x13
#define REG_MODEM_STAT_7X             0x18
#define REG_PKT_SNR_VALUE_7X          0x19
#define REG_PKT_RSSI_VALUE_7X         0x1a
#define REG_RSSI_VALUE_7X             0x1b
#define REG_MODEM_CONFIG_1_7X         0x1d
#define REG_MODEM_CONFIG_2_7X         0x1e
#define REG_PREAMBLE_MSB_7X           0x20
#define REG_PREAMBLE_LSB_7X           0x21
#define REG_PAYLOAD_LENGTH_7X         0x22
#define REG_MODEM_CONFIG_3_7X         0x26
#define REG_RSSI_WIDEBAND_7X          0x2c
#define REG_DETECTION_OPTIMIZE_7X     0x31
#define REG_INVERTIQ_7X               0x33
#define REG_HIGH_BW_OPTIMIZE_1_7X     0x36
#define REG_DETECTION_THRESHOLD_7X    0x37
#define REG_SYNC_WORD_7X              0x39
#define REG_INVERTIQ2_7X              0x3b
#define REG_HIGH_BW_OPTIMIZE_2_7X     0x3a
#define REG_DIO_MAPPING_1_7X          0x40
#define REG_VERSION_7X                0x42
#define REG_PA_DAC_7X                 0x4d

// --- Modes (OR with MODE_LONG_RANGE for LoRa) ---
#define MODE_LONG_RANGE_MODE_7X       0x80
#define MODE_SLEEP_7X                 0x00
#define MODE_STDBY_7X                 0x01
#define MODE_TX_7X                    0x03
#define MODE_RX_CONTINUOUS_7X         0x05

#define PA_BOOST_7X                   0x80

#define IRQ_TX_DONE_MASK_7X           0x08
#define IRQ_RX_DONE_MASK_7X           0x40
#define IRQ_PAYLOAD_CRC_ERROR_MASK_7X 0x20

#define SYNC_WORD_7X                  0x12   // RNode/Reticulum private sync word
#define RSSI_OFFSET_7X                157

SX127x* SX127x::_instance = nullptr;

SX127x::SX127x(SPIClass* spi, int ss, int sclk, int mosi, int miso,
               int reset, int irq, int busy, int rxen,
               bool /*tcxo*/, bool /*dio2_as_rf_switch*/)
    : _spiSettings(SPI_FREQUENCY, MSBFIRST, SPI_MODE0),
      _spiModem(spi), _ss(ss), _sclk(sclk), _mosi(mosi), _miso(miso),
      _reset(reset), _irq(irq), _busy(busy), _rxen(rxen)
{
    _instance = this;
    memset(_packet, 0, sizeof(_packet));
}

// --- Low-level SPI (CS asserted inside the transaction so the shared-bus mutex
//     covers the whole exchange — same ordering as the SX1262 driver). ---
uint8_t IRAM_ATTR SX127x::singleTransfer(uint8_t address, uint8_t value) {
    _spiModem->beginTransaction(_spiSettings);
    digitalWrite(_ss, LOW);
    _spiModem->transfer(address);
    uint8_t response = _spiModem->transfer(value);
    digitalWrite(_ss, HIGH);
    _spiModem->endTransaction();
    return response;
}

uint8_t SX127x::readRegister(uint16_t address) {
    return singleTransfer((uint8_t)(address & 0x7f), 0x00);
}

void SX127x::writeRegister(uint8_t address, uint8_t value) {
    singleTransfer(address | 0x80, value);
}

void SX127x::reset() {
    if (_reset != -1) {
        pinMode(_reset, OUTPUT);
        digitalWrite(_reset, LOW);
        delay(10);
        digitalWrite(_reset, HIGH);
        delay(10);
    }
}

bool SX127x::preInit() {
    pinMode(_ss, OUTPUT);
    digitalWrite(_ss, HIGH);
    // The shared SPI bus is initialized by main.cpp (sharedSPI.begin) — do NOT
    // re-begin here or it would fight the display's LovyanGFX bus setup.

    uint8_t version = 0;
    long start = millis();
    while (((millis() - start) < 500) && (millis() >= start)) {
        version = readRegister(REG_VERSION_7X);
        if (version == 0x12) break;
        delay(100);
    }
    if (version != 0x12) {
        Serial.printf("[SX127x] preInit FAILED: version=0x%02X (expected 0x12)\n", version);
        return false;
    }
    Serial.println("[SX127x] preInit OK: SX1276 detected (0x12)");
    _preinitDone = true;
    return true;
}

bool SX127x::begin(uint32_t frequency) {
    reset();
    if (_busy != -1) pinMode(_busy, INPUT);
    if (!_preinitDone) {
        if (!preInit()) return false;
    }

    sleep();                       // LoRa+sleep: required before touching config
    _frequency = frequency;
    setFrequency(frequency);

    writeRegister(REG_FIFO_TX_BASE_ADDR_7X, 0);
    writeRegister(REG_FIFO_RX_BASE_ADDR_7X, 0);
    writeRegister(REG_LNA_7X, readRegister(REG_LNA_7X) | 0x03);  // LNA boost
    writeRegister(REG_MODEM_CONFIG_3_7X, 0x04);                  // AGC auto on
    writeRegister(REG_SYNC_WORD_7X, SYNC_WORD_7X);
    enableCrc();

    // Apply the badge/Reticulum defaults; ReticulumManager re-applies from
    // UserConfig after begin().
    setSpreadingFactor(LORA_DEFAULT_SF);
    setSignalBandwidth(LORA_DEFAULT_BW);
    setCodingRate4(LORA_DEFAULT_CR);
    setPreambleLength(LORA_DEFAULT_PREAMBLE);
    setTxPower(LORA_DEFAULT_TX_POWER);
    setInvertIQ(false);

    // DIO0 -> RxDone/TxDone; the ISR only sets a flag (no SPI on the shared bus).
    pinMode(_irq, INPUT);
    writeRegister(REG_DIO_MAPPING_1_7X, 0x00);
    attachInterrupt(digitalPinToInterrupt(_irq), onDio0Rise, RISING);

    standby();
    _radioOnline = true;
    Serial.printf("[SX127x] begin OK: %lu Hz SF%d BW%lu CR4/%d\n",
                  (unsigned long)_frequency, _sf,
                  (unsigned long)getSignalBandwidth(), _crDenom);
    // One-shot RX modem-config dump for debugging decode failures.
    // MC1(0x1d)=BW[7:4]|CR[3:1]|implicitHdr[0]; MC2(0x1e)=SF[7:4]|CRCon[2];
    // MC3(0x26)=LDRO[3]|AGC[2]; sync(0x39); preamble(0x20/0x21).
    Serial.printf("[SX127x] REGS: MC1=0x%02X MC2=0x%02X MC3=0x%02X sync=0x%02X preamb=0x%02X%02X invIQ=0x%02X/0x%02X\n",
                  readRegister(0x1d), readRegister(0x1e), readRegister(0x26),
                  readRegister(0x39), readRegister(0x20), readRegister(0x21),
                  readRegister(0x33), readRegister(0x3b));
    return true;
}

void SX127x::end() {
    sleep();
    // Do NOT SPI.end() — the display shares this bus.
    _radioOnline = false;
    _preinitDone = false;
}

void SX127x::standby() { writeRegister(REG_OP_MODE_7X, MODE_LONG_RANGE_MODE_7X | MODE_STDBY_7X); }
void SX127x::sleep()   { writeRegister(REG_OP_MODE_7X, MODE_LONG_RANGE_MODE_7X | MODE_SLEEP_7X); }

void SX127x::explicitHeaderMode() {
    _implicitHeaderMode = 0;
    writeRegister(REG_MODEM_CONFIG_1_7X, readRegister(REG_MODEM_CONFIG_1_7X) & 0xfe);
}
void SX127x::implicitHeaderMode() {
    _implicitHeaderMode = 1;
    writeRegister(REG_MODEM_CONFIG_1_7X, readRegister(REG_MODEM_CONFIG_1_7X) | 0x01);
}

int SX127x::beginPacket(int implicitHeader) {
    standby();
    if (implicitHeader) implicitHeaderMode(); else explicitHeaderMode();
    writeRegister(REG_FIFO_ADDR_PTR_7X, 0);
    writeRegister(REG_PAYLOAD_LENGTH_7X, 0);
    return 1;
}

size_t SX127x::write(uint8_t byte) { return write(&byte, 1); }

size_t SX127x::write(const uint8_t* buffer, size_t size) {
    int currentLength = readRegister(REG_PAYLOAD_LENGTH_7X);
    if ((currentLength + (int)size) > MAX_PACKET_SIZE) size = MAX_PACKET_SIZE - currentLength;
    for (size_t i = 0; i < size; i++) writeRegister(REG_FIFO_7X, buffer[i]);
    writeRegister(REG_PAYLOAD_LENGTH_7X, currentLength + size);
    return size;
}

int SX127x::endPacket(bool async) {
    // Guard the DIO0 ISR from mistaking this TxDone edge for an RxDone.
    _txActive = true;
    writeRegister(REG_OP_MODE_7X, MODE_LONG_RANGE_MODE_7X | MODE_TX_7X);

    int plen = readRegister(REG_PAYLOAD_LENGTH_7X);
    _txStartMs = millis();
    _txTimeoutMs = _txStartMs + (uint32_t)(getAirtime(plen) * MODEM_TIMEOUT_MULT) + 2000;

    if (async) return 1;  // isTxBusy() clears _txActive when TxDone arrives

    while ((readRegister(REG_IRQ_FLAGS_7X) & IRQ_TX_DONE_MASK_7X) == 0) {
        if (millis() > _txTimeoutMs) break;
        yield();
        if (_yieldCb) _yieldCb();
    }
    writeRegister(REG_IRQ_FLAGS_7X, IRQ_TX_DONE_MASK_7X);
    _txActive = false;
    return 1;
}

bool SX127x::isTxBusy() {
    if (!_txActive) return false;
    if (millis() > _txTimeoutMs) {
        Serial.printf("[SX127x] TX ASYNC TIMEOUT after %dms\n", (int)(millis() - _txStartMs));
        writeRegister(REG_IRQ_FLAGS_7X, IRQ_TX_DONE_MASK_7X);
        _txActive = false;
        return false;
    }
    if (readRegister(REG_IRQ_FLAGS_7X) & IRQ_TX_DONE_MASK_7X) {
        writeRegister(REG_IRQ_FLAGS_7X, IRQ_TX_DONE_MASK_7X);
        _txActive = false;
        return false;
    }
    return true;
}

void SX127x::receive(int size) {
    if (size > 0) {
        implicitHeaderMode();
        writeRegister(REG_PAYLOAD_LENGTH_7X, size & 0xff);
    } else {
        explicitHeaderMode();
    }
    // Clear any stale IRQ flags so DIO0 starts low and the next RxDone produces a
    // clean rising edge for the ISR.
    writeRegister(REG_IRQ_FLAGS_7X, 0xFF);
    packetAvailable = false;
    writeRegister(REG_OP_MODE_7X, MODE_LONG_RANGE_MODE_7X | MODE_RX_CONTINUOUS_7X);
}

int SX127x::parsePacket(int size) {
    int irq = readRegister(REG_IRQ_FLAGS_7X);
    if ((irq & IRQ_RX_DONE_MASK_7X) == 0) return 0;
    writeRegister(REG_IRQ_FLAGS_7X, irq);  // clear all handled IRQs

    if (irq & IRQ_PAYLOAD_CRC_ERROR_MASK_7X) {
        Serial.println("[SX127x] RX CRC FAIL");
        receive();
        return 0;
    }

    int pktLen = _implicitHeaderMode ? readRegister(REG_PAYLOAD_LENGTH_7X)
                                     : readRegister(REG_RX_NB_BYTES_7X);
    if (pktLen > MAX_PACKET_SIZE) pktLen = MAX_PACKET_SIZE;

    writeRegister(REG_FIFO_ADDR_PTR_7X, readRegister(REG_FIFO_RX_CURRENT_ADDR_7X));
    _packetIndex = 0;
    for (int i = 0; i < pktLen; i++) _packet[i] = readRegister(REG_FIFO_7X);
    _rxLen = pktLen;

    // Capture packet RSSI/SNR now (registers are valid until the next RX).
    _lastPktSnr = ((int8_t)readRegister(REG_PKT_SNR_VALUE_7X)) * 0.25f;
    int r = (int)readRegister(REG_PKT_RSSI_VALUE_7X) - RSSI_OFFSET_7X;
    if (_frequency < 820000000UL) r -= 7;
    if (_lastPktSnr < 0) r += (int)_lastPktSnr;
    else                 r = (int)(1.066f * r);
    _lastPktRssi = r;

    return pktLen;
}

int SX127x::available() { return _rxLen - _packetIndex; }

int SX127x::read() {
    if (_packetIndex >= _rxLen) return -1;
    return _packet[_packetIndex++];
}

int SX127x::peek() {
    if (_packetIndex >= _rxLen) return -1;
    return _packet[_packetIndex];
}

void SX127x::readBytes(uint8_t* buffer, size_t size) {
    for (size_t i = 0; i < size; i++) {
        int b = read();
        if (b < 0) break;
        buffer[i] = (uint8_t)b;
    }
}

void SX127x::readBuffer(uint8_t* buffer, size_t size) {
    if (size > (size_t)MAX_PACKET_SIZE) size = MAX_PACKET_SIZE;
    memcpy(buffer, _packet, size);
}

int SX127x::currentRssi() {
    int rssi = (int)readRegister(REG_RSSI_VALUE_7X) - RSSI_OFFSET_7X;
    if (_frequency < 820000000UL) rssi -= 7;
    return rssi;
}
int SX127x::packetRssi() { return _lastPktRssi; }
float SX127x::packetSnr() { return _lastPktSnr; }

void SX127x::setFrequency(uint32_t frequency) {
    _frequency = frequency;
    uint32_t frf = ((uint64_t)frequency << 19) / 32000000;
    writeRegister(REG_FRF_MSB_7X, (uint8_t)(frf >> 16));
    writeRegister(REG_FRF_MID_7X, (uint8_t)(frf >> 8));
    writeRegister(REG_FRF_LSB_7X, (uint8_t)(frf >> 0));
    optimizeModemSensitivity();
}

uint32_t SX127x::getFrequency() { return _frequency; }

void SX127x::setTxPower(int level) {
    if (level > 20) level = 20;
    if (level < 2)  level = 2;
    _txp = level;
    if (level > 17) {
        writeRegister(REG_PA_DAC_7X, 0x87);          // +20 dBm high-power PA
        writeRegister(REG_OCP_7X, 0x20 | 0x1B);      // OCP on, ~240 mA
        writeRegister(REG_PA_CONFIG_7X, PA_BOOST_7X | (level - 5));
    } else {
        writeRegister(REG_PA_DAC_7X, 0x84);
        writeRegister(REG_PA_CONFIG_7X, PA_BOOST_7X | (level - 2));
    }
}
int8_t SX127x::getTxPower() { return _txp; }

void SX127x::setSpreadingFactor(int sf) {
    if (sf < 6) sf = 6;
    if (sf > 12) sf = 12;
    if (sf == 6) {
        writeRegister(REG_DETECTION_OPTIMIZE_7X, 0xc5);
        writeRegister(REG_DETECTION_THRESHOLD_7X, 0x0c);
    } else {
        writeRegister(REG_DETECTION_OPTIMIZE_7X, 0xc3);
        writeRegister(REG_DETECTION_THRESHOLD_7X, 0x0a);
    }
    writeRegister(REG_MODEM_CONFIG_2_7X,
                  (readRegister(REG_MODEM_CONFIG_2_7X) & 0x0f) | ((sf << 4) & 0xf0));
    _sf = sf;
    handleLowDataRate();
}
uint8_t SX127x::getSpreadingFactor() { return _sf; }

uint32_t SX127x::getSignalBandwidth() {
    uint8_t bw = (readRegister(REG_MODEM_CONFIG_1_7X) >> 4);
    switch (bw) {
        case 0: return 7800;    case 1: return 10400;
        case 2: return 15600;   case 3: return 20800;
        case 4: return 31250;   case 5: return 41700;
        case 6: return 62500;   case 7: return 125000;
        case 8: return 250000;  case 9: return 500000;
    }
    return 0;
}

void SX127x::setSignalBandwidth(uint32_t sbw) {
    int bw;
    if      (sbw <= 7800)   bw = 0;
    else if (sbw <= 10400)  bw = 1;
    else if (sbw <= 15600)  bw = 2;
    else if (sbw <= 20800)  bw = 3;
    else if (sbw <= 31250)  bw = 4;
    else if (sbw <= 41700)  bw = 5;
    else if (sbw <= 62500)  bw = 6;
    else if (sbw <= 125000) bw = 7;
    else if (sbw <= 250000) bw = 8;
    else                    bw = 9;
    writeRegister(REG_MODEM_CONFIG_1_7X, (readRegister(REG_MODEM_CONFIG_1_7X) & 0x0f) | (bw << 4));
    _bwHz = getSignalBandwidth();
    handleLowDataRate();
    optimizeModemSensitivity();
}

void SX127x::setCodingRate4(int denominator) {
    if (denominator < 5) denominator = 5;
    if (denominator > 8) denominator = 8;
    int cr = denominator - 4;
    writeRegister(REG_MODEM_CONFIG_1_7X, (readRegister(REG_MODEM_CONFIG_1_7X) & 0xf1) | (cr << 1));
    _crDenom = denominator;
}
uint8_t SX127x::getCodingRate4() { return _crDenom; }

void SX127x::setPreambleLength(long length) {
    _preambleLength = length;
    long reg = length - 4;
    writeRegister(REG_PREAMBLE_MSB_7X, (uint8_t)(reg >> 8));
    writeRegister(REG_PREAMBLE_LSB_7X, (uint8_t)(reg >> 0));
}

void SX127x::setInvertIQ(bool invert) {
    _invertIq = invert;
    if (invert) {
        writeRegister(REG_INVERTIQ_7X,  0x66);
        writeRegister(REG_INVERTIQ2_7X, 0x19);
    } else {
        writeRegister(REG_INVERTIQ_7X,  0x27);
        writeRegister(REG_INVERTIQ2_7X, 0x1d);
    }
}

void SX127x::enableCrc() {
    writeRegister(REG_MODEM_CONFIG_2_7X, readRegister(REG_MODEM_CONFIG_2_7X) | 0x04);
}
void SX127x::disableCrc() {
    writeRegister(REG_MODEM_CONFIG_2_7X, readRegister(REG_MODEM_CONFIG_2_7X) & 0xfb);
}

void SX127x::handleLowDataRate() {
    uint32_t bw = getSignalBandwidth();
    if (_sf == 0 || bw == 0) { _ldro = false; return; }
    if ((long)((1UL << _sf) / (bw / 1000)) > 16) {
        writeRegister(REG_MODEM_CONFIG_3_7X, (1 << 3) | (1 << 2));  // LDRO + AGC
        _ldro = true;
    } else {
        writeRegister(REG_MODEM_CONFIG_3_7X, (1 << 2));             // AGC only
        _ldro = false;
    }
}

void SX127x::optimizeModemSensitivity() {
    uint8_t bw = (readRegister(REG_MODEM_CONFIG_1_7X) >> 4);
    uint32_t freq = _frequency;
    if (bw == 9 && (410000000UL <= freq) && (freq <= 525000000UL)) {
        writeRegister(REG_HIGH_BW_OPTIMIZE_1_7X, 0x02);
        writeRegister(REG_HIGH_BW_OPTIMIZE_2_7X, 0x7f);
    } else if (bw == 9 && (820000000UL <= freq) && (freq <= 1020000000UL)) {
        writeRegister(REG_HIGH_BW_OPTIMIZE_1_7X, 0x02);
        writeRegister(REG_HIGH_BW_OPTIMIZE_2_7X, 0x64);
    } else {
        writeRegister(REG_HIGH_BW_OPTIMIZE_1_7X, 0x03);
    }
}

void SX127x::applyModulation() { /* params applied per-register in setters */ }

// --- Status / diagnostics ---
uint8_t SX127x::getStatus()      { return readRegister(REG_OP_MODE_7X); }
uint16_t SX127x::getIrqFlags()   { return readRegister(REG_IRQ_FLAGS_7X); }
uint16_t SX127x::getDeviceErrors() { return 0; }        // no equivalent on SX127x
void SX127x::clearDeviceErrors()   {}
uint8_t SX127x::getPacketType()  { return 0x01; }       // always LoRa here
uint8_t SX127x::random()         { return readRegister(REG_RSSI_WIDEBAND_7X); }

// --- Airtime / bitrate: identical PHY math to the SX1262 driver so
//     LoRaInterface's split-frame timing behaves the same on both boards. ---
float SX127x::getAirtime(uint16_t written) {
    if (!_radioOnline) return 0;
    uint32_t bw = getSignalBandwidth();
    uint8_t crDen = getCodingRate4();
    if (_sf == 0 || bw == 0 || crDen < 5 || crDen > 8) return 0;

    float symbolRate = (float)bw / (float)(1UL << _sf);
    float symbolTimeMs = 1000.0f / symbolRate;
    float payloadSymbols;
    if (_sf >= 7) {
        payloadSymbols = (8.0f * written + PHY_CRC_LORA_BITS - 4.0f * _sf + 8 + PHY_HEADER_LORA_SYMBOLS);
        payloadSymbols /= 4.0f * (_sf - 2 * (_ldro ? 1 : 0));
        if (payloadSymbols < 0) payloadSymbols = 0;
        payloadSymbols = ceil(payloadSymbols) * crDen;
        payloadSymbols += _preambleLength + 0.25f + 8;
    } else {
        payloadSymbols = (8.0f * written + PHY_CRC_LORA_BITS - 4.0f * _sf + PHY_HEADER_LORA_SYMBOLS);
        payloadSymbols /= 4.0f * _sf;
        if (payloadSymbols < 0) payloadSymbols = 0;
        payloadSymbols = ceil(payloadSymbols) * crDen;
        payloadSymbols += _preambleLength + 2.25f + 8;
    }
    return payloadSymbols * symbolTimeMs;
}

uint32_t SX127x::getBitrate() {
    uint32_t bw = getSignalBandwidth();
    uint8_t crDen = getCodingRate4();
    if (_sf == 0 || bw == 0 || crDen < 5 || crDen > 8) return 0;
    float bitrate = (float)_sf * (4.0f / (float)crDen) * (float)bw / (float)(1UL << _sf);
    if (bitrate < 1.0f) return 1;
    return (uint32_t)bitrate;
}

void SX127x::onReceive(void(*callback)(int)) { _onReceive = callback; }

void IRAM_ATTR SX127x::onDio0Rise() {
    // Runs in ISR context — NO SPI (shared bus would deadlock vs the display).
    // Ignore the TxDone edge during transmit; parsePacket() reads the FIFO from
    // loop context once packetAvailable is seen.
    if (_instance) {
        _instance->isrCount++;
        if (!_instance->_txActive) _instance->packetAvailable = true;
    }
}
