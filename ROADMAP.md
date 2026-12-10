# Project Roadmap & Future Enhancements (`v1.1.0.41-beta`)

This document tracks completed V3 hardware/firmware milestones and upcoming features for **Revel NHL Goal Light**.

---

## 🗺️ Roadmap Overview

```mermaid
timeline
    title Project Evolution
    Phase 1 : V3 Carrier PCB Rev 4.12 & Lift-Off Enclosure : MAX98357A I2S Synth : PWA Web Portal : Adaptive NHL Polling : Manual & Cloud OTA : Web Flasher
    Phase 2 : TV Broadcast Delay & Feed-Lag Sync : Core 0 NHL Polling & Telemetry : 71 FPS Halogen Beacon & 12 Idle Modes : Power Play & Intermission : Multi-WLED Range & JSON Sync : Improv USB Wi-Fi
    Phase 3 : Native GC9A01 Round LCD & Display Sleep Policy : Multi-Slot Sounds Tab & Unified Per-Event Matrix : min_spiffs 1.9 MB OTA : MicroSD MP3 & Community Sound Packs
    Phase 4 : GitHub Actions CI/CD (Done) : Multi-League Expansion (PWHL / AHL / MLB / NFL / NBA / MLS) : Home Assistant MQTT Discovery : ESP-NOW Multi-Light Mesh
```

---

## 📍 Phase 1: Core Goal Light, V3 Hardware & Web Portal (Completed)

- [x] Custom **V3 Carrier PCB (`Rev 4.12`)** (`Ø 78.0 × 73.0 mm`, `DO-201AD` `D1` Schottky isolation `SB540`/`1N5822`/`SB340`/`SB240`, `330 Ω` `R1`, `1000 µF` `C1` + `47 µF` `C2`, `JP_GAIN`, `SW1`, `J_LCD`/`J_LED`/`J_LED_PWR`/`J_PWR`/`J_PWR_TB`/`J_BTN`).
- [x] **V3 Lift-Off 3D-Printable Enclosure** (`CAD_V3/` & `MakerWorld/` — 9 Bambu Studio `.3mf` plates, verified watertight STLs).
- [x] Wi-Fi Manager with SoftAP captive portal fallback (`NHL-Goal-Light-Setup` on `192.168.4.1`), AP-mode `/api/scan` backoff, **Improv Wi-Fi Serial (`ImprovSerial.h`)** USB setup, and dynamic unique mDNS (`goallight-<mac>.local` / custom device slug).
- [x] Embedded dark-mode PWA Web Portal (`web_src/index.html` $\rightarrow$ gzipped `WebPortal.h` via `scripts/build_web_portal.py`):
  - 32-team selector with official channel-lifted team colors + pure **Classic Stadium Red** option.
  - Brightness, 5 celebration effects (including 71 FPS Halogen Beacon w/ 3 fade profiles & Dual 180°), 9 idle effects (`0..8`), 17 per-animation speed controls, celebration duration, and live volume slider with acoustic feedback chirp.
  - Interactive 4-Strip corner order/direction mapper + single-strip isolation test, **Event Simulator Studio**, and **`#tab-dev` Developer & Diagnostics** sub-page.
  - **Manual OTA (`/api/update`)** + **1-Click Cloud OTA (`/api/ota-cloud`)** with persistent **Stable vs. Beta** channel selector, Core 0 6-hour background GitHub polling, and Stable rollback.
- [x] Streaming NHL API polling client (`/club-schedule`, `/play-by-play`, `/landing` fallback) and 1s live game clock ticker.
- [x] Non-blocking `WS2812B` animation engine (`LedEngine.h`), companion **WLED UDP (`DNRGB`, port `21324`)** mirroring, and Core 0 real-time `MAX98357A` I2S harmonic synthesizer (`AudioEngine.h`).
- [x] Physical button debouncer on `GPIO 9` (`J_BTN`/`SW1`) + `GPIO 0` (`BOOT`): Single press = Volume cycle, Double press = Test goal celebration, 4s Hold = Reset Wi-Fi & enter AP mode.
- [x] ESP Web Tools browser flasher (`web_flasher/` and `docs/flasher/`) with **Stable (`v1.1.0.6`)** & **Beta (`v1.1.0.33-beta`)** picker + Improv USB Wi-Fi + CLI flasher (`flash_device.sh`).

