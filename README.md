# Revel NHL Goal Light

A customizable, 3D-printed caged hockey goal light powered by an **ESP32-S3 SuperMini** and custom **V3 Carrier PCB (`Rev 4.12`)**. The device monitors real-time NHL games using the public NHL Web API, lights up with 71 FPS gamma-corrected animations for goals and in-game events, drives a native `GC9A01` round IPS scoreboard display, synthesizes authentic arena horns/sounds over I2S, mirrors live frames to companion WLED lights over UDP, and hosts an embedded web portal for configuration and TV broadcast delay synchronization.

---

## Table of Contents
- [Project Overview](#project-overview)
- [Key Features](#key-features)
- [Project Structure & Documentation](#project-structure--documentation)
- [System Architecture High-Level](#system-architecture-high-level)
- [Hardware Overview](#hardware-overview)
- [Quick Start & Setup](#quick-start--setup)

---

## Project Overview

Traditional novelty goal lights rely on proprietary companion apps, paid subscriptions, or fragile cloud relays that break when servers shut down.

This project is a standalone, self-contained IoT device (`v1.1.0.34-beta`) that communicates directly with the NHL Web API (`https://api-web.nhle.com/v1`). It combines:
1. **V3 Lift-Off Physical Design**: Support-free 3D-printed stationary pedestal (`02_V3`) and twist-lock lift-off upper beacon (`01_V3`) topped with a Fresnel or smooth diffuser dome (`03`/`04`) and click-lock industrial cage (`05`–`09`), with either a live **`GC9A01` 1.28" 240×240 round SPI LCD** (`DisplayEngine.h`) or hockey medallions (`19`–`19C`).
2. **Dynamic Lighting**: `WS2812B` addressable RGB LEDs across 5 physical geometries (`Ring`, `4 Parallel Strips`, `Center Rod Spiral`, `Ring + 4 Strips`, `Ring + Spiral`) with 71 FPS Rotating Halogen Beacon profiles, Classic Stadium Red vs. channel-lifted Team Colours mode, 12 ambient idle modes, 17 per-animation speed controls, and optional **WLED UDP (`DNRGB`)** mirroring.
3. **I2S Audio**: Integrated `MAX98357A` I2S Class-D amplifier driven by a Core 0 real-time harmonic synthesizer (goal horn, arena buzzer, charge/victory fanfare, opponent warning, frequency sweep, and live volume feedback chirp), with Carrier PCB support for an optional 3.3V-direct `Mini MicroSD` SPI module.
4. **Autonomous Game Polling**: Dual-core adaptive polling engine (inspired by `hockeygamebot`) with live `/play-by-play` streaming, `/landing` fallback, `situationCode` Power Play tracking, disallowed-goal rollback, and a 0–180s TV broadcast delay buffer with learned API feed-lag compensation.
5. **Embedded Web Configuration Portal & USB Provisioning**: Mobile-friendly PWA hosted on port `80` via dynamic mDNS (`goallight-<mac>.local` or custom name slug), paired with a **Developer & Diagnostics** view (`#tab-dev`), **Hardware Bench Test Studio**, live `/api/telemetry` terminal streaming (`scripts/watch_live.py`), **Improv Wi-Fi Serial** over USB, and persistent Stable/Beta GitHub Cloud OTA updates.

---

## Key Features

- **Direct NHL API Integration**: No intermediary server required. Direct HTTPS fetching on Core 0 from NHL schedule, play-by-play, and landing endpoints with Cloudflare `Age` header diagnostics.
- **TV Broadcast Delay & Clock Sync**: Buffer goal alerts (`0–180 s`) with learned feed-lag compensation (`0–25 s`), retroactive faceoff matching, `"I Just Saw the Goal on TV!"` one-tap calibration, 1-tap Whistle / Puck Drop sync, and automatic cancellation of queued celebrations if a goal is disallowed before the buffer expires.
- **Multi-Event Alerting**:
  - **Team Goal**: 8 celebration patterns (71 FPS Rotating Halogen Beacon with 3 fade profiles + Dual 180° option, Arena Strobe, Team Colour Breathe, Dual Siren Flasher, Heartbeat Pulse) + I2S Goal Horn + LCD Goal Splash.
  - **Opponent Goal**: Configurable Amber or Red warning flash, optional horn buzz, and LCD alert.
  - **Power Play**: Live `situationCode` man-advantage detection with Gold or Team Colour chase wave, optional charge fanfare, and LCD Power Play badge.
  - **Period Start / End & Intermission**: Arena buzzer strobe/horn (`LED_PERIOD_BUZZER`) and smooth Intermission Glow modes (`Calm Breathe`, `Dim Solid`, `Dark Off`).
  - **Game Win**: Extended rainbow/beacon/strobe celebration + victory fanfare when the game goes `FINAL` and your team wins.
  - **Granular Mute This Game**: Independently silence **Audio**, **Lights**, **Display**, or **All** for the current game (automatically resets on the next game).
- **Zero-Dependency Native `GC9A01` Round Display (`DisplayEngine.h`)**: Software RGB565 brightness dimming, `0°/90°/180°/270°` rotation, **Mirror Display** toggle for alternate 7-pin panels, panel sleep (`DISPOFF`+`SLPIN`), live game scoreboard, and 4 built-in bench test screens.
- **Local Web Server, Diagnostics & Provisioning**:
  - Connects via **Improv Wi-Fi Serial** right after USB Web Flashing or spins up SoftAP Captive Portal (`NHL-Goal-Light-Setup` @ `192.168.4.1`).
  - Interactive 4-Strip Corner Mapper & Alignment Finder, Event Simulator Studio, and `#tab-dev` Developer & Diagnostics page with 160-entry `EventLog` streaming (`watch_live.py`) and Hardware Bench Test Studio.
  - Persistent settings in NVS (`Preferences`) and persistent **Stable vs. Beta** OTA release channel with background Core 0 GitHub checks and Stable rollback.

---

## Project Structure & Documentation

### Firmware & Software Docs (`Firmware/`)

| Document | Purpose |
| :--- | :--- |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Software architecture, Core 0/Core 1 task model, state machine, and `SystemConfig` NVS layout |
| [HARDWARE_SPECS.md](HARDWARE_SPECS.md) | V3 Carrier PCB `Rev 4.12` BOM, `Config.h` pinouts, power budget, and V3 enclosure summary |
| [WIRING_GUIDE.md](WIRING_GUIDE.md) | V3 Carrier PCB `Rev 4.12` plug-in assembly + DIY multi-board hand-wiring alternative |
| [NHL_API_GUIDE.md](NHL_API_GUIDE.md) | NHL API endpoints, streaming play-by-play parsing, feed-lag calibration, and `situationCode` |
| [EVENT_MATRIX.md](EVENT_MATRIX.md) | In-game events, 71 FPS LED patterns, I2S audio tracks, `GC9A01` screens, and granular muting |
| [WEB_INTERFACE_SPEC.md](WEB_INTERFACE_SPEC.md) | 5-tab Web Portal + `#tab-dev` Diagnostics layout, REST API endpoints, and 32-team colors |
| [REMOTE_ASSETS_SYNC.md](REMOTE_ASSETS_SYNC.md) | Planned GitHub asset repo sync for team horns (`.mp3`) and display graphics (`.bin`) |
| [STORAGE_EXPANSION_GUIDE.md](STORAGE_EXPANSION_GUIDE.md) | 3.3V-direct Mini MicroSD SPI module (`U3`) and active `min_spiffs` 1.9 MB Dual-OTA flash layout |
| [WEB_FLASHER_GUIDE.md](WEB_FLASHER_GUIDE.md) | Browser Web Flasher (Stable & Beta + Improv Wi-Fi) and `flash_device.sh` CLI flashing |
| [ROADMAP.md](ROADMAP.md) | Completed milestones (`min_spiffs` 1.9 MB OTA) and upcoming phases (MicroSD MP3, HA MQTT, ESP-NOW) |

### Hardware, PCB & 3D Printing Docs (Sibling Folders)

| Document | Purpose |
| :--- | :--- |
| [README_V3_PCB_PRODUCTION.md](../PCB_V3/README_V3_PCB_PRODUCTION.md) | Custom Carrier PCB `Rev 4.14` (`Tier 1 THT` & `Tier 2B JLCPCB PCBA`) fabrication notes, exact pinouts, and soldering order |
| [README_V3_BOM_SLICER_AND_BUILD_GUIDE.md](../MakerWorld/README_V3_BOM_SLICER_AND_BUILD_GUIDE.md) | Complete V3 BOM, 9 Bambu Studio `.3mf` plates, and step-by-step mechanical assembly |
| [MAKERWORLD_DESCRIPTION_AND_BOM.md](../MakerWorld/MAKERWORLD_DESCRIPTION_AND_BOM.md) | MakerWorld listing copy, hardware variants, and 3-color medallion swap schedule |

---

## System Architecture High-Level

```mermaid
flowchart TD
    subgraph ESP32 ["ESP32-S3 SuperMini Firmware (v1.1.0.34-beta • min_spiffs 1.9 MB OTA)"]
        WiFiMgr["Wi-Fi / mDNS / Captive DNS"]
        Improv["ImprovSerial (115200 USB Wi-Fi)"]
        WebServer["WebServer Port 80 + REST API & #tab-dev"]
        EventLog["EventLog (160-entry Ring Buffer)"]
        NVS["Preferences / NVS Flash"]
        NHLClient["NhlClient (Core 0 Poll / PBP Stream / Clock)"]
        EventEngine["Main Loop Dispatcher, Mute & TV Delay Queue"]
        LEDMgr["LedEngine (71 FPS WS2812B + WLED UDP)"]
        AudioMgr["AudioEngine (Core 0 I2S Synth)"]
        DisplayMgr["DisplayEngine (Native 40 MHz SPI GC9A01)"]
    end

    subgraph External ["External Services & V3 Carrier PCB (Rev 4.14)"]
        NHL_API[("NHL Web API: api-web.nhle.com")]
        GitHub[("GitHub Releases OTA (6h Poll)")]
        Browser["Browser PWA / watch_live.py CLI"]
        WLED["Companion WLED Node (UDP DNRGB :21324)"]
        LED_Ring["J_LED: WS2812B Ring + Tower (GPIO 4 via 330Ω R1)"]
        Speaker["U2: MAX98357A I2S Amp + 3W Speaker (GPIO 1-3)"]
        Display["J_LCD: GC9A01 1.28&quot; Round LCD (GPIO 5-7, 11-12)"]
        Button["J_BTN / SW1: Pushbutton (GPIO 9) + BOOT (GPIO 0)"]
        MicroSD["U3: Optional 3.3V Mini MicroSD (GPIO 10-13)"]
    end

    Browser <-->|HTTP Config, Telemetry, Bench Test & OTA| WebServer
    Improv -->|USB Serial Provisioning| WiFiMgr
    WebServer <--> NVS
    WebServer --> EventLog
    GitHub -->|Release Check & Cloud OTA| WebServer
    NHL_API <-->|HTTPS GET JSON| NHLClient
    NHLClient --> EventEngine
    Button --> EventEngine
    EventEngine --> LEDMgr
    EventEngine --> AudioMgr
    EventEngine --> DisplayMgr
    LEDMgr --> LED_Ring
    LEDMgr -.->|UDP DNRGB| WLED
    AudioMgr --> Speaker
    DisplayMgr --> Display
    MicroSD -.-> AudioMgr
```

---

## Hardware Overview

- **Microcontroller**: **ESP32-S3 SuperMini** (`22.5 × 18.0 mm`, USB-C & BOOT/RESET facing UP `+Z`, USB-C Rear `-Y` on Carrier PCB `Rev 4.14`). *Firmware (`Config.h`) also includes pin profiles for Seeed XIAO ESP32-C3 and ESP32-WROOM-32.*
- **Carrier PCB**: Custom V3 **`Rev 4.14`** (`Ø 78.0 × 73.0 mm` FR-4) in **Tier 1 (`Rev 4.14-THT`, 100% through-hole DIY)** and **Tier 2B (`Rev 4.14-PCBA`, JLCPCB factory-soldered SMD/headers)** with Schottky isolation `D1` (`SB540`/`1N5822`/`SB340` THT or `SS54` SMD), `330 Ω` LED data resistor (`R1`), `1000 µF` 5V surge cap (`C1`), `+3V3` decoupling (`C2`), onboard test switch (`SW1`), high-side `LCD_VCC` backlight power switch (`Q1` on `GPIO 8`), `J_LCD` shifted `+5.0 mm` north (`Y = +15.50 mm`), parallel 5V inputs (`J_PWR` + `J_PWR_TB` `KF301`), and `KF2510`-spaced headers (`J_LCD`, `J_LED`, `J_LED_PWR`, `J_BTN`).
- **Lighting**: `WS2812B` 16-LED or 24-LED NeoPixel ring on `10_LED_Deck` + optional vertical strip/spiral on `11_LED_Strip_Rod_Tower` (`GPIO 4`), plus optional **WLED UDP (`DNRGB`, port `21324`)** companion lights.
- **Audio**: `MAX98357A` I2S Class-D amplifier (`GPIO 1/2/3`, `JP_GAIN` `+6/+9/+12 dB`) driving a `45×31 mm` boxed 4Ω 3W speaker (`02_V3_Pedestal_Box_Speaker`) or `35×25 mm` oval cavity speaker (`02_V3_Pedestal_Oval_Speaker`).
- **Round Display & Optional Storage**: 7-pin `GC9A01` 1.28" 240×240 round SPI LCD (`GPIO 5–7, 11–12`, zero-dependency native driver in `DisplayEngine.h`), sharing `SCK`/`MOSI` with an optional 3.3V-direct `1×6` Mini MicroSD SPI module (`U3`, `GPIO 10–13`).
- **Controls**: Rear `-115°` `DS-316` 10 mm momentary pushbutton (`J_BTN`) + onboard `SW1` (`GPIO 9`), plus ESP32-S3 `BOOT` button (`GPIO 0`).
- **Power**: **`5 V / 4 A–5 A`** Barrel Jack (`26C`) recommended for full Ring + Tower 100% white brightness, or **`5 V / 3 A`** USB (`26B`/`26D`) for Ring-only builds into `J_PWR_TB` / `J_PWR`, or internal ESP32-S3 USB-C (`26A` blank).

### V3 Carrier PCB (`Rev 4.14`) Pinout Quick Reference

*(Moved out of the Web Portal UI to keep device settings clean - matches [Config.h](NHL_Goal_Light/Config.h) and [README_V3_PCB_PRODUCTION.md](../PCB_V3/README_V3_PCB_PRODUCTION.md) 1-to-1.)*

| Peripheral / Header | Signals & `ESP32-S3` GPIOs | Notes |
| :--- | :--- | :--- |
| **`U2` MAX98357A I2S Amp** | `BCLK = GPIO 1`, `LRC = GPIO 2`, `DIN = GPIO 3` | `+5V_SYS`; `JP_GAIN` open = `+9 dB` (`+6` / `+12 dB` selectable) |
| **`J_LED` WS2812B Data** | `5V (+5V_SYS)`, `DATA = GPIO 4` *(via `330 Ω R1`)*, `GND` | Chain ring `DOUT` $\rightarrow$ tower `DIN`; `J_LED_PWR` provides optional far-end `5V/GND` |
| **`J_LCD` (`1×7`) GC9A01 LCD** | `VCC (LCD_VCC)`, `GND`, `SCL = GPIO 12`, `SDA = GPIO 11`, `DC = GPIO 6`, `CS = GPIO 7`, `RST = GPIO 5` | Straight **1-to-1** ribbon (`Y = +15.50 mm`, clears speaker wires); `VCC` switched by `GPIO 8` on `Rev 4.14` |
| **`U3` 3.3V Mini MicroSD** | `GND`, `MISO = GPIO 13`, `CLK = GPIO 12`, `MOSI = GPIO 11`, `CS = GPIO 10`, `3V3` | **Strictly 3.3V-direct modules** (`no AMS1117`); shares `SCK`/`MOSI` with `J_LCD` |
| **`J_BTN` / `SW1` Button** | `GPIO 9` (`INPUT_PULLUP` to `GND`) + `GPIO 0` (`BOOT`) | 1× press = volume, 2× press = goal test, 4s hold = Wi-Fi reset/AP |
| **LCD Power / Status LED** | `GPIO 8` (active `LOW`) | High-side `LCD_VCC` switch (`Rev 4.14`: `Q1` `2N4403` THT / `AO3401A` SMD) + SuperMini blue LED |

---

## Quick Start & Setup

1. **Flash Firmware**:
   - **Browser (No Code)**: Open **`https://revelrob.github.io/NHLGoalLight/flasher/`** in Chrome/Edge, pick **Stable** or **Beta / Pre-release**, click **Install**, and optionally use the built-in **Improv Wi-Fi** prompt right after flashing to send your Wi-Fi credentials over USB.
   - **USB-C CLI (`ESP32-S3FH4R2`)**: Run `./flash_device.sh` from `Firmware/` to erase flash and write `docs/builds/merged.bin` (`4MB`, `dio`, `40m`), or compile `NHL_Goal_Light/NHL_Goal_Light.ino` via `arduino-cli` / PlatformIO (`pio run -e esp32s3_super_mini`).
2. **First Boot (Improv USB or Captive Portal)**: If Wi-Fi credentials were not pushed via Improv USB and flash credentials are blank/unreachable, the device starts `NHL-Goal-Light-Setup` (`192.168.4.1`). Connect, open the setup portal on the **System** tab, pick your scanned network, and click **Save & Apply Settings**.
3. **Normal Operation & Diagnostics**: Open the mDNS hostname shown in the **System** tab (default `http://goallight-<mac>.local`, or `<custom>.local`) to pick your team, calibrate TV delay, run the **Hardware Bench Test Studio**, or watch live telemetry in `#tab-dev` or via `python3 Firmware/scripts/watch_live.py <host>`.

---

## License

- **Firmware & Software (`NHLGoalLight`)**: Licensed under the **[MIT License](LICENSE)** - free to use, fork, modify, and share with credit (`Copyright (c) 2026 RevelRob`).
- **3D Models & Carrier PCB (`MakerWorld`)**: The 3D-printable V3 enclosure files and Carrier PCB (`Rev 4.14`) Gerbers on MakerWorld remain under the **MakerWorld Standard Digital File License** (non-commercial) separately.
