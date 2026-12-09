# System Architecture & Firmware Design (`v1.1.0.33-beta`)

This document describes the software architecture, FreeRTOS task allocation, game state machine, streaming HTTP parser, LED/audio/display engines, WLED mirroring, USB provisioning, and NVS configuration structure implemented in [NHL_Goal_Light](NHL_Goal_Light/NHL_Goal_Light.ino).

---

## 1. Architectural Philosophy

The firmware is built around embedded ESP32-S3 constraints:

1. **Non-Blocking Dual-Core Operation**: `LedEngine` (plus companion WLED UDP) and `DisplayEngine` (native 40 MHz SPI `GC9A01`) render on Core 1 via `millis()`, while `AudioEngine` (priority 2), `NhlClient` HTTPS polling (priority 1), and the 6-hour GitHub release checker (`otaCheckTask`, priority 1) run on Core 0 so TLS latency never stalls animations, buttons, or the Web Portal.
2. **Thread-Safe Shared State**: `AudioEngine` uses a `portMUX_TYPE` spinlock (`Core 0` solely owns `i2s.write()`), `EventLogManager` (`160` entries in [EventLog.h](NHL_Goal_Light/EventLog.h)) uses a spinlock, and `NhlClient` uses a FreeRTOS mutex (`stateMutex`) with atomic event draining (`takeEvents()`).
3. **Memory-Conscious HTTP Stream Parsing**: NHL `/play-by-play` responses often exceed 100 KB+. `NhlClient` avoids buffering the entire document by capturing a 3 KB header block (`headBlock`) and a fixed 4 KB `rollingBuf`, stopping as soon as `],"rosterSpots":` is seen. `/landing` fallback likewise streams only the top 4 KB.
4. **Resilient Wi-Fi, USB Improv & Captive Portal Fallback**: Wi-Fi can be provisioned directly over USB-C via `ImprovSerial.h` (`115200` baud) right after Web Flashing. Otherwise, if no SSID is stored, Wi-Fi fails on boot (16 s timeout), or STA connection drops for > 45 s, the device starts `WIFI_AP_STA` SoftAP Captive Portal mode (`NHL-Goal-Light-Setup` @ `192.168.4.1`, keeping `/api/scan` operational).

---

## 2. Multi-Core / FreeRTOS Task Allocation

On the dual-core **ESP32-S3 SuperMini**, tasks are allocated as follows:

```mermaid
graph TD
    subgraph Core0 ["Core 0: Audio, NHL Polling & GitHub OTA Check"]
        TaskAudio["audioWorkerTask (Priority 2)<br/>22050 Hz 16-bit Stereo I2S -> MAX98357A"]
        TaskNHL["nhlPollTask (Priority 1)<br/>Streaming HTTPS /club-schedule, /play-by-play, /landing"]
        TaskCheckOTA["otaCheckTask (Priority 1, Every 6h)<br/>GitHub Releases Check (Stable vs Beta)"]
    end

    subgraph Core1 ["Core 1: Arduino Main Loop & On-Demand Cloud OTA"]
        LoopMain["Arduino loop()"]
        TaskImprov["ImprovSerial::poll() (USB 115200 Wi-Fi)"]
        TaskBtn["handleButton() (GPIO 9 + GPIO 0)"]
        TaskDNS["DNSServer (AP Captive Portal)"]
        TaskWeb["WebServer(80) Gzipped Portal, /api/telemetry & Bench Test"]
        TaskLED["LedEngine::update() (71 FPS WS2812B + WLED UDP :21324)"]
        TaskDisp["DisplayEngine::update() (Native 40 MHz SPI GC9A01)"]
        TaskClock["NhlClient::tick() (1s Clock Ticker)"]
        TaskOTA["CloudOtaTask (On-demand Core 1 Flash)"]
    end

    subgraph Memory ["Shared Thread-Safe State & NVS"]
        Mutex["NhlClient stateMutex + NhlEvents"]
        Logs["EventLog Ring Buffer (160 entries)"]
        Config["SystemConfig + Preferences ('goallight')"]
        DelayQueue["TV Delay Queue, Mute State & Rollback Cancel"]
    end

    TaskNHL <-->|Mutex| Mutex
    TaskClock <-->|Mutex| Mutex
    LoopMain --> TaskImprov
    LoopMain --> TaskBtn
    LoopMain --> TaskDNS
    LoopMain --> TaskWeb
    LoopMain --> TaskLED
    LoopMain --> TaskDisp
    LoopMain --> TaskClock
    LoopMain -->|takeEvents| DelayQueue
    TaskWeb <--> Config
    TaskWeb --> Logs
    DelayQueue --> TaskLED
    DelayQueue --> TaskAudio
    DelayQueue --> TaskDisp
```