---

## 📍 Phase 2: Firmware Polish, TV Sync & Multi-Event Engine (Completed)

- [x] **TV Broadcast Delay, Feed-Lag & Clock Synchronisation**:
  - `0–180 s` broadcast delay buffer with Cloudflare `Age` (`apiCacheAge`) + configurable learned **`feed_lag_sec`** (`0–25 s`, default `6 s`) subtraction.
  - Broadcaster presets, direct TV scoreboard clock matcher, `"I Just Saw the Goal on TV!"` one-tap calibration (`/api/sync-saw-goal`), retroactive multi-faceoff matching (`recentResumes[6]`), and disallowed-goal queue cancellation.
- [x] **WebPortal & Core Firmware Refactor**:
  - Gzipped `web_src/index.html` build pipeline, `#tab-dev` Developer & Diagnostics page, `/api/reboot`, `/api/factory-reset`, thread-safe `AudioEngine` & `EventLog` (`160` entries, `/api/telemetry?since=`), live `scripts/watch_live.py` watcher, and background Core 0 `nhlPollTask`.
- [x] **Power Play (`situationCode`), Live Event Wiring & Granular Mute**:
  - Live `situationCode` man-advantage parsing in `NhlClient.h` triggering Gold/Team Power Play waves and charge audio.
  - Wired `alert_opponent_sound`, `LED_PERIOD_BUZZER`, live `alert_intermission` glow transitions (`Calm Breathe`, `Dim Solid`, `Dark Off`), and **Mute This Game** (`Audio` / `Lights` / `Display` / `All`).
- [x] **Companion Whole-House WLED Multi-Controller Sync (`v1.1.0.41-beta`)**: Configure up to 4 WLED controllers individually via **50 FPS LED Range (`DNRGB`, custom `start_led` + `led_count`)** or **Segment / Preset JSON API** with automatic previous-state capture & restore.
- [x] **WLED-Inspired 71 FPS Effects (`v1.1.0.41-beta`)**: Added **Theater Chase Marquee**, **Sparkle / Fireworks**, **Larson Scanner**, **Ice Waves (Pacifica)**, **Colorwaves / Plasma**, and **Meteor Rain** across idle and event animations (`23` per-animation speed slots).
- [x] **Dedicated Sounds Tab & Unified Per-Event Matrix (`v1.1.0.41-beta`)**: Browser audio trimmer/uploader (`11 kHz` / `16 kHz` `GLH1` ADPCM) across `4` LittleFS slots + 7 built-in synths (`Brass` & `Foghorn` added), with per-event sound, volume override, light effect, color, speed, display toggle, visualiser preview, and 1-tap Test button.
- [x] **Schedule Rollover & Configurable Post-Game Advance (`v1.1.0.41-beta`)**: Local-date `/api/today-games?date=YYYY-MM-DD`, future-game (`PRE`/`FUT`) schedule priority, and configurable `0–60 min` wait after Final before advancing Upcoming Game.

---

## 📍 Phase 3: Round LCD Display (`GC9A01`), Partition Expansion & MicroSD Audio (In Progress) 📺

V3 hardware (`01_V3` bezel + `22_GC9A01_Rear_Retainer_Clip` + `J_LCD` 1-to-1 `1×7` ribbon on `GPIO 5/6/7/11/12`) is paired with the native firmware driver:

- [x] **Zero-Dependency Native `GC9A01` 40 MHz SPI Driver (`DisplayEngine.h`)**:
  - Live game scoreboard, Goal / Opponent Goal / Power Play / Period End / Intermission / Win splash overlays, software RGB565 dimming (`20–255`), `0°/90°/180°/270°` rotation, **Mirror Display** toggle for alternate 7-pin panels, `DISPOFF+SLPIN` sleep, and **Hardware Bench Test Studio** (`Color Bars`, `Scoreboard`, `Goal Splash`, `Alignment`).
