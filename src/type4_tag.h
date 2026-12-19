#ifndef TYPE4_TAG_H
#define TYPE4_TAG_H

#include <Arduino.h>
#include "nfc_config.h"

class Type4Tag {
public:
    Type4Tag();

    // Builds the Capability Container and NDEF URI file for the given URI.
    // Returns false if the URI is null, empty, or exceeds TYPE4_MAX_NDEF_SIZE.
    bool buildUriTag(const char* uri);

    const uint8_t* ccData() const { return _cc; }
    size_t ccSize() const { return sizeof(_cc); }

    const uint8_t* ndefFileData() const { return _ndefFile; }
    size_t ndefFileSize() const { return _ndefFileSize; }
    uint16_t ndefMessageLength() const;

    uint16_t maxLe() const { return TYPE4_MLE; }
    uint16_t maxLc() const { return TYPE4_MLC; }
    bool isWritable() const { return TYPE4_WRITE_ACCESS == 0x00; }

private:
    uint8_t _cc[15];
    uint8_t _ndefFile[TYPE4_MAX_NDEF_SIZE];
    size_t  _ndefFileSize;
};

#endif // TYPE4_TAG_H

