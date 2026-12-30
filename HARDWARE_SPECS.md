# Hardware Specifications - V3 Carrier PCB `Rev 4.12` & Enclosure

This document defines the V3 hardware Bill of Materials (BOM), locked `ESP32-S3 SuperMini` pinout (matching [Config.h](NHL_Goal_Light/Config.h) and Carrier PCB `Rev 4.12`), power architecture, speaker options, and V3 3D-printed enclosure summary.

For complete PCB fabrication/soldering instructions and 3D print plates, see:
- [README_V3_PCB_PRODUCTION.md](../PCB_V3/README_V3_PCB_PRODUCTION.md)
- [README_V3_BOM_SLICER_AND_BUILD_GUIDE.md](../MakerWorld/README_V3_BOM_SLICER_AND_BUILD_GUIDE.md)

---

## 1. Bill of Materials (BOM)

### Core Electronics (V3 Carrier PCB `Rev 4.12`)

| Qty | Component | Exact Spec / Model | Notes |
| :---: | :--- | :--- | :--- |
| **1** | **Custom Carrier PCB** | **V3 `Rev 4.12`** (`Ø 78.0 × 73.0 mm`, `1.6 mm` FR-4, 2-layer, `1 oz` copper) | Gerbers: [NHL_Goal_Light_Carrier_V3_Gerbers.zip](../PCB_V3/NHL_Goal_Light_Carrier_V3_Gerbers.zip); Dry-fit STL on Plate 9 |
| **1** | **Microcontroller (`U1`)** | **ESP32-S3 SuperMini** (`22.5 × 18.0 mm`, `2×9` pins, USB-C) | Mounted **components & USB-C facing UP (`+Z`)**, USB-C pointing Rear (`-Y`) |
| **1** | **I2S Amplifier (`U2`)** | **MAX98357A I2S Class-D Amp** (purple `GY-MAX98357A` breakout, `1×7`) | Digital I2S input; `JP_GAIN` selects `+6 / +9 (default) / +12 dB` |
| **1** | **Speaker** *(choose 1)* | **Option A:** `45×31 mm` boxed 4Ω 3W eared speaker<br>**Option B:** `35×25 mm` 4Ω 3W oval cavity speaker | Match with `02_V3_Pedestal_Box_Speaker` or `02_V3_Pedestal_Oval_Speaker` |
| **1** | **LED Array (`J_LED`)** | **WS2812B 24-LED** *(or 16-LED)* NeoPixel ring + optional vertical strip | Mounts on `10_LED_Deck` + `11_LED_Strip_Rod_Tower`; `J_LED` center pin labeled `DATA` via `330 Ω` `R1`; optional `J_LED_PWR` far-end `5V/GND` |
| **1** | **Schottky Diode (`D1`)** | **`DO-201AD` axial** (`1.45 mm` drills, `15.24 mm` span): **`SB540` (`5 A`)**, **`1N5822` / `SB340` (`3 A`)**, or `SB240` (`2 A`) | Silver cathode stripe to Pin 2 `K`; leave `JP_D1` open to block external `5V` USB back-feed |
| **1** | **Resistor (`R1`)** | **`330 Ω`** 1/4W axial resistor *(or `470 Ω`)* | Inline signal protection between `GPIO 4` and `J_LED DATA` |
| **1** | **Bulk Cap (`C1`)** | **`1000 µF`** `10V` or `16V` radial electrolytic (`5.0 mm` pitch, `Ø 10.2 mm` keepout, `Ø ≤ 8 mm` body rec.) | Buffers `+5V_SYS` against LED/audio current spikes; long `+` leg in top square `+` pad |
| **1** | **Logic Cap (`C2`)** | **`47 µF`** `10V` or `16V` radial electrolytic (`2.54 mm` pitch, `Ø 5 mm`) | Decouples `+3V3` rail for Wi-Fi, `GC9A01`, and MicroSD stability; long `+` leg in top square `+` pad |
| **1** | **Bench Switch (`SW1`)** | `6×6×5 mm` 4-pin through-hole tactile switch | Onboard bench-test button wired in parallel with `J_BTN` (`GPIO 9`) |
| **1** | **Power Supply (`J_PWR` / `J_PWR_TB`)** | `5V 2A–3A` adapter (`26B` USB pigtail or `26C` `Ø 8 mm` DC barrel jack) | `3A` recommended with dual LED rings + loud 3W speaker; use `J_PWR` (`2.54 mm`) **or** `J_PWR_TB` (`5.08 mm` KF301 screw terminal) |

### Optional Modules & Harnesses