- [x] **Flash Partition Expansion (`min_spiffs` 1.9 MB × 2 OTA Slots)**:
  - Migrated `4 MB` builds in `v1.1.0.34-beta` to **`min_spiffs`** (`1,966,080` bytes / `1.9 MB` × 2 OTA slots, keeping NVS untouched at `0x9000`) — `1,293,603 / 1,966,080 bytes` (**`65%`**, **`~656.7 KB` free**), plus runtime flash/partition telemetry in System & `#tab-dev` and OTA partition size guards.
  - Existing boards upgrading from the legacy `1.25 MB` layout only need a one-time USB Web Flasher update (leaving "Erase device" unchecked preserves Wi-Fi & settings).
- [x] **Display Sleep Policies & Night Backlight Notes (`v1.1.0.41-beta`)**: Software `DISPOFF + SLPIN` toggle (`POST /api/display-power`) and automated policies (**Always On**, **Game Day Only**, **Active Game Only**, **Night Quiet Hours**) via NTP; planned hardware `AO3401` MOSFET power switch on `GPIO 8` for true 0-lumen off on future PCB revisions.
- [ ] **MicroSD MP3 / WAV Playback & Companion GitHub Sound Packs (`U3` `GPIO 10–13`)**:
  - Stream full-length `.mp3`/`.wav` goal horns and 16-bit RGB565 team logos (`logo_240.bin`) from the V3 3.3V-direct Mini MicroSD module (`ENABLE_MICROSD_MODULE 1`), plus GitHub remote asset sync ([REMOTE_ASSETS_SYNC.md](REMOTE_ASSETS_SYNC.md)).
- [ ] **Pre-Game Notification & Secondary Team**:
  - Scheduled optional secondary team tracking (`ntfy` pre-game prompts + Standby auto-off already shipped in `v1.1.0.40-beta`).

---

## 📍 Phase 4: CI/CD, Multi-League Expansion, Home Assistant & ESP-NOW 📡

- [x] **Automated GitHub Actions Firmware Builds**: [`.github/workflows/release.yml`](.github/workflows/release.yml) compiles `NHL_Goal_Light.ino`, publishes `firmware.bin` + `merged.bin` to GitHub Releases, and updates `docs/` manifests on `v*` tags.
- [ ] **Multi-League & Multi-Sport Expansion**: Modular sports data provider interface supporting additional hockey leagues (**PWHL**, **AHL**, **CHL**) and other major sports (**MLB**, **NFL**, **NBA**, **MLS**) with league-appropriate celebration & scoring triggers.
- [ ] **Home Assistant MQTT Integration**: MQTT auto-discovery (`light`, `sensor`, `button`, `select`) now enabled by the `min_spiffs` partition headroom.
- [ ] **ESP-NOW Wireless Mesh (Master & Satellite Beacons)**:
  - Sub-5 ms peer-to-peer ESP-NOW broadcast from a Master Goal Light (running NHL polling + TV delay buffer) to Satellite units in other rooms, with independent satellite volume/brightness/celebration profiles.

---

## 📍 Phase 5: Native Companion Apps (Long-Term) 📱

- [ ] BLE / mDNS auto-discovery, iOS Live Activities / Dynamic Island live game clock, home screen widgets, and local network goal alerts.

---

## 🌐 Community Charter, Open Source & MakerWorld 3D Models

- **100% Free & Open Source**: Source code, schematics, Carrier PCB `Rev 4.12` Gerbers, and 3D-printable V3 models are shared freely for personal non-commercial use.
- **Verified V3 Hardware & Print Profiles**: Complete V3 Bambu Studio `.3mf` plates (`Plate_01`–`Plate_09`) and STLs are in `MakerWorld/` and `CAD_V3/`, paired with `PCB_V3/`.
- **Proudly Vibe Coded & Transparent**: Built collaboratively with AI-assisted engineering alongside physical hardware validation (`ESP32-S3 SuperMini` + `Rev 4.12` PCB + `GC9A01` + V3 prints) and open for community review and pull requests.
