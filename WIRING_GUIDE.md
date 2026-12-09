# NHL Goal Light — Hardware Wiring Guide & Schematic

This guide covers both the **recommended V3 Carrier PCB (`Rev 4.12`) plug-in wiring** and the **DIY hand-wired / Y-splice alternative** for connecting compatible ESP32 boards to the **MAX98357A I2S Amplifier**, **3W Speaker**, **Mini MicroSD SPI Reader**, **GC9A01 1.28" Round Display**, **WS2812B LEDs**, and **Pushbutton**.

> [!NOTE]
> All GPIO numbers in this guide match [Config.h](NHL_Goal_Light/Config.h), [README_V3_PCB_PRODUCTION.md](../PCB_V3/README_V3_PCB_PRODUCTION.md), and the V3 build guide [README_V3_BOM_SLICER_AND_BUILD_GUIDE.md](../MakerWorld/README_V3_BOM_SLICER_AND_BUILD_GUIDE.md).

---

## 1. Visual Wiring Schematic & Multi-Board Chart

![NHL Goal Light Complete Hardware Wiring Schematic](nhl_goal_light_wiring_diagram.png)

### Compatible ESP32 Board Pinout Chart (DIY Reference)

![Compatible ESP32 Boards Pinout Comparison Chart](esp32_multi_board_pinout_chart.png)

---

## 2. Recommended Path: V3 Carrier PCB `Rev 4.12` (Zero Y-Splices)

When building with the custom **`Rev 4.12` Carrier PCB** (`Ø 78.0 × 73.0 mm`), all power buses, shared SPI traces (`SCK`/`MOSI`), `330 Ω` LED resistor (`R1`), `DO-201AD` protection diode (`D1`), and filter caps (`C1`/`C2`) are routed on the PCB:

1. **Socketed Modules (Top `+Z` Female Headers)**:
   - **`U1` (`2×9`) — ESP32-S3 SuperMini**: Insert **components, USB-C, BOOT, and RESET facing UP (`+Z`)** with USB-C pointing Rear (`-Y`) toward `02_V3`'s hidden `40.0 mm` service window. *(PCB `U1` silkscreen is rotated `180°` to read upright alongside the board.)*
   - **`U2` (`1×7`) — MAX98357A I2S Amp**: Components facing UP (`+Z`), green speaker terminal facing Right (`+X`). `JP_GAIN` defaults to **`+9 dB`** open (or install a `1×3` header + `2.54 mm` jumper cap for `+6 dB` to `+5V_SYS` or `+12 dB` to `GND`).
   - **`U3` (`1×6`) — Mini MicroSD SPI Reader**: **Strictly 3.3V-direct modules only (no `AMS1117` regulator)**, card slot facing Rear (`-Y`), pins L→R: `GND, MISO (G13), CLK (G12), MOSI (G11), CS (G10), 3V3`.
2. **Passives & Onboard Test Switch**:
   - **`D1` (`DO-201AD` `15.24 mm` span, `1.45 mm` drills)**: Fits **`SB540` (`5 A`)**, **`1N5822` / `SB340` (`3 A`)**, or `SB240` (`2 A`). Match silver cathode stripe to Pin 2 `K` and leave **`JP_D1` open** so external `5V` never back-feeds into PC USB-C.
   - **`R1` (`330 Ω`)**: In series between `GPIO 4` and `J_LED DATA`. Leave **`JP_R1` open** unless your LED strip already includes an inline resistor.
   - **`C1` (`1000 µF`, `Ø 10.2 mm` keepout) & `C2` (`47 µF`)**: Both share the same polarity — **long `+` leg into the top square `+` pad**, striped `-` leg into the bottom round `-` pad, pushed flush (`Z_max ≤ 36.6 mm`).
   - **`SW1`**: `6×6×5 mm` tactile switch wired in parallel with `J_BTN` (`GPIO 9`).