| Qty | Component | Exact Spec / Model | Notes |
| :---: | :--- | :--- | :--- |
| **1** | **Round LCD (`J_LCD`)** | **GC9A01 1.28" 240×240 IPS SPI LCD** (`1×7`: `VCC,GND,SCL,SDA,DC,CS,RST`) | 7-pin panels have no hardware `BLK` pin; software RGB565 dimming + `DISPOFF/SLPIN` sleep handled by `DisplayEngine.h`; secured with `22_GC9A01_Rear_Retainer_Clip` |
| **1** | **Mini MicroSD (`U3`)** | **Compact `1×6` 3.3V-direct SPI module** (`~17.7 × 17.6 mm`, **no `AMS1117`**) | Pins L→R (slot rear): `GND, MISO, CLK, MOSI, CS, 3V3`. Set `ENABLE_MICROSD_MODULE 1` in `Config.h` when supported |
| **1** | **Rear Button (`J_BTN`)** | **`DS-316` `10 mm` momentary pushbutton** (`M10` thread + knurled nut) | Mounts into `-115°` `25_V3_DS316_Button_Insert` (or use `24` blank plug) |
| **1 set** | **Headers & Jumpers** | `2.54 mm` female headers (`2× 1×9`, `1× 1×7`, `1× 1×6`) + `KF2510` / male headers + `5.08 mm` `KF301` (`J_PWR_TB`) + `10 cm` `1×7` & `1×3` cables | Optional `2.54 mm` male headers + shunt caps for `JP_GAIN`, `JP_D1`, `JP_R1` |
| **4–8** | **M3 Fasteners** | **Heat-set:** `M3 × 5.7 OD 4.6` inserts + `M3 × 8 / 10 mm`<br>**Standalone:** `M3 × 12 mm` (PCB) / `M3 × 14 mm` (Cage) | Stepped dual-purpose bores (`Ø 4.0 mm` insert pocket / `Ø 2.75 mm` lower pilot) |

---

## 2. Microcontroller: ESP32-S3 SuperMini

The **ESP32-S3 SuperMini** (`S3FH4R2`) is the primary V3 controller:
- **Form Factor**: `22.5 × 18.0 mm`, `2×9` headers. On Carrier PCB `Rev 4.14` (`Tier 1 THT` and `Tier 2B PCBA`), `U1` mounts **components/USB-C/BOOT/RESET facing UP (`+Z`)** with USB-C pointing Rear (`-Y`) behind `02_V3`'s hidden `40.0 mm` collar service window.
- **CPU**: Dual-core Xtensa LX7 @ up to 240 MHz (`Core 0` runs `AudioEngine`, `nhlPollTask`, and the 6h GitHub OTA release check; `Core 1` runs `loop()`, `WebServer`, `ImprovSerial`, `LedEngine` + WLED UDP, and `DisplayEngine`).
- **Flash / Partition**: `4MB` Flash (`dio`, `40m` in `flash_device.sh`), USB CDC on boot enabled.
- **Onboard Peripherals**: Blue status LED on `GPIO 8` (active LOW; also wired as `LCD_PWR_EN` on Carrier PCB `Rev 4.14`) and `BOOT` button on `GPIO 0` (also acts as a backup test/AP-reset button in firmware).

---

## 3. Locked `Rev 4.14` / `Config.h` Pinout (`ESP32-S3 SuperMini`)

Every GPIO below matches [Config.h](NHL_Goal_Light/Config.h) lines 11–33 and Carrier PCB `Rev 4.14` (`Tier 1 THT` and `Tier 2B PCBA`) **1-to-1**:

