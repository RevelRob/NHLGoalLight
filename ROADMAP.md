# Project Roadmap & Future Enhancements

This document tracks completed V3 hardware/firmware milestones and upcoming features for **Revel NHL Goal Light**.

---

## 🗺️ Roadmap Overview

```mermaid
timeline
    title Project Evolution
    Phase 1 : V3 Carrier PCB Rev 4.10 & Lift-Off Enclosure : MAX98357A I2S Synth : 5-Tab PWA Web Portal : Adaptive NHL Polling : Manual & Cloud OTA : Web Flasher
    Phase 2 : TV Broadcast Delay & Clock Matcher (In Testing) : WebPortal UX Refactor : Background HTTP Polling : MicroSD MP3 Playback : Power Play situationCode : Intermission & Night Mode
    Phase 3 : GC9A01 1.28" Round LCD Driver : Team Logos & Live Scoreboard : Scorer & Assist Graphics
    Phase 4 : GitHub Actions CI/CD : Home Assistant MQTT Discovery : Whole-House Light Sync : ESP-NOW Multi-Light Mesh
```

---

## 📍 Phase 1: Core Goal Light, V3 Hardware & Web Portal (Completed)

- [x] Custom **V3 Carrier PCB (`Rev 4.10`)** (`Ø 78.0 × 73.0 mm`, `SB240` Schottky isolation, `330 Ω` `R1`, `1000 µF` `C1` + `47 µF` `C2`, `JP_GAIN`, `SW1`, `J_LCD`/`J_LED`/`J_PWR`/`J_BTN`).
- [x] **V3 Lift-Off 3D-Printable Enclosure** (`CAD_V3/` & `MakerWorld/` — 9 Bambu Studio `.3mf` plates, 24+ verified watertight STLs).
- [x] Wi-Fi Manager with SoftAP captive portal fallback (`NHL-Goal-Light-Setup` on `192.168.4.1`) and dynamic unique mDNS (`goallight-<mac>.local` / custom device slug).
- [x] Embedded dark-mode PWA Web Portal (`WebPortal.h` + `AppIcon.h` + `/manifest.json`):
  - 32-team selector with official team colors + **Classic Stadium Red** option.
  - Brightness, celebration effect style (5 effects), idle lighting style (5 effects), duration, and live volume slider with acoustic feedback chirp.
  - **Event Simulator Studio** for independent Lights / Sound / Display testing.
  - **Manual OTA (`/api/update`)** + **1-Click Cloud OTA (`/api/ota-cloud`)** with real-time progress bar and GitHub release checker (with Beta toggle).
- [x] Streaming NHL API polling client (`/club-schedule`, `/play-by-play`, `/landing` fallback) and 1s live game clock ticker.
- [x] Non-blocking `WS2812B` animation engine (`LedEngine.h`) and Core 0 real-time `MAX98357A` I2S harmonic synthesizer (`AudioEngine.h`).
- [x] Physical button debouncer on `GPIO 9` (`J_BTN`/`SW1`) + `GPIO 0` (`BOOT`): Single press = Volume cycle, Double press = Test goal celebration, 4s Hold = Reset Wi-Fi & enter AP mode.
- [x] ESP Web Tools browser flasher (`web_flasher/` and `docs/`) + CLI flasher (`flash_device.sh`).

---

## 📍 Phase 2: Firmware Polish, TV Sync & Multi-Event Audio (In Progress)

- [x] **TV Broadcast Delay & Clock Synchronisation (In Testing / Refining)**:
  - 0–120s broadcast delay buffer with whistle-compensated latency subtraction.
  - Broadcaster presets, direct TV scoreboard clock matcher, 1-tap Whistle / Puck Drop sync, and Recent Arena Events timeline sync.
- [ ] **WebPortal & Core Firmware Refactor (Next Up)**:
  - Fix WebPortal layout/UX issues (Diagnostics grid, `Live` vs. `Sync` duplication, auto-save vs. Save bar clarity, dedicated `/api/reboot`, gzipped web assets).
  - Fix `NVS` persistence in `/api/quick-set`, add thread-safe mutex around `AudioEngine` I2S writes, and move `NhlClient::poll()` to a background Core 0 task.
