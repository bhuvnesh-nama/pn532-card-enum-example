# ESP32 + PN532 NFC Forum Type 4A Card Emulation Prototype

Complete PlatformIO (Arduino framework) prototype that configures an **ESP32 Dev Module** and **ELECHOUSE-style PN532 NFC module** over **VSPI** to operate in native **ISO14443A Target / Card Emulation mode** as an **NFC Forum Type 4A Tag** serving:

```text
https://example.com
```

> **Note:** This firmware implements **NFC Card Emulation (PICC / Target Mode)** using PN532 native target commands (`TgInitAsTarget`, `TgGetData`, `TgSetData`), **not** NFC Reader/Writer mode.

---

## 1. Project Structure

```text
nfc-card-emulation/
├── platformio.ini
├── include/
│   ├── nfc_config.h       # Target UID, Type 4A parameters, NDEF URI
│   └── pn532_config.h     # ESP32 VSPI pins, SPI clock/mode, timeouts
├── src/
│   ├── main.cpp           # Boot sequence, target loop, hex APDU logging
│   ├── pn532_driver.cpp   # Native PN532 SPI transport & target commands
│   ├── pn532_driver.h
│   ├── type4_tag.cpp      # Capability Container (E103) & NDEF URI (E104)
│   ├── type4_tag.h
│   ├── apdu_handler.cpp   # ISO/IEC 7816-4 & Type 4 Tag v2.0 APDU engine
│   └── apdu_handler.h
└── README.md
```

---

## 2. Exact ESP32 + PN532 Wiring (VSPI)

| PN532 Pin | ESP32 GPIO | Function / Electrical Notes |
|---|---|---|
| `SCK` | `GPIO 18` | VSPI Clock (2 MHz, Mode 0, LSB-first) |
| `MISO` | `GPIO 19` | VSPI Master-In Slave-Out |
| `MOSI` | `GPIO 23` | VSPI Master-Out Slave-In |
| `SS` | `GPIO 5` | VSPI Chip Select (active LOW) |
| `IRQ` | `GPIO 4` | Active-LOW data-ready signal from PN532 (`INPUT_PULLUP` on ESP32; SPI `STATUS_READ` fallback also active) |
| `RSTO` | **Leave Disconnected** | **Do NOT connect to an ESP32 output.** On the ELECHOUSE PN532 V3 schematic, `RSTO` connects to PN532 IC `RSTOUT_N` (reset status **output**), not `RSTPD_N` (reset input). |
| `VCC` | `3.3V` (verify board LDO) | See electrical verification note below |
| `GND` | `GND` | Common ground required |

### Electrical Verification (`VCC = 3.3V` and `RSTO`)

1. **Verify your PN532 board's 3.3V LDO regulator before powering:**
   - The NXP PN532 IC itself is strictly a **3.3V** device (`2.7V–3.6V` supply, `3.6V` absolute max on I/O).
   - Genuine ELECHOUSE PN532 V3 boards include a low-dropout 3.3V regulator (typically RT9193 or XC6206 with ~100–250 mV dropout) and series/level-shifting protection on the I/O lines. Feeding `3.3V` from the ESP32 `3V3` pin into `VCC` powers the PN532 at ~3.05–3.2V, keeping all SPI signals (`SCK`, `MOSI`, `MISO`, `SS`, `IRQ`) safely at 3.3V logic for the ESP32.
   - **Warning for clone boards:** Some third-party clones substitute an **AMS1117-3.3** regulator (~1.1V dropout). If `VCC` is fed `3.3V` through an AMS1117-3.3, the PN532 core receives only ~2.2V (under-voltage / brown-out / SPI failure). Inspect the 3-pin or 5-pin regulator marking on your PCB and measure the `3.3V` test rail with a multimeter if PN532 communication fails. Never feed 5V signals directly into ESP32 GPIOs (ESP32 GPIOs are not 5V tolerant).
2. **Do not connect `RSTO` to an ESP32 output:**
   - On ELECHOUSE PN532 V3 boards, `RSTO` is wired to `RSTOUT_N` (an output from the PN532 reset supervisor), **not** `RSTPD_N`. Driving `RSTO` from an ESP32 output pin risks bus contention. Leave `RSTO` disconnected unless you inspect your exact board schematic and confirm otherwise.

---

## 3. PN532 Physical Interface Selection (SPI Mode)

