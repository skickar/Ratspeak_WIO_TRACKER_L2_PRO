#pragma once

// =============================================================================
// SX127x (RFM95W / SX1276) LoRa Radio Driver for the Retia DEF CON badge.
//
// Presents the SAME public API as rsDeck's SX1262 class so it is a drop-in
// replacement (see radio/SX1262.h: `typedef SX127x SX1262;` under -DRETIA_BADGE).
// The whole Reticulum/LXMF stack — LoRaInterface, ReticulumManager, the settings
// UI — talks to the radio only through this surface and is unchanged.
//
// Register-level LoRa logic is ported from the bench-proven badge RNode driver
// (RetiaLLC/RNode_Firmware sx127x.cpp, MIT — Sandeep Mistry, Mark Qvist, Jacob
// Eva). The async-TX / buffered-RX / airtime-and-bitrate semantics match
// rsDeck's SX1262 driver so LoRaInterface's split-frame timing is preserved.
//
// Badge specifics: RFM95W has no TCXO, no DIO1/BUSY, and drives PA_BOOST. The
// radio shares one SPI bus with the ILI9341/SD/touch, so the RxDone ISR only
// sets `packetAvailable` — all SPI FIFO access happens from loop context in
// parsePacket(), exactly as the SX1262 driver does, to avoid bus deadlock.
// =============================================================================

#include <Arduino.h>
#include <SPI.h>
#include "RadioConstants.h"
#include "config/BoardConfig.h"

class SX127x {
public:
    // Constructor signature mirrors SX1262 so main.cpp's construction is
    // unchanged. tcxo/dio2_as_rf_switch/busy/rxen are accepted and ignored
    // (RFM95W has none of them).
    SX127x(SPIClass* spi, int ss, int sclk, int mosi, int miso,
           int reset, int irq, int busy, int rxen = -1,
           bool tcxo = false, bool dio2_as_rf_switch = false);

    // --- Lifecycle ---
    bool begin(uint32_t frequency);
    void end();

    // --- TX ---
    int  beginPacket(int implicitHeader = 0);
    int  endPacket(bool async = false);
    bool isTxBusy();
    size_t write(uint8_t byte);
    size_t write(const uint8_t* buffer, size_t size);

    // --- RX ---
    void receive(int size = 0);
    int  available();
    int  read();
    int  peek();
    int  parsePacket(int size = 0);
    void readBytes(uint8_t* buffer, size_t size);

    // --- Configuration ---
    void setFrequency(uint32_t frequency);
    uint32_t getFrequency();
    void setTxPower(int level);
    int8_t getTxPower();
    void setSpreadingFactor(int sf);
    uint8_t getSpreadingFactor();
    void setSignalBandwidth(uint32_t sbw);
    uint32_t getSignalBandwidth();
    void setCodingRate4(int denominator);
    uint8_t getCodingRate4();
    void setPreambleLength(long length);
    void setInvertIQ(bool invert);
    bool getInvertIQ() const { return _invertIq; }
    void enableCrc();
    void disableCrc();

    // --- Status ---
    int  currentRssi();
    int  packetRssi();
    float packetSnr();
    bool isRadioOnline() { return _radioOnline; }
    long getPreambleLength() const { return _preambleLength; }
    uint8_t readRegister(uint16_t address);
    uint16_t getDeviceErrors();
    void clearDeviceErrors();
    uint8_t getStatus();
    uint8_t getPacketType();
    uint16_t getIrqFlags();
    float getAirtime(uint16_t written);
    uint32_t getBitrate();
    bool lowDataRateEnabled() const { return _ldro; }

    // --- FIFO access ---
    void readBuffer(uint8_t* buffer, size_t size);
    const uint8_t* packetBuffer() const { return _packet; }

    // --- Interrupt-driven RX ---
    void onReceive(void(*callback)(int));

    // --- Yield callback (called during blocking TX wait) ---
    using YieldCallback = void(*)();
    void setYieldCallback(YieldCallback cb) { _yieldCb = cb; }

    // --- Power ---
    void standby();
    void sleep();

    // --- Misc ---
    uint8_t random();

private:
    bool preInit();
    void reset();
    void writeRegister(uint8_t address, uint8_t value);
    uint8_t singleTransfer(uint8_t address, uint8_t value);
    void explicitHeaderMode();
    void implicitHeaderMode();
    void handleLowDataRate();
    void optimizeModemSensitivity();
    void applyModulation();
    static void IRAM_ATTR onDio0Rise();

    SPISettings _spiSettings;
    SPIClass*   _spiModem;
    int _ss, _sclk, _mosi, _miso;
    int _reset, _irq, _busy, _rxen;

    uint32_t _frequency = 0;
    uint8_t  _sf = 7;
    uint32_t _bwHz = 125000;
    uint8_t  _crDenom = 5;         // 5..8
    int8_t   _txp = 2;
    bool     _ldro = false;
    bool     _invertIq = false;
    long     _preambleLength = LORA_PREAMBLE_SYMBOLS_MIN;

    int  _packetIndex = 0;
    int  _rxLen = 0;
    int  _implicitHeaderMode = 0;

    bool _preinitDone = false;
    bool _radioOnline = false;

    bool _txActive = false;
    uint32_t _txStartMs = 0;
    uint32_t _txTimeoutMs = 0;

    int  _lastPktRssi = 0;
    float _lastPktSnr = 0;

    uint8_t _packet[MAX_PACKET_SIZE] = {};
    void (*_onReceive)(int) = nullptr;
    YieldCallback _yieldCb = nullptr;

    static SX127x* _instance;

public:
    // Set by the DIO0 (RxDone) ISR; polled by LoRaInterface::loop().
    volatile bool packetAvailable = false;
    // Diagnostic: count of DIO0 edges seen by the ISR (RX debugging).
    volatile uint32_t isrCount = 0;
};
