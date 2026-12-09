# Web Interface Specification & REST API (`v1.1.0.33-beta`)

The ESP32 hosts an embedded, zero-external-dependency Progressive Web App (PWA) configuration portal on port `80`. Editable source lives in [web_src/index.html](web_src/index.html) and is compiled via [scripts/build_web_portal.py](scripts/build_web_portal.py) into a gzipped `PROGMEM` header ([WebPortal.h](NHL_Goal_Light/WebPortal.h), served with `Content-Encoding: gzip`, `43,851` bytes in `v1.1.0.33-beta`).

---

## 1. Network Modes, Provisioning & Discovery

### A. Setup / Access Point Mode (SoftAP Captive Portal) & Improv USB
- **Improv Wi-Fi Serial (`ImprovSerial.h`)**: When connected via USB-C at `115200` baud (for example right inside the Web Flasher), Wi-Fi SSID/password can be provisioned directly without joining an AP.
- **SoftAP SSID**: `NHL-Goal-Light-Setup` (open by default, or WPA2 if `ap_password` ≥ 8 chars) at **`192.168.4.1`**. Runs in `WIFI_AP_STA` mode so nearby router scans (`/api/scan`) work reliably while hosting the SoftAP.
- **Captive Portal**: `DNSServer` redirects `*` queries to `192.168.4.1`; `WebServer::onNotFound` sends HTTP `302` to `/`. When accessed via `192.168.4.1` or captive-portal hostnames, the UI automatically opens the **System** tab.

### B. Normal Station Mode (STA)
- **Local IP**: Assigned via DHCP by home router.
- **Dynamic mDNS Hostname (`generateHostname`)**:
  - Default `"NHL Goal Light"` (or `"Goal Light"` / blank) $\rightarrow$ `http://goallight-<last4mac>.local` (e.g. `goallight-3a4f.local`) to prevent collisions across multiple units.
  - `"NHL Goal Light <Suffix>"` $\rightarrow$ `http://goallight-<suffix>.local`.
  - Any custom name (e.g. `"Man Cave"`) $\rightarrow$ `http://man-cave.local`.

---

## 2. UI Structure (5-Tab Layout + Developer Diagnostics Sub-Page)

The portal uses a dark obsidian theme (`#0d1117`), sticky 5-tab navigation bar, dynamic hardware visibility (`data-hw="lights|speaker|display"`), 3D/isometric HTML5 `<canvas>` LED previewers synchronized to wall-clock animation speeds, and a dirty-only sticky **Save & Apply Settings** bar:

1. **🚨 Live (`tab-live`)** *(Instant-Apply Dashboard)*:
   - Live Game Scoreboard card (Away/Home scores, period/clock pill, intermission & Power Play indicators, Last Official Play) + compact TV Delay nudges (`-5s/-1s/+1s/+5s`) with a jump button to **Sync**.
   - **Mute This Game** controls (`POST /api/game-mute`): Independently mute **Audio**, **Lights**, **Display**, or **All** for the active game without erasing saved preferences (resets automatically on next `gameId`).
   - Upcoming Game card (`Simple` / `Detailed` toggle with local-timezone start time, venue, TV broadcasts, and NHL.com GameCenter link).
   - Auto-saved Favourite Team dropdown (all 32 NHL franchises) + Auto-saved Quick Levels (Brightness slider, Volume 0–5 slider with instant 60 ms acoustic chirp).
