#ifndef PN532_CONFIG_H
#define PN532_CONFIG_H

#include <Arduino.h>
#include <SPI.h>

// ============================================================================
// ESP32 VSPI Pin Configuration for PN532 (SPI Mode)
// ============================================================================
// PN532 Module Pin  ->  ESP32 GPIO
//   SCK             ->  GPIO 18 (VSPI SCK)
//   MISO            ->  GPIO 19 (VSPI MISO)
//   MOSI            ->  GPIO 23 (VSPI MOSI)
//   SS              ->  GPIO 5  (VSPI CS)
//   IRQ             ->  GPIO 4  (Active-LOW data ready from PN532)
//   RSTO            ->  DISCONNECTED (RSTOUT_N is an output on PN532 IC)
//   VCC             ->  3.3V (verify module LDO dropout supports 3.3V input)
//   GND             ->  GND (common ground)
// ============================================================================

constexpr uint8_t PN532_PIN_SCK  = 18;
constexpr uint8_t PN532_PIN_MISO = 19;
constexpr uint8_t PN532_PIN_MOSI = 23;
constexpr uint8_t PN532_PIN_SS   = 5;
constexpr uint8_t PN532_PIN_IRQ  = 4;

// Enable hardware IRQ pin assistance (with SPI STATUS_READ verification)
constexpr bool PN532_USE_IRQ_PIN = true;

// Enable hex wire-level logging for PN532 target-mode commands and responses
constexpr bool PN532_DEBUG_WIRE_LOG = true;

// SetParameters (0x12) flags for ISO/IEC 14443-4 PICC target emulation:
//   0x10 = fAutomaticRATS (auto RATS in PCD; standard default)
//   0x20 = fISO14443_4_PICC (enables PN532 hardware ISO/IEC 14443-4 PICC handling:
//          auto-replies ATS to RATS and exposes ISO-DEP APDUs via TgGetData/TgSetData)
constexpr uint8_t PN532_TARGET_SET_PARAMETERS = 0x30;

// SPI bus parameters (PN532 datasheet max is 5 MHz, LSB first, Mode 0)
constexpr uint32_t PN532_SPI_CLOCK_HZ = 2000000UL;
constexpr uint8_t  PN532_SPI_BIT_ORDER = LSBFIRST;
constexpr uint8_t  PN532_SPI_DATA_MODE = SPI_MODE0;

// Frame and timing limits (NXP PN532 User Manual UM0701-02)
constexpr size_t   PN532_MAX_FRAME_DATA_LEN   = 254;   // Max PD bytes in normal frame
constexpr uint16_t PN532_ACK_TIMEOUT_MS       = 100;   // Max wait for ACK frame
constexpr uint16_t PN532_CMD_TIMEOUT_MS       = 1000;  // Standard command response timeout
constexpr uint16_t PN532_TARGET_INIT_POLL_MS  = 0;     // 0 = wait indefinitely for RF reader
constexpr uint16_t PN532_TG_DATA_TIMEOUT_MS   = 3000;  // Wait for next APDU from reader

#endif // PN532_CONFIG_H

