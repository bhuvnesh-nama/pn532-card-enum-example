#ifndef PN532_DRIVER_H
#define PN532_DRIVER_H

#include <Arduino.h>
#include <SPI.h>
#include "pn532_config.h"

// PN532 Command Codes (NXP UM0701-02)
constexpr uint8_t PN532_CMD_GETFIRMWAREVERSION = 0x02;
constexpr uint8_t PN532_CMD_SETPARAMETERS      = 0x12;
constexpr uint8_t PN532_CMD_SAMCONFIGURATION   = 0x14;
constexpr uint8_t PN532_CMD_RFCONFIGURATION    = 0x32;
constexpr uint8_t PN532_CMD_INRELEASE          = 0x52;
constexpr uint8_t PN532_CMD_TGGETDATA          = 0x86;
constexpr uint8_t PN532_CMD_TGGETTARGETSTATUS  = 0x8A;
constexpr uint8_t PN532_CMD_TGINITASTARGET     = 0x8C;
constexpr uint8_t PN532_CMD_TGSETDATA          = 0x8E;

// PN532 Target Status Codes returned in TgGetData/TgSetData PD0
constexpr uint8_t PN532_STATUS_OK              = 0x00;
constexpr uint8_t PN532_STATUS_TIMEOUT         = 0x01;
constexpr uint8_t PN532_STATUS_CRC_ERR         = 0x02;
constexpr uint8_t PN532_STATUS_PARITY_ERR      = 0x03;
constexpr uint8_t PN532_STATUS_DATA_FORMAT     = 0x13;
constexpr uint8_t PN532_STATUS_RF_TIMEOUT      = 0x25;
constexpr uint8_t PN532_STATUS_INVALID_STATE   = 0x27;
constexpr uint8_t PN532_STATUS_RELEASED        = 0x29;

struct PN532FirmwareInfo {
    uint8_t ic;
    uint8_t ver;
    uint8_t rev;
    uint8_t support;
};

enum class TgRecvResult : int8_t {
    OK = 0,
    RELEASED_OR_DESELECTED = 1,
    TIMEOUT = -1,
    PROTOCOL_ERROR = -2,
    IO_ERROR = -3
};

class PN532Driver {
public:
    explicit PN532Driver(SPIClass& spi = SPI);

    bool begin();
    void wakeup();

    bool getFirmwareVersion(PN532FirmwareInfo& info);
    bool configureSAM(bool useIrq = PN532_USE_IRQ_PIN);
    bool setParameters(uint8_t flags);
    bool setRFField(bool autoRFCA, bool rfOn);

    // Enters ISO14443A passive PICC target mode (TgInitAsTarget 0x8C).
    // Returns true when an external reader activates the target, false on timeout/error.
    // On activation, outMode receives the PN532 activation mode byte (e.g. 0x08) and
    // outInitCmd/outInitCmdLen receive any InitiatorCommand bytes returned in 0x8D.
    bool initAsTarget(
        const uint8_t nfcid1[3],
        uint8_t& outMode,
        uint8_t* outInitCmd = nullptr,
        size_t maxInitCmdLen = 0,
        size_t* outInitCmdLen = nullptr,
        uint16_t timeoutMs = PN532_TARGET_INIT_POLL_MS
    );

    // Receives an ISO-DEP APDU from the activated reader (TgGetData 0x86).
    TgRecvResult tgGetData(uint8_t* outBuf, size_t maxLen, size_t& outLen, uint16_t timeoutMs = PN532_TG_DATA_TIMEOUT_MS);

    // Transmits an ISO-DEP R-APDU to the activated reader (TgSetData 0x8E).
    bool tgSetData(const uint8_t* data, size_t len);

    // Queries PN532 target state and bitrate (TgGetTargetStatus 0x8A).
    bool getTargetStatus(uint8_t& outState, uint8_t& outBitRate);

    // Releases target state (InRelease 0x52).
    bool releaseTarget();

    uint8_t lastStatusByte() const { return _lastStatus; }
    int16_t lastReadResult() const { return _lastReadResult; }
    static const char* statusDescription(uint8_t status);

private:
    bool waitReady(uint16_t timeoutMs);
    bool isSpiReady();
    bool readAckFrame();
    bool sendCommandAndWaitAck(const uint8_t* pd, size_t pdLen, bool logWire = false);
    int16_t readResponse(uint8_t expectedCmd, uint8_t* outPd, size_t maxPdLen, uint16_t timeoutMs, bool logWire = false);
    static void logWireFrame(const char* tag, uint8_t cmdOrResp, const uint8_t* pd, size_t pdLen);

    SPIClass& _spi;
    SPISettings _spiSettings;
    uint8_t _lastStatus;
    int16_t _lastReadResult;
    uint8_t _frameBuf[PN532_MAX_FRAME_DATA_LEN + 16];
};

#endif // PN532_DRIVER_H
