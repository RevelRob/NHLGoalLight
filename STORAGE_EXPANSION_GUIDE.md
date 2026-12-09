# Storage Expansion & 4MB Partition Roadmap (`Rev 4.12` / `v1.1.0.34-beta`)

This guide covers storage expansion on **Revel NHL Goal Light V3** for custom team goal horns, sirens, victory fanfares, round display graphics, and `4MB` ESP32-S3 SuperMini OTA partition sizing.

---

## 1. Storage Comparison Overview

| Method | Usable Capacity | Remote Wi-Fi Downloads? | Extra Hardware Needed | Status in `v1.1.0.34-beta` |
| :--- | :--- | :--- | :--- | :--- |
| **Built-In I2S Harmonic Synth** *(Default)* | 0 bytes external | N/A (Synthesized real-time) | None (`MAX98357A` only) | **Active** (`ENABLE_MICROSD_MODULE 0`) |
| **Mini MicroSD SPI Module (`U3`)** *(V3 PCB)* | **4 GB – 32 GB** (`FAT32`) | **Planned** (ESP32 writes to SD over Wi-Fi) | `1×6` **3.3V-direct** Mini MicroSD module + card | **Hardware wired & `SD.begin()` supported**; MP3/WAV & logo `.bin` streaming unlocked by `min_spiffs` |
| **ESP32-S3 16MB Flash (`LittleFS`)** | **10 MB – 12 MB** | **Planned** | 16MB Flash ESP32-S3 variant | Planned (standard SuperMini `S3FH4R2` is 4MB Flash) |

---

## 2. `4MB` Flash Partition Roadmap (`default` vs. `min_spiffs`)

Standard **ESP32-S3 SuperMini (`S3FH4R2`)** modules ship with **`4 MB`** of flash memory partitioned across two Over-the-Air (OTA) slots:

| Partition Scheme | App Slot Size (`ota_0` / `ota_1`) | `v1.1.0.34-beta` Usage | Notes |
| :--- | :---: | :---: | :--- |
| **`default` (`4M`)** *(Legacy ≤ `v1.1.0.33-beta`)* | `1,310,720 B` (`1.25 MB`) × 2 | `~98.7%` (`~16.7 KB` free) | Legacy ceiling; Web Portal System tab warns users to run a 1-time USB Web Flash (NVS preserved) |
| **`min_spiffs` (`4M`)** *(Active `v1.1.0.34-beta+`)* | `1,966,080 B` (`1.9 MB`) × 2 | **`1,293,603 B` (`65%`, `672,477 B` / `~656.7 KB` free)** | Preserves `nvs` (`0x9000`); unlocks MicroSD MP3/asset support & Home Assistant MQTT before `v1.2.0` Stable |

---

## 3. V3 Mini MicroSD Module (`U3` on Carrier PCB `Rev 4.12`)

The V3 Carrier PCB `Rev 4.12` includes a dedicated `1×6` female socket (`U3`) at `Y = -2.0 mm` positioned right behind the pedestal's hidden `40.0 mm` rear service window (with `+7.5 mm` inserted microSD card clearance).

### Hardware Requirements
- **Module Type**: Compact **`1×6` 3.3V-direct Mini MicroSD SPI breakout** (`~17.7 × 17.6 mm`) **without** an onboard `AMS1117` 5V-to-3.3V regulator.
- **Exact `U3` Pin Order** (looking top-down `+Z`, L→R with card slot facing Rear `-Y`):
  1. `GND` (`GND`)
  2. `MISO` (`GPIO 13`)
  3. `CLK` (`GPIO 12`)
  4. `MOSI` (`GPIO 11`)
  5. `CS` (`GPIO 10`)
  6. `3V3` (`+3V3` Square Pad)
- **Card Format**: Any MicroSD or MicroSDHC card (`≤ 32 GB`) formatted as **FAT32**.

> [!CAUTION]
> Confirm your Mini MicroSD breakout has **no onboard `AMS1117` regulator** and accepts direct `3.3V` logic/power before plugging into `U3`.

### Current Firmware Behavior (`AudioEngine.h` & `Config.h`)
- In [Config.h](NHL_Goal_Light/Config.h) line 23, `#define ENABLE_MICROSD_MODULE 0` is the default so the firmware uses the lean real-time I2S synthesizer (saving ~75 KB flash).
- Setting `#define ENABLE_MICROSD_MODULE 1` initializes the SPI bus (`GPIO 12/13/11/10`) and calls `SD.begin(PIN_SD_CS)` in [AudioEngine.h](NHL_Goal_Light/AudioEngine.h). Audio playback currently still uses the built-in I2S harmonic synthesizer until the planned SD MP3/WAV streaming decoder is added.

---

