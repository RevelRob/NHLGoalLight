# In-Game Event, Lighting, Audio & Display Matrix (`v1.1.0.33-beta`)

This document specifies all in-game hockey events, idle lighting modes, 71 FPS gamma-corrected 3D LED patterns in [LedEngine.h](NHL_Goal_Light/LedEngine.h), synthesized I2S audio cues in [AudioEngine.h](NHL_Goal_Light/AudioEngine.h), native `GC9A01` screens in [DisplayEngine.h](NHL_Goal_Light/DisplayEngine.h), companion **WLED UDP (`DNRGB`)** mirroring, and per-game muting.

---

## 1. Event Behavior Matrix

| Event | Trigger Condition | Visual Light Pattern | I2S Synth Track *(MicroSD `.mp3` Planned)* | `GC9A01` LCD Screen | Duration | Status |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **🚨 Preferred Team Goal** | `watchedScore > lastWatchedScore` | Selected Goal Style (`0–4`) in Team Colours or Classic Red `(255,0,0)` | `TRACK_GOAL_HORN` (`285/356/440 Hz` air horn) | `DISP_EVENT_GOAL` | `5–30 s` (`celebration_sec`, default `12 s`) | **Live + Simulator** |
| **🥅 Opponent Goal** | `opponentScore > lastOpponentScore` | `LED_OPPONENT_GOAL`: Subdued Amber or Red Warning flash | `TRACK_OPPONENT_BUZZ` (`195→145 Hz`, toggleable) | `DISP_EVENT_OPP` | `3 s` live (`4 s` sim) | **Live + Simulator** |
| **⚡ Power Play** | `situationCode` man advantage (`watchedSkaters > oppSkaters`) | `LED_POWER_PLAY`: Vibrant Gold or Team Colour chase + wave | `TRACK_GAME_START` (charge arpeggio, toggleable) | `DISP_EVENT_PP` | `8 s` | **Live + Simulator** |
| **🚨 Period Start / End Buzzer** | Period change (`period > 1`) or intermission entry | `LED_PERIOD_BUZZER`: Classic Red or Team Colour arena buzzer | `TRACK_PERIOD_HORN` (`120/360 Hz` harsh buzzer) | `DISP_EVENT_BUZZER` | `2.5 s` live (`3 s` sim) | **Live + Simulator** |
| **☕ Intermission Glow** | `clock.inIntermission == true` | `LED_INTERMISSION`: `Calm Breathe`, `Dim Solid`, or `Dark Off` | None *(Simulator plays `TRACK_PERIOD_HORN`)* | Live Intermission Scoreboard | Intermission duration | **Live + Simulator** |
| **🏆 Preferred Team Win** | `FINAL`/`OFF` & `watchedScore > opponentScore` | `LED_VICTORY_RAINBOW`, Beacon, or Strobe (`alert_game_win_effect`) | `TRACK_WIN_FANFARE` (G4-C5-E5-G5 charge) | `DISP_EVENT_WIN` | `20 s` (`15 s` audio) | **Live + Simulator** |
| **❌ Disallowed Goal** | `watchedScore < lastWatchedScore` | Cancels any queued TV-delayed pending goal celebration silently | Silent | Live Scoreboard | — | **Live** |
| **🔇 Granular Game Mute** | Live Tab $\rightarrow$ `Audio` / `Lights` / `Display` / `All` | Clears/suppresses LEDs if `Lights` muted | Silences I2S if `Audio` muted | Enters `DISPOFF+SLPIN` sleep if `Display` muted | Active `gameId` only | **Live** |
| **🎯 Visual Alignment Test** | Lights Tab $\rightarrow$ Alignment / `#1–#4` Isolate Finder | Front/CW/Up markers or single-strip color isolation (`#1 Red`, `#2 Green`, `#3 Blue`, `#4 Purple`) | Silent | Live / Bench Screen | Up to `5 min` auto-timeout | **Live Interactive** |
| **🛠️ Bench Test Studio** | `#tab-dev` $\rightarrow$ Hardware Bench Test | Unchanged | `TRACK_SWEEP` (`180→1800 Hz`) + all tracks | `DISP_TEST_COLORS`, `ALIGN`, `MOCK`, `GOAL`, `SLEEP` | `10–60 s` / manual | **Live Interactive** |
| **📶 AP Setup Mode** | Boot w/o Wi-Fi, 4s button hold, or 45s Wi-Fi loss | `LED_AP_CONFIG`: Pixel 0 warm amber breath (`RGB 255,120,0`) | Silent | Idle Status | Until Wi-Fi configured | **Live** |
| **🧪 Button Trigger** | Double-press (`GPIO 9`/`0`) | Selected `effect_style` | `TRACK_TEST_HORN` / Goal Horn | `DISP_EVENT_GOAL` | `celebration_sec` | **Live** |

