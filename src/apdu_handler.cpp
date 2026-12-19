#include "apdu_handler.h"
#include <string.h>

namespace {
// ISO7816-4 Instructions
constexpr uint8_t INS_SELECT_FILE   = 0xA4;
constexpr uint8_t INS_READ_BINARY   = 0xB0;
constexpr uint8_t INS_UPDATE_BINARY = 0xD6;

// ISO7816-4 Status Words
constexpr uint16_t SW_OK                    = 0x9000;
constexpr uint16_t SW_EOF_BEFORE_LE         = 0x6282;
constexpr uint16_t SW_WRONG_LENGTH          = 0x6700;
constexpr uint16_t SW_SECURITY_NOT_SATISFIED = 0x6982;
constexpr uint16_t SW_NO_CURRENT_EF         = 0x6986;
constexpr uint16_t SW_FUNC_NOT_SUPPORTED    = 0x6A81;
constexpr uint16_t SW_FILE_NOT_FOUND        = 0x6A82;
constexpr uint16_t SW_INCORRECT_P1P2        = 0x6A86;
constexpr uint16_t SW_WRONG_P1P2            = 0x6B00;
constexpr uint16_t SW_INS_NOT_SUPPORTED     = 0x6D00;
constexpr uint16_t SW_CLA_NOT_SUPPORTED     = 0x6E00;

// NFC Forum Type 4 Tag v2.0 Application Identifier (AID)
constexpr uint8_t NDEF_TAG_APP_AID_V2[7] = { 0xD2, 0x76, 0x00, 0x00, 0x85, 0x01, 0x01 };
} // namespace

ApduHandler::ApduHandler(const Type4Tag& tag)
    : _tag(tag),
      _appSelected(false),
      _selectedFile(SelectedFile::NONE),
      _ndefDelivered(false) {
}

void ApduHandler::resetSession() {
    _appSelected = false;
    _selectedFile = SelectedFile::NONE;
    _ndefDelivered = false;
}

void ApduHandler::writeStatus(uint8_t* resp, size_t& outRespLen, uint8_t sw1, uint8_t sw2) {
    resp[0] = sw1;
    resp[1] = sw2;
    outRespLen = 2;
}