3. **Quick-Disconnect Harnesses (`2.54 mm` / `KF2510` / `5.08 mm` `KF301`)**:
   - **`J_PWR` (`1×2`, `2.54 mm`: `5V`, `GND`) or `J_PWR_TB` (`1×2`, `5.08 mm` KF301: `+`, `-`)**: Parallel 5V power inputs connecting to the centered `-90.0°` rear power insert (`26B` USB pigtail or `26C` `8 mm` DC barrel jack). Use **one** power connector (not both simultaneously) and verify `+5V` polarity.
   - **`J_BTN` (`1×2`: `BTN G9`, `GND`)**: Connects to the left-angled `-115.0°` rear `DS-316` `10 mm` momentary pushbutton (`25_V3_DS316_Button_Insert`).
   - **Speaker Leads**: Route upward from `02_V3` speaker cradle through the PCB's `Ø 5.0 mm` pass-through hole at `(-7.0, +3.5 mm)` to `MAX98357A` `SPK+` (Red) and `SPK-` (Black).
   - **`J_LCD` (`1×7`: `VCC, GND, SCL, SDA, DC, CS, RST`)**: Straight **1-to-1** `10 cm` 7-pin F-F `26 AWG` ribbon to the `GC9A01` in `01_V3` (no Y-splices required). *(7-pin `GC9A01` modules have no `BLK` pin; `DisplayEngine.h` handles dimming and sleep over SPI.)*
   - **`J_LED` (`1×3`: `5V, DATA, GND`) & `J_LED_PWR` (`1×3`: `5V, NC, GND`)**: `10 cm` 3-pin cable up into `10_LED_Deck` (`WS2812B` ring + optional `11_LED_Strip_Rod_Tower`). `J_LED_PWR` provides optional far-end 5V power injection (`KF2510`-cleared).

---

## 3. System Connection Architecture (Mermaid Schematic)

```mermaid
flowchart LR
    PWR["5V 2A-3A Supply (J_PWR / J_PWR_TB / USB-C)"] -->|"+5V -> D1 Schottky -> +5V_SYS"| ESP["ESP32 Controller<br/>(S3 SuperMini / XIAO / WROOM-32)"]
    PWR -->|"+5V_SYS"| AMP["MAX98357A<br/>I2S Class-D Amp"]
    PWR -->|"+5V_SYS + 1000µF C1"| LED["WS2812B LED Ring<br/>+ Tower Strip"]
    PWR -.->|"5V (Std SD w/ LDO only)"| SD["MicroSD SPI Reader"]

    ESP -->|"+3V3 + 47µF C2"| LCD["GC9A01 1.28&quot; Round LCD<br/>(VCC 3V3, 7-Pin)"]
    ESP -.->|"+3V3 (V3 Mini SD U3)"| SD

    ESP -->|"BCLK (G1) / LRC (G2) / DIN (G3)"| AMP
    AMP -->|"SPK+ Red / SPK- Black"| SPK["3W 4Ω Box or Oval<br/>Speaker"]

    ESP -->|"Shared SCK (G12) & MOSI (G11)"| SD
    ESP -->|"Shared SCK (G12) & MOSI (G11)"| LCD
    ESP -->|"SD CS (G10) + SD MISO (G13)"| SD
    ESP -->|"LCD CS (G7) + DC (G6) + RST (G5)"| LCD

    ESP -->|"330Ω R1 (G4) -> J_LED DATA"| LED
    BTN["DS-316 / SW1 Pushbutton"] -->|"INPUT_PULLUP to GND (G9)"| ESP
```

---

## 4. DIY / No-PCB Hand-Wired Pinout Table (All Compatible ESP32 Boards)

If you are hand-wiring without the V3 Carrier PCB, choose the column matching your microcontroller in [Config.h](NHL_Goal_Light/Config.h):