- [ ] **Power Play (`situationCode`) & Live Event Wiring**:
  - Parse `situationCode` (e.g. `1451` / `1541`) in `NhlClient.h` to trigger live Power Play lights/sound.
  - Wire `alert_opponent_sound` and live `alert_intermission` LED transitions.
- [ ] **MicroSD MP3 / WAV Playback & Remote Asset Sync**:
  - Stream team-specific `.mp3`/`.wav` goal horns from the V3 `U3` 3.3V-direct Mini MicroSD module (`GPIO 10–13`), plus OTA asset sync from GitHub (see [REMOTE_ASSETS_SYNC.md](REMOTE_ASSETS_SYNC.md)).
- [ ] **Pre-Game Notification, Night Mode & Multi-Team**:
  - Scheduled dimming / quiet hours for late games and optional secondary team tracking.

---

## 📍 Phase 3: Round LCD Display Integration (`GC9A01` 1.28" 240×240) 📺

V3 hardware (`01_V3` bezel + `22_GC9A01_Rear_Retainer_Clip` + `J_LCD` 1-to-1 `1×7` ribbon on `GPIO 5/6/7/11/12`) is already built and verified for the `GC9A01` IPS LCD:

- **Framework**: `TFT_eSPI` or LVGL 9 with SPI DMA rendering (`60 FPS`), sharing `SCK`/`MOSI` with `U3` MicroSD.
- **Dynamic Assets**: Stream 16-bit RGB565 raw team logos (`logo_240.bin`) from MicroSD / flash.
- **Planned Screens**: Idle Team Logo + Next Game Countdown, Pregame Matchup Card, Live Scoreboard (`AWAY 3 - 1 HOME`, Period, Clock), Flashing Goal Celebration Banner, Power Play 2:00 Timer, Intermission Shots-on-Goal Summary, and Final Victory Screen.

---

## 📍 Phase 4: CI/CD, Home Assistant & ESP-NOW Multi-Light Sync 📡

- [ ] **Automated GitHub Actions Firmware Builds**: Compile and deploy `bootloader.bin`, `partitions.bin`, `boot_app0.bin`, `firmware.bin`, and `merged.bin` to `docs/builds/` on release tags.
- [ ] **Home Assistant MQTT Integration**: Wire the existing **System** tab Home Assistant UI controls (`chkHaEnabled`, `haBroker`, `haUser`, `haPass`) to MQTT auto-discovery (`light`, `sensor`, `button`, `select`).
- [ ] **Whole-House Goal Sync**: Broadcast MQTT or webhook events to sync smart home lights (Hue, LIFX, WLED).
- [ ] **ESP-NOW Wireless Mesh (Master & Satellite Beacons)**:
  - Sub-5 ms peer-to-peer ESP-NOW broadcast from a Master Goal Light (running NHL polling + TV delay buffer) to Satellite units in other rooms.
  - Automatic Wi-Fi channel discovery, 1-tap pairing, and independent satellite volume/brightness/celebration profiles.

---

## 📍 Phase 5: Native Companion Apps (Long-Term) 📱

- [ ] BLE / mDNS auto-discovery, iOS Live Activities / Dynamic Island live game clock, home screen widgets, and local network goal alerts.

---

## 🌐 Community Charter, Open Source & MakerWorld 3D Models

- **100% Free & Open Source**: Source code, schematics, Carrier PCB `Rev 4.10` Gerbers, and 3D-printable V3 models are shared freely for personal non-commercial use.
- **Verified V3 Hardware & Print Profiles**: Complete V3 Bambu Studio `.3mf` plates (`Plate_01`–`Plate_09` for X1C & A1 Mini) and STLs are in `MakerWorld/` and `CAD_V3/`, paired with `PCB_V3/`.
- **Proudly Vibe Coded & Transparent**: Built collaboratively with AI-assisted engineering alongside physical hardware validation (`ESP32-S3 SuperMini` + `Rev 4.10` PCB + V3 prints) and open for community review and pull requests.