| Peripheral | Signal | GPIO | Carrier PCB Destination / Notes |
| :--- | :--- | :---: | :--- |
| **MAX98357A I2S Amp** | `BCLK` | `GPIO 1` | `U2` Pin 6 (`BCLK`) |
| **MAX98357A I2S Amp** | `LRC` (`WS`) | `GPIO 2` | `U2` Pin 7 (`LRC`) |
| **MAX98357A I2S Amp** | `DIN` | `GPIO 3` | `U2` Pin 5 (`DIN`) |
| **WS2812B NeoPixels** | `DATA` (`DIN`) | `GPIO 4` | Through `330 Ω` `R1` (optional bypass `JP_R1`) $\rightarrow$ `J_LED` Pin 2 (`DATA`) |
| **GC9A01 Round LCD** | `RST` | `GPIO 5` | `J_LCD` Pin 7 (`RST`, `Y = +15.50 mm` clearing speaker wires) |
| **GC9A01 Round LCD** | `DC` | `GPIO 6` | `J_LCD` Pin 5 (`DC`) |
| **GC9A01 Round LCD** | `CS` | `GPIO 7` | `J_LCD` Pin 6 (`CS`) |
| **LCD Power / Status LED** | `PIN_STATUS_LED` / `LCD_PWR_EN` | `GPIO 8` | High-side `LCD_VCC` switch (`Q1` `2N4403` via `1 kΩ` `R_LCD_B` on Tier 1; `AO3401A` Gate on Tier 2B; `10 kΩ` `R_LCD_PU` to `+3V3`; active `LOW` = **ON**, `HIGH` = **OFF**; shared w/ onboard blue LED) |
| **Goal / Test Button** | `PIN_BUTTON` | `GPIO 9` | `J_BTN` Pin 1 + onboard `SW1` (`INPUT_PULLUP` to `GND`; `GPIO 0` `BOOT` also monitored) |
| **Mini MicroSD SPI** | `CS` | `GPIO 10` | `U3` Pin 5 (`CS`) |
| **Shared SPI Bus** | `MOSI` (`SDA`) | `GPIO 11` | `U3` Pin 4 (`MOSI`) + `J_LCD` Pin 4 (`SDA`) |
| **Shared SPI Bus** | `SCK` (`SCL`) | `GPIO 12` | `U3` Pin 3 (`CLK`) + `J_LCD` Pin 3 (`SCL`) |
| **Mini MicroSD SPI** | `MISO` | `GPIO 13` | `U3` Pin 2 (`MISO`) |
| **Power Rails** | `+5V_SYS`, `+3V3`, `GND` | - | `+5V_EXT` (`J_PWR` / `J_PWR_TB`) $\rightarrow$ `D1` (`DO-201AD`) $\rightarrow$ `+5V_SYS`; `U1` LDO supplies `+3V3` |

*(Alternative board profiles for Seeed XIAO ESP32-C3 and ESP32-WROOM-32 exist in `Config.h` and [WIRING_GUIDE.md](WIRING_GUIDE.md) for DIY non-PCB builds.)*

---

## 4. Power Architecture & Electrical Protection (`Rev 4.14`)

```text
  J_PWR / J_PWR_TB (+5V_EXT) ──► [ D1: SB540/SS54/1N5822 ] ──► +5V_SYS (≈ 4.6V)
                                        (JP_D1 open)              │
                                                                  ├──► U1 ESP32-S3 5V Pin ──► Onboard 3.3V LDO ──► +3V3 Bus
                                                                  │                                                  ├── C2 (47 µF / 2×22 µF)
                                                                  │                                                  ├── U3 Mini MicroSD (3V3)
                                                                  │                                                  └── Q1 (G8/LCD_PWR_EN) ──► J_LCD VCC + C3
                                                                  ├──► C1 (1000 µF bulk buffer)
                                                                  ├──► U2 MAX98357A VIN
                                                                  └──► J_LED & J_LED_PWR +5V (WS2812B Ring + Tower)
```

### Key Electrical Protections & Jumpers
1. **Back-Feed Isolation (`D1` + `JP_D1`)**: Keep `D1` (`Tier 1`: `SB540` `5A`, `1N5822`/`SB340` `3A`, or `SB240` `2A`; `Tier 2B`: `SS54` `5A` SMA) installed and `JP_D1` **open**. `D1` blocks external 5V at `J_PWR`/`J_PWR_TB` from back-feeding into a PC over USB-C during flashing, and its `~0.4 V` drop brings `+5V_SYS` to `~4.6 V`, giving `3.3 V` `GPIO 4` data cleaner logic-high margin for `WS2812B` LEDs.
2. **Data Ringing Protection (`R1` `330 Ω` + `JP_R1`)**: Placed in series on `GPIO 4` $\rightarrow$ `J_LED DATA`. Leave `JP_R1` open unless your LED ring/strip already includes an inline resistor.
3. **Dual-Rail Decoupling (`C1` + `C2` + `C3`)**: `C1` (`1000 µF`) stabilizes `+5V_SYS` during peak LED + speaker bursts; `C2` (`47 µF` THT or `2× 22 µF` `0805`) stabilizes `+3V3` for Wi-Fi TX bursts & MicroSD; `C3` (`100 nF`) decouples switched `LCD_VCC` at `J_LCD` Pin 1.
4. **Amp Gain Selection (`JP_GAIN`)**: Leave open for **`+9 dB`** default; bridge center `GAIN` to `6dB` (`+5V_SYS`) or `12dB` (`GND`) via a `1×3` pin header and `2.54 mm` shunt cap.
5. **Dual 5V Power Feed (`J_PWR` vs `J_PWR_TB`) & Power Supply Sizing**: Use either `J_PWR` **or** the `5.08 mm` `KF301` `J_PWR_TB` screw terminal (recommended for thicker barrel-jack wires), not both simultaneously. Use **`5 V / 4 A–5 A` Barrel Jack (`26C`)** for uncapped Ring + Tower full-white brightness (`~3.8–4.4 A`), or **`5 V / 3 A` USB-C** (`26E` planned panel mount) for Ring-only builds (`≤ 24` LEDs) / future current-limited Tower firmware. `J_LED_PWR` (`1×3`: `5V, NC, GND`) provides optional far-end 5V power injection for long LED runs.

