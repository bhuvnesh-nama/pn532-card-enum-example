#include <Arduino.h>
#include "nfc_config.h"
#include "pn532_config.h"
#include "pn532_driver.h"
#include "type4_tag.h"
#include "apdu_handler.h"

namespace {
PN532Driver g_pn532(SPI);
Type4Tag    g_tag;
ApduHandler g_apdu(g_tag);
bool        g_pn532Ready = false;

struct SessionStats {
    size_t apduRxCount;
    bool   selectAppSeen;
    bool   selectCcSeen;
    bool   readCcSeen;
    bool   selectNdefSeen;
    bool   readNdefSeen;
    bool   ndefDelivered;
};

void printHexLine(const char* prefix, const uint8_t* data, size_t len) {
    Serial.print(prefix);
    for (size_t i = 0; i < len; ++i) {
        if (data[i] < 0x10) {
            Serial.print('0');
        }
        Serial.print(data[i], HEX);
        if (i + 1 < len) {
            Serial.print(' ');
        }
    }
    Serial.println();
}

void logTargetActivationMode(uint8_t mode, const uint8_t* initCmd, size_t initCmdLen) {
    const uint8_t baudBits = (mode >> 4) & 0x07;
    const char* baudStr = "unknown";
    switch (baudBits) {
        case 0: baudStr = "106 kbps"; break;
        case 1: baudStr = "212 kbps"; break;
        case 2: baudStr = "424 kbps"; break;
        default: break;
    }
    const bool piccFraming = (mode & 0x08) != 0;
    const bool depMode     = (mode & 0x04) != 0;

    Serial.printf(
        "[NFC] Reader activated. (Target Mode=0x%02X: %s, PICC=%s, DEP=%s)\n",
        mode,
        baudStr,
        piccFraming ? "yes" : "no",
        depMode ? "yes" : "no"
    );

    if (initCmdLen > 0 && initCmd != nullptr) {
        Serial.printf("[PN532] InitiatorCommand in 0x8D (%u bytes): ", static_cast<unsigned>(initCmdLen));
        printHexLine("", initCmd, initCmdLen);
        if (initCmd[0] == 0xE0) {
            Serial.println("[ISO-DEP] RATS (0xE0) observed at activation.");
        }
    } else {
        Serial.println("[PN532] InitiatorCommand in 0x8D: (none)");
    }
}

bool initializeHardware() {
    Serial.println("[SPI] Initializing SPI...");
    Serial.printf(
        "[SPI] VSPI pins: SCK=%u, MISO=%u, MOSI=%u, SS=%u, IRQ=%u (RSTO disconnected)\n",
        PN532_PIN_SCK,
        PN532_PIN_MISO,
        PN532_PIN_MOSI,
        PN532_PIN_SS,
        PN532_PIN_IRQ
    );

    if (!g_pn532.begin()) {
        Serial.println("[SPI] ERROR: SPI bus initialization failed.");
        return false;
    }

    Serial.println("[PN532] Checking firmware...");
    PN532FirmwareInfo fw{};
    if (!g_pn532.getFirmwareVersion(fw)) {
        Serial.println("[PN532] ERROR: PN532 not detected on SPI.");
        Serial.println("[PN532] Verify DIP switch SPI mode (CH1=OFF, CH2=ON), power-cycle, and wiring.");
        return false;
    }

    Serial.println("[PN532] Firmware detected.");
    Serial.printf(
        "[PN532] Chip=PN5%02X, Version=%u.%u, Support=0x%02X\n",
        fw.ic, fw.ver, fw.rev, fw.support
    );

    Serial.println("[PN532] Configuring SAM and ISO14443-4 PICC parameters...");
    if (!g_pn532.configureSAM(PN532_USE_IRQ_PIN)) {
        Serial.println("[PN532] ERROR: SAMConfiguration failed.");
        return false;
    }

    // Enable fISO14443_4_PICC (0x20) + fAutomaticRATS (0x10) so PN532 handles
    // ISO14443-4 RATS/ATS and block framing automatically in TgGetData/TgSetData.
    if (!g_pn532.setParameters(PN532_TARGET_SET_PARAMETERS)) {
        Serial.println("[PN532] ERROR: SetParameters (0x12) failed.");
        return false;
    }
    Serial.printf(
        "[PN532] SetParameters=0x%02X (fAutomaticRATS=%s, fISO14443_4_PICC=%s)\n",
        PN532_TARGET_SET_PARAMETERS,
        (PN532_TARGET_SET_PARAMETERS & 0x10) ? "1" : "0",
        (PN532_TARGET_SET_PARAMETERS & 0x20) ? "1" : "0"
    );

    if (!g_pn532.setRFField(false, false)) {
        Serial.println("[PN532] ERROR: Failed to disable initiator RF field.");
        return false;
    }

    Serial.println("[NFC] Card emulation initialized.");
    return true;
}

void logApduEvent(ApduEvent event, SessionStats& stats) {
    switch (event) {
        case ApduEvent::SELECT_NDEF_APP_OK:
            stats.selectAppSeen = true;
            Serial.println("[APDU] SELECT NDEF APPLICATION -> 90 00");
            break;
        case ApduEvent::SELECT_CC_OK:
            stats.selectCcSeen = true;
            Serial.println("[APDU] SELECT CC FILE -> 90 00");
            break;
        case ApduEvent::READ_CC_OK:
            stats.readCcSeen = true;
            Serial.println("[APDU] READ CC -> OK");
            break;
        case ApduEvent::SELECT_NDEF_OK:
            stats.selectNdefSeen = true;
            Serial.println("[APDU] SELECT NDEF FILE -> 90 00");
            break;
        case ApduEvent::READ_NDEF_OK:
            stats.readNdefSeen = true;
            Serial.println("[APDU] READ NDEF -> OK");
            break;
        case ApduEvent::READ_NDEF_COMPLETE:
            stats.readNdefSeen = true;
            stats.ndefDelivered = true;
            Serial.println("[APDU] READ NDEF -> COMPLETE");
            Serial.println("[NFC] NDEF URI delivered.");
            break;
        case ApduEvent::COMMAND_REJECTED:
            Serial.println("[APDU] Command rejected with ISO7816 error status.");
            break;
        case ApduEvent::NONE:
        default:
            break;
    }
}

void logSessionSummary(const SessionStats& stats) {
    Serial.printf(
        "[DIAG] Session summary: ISO-DEP APDUs=%u, SEL_APP=%s, SEL_CC=%s, READ_CC=%s, SEL_NDEF=%s, READ_NDEF=%s, DELIVERED=%s\n",
        static_cast<unsigned>(stats.apduRxCount),
        stats.selectAppSeen ? "YES" : "NO",
        stats.selectCcSeen ? "YES" : "NO",
        stats.readCcSeen ? "YES" : "NO",
        stats.selectNdefSeen ? "YES" : "NO",
        stats.readNdefSeen ? "YES" : "NO",
        stats.ndefDelivered ? "YES" : "NO"
    );
}
} // namespace