| Peripheral & Pin | **ESP32-S3 SuperMini**<br/>*(V3 Standard)* | **ESP32-S3-DevKitC-1** | **Seeed XIAO ESP32-C3** | **ESP32-WROOM-32 30-Pin** | Wire / Notes |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **MAX98357A `VIN`** | `5V` | `5V` | `5V` | `VIN` (`5V`) | 5V Power rail |
| **MAX98357A `GND`** | `GND` | `GND` | `GND` | `GND` | Common Ground |
| **MAX98357A `BCLK`** | `GPIO 1` | `GPIO 1` | `D7` (`GPIO 21`) | `GPIO 26` | I2S Bit Clock |
| **MAX98357A `LRC`** | `GPIO 2` | `GPIO 2` | `D6` (`GPIO 20`) | `GPIO 25` | I2S Word Select (`WS`) |
| **MAX98357A `DIN`** | `GPIO 3` | `GPIO 3` | `D8` (`GPIO 8`) | `GPIO 22` | I2S Audio Data (`PIN_I2S_DOUT`) |
| **MAX98357A `GAIN`/`SD`**| Unconnected | Unconnected | Unconnected | Unconnected | Default `+9dB` gain, mono downmix |
| **Speaker `+` / `-`** | Amp `SPK+` / `SPK-` | Amp `SPK+` / `SPK-` | Amp `SPK+` / `SPK-` | Amp `SPK+` / `SPK-` | 4Ω or 8Ω, 3W speaker |
| **MicroSD `VCC`** | `3V3` (Mini) / `5V` (Std) | `3V3` (Mini) / `5V` (Std) | `3V3` (Mini) / `5V` (Std) | `3V3` (Mini) / `5V` (Std) | See [3.3V vs 5V Rules](#6-important-electrical-notes--gotchas) |
| **MicroSD `GND`** | `GND` | `GND` | `GND` | `GND` | Common Ground |
| **MicroSD `CS`** | `GPIO 10` | `GPIO 10` | `D2` (`GPIO 4`) | `GPIO 5` | Dedicated SD Chip Select |
| **MicroSD `MOSI` (`DI`)** | `GPIO 11` *(Shared)* | `GPIO 11` *(Shared)* | `D10` (`GPIO 10`, *Shared*) | `GPIO 23` *(Shared)* | **Y-splice with GC9A01 `SDA`** |
| **MicroSD `SCK` (`CLK`)**| `GPIO 12` *(Shared)* | `GPIO 12` *(Shared)* | `D9` (`GPIO 9`, *Shared*) | `GPIO 18` *(Shared)* | **Y-splice with GC9A01 `SCL`** |
| **MicroSD `MISO` (`DO`)**| `GPIO 13` | `GPIO 13` | `D1` (`GPIO 3`) | `GPIO 19` | Data from SD card to ESP32 |
| **GC9A01 `VCC`** | `3V3` | `3V3` | `3V3` | `3V3` | **3.3V ONLY** (do not use 5V) |
| **GC9A01 `GND`** | `GND` | `GND` | `GND` | `GND` | Common Ground |
| **GC9A01 `SCL` (`SCK`)** | `GPIO 12` *(Shared)* | `GPIO 12` *(Shared)* | `D9` *(Shared)* | `GPIO 18` *(Shared)* | **Y-splice with MicroSD `SCK`** |
| **GC9A01 `SDA` (`MOSI`)**| `GPIO 11` *(Shared)* | `GPIO 11` *(Shared)* | `D10` *(Shared)* | `GPIO 23` *(Shared)* | **Y-splice with MicroSD `MOSI`** |
| **GC9A01 `CS`** | `GPIO 7` | `GPIO 7` | — | — | Dedicated Display Chip Select *(Active in `DisplayEngine.h`)* |
| **GC9A01 `DC`** | `GPIO 6` | `GPIO 6` | — | — | Display Data / Command *(Active in `DisplayEngine.h`)* |
| **GC9A01 `RST`** | `GPIO 5` | `GPIO 5` | — | — | Display Hardware Reset *(Active in `DisplayEngine.h`)* |
| **WS2812B LED `DIN`** | `GPIO 4` *(via 330Ω)* | `GPIO 4` *(via 330Ω)* | `D3` (`GPIO 5`, *via 330Ω*) | `GPIO 27` *(see note!)* | `330Ω` resistor in series on `DIN` |
| **WS2812B LED `5V` / `GND`**| `5V` / `GND` | `5V` / `GND` | `5V` / `GND` | `VIN` (`5V`) / `GND` | `1000µF` cap across `5V` & `GND` |
| **Goal / Test Button** | `GPIO 9` to `GND` | `GPIO 9` to `GND` | `D4` (`GPIO 6`) | `GPIO 4` | Active-low (`INPUT_PULLUP`) |

---

## 5. DIY Hand-Wired Step-by-Step Guide (If Not Using the Carrier PCB)

### Step 1 — Power & Common Ground Bus (`5V`, `3.3V`, `GND`)
1. **Main `+5V` Bus**: Feed `5V 2A–3A` (ideally through an `SB240` Schottky diode if also plugging in USB-C) to ESP32 `5V`/`VIN`, MAX98357A `VIN`, WS2812B `+5V`, and Standard MicroSD `VCC` *(only if it has an onboard `AMS1117`)*.
2. **Main `GND` Bus**: Tie `GND` across ESP32, MAX98357A, MicroSD, GC9A01, WS2812B, and one leg of the Pushbutton.
3. **Capacitors**: Place a `1000 µF` electrolytic across `+5V` / `GND` near the LED feed, and optionally `47 µF` across `+3V3` / `GND`.
4. **Main `+3.3V` Logic Bus**: Run `3V3` from the ESP32 to GC9A01 `VCC` and 3.3V-only Mini MicroSD `VCC`.

### Step 2 — MAX98357A I2S Amplifier & 3W Speaker
- Wire `BCLK` (`GPIO 1`), `LRC` (`GPIO 2`), and `DIN` (`GPIO 3`) on ESP32-S3, leave `GAIN` and `SD` unconnected (`+9 dB` mono downmix), and wire the speaker red/black leads directly to `SPK+` / `SPK-` (never to `GND`).

### Step 3 — Shared SPI Bus Y-Splice (`SCK` & `MOSI`)
If hand-wiring **both** a MicroSD reader and a GC9A01 display without the Carrier PCB, build two short 3-way Y-harnesses:
1. Splice `SCK` (`GPIO 12` on S3) $\rightarrow$ MicroSD `SCK` and GC9A01 `SCL`.
2. Splice `MOSI` (`GPIO 11` on S3) $\rightarrow$ MicroSD `MOSI` and GC9A01 `SDA`.
3. Keep Chip Select lines dedicated (`SD CS = GPIO 10`, `LCD CS = GPIO 7`).

### Step 4 — WS2812B LEDs & Tactile Pushbutton
- Connect LED `DIN` through a `330 Ω` (or `470 Ω`) series resistor to `GPIO 4` (chain `DOUT` of the 24-LED ring to `DIN` of the vertical tower strip).
- Connect `DS-316` pushbutton between `GPIO 9` and `GND` (`INPUT_PULLUP`). On the ESP32-S3 SuperMini, the onboard `BOOT` button (`GPIO 0`) also works as a backup button in firmware.

---

## 6. Important Electrical Notes & Gotchas

1. **Check Your MicroSD Board's Voltage Before Applying `5V`**:
   - **V3 Compact Mini MicroSD (`U3`, `1×6`)**: Has **no** voltage regulator — wire `VCC` strictly to **`3V3`**, or you will destroy the SD card!
   - **Standard 6-pin MicroSD module**: Has a 3-leg `AMS1117-3.3` regulator — wire `VCC` to **`5V`**.
2. **GC9A01 Is Strictly `3.3V` Logic & Power**:
   - Standard 7-pin round GC9A01 breakouts (`VCC, GND, SCL, SDA, DC, CS, RST`) require **`3V3`** and have no separate `BLK` backlight wire (`DisplayEngine.h` dims pixels in RGB565 and sleeps the panel via `DISPOFF + SLPIN`).
   - If your `GC9A01` panel renders mirrored text, toggle **Mirror Display** (`display_mirror`) in **System** or **`#tab-dev`**.
3. **ESP32-WROOM-32 `GPIO 18` Conflict in `Config.h`**:
   - In [Config.h](NHL_Goal_Light/Config.h) lines 48 and 55, `PIN_NEOPIXEL` and `PIN_SD_SCK` both default to `GPIO 18` for standalone LED+Audio builds. When adding a MicroSD reader on WROOM-32, move the NeoPixel wire to **`GPIO 27`** (or **`GPIO 13`**) and update `#define PIN_NEOPIXEL 27` in `Config.h`.
4. **Enabling MicroSD in Firmware**:
   - In [Config.h](NHL_Goal_Light/Config.h) line 23, `ENABLE_MICROSD_MODULE` defaults to `0` (built-in I2S harmonic synth). Set `#define ENABLE_MICROSD_MODULE 1` to enable SPI SD initialization (`SD.begin(PIN_SD_CS)`).
