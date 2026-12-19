#include "type4_tag.h"
#include <string.h>

namespace {
struct UriPrefixEntry {
    uint8_t code;
    const char* prefix;
    size_t len;
};

// NFC Forum RTD-URI 1.0 Table 3 identifier codes (subset for common web URIs)
constexpr UriPrefixEntry URI_PREFIXES[] = {
    { 0x01, "http://www.",  11 },
    { 0x02, "https://www.", 12 },
    { 0x03, "http://",       7 },
    { 0x04, "https://",      8 }
};
} // namespace

Type4Tag::Type4Tag() : _ndefFileSize(2) {
    memset(_ndefFile, 0, sizeof(_ndefFile));

    // Capability Container (NFC Forum Type 4 Tag v2.0, 15 bytes = 0x000F)
    _cc[0]  = 0x00;
    _cc[1]  = 0x0F;                                             // CCLEN = 15 bytes
    _cc[2]  = TYPE4_MAPPING_VERSION;                            // Mapping version 2.0 (0x20)
    _cc[3]  = static_cast<uint8_t>((TYPE4_MLE >> 8) & 0xFF);    // MLe MSB
    _cc[4]  = static_cast<uint8_t>(TYPE4_MLE & 0xFF);           // MLe LSB
    _cc[5]  = static_cast<uint8_t>((TYPE4_MLC >> 8) & 0xFF);    // MLc MSB
    _cc[6]  = static_cast<uint8_t>(TYPE4_MLC & 0xFF);           // MLc LSB

    // NDEF File Control TLV (T=0x04, L=0x06)
    _cc[7]  = 0x04;                                             // T: NDEF File Control TLV
    _cc[8]  = 0x06;                                             // L: 6 bytes
    _cc[9]  = static_cast<uint8_t>((TYPE4_NDEF_FILE_ID >> 8) & 0xFF);
    _cc[10] = static_cast<uint8_t>(TYPE4_NDEF_FILE_ID & 0xFF);  // FID: 0xE104
    _cc[11] = static_cast<uint8_t>((TYPE4_MAX_NDEF_SIZE >> 8) & 0xFF);
    _cc[12] = static_cast<uint8_t>(TYPE4_MAX_NDEF_SIZE & 0xFF); // Max NDEF file size
    _cc[13] = TYPE4_READ_ACCESS;                                // Read access (0x00 = granted)
    _cc[14] = TYPE4_WRITE_ACCESS;                               // Write access (0xFF = denied)
}

bool Type4Tag::buildUriTag(const char* uri) {
    if (uri == nullptr || uri[0] == '\0') {
        return false;
    }

    uint8_t prefixCode = 0x00;
    const char* suffix = uri;

    for (size_t i = 0; i < (sizeof(URI_PREFIXES) / sizeof(URI_PREFIXES[0])); ++i) {
        if (strncmp(uri, URI_PREFIXES[i].prefix, URI_PREFIXES[i].len) == 0) {
            prefixCode = URI_PREFIXES[i].code;
            suffix = uri + URI_PREFIXES[i].len;
            break;
        }
    }

    const size_t suffixLen = strlen(suffix);
    const size_t payloadLen = 1 + suffixLen; // 1 byte URI identifier code + URI suffix
    if (payloadLen > 255) {
        // Short Record (SR=1) supports 1-byte payload length
        return false;
    }

    // NDEF Record header (4 bytes) + payloadLen
    const size_t ndefMsgLen = 4 + payloadLen;
    if ((2 + ndefMsgLen) > sizeof(_ndefFile)) {
        return false;
    }

    // 2-byte big-endian NLEN field
    _ndefFile[0] = static_cast<uint8_t>((ndefMsgLen >> 8) & 0xFF);
    _ndefFile[1] = static_cast<uint8_t>(ndefMsgLen & 0xFF);

    // NDEF URI Record:
    //   0xD1 = MB(1) | ME(1) | CF(0) | SR(1) | IL(0) | TNF(001 = Well-Known)
    //   0x01 = Type Length = 1
    //   payloadLen = 1 + suffixLen
    //   0x55 = 'U' (URI RTD)
    //   prefixCode = URI identifier code
    _ndefFile[2] = 0xD1;
    _ndefFile[3] = 0x01;
    _ndefFile[4] = static_cast<uint8_t>(payloadLen);
    _ndefFile[5] = 0x55;
    _ndefFile[6] = prefixCode;
    if (suffixLen > 0) {
        memcpy(&_ndefFile[7], suffix, suffixLen);
    }

    _ndefFileSize = 2 + ndefMsgLen;
    return true;
}

uint16_t Type4Tag::ndefMessageLength() const {
    return static_cast<uint16_t>((static_cast<uint16_t>(_ndefFile[0]) << 8) | _ndefFile[1]);
}