---

## 2. Goal Celebration & Idle Light Modes (`LedEngine.h`)

All animations scale in real time using 17 wall-clock speed slots (`anim_speed[17]`, `25–250%`, `100% = 1.0x`), channel-lifted team colors (`peak 240/230` + hue-safe 2-color blending), and optional mirror streaming to a companion **WLED** controller over UDP **`DNRGB` (port `21324`)** (`Events Only` or `Always Mirror`).

### A. 5 Goal Celebration Styles (`effect_style = 0..4`)
Goal colors default to the active team's channel-lifted `primaryRGB` / `secondaryRGB` (`Teams.h`) or pure **Classic Stadium Red** (`RGB 255,0,0`) with warm halogen core when `goal_classic_red` is enabled (works on both live goals and Event Simulator tests):
- **`0` — Rotating Halogen Beacon (`LED_BEACON_GOAL`)**: High-fluidity **`71 FPS` (`14 ms`)** gamma-corrected (`2.2`) angular reflector sweep with `Single` or **`Dual Opposed (180°)`** beams and **3 Fade Profiles** (`0` Classic Halogen exponential filament glow, `1` Symmetric Smooth cosine bell, `2` Sharp Tail crisp lead + lingering trail) and warm halogen hotspot.
- **`1` — High-Speed Arena Strobe (`LED_STROBE_GOAL`)**: Alternates full white, goal color, and even/odd pixel splits.
- **`2` — Team Colour Breathe (`LED_BREATHE_CELEBRATE`)**: Fast exponential-sine unison pulse.
- **`3` — Dual Siren Flasher (`LED_SIREN_DUAL`)**: Emergency lightbar wig-wag alternating left half (goal color) and right half (white/secondary).
- **`4` — Heartbeat Pulse (`LED_HEARTBEAT`)**: Urgent double-thump surge.

### B. 9 Idle Lighting Modes (`idle_effect = 0..8`)
- **`0` — Dark / Off**: All LEDs cleared (`LED_OFF`).
- **`1` — Team Colour Breathe**: Gentle breathing glow (default).
- **`2` — Solid Team Colour**: Constant primary team color.
- **`3` — Candle / Ember Flicker**: Per-LED organic ember shimmer (`LED_IDLE_CANDLE`).
- **`4` — Orbit Sweep**: Slow rotating comet (`LED_IDLE_ORBIT`).
- **`5` — Team Colour Stripes**: Alternating primary/secondary team bands (`LED_IDLE_STRIPES`).
- **`6` — Aurora**: Flowing two-tone northern lights curtain (`LED_IDLE_AURORA`).
- **`7` — Yule Fire**: Rising warm ember flicker across tower height (`LED_IDLE_FIRE`).
- **`8` — Snowfall**: Soft descending ice sparkles (`LED_IDLE_SNOW`).

---

## 3. Web UI Customization Summary (`Lights`, `Events` & `#tab-dev`)

- **Lights Tab**: 5 Arrangement Geometries (`4–300` pixels), 4-Strip corner & direction mapper (`↙45° FL`, `↖135° BL`, `↗225° BR`, `↘315° FR` with `#1–#4` single-strip isolation), 9 Idle Modes (`0–8`) with per-mode speeds, and Companion WLED UDP Sync.
- **Events Tab**: Celebration Pattern (`0–4`) + speed sliders, Halogen Beacon profile (`Classic` / `Symmetric` / `Sharp Tail`) & `Dual 180°`, Classic Stadium Red toggle, Celebration Duration (`5–30 s`), Opponent Goal / Power Play / Period Buzzer / Intermission Glow / Game Win options & speeds, plus the **Event Simulator Studio**.
- **System & `#tab-dev`**: `GC9A01` Brightness (`20–255`), Rotation (`0°–270°`), and **Mirror Display** toggle, plus `#tab-dev` **Hardware Bench Test Studio** (`Color Bars`, `Alignment`, `Mock Scoreboard`, `Goal Splash`, `Sleep/Off`, and Audio `Chirp` / `180–1800 Hz Sweep` / tracks).
