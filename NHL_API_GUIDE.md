# NHL Public Web API Guide for ESP32 (`v1.1.0.33-beta`)

This guide documents the NHL Web API endpoints (`api-web.nhle.com/v1`) used by [NhlClient.h](NHL_Goal_Light/NhlClient.h), their payload structures, game state progressions, feed-lag & Cloudflare `Age` compensation, streaming optimizations, and active `situationCode` Power Play decoding.

---

## 1. API Architecture & Protocol

- **Base URL**: `https://api-web.nhle.com/v1`
- **Authentication**: None required (public JSON endpoints over HTTPS).
- **ESP32 TLS**: Uses `WiFiClientSecure` with `client.setInsecure()` to avoid certificate expiration bricking.
- **Headers & Diagnostics**:
  - `User-Agent`: `NHL-GoalLight/1.0` on `/club-schedule`, browser-style UA on `/play-by-play` and `/landing`.
  - Cache-busting query parameter `?_={millis}` on live game endpoints plus `Date` and `Age` response header collection (`apiCacheAge`) for Cloudflare edge lag compensation and Sync diagnostics.

---

## 2. Endpoints Used in Firmware (`NhlClient.h`)

### A. Team Weekly Schedule (Game Discovery)
```http
GET https://api-web.nhle.com/v1/club-schedule/{team_abbrev}/week/now
```
- **Example**: `https://api-web.nhle.com/v1/club-schedule/TOR/week/now`
- **Usage**: Called when `gameId == 0`, `STATE_NO_GAME`, or `STATE_FINAL` (with no pending delay).
- **Extracted Fields**: `id`, `gameState` (`FUT`, `PRE`, `LIVE`, `CRIT`, `FINAL`, `OFF`), `gameDate`, `startTimeUTC`, `homeTeam.abbrev`/`default`, `awayTeam.abbrev`/`default`, `venue.default`, and `tvBroadcasts[].network`.

---

### B. Live Play-by-Play Stream (Primary Live Polling)
```http
GET https://api-web.nhle.com/v1/gamecenter/{gameId}/play-by-play?_={millis}
```
- **Usage**: Polled every `3 s` on Core 0 (`nhlPollTask`) during `LIVE`/`CRIT` play and every `15 s` during intermission.
- **Memory-Safe Stream Interruption**:
  - Rather than downloading the full 100–350 KB JSON payload, `NhlClient` reads `1 KB` chunks, preserves the first `3000` bytes in `headBlock` (`gameState`, `homeTeam`, `awayTeam`, `situationCode`, `periodDescriptor`, `clock`), and maintains a `4096`-byte `rolling` tail for recent play formatting.
  - As soon as `],"rosterSpots":` appears in the stream, the HTTP socket is closed early (`http.end()`).
- **Extracted Play Types & Sync History**: `goal`, `shot-on-goal`, `stoppage`, `penalty`, `faceoff`, `hit`, `blocked-shot`, `missed-shot`, `giveaway`, `takeaway`, `period-start`, and `period-end` (stored in a `6`-item `recentPlays` buffer plus up to `6` recent puck-drop/resume timestamps in `recentResumes[6]` for TV sync calibration).
- **Feed-Lag, Disallowed Goal & Clock Compensation**:
  - `NHL_Goal_Light.ino` subtracts Cloudflare `apiCacheAge` + learned `feed_lag_sec` (`0–25 s`, default `6 s`) from `broadcast_delay_sec` (`0–180 s`), supports one-tap `"I Just Saw the Goal on TV!"` calibration (`POST /api/sync-saw-goal`), and cancels any queued TV-delayed pending goal celebration if the score rolls back (disallowed goal).

---

### C. Gamecenter Landing (Automatic Fallback)
```http
GET https://api-web.nhle.com/v1/gamecenter/{gameId}/landing?_={millis}
```
- **Usage**: Automatically called by `pollLandingFallback()` if `/play-by-play` returns a non-200 HTTP code or an incomplete `headBlock` (`< 200` bytes). Extracts `gameState`, team scores, `periodDescriptor`, and `clock`.

---

### D. Reference Endpoints (`/boxscore` & `/score/now`)
- `GET /v1/score/now` — League-wide daily scoreboard (~15–35 KB).
- `GET /v1/gamecenter/{gameId}/boxscore` — Compact alternative to `/play-by-play` where `homeTeam`/`awayTeam`/`clock` precede `"playerByGameStats"`.

---

## 3. Game State Lifecycle & Adaptive Polling

```mermaid
stateDiagram-v2
    FUT --> PRE: Warmups (10m -> 15s poll)
    PRE --> LIVE: Puck Drop (3s poll)
    LIVE --> CRIT: Late Close Game (3s poll)
    CRIT --> LIVE: Overtime / Tied
    LIVE --> FINAL: Game Ended (TV Delay Hold -> 30m poll)
    CRIT --> FINAL: Game Ended
    FINAL --> OFF: Official Final
```

- **`STATE_NO_GAME`**: `30 min` | **`STATE_FUTURE`**: `10 min` | **`STATE_PREGAME`**: `15 s` | **`STATE_LIVE`**: `3 s` (`15 s` in intermission) | **`STATE_FINAL`**: `30 min`.

---

## 4. Active in Firmware: Decoding `situationCode` (Power Play & Empty Net)

In NHL API play-by-play and landing feeds, each live game carries a 4-digit `situationCode` (`ABCD`), actively decoded by `NhlClient.h` to trigger Power Play lights, sound, and LCD status:
- $\mathbf{A}$ = Away Goalie (`1` = in net, `0` = pulled)
- $\mathbf{B}$ = Away Skaters (`3–6`)
- $\mathbf{C}$ = Home Skaters (`3–6`)
- $\mathbf{D}$ = Home Goalie (`1` = in net, `0` = pulled)

| Code | Situation | Away | Home |
| :--- | :--- | :--- | :--- |
| `1551` | Even Strength | 5 skaters + G | 5 skaters + G |
| `1451` | Home Power Play | 4 skaters + G | 5 skaters + G |
| `1541` | Away Power Play | 5 skaters + G | 4 skaters + G |
| `1560` | Home Empty Net | 5 skaters + G | 6 skaters, no G |
| `0651` | Away Empty Net | 6 skaters, no G | 5 skaters + G |
| `1331` | 3-on-3 Overtime | 3 skaters + G | 3 skaters + G |