2. **💡 Lights (`tab-lights`)** *(hidden automatically if `hwLights` is unchecked)*:
   - **5-Mode LED Arrangement**: `0` Ring Only, `1` 4 Parallel Strips, `2` Center Rod Spiral (Part 11), `3` Ring + 4 Parallel Strips, `4` Ring + Center Rod Spiral (`4–300` total pixels).
   - **4 Parallel Strips Corner & Direction Mapper**: Fixed strip identity colors (**#1 Red**, **#2 Green**, **#3 Blue**, **#4 Purple**) with single-strip isolate finder, per-strip `↑ Bot→Top` / `↓ Top→Bot` toggle, quick presets (`Serpentine ↑↓↑↓`, `All ↑↑↑↑`, `All ↓↓↓↓`), and physical corner dropdown matching the top-down view facing the screen: **`↙ 45° Front-Left`**, **`↖ 135° Back-Left`**, **`↗ 225° Back-Right`**, **`↘ 315° Front-Right`**.
   - **Live Visual Alignment Finder**: Drives hardware markers (`Red` = Front, `Green` = `+1 CW / Right`, `Cyan` = Ring CW orbit, `Amber` = Bottom→Top pulse) synced to the 3D `<canvas>` preview.
   - **9 Idle Lighting Modes (`0–8`)**: `0` Dark / Off, `1` Team Colour Breathe, `2` Solid Team Colour, `3` Candle / Ember Flicker, `4` Orbit Sweep, `5` Team Colour Stripes, `6` Aurora, `7` Yule Fire, `8` Snowfall — each with an individual speed slider (`25–250%`).
   - **Companion WLED UDP Sync (`DNRGB` port `21324`)**: Enable toggle, target IP/host, WLED LED count (`1–300`), and mode (`Events Only` vs `Always Mirror`).
3. **⚡ Events (`tab-events`)**:
   - Goal celebration pattern (`0–4`) with per-effect speed sliders (`25–250%`), **Rotating Halogen Beacon** options (Fade Profile: `Classic Halogen` / `Symmetric Smooth` / `Sharp Tail`, plus `Dual Opposed 180°` reflector toggle), **Use Classic Stadium Red** toggle, Celebration Duration (`5–30 s`), plus expandable 3D `<canvas>` visualiser drawers and enable/sound/color/speed options for Opponent Goal, Power Play, Period Buzzer, Intermission Glow (`Calm Breathe`, `Dim Solid`, `Dark Off`), and Game Victory Fanfare.
   - **Event Simulator Studio**: Test any event, override goal effect/color, toggle Lights/Sound/Display outputs, or click **Stop / Idle**.
4. **📺 Sync (`tab-sync`)**:
   - TV Broadcast Delay slider (`0–180 s`) + broadcaster presets, Learned Feed Lag compensation (`0–25 s`, default `6 s`), **Game Clock Matcher** (`Official` vs `Target TV` clocks, Direct MM:SS Clock Match, **`I Just Saw the Goal on TV!`** one-tap calibration via `POST /api/sync-saw-goal`, `1-Tap Whistle on TV`, `Puck Drop on TV`), and Recent Arena Events timeline (`recentResumes[6]`).
   - Arena & Device Time Diagnostics (`NTP`, `NHL Server Date`, `Cloudflare Age`, `Last Play Latency`, Copy Live Feed JSON).
5. **⚙️ System (`tab-system`)**:
   - Wi-Fi scanner & credentials + working show/hide password eye toggles + optional Hotspot password.
   - Goal Light Name (with live mDNS URL preview) and Attached Hardware Modules toggles (`WS2812B LEDs`, `MAX98357A Audio`, `GC9A01 Circular LCD`).
   - **GC9A01 Display Settings**: Software brightness (`20–255`), Orientation (`0° / 90° / 180° / 270°`), and **Mirror Display** (`display_mirror`) toggle for alternate 7-pin panels. *(Hardware pinout reference moved to GitHub README & MakerWorld docs.)*
   - **Firmware & Updates**: Persistent release channel selector (**Stable Only** vs **Include Beta / Pre-release + newer Stable**), automatic Core 0 background GitHub check (every 6 h) + manual **Check Now**, **1-Click Cloud OTA** (including Stable rollback when switching back from Beta), and Manual `.bin` OTA upload.
   - Community links and entry button to **Developer & Diagnostics (`#tab-dev`)**.
6. **🛠️ Developer & Diagnostics (`#tab-dev` Sub-Page)**:
   - **Live Telemetry Log**: Streams incremental entries (`GET /api/telemetry?since=<seq>`) from the `160`-entry `EventLog` ring buffer (`Paused`/`Live`, Copy, Download, and `scripts/watch_live.py` instructions) + `Force NHL Poll` (`POST /api/nhl-poll`).
   - **Hardware Bench Test Studio (`POST /api/bench-test`)**: Independent physical verification buttons for the `GC9A01` screen (`Color Bars`, `Alignment Grid`, `Mock Scoreboard`, `Goal Splash`, `Sleep / Off`, plus live Brightness, Rotation, and Mirror controls) and `MAX98357A` speaker (`60ms Chirp`, `180-1800Hz Sweep`, `Goal Horn`, `Buzzer`, `Charge`, `Opp Buzz`, `Win Fanfare`, `Stop`), even during bench testing.
   - **Maintenance**: Device Host / IP, Free Heap, Reset Factory Defaults (`POST /api/factory-reset`), and Reboot Goal Light (`POST /api/reboot`).

---

## 3. Complete 32-Team Color & Abbreviation Database (`Teams.h`)

Colors below match [Teams.h](NHL_Goal_Light/Teams.h) (note `WebPortal.h` `TEAMS` list differs slightly on `OTT` `#DA1A32` and `UTA` `#79CAEC`):

| Abbrev | Team Name | Primary RGB / Hex (`Teams.h`) | Secondary RGB / Hex (`Teams.h`) |
| :---: | :--- | :---: | :---: |
| **ANA** | Anaheim Ducks | `#F47A38` `(244,122,56)` | `#B9975B` `(185,151,91)` |
| **BOS** | Boston Bruins | `#FFB81C` `(255,184,28)` | `#000000` `(0,0,0)` |
| **BUF** | Buffalo Sabres | `#002654` `(0,38,84)` | `#FCB514` `(252,181,20)` |
| **CGY** | Calgary Flames | `#C8102E` `(200,16,46)` | `#F1BE48` `(241,190,72)` |
| **CAR** | Carolina Hurricanes | `#CC0000` `(204,0,0)` | `#000000` `(0,0,0)` |
| **CHI** | Chicago Blackhawks | `#CF0A2C` `(207,10,44)` | `#000000` `(0,0,0)` |
| **COL** | Colorado Avalanche | `#6F263D` `(111,38,61)` | `#236192` `(35,97,146)` |
| **CBJ** | Columbus Blue Jackets | `#002654` `(0,38,84)` | `#CE1126` `(206,17,38)` |
| **DAL** | Dallas Stars | `#006847` `(0,104,71)` | `#8F8F8C` `(143,143,140)` |
| **DET** | Detroit Red Wings | `#CE1126` `(206,17,38)` | `#FFFFFF` `(255,255,255)` |
| **EDM** | Edmonton Oilers | `#041E42` `(4,30,66)` | `#FF4C00` `(255,76,0)` |
| **FLA** | Florida Panthers | `#041E42` `(4,30,66)` | `#C8102E` `(200,16,46)` |
| **LAK** | Los Angeles Kings | `#111111` `(17,17,17)` | `#A2AAAD` `(162,170,173)` |
| **MIN** | Minnesota Wild | `#154734` `(21,71,52)` | `#A6192E` `(166,25,46)` |
| **MTL** | Montreal Canadiens | `#AF1E2D` `(175,30,45)` | `#192168` `(25,33,104)` |
| **NSH** | Nashville Predators | `#FFB81C` `(255,184,28)` | `#041E42` `(4,30,66)` |
| **NJD** | New Jersey Devils | `#CE1126` `(206,17,38)` | `#000000` `(0,0,0)` |
| **NYI** | New York Islanders | `#00539B` `(0,83,155)` | `#F47920` `(244,121,32)` |
| **NYR** | New York Rangers | `#0038A8` `(0,56,168)` | `#CE1126` `(206,17,38)` |
| **OTT** | Ottawa Senators | `#C8102E` `(200,16,46)` | `#D69F3D` `(214,159,61)` |
| **PHI** | Philadelphia Flyers | `#F74902` `(247,73,2)` | `#000000` `(0,0,0)` |
| **PIT** | Pittsburgh Penguins | `#FCB514` `(252,181,20)` | `#000000` `(0,0,0)` |
| **SJS** | San Jose Sharks | `#006D75` `(0,109,117)` | `#EA7200` `(234,114,0)` |
| **SEA** | Seattle Kraken | `#001628` `(0,22,40)` | `#99D9D9` `(153,217,217)` |
| **STL** | St. Louis Blues | `#002F87` `(0,47,135)` | `#FCB514` `(252,181,20)` |
| **TBL** | Tampa Bay Lightning | `#002868` `(0,40,104)` | `#FFFFFF` `(255,255,255)` |
| **TOR** | Toronto Maple Leafs | `#00205B` `(0,32,91)` | `#FFFFFF` `(255,255,255)` |
| **UTA** | Utah Hockey Club | `#71AFE5` `(113,175,229)` | `#090909` `(9,9,9)` |
| **VAN** | Vancouver Canucks | `#00205B` `(0,32,91)` | `#00843D` `(0,132,61)` |
| **VGK** | Vegas Golden Knights | `#B4975A` `(180,151,90)` | `#333F48` `(51,63,72)` |
| **WSH** | Washington Capitals | `#041E42` `(4,30,66)` | `#C8102E` `(200,16,46)` |
| **WPG** | Winnipeg Jets | `#041E42` `(4,30,66)` | `#004C97` `(0,76,151)` |

---

## 4. REST API Endpoints (`NHL_Goal_Light.ino`)

| Method & Path | Purpose | Request / Response Summary |
| :--- | :--- | :--- |
| `GET /` | Main Web Portal | Serves gzipped `INDEX_HTML_GZ` (`PROGMEM`) with `Content-Encoding: gzip` & `no-cache` |
| `GET /manifest.json` | PWA Manifest | Serves `PWA_MANIFEST_JSON` (`application/manifest+json`) |
| `GET /icon.png` *(+ Apple icons, `/favicon.ico`)* | App Icon | Serves `192×192` PNG (`ICON_192_PNG`, `3566` bytes) |
| `GET /api/status` | Live Status | Returns `system` (`connected`, `isApMode`, `hostname`, `deviceName`, `team`, `freeHeap`, `version`, `muteAudio`/`muteLights`/`muteDisplay`, `otaCheck`), `game` (`state`, scores, period, clocks, `apiAge`, `recentResumes[]`, `recentPlays[]`), and `upcoming` |
| `GET /api/config` | Read Configuration | Returns persistent `SystemConfig` JSON (LED geometry & `stripPos`/`stripTopDown`, `animSpeed[]`, `beaconProfile`/`beaconDual`, `idleEffect`, display `rotation`/`mirror`/`brightness`, `wled*`, `otaBetaChannel`, `feedLagSec`, event flags, Wi-Fi/AP) |
| `POST /api/config` | Save Configuration | Parses JSON keys, clamps geometry & speeds, updates LED/Display/OTA state, writes NVS, schedules 1.5 s reboot if Wi-Fi changed or leaving AP mode |
| `POST /api/quick-set` | Instant Save | Persists `brightness` (`5–255`), `volume` (`0–5`), `broadcastDelay` (`0–180`), `feedLagSec` (`0–25`), `team`, display preview tweaks, and optional `chirp` directly to NVS |
| `POST /api/game-mute` | Granular Game Mute | Sets `{ audio, lights, display }` mute flags for the active game; auto-clears when `gameId` advances |
| `POST /api/sync-saw-goal` | Goal-Tap Sync | Calibrates TV broadcast delay & `feed_lag_sec` from live TV goal confirmation (`"I Just Saw the Goal on TV!"`) |
| `POST /api/led-align` | Live LED Alignment | Toggles `LED_ALIGN_TEST` (`active`, `subMode: 0|1|2`, `stripIdx` single-strip isolation) with unsaved geometry preview parameters |
| `POST /api/test` | Event Simulator | Accepts `{ event: "goal\|opponent\|powerplay\|buzzer\|intermission\|win\|stop", effect: 0..4, light: bool, horn: bool, display: bool }` |
| `POST /api/bench-test` | Hardware Bench Studio | Accepts `{ type: "audio_chirp\|audio_sweep\|audio_horn\|audio_buzzer\|audio_pp\|audio_opp\|audio_win\|audio_stop\|disp_colors\|disp_align\|disp_mock\|disp_goal\|disp_sleep" }` |
| `GET /api/scan` & `POST /api/scan` | Wi-Fi Scanner | `POST` triggers async scan (`WIFI_AP_STA` safe); `GET` returns `202 {"scanning":true}` or array `[{ ssid, rssi, secure }]` |
| `GET /api/logs` | Plain Telemetry Log | Returns `text/plain` ring buffer (`160` entries, optional `?since=`) from `EventLogManager` |
| `GET /api/telemetry` | Structured Stream | Combined `system`, `game`, `pending` delay queues, `lastSeq`, and incremental `logs[]` since `?since=<seq>` (used by `#tab-dev` & `scripts/watch_live.py`) |
| `POST /api/nhl-poll` | Force NHL Poll | Immediately wakes Core 0 `nhlPollTask` for an instant refresh |
| `GET /api/update-check` & `POST /api/update-check` | OTA Release Check | `GET` returns cached GitHub check state; `POST` checks GitHub Releases honoring `ota_beta_channel` |
| `POST /api/update` | Manual OTA Upload | Multipart `.bin` upload via `Update` library (rejects `merged` filenames) |
| `POST /api/ota-cloud` | 1-Click Cloud OTA | Accepts `{ url }` and launches `cloudOtaTask` on Core 1 |
| `GET /api/ota-status` | Cloud OTA Progress | Returns `{ inProgress, percent, bytesWritten, totalBytes, success, failed, message }` |
| `POST /api/factory-reset` | Factory Reset | Clears NVS `"goallight"` settings and schedules reboot into initial AP Setup Mode |
| `POST /api/reboot` | Graceful Reboot | Returns `{"success":true}` and schedules `ESP.restart()` in `600 ms` |