> **Important distinction:** Selecting SPI only configures the **host bus** between the ESP32 and the PN532. It does **not** enable NFC card emulation—the firmware configures card emulation separately via `TgInitAsTarget` (`0x8C`).

### ELECHOUSE PN532 V3 Switch Configuration

On the standard red ELECHOUSE PN532 V3 module, a 2-channel SMD DIP switch sets the PN532 hardware interface pins (`I0` / `I1`):

| Interface | Switch 1 (`CH1` / `SET0`) | Switch 2 (`CH2` / `SET1`) |
|---|---|---|
| HSU (UART) | `OFF` | `OFF` |
| I2C | `ON` | `OFF` |
| **SPI** | **`OFF`** | **`ON`** |

### Switch Label Orientation (`ON` vs `KE` and `1` / `2`)

- Look at the top face of the tiny 2-position SMD DIP switch:
  - One edge is printed **`ON`** (with numbers **`1`** and **`2`** on the opposite edge, and **`KE`** molded into the plastic housing — `"KE"` is the switch manufacturer mark, not a mode label).
  - Sliding a toggle **toward `ON`** puts that channel in the **`ON` (`1`)** state.
  - Sliding a toggle **away from `ON`** (toward the `1`/`2` / `KE` side) puts that channel in the **`OFF` (`0`)** state.
- For **SPI mode**:
  - **Switch 1** -> **away from `ON`** (`OFF`)
  - **Switch 2** -> **toward `ON`** (`ON`)
- **Power-cycle required:** The PN532 latches its host interface configuration (`I0`/`I1`) only during power-on / hardware reset. **Always power off the module before flipping switches, then power-cycle it afterwards.**
- **Unknown board revisions:** Some PN532 clones mount the DIP switch rotated 180°, use solder jumpers (`I0`/`I1`), or use different silkscreens. If your module does not match the ELECHOUSE V3 2-channel DIP switch layout with `ON` / `1` `2` markings, inspect the PCB table or share a clear photograph of both sides of your board rather than guessing.

---

## 4. Library Research & Selection Rationale

Before implementing the firmware, the three requested GitHub repositories were inspected directly:

1. **`elechouse/PN532`** (`https://github.com/elechouse/PN532`):
   - Includes `PN532_SPI` and `EmulateTag`.
   - **Issues found:** `PN532_SPI::begin()` calls `_spi->begin()` with no ESP32 pin arguments, uses deprecated `setDataMode()`/`setBitOrder()`/`setClockDivider()` without `SPISettings` transactions, limits `pn532_packetbuffer` to 64 bytes, sends all-zero FeliCa parameters in `TgInitAsTarget`, and `EmulateTag` contains Type 4 Tag compliance bugs (returns `90 00` blindly when `P2 != 0x0C` in `SELECT`, treats `Le=0` as 0 bytes, checks `READ BINARY` bounds against `NDEF_MAX_LENGTH` instead of actual CC/NDEF file size, and checks `bool tgSetData(...) < 0`).
2. **`Seeed-Studio/PN532`** (`https://github.com/Seeed-Studio/PN532`):
   - Shares the same `PN532_SPI` and `EmulateTag` architecture (adds the NXP AN133910 `0x01 0xFE` FeliCa prefix fix in `TgInitAsTarget`, which we incorporate), but retains the same ESP32 SPI transaction issues, 64-byte buffer cap, and `EmulateTag` APDU bugs.