void setup() {
    // Non-blocking UART TX ring buffer so wire logging does not stall ISO-DEP timings
    Serial.setTxBufferSize(1024);
    Serial.begin(115200);
    delay(200);

    Serial.println();
    Serial.println("[BOOT] ESP32 starting...");

    if (!g_tag.buildUriTag(NFC_TARGET_URI)) {
        Serial.println("[NFC] ERROR: Failed to construct NDEF URI record.");
        while (true) {
            delay(1000);
        }
    }

    Serial.printf("[NFC] Target URI: %s\n", NFC_TARGET_URI);
    Serial.printf(
        "[NFC] Emulated UID: 08 %02X %02X %02X (SENS_RES=%02X %02X, SEL_RES=%02X)\n",
        NFC_NFCID1[0], NFC_NFCID1[1], NFC_NFCID1[2],
        NFC_SENS_RES[0], NFC_SENS_RES[1], NFC_SEL_RES
    );
    printHexLine("[NFC] CC File (E103):   ", g_tag.ccData(), g_tag.ccSize());
    printHexLine("[NFC] NDEF File (E104): ", g_tag.ndefFileData(), g_tag.ndefFileSize());

    g_pn532Ready = initializeHardware();
}

void loop() {
    if (!g_pn532Ready) {
        delay(3000);
        g_pn532Ready = initializeHardware();
        return;
    }

    Serial.println("[NFC] Waiting for Android phone...");

    uint8_t activatedMode = 0;
    uint8_t initCmd[64] = { 0 };
    size_t initCmdLen = 0;

    if (!g_pn532.initAsTarget(NFC_NFCID1, activatedMode, initCmd, sizeof(initCmd), &initCmdLen, PN532_TARGET_INIT_POLL_MS)) {
        Serial.printf("[PN532] Target init failed/aborted (readResult=%d); re-arming...\n", g_pn532.lastReadResult());
        g_pn532.releaseTarget();
        delay(100);
        return;
    }

    logTargetActivationMode(activatedMode, initCmd, initCmdLen);
    g_apdu.resetSession();

    SessionStats stats{};
    uint8_t rxBuf[PN532_MAX_FRAME_DATA_LEN];
    uint8_t txBuf[PN532_MAX_FRAME_DATA_LEN];

    while (true) {
        size_t rxLen = 0;
        const TgRecvResult rxRes = g_pn532.tgGetData(rxBuf, sizeof(rxBuf), rxLen, PN532_TG_DATA_TIMEOUT_MS);

        if (rxRes == TgRecvResult::RELEASED_OR_DESELECTED) {
            const uint8_t st = g_pn532.lastStatusByte();
            Serial.printf(
                "[NFC] Reader released/deselected target (TgGetData status=0x%02X: %s).\n",
                st, PN532Driver::statusDescription(st)
            );
            break;
        }
        if (rxRes == TgRecvResult::TIMEOUT) {
            uint8_t tgState = 0;
            uint8_t tgBitRate = 0;
            const bool haveStatus = g_pn532.getTargetStatus(tgState, tgBitRate);
            Serial.printf(
                "[NFC] TgGetData timeout (%u ms, status=0x%02X%s",
                PN532_TG_DATA_TIMEOUT_MS,
                g_pn532.lastStatusByte(),
                haveStatus ? "" : ").\n"
            );
            if (haveStatus) {
                Serial.printf(", TgState=0x%02X, BitRate=0x%02X).\n", tgState, tgBitRate);
            }
            break;
        }
        if (rxRes != TgRecvResult::OK) {
            const uint8_t st = g_pn532.lastStatusByte();
            Serial.printf(
                "[NFC] TgGetData failed (res=%d, status=0x%02X: %s, readResult=%d).\n",
                static_cast<int>(rxRes),
                st,
                PN532Driver::statusDescription(st),
                g_pn532.lastReadResult()
            );
            break;
        }

        stats.apduRxCount++;
        Serial.printf("[APDU RX] (%u bytes): ", static_cast<unsigned>(rxLen));
        printHexLine("", rxBuf, rxLen);

        size_t txLen = 0;
        const ApduEvent evt = g_apdu.processCommand(rxBuf, rxLen, txBuf, sizeof(txBuf), txLen);

        if (!g_pn532.tgSetData(txBuf, txLen)) {
            const uint8_t st = g_pn532.lastStatusByte();
            Serial.printf(
                "[NFC] ERROR: TgSetData failed (status=0x%02X: %s, readResult=%d).\n",
                st,
                PN532Driver::statusDescription(st),
                g_pn532.lastReadResult()
            );
            break;
        }

        Serial.printf("[APDU TX] (%u bytes): ", static_cast<unsigned>(txLen));
        printHexLine("", txBuf, txLen);
        logApduEvent(evt, stats);
    }

    logSessionSummary(stats);
    g_pn532.releaseTarget();
    delay(10);
}