---

## 3. High-Level Game State Machine

`NhlClient` transitions through states using `/club-schedule/{team}/week/now` and `/gamecenter/{gameId}/play-by-play` (with `/landing` fallback):

```mermaid
stateDiagram-v2
    [*] --> BOOT: Power On
    BOOT --> WIFI_CONNECT: Init LEDs, Audio & Read NVS
    
    WIFI_CONNECT --> AP_MODE: No SSID / 16s Connect Timeout / 4s Button Hold / 45s Wi-Fi Loss
    AP_MODE --> BOOT: Wi-Fi Credentials Saved & Reboot
    
    WIFI_CONNECT --> IDLE_NO_GAME: Wi-Fi Connected
    
    IDLE_NO_GAME --> FUTURE: Upcoming Game Found (FUT)
    FUTURE --> PREGAME: GameState = PRE
    PREGAME --> LIVE_GAME: GameState = LIVE / CRIT
    
    state LIVE_GAME {
        [*] --> IN_PLAY
        IN_PLAY --> INTERMISSION: clock.inIntermission == true
        INTERMISSION --> IN_PLAY: Next Period Started
        IN_PLAY --> CELEBRATING: watchedScore > lastWatchedScore
        CELEBRATING --> IN_PLAY: celebration_sec Elapsed
        IN_PLAY --> OPPONENT_GOAL: opponentScore > lastOpponentScore
        OPPONENT_GOAL --> IN_PLAY: 3s Alert Elapsed
    }
    
    LIVE_GAME --> POSTGAME: GameState = FINAL / OFF (after TV Delay)
    POSTGAME --> CELEBRATING_WIN: watchedScore > opponentScore
    POSTGAME --> IDLE_NO_GAME: Loss / Next Discovery
    CELEBRATING_WIN --> IDLE_NO_GAME: 20s Win Fanfare Elapsed
```

### State & Polling Behavior (`NhlClient::adjustInterval()`)

| State | Polling Interval | LED Behavior | Audio Behavior | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **AP_MODE** | None | Pixel 0 warm amber breath (`LED_AP_CONFIG`) | Silent | SoftAP `NHL-Goal-Light-Setup` (`WIFI_AP_STA`) + Captive DNS |
| **STATE_NO_GAME** | `30 min` | Configured `idle_effect` (`0..8`) | Silent | No games in weekly schedule |
| **STATE_FUTURE** | `10 min` | Configured `idle_effect` (`0..8`) | Silent | `FUT` game queued in `UpcomingGame` |
| **STATE_PREGAME** | `15 sec` | Configured `idle_effect` (`0..8`) | Silent | Game in `PRE` warmups |
| **STATE_LIVE (In Play)** | `3 sec` | Configured `idle_effect` (`0..8`) | Silent | Streams `/play-by-play` + 1s clock + `situationCode` PP |
| **STATE_LIVE (Intermission)** | `15 sec` | `LED_INTERMISSION` (`Calm Breathe`, `Dim Solid`, `Dark Off`) | Period buzzer (`3000 ms`) on entry | `inIntermission == true` |
| **CELEBRATING (Goal)** | Polling paused (`leds.isCelebrating()`) | 5 effects (`71 FPS` Halogen Beacon, Strobe, Breathe, Siren, Heartbeat) | `TRACK_GOAL_HORN` (default `12000 ms`) | Delayed by `broadcast_delay_sec` minus `apiCacheAge` & `feed_lag_sec`; suppressed if muted |
| **OPPONENT_GOAL** | `3 sec` | Amber or Red flash (`3000 ms`) | `TRACK_OPPONENT_BUZZ` (toggleable) | Only if `alert_opponent_goal` enabled |
| **STATE_FINAL** | `30 min` | `LED_VICTORY_RAINBOW` / Beacon / Strobe (`20 s`) on win | `TRACK_WIN_FANFARE` (`15000 ms`) on win | Waits for `broadcast_delay_sec` before ending `LIVE` |

