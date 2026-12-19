#include "pn532_driver.h"
#include "nfc_config.h"
#include <string.h>

namespace {
constexpr uint8_t PN532_SPI_DATAWRITE  = 0x01;
constexpr uint8_t PN532_SPI_STATUSREAD = 0x02;
constexpr uint8_t PN532_SPI_DATAREAD   = 0x03;
constexpr uint8_t PN532_SPI_READY      = 0x01;

constexpr uint8_t PN532_PREAMBLE       = 0x00;
constexpr uint8_t PN532_STARTCODE1     = 0x00;
constexpr uint8_t PN532_STARTCODE2     = 0xFF;
constexpr uint8_t PN532_POSTAMBLE      = 0x00;

constexpr uint8_t PN532_HOSTTOPN532    = 0xD4;
constexpr uint8_t PN532_PN532TOHOST    = 0xD5;
constexpr uint8_t PN532_ERROR_TFI      = 0x7F;

constexpr uint8_t PN532_ACK_FRAME[6]   = { 0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00 };
} // namespace

PN532Driver::PN532Driver(SPIClass& spi)
    : _spi(spi),
      _spiSettings(PN532_SPI_CLOCK_HZ, PN532_SPI_BIT_ORDER, PN532_SPI_DATA_MODE),
      _lastStatus(0),
      _lastReadResult(0) {
    memset(_frameBuf, 0, sizeof(_frameBuf));
}

const char* PN532Driver::statusDescription(uint8_t status) {
    switch (status & 0x3F) {
        case PN532_STATUS_OK:            return "OK";
        case PN532_STATUS_TIMEOUT:       return "Timeout (no RF response)";
        case PN532_STATUS_CRC_ERR:       return "CRC error";
        case PN532_STATUS_PARITY_ERR:    return "Parity error";
        case PN532_STATUS_DATA_FORMAT:   return "Data format error (NAD/CID/framing mismatch)";
        case PN532_STATUS_RF_TIMEOUT:    return "RF timeout";
        case PN532_STATUS_INVALID_STATE: return "Command unacceptable in current target state";
        case PN532_STATUS_RELEASED:      return "Target released/deselected by initiator";
        default:                         return "Other PN532 status";
    }
}

void PN532Driver::logWireFrame(const char* tag, uint8_t cmdOrResp, const uint8_t* pd, size_t pdLen) {
    if (!PN532_DEBUG_WIRE_LOG) {
        return;
    }
    Serial.print(tag);
    if (cmdOrResp < 0x10) {
        Serial.print('0');
    }
    Serial.print(cmdOrResp, HEX);
    for (size_t i = 0; i < pdLen; ++i) {
        Serial.print(' ');
        if (pd[i] < 0x10) {
            Serial.print('0');
        }
        Serial.print(pd[i], HEX);
    }
    Serial.println();
}

bool PN532Driver::begin() {
    pinMode(PN532_PIN_SS, OUTPUT);
    digitalWrite(PN532_PIN_SS, HIGH);

    if (PN532_USE_IRQ_PIN) {
        pinMode(PN532_PIN_IRQ, INPUT_PULLUP);
    }

    // Explicit VSPI pin assignment for ESP32 Dev Module
    _spi.begin(PN532_PIN_SCK, PN532_PIN_MISO, PN532_PIN_MOSI, PN532_PIN_SS);

    delay(10);
    wakeup();
    return true;
}

void PN532Driver::wakeup() {
    // Pull SS low briefly to wake PN532 from LowVbat/sleep mode
    digitalWrite(PN532_PIN_SS, LOW);
    delay(2);
    digitalWrite(PN532_PIN_SS, HIGH);
    delay(2);
}

bool PN532Driver::isSpiReady() {
    _spi.beginTransaction(_spiSettings);
    digitalWrite(PN532_PIN_SS, LOW);
    delayMicroseconds(20);
    _spi.transfer(PN532_SPI_STATUSREAD);
    uint8_t status = _spi.transfer(0x00);
    digitalWrite(PN532_PIN_SS, HIGH);
    _spi.endTransaction();

    return (status & 0x01) == PN532_SPI_READY;
}

