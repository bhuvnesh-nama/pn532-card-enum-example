#ifndef APDU_HANDLER_H
#define APDU_HANDLER_H

#include <Arduino.h>
#include "type4_tag.h"

enum class ApduEvent : uint8_t {
    NONE = 0,
    SELECT_NDEF_APP_OK,
    SELECT_CC_OK,
    READ_CC_OK,
    SELECT_NDEF_OK,
    READ_NDEF_OK,
    READ_NDEF_COMPLETE,
    COMMAND_REJECTED
};

class ApduHandler {
public:
    explicit ApduHandler(const Type4Tag& tag);

    void resetSession();

    // Processes an incoming ISO7816-4 C-APDU and produces the R-APDU (data + SW1 SW2).
    ApduEvent processCommand(
        const uint8_t* cmd,
        size_t cmdLen,
        uint8_t* resp,
        size_t maxRespLen,
        size_t& outRespLen
    );

private:
    enum class SelectedFile : uint8_t {
        NONE = 0,
        CC,
        NDEF
    };

    static void writeStatus(uint8_t* resp, size_t& outRespLen, uint8_t sw1, uint8_t sw2);

    ApduEvent handleSelect(const uint8_t* cmd, size_t cmdLen, uint8_t* resp, size_t maxRespLen, size_t& outRespLen);
    ApduEvent handleReadBinary(const uint8_t* cmd, size_t cmdLen, uint8_t* resp, size_t maxRespLen, size_t& outRespLen);
    ApduEvent handleUpdateBinary(const uint8_t* cmd, size_t cmdLen, uint8_t* resp, size_t maxRespLen, size_t& outRespLen);

    const Type4Tag& _tag;
    bool _appSelected;
    SelectedFile _selectedFile;
    bool _ndefDelivered;
};

#endif // APDU_HANDLER_H