*(Inspired by adaptive schedule/polling concepts from [hockeygamebot/hgb_bot/loop.py](../References/hockeygamebot/hgb_bot/loop.py).)*

---

## 4. TV Broadcast Delay, Feed Lag & Score Safeguards

1. **Initial Mid-Game Snapshot**: On first poll after boot or team change (`initialSnapshot = true`), `NhlClient` records `lastWatchedScore` and `lastOpponentScore` silently without triggering a celebration.
2. **Disallowed / Overturned Goal Rollback**: If `watchedScore` drops back before a queued TV-delayed goal timer fires, `NHL_Goal_Light.ino` actively cancels `pendingGoalCelebrationTime` so an overturned goal never blasts on TV delay; if already past trigger, `lastWatchedScore` updates quietly.
3. **Cache Age + Learned Feed-Lag Compensation**: Each live poll parses Cloudflare's `Age` HTTP header (`apiCacheAge`) and adds `config.feed_lag_sec` (`0–25 s`, default `6 s`) to estimate total upstream API lag, subtracting it from `config.broadcast_delay_sec` (`0–180 s`) before scheduling `pending*Time` in `loop()`.
4. **One-Tap Goal Calibration & Faceoff History**: `NhlClient` retains up to `6` recent puck-drop timestamps (`recentResumes[6]`), enabling retroactive faceoff syncing and `"I Just Saw the Goal on TV!"` (`POST /api/sync-saw-goal`) to dial in `broadcast_delay_sec` and `feed_lag_sec` cleanly during a broadcast.
5. **Granular Game Mute**: `POST /api/game-mute` tracks independent `muteAudio`, `muteLights`, and `muteDisplay` flags for the active `gameId`, putting the LCD to sleep (`DISPOFF+SLPIN`) or clearing LEDs/I2S without altering saved settings, and resets automatically on the next game.

---

## 5. HTTP Streaming & Parsing Strategy

`NhlClient.h` uses lightweight string-marker extraction (`extractInt`, `extractString`, `extractObject`) without `ArduinoJson`:
- **Schedule Discovery**: `GET /v1/club-schedule/{team}/week/now` parses each game object for `id`, `gameState`, `gameDate`, `startTimeUTC`, team abbreviations/names, `venue`, and TV `broadcasts`.
- **Live Play-by-Play Stream**: `GET /v1/gamecenter/{gameId}/play-by-play?_={millis}` parses the `Age` and `Date` headers, reads `1 KB` chunks, saves the first `3000` bytes (`headBlock` for `gameState`, scores, `situationCode`, `periodDescriptor`, `clock`), keeps a `4096`-byte `rolling` tail for recent plays, and terminates early at `],"rosterSpots":`.
- **Automatic Fallback**: If `/play-by-play` returns non-200 or an incomplete head block, `pollLandingFallback()` fetches `/v1/gamecenter/{gameId}/landing?_={millis}`.

---

## 6. LED & Display Subsystems (`LedEngine.h` & `DisplayEngine.h`)