## 4. Shared SPI Bus & Complete Pin Budget (`ESP32-S3 SuperMini` `Rev 4.12`)

The **Mini MicroSD (`U3`)** and the **GC9A01 Round LCD (`J_LCD`)** share the hardware SPI bus (`SCK` + `MOSI`) with separate Chip Select (`CS`) pins:

```mermaid
flowchart LR
    subgraph ESP32 ["ESP32-S3 SuperMini (U1)"]
        SCK["GPIO 12 (SPI SCK)"]
        MOSI["GPIO 11 (SPI MOSI)"]
        MISO["GPIO 13 (SPI MISO)"]
        CS_SD["GPIO 10 (SD CS)"]
        CS_LCD["GPIO 7 (LCD CS)"]
    end

    subgraph Peripherals ["Shared SPI Peripherals (PCB Rev 4.12)"]
        SD["U3: Mini MicroSD (3.3V)"]
        LCD["J_LCD: GC9A01 Round LCD (3.3V)"]
    end

    SCK ===>|Shared Clock| SD
    SCK ===>|Shared Clock| LCD
    MOSI ===>|Shared Data Out| SD
    MOSI ===>|Shared Data Out| LCD
    MISO <===|Data from Card| SD
    CS_SD --->|Enable SD| SD
    CS_LCD --->|Enable LCD| LCD
```

### Complete `Rev 4.12` Pin Budget (Matches `Config.h` 1-to-1)

| Peripheral | Signal | GPIO | Function |
| :--- | :--- | :---: | :--- |
| **MAX98357A I2S** | `BCLK` | `GPIO 1` | Audio Bit Clock |
| **MAX98357A I2S** | `LRC` (`WS`) | `GPIO 2` | Audio Word Select |
| **MAX98357A I2S** | `DIN` | `GPIO 3` | Audio Serial Data (`PIN_I2S_DOUT`) |
| **WS2812B LEDs** | `DATA` (`DIN`) | `GPIO 4` | Addressable LED Data (via `330 Ω` `R1` to `J_LED DATA`) |
| **GC9A01 Round LCD** | `RST` | `GPIO 5` | Display Hardware Reset |
| **GC9A01 Round LCD** | `DC` | `GPIO 6` | Display Data / Command |
| **GC9A01 Round LCD** | `CS` | `GPIO 7` | Active-low Display Chip Select |
| **Onboard Blue LED** | `STATUS` | `GPIO 8` | SuperMini onboard status LED (active LOW, NC on PCB) |
| **Pushbutton** | `BTN` | `GPIO 9` | `J_BTN` (`DS-316`) + onboard `SW1` (`INPUT_PULLUP`) |
| **Mini MicroSD** | `CS` | `GPIO 10` | Active-low SD Card Chip Select |
| **Shared SPI Bus** | `MOSI` (`SDA`) | `GPIO 11` | Data Out for **both** MicroSD & GC9A01 |
| **Shared SPI Bus** | `SCK` (`SCL`) | `GPIO 12` | Clock for **both** MicroSD & GC9A01 |
| **Mini MicroSD** | `MISO` | `GPIO 13` | Data In from SD Card |

---

## 5. Optional: 16MB Onboard Flash Partitioning (Custom ESP32-S3 Boards)

Standard `ESP32-S3 SuperMini` (`S3FH4R2`) boards ship with **4MB** Flash (see [WEB_FLASHER_GUIDE.md](WEB_FLASHER_GUIDE.md)). If you use a custom **16MB Flash** ESP32-S3 module and want `LittleFS` audio storage without an SD card, you can allocate ~11.75 MB for `LittleFS`:

```csv
# Name,   Type, SubType, Offset,   Size,     Flags
nvs,      data, nvs,     0x9000,   0x5000,
otadata,  data, ota,     0xe000,   0x2000,
app0,     app,  ota_0,   0x10000,  0x200000, # 2MB Firmware
app1,     app,  ota_1,   0x210000, 0x200000, # 2MB OTA Update
spiffs,   data, spiffs,  0x410000, 0xBC0000, # 11.75 MB LittleFS Storage
```

---

## 6. Summary & Recommendation

1. **Out-of-the-Box Today**: Compile and flash [NHL_Goal_Light.ino](NHL_Goal_Light/NHL_Goal_Light.ino) with `ENABLE_MICROSD_MODULE 0` — the built-in `MAX98357A` I2S synthesizer plays goal horns, arena buzzers, and victory fanfares immediately with zero external storage files needed.
2. **Future Custom Team Horns & LCD Logos**: Populate `U3` with a 3.3V-direct `1×6` Mini MicroSD module and a `FAT32` microSD card (`≤ 32 GB`) — the V3 Carrier PCB `Rev 4.12` and Pedestal rear service window are already wired and mechanically cleared for it.