3. **`adafruit/Adafruit-PN532`** (`https://github.com/adafruit/Adafruit-PN532`):
   - Uses `Adafruit_SPIDevice` cleanly, but focuses on reader/writer mode. Its experimental `AsTarget()` / `getDataTarget()` / `setDataTarget()` helpers do not implement NFC Forum Type 4 Tag or APDU handling, lack `waitready()` before SPI reads, and have open issues (e.g., #146 `setDataTarget` missing `0x8E` command byte).

### Chosen Implementation

- **Platform:** Pinned `espressif32@7.0.1` (Arduino-ESP32 v2.0.17) with the framework's built-in `SPI` library (`SPIClass` + `SPISettings`).
- **Driver & Type 4A Stack:** Clean native implementation using verified NXP PN532 UM0701-02 commands (`GetFirmwareVersion 0x02`, `SAMConfiguration 0x14`, `RFConfiguration 0x32`, `TgInitAsTarget 0x8C`, `TgGetData 0x86`, `TgSetData 0x8E`, `InRelease 0x52`) paired with a strict ISO/IEC 7816-4 & NFC Forum Type 4 Tag v2.0 APDU state machine.

---

## 5. Type 4A Capability Container & NDEF Layout

### Capability Container (`E103` — 15 bytes)

```text
00 0F 20 00 80 00 80 04 06 E1 04 01 00 00 FF
```

- `00 0F`: `CCLEN` = 15 bytes
- `20`: Mapping Version `2.0`
- `00 80`: `MLe` = 128 bytes max per `READ BINARY`
- `00 80`: `MLc` = 128 bytes max per `UPDATE BINARY`
- `04 06 E1 04 01 00 00 FF`: NDEF File Control TLV (`FID=0xE104`, max size `256` bytes, Read=`0x00` granted, Write=`0xFF` denied/read-only)

### NDEF File (`E104` — 18 bytes for `https://example.com`)

```text
00 10 D1 01 0C 55 04 65 78 61 6D 70 6C 65 2E 63 6F 6D
```

- `00 10`: `NLEN` = 16 bytes
- `D1`: Record Header (`MB=1, ME=1, CF=0, SR=1, IL=0, TNF=0x01` Well-Known)
- `01`: Type Length = 1
- `0C`: Payload Length = 12 bytes
- `55`: Type = `'U'` (URI)
- `04`: URI Identifier Code (`https://`)
- `65 78 ... 6D`: `"example.com"`

---

## 6. Build, Upload, and Monitor (Windows / PlatformIO)

Run from `nfc-card-emulation/`:

```powershell
# Compile
pio run

# Upload to ESP32 Dev Module
pio run -t upload

# Open Serial Monitor at 115200 baud
pio device monitor -b 115200
```

---

## 7. Expected Serial Monitor Output

At startup:

```text
[BOOT] ESP32 starting...
[NFC] Target URI: https://example.com
[NFC] Emulated UID: 08 12 34 56 (ISO14443-4 Type 4A)
[NFC] CC File (E103):   00 0F 20 00 80 00 80 04 06 E1 04 01 00 00 FF
[NFC] NDEF File (E104): 00 10 D1 01 0C 55 04 65 78 61 6D 70 6C 65 2E 63 6F 6D
[SPI] Initializing SPI...
[SPI] VSPI pins: SCK=18, MISO=19, MOSI=23, SS=5, IRQ=4 (RSTO disconnected)
[PN532] Checking firmware...
[PN532] Firmware detected.
[PN532] Chip=PN532, Version=1.6, Support=0x07
[PN532] Initializing target mode...
[NFC] Card emulation initialized.
[NFC] Waiting for Android phone...
```

When an Android smartphone reads the emulated Type 4A tag:

```text
[NFC] Reader activated. (Target Mode=0x08)
[APDU RX] 00 A4 04 00 07 D2 76 00 00 85 01 01 00
[APDU TX] 90 00
[APDU] SELECT NDEF APPLICATION
[APDU RX] 00 A4 00 0C 02 E1 03
[APDU TX] 90 00
[APDU] SELECT CC FILE
[APDU RX] 00 B0 00 00 0F
[APDU TX] 00 0F 20 00 80 00 80 04 06 E1 04 01 00 00 FF 90 00
[APDU] READ CC
[APDU RX] 00 A4 00 0C 02 E1 04
[APDU TX] 90 00
[APDU] SELECT NDEF FILE
[APDU RX] 00 B0 00 00 02
[APDU TX] 00 10 90 00
[APDU] READ NDEF
[APDU RX] 00 B0 00 02 10
[APDU TX] D1 01 0C 55 04 65 78 61 6D 70 6C 65 2E 63 6F 6D 90 00
[APDU] READ NDEF
[NFC] NDEF URI delivered.
[NFC] Reader released/deselected target (PN532 status=0x29).
[NFC] Waiting for Android phone...
```

---

## 8. Android Phone Testing Instructions

1. Enable **NFC** in Android Settings.
2. **Unlock** the smartphone and keep the screen awake (Android disables tag dispatch when locked).
3. Power the ESP32 + PN532 via USB from your Windows PC and open the `115200` baud Serial Monitor.
4. Hold the phone's NFC antenna (typically near the upper back / camera module, though location varies by model) **1–2 cm** above the PN532 PCB antenna. Avoid pressing the phone's metal chassis directly against the PCB traces if it detunes the RF coil.
5. Watch the Serial Monitor for `[NFC] Reader activated.` followed by the five Type 4A APDU exchanges (`SELECT NDEF APPLICATION`, `SELECT CC FILE`, `READ CC`, `SELECT NDEF FILE`, `READ NDEF`) and `[NFC] NDEF URI delivered.`.
6. Confirm the decoded URL using **NFC Tools** or **NXP TagInfo** (if supported by your device):
   - Tag type should report **ISO 14443-4 / NFC Forum Type 4 Tag**.
   - NDEF record should show **URI: `https://example.com`**.
7. Test normal Android background dispatch (with inspection apps closed) to verify Android displays a notification/sheet offering to open `https://example.com`.

### Important Android Behavioral Notes

- **OEM differences:** Samsung, Google Pixel, Xiaomi, OnePlus, and Sony devices use different NFC controllers (NXP, Broadcom, ST) and polling duty cycles. Some phones probe AID `D2 76 00 00 85 01 00` (Type 4 v1.0) before `D2 76 00 00 85 01 01` (Type 4 v2.0); this firmware correctly returns `6A 82` for v1.0 so the phone falls back to v2.0.
- **Detection != NDEF Read:** Hearing an NFC beep or seeing `[NFC] Reader activated.` only confirms ISO14443-3/4 activation. You must observe `[NFC] NDEF URI delivered.` and `90 00` APDU responses to confirm the NDEF record was actually read.
- **Valid NDEF URI != Auto-Launch Browser:** Modern Android versions generally show a tap notification or prompt ("Open link in Chrome") rather than silently launching the browser for security reasons, and foreground apps (like NFC Tools or Google Wallet) can intercept NFC dispatch.

---

## 9. Hardware & Protocol Troubleshooting

| Symptom | Root Cause & Isolation Steps |
|---|---|
| `PN532 not detected on SPI` | 1. Verify DIP switches are `CH1=OFF`, `CH2=ON` (SPI) and **power-cycle** the module.<br>2. Check `SCK=18`, `MISO=19`, `MOSI=23`, `SS=5`, `GND=GND`. Make sure `MOSI` and `MISO` are not swapped.<br>3. Measure the PN532 3.3V rail after its LDO: if your clone uses an AMS1117-3.3, `3.3V` on `VCC` will brown out (~2.2V). |
| `Firmware detected` fails intermittently | Loose breadboard jumpers, SPI wires too long (>15 cm), or insufficient 3.3V current from ESP32 dev board regulator. Shorten jumpers and add a 10 µF + 100 nF decoupling capacitor across PN532 `VCC`/`GND`. |
| `SAMConfiguration` or `TgInitAsTarget` fails | Check `IRQ` wiring on `GPIO 4` (must not be shorted to GND/3.3V). Confirm `RSTO` is disconnected. |
| Android does not detect NFC target | 1. Ensure phone screen is **unlocked** and NFC is **ON**.<br>2. Move the phone slowly across the PN532 antenna to find the phone's coil sweet spot (gap 5–20 mm).<br>3. Verify Serial Monitor shows `[NFC] Waiting for Android phone...` (not stuck in boot/retry).<br>4. Confirm `SENS_RES = 04 00`, `SEL_RES = 20`, and FeliCa `01 FE` prefix in `initAsTarget()`. |
| Target activates (`Reader activated.`) then drops (`status=0x29` or `0x27`) before APDUs | Phone dropped the RF field or timed out waiting for ISO-DEP turnaround. Keep `IRQ` connected to `GPIO 4`, avoid touching the PN532 antenna with fingers/metal, and hold the phone steady for ~1 second. |
| Android rejects APDUs (`Command rejected`) | Inspect the printed `[APDU RX]` / `[APDU TX]` hex trace. Note that a probe for Type 4 v1.0 AID (`D2 76 00 00 85 01 00`) returning `6A 82` before v2.0 (`... 01 01`) is normal. Any unexpected `CLA`/`INS`/`P1`/`P2` or out-of-bounds offset will appear in the hex log with its exact ISO7816 status word. |
| NFC Tools reads tag, but Android won't offer to open `https://example.com` | 1. Close NFC Tools / TagInfo / Wallet so foreground dispatch is inactive.<br>2. Verify NDEF File bytes match `00 10 D1 01 0C 55 04 65 78 61 6D 70 6C 65 2E 63 6F 6D` (`0x55` = URI, `0x04` = `https://`).<br>3. Check Android notification shade if silent heads-up prompts are disabled. |

