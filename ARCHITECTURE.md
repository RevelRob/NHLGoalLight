# System Architecture & Firmware Design (`v1.1.0.25-beta`)

This document describes the current software architecture, FreeRTOS task allocation, game state machine, streaming HTTP parser, LED/audio engines, and NVS configuration structure implemented in [NHL_Goal_Light](NHL_Goal_Light/NHL_Goal_Light.ino).

---

## 1. Architectural Philosophy

The firmware is built around embedded ESP32-S3 constraints:

1. **Non-Blocking Dual-Core Operation**: `LedEngine` renders frame-by-frame on Core 1 via `millis()`, while `AudioEngine` (priority 2) and `NhlClient` HTTPS polling (priority 1) run in dedicated FreeRTOS background tasks on Core 0 so network latency never stalls animations, buttons, or the Web Portal.
2. **Thread-Safe Shared State**: `AudioEngine` uses a `portMUX_TYPE` spinlock (`Core 0` solely owns `i2s.write()`), `EventLogManager` uses a spinlock, and `NhlClient` uses a FreeRTOS mutex (`stateMutex`) with atomic event draining (`takeEvents()`).
3. **Memory-Conscious HTTP Stream Parsing**: NHL `/play-by-play` responses often exceed 100 KB+. `NhlClient` avoids buffering the entire document by capturing a 3 KB header block (`headBlock`) and a fixed 4 KB `rollingBuf`, stopping as soon as `],"rosterSpots":` is seen. `/landing` fallback likewise streams only the top 4 KB.
4. **Resilient Wi-Fi & Captive Portal Fallback**: If no SSID is stored, Wi-Fi fails on boot (16 s timeout), or STA connection drops for > 45 s, the device automatically switches into SoftAP Captive Portal mode (`NHL-Goal-Light-Setup` @ `192.168.4.1`).

---

## 2. Multi-Core / FreeRTOS Task Allocation

On the dual-core **ESP32-S3 SuperMini**, tasks are allocated as follows:

```mermaid
graph TD
    subgraph Core0 ["Core 0: Audio Synthesis & NHL Network Polling"]
        TaskAudio["audioWorkerTask (Priority 2)<br/>22050 Hz 16-bit Stereo I2S -> MAX98357A"]
        TaskNHL["nhlPollTask (Priority 1)<br/>Streaming HTTPS /club-schedule, /play-by-play, /landing"]
    end

    subgraph Core1 ["Core 1: Arduino Main Loop & On-Demand OTA"]
        LoopMain["Arduino loop()"]
        TaskBtn["handleButton() (GPIO 9 + GPIO 0)"]
        TaskDNS["DNSServer (AP Captive Portal)"]
        TaskWeb["WebServer(80) Gzipped Portal & REST API"]
        TaskLED["LedEngine::update() (5-Mode 3D WS2812B)"]
        TaskClock["NhlClient::tick() (1s Clock Ticker)"]
        TaskOTA["CloudOtaTask (On-demand Core 1 task)"]
    end

    subgraph Memory ["Shared Thread-Safe State & NVS"]
        Mutex["NhlClient stateMutex + NhlEvents"]
        Config["SystemConfig + Preferences ('goallight')"]
        DelayQueue["TV Broadcast Delay Timers (pending*Time)"]
    end

    TaskNHL <-->|Mutex| Mutex
    TaskClock <-->|Mutex| Mutex
    LoopMain --> TaskBtn
    LoopMain --> TaskDNS
    LoopMain --> TaskWeb
    LoopMain --> TaskLED
    LoopMain --> TaskClock
    LoopMain -->|takeEvents| DelayQueue
    TaskWeb <--> Config
    DelayQueue --> TaskLED
    DelayQueue --> TaskAudio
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
| **AP_MODE** | None | Pixel 0 warm amber breath (`LED_AP_CONFIG`) | Silent | SoftAP `NHL-Goal-Light-Setup` + Captive DNS |
| **STATE_NO_GAME** | `30 min` | Configured `idle_effect` (or Off) | Silent | No games in weekly schedule |
| **STATE_FUTURE** | `10 min` | Configured `idle_effect` | Silent | `FUT` game queued in `UpcomingGame` |
| **STATE_PREGAME** | `15 sec` | Configured `idle_effect` | Silent | Game in `PRE` warmups |
| **STATE_LIVE (In Play)** | `3 sec` | Configured `idle_effect` | Silent | Streams `/play-by-play` + 1s local clock tick |
| **STATE_LIVE (Intermission)** | `15 sec` | Configured `idle_effect` *(intermission LED mode planned)* | Period buzzer (`3000 ms`) on entry | `inIntermission == true` |
| **CELEBRATING (Goal)** | Polling paused (`leds.isCelebrating()`) | 5 effects (`Beacon`, `Strobe`, `Breathe`, `Siren`, `Heartbeat`) | `TRACK_GOAL_HORN` (default `12000 ms`) | Delayed by `broadcast_delay_sec` minus stoppage age |
| **OPPONENT_GOAL** | `3 sec` | Amber flash (`3000 ms`) | Silent *(sound toggle planned)* | Only if `alert_opponent_goal` enabled |
| **STATE_FINAL** | `30 min` | `LED_VICTORY_RAINBOW` / Beacon / Strobe (`20 s`) on win | `TRACK_WIN_FANFARE` (`15000 ms`) on win | Waits for `broadcast_delay_sec` before ending `LIVE` |

*(Inspired by adaptive schedule/polling concepts from [hockeygamebot/hgb_bot/loop.py](../References/hockeygamebot/hgb_bot/loop.py).)*

---

## 4. TV Broadcast Delay & Score Safeguards

1. **Initial Mid-Game Snapshot**: On first poll after boot or team change (`initialSnapshot = true`), `NhlClient` records `lastWatchedScore` and `lastOpponentScore` silently without triggering a celebration.
2. **Disallowed / Overturned Goals**: Because celebrations trigger only on `watchedScore > lastWatchedScore`, a score decrement updates `lastWatchedScore` quietly without firing.
3. **Whistle-Compensated TV Delay**: When a goal occurs, `NHL_Goal_Light.ino` subtracts elapsed time since `lastStoppageMillis` (up to 60 s) from `config.broadcast_delay_sec` and schedules `pendingGoalCelebrationTime` / `pendingOpponentGoalTime` in `loop()`.
4. **Monotonic TV Clock History**: `WebPortal.h` maintains a 4-minute `arenaHistory` ring buffer in browser memory to project the delayed Target TV Clock and support 1-tap Whistle, Puck Drop, and Recent Arena Events synchronization.

---

## 5. HTTP Streaming & Parsing Strategy

`NhlClient.h` uses lightweight string-marker extraction (`extractInt`, `extractString`, `extractObject`) without `ArduinoJson`:
- **Schedule Discovery**: `GET /v1/club-schedule/{team}/week/now` parses each game object for `id`, `gameState`, `gameDate`, `startTimeUTC`, team abbreviations/names, `venue`, and TV `broadcasts`.
- **Live Play-by-Play Stream**: `GET /v1/gamecenter/{gameId}/play-by-play?_={millis}` reads 1 KB chunks, saving the first `3000` bytes (`headBlock` for `gameState`, scores, `periodDescriptor`, `clock`) and keeping a `4096`-byte `rolling` tail for the most recent plays, terminating the HTTP stream early at `],"rosterSpots":`.
- **Automatic Fallback**: If `/play-by-play` returns non-200 or an incomplete head block, `pollLandingFallback()` fetches `/v1/gamecenter/{gameId}/landing?_={millis}`.

---

## 6. LED Animation Subsystem (`LedEngine.h`)

`LedEngine` uses `Adafruit_NeoPixel` with dynamic pixel count (`4–300`, default `16`), `led_reverse` direction mapping, `brightness` (`0–255`), and `goal_classic_red` override (`RGB 245,15,15` vs. team primary color):
- **5 Goal Celebration Effects**:
  - `0` — Rotating Halogen Beacon (parabolic falloff + white hotspot)
  - `1` — High-Speed Arena Strobe (white / goal color / split flashes)
  - `2` — Team Colour Breathe (fast exponential sine pulse)
  - `3` — Dual Siren Flasher (wig-wag half-ring alternation)
  - `4` — Heartbeat Pulse (double-thump surge)
- **5 Idle Effects**: `0` Dark/Off, `1` Team Colour Breathe, `2` Solid Team Colour, `3` Candle/Ember Flicker, `4` Orbit Sweep.
- **Event Modes**: `LED_AP_CONFIG` (warm amber breath on pixel 0), `LED_OPPONENT_GOAL` (amber flash), `LED_POWER_PLAY` (gold chase on team base), `LED_VICTORY_RAINBOW` (HSV rainbow wheel).

---

## 7. Persistent Storage (`Config.h` & NVS `Preferences`)

Device settings are stored in NVS namespace `"goallight"` via `SystemConfig` (`Config.h` lines 77–124):

```cpp
struct SystemConfig {
  char device_name[33];
  char wifi_ssid[33];
  char wifi_pass[65];
  char ap_password[33];
  char primary_team[4];

  bool hw_lights_enabled;
  bool hw_speaker_enabled;
  bool hw_display_enabled;

  uint16_t num_leds;
  uint8_t led_layout;
  bool led_reverse;
  uint8_t idle_effect;

  uint8_t brightness;
  uint8_t volume_index;
  uint8_t celebration_sec;
  uint8_t effect_style;
  bool goal_classic_red;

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
};
```