bool PN532Driver::waitReady(uint16_t timeoutMs) {
    const uint32_t startMs = millis();
    uint32_t lastSpiPollMs = startMs;

    while (true) {
        if (PN532_USE_IRQ_PIN) {
            if (digitalRead(PN532_PIN_IRQ) == LOW) {
                if (isSpiReady()) {
                    return true;
                }
            }
            // Periodic SPI STATUS_READ fallback in case IRQ line is unconnected or edge missed
            const uint32_t nowMs = millis();
            const uint32_t fallbackPeriodMs = (timeoutMs == 0) ? 10 : 1;
            if ((nowMs - lastSpiPollMs) >= fallbackPeriodMs) {
                lastSpiPollMs = nowMs;
                if (isSpiReady()) {
                    return true;
                }
            }
        } else {
            if (isSpiReady()) {
                return true;
            }
        }

        if (timeoutMs > 0 && (millis() - startMs) >= timeoutMs) {
            return false;
        }

        if (timeoutMs == 0) {
            delay(1);
        } else {
            delayMicroseconds(100);
        }
    }
}

bool PN532Driver::readAckFrame() {
    uint8_t ack[6] = { 0 };

    _spi.beginTransaction(_spiSettings);
    digitalWrite(PN532_PIN_SS, LOW);
    delayMicroseconds(50);
    _spi.transfer(PN532_SPI_DATAREAD);
    for (size_t i = 0; i < sizeof(ack); ++i) {
        ack[i] = _spi.transfer(0x00);
    }
    digitalWrite(PN532_PIN_SS, HIGH);
    _spi.endTransaction();

    return memcmp(ack, PN532_ACK_FRAME, sizeof(PN532_ACK_FRAME)) == 0;
}

bool PN532Driver::sendCommandAndWaitAck(const uint8_t* pd, size_t pdLen, bool logWire) {
    if (pd == nullptr || pdLen == 0 || pdLen > PN532_MAX_FRAME_DATA_LEN) {
        return false;
    }

    if (logWire) {
        logWireFrame("[PN532 TX] D4 ", pd[0], pd + 1, pdLen - 1);
    }

    const uint8_t len = static_cast<uint8_t>(pdLen + 1); // TFI + PD0..PDn
    const uint8_t lcs = static_cast<uint8_t>((~len) + 1);

    uint8_t sum = PN532_HOSTTOPN532;
    for (size_t i = 0; i < pdLen; ++i) {
        sum = static_cast<uint8_t>(sum + pd[i]);
    }
    const uint8_t dcs = static_cast<uint8_t>((~sum) + 1);

    _spi.beginTransaction(_spiSettings);
    digitalWrite(PN532_PIN_SS, LOW);
    delayMicroseconds(50);

    _spi.transfer(PN532_SPI_DATAWRITE);
    _spi.transfer(PN532_PREAMBLE);
    _spi.transfer(PN532_STARTCODE1);
    _spi.transfer(PN532_STARTCODE2);
    _spi.transfer(len);
    _spi.transfer(lcs);
    _spi.transfer(PN532_HOSTTOPN532);
    for (size_t i = 0; i < pdLen; ++i) {
        _spi.transfer(pd[i]);
    }
    _spi.transfer(dcs);
    _spi.transfer(PN532_POSTAMBLE);

    digitalWrite(PN532_PIN_SS, HIGH);
    _spi.endTransaction();

    if (!waitReady(PN532_ACK_TIMEOUT_MS)) {
        if (logWire && PN532_DEBUG_WIRE_LOG) {
            Serial.printf("[PN532 ERR] ACK timeout for cmd 0x%02X\n", pd[0]);
        }
        return false;
    }

    const bool ackOk = readAckFrame();
    if (!ackOk && logWire && PN532_DEBUG_WIRE_LOG) {
        Serial.printf("[PN532 ERR] Invalid ACK for cmd 0x%02X\n", pd[0]);
    }
    return ackOk;
}