ApduEvent ApduHandler::processCommand(
    const uint8_t* cmd,
    size_t cmdLen,
    uint8_t* resp,
    size_t maxRespLen,
    size_t& outRespLen
) {
    outRespLen = 0;
    if (cmd == nullptr || resp == nullptr || maxRespLen < 2) {
        return ApduEvent::COMMAND_REJECTED;
    }

    if (cmdLen < 4) {
        writeStatus(resp, outRespLen, SW_WRONG_LENGTH >> 8, SW_WRONG_LENGTH & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    const uint8_t cla = cmd[0];
    const uint8_t ins = cmd[1];

    if (cla != 0x00) {
        writeStatus(resp, outRespLen, SW_CLA_NOT_SUPPORTED >> 8, SW_CLA_NOT_SUPPORTED & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    switch (ins) {
        case INS_SELECT_FILE:
            return handleSelect(cmd, cmdLen, resp, maxRespLen, outRespLen);
        case INS_READ_BINARY:
            return handleReadBinary(cmd, cmdLen, resp, maxRespLen, outRespLen);
        case INS_UPDATE_BINARY:
            return handleUpdateBinary(cmd, cmdLen, resp, maxRespLen, outRespLen);
        default:
            writeStatus(resp, outRespLen, SW_INS_NOT_SUPPORTED >> 8, SW_INS_NOT_SUPPORTED & 0xFF);
            return ApduEvent::COMMAND_REJECTED;
    }
}

ApduEvent ApduHandler::handleSelect(
    const uint8_t* cmd,
    size_t cmdLen,
    uint8_t* resp,
    size_t maxRespLen,
    size_t& outRespLen
) {
    (void)maxRespLen;

    if (cmdLen < 5) {
        writeStatus(resp, outRespLen, SW_WRONG_LENGTH >> 8, SW_WRONG_LENGTH & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    const uint8_t p1 = cmd[2];
    const uint8_t p2 = cmd[3];
    const uint8_t lc = cmd[4];

    // Validate short APDU framing: Case 3 (5 + Lc) or Case 4 (6 + Lc with trailing Le)
    if (cmdLen != static_cast<size_t>(5 + lc) && cmdLen != static_cast<size_t>(6 + lc)) {
        writeStatus(resp, outRespLen, SW_WRONG_LENGTH >> 8, SW_WRONG_LENGTH & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    if (p1 == 0x04) {
        // SELECT by DF Name (AID)
        if (p2 != 0x00) {
            writeStatus(resp, outRespLen, SW_INCORRECT_P1P2 >> 8, SW_INCORRECT_P1P2 & 0xFF);
            return ApduEvent::COMMAND_REJECTED;
        }

        if (lc == sizeof(NDEF_TAG_APP_AID_V2) &&
            memcmp(cmd + 5, NDEF_TAG_APP_AID_V2, sizeof(NDEF_TAG_APP_AID_V2)) == 0) {
            _appSelected = true;
            _selectedFile = SelectedFile::NONE;
            _ndefDelivered = false;
            writeStatus(resp, outRespLen, SW_OK >> 8, SW_OK & 0xFF);
            return ApduEvent::SELECT_NDEF_APP_OK;
        }

        writeStatus(resp, outRespLen, SW_FILE_NOT_FOUND >> 8, SW_FILE_NOT_FOUND & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    if (p1 == 0x00) {
        // SELECT by EF Identifier (no FCI returned: P2 must be 0x0C)
        if (!_appSelected) {
            writeStatus(resp, outRespLen, SW_FILE_NOT_FOUND >> 8, SW_FILE_NOT_FOUND & 0xFF);
            return ApduEvent::COMMAND_REJECTED;
        }

        if (p2 != 0x0C) {
            writeStatus(resp, outRespLen, SW_INCORRECT_P1P2 >> 8, SW_INCORRECT_P1P2 & 0xFF);
            return ApduEvent::COMMAND_REJECTED;
        }

        if (lc != 2) {
            writeStatus(resp, outRespLen, SW_WRONG_LENGTH >> 8, SW_WRONG_LENGTH & 0xFF);
            return ApduEvent::COMMAND_REJECTED;
        }
        // Accept Case 3 (5 + Lc) or Case 4 with Le=0x00 (some Android stacks append Le=0x00)
        if (cmdLen == static_cast<size_t>(6 + lc) && cmd[5 + lc] != 0x00) {
            writeStatus(resp, outRespLen, SW_WRONG_LENGTH >> 8, SW_WRONG_LENGTH & 0xFF);
            return ApduEvent::COMMAND_REJECTED;
        }

        const uint16_t fid = static_cast<uint16_t>((static_cast<uint16_t>(cmd[5]) << 8) | cmd[6]);
        if (fid == TYPE4_CC_FILE_ID) {
            _selectedFile = SelectedFile::CC;
            writeStatus(resp, outRespLen, SW_OK >> 8, SW_OK & 0xFF);
            return ApduEvent::SELECT_CC_OK;
        }

        if (fid == TYPE4_NDEF_FILE_ID) {
            _selectedFile = SelectedFile::NDEF;
            writeStatus(resp, outRespLen, SW_OK >> 8, SW_OK & 0xFF);
            return ApduEvent::SELECT_NDEF_OK;
        }

        writeStatus(resp, outRespLen, SW_FILE_NOT_FOUND >> 8, SW_FILE_NOT_FOUND & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    writeStatus(resp, outRespLen, SW_INCORRECT_P1P2 >> 8, SW_INCORRECT_P1P2 & 0xFF);
    return ApduEvent::COMMAND_REJECTED;
}

ApduEvent ApduHandler::handleReadBinary(
    const uint8_t* cmd,
    size_t cmdLen,
    uint8_t* resp,
    size_t maxRespLen,
    size_t& outRespLen
) {
    // Case 2 short APDU: CLA INS P1 P2 Le (5 bytes)
    if (cmdLen != 5) {
        writeStatus(resp, outRespLen, SW_WRONG_LENGTH >> 8, SW_WRONG_LENGTH & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    if (!_appSelected || _selectedFile == SelectedFile::NONE) {
        writeStatus(resp, outRespLen, SW_NO_CURRENT_EF >> 8, SW_NO_CURRENT_EF & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    const uint8_t p1 = cmd[2];
    const uint8_t p2 = cmd[3];
    if ((p1 & 0x80) != 0) {
        // Short EF Identifier encoding in P1 not used in Type 4 Tag
        writeStatus(resp, outRespLen, SW_INCORRECT_P1P2 >> 8, SW_INCORRECT_P1P2 & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    const uint16_t offset = static_cast<uint16_t>((static_cast<uint16_t>(p1) << 8) | p2);
    const uint16_t le = (cmd[4] == 0x00) ? 256 : cmd[4];

    if (le > _tag.maxLe()) {
        writeStatus(resp, outRespLen, SW_WRONG_LENGTH >> 8, SW_WRONG_LENGTH & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    const uint8_t* fileData = nullptr;
    size_t fileSize = 0;
    if (_selectedFile == SelectedFile::CC) {
        fileData = _tag.ccData();
        fileSize = _tag.ccSize();
    } else {
        fileData = _tag.ndefFileData();
        fileSize = _tag.ndefFileSize();
    }

    if (offset >= fileSize) {
        writeStatus(resp, outRespLen, SW_WRONG_P1P2 >> 8, SW_WRONG_P1P2 & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    const size_t remaining = fileSize - offset;
    const bool eofReached = (le > remaining);
    const size_t bytesToCopy = eofReached ? remaining : le;

    if ((bytesToCopy + 2) > maxRespLen) {
        writeStatus(resp, outRespLen, SW_WRONG_LENGTH >> 8, SW_WRONG_LENGTH & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    memcpy(resp, fileData + offset, bytesToCopy);
    if (eofReached) {
        resp[bytesToCopy]     = SW_EOF_BEFORE_LE >> 8;
        resp[bytesToCopy + 1] = SW_EOF_BEFORE_LE & 0xFF;
    } else {
        resp[bytesToCopy]     = SW_OK >> 8;
        resp[bytesToCopy + 1] = SW_OK & 0xFF;
    }
    outRespLen = bytesToCopy + 2;

    if (_selectedFile == SelectedFile::CC) {
        return ApduEvent::READ_CC_OK;
    }

    // Track whether the NDEF payload itself (beyond the 2-byte NLEN header) has been completely read
    if (!_ndefDelivered && fileSize > 2 && (offset + bytesToCopy) >= fileSize) {
        _ndefDelivered = true;
        return ApduEvent::READ_NDEF_COMPLETE;
    }

    return ApduEvent::READ_NDEF_OK;
}

ApduEvent ApduHandler::handleUpdateBinary(
    const uint8_t* cmd,
    size_t cmdLen,
    uint8_t* resp,
    size_t maxRespLen,
    size_t& outRespLen
) {
    (void)cmd;
    (void)cmdLen;
    (void)maxRespLen;

    if (!_appSelected || _selectedFile == SelectedFile::NONE) {
        writeStatus(resp, outRespLen, SW_NO_CURRENT_EF >> 8, SW_NO_CURRENT_EF & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    if (!_tag.isWritable()) {
        writeStatus(resp, outRespLen, SW_SECURITY_NOT_SATISFIED >> 8, SW_SECURITY_NOT_SATISFIED & 0xFF);
        return ApduEvent::COMMAND_REJECTED;
    }

    writeStatus(resp, outRespLen, SW_FUNC_NOT_SUPPORTED >> 8, SW_FUNC_NOT_SUPPORTED & 0xFF);
    return ApduEvent::COMMAND_REJECTED;
}

