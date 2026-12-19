#ifndef NFC_CONFIG_H
#define NFC_CONFIG_H

#include <Arduino.h>

// ============================================================================
// NFC Forum Type 4A Target & NDEF URI Configuration
// ============================================================================

// Target URI to expose to Android smartphone
constexpr const char* NFC_TARGET_URI = "https://example.com";

// ISO14443A Target Parameters for TgInitAsTarget (0x8C)
// Mode: 0x05 = Passive only (0x01) | PICC only (0x04)
constexpr uint8_t NFC_TARGET_MODE = 0x05;

// SENS_RES (ATQA): 0x04 0x00 (ISO14443A Type 4A)
constexpr uint8_t NFC_SENS_RES[2] = { 0x04, 0x00 };

// 3-byte NFCID1t (PN532 prepends 0x08 automatically -> 4-byte UID 08:12:34:56)
constexpr uint8_t NFC_NFCID1[3] = { 0x12, 0x34, 0x56 };

// SEL_RES (SAK): 0x20 = ISO/IEC 14443-4 compliant PICC (not NFC-DEP)
constexpr uint8_t NFC_SEL_RES = 0x20;

// NFC Forum Type 4 Tag v2.0 Parameters
constexpr uint8_t  TYPE4_MAPPING_VERSION = 0x20;    // Version 2.0
constexpr uint16_t TYPE4_MLE             = 0x0080;  // Max R-APDU data bytes (128)
constexpr uint16_t TYPE4_MLC             = 0x0080;  // Max C-APDU data bytes (128)

constexpr uint16_t TYPE4_CC_FILE_ID      = 0xE103;  // Capability Container FID
constexpr uint16_t TYPE4_NDEF_FILE_ID    = 0xE104;  // NDEF File FID
constexpr uint16_t TYPE4_MAX_NDEF_SIZE   = 256;     // Max NDEF file size incl. 2B NLEN

// Access conditions (0x00 = granted without security, 0xFF = denied/read-only)
constexpr uint8_t TYPE4_READ_ACCESS      = 0x00;
constexpr uint8_t TYPE4_WRITE_ACCESS     = 0xFF;

#endif // NFC_CONFIG_H