---

## 5. Audio, Display & Speaker Architecture

### Real-Time I2S Synthesis vs. MicroSD
- **Active Default (`ENABLE_MICROSD_MODULE = 0`)**: [AudioEngine.h](NHL_Goal_Light/AudioEngine.h) runs a background FreeRTOS task on Core 0 that synthesizes multi-harmonic NHL air horns (`285/356/440 Hz`), arena buzzers (`120/360 Hz`), opponent warning tones (`195→145 Hz`), charge/victory arpeggio fanfares, a `180→1800 Hz` bench-test frequency sweep, and instant 60 ms volume chirps directly into the `MAX98357A` at `22050 Hz` 16-bit stereo I2S. No SD card or MP3 files are required.
- **Native `GC9A01` 40 MHz SPI Display (`DisplayEngine.h`)**: Drives unmodified 7-pin round 240×240 IPS displays cleanly with no `TFT_eSPI` dependency, supporting software brightness scaling (`20–255`), `0°/90°/180°/270°` rotation, horizontal mirror compensation, `DISPOFF/SLPIN` panel sleep, live scoreboards, and 4 bench-test screens.
- **Optional MicroSD Expansion (`U3`)**: Strictly 3.3V-direct compact `1×6` Mini MicroSD module (`~17.7 × 17.6 mm`, **no `AMS1117` regulator**). Firmware supports SD mount verification (`ENABLE_MICROSD_MODULE 1`); MP3/WAV playback and logo `.bin` streaming from SD are queued once the `min_spiffs` partition upgrade lands.

### V3 Speaker Options
| Option | Speaker Form Factor | Impedance / Power | Matching 3D-Printed Pedestal |
| :--- | :--- | :--- | :--- |
| **Option A** | `45 × 31 mm` boxed eared speaker | `4Ω 3W` | `02_V3_Pedestal_Box_Speaker.stl` (Plate 2) |
| **Option B** | `35 × 25 mm` oval cavity speaker | `4Ω 3W` | `02_V3_Pedestal_Oval_Speaker.stl` (Plate 3) |

Feed the 2 speaker leads upward through the PCB's `Ø 5.0 mm` pass-through hole at `(-7.0, +3.5 mm)` and land them on the `MAX98357A` `SPK+` (Red) and `SPK-` (Black) terminals (never tie either speaker wire to `GND`).

---

## 6. V3 3D-Printed Enclosure Summary

The V3 mechanical design (`CAD_V3/` and `MakerWorld/`) uses a **2-piece Lift-Off Servicing Base** with 100% support-free `.3mf` plates (`Plate_01`–`Plate_09`):
- **Stationary Pedestal (`02_V3` Box or Oval)**: Houses the speaker, Carrier PCB `Rev 4.14` (`4× M3` stepped standoffs), centered `-90°` modular power insert (`26A` blank, `26B` USB pigtail, `26C` 8 mm DC barrel jack, `26D` USB-C slotted grommet), and left `-115°` modular button insert (`25_V3_DS316_Button_Insert` or `24` blank). A hidden `40.0 mm` rear collar window gives direct access to ESP32-S3 USB-C (`BOOT`/`RESET`) and the MicroSD card slot inside a `1.8 mm` seam-hiding waist collar.
- **Lift-Off Upper Beacon (`01_V3`)**: Twists `-16°` CCW to lift off for bench servicing, leaving only two plug-in cables (`J_LCD` `1×7`, `J_LED` `1×3`) to disconnect.
- **Front Port**: Accepts either an unmodified 7-pin `GC9A01` 1.28" round LCD (`22_GC9A01_Rear_Retainer_Clip`) or snap-in medallions (`19_Blank`, `19B_Hockey_Lower_Puck`, `19C_Hockey_Center_Puck`).
- **LEDs, Dome & Cage**: `10_LED_Deck` + `11_LED_Strip_Rod_Tower` bayonet-lock inside `01_V3`; Dome (`03` Fresnel or `04` Smooth) and Cage (`05`–`09` with `09` top keeper sandwich-clamp) twist-lock clockwise onto `01_V3`.