- **`LedEngine.h`**: Uses `Adafruit_NeoPixel` (`4–300` pixels across `5` physical layouts including 4-strip corner mapping `strip_pos[4]`/`strip_top_down[4]`), channel-lifted team colors (`peak 240/230`) with hue-safe 2-color blending, `goal_classic_red` pure crimson (`255,0,0`) override, `anim_speed[17]` wall-clock speed scaling (`25–250%`), and optional companion **WLED UDP (`DNRGB`, port `21324`)** streaming:
  - **5 Goal Effects (`0–4`)**: `71 FPS` gamma-corrected Rotating Halogen Beacon (`beacon_profile` `0..2`, `beacon_dual` `180°`), Arena Strobe, Team Colour Breathe, Dual Siren Flasher, Heartbeat Pulse.
  - **9 Idle Effects (`0–8`)**: `0` Dark/Off, `1` Team Breathe, `2` Solid Team, `3` Candle/Ember, `4` Orbit Sweep, `5` Team Colour Stripes, `6` Aurora, `7` Yule Fire, `8` Snowfall.
  - **Event Modes**: `LED_AP_CONFIG`, `LED_OPPONENT_GOAL`, `LED_POWER_PLAY`, `LED_PERIOD_BUZZER`, `LED_INTERMISSION`, `LED_VICTORY_RAINBOW`, and `LED_ALIGN_TEST` (including single-strip `#1–#4` color finder).
- **`DisplayEngine.h`**: Zero-dependency native `40 MHz` SPI `GC9A01` 240×240 driver with 4 rotations (`0°–270°`), `display_mirror` MADCTL toggle (`{0x08,0xA8,0xC8,0x68}` vs `{0x48,0x28,0x88,0xE8}`), software RGB565 dimming (`20–255`), `DISPOFF+SLPIN` sleep, live scoreboard + event overlays, and 4 Hardware Bench Test patterns.

---

## 7. Persistent Storage (`Config.h` & NVS `Preferences`)

Device settings are stored in NVS namespace `"goallight"` via `SystemConfig` ([Config.h](NHL_Goal_Light/Config.h) lines 86–182):

```cpp
enum AnimSpeedSlot : uint8_t {
  SPD_GOAL_BEACON = 0, SPD_GOAL_STROBE, SPD_GOAL_BREATHE, SPD_GOAL_SIREN, SPD_GOAL_HEARTBEAT,
  SPD_OPPONENT, SPD_POWERPLAY, SPD_BUZZER, SPD_INTERMISSION, SPD_VICTORY,
  SPD_IDLE_BREATHE, SPD_IDLE_CANDLE, SPD_IDLE_ORBIT, SPD_IDLE_STRIPES,
  SPD_IDLE_AURORA, SPD_IDLE_FIRE, SPD_IDLE_SNOW, ANIM_SPEED_COUNT
};

struct SystemConfig {
  char device_name[33];
  char wifi_ssid[33];
  char wifi_pass[65];
  char ap_password[33];
  char primary_team[4];

  bool hw_lights_enabled;
  bool hw_speaker_enabled;
  bool hw_display_enabled;
  uint8_t display_rotation;
  bool display_mirror;
  uint8_t display_brightness;

  uint16_t num_leds;
  uint8_t led_layout;
  uint16_t ring_leds;
  uint16_t strip_leds;
  uint16_t spiral_leds;
  uint8_t spiral_turns;
  bool led_ring_first;
  uint16_t led_ring_offset;
  bool led_reverse;
  uint8_t led_strip_offset;
  bool led_strip_reverse;
  bool led_strip_serpentine;
  bool led_vertical_flip;
  uint8_t strip_pos[4];
  bool strip_top_down[4];
  uint8_t idle_effect;

  uint8_t brightness;
  uint8_t volume_index;
  uint8_t celebration_sec;
  uint8_t effect_style;
  bool goal_classic_red;
  uint8_t beacon_profile;
  bool beacon_dual;

  bool alert_opponent_goal;
  bool alert_opponent_sound;
  uint8_t alert_opponent_color;

  bool alert_power_play;
  bool alert_power_play_sound;
  uint8_t alert_power_play_color;

  bool alert_period_buzzer;
  bool alert_period_buzzer_sound;
  uint8_t alert_period_buzzer_color;

  bool alert_intermission;
  uint8_t alert_intermission_style;

  bool alert_game_win;
  bool alert_game_win_sound;
  uint8_t alert_game_win_effect;

  uint16_t broadcast_delay_sec;
  uint8_t feed_lag_sec;

  bool wled_enabled;
  bool wled_events_only;
  char wled_host[40];
  uint16_t wled_leds;

  uint8_t anim_speed[ANIM_SPEED_COUNT];
  bool ota_beta_channel;
};
```