int16_t PN532Driver::readResponse(uint8_t expectedCmd, uint8_t* outPd, size_t maxPdLen, uint16_t timeoutMs, bool logWire) {
    if (!waitReady(timeoutMs)) {
        _lastReadResult = -1;
        if (logWire && PN532_DEBUG_WIRE_LOG) {
            Serial.printf("[PN532 ERR] Response timeout (%u ms) for cmd 0x%02X\n", timeoutMs, expectedCmd);
        }
        return -1; // Timeout
    }

    _spi.beginTransaction(_spiSettings);
    digitalWrite(PN532_PIN_SS, LOW);
    delayMicroseconds(50);

    _spi.transfer(PN532_SPI_DATAREAD);

    const uint8_t pre = _spi.transfer(0x00);
    const uint8_t sc1 = _spi.transfer(0x00);
    const uint8_t sc2 = _spi.transfer(0x00);
    if (pre != PN532_PREAMBLE || sc1 != PN532_STARTCODE1 || sc2 != PN532_STARTCODE2) {
        digitalWrite(PN532_PIN_SS, HIGH);
        _spi.endTransaction();
        _lastReadResult = -2;
        return -2;
    }

    const uint8_t len = _spi.transfer(0x00);
    const uint8_t lcs = _spi.transfer(0x00);
    if (static_cast<uint8_t>(len + lcs) != 0) {
        digitalWrite(PN532_PIN_SS, HIGH);
        _spi.endTransaction();
        _lastReadResult = -2;
        return -2;
    }

    if (len == 0) {
        digitalWrite(PN532_PIN_SS, HIGH);
        _spi.endTransaction();
        _lastReadResult = -2;
        return -2;
    }

    const uint8_t tfi = _spi.transfer(0x00);
    if (tfi == PN532_ERROR_TFI) {
        // PN532 syntax/application error frame
        _spi.transfer(0x00); // DCS
        _spi.transfer(0x00); // Postamble
        digitalWrite(PN532_PIN_SS, HIGH);
        _spi.endTransaction();
        _lastReadResult = -3;
        if (logWire && PN532_DEBUG_WIRE_LOG) {
            Serial.printf("[PN532 ERR] Error frame (TFI=0x7F) for cmd 0x%02X\n", expectedCmd);
        }
        return -3;
    }

    if (tfi != PN532_PN532TOHOST || len < 2) {
        digitalWrite(PN532_PIN_SS, HIGH);
        _spi.endTransaction();
        _lastReadResult = -2;
        return -2;
    }

    const uint8_t respCmd = _spi.transfer(0x00);
    const uint8_t payloadLen = static_cast<uint8_t>(len - 2); // exclude TFI and respCmd

    uint8_t sum = static_cast<uint8_t>(tfi + respCmd);
    bool overflow = false;

    for (uint8_t i = 0; i < payloadLen; ++i) {
        const uint8_t b = _spi.transfer(0x00);
        sum = static_cast<uint8_t>(sum + b);
        if (outPd != nullptr && i < maxPdLen) {
            outPd[i] = b;
        } else {
            overflow = true;
        }
    }

    const uint8_t dcs = _spi.transfer(0x00);
    (void)_spi.transfer(0x00); // Postamble

    digitalWrite(PN532_PIN_SS, HIGH);
    _spi.endTransaction();

    if (static_cast<uint8_t>(sum + dcs) != 0) {
        _lastReadResult = -2;
        return -2;
    }

    if (respCmd != static_cast<uint8_t>(expectedCmd + 1)) {
        _lastReadResult = -2;
        return -2;
    }

    if (overflow) {
        _lastReadResult = -4;
        return -4;
    }

    if (logWire) {
        logWireFrame("[PN532 RX] D5 ", respCmd, outPd, payloadLen);
    }

    _lastReadResult = static_cast<int16_t>(payloadLen);
    return _lastReadResult;
}

