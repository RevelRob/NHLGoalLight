# Revel NHL Goal Light 🚨

A customizable, 3D-printed caged hockey goal light powered by an **ESP32-S3 SuperMini** and custom **V3 Carrier PCB (`Rev 4.10`)**. The device monitors real-time NHL games using the public NHL Web API, lights up with custom animations for goals and in-game events, synthesizes or plays authentic arena horns/sounds over I2S, and hosts an embedded web portal for configuration and TV broadcast delay synchronization.

---

## 📋 Table of Contents
- [Project Overview](#project-overview)
- [Key Features](#key-features)
- [Project Structure & Documentation](#project-structure--documentation)
- [System Architecture High-Level](#system-architecture-high-level)
- [Hardware Overview](#hardware-overview)
- [Quick Start & Setup](#quick-start--setup)

---

## 🏒 Project Overview

Traditional novelty goal lights rely on proprietary companion apps, paid subscriptions, or fragile cloud relays that break when servers shut down.

This project is a standalone, self-contained IoT device (`v1.1.0.24-beta`) that communicates directly with the NHL Web API (`https://api-web.nhle.com/v1`). It combines:
1. **V3 Lift-Off Physical Design**: Support-free 3D-printed stationary pedestal (`02_V3`) and twist-lock lift-off upper beacon (`01_V3`) topped with a Fresnel or smooth diffuser dome (`03`/`04`) and click-lock industrial cage (`05`–`09`), with optional `GC9A01` 1.28" round LCD or hockey medallions (`19`–`19C`).
2. **Dynamic Lighting**: `WS2812B` addressable RGB LEDs (16 or 24-LED ring + optional vertical tower strip) supporting 5 goal celebration effects, Classic Stadium Red vs. Team Colours mode, and 5 idle lighting modes.
3. **I2S Audio**: Integrated `MAX98357A` I2S Class-D amplifier driven by a real-time dual-core harmonic synthesizer (goal horn, arena buzzer, charge/victory fanfare, and live volume feedback chirp), with hardware support for an optional 3.3V-direct `Mini MicroSD` SPI module.
4. **Autonomous Game Polling**: Adaptive polling engine inspired by [hockeygamebot](../References/hockeygamebot/hgb_bot/loop.py) with live `/play-by-play` streaming, `/landing` fallback, and a 0–120s TV broadcast delay buffer.
5. **Embedded Web Configuration Portal**: Mobile-friendly PWA web portal hosted on the ESP32 via dynamic mDNS (e.g., `http://goallight-<mac>.local` or custom name slug) for selecting any of the 32 NHL teams, dialing in TV delay, adjusting brightness/volume, testing events, and performing 1-click Cloud or manual `.bin` OTA updates.

---

## ✨ Key Features

- **Direct NHL API Integration**: No intermediary server required. Direct HTTPS fetching from NHL schedule, play-by-play, and landing endpoints.
- **TV Broadcast Delay & Clock Sync**: Buffer goal alerts (0–120s) to match cable or streaming delays with broadcaster presets, direct TV scoreboard clock matching, and 1-tap whistle/puck-drop sync.
- **Multi-Event Alerting**:
  - 🚨 **Team Goal**: 5 celebration patterns (Rotating Halogen Beacon, Arena Strobe, Team Colour Breathe, Dual Siren Flasher, Heartbeat Pulse) + I2S Goal Horn.
  - 🥅 **Opponent Goal**: Configurable amber warning flash.
  - 🏒 **Period Start / End**: Arena buzzer strobe and horn.
  - 🏆 **Game Win**: Extended rainbow/beacon celebration + victory fanfare when the game goes `FINAL` and your team wins.
  - ⚡ **Power Play & Intermission**: Configurable in UI and Event Simulator Studio *(live `situationCode` and intermission lighting transitions are tracked on the roadmap)*.
- **Local Web Server & Captive Portal**:
  - Connects to home Wi-Fi or spins up an Access Point (`NHL-Goal-Light-Setup`) if Wi-Fi drops or is unconfigured.
  - Select any of the 32 NHL teams with auto-populated official colors.
  - Event Simulator Studio for independent testing of Lights, Sound, and Display flags.
  - Persistent settings stored in non-volatile flash (`Preferences` / NVS).

---

## 📚 Project Structure & Documentation

### Firmware & Software Docs (`Firmware/`)

| Document | Purpose |
| :--- | :--- |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Software architecture, Core 0/Core 1 task model, state machine, and NVS storage |
| [HARDWARE_SPECS.md](HARDWARE_SPECS.md) | V3 Carrier PCB `Rev 4.10` BOM, `Config.h` pinouts, power budget, and V3 enclosure summary |
| [WIRING_GUIDE.md](WIRING_GUIDE.md) | V3 Carrier PCB plug-in assembly + DIY multi-board hand-wiring alternative |
| [NHL_API_GUIDE.md](NHL_API_GUIDE.md) | NHL API endpoints, streaming play-by-play parsing, and `situationCode` reference |
| [EVENT_MATRIX.md](EVENT_MATRIX.md) | In-game events, LED patterns, I2S audio tracks, and current implementation status |
| [WEB_INTERFACE_SPEC.md](WEB_INTERFACE_SPEC.md) | 5-tab Web Portal layout, REST API endpoints, and 32-team color database |
| [REMOTE_ASSETS_SYNC.md](REMOTE_ASSETS_SYNC.md) | Planned GitHub asset repo sync for team horns (`.mp3`) and display graphics (`.bin`) |
| [STORAGE_EXPANSION_GUIDE.md](STORAGE_EXPANSION_GUIDE.md) | 3.3V-direct Mini MicroSD SPI module (`U3`) and 16MB flash partitioning notes |
| [WEB_FLASHER_GUIDE.md](WEB_FLASHER_GUIDE.md) | 1-click browser Web Flasher (`docs/` / `web_flasher/`) and `flash_device.sh` CLI flashing |
| [ROADMAP.md](ROADMAP.md) | Current milestone status and future phases (MicroSD MP3, `GC9A01` LCD, HA MQTT, ESP-NOW) |

### Hardware, PCB & 3D Printing Docs (Sibling Folders)

| Document | Purpose |
| :--- | :--- |
| [README_V3_PCB_PRODUCTION.md](../PCB_V3/README_V3_PCB_PRODUCTION.md) | Custom Carrier PCB `Rev 4.10` Gerber fabrication notes, exact pinouts, and soldering order |
| [README_V3_BOM_SLICER_AND_BUILD_GUIDE.md](../MakerWorld/README_V3_BOM_SLICER_AND_BUILD_GUIDE.md) | Complete V3 BOM, 9 Bambu Studio `.3mf` plates, and step-by-step mechanical assembly |
| [MAKERWORLD_DESCRIPTION_AND_BOM.md](../MakerWorld/MAKERWORLD_DESCRIPTION_AND_BOM.md) | MakerWorld listing copy, hardware variants, and 3-color medallion swap schedule |

---

## ⚙️ System Architecture High-Level

```mermaid
flowchart TD
    subgraph ESP32 ["ESP32-S3 SuperMini Firmware (v1.1.0.24-beta)"]
        WiFiMgr["Wi-Fi / mDNS / Captive DNS"]
        WebServer["WebServer Port 80 + REST API"]
        NVS["Preferences / NVS Flash"]
        NHLClient["NhlClient (Schedule / PBP Stream / Clock Ticker)"]
        EventEngine["Main Loop Event Dispatcher & TV Delay Queue"]
        LEDMgr["LedEngine (Non-Blocking WS2812B)"]
        AudioMgr["AudioEngine (Core 0 FreeRTOS I2S Synth)"]
    end

    subgraph External ["External Services & V3 Carrier PCB (Rev 4.10)"]
        NHL_API[("NHL Web API: api-web.nhle.com")]
        Browser["Phone / Desktop Browser (PWA)"]
        LED_Ring["J_LED: WS2812B Ring + Tower (GPIO 4 via 330Ω)"]
        Speaker["U2: MAX98357A I2S Amp + 3W Speaker (GPIO 1-3)"]
        Button["J_BTN / SW1: Pushbutton (GPIO 9) + BOOT (GPIO 0)"]
        MicroSD["U3: Optional 3.3V Mini MicroSD (GPIO 10-13)"]
        Display["J_LCD: [Phase 3] GC9A01 Round LCD (GPIO 5-7, 11-12)"]
    end

    Browser <-->|HTTP Config, Sync & OTA| WebServer
    WebServer <--> NVS
    NHL_API <-->|HTTPS GET JSON| NHLClient
    NHLClient --> EventEngine
    Button --> EventEngine
    EventEngine --> LEDMgr
    EventEngine --> AudioMgr
    EventEngine -.-> Display
    LEDMgr --> LED_Ring
    AudioMgr --> Speaker
    MicroSD -.-> AudioMgr
```

---

## 🛠️ Hardware Overview

- **Microcontroller**: **ESP32-S3 SuperMini** (`22.5 × 18.0 mm`, USB-C & BOOT/RESET facing UP `+Z`, USB-C Rear `-Y` on Carrier PCB `Rev 4.10`). *Firmware (`Config.h`) also includes pin profiles for Seeed XIAO ESP32-C3 and ESP32-WROOM-32.*
- **Carrier PCB**: Custom V3 **`Rev 4.10`** (`Ø 78.0 × 73.0 mm` FR-4) with `SB240` Schottky isolation (`D1`), `330 Ω` LED data resistor (`R1`), `1000 µF` 5V surge cap (`C1`), `47 µF` 3.3V decoupling cap (`C2`), onboard test switch (`SW1`), and quick-disconnect headers (`J_LCD`, `J_LED`, `J_PWR`, `J_BTN`).
- **Lighting**: `WS2812B` 16-LED or 24-LED NeoPixel ring on `10_LED_Deck` + optional vertical strip on `11_LED_Strip_Rod_Tower` (`GPIO 4`).
- **Audio**: `MAX98357A` I2S Class-D amplifier (`GPIO 1/2/3`, `JP_GAIN` `+6/+9/+12 dB`) driving a `45×31 mm` boxed 4Ω 3W speaker (`02_V3_Pedestal_Box_Speaker`) or `35×25 mm` oval cavity speaker (`02_V3_Pedestal_Oval_Speaker`).
- **Optional Storage & Display**: Strictly 3.3V-direct `1×6` Mini MicroSD SPI module (`GPIO 10–13`) and `GC9A01` 1.28" 240×240 round SPI LCD (`GPIO 5–7, 11–12`).
- **Controls**: Rear `-115°` `DS-316` 10 mm momentary pushbutton (`J_BTN`) + onboard `SW1` (`GPIO 9`), plus ESP32-S3 `BOOT` button (`GPIO 0`).
- **Power**: `5V 2A–3A` supply via `-90°` modular rear insert (`26B` USB pigtail or `26C` 8 mm DC barrel jack) into `J_PWR`, or internal ESP32-S3 USB-C (`26A` blank).

---

## 🚀 Quick Start & Setup

1. **Flash Firmware**:
   - **Browser (No Code)**: Open the ESP Web Tools flasher in `web_flasher/` / `docs/` (or hosted on GitHub Pages at `https://revelrob.github.io/NHLGoalLight/`).
   - **USB-C CLI (`ESP32-S3FH4R2`)**: Run `./flash_device.sh` from `Firmware/` to erase flash and write `docs/builds/merged.bin` (`4MB`, `dio`, `40m`), or compile `NHL_Goal_Light/NHL_Goal_Light.ino` via Arduino IDE / PlatformIO (`pio run -e esp32s3_super_mini`).
2. **First Boot (Captive Portal)**: When Wi-Fi credentials are blank or unreachable, the device starts `NHL-Goal-Light-Setup` (`192.168.4.1`). Connect, open the setup portal on the **System** tab, select your home Wi-Fi, and click **Save & Apply Settings**.
3. **Normal Operation**: Open the mDNS hostname shown in the **System** tab (default `http://goallight-<mac>.local`, or `http://goallight-<custom>.local` / `<custom>.local` based on your Goal Light Name) or its DHCP IP to pick your team, adjust brightness/volume, test events, and sync TV broadcast delay.
