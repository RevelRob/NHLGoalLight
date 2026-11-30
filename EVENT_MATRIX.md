# In-Game Event & Alert Matrix (`v1.1.0.25-beta`)

This document specifies all in-game hockey events, idle lighting modes, 5-mode 3D LED patterns in [LedEngine.h](NHL_Goal_Light/LedEngine.h), synthesized I2S audio cues in [AudioEngine.h](NHL_Goal_Light/AudioEngine.h), and their live/simulator status.

---

## 1. Event Behavior Matrix

| Event | Trigger Condition | Visual Light Pattern | I2S Synth Track *(MicroSD `.mp3` Planned)* | Duration | Status |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **🚨 Preferred Team Goal** | `watchedScore > lastWatchedScore` | Selected Goal Style (`0–4`) in Team Colours or Classic Red | `TRACK_GOAL_HORN` (285/356/440 Hz air horn) | `5–30 s` (`celebration_sec`, default `12 s`) | **Live + Simulator** |
| **🥅 Opponent Goal** | `opponentScore > lastOpponentScore` | `LED_OPPONENT_GOAL`: Subdued amber flash (`RGB 140,30,0`) | `TRACK_OPPONENT_BUZZ` (195→145 Hz warning tone, toggleable) | `3 s` live (`4 s` sim) | **Live + Simulator** |
| **⚡ Power Play** | `situationCode` man advantage (`watchedSkaters > oppSkaters`) | `LED_POWER_PLAY`: Gold chase + vertical wave over dim team base | `TRACK_GAME_START` (charge arpeggio, toggleable) | `8 s` | **Live + Simulator** |
| **🚨 Period Start / End Buzzer** | Period change (`period > 1`) or intermission entry | `LED_STROBE_GOAL`: High-speed arena strobe | `TRACK_PERIOD_HORN` (120/360 Hz harsh buzzer) | `2.5 s` live (`3 s` sim) | **Live + Simulator** |
| **☕ Intermission Glow** | `clock.inIntermission == true` | `LED_INTERMISSION`: Calm team + cool ice cyan breath | None *(Simulator plays `TRACK_PERIOD_HORN`)* | Intermission duration | **Live + Simulator** |
| **🏆 Preferred Team Win** | `FINAL`/`OFF` & `watchedScore > opponentScore` | `LED_VICTORY_RAINBOW`, Beacon, or Strobe (`alert_game_win_effect`) | `TRACK_WIN_FANFARE` (G4-C5-E5-G5 charge) | `20 s` (`15 s` audio) | **Live + Simulator** |
| **❌ Disallowed Goal** | `watchedScore < lastWatchedScore` | Ignored silently (updates snapshot) | Silent | — | **Live** |
| **🎯 Visual Alignment Test** | Lights Tab $\rightarrow$ `Start Live Alignment Test` | Red = Front (`0°`), Green = `+1 CW / Right`, Cyan = Ring CW, Amber = Bottom→Top | Silent | Up to `5 min` auto-timeout | **Live Interactive** |
| **📶 AP Setup Mode** | Boot w/o Wi-Fi, 4s button hold, or 45s Wi-Fi loss | `LED_AP_CONFIG`: Pixel 0 warm amber breath (`RGB 255,120,0`) | Silent | Until Wi-Fi configured | **Live** |
| **🧪 Test / Button Trigger** | Double-press (`GPIO 9`/`0`) or Events Simulator | Selected `effect_style` or simulated event | Matching track (if Sound enabled) | `celebration_sec` | **Live** |

---

## 2. Goal Celebration & Idle Light Modes (`LedEngine.h`)

### A. 5 Goal Celebration Styles (`effect_style = 0..4`)
Goal colors default to the active team's `primaryRGB` (`Teams.h`) or Classic Stadium Red (`RGB 245,15,15`) when `goal_classic_red` is enabled:
- **`0` — Rotating Halogen Beacon (`LED_BEACON_GOAL`)**: Revolving focal hotspot with parabolic intensity falloff (`~28 FPS`) and white core highlight (`qadd8(..., 60)`).
- **`1` — High-Speed Arena Strobe (`LED_STROBE_GOAL`)**: Alternates full white, goal color, and even/odd pixel splits (`45 ms` frame interval).
- **`2` — Team Colour Breathe (`LED_BREATHE_CELEBRATE`)**: Fast `~1.1 s` exponential-sine unison pulse.
- **`3` — Dual Siren Flasher (`LED_SIREN_DUAL`)**: Emergency lightbar wig-wag alternating left half (goal color) and right half (white).
- **`4` — Heartbeat Pulse (`LED_HEARTBEAT`)**: Urgent double-thump surge (`900 ms` cycle).

### B. 5 Idle Lighting Modes (`idle_effect = 0..4`)
- **`0` — Dark / Off**: All LEDs cleared (`LED_OFF`).
- **`1` — Team Colour Breathe**: Gentle `~2.2 s` breathing glow (default).
- **`2` — Solid Team Colour**: Constant primary team color.
- **`3` — Candle / Ember Flicker**: Per-LED random intensity shimmer (`70 ms` update).
- **`4` — Orbit Sweep**: Slow single-comet rotation (`160 ms` step).

---

## 3. Web UI Customization Options (`Events` & `Lights` Tabs)

- **Events Tab**: Celebration Pattern (`0–4`), Classic Stadium Red toggle, Celebration Duration (`5–30 s`), Opponent Goal (Enable + Warning Tone), Power Play (Enable + Charge Chime), Period Buzzer (Enable + Arena Buzzer), Intermission Glow (Enable), Game Victory Fanfare (Enable + Victory Fanfare), plus the **Event Simulator Studio**.
- **Lights Tab**: Pixel Count (`4–300`), Arrangement Geometry, Invert Rotation Direction, and Idle Lighting Behaviour (`0–4`).
