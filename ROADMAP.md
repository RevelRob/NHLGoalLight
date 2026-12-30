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
- [x] **V3 Lift-Off 3D-Printable Enclosure** (`CAD_V3/` & `MakerWorld/` - 9 Bambu Studio `.3mf` plates, verified watertight STLs).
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
  - Migrated `4 MB` builds in `v1.1.0.34-beta` to **`min_spiffs`** (`1,966,080` bytes / `1.9 MB` × 2 OTA slots, keeping NVS untouched at `0x9000`) - `1,293,603 / 1,966,080 bytes` (**`65%`**, **`~656.7 KB` free**), plus runtime flash/partition telemetry in System & `#tab-dev` and OTA partition size guards.
  - Existing boards upgrading from the legacy `1.25 MB` layout only need a one-time USB Web Flasher update (leaving "Erase device" unchecked preserves Wi-Fi & settings).
- [x] **Display Sleep Policies & Carrier PCB `Rev 4.16` (`v1.1.0.41-beta` + `PCB_V3`)**: Software `DISPOFF + SLPIN` toggle (`POST /api/display-power`) and automated policies (**Always On**, **Game Day Only**, **Active Game Only**, **Night Quiet Hours**) via NTP; Carrier PCB `Rev 4.16` ships in both **Tier 1 (`Rev 4.16-THT` 100% Through-Hole, `SW1` + `SW2`)** and **Tier 2B (`Rev 4.16-PCBA` JLCPCB Factory-Assembled, `C1 = C3445233`, stocked `C15850`/`C492401`/`C2937625`/`C2897372`, baked-in `Q1=270°`/`J_PWR_TB=180°`, `SW1` + `SW2`, North-arc `12 V → 5 V / 5 A` PD buck + `J_12V_PD`)** with `GPIO 8` (`LCD_PWR_EN`, active-LOW) high-side `LCD_VCC` switching, `J_LCD` at `Y = +15.50 mm`, and **`J_BTN2` (`GPIO 44` / `RX`)** ready for dual-button rear control (`-115°` & `-65°` symmetrical sockets on both `02_V3` pedestals).
- [ ] **Firmware `LCD_PWR_EN` (`GPIO 8`) True 0-Lumen Cut-Off**: Drive LCD SPI/control pins (`GPIO 5/6/7/11/12`) `LOW` before setting `GPIO 8` `HIGH` during sleep (preventing ESD-diode back-powering), then re-run `GC9A01::begin()` when driving `GPIO 8` `LOW` on wake.
- [ ] **Firmware Dual-Button On-Screen Menu Navigation (`BTN1` `GPIO 9` + `BTN2` `GPIO 44`)**: Hardware is ready across all 3 PCB tiers (`Rev 4.16-THT`, `Rev 4.16-PCBA`, `Rev 5.2-AIO` - including onboard `SW2`/`SW4` bench switches!) and both `02_V3` pedestals (`-115°` & `-65°` symmetrical CW bayonet sockets) - either button opens the LCD quick menu, Button 1 steps down items (volume, brightness, test goal, sleep), and Button 2 selects.
- [x] **Tier 3 All-in-One Turnkey 4-Layer PCB Design & JLCPCB Economic PCBA Package (`PCB_V3/Tier3_AllInOne_Turnkey_PCB/`, `Rev 5.2-AIO`)**: Complete 4-layer KiCad schematic/PCB (`ERC: 0`, `DRC: 0`, `0` real-STEP PCB/enclosure collisions at `Z = 25.00 mm`), Gerbers ZIP, 3D STEP, and `55`-part / `24`-line `BOM.csv`/`CPL.csv` integrating `ESP32-S3-WROOM-1-N16R8` (`~$27.09` / 5 boards), `MAX98357AETE+T`, push-push `TF-01A` MicroSD, `TYPE-C16PIN` (`C393939`), **dual `5 V` (`J1` DNP `KF301`) / `12 V` USB-C PD (`J8` JST-XH → `TPS5450DDAR` `C114425` `5 A` buck)**, `AMS1117-3.3` (`C6186`), `AO3401A` LCD power switch, `SW1–SW4` (`B1`/`B2`), stocked `11× C15850` (zero `C45783`, zero WAGO `C2765055`), and SMD JST-XH headers (`J3–J9`, incl. **`J9` `BTN2` / `GPIO 44`**) *(pending JLCPCB Economic PCBA order & physical bench bring-up)*.
- [x] **`26E_V3_Power_USBC_PD_Adapter` CAD Insert (Shipped in `CAD_V3/` & `MakerWorld/`)**: Centered `-90°` `45°` quarter-turn bayonet rear power insert holding a standard `12 V` `CH224K` USB-C PD trigger module (feeds Tier 3 `J8` `12V_PD_IN`).
- [ ] **Firmware Software LED Current Limiter (`LedEngine.h`)**: Add configurable LED mA current capping so Ring + Tower builds stay safely under `3 A` when powered from `5 V / 3 A` USB-C on Tier 1 / Tier 2B carriers.
- [ ] **Software-Configurable GPIO Pin Mapping (`WebPortal` / `NVS`)**: Allow remapping any software-assignable peripheral GPIO pin (LED data, I2S `BCLK`/`LRC`/`DIN`, `GC9A01` SPI/control, `LCD_PWR_EN`, MicroSD `CS`/SPI, pushbutton) via Web Portal / NVS with safe defaults and conflict validation for custom wiring.
- [ ] **Single-Strip Spiral LED Tower Option (`LedEngine.h` + Optional Spiral `11_LED_Strip_Rod_Tower` CAD Variant)**: Support a single continuous LED strip spiralled around the tower from bottom to top (or top to bottom) as an alternative to the 4-strip vertical layout, with configurable direction, turns, and LED-count mapping so rotational beacon and vertical effects render smoothly.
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

- **100% Free & Open Source**: Source code, schematics, Carrier PCB `Rev 4.16` Gerbers (`Tier 1 THT` + `Tier 2B JLCPCB PCBA`), Tier 3 `Rev 5.2-AIO`, and 3D-printable V3 models are shared freely for personal non-commercial use.
- **Verified V3 Hardware & Print Profiles**: Complete V3 Bambu Studio `.3mf` plates (`Plate_01`–`Plate_09`, dual symmetrical `-115°`/`-65°` rear button sockets, `26E` USB-C PD insert) and STLs are in `MakerWorld/` and `CAD_V3/`, paired with `PCB_V3/`.
- **Proudly Vibe Coded & Transparent**: Built collaboratively with AI-assisted engineering alongside physical hardware validation (`ESP32-S3 SuperMini` + `Rev 4.16` PCB + `GC9A01` + V3 prints) and open for community review and pull requests.