bool PN532Driver::getFirmwareVersion(PN532FirmwareInfo& info) {
    const uint8_t cmd = PN532_CMD_GETFIRMWAREVERSION;
    if (!sendCommandAndWaitAck(&cmd, 1)) {
        return false;
    }

    uint8_t resp[8] = { 0 };
    const int16_t len = readResponse(cmd, resp, sizeof(resp), PN532_CMD_TIMEOUT_MS);
    if (len < 4) {
        return false;
    }

    info.ic      = resp[0];
    info.ver     = resp[1];
    info.rev     = resp[2];
    info.support = resp[3];

    return (info.ic == 0x32);
}

bool PN532Driver::configureSAM(bool useIrq) {
    const uint8_t cmd[4] = {
        PN532_CMD_SAMCONFIGURATION,
        0x01, // Normal mode
        0x14, // Timeout: 50ms * 20 = 1s (only used in Virtual Card mode)
        static_cast<uint8_t>(useIrq ? 0x01 : 0x00)
    };

    if (!sendCommandAndWaitAck(cmd, sizeof(cmd), true)) {
        return false;
    }

    uint8_t resp[4] = { 0 };
    return readResponse(PN532_CMD_SAMCONFIGURATION, resp, sizeof(resp), PN532_CMD_TIMEOUT_MS, true) >= 0;
}

bool PN532Driver::setParameters(uint8_t flags) {
    const uint8_t cmd[2] = {
        PN532_CMD_SETPARAMETERS,
        flags
    };

    if (!sendCommandAndWaitAck(cmd, sizeof(cmd), true)) {
        return false;
    }

    uint8_t resp[4] = { 0 };
    return readResponse(PN532_CMD_SETPARAMETERS, resp, sizeof(resp), PN532_CMD_TIMEOUT_MS, true) >= 0;
}

bool PN532Driver::setRFField(bool autoRFCA, bool rfOn) {
    const uint8_t cmd[3] = {
        PN532_CMD_RFCONFIGURATION,
        0x01,
        static_cast<uint8_t>((autoRFCA ? 0x02 : 0x00) | (rfOn ? 0x01 : 0x00))
    };

    if (!sendCommandAndWaitAck(cmd, sizeof(cmd), true)) {
        return false;
    }

    uint8_t resp[4] = { 0 };
    return readResponse(PN532_CMD_RFCONFIGURATION, resp, sizeof(resp), PN532_CMD_TIMEOUT_MS, true) >= 0;
}

bool PN532Driver::initAsTarget(
    const uint8_t nfcid1[3],
    uint8_t& outMode,
    uint8_t* outInitCmd,
    size_t maxInitCmdLen,
    size_t* outInitCmdLen,
    uint16_t timeoutMs
) {
    if (outInitCmdLen != nullptr) {
        *outInitCmdLen = 0;
    }

    // NXP UM0701-02 section 7.3.14 + NXP AN133910 FeliCa NFCID2t 0x01 0xFE requirement
    uint8_t cmd[38] = {
        PN532_CMD_TGINITASTARGET,
        NFC_TARGET_MODE,                        // 0x05: PICC only | Passive only

        // MifareParams (6 bytes): SENS_RES (2), NFCID1t (3), SEL_RES (1)
        NFC_SENS_RES[0], NFC_SENS_RES[1],       // 0x04, 0x00
        nfcid1[0], nfcid1[1], nfcid1[2],        // 3-byte UID suffix (PN532 prepends 0x08)
        NFC_SEL_RES,                            // 0x20: ISO/IEC 14443-4 compliant PICC

        // FeliCaParams (18 bytes) - must start with 0x01 0xFE per PN532 spec
        0x01, 0xFE, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7,
        0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7,
        0xFF, 0xFF,

        // NFCID3t (10 bytes)
        0xAA, 0x99, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,

        0x00,                                   // Length of general bytes (Gt)
        0x00                                    // Length of historical bytes (Tk)
    };

    if (!sendCommandAndWaitAck(cmd, sizeof(cmd), true)) {
        return false;
    }

    const int16_t respLen = readResponse(
        PN532_CMD_TGINITASTARGET,
        _frameBuf,
        sizeof(_frameBuf),
        timeoutMs,
        true
    );

    if (respLen < 1) {
        return false;
    }

    outMode = _frameBuf[0];

    const size_t initLen = static_cast<size_t>(respLen - 1);
    if (outInitCmd != nullptr && maxInitCmdLen > 0 && initLen > 0) {
        const size_t copyLen = (initLen < maxInitCmdLen) ? initLen : maxInitCmdLen;
        memcpy(outInitCmd, _frameBuf + 1, copyLen);
        if (outInitCmdLen != nullptr) {
            *outInitCmdLen = copyLen;
        }
    } else if (outInitCmdLen != nullptr) {
        *outInitCmdLen = initLen;
    }

    return true;
}

