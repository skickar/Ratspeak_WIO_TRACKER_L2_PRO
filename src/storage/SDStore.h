#pragma once

#include <Arduino.h>
#include <SPI.h>
// RS_SD is the mounted card filesystem. The Wio Tracker L2 wires its card to
// the SDMMC host (1-bit); every other board uses SPI.
#ifdef WIO_TRACKER_L2
#include <SD_MMC.h>
#define RS_SD SD_MMC
#else
#include <SD.h>
#define RS_SD SD
#endif

class SDStore {
public:
    bool begin(SPIClass* spi, int csPin);
    void end();

    bool writeAtomic(const char* path, const uint8_t* data, size_t len);
    bool writeSimple(const char* path, const uint8_t* data, size_t len);
    bool writeString(const char* path, const String& data);
    String readString(const char* path);

    bool ensureDir(const char* path);
    bool exists(const char* path);
    bool remove(const char* path);
    File openDir(const char* path);
    bool removeDir(const char* path);
    bool readFile(const char* path, uint8_t* buffer, size_t maxLen, size_t& bytesRead);

    bool isReady() const { return _ready; }
    uint64_t totalBytes() const;
    uint64_t usedBytes() const;

    bool formatForRsDeck();
    bool wipeRsDeck();
    bool hasExistingData();

private:
    void wipeDir(const char* path);
    bool _ready = false;
};