TgRecvResult PN532Driver::tgGetData(uint8_t* outBuf, size_t maxLen, size_t& outLen, uint16_t timeoutMs) {
    outLen = 0;
    _lastStatus = 0;
    const uint8_t cmd = PN532_CMD_TGGETDATA;
    if (!sendCommandAndWaitAck(&cmd, 1, true)) {
        return TgRecvResult::IO_ERROR;
    }

    const int16_t respLen = readResponse(cmd, _frameBuf, sizeof(_frameBuf), timeoutMs, true);
    if (respLen == -1) {
        return TgRecvResult::TIMEOUT;
    }
    if (respLen < 1) {
        return TgRecvResult::IO_ERROR;
    }

    _lastStatus = _frameBuf[0] & 0x3F;
    if (_lastStatus == PN532_STATUS_RELEASED || _lastStatus == PN532_STATUS_INVALID_STATE) {
        return TgRecvResult::RELEASED_OR_DESELECTED;
    }
    if (_lastStatus == PN532_STATUS_TIMEOUT || _lastStatus == PN532_STATUS_RF_TIMEOUT) {
        return TgRecvResult::TIMEOUT;
    }
    if (_lastStatus != PN532_STATUS_OK) {
        return TgRecvResult::PROTOCOL_ERROR;
    }

    const size_t dataLen = static_cast<size_t>(respLen - 1);
    if (dataLen > maxLen) {
        return TgRecvResult::IO_ERROR;
    }

    if (dataLen > 0 && outBuf != nullptr) {
        memcpy(outBuf, _frameBuf + 1, dataLen);
    }
    outLen = dataLen;
    return TgRecvResult::OK;
}

bool PN532Driver::tgSetData(const uint8_t* data, size_t len) {
    _lastStatus = 0;
    if (data == nullptr || len == 0 || (len + 1) > PN532_MAX_FRAME_DATA_LEN) {
        return false;
    }

    _frameBuf[0] = PN532_CMD_TGSETDATA;
    memcpy(_frameBuf + 1, data, len);

    if (!sendCommandAndWaitAck(_frameBuf, len + 1, true)) {
        return false;
    }

    uint8_t statusResp[4] = { 0 };
    const int16_t respLen = readResponse(PN532_CMD_TGSETDATA, statusResp, sizeof(statusResp), PN532_TG_DATA_TIMEOUT_MS, true);
    if (respLen < 1) {
        return false;
    }

    _lastStatus = statusResp[0] & 0x3F;
    return (_lastStatus == PN532_STATUS_OK);
}

bool PN532Driver::getTargetStatus(uint8_t& outState, uint8_t& outBitRate) {
    const uint8_t cmd = PN532_CMD_TGGETTARGETSTATUS;
    if (!sendCommandAndWaitAck(&cmd, 1, true)) {
        return false;
    }

    uint8_t resp[4] = { 0 };
    const int16_t respLen = readResponse(cmd, resp, sizeof(resp), PN532_CMD_TIMEOUT_MS, true);
    if (respLen < 2) {
        return false;
    }

    outState   = resp[0];
    outBitRate = resp[1];
    return true;
}

bool PN532Driver::releaseTarget() {
    const uint8_t cmd[2] = { PN532_CMD_INRELEASE, 0x00 };
    if (!sendCommandAndWaitAck(cmd, sizeof(cmd), true)) {
        return false;
    }

    uint8_t resp[4] = { 0 };
    return readResponse(PN532_CMD_INRELEASE, resp, sizeof(resp), PN532_CMD_TIMEOUT_MS, true) >= 0;
}
