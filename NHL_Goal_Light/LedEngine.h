#pragma once
#include <Arduino.h>
#include <math.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Adafruit_NeoPixel.h>
#include "Config.h"
#include "Teams.h"

enum LedMode {
  LED_OFF,
  LED_AP_CONFIG,
  LED_IDLE_BREATHE,
  LED_IDLE_SOLID,
  LED_IDLE_CANDLE,
  LED_IDLE_ORBIT,
  LED_IDLE_STRIPES,
  LED_IDLE_AURORA,
  LED_IDLE_FIRE,
  LED_IDLE_SNOW,
  LED_INTERMISSION,
  LED_BEACON_GOAL,
  LED_STROBE_GOAL,
  LED_BREATHE_CELEBRATE,
  LED_SIREN_DUAL,
  LED_HEARTBEAT,
  LED_OPPONENT_GOAL,
  LED_POWER_PLAY,
  LED_PERIOD_BUZZER,
  LED_VICTORY_RAINBOW,
  LED_ALIGN_TEST
};

struct LedCoord {
  uint16_t physIdx;
  float angle;    // 0.0 = Front (12 o'clock), increasing CW in [0.0, 1.0)
  float height;   // 0.0 = Bottom / Ring, 1.0 = Top of Tower
  uint8_t zone;   // 0 = Ring, 1 = Tower (4 Parallel Strips or Spiral)
  uint8_t segIdx; // 0..3 wired strip segment index (for 4-strip modes)
  uint8_t faceIdx;// 0..3 physical 45° corner (0=45° FL, 1=135° BL, 2=225° BR, 3=315° FR)
  uint16_t localIdx;
};

class LedEngine {
private:
  Adafruit_NeoPixel strip;
  LedMode currentMode;
  unsigned long lastFrameTime;
  unsigned long modeStartTime;
  uint32_t durationMs;
  int animStep;
  uint8_t brightness;
  uint16_t numLeds;
  uint16_t ringCount;
  uint16_t towerCount;
  uint8_t layout;
  uint8_t idleEffect;
  bool lightsEnabled;
  bool gameMuted;
  bool goalClassicRed;
  bool intermissionActive;
  uint8_t alignSubMode; // 0 = All, 1 = Ring Only, 2 = Tower Only
  int8_t alignStripFocus; // -1 = All 4 strips, 0..3 = isolate wired segment
  uint8_t animSpeed[ANIM_SPEED_COUNT];
  uint8_t testSpeedOverride;
  uint8_t beaconProfile;
  bool beaconDual;
  int8_t testBeaconProfileOverride;
  int8_t testBeaconDualOverride;
  int8_t testGoalRedOverride;
  uint32_t lastCandleTick;
  const TeamData* activeTeam;
  uint8_t priR, priG, priB;
  uint8_t secR, secG, secB;
  bool teamBlendDirect;
  WiFiUDP wledUdp;
  bool wledEnabled;
  bool wledEventsOnly;
  static constexpr uint8_t MAX_WLED_TARGETS = 4;
  char wledHostRaw[128];
  char wledHosts[MAX_WLED_TARGETS][40];
  uint16_t wledLeds;
  IPAddress wledIps[MAX_WLED_TARGETS];
  bool wledIpValid[MAX_WLED_TARGETS];
  unsigned long wledLastResolveMs[MAX_WLED_TARGETS];
  uint8_t wledTargetCount;
  unsigned long lastWledSendMs;
  uint8_t wledBuf[4 + MAX_TOTAL_LEDS * 3];
  uint8_t candleCur[MAX_TOTAL_LEDS];
  uint8_t candleTgt[MAX_TOTAL_LEDS];
  LedCoord coords[MAX_TOTAL_LEDS];

  static inline float wrap01(float x) {
    float r = fmodf(x, 1.0f);
    return (r < 0.0f) ? (r + 1.0f) : r;
  }

  static inline float circDist(float a, float b) {
    float d = fabsf(a - b);
    return (d > 0.5f) ? (1.0f - d) : d;
  }

  void rebuildMap(const SystemConfig &cfg) {
    SystemConfig c = cfg;
    clampGeometryConfig(c);

    layout = c.led_layout;
    uint16_t R = c.ring_leds;
    uint16_t S = c.strip_leds;
    uint16_t SP = c.spiral_leds;

    bool hasRing = (layout == LED_LAYOUT_RING || layout == LED_LAYOUT_RING_STRIPS4 || layout == LED_LAYOUT_RING_SPIRAL);
    bool hasStrips4 = (layout == LED_LAYOUT_STRIPS4 || layout == LED_LAYOUT_RING_STRIPS4);
    bool hasSpiral = (layout == LED_LAYOUT_SPIRAL || layout == LED_LAYOUT_RING_SPIRAL);

    uint16_t tCount = hasStrips4 ? (uint16_t)(S * 4) : (hasSpiral ? SP : 0);
    uint16_t rCount = hasRing ? R : 0;

    // Clamp to MAX_TOTAL_LEDS safely
    if ((uint32_t)rCount + (uint32_t)tCount > MAX_TOTAL_LEDS) {
      if (hasRing && tCount > 0) {
        if (rCount >= MAX_TOTAL_LEDS) rCount = MAX_TOTAL_LEDS;
        tCount = MAX_TOTAL_LEDS - rCount;
      } else if (rCount > MAX_TOTAL_LEDS) {
        rCount = MAX_TOTAL_LEDS;
      } else if (tCount > MAX_TOTAL_LEDS) {
        tCount = MAX_TOTAL_LEDS;
      }
    }

    ringCount = rCount;
    towerCount = tCount;
    uint16_t total = rCount + tCount;
    if (total < 4) total = 4;

    if (total != numLeds) {
      numLeds = total;
      strip.updateLength(numLeds);
    }

    uint16_t ringBase = 0;
    uint16_t towerBase = 0;
    if (hasRing && tCount > 0) {
      if (c.led_ring_first) {
        ringBase = 0;
        towerBase = rCount;
      } else {
        towerBase = 0;
        ringBase = tCount;
      }
    }

    uint16_t outIdx = 0;

    // 1. Ring pixels
    if (hasRing && rCount > 0) {
      uint16_t rOff = c.led_ring_offset % rCount;
      for (uint16_t k = 0; k < rCount && outIdx < MAX_TOTAL_LEDS; k++) {
        uint16_t dirIdx = c.led_reverse ? ((rCount - k) % rCount) : k;
        uint16_t phys = ringBase + ((rOff + dirIdx) % rCount);
        coords[outIdx].physIdx = phys;
        coords[outIdx].angle = (float)k / (float)rCount;
        coords[outIdx].height = 0.0f;
        coords[outIdx].zone = 0;
        coords[outIdx].segIdx = 0;
        coords[outIdx].faceIdx = 0;
        coords[outIdx].localIdx = k;
        outIdx++;
      }
    }

    // 2. Four parallel vertical strips (45°, 135°, 225°, 315° with arbitrary order & per-strip direction)
    if (hasStrips4 && tCount > 0) {
      static constexpr float STRIP_ANGLES[4] = { 0.125f, 0.375f, 0.625f, 0.875f };
      uint16_t cols = 4;
      uint16_t rowsPerCol = tCount / cols;
      if (rowsPerCol < 1) rowsPerCol = 1;
      for (uint16_t seg = 0; seg < cols; seg++) {
        uint8_t face = c.strip_pos[seg] & 0x03;
        bool topDown = c.strip_top_down[seg];
        for (uint16_t row = 0; row < rowsPerCol && outIdx < MAX_TOTAL_LEDS; row++) {
          uint16_t wireRow = topDown ? (rowsPerCol - 1 - row) : row;
          uint16_t phys = towerBase + (seg * rowsPerCol) + wireRow;
          if (phys >= numLeds) phys = numLeds - 1;
          coords[outIdx].physIdx = phys;
          coords[outIdx].angle = STRIP_ANGLES[face];
          coords[outIdx].height = (rowsPerCol > 1) ? ((float)row / (float)(rowsPerCol - 1)) : 0.5f;
          coords[outIdx].zone = 1;
          coords[outIdx].segIdx = (uint8_t)seg;
          coords[outIdx].faceIdx = face;
          coords[outIdx].localIdx = row;
          outIdx++;
        }
      }
    }

    // 3. Center rod upward spiral (Part 11)
    if (hasSpiral && tCount > 0) {
      float turns = (float)c.spiral_turns;
      float offsetAngle = (float)c.led_strip_offset * 0.25f;
      for (uint16_t k = 0; k < tCount && outIdx < MAX_TOTAL_LEDS; k++) {
        uint16_t phys = towerBase + (c.led_vertical_flip ? (tCount - 1 - k) : k);
        if (phys >= numLeds) phys = numLeds - 1;
        float h = (tCount > 1) ? ((float)k / (float)(tCount - 1)) : 0.5f;
        float rawAngle = ((float)k / (float)tCount) * turns;
        float a = wrap01(rawAngle);
        if (c.led_strip_reverse) a = wrap01(1.0f - a);
        coords[outIdx].physIdx = phys;
        coords[outIdx].angle = wrap01(a + offsetAngle);
        coords[outIdx].height = h;
        coords[outIdx].zone = 1;
        coords[outIdx].segIdx = 0;
        coords[outIdx].faceIdx = 0;
        coords[outIdx].localIdx = k;
        outIdx++;
      }
    }

    // Fill any remainder safely
    while (outIdx < numLeds && outIdx < MAX_TOTAL_LEDS) {
      coords[outIdx].physIdx = outIdx;
      coords[outIdx].angle = (float)outIdx / (float)numLeds;
      coords[outIdx].height = 0.0f;
      coords[outIdx].zone = 0;
      coords[outIdx].segIdx = 0;
      coords[outIdx].faceIdx = 0;
      coords[outIdx].localIdx = outIdx;
      outIdx++;
    }
  }

public:
  LedEngine() : strip(NUM_LEDS_DEFAULT, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800),
                currentMode(LED_OFF),
                lastFrameTime(0),
                modeStartTime(0),
                durationMs(0),
                animStep(0),
                brightness(DEFAULT_BRIGHTNESS),
                numLeds(NUM_LEDS_DEFAULT),
                ringCount(NUM_LEDS_DEFAULT),
                towerCount(0),
                layout(LED_LAYOUT_RING),
                idleEffect(1),
                lightsEnabled(true),
                gameMuted(false),
                goalClassicRed(false),
                intermissionActive(false),
                alignSubMode(0),
                alignStripFocus(-1),
                testSpeedOverride(0),
                beaconProfile(0),
                beaconDual(false),
                testBeaconProfileOverride(-1),
                testBeaconDualOverride(-1),
                testGoalRedOverride(-1),
                lastCandleTick(0),
                activeTeam(&NHL_TEAMS[26]), // Default to Toronto Maple Leafs (TOR)
                wledEnabled(false),
                wledEventsOnly(true),
                wledLeds(60),
                wledTargetCount(0),
                lastWledSendMs(0) {
    wledHostRaw[0] = '\0';
    for (uint8_t t = 0; t < MAX_WLED_TARGETS; t++) {
      wledHosts[t][0] = '\0';
      wledIpValid[t] = false;
      wledLastResolveMs[t] = 0;
    }
    for (uint16_t i = 0; i < MAX_TOTAL_LEDS; i++) {
      candleCur[i] = 128;
      candleTgt[i] = 128;
    }
    for (int i = 0; i < ANIM_SPEED_COUNT; i++) {
      animSpeed[i] = 100;
    }
    refreshTeamColors();
    SystemConfig def;
    initDefaultConfig(def);
    rebuildMap(def);
  }

  void begin() {
    strip.begin();
    strip.setBrightness(brightness);
    strip.clear();
    strip.show();
  }

  void configure(const SystemConfig &cfg) {
    lightsEnabled = cfg.hw_lights_enabled;
    idleEffect = cfg.idle_effect;
    goalClassicRed = cfg.goal_classic_red;
    beaconProfile = (cfg.beacon_profile <= 2) ? cfg.beacon_profile : 0;
    beaconDual = cfg.beacon_dual;
    for (int i = 0; i < ANIM_SPEED_COUNT; i++) {
      animSpeed[i] = (cfg.anim_speed[i] >= 25 && cfg.anim_speed[i] <= 250) ? cfg.anim_speed[i] : 100;
    }
    wledEnabled = cfg.wled_enabled;
    wledEventsOnly = cfg.wled_events_only;
    wledLeds = (cfg.wled_leds >= 1 && cfg.wled_leds <= MAX_TOTAL_LEDS) ? cfg.wled_leds : 60;
    if (strncmp(wledHostRaw, cfg.wled_host, sizeof(wledHostRaw)) != 0) {
      strncpy(wledHostRaw, cfg.wled_host, sizeof(wledHostRaw) - 1);
      wledHostRaw[sizeof(wledHostRaw) - 1] = '\0';
      parseWledTargets(wledHostRaw);
    }
    setBrightness(cfg.brightness);
    rebuildMap(cfg);

    if (!lightsEnabled || gameMuted) {
      setMode(LED_OFF);
      strip.clear();
      strip.show();
    } else if (!isCelebrating() && currentMode != LED_AP_CONFIG && currentMode != LED_ALIGN_TEST) {
      returnToIdle();
    }
  }

  void setGameMuted(bool muted) {
    if (gameMuted == muted) return;
    gameMuted = muted;
    if (gameMuted) {
      setMode(LED_OFF);
      strip.clear();
      strip.show();
    } else if (lightsEnabled && !isCelebrating() && currentMode != LED_AP_CONFIG && currentMode != LED_ALIGN_TEST) {
      returnToIdle();
    }
  }

  // Temporarily previews unsaved geometry & orientation settings without mutating NVS config
  void previewGeometry(const SystemConfig &tmpCfg) {
    setBrightness(tmpCfg.brightness);
    rebuildMap(tmpCfg);
  }

  void setTeam(const TeamData* team) {
    if (team != nullptr) {
      activeTeam = team;
      refreshTeamColors();
    }
  }

  void setBrightness(uint8_t b) {
    brightness = b;
    strip.setBrightness(b);
  }

  void setIntermissionActive(bool active) {
    if (intermissionActive == active) return;
    intermissionActive = active;
    if (lightsEnabled && !gameMuted && !isCelebrating() && currentMode != LED_AP_CONFIG && currentMode != LED_ALIGN_TEST) {
      returnToIdle();
    }
  }

  void setAlignmentMode(bool active, uint8_t subMode = 0, int8_t stripFocus = -1) {
    if (active) {
      alignSubMode = (subMode <= 2) ? subMode : 0;
      alignStripFocus = (stripFocus >= 0 && stripFocus <= 3) ? stripFocus : -1;
      setMode(LED_ALIGN_TEST, 300000UL); // 5-minute safety auto-timeout
    } else if (currentMode == LED_ALIGN_TEST) {
      alignStripFocus = -1;
      returnToIdle();
    }
  }

  void setMode(LedMode mode, uint32_t duration = 0, uint8_t speedOverride = 0) {
    currentMode = mode;
    modeStartTime = millis();
    durationMs = duration;
    testSpeedOverride = (speedOverride >= 25 && speedOverride <= 250) ? speedOverride : 0;
    testBeaconProfileOverride = -1;
    testBeaconDualOverride = -1;
    testGoalRedOverride = -1;
    animStep = 0;
    lastCandleTick = 0xFFFFFFFFUL;
    lastFrameTime = 0;
  }

  void setBeaconTestOverride(int8_t prof, int8_t dual) {
    testBeaconProfileOverride = (prof >= 0 && prof <= 2) ? prof : -1;
    testBeaconDualOverride = (dual >= 0) ? (dual ? 1 : 0) : -1;
  }

  void setGoalRedTestOverride(int8_t red) {
    testGoalRedOverride = (red >= 0) ? (red ? 1 : 0) : -1;
  }

  LedMode getMode() const { return currentMode; }

  const char* getModeName() const {
    switch (currentMode) {
      case LED_OFF:               return "OFF";
      case LED_AP_CONFIG:         return "AP_CONFIG";
      case LED_IDLE_BREATHE:      return "IDLE_BREATHE";
      case LED_IDLE_SOLID:        return "IDLE_SOLID";
      case LED_IDLE_CANDLE:       return "IDLE_CANDLE";
      case LED_IDLE_ORBIT:        return "IDLE_ORBIT";
      case LED_IDLE_STRIPES:      return "IDLE_STRIPES";
      case LED_IDLE_AURORA:       return "IDLE_AURORA";
      case LED_IDLE_FIRE:         return "IDLE_FIRE";
      case LED_IDLE_SNOW:         return "IDLE_SNOW";
      case LED_INTERMISSION:      return "INTERMISSION";
      case LED_BEACON_GOAL:       return "BEACON_GOAL";
      case LED_STROBE_GOAL:       return "STROBE_GOAL";
      case LED_BREATHE_CELEBRATE: return "BREATHE_GOAL";
      case LED_SIREN_DUAL:        return "SIREN_DUAL";
      case LED_HEARTBEAT:         return "HEARTBEAT";
      case LED_OPPONENT_GOAL:     return "OPPONENT_GOAL";
      case LED_POWER_PLAY:        return "POWER_PLAY";
      case LED_PERIOD_BUZZER:     return "PERIOD_BUZZER";
      case LED_VICTORY_RAINBOW:   return "VICTORY_RAINBOW";
      case LED_ALIGN_TEST:        return "ALIGN_TEST";
      default:                    return "UNKNOWN";
    }
  }

  bool isCelebrating() const {
    return currentMode == LED_BEACON_GOAL ||
           currentMode == LED_STROBE_GOAL ||
           currentMode == LED_BREATHE_CELEBRATE ||
           currentMode == LED_SIREN_DUAL ||
           currentMode == LED_HEARTBEAT ||
           currentMode == LED_VICTORY_RAINBOW;
  }

  void returnToIdle() {
    if (!lightsEnabled || gameMuted) {
      setMode(LED_OFF);
      return;
    }
    if (intermissionActive) {
      setMode(LED_INTERMISSION);
      return;
    }
    switch (idleEffect) {
      case 0: setMode(LED_OFF); break;
      case 1: setMode(LED_IDLE_BREATHE); break;
      case 2: setMode(LED_IDLE_SOLID); break;
      case 3: setMode(LED_IDLE_CANDLE); break;
      case 4: setMode(LED_IDLE_ORBIT); break;
      case 5: setMode(LED_IDLE_STRIPES); break;
      case 6: setMode(LED_IDLE_AURORA); break;
      case 7: setMode(LED_IDLE_FIRE); break;
      case 8: setMode(LED_IDLE_SNOW); break;
      default: setMode(LED_IDLE_BREATHE); break;
    }
  }

  void update() {
    if ((!lightsEnabled || gameMuted) && currentMode != LED_AP_CONFIG && currentMode != LED_ALIGN_TEST) {
      if (animStep == 0) {
        strip.clear();
        strip.show();
        animStep = 1;
      }
      return;
    }

    unsigned long now = millis();

    // Check duration expiration
    if (durationMs > 0 && (now - modeStartTime >= durationMs)) {
      returnToIdle();
      return;
    }

    switch (currentMode) {
      case LED_OFF:
        if (animStep == 0) {
          strip.clear();
          strip.show();
          animStep = 1;
        }
        break;
      case LED_AP_CONFIG:         renderApBeacon(now); break;
      case LED_BEACON_GOAL:       renderRotatingBeacon(now); break;
      case LED_STROBE_GOAL:       renderArenaStrobe(now); break;
      case LED_BREATHE_CELEBRATE: renderCelebrationBreathe(now); break;
      case LED_SIREN_DUAL:        renderDualSiren(now); break;
      case LED_HEARTBEAT:         renderHeartbeat(now); break;
      case LED_OPPONENT_GOAL:     renderOpponentFlash(now); break;
      case LED_POWER_PLAY:        renderPowerPlay(now); break;
      case LED_PERIOD_BUZZER:     renderPeriodBuzzer(now); break;
      case LED_IDLE_BREATHE:      renderBreathe(now); break;
      case LED_IDLE_SOLID:        renderSolidTeamColour(now); break;
      case LED_IDLE_CANDLE:       renderCandleFlicker(now); break;
      case LED_IDLE_ORBIT:        renderOrbit(now); break;
      case LED_IDLE_STRIPES:      renderTeamStripes(now); break;
      case LED_IDLE_AURORA:       renderAurora(now); break;
      case LED_IDLE_FIRE:         renderYuleFire(now); break;
      case LED_IDLE_SNOW:         renderSnowfall(now); break;
      case LED_INTERMISSION:      renderIntermission(now); break;
      case LED_VICTORY_RAINBOW:   renderRainbow(now); break;
      case LED_ALIGN_TEST:        renderAlignmentTest(now); break;
    }
    syncWledFrame(now);
  }

private:
  static inline void liftRgb(uint8_t r, uint8_t g, uint8_t b, uint8_t targetPeak, uint8_t &oR, uint8_t &oG, uint8_t &oB) {
    uint8_t peak = r;
    if (g > peak) peak = g;
    if (b > peak) peak = b;
    if (peak == 0 || peak >= targetPeak) {
      oR = r; oG = g; oB = b;
      return;
    }
    oR = (uint8_t)min(255, ((int)r * targetPeak) / peak);
    oG = (uint8_t)min(255, ((int)g * targetPeak) / peak);
    oB = (uint8_t)min(255, ((int)b * targetPeak) / peak);
  }

  static inline float rgbHue01(uint8_t r, uint8_t g, uint8_t b, float &outSat) {
    float rf = r / 255.0f, gf = g / 255.0f, bf = b / 255.0f;
    float mx = fmaxf(rf, fmaxf(gf, bf));
    float mn = fminf(rf, fminf(gf, bf));
    float d = mx - mn;
    outSat = (mx > 0.001f) ? (d / mx) : 0.0f;
    if (d < 0.001f) return 0.0f;
    float h = 0.0f;
    if (mx == rf) h = (gf - bf) / d + (gf < bf ? 6.0f : 0.0f);
    else if (mx == gf) h = (bf - rf) / d + 2.0f;
    else h = (rf - gf) / d + 4.0f;
    return h / 6.0f;
  }

  void refreshTeamColors() {
    liftRgb(activeTeam->primaryR, activeTeam->primaryG, activeTeam->primaryB, 240, priR, priG, priB);
    uint8_t sMax = max(activeTeam->secondaryR, max(activeTeam->secondaryG, activeTeam->secondaryB));
    if (sMax < 20) {
      secR = 245; secG = 245; secB = 250; // Crisp arena white accent when secondary is near-black
    } else {
      liftRgb(activeTeam->secondaryR, activeTeam->secondaryG, activeTeam->secondaryB, 230, secR, secG, secB);
    }
    float sat1 = 0.0f, sat2 = 0.0f;
    float h1 = rgbHue01(priR, priG, priB, sat1);
    float h2 = rgbHue01(secR, secG, secB, sat2);
    teamBlendDirect = (sat1 < 0.15f || sat2 < 0.15f || circDist(h1, h2) < 0.125f);
  }

  inline void blendTeamColors(float w, uint8_t &oR, uint8_t &oG, uint8_t &oB) const {
    if (w <= 0.0f) { oR = priR; oG = priG; oB = priB; return; }
    if (w >= 1.0f) { oR = secR; oG = secG; oB = secB; return; }
    if (teamBlendDirect) {
      oR = (uint8_t)(priR + (secR - priR) * w);
      oG = (uint8_t)(priG + (secG - priG) * w);
      oB = (uint8_t)(priB + (secB - priB) * w);
    } else if (w < 0.5f) {
      float s = 1.0f - 2.0f * w;
      oR = (uint8_t)(priR * s);
      oG = (uint8_t)(priG * s);
      oB = (uint8_t)(priB * s);
    } else {
      float s = 2.0f * w - 1.0f;
      oR = (uint8_t)(secR * s);
      oG = (uint8_t)(secG * s);
      oB = (uint8_t)(secB * s);
    }
  }

  inline bool isEventMode() const {
    return isCelebrating() ||
           currentMode == LED_OPPONENT_GOAL ||
           currentMode == LED_POWER_PLAY ||
           currentMode == LED_PERIOD_BUZZER ||
           currentMode == LED_INTERMISSION;
  }

  void parseWledTargets(const char *raw) {
    wledTargetCount = 0;
    for (uint8_t t = 0; t < MAX_WLED_TARGETS; t++) {
      wledHosts[t][0] = '\0';
      wledIpValid[t] = false;
      wledLastResolveMs[t] = 0;
    }
    if (!raw || raw[0] == '\0') return;
    size_t i = 0;
    while (raw[i] != '\0' && wledTargetCount < MAX_WLED_TARGETS) {
      while (raw[i] == ',' || raw[i] == ';' || raw[i] == ' ' || raw[i] == '\t') i++;
      if (raw[i] == '\0') break;
      char token[40];
      size_t len = 0;
      while (raw[i] != '\0' && raw[i] != ',' && raw[i] != ';' && raw[i] != ' ' && raw[i] != '\t') {
        if (len < sizeof(token) - 1) token[len++] = raw[i];
        i++;
      }
      token[len] = '\0';
      if (len > 0) {
        strncpy(wledHosts[wledTargetCount], token, sizeof(wledHosts[wledTargetCount]) - 1);
        wledHosts[wledTargetCount][sizeof(wledHosts[wledTargetCount]) - 1] = '\0';
        wledTargetCount++;
      }
    }
  }

  void syncWledFrame(unsigned long now) {
    if (!wledEnabled || wledTargetCount == 0 || gameMuted ||
        currentMode == LED_OFF || currentMode == LED_AP_CONFIG || currentMode == LED_ALIGN_TEST) {
      return;
    }
    if (wledEventsOnly && !isEventMode()) return;
    if (WiFi.status() != WL_CONNECTED || (now - lastWledSendMs < 20)) return; // 50 FPS multi-target DNRGB

    uint16_t count = (wledLeds >= 1 && wledLeds <= MAX_TOTAL_LEDS) ? wledLeds : 60;
    wledBuf[0] = 4; // WLED DNRGB protocol
    wledBuf[1] = 2; // 2-second timeout auto-restores WLED when ESP32 stops streaming
    wledBuf[2] = 0;
    wledBuf[3] = 0;
    for (uint16_t k = 0; k < count; k++) {
      uint16_t src = (uint16_t)(((uint32_t)k * numLeds) / count);
      if (src >= numLeds) src = numLeds - 1;
      uint32_t c = strip.getPixelColor(coords[src].physIdx);
      size_t off = 4 + (size_t)k * 3;
      wledBuf[off]     = (uint8_t)((c >> 16) & 0xFF);
      wledBuf[off + 1] = (uint8_t)((c >> 8) & 0xFF);
      wledBuf[off + 2] = (uint8_t)(c & 0xFF);
    }

    size_t pktLen = 4 + (size_t)count * 3;
    bool sentAny = false;
    for (uint8_t t = 0; t < wledTargetCount; t++) {
      if (wledHosts[t][0] == '\0') continue;
      if (!wledIpValid[t]) {
        if (wledIps[t].fromString(wledHosts[t])) {
          wledIpValid[t] = true;
        } else if (wledLastResolveMs[t] == 0 || (now - wledLastResolveMs[t] >= 60000UL)) {
          wledLastResolveMs[t] = now;
          wledIpValid[t] = (WiFi.hostByName(wledHosts[t], wledIps[t]) == 1);
        }
        if (!wledIpValid[t]) continue;
      }
      if (wledUdp.beginPacket(wledIps[t], 21324)) {
        wledUdp.write(wledBuf, pktLen);
        wledUdp.endPacket();
        sentAny = true;
      }
    }
    if (sentAny) {
      lastWledSendMs = now;
    }
  }

  inline bool useClassicRed() const {
    return (testGoalRedOverride >= 0) ? (testGoalRedOverride != 0) : goalClassicRed;
  }
  inline uint8_t goalR() const { return useClassicRed() ? 255 : priR; }
  inline uint8_t goalG() const { return useClassicRed() ? 0   : priG; }
  inline uint8_t goalB() const { return useClassicRed() ? 0   : priB; }

  inline float getScaledMs(unsigned long now, uint8_t slot) const {
    uint8_t pct = (testSpeedOverride >= 25 && testSpeedOverride <= 250)
                    ? testSpeedOverride
                    : animSpeed[slot];
    if (pct < 25) pct = 100;
    return (float)(now - modeStartTime) * ((float)pct / 100.0f);
  }

  static inline float evalBeaconBeam(float pAngle, float beamAngle, bool isTower4, uint8_t prof, bool dual) {
    float ahead = wrap01(pAngle - beamAngle);
    float behind = wrap01(beamAngle - pAngle);
    float leadW = 0.16f;
    float trailW = 0.30f;

    if (prof == 0) {
      // Classic Halogen: brisk smooth fade-in, longer trailing filament fade-out
      leadW = isTower4 ? 0.26f : 0.16f;
      trailW = isTower4 ? 0.42f : 0.30f;
    } else if (prof == 1) {
      // Symmetric Smooth: pure cosine crossfade around all 4 corners
      leadW = isTower4 ? 0.34f : 0.22f;
      trailW = leadW;
    } else {
      // Sharp Tail: punchy leading edge + long trailing fade-off
      leadW = isTower4 ? 0.08f : 0.06f;
      trailW = isTower4 ? 0.46f : 0.34f;
    }

    if (dual) {
      leadW *= 0.68f;
      trailW *= 0.68f;
    }

    float v = 0.0f;
    if (ahead <= behind) {
      if (ahead < leadW) {
        v = 0.5f * (1.0f + cosf(PI * (ahead / leadW)));
      }
    } else {
      if (behind < trailW) {
        if (prof == 2) {
          v = 1.0f - (behind / trailW);
        } else {
          v = 0.5f * (1.0f + cosf(PI * (behind / trailW)));
        }
      }
    }
    if (v <= 0.0f) return 0.0f;
    float gammaExp = (prof == 2) ? 2.6f : 2.4f;
    return powf(v, gammaExp);
  }

  // 1. Rotating Halogen Beacon: ~71 FPS gamma-corrected overlapping reflector beam
  void renderRotatingBeacon(unsigned long now) {
    if (now - lastFrameTime < 14) return; // ~71 FPS ultra-smooth sweep
    lastFrameTime = now;

    uint8_t prof = (testBeaconProfileOverride >= 0) ? (uint8_t)testBeaconProfileOverride : beaconProfile;
    bool dual = (testBeaconDualOverride >= 0) ? (testBeaconDualOverride != 0) : beaconDual;
    float beamAngle = wrap01(getScaledMs(now, SPD_GOAL_BEACON) / 840.0f);
    bool tower4Layout = (layout == LED_LAYOUT_STRIPS4 || layout == LED_LAYOUT_RING_STRIPS4);
    float floorGlow = (prof == 2) ? 0.0f : 0.035f;

    for (uint16_t i = 0; i < numLeds; i++) {
      bool isTower4 = (coords[i].zone == 1) && tower4Layout;
      float b = evalBeaconBeam(coords[i].angle, beamAngle, isTower4, prof, dual);
      if (dual) {
        float b2 = evalBeaconBeam(coords[i].angle, wrap01(beamAngle + 0.5f), isTower4, prof, dual);
        if (b2 > b) b = b2;
      }

      float total = floorGlow + b * (1.0f - floorGlow);
      if (total > 1.0f) total = 1.0f;
      float hotK = powf(b, 5.0f);
      // Warm crimson-amber filament core in Classic Red mode so red never washes to pink
      uint8_t hotR = (uint8_t)(hotK * (useClassicRed() ? 55.0f : 95.0f));
      uint8_t hotG = (uint8_t)(hotK * (useClassicRed() ? 35.0f : 95.0f));
      uint8_t hotB = (uint8_t)(hotK * (useClassicRed() ?  6.0f : 95.0f));

      uint8_t r = qadd8((uint8_t)(goalR() * total), hotR);
      uint8_t g = qadd8((uint8_t)(goalG() * total), hotG);
      uint8_t bCol = qadd8((uint8_t)(goalB() * total), hotB);
      strip.setPixelColor(coords[i].physIdx, strip.Color(r, g, bCol));
    }

    strip.show();
  }

  // 2. High-Speed Arena Strobe (~71 FPS)
  void renderArenaStrobe(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    uint32_t step = (uint32_t)(getScaledMs(now, SPD_GOAL_STROBE) / 45.0f) % 24;
    strip.clear();
    bool flash = (step % 2 == 0);
    int phase = (step / 4) % 3;

    if (flash) {
      for (uint16_t i = 0; i < numLeds; i++) {
        if (phase == 0) {
          strip.setPixelColor(coords[i].physIdx, strip.Color(255, 255, 255));
        } else if (phase == 1) {
          strip.setPixelColor(coords[i].physIdx, strip.Color(goalR(), goalG(), goalB()));
        } else {
          bool isWhite = (coords[i].angle < 0.5f);
          if (isWhite) {
            strip.setPixelColor(coords[i].physIdx, strip.Color(255, 255, 255));
          } else {
            strip.setPixelColor(coords[i].physIdx, strip.Color(goalR(), goalG(), goalB()));
          }
        }
      }
    }
    strip.show();
  }

  // 3. Team Colour Breathe (Celebration, ~71 FPS perceptual gamma)
  void renderCelebrationBreathe(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float scaledMs = getScaledMs(now, SPD_GOAL_BREATHE);
    float s = 0.5f + 0.5f * sinf((scaledMs / 350.0f) * PI);
    float gammaVal = 0.08f + 0.92f * powf(s, 2.2f);
    uint8_t factor = (uint8_t)constrain(gammaVal * 255.0f, 16.0f, 255.0f);

    uint8_t r = (goalR() * factor) / 255;
    uint8_t g = (goalG() * factor) / 255;
    uint8_t b = (goalB() * factor) / 255;
    for (uint16_t i = 0; i < numLeds; i++) {
      strip.setPixelColor(i, strip.Color(r, g, b));
    }
    strip.show();
  }

  // 4. Dual Siren Flasher (~71 FPS)
  void renderDualSiren(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    strip.clear();
    uint32_t step = (uint32_t)(getScaledMs(now, SPD_GOAL_SIREN) / 60.0f) % 12;
    bool sideA = (step < 6);
    bool flashOn = (step % 2 == 0);

    if (flashOn) {
      for (uint16_t i = 0; i < numLeds; i++) {
        bool isSideA = (coords[i].angle < 0.5f);
        if (sideA && isSideA) {
          strip.setPixelColor(coords[i].physIdx, strip.Color(goalR(), goalG(), goalB()));
        } else if (!sideA && !isSideA) {
          strip.setPixelColor(coords[i].physIdx, strip.Color(255, 255, 255));
        }
      }
    }

    strip.show();
  }

  // 5. Heartbeat Pulse (~71 FPS gamma-corrected)
  void renderHeartbeat(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float cycleTime = fmodf(getScaledMs(now, SPD_GOAL_HEARTBEAT), 900.0f);
    float intensity = 0.0f;
    if (cycleTime < 180.0f) {
      intensity = powf(sinf((cycleTime / 180.0f) * PI), 2.0f);
    } else if (cycleTime >= 240.0f && cycleTime < 420.0f) {
      intensity = powf(sinf(((cycleTime - 240.0f) / 180.0f) * PI), 2.0f);
    }

    uint8_t factor = (uint8_t)constrain(12.0f + intensity * 243.0f, 12.0f, 255.0f);
    uint8_t r = (goalR() * factor) / 255;
    uint8_t g = (goalG() * factor) / 255;
    uint8_t b = (goalB() * factor) / 255;
    for (uint16_t i = 0; i < numLeds; i++) {
      strip.setPixelColor(i, strip.Color(r, g, b));
    }
    strip.show();
  }

  void renderOpponentFlash(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    bool on = (((uint32_t)(getScaledMs(now, SPD_OPPONENT) / 140.0f)) % 2) == 0;
    strip.clear();
    if (on) {
      for (uint16_t i = 0; i < numLeds; i++) {
        strip.setPixelColor(i, strip.Color(140, 30, 0));
      }
    }
    strip.show();
  }

  void renderPowerPlay(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float phase = wrap01(getScaledMs(now, SPD_POWERPLAY) / 1080.0f);
    float leadAngle = phase;
    float waveHeight = phase;
    float baseR = priR * 0.28f, baseG = priG * 0.28f, baseB = priB * 0.28f;

    for (uint16_t i = 0; i < numLeds; i++) {
      float dAng = circDist(coords[i].angle, leadAngle);
      float wAng = (dAng < 0.20f) ? (0.5f * (1.0f + cosf(PI * (dAng / 0.20f)))) : 0.0f;
      float wH = 0.0f;
      if (coords[i].zone == 1) {
        float dh = fabsf(coords[i].height - waveHeight);
        if (dh < 0.24f) wH = 0.5f * (1.0f + cosf(PI * (dh / 0.24f)));
      }
      float k = powf(fmaxf(wAng, wH), 1.8f);
      uint8_t r = (uint8_t)constrain(baseR + (255.0f - baseR) * k, 0.0f, 255.0f);
      uint8_t g = (uint8_t)constrain(baseG + (185.0f - baseG) * k, 0.0f, 255.0f);
      uint8_t b = (uint8_t)constrain(baseB * (1.0f - k), 0.0f, 255.0f);
      strip.setPixelColor(coords[i].physIdx, strip.Color(r, g, b));
    }
    strip.show();
  }

  // Dedicated Period Buzzer Alert (~71 FPS)
  void renderPeriodBuzzer(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    uint32_t step = (uint32_t)(getScaledMs(now, SPD_BUZZER) / 55.0f) % 12;
    strip.clear();
    if (step % 2 == 0) {
      bool redPhase = (step < 6);
      uint32_t col = redPhase ? strip.Color(245, 20, 20) : strip.Color(255, 255, 255);
      for (uint16_t i = 0; i < numLeds; i++) {
        strip.setPixelColor(coords[i].physIdx, col);
      }
    }
    strip.show();
  }

  // AP Setup Mode: Gentle warm amber breath on physical pixel 0 (~71 FPS)
  void renderApBeacon(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    strip.clear();
    float s = 0.5f + 0.5f * sinf(((float)(now - modeStartTime) / 2500.0f) * PI);
    uint8_t factor = (uint8_t)constrain(6.0f + 174.0f * powf(s, 2.2f), 6.0f, 180.0f);

    uint8_t r = (255 * factor) / 255;
    uint8_t g = (120 * factor) / 255;
    strip.setPixelColor(0, strip.Color(r, g, 0));
    strip.show();
  }

  // Live Intermission Glow: Calm relaxed team + cool ice cyan blend (~71 FPS gamma)
  void renderIntermission(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float scaledMs = getScaledMs(now, SPD_INTERMISSION);
    float s = 0.5f + 0.5f * sinf((scaledMs / 3200.0f) * PI);
    uint8_t factor = (uint8_t)constrain(14.0f + 161.0f * powf(s, 2.2f), 14.0f, 175.0f);

    // Blend 65% lifted team primary + 35% cool ice cyan (30, 170, 220)
    uint8_t baseR = (uint8_t)((priR * 65 + 30 * 35) / 100);
    uint8_t baseG = (uint8_t)((priG * 65 + 170 * 35) / 100);
    uint8_t baseB = (uint8_t)((priB * 65 + 220 * 35) / 100);

    uint8_t r = (baseR * factor) / 255;
    uint8_t g = (baseG * factor) / 255;
    uint8_t b = (baseB * factor) / 255;
    for (uint16_t i = 0; i < numLeds; i++) {
      strip.setPixelColor(i, strip.Color(r, g, b));
    }
    strip.show();
  }

  void renderBreathe(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float scaledMs = getScaledMs(now, SPD_IDLE_BREATHE);
    float s = 0.5f + 0.5f * sinf((scaledMs / 2200.0f) * PI);
    uint8_t factor = (uint8_t)constrain(10.0f + 245.0f * powf(s, 2.2f), 10.0f, 255.0f);

    uint8_t r = (priR * factor) / 255;
    uint8_t g = (priG * factor) / 255;
    uint8_t b = (priB * factor) / 255;
    for (uint16_t i = 0; i < numLeds; i++) {
      strip.setPixelColor(i, strip.Color(r, g, b));
    }
    strip.show();
  }

  void renderSolidTeamColour(unsigned long now) {
    if (now - lastFrameTime < 100) return;
    lastFrameTime = now;

    for (uint16_t i = 0; i < numLeds; i++) {
      strip.setPixelColor(i, strip.Color(priR, priG, priB));
    }
    strip.show();
  }

  void renderCandleFlicker(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    uint32_t tick = (uint32_t)(getScaledMs(now, SPD_IDLE_CANDLE) / 95.0f);
    bool retarget = (tick != lastCandleTick);
    if (retarget) lastCandleTick = tick;

    for (uint16_t i = 0; i < numLeds; i++) {
      if (retarget && (random(0, 3) == 0)) {
        candleTgt[i] = (uint8_t)random(35, 250);
      }
      int diff = (int)candleTgt[i] - (int)candleCur[i];
      if (abs(diff) <= 4) candleCur[i] = candleTgt[i];
      else candleCur[i] = (uint8_t)((int)candleCur[i] + (diff > 0 ? max(1, diff / 4) : min(-1, diff / 4)));

      uint8_t factor = strip.gamma8(candleCur[i]);
      if (factor < 8) factor = 8;
      uint8_t r = (priR * factor) / 255;
      uint8_t g = (priG * factor) / 255;
      uint8_t b = (priB * factor) / 255;
      strip.setPixelColor(i, strip.Color(r, g, b));
    }
    strip.show();
  }

  void renderOrbit(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float headAngle = wrap01(getScaledMs(now, SPD_IDLE_ORBIT) / 2160.0f);
    for (uint16_t i = 0; i < numLeds; i++) {
      float ahead = wrap01(coords[i].angle - headAngle);
      float behind = wrap01(headAngle - coords[i].angle);
      float v = 0.0f;
      if (ahead <= behind) {
        if (ahead < 0.07f) v = 0.5f * (1.0f + cosf(PI * (ahead / 0.07f)));
      } else {
        if (behind < 0.38f) v = 0.5f * (1.0f + cosf(PI * (behind / 0.38f)));
      }
      float k = powf(v, 2.2f);
      float hot = powf(v, 5.0f) * 45.0f;
      uint8_t r = qadd8((uint8_t)(priR * k), (uint8_t)hot);
      uint8_t g = qadd8((uint8_t)(priG * k), (uint8_t)hot);
      uint8_t b = qadd8((uint8_t)(priB * k), (uint8_t)hot);
      strip.setPixelColor(coords[i].physIdx, strip.Color(r, g, b));
    }
    strip.show();
  }

  // Idle 5: Hue-safe 2-color team stripes wave with soft glint (~71 FPS)
  void renderTeamStripes(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float phase = wrap01(getScaledMs(now, SPD_IDLE_STRIPES) / 3600.0f);
    for (uint16_t i = 0; i < numLeds; i++) {
      float wave = 0.5f + 0.5f * sinf(TWO_PI * (coords[i].angle * 2.0f + coords[i].height * 0.6f - phase));
      uint8_t r, g, b;
      blendTeamColors(wave, r, g, b);
      float glint = powf(0.5f + 0.5f * sinf(TWO_PI * (phase * 1.5f + coords[i].localIdx * 0.37f)), 10.0f);
      r = qadd8(r, (uint8_t)(glint * 50.0f));
      g = qadd8(g, (uint8_t)(glint * 50.0f));
      b = qadd8(b, (uint8_t)(glint * 50.0f));
      strip.setPixelColor(coords[i].physIdx, strip.Color(r, g, b));
    }
    strip.show();
  }

  // Idle 6: Northern Lights (Aurora) (~71 FPS)
  void renderAurora(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float t = getScaledMs(now, SPD_IDLE_AURORA) / 1000.0f;
    for (uint16_t i = 0; i < numLeds; i++) {
      float w1 = 0.5f + 0.5f * sinf(TWO_PI * coords[i].angle * 2.0f + t * 0.85f + coords[i].height * 2.2f);
      float w2 = 0.5f + 0.5f * cosf(TWO_PI * coords[i].angle - t * 0.55f + coords[i].height * 3.1f);
      float lum = 0.30f + 0.70f * powf(w1, 1.5f);
      uint8_t r = (uint8_t)constrain((18.0f + w2 * 125.0f) * lum, 0.0f, 255.0f);
      uint8_t g = (uint8_t)constrain((185.0f * (1.0f - w2 * 0.55f) + 35.0f) * lum, 0.0f, 255.0f);
      uint8_t b = (uint8_t)constrain((120.0f + w2 * 130.0f) * lum, 0.0f, 255.0f);
      strip.setPixelColor(coords[i].physIdx, strip.Color(r, g, b));
    }
    strip.show();
  }

  // Idle 7: Yule Fire / Arena Ember (~71 FPS)
  void renderYuleFire(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float t = getScaledMs(now, SPD_IDLE_FIRE) / 1000.0f;
    for (uint16_t i = 0; i < numLeds; i++) {
      float flick = 0.5f + 0.5f * sinf(t * 7.2f + coords[i].physIdx * 1.9f + coords[i].angle * 9.0f)
                         * cosf(t * 4.5f - coords[i].height * 5.0f);
      float heat = constrain(1.0f - coords[i].height * 0.65f + (flick - 0.5f) * 0.55f, 0.08f, 1.0f);
      uint8_t r = (uint8_t)(255.0f * heat);
      uint8_t g = (uint8_t)(120.0f * powf(heat, 1.8f));
      uint8_t b = (uint8_t)(16.0f * powf(heat, 3.0f));
      strip.setPixelColor(coords[i].physIdx, strip.Color(r, g, b));
    }
    strip.show();
  }

  // Idle 8: Snowfall (~71 FPS)
  void renderSnowfall(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float t = getScaledMs(now, SPD_IDLE_SNOW) / 1000.0f;
    for (uint16_t i = 0; i < numLeds; i++) {
      float fall = wrap01(coords[i].height + t * 0.35f + coords[i].angle * 1.7f + (coords[i].segIdx * 0.23f));
      float flake = (fall < 0.14f) ? (1.0f - fall / 0.14f) : 0.0f;
      flake = powf(flake, 2.2f);
      uint8_t r = (uint8_t)constrain(8.0f + flake * 230.0f, 0.0f, 255.0f);
      uint8_t g = (uint8_t)constrain(24.0f + flake * 225.0f, 0.0f, 255.0f);
      uint8_t b = (uint8_t)constrain(62.0f + flake * 193.0f, 0.0f, 255.0f);
      strip.setPixelColor(coords[i].physIdx, strip.Color(r, g, b));
    }
    strip.show();
  }

  void renderRainbow(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    float baseHue = wrap01(getScaledMs(now, SPD_VICTORY) / 6400.0f);
    for (uint16_t i = 0; i < numLeds; i++) {
      float h = wrap01(baseHue + coords[i].angle + coords[i].height * 0.25f);
      uint16_t pixelHue = (uint16_t)(h * 65535.0f);
      strip.setPixelColor(coords[i].physIdx, strip.gamma32(strip.ColorHSV(pixelHue)));
    }
    strip.show();
  }

  // Interactive Visual Alignment Test (~71 FPS)
  void renderAlignmentTest(unsigned long now) {
    if (now - lastFrameTime < 14) return;
    lastFrameTime = now;

    strip.clear();
    float elapsed = (float)(now - modeStartTime);
    float cwSweepAngle = wrap01(elapsed / 1440.0f);
    float riseHeight = wrap01(elapsed / 1080.0f);
    bool isStrips4 = (layout == LED_LAYOUT_STRIPS4 || layout == LED_LAYOUT_RING_STRIPS4);

    static constexpr uint8_t STRIP_COLORS[4][3] = {
      {255,  25,  25}, // Wired Strip #1: Red
      { 25, 255,  70}, // Wired Strip #2: Green
      { 40, 140, 255}, // Wired Strip #3: Blue
      {210,  60, 255}  // Wired Strip #4: Purple
    };

    for (uint16_t i = 0; i < numLeds; i++) {
      const LedCoord &c = coords[i];

      if (c.zone == 0) {
        if (alignSubMode == 2 || (isStrips4 && alignStripFocus >= 0)) continue; // Hide ring while isolating a strip
        uint8_t r = 6, g = 8, b = 14;

        if (circDist(c.angle, cwSweepAngle) < 0.055f) {
          r = 0; g = 225; b = 255;
        }
        if (c.localIdx == 0) {
          r = 255; g = 20; b = 20;
        } else if (c.localIdx == 1) {
          r = 20; g = 255; b = 60;
        }
        strip.setPixelColor(c.physIdx, strip.Color(r, g, b));

      } else {
        if (alignSubMode == 1) continue; // Ring Only test

        if (isStrips4) {
          uint8_t s = c.segIdx & 0x03;
          if (alignStripFocus >= 0 && s != (uint8_t)alignStripFocus) {
            continue; // Single-strip identifier mode: keep other strips off
          }
          // Subtle fixed strip-identity tint along the column
          uint8_t r = STRIP_COLORS[s][0] / 10;
          uint8_t g = STRIP_COLORS[s][1] / 10;
          uint8_t b = STRIP_COLORS[s][2] / 10;

          float hd = fabsf(c.height - riseHeight);
          if (hd < 0.18f) {
            float k = 1.0f - (hd / 0.18f);
            r = (uint8_t)(40 + 215 * k);
            g = (uint8_t)(20 + 155 * k);
            b = 0;
          }
          if (c.localIdx == 0) {
            if (alignStripFocus >= 0) {
              r = 255; g = 255; b = 255; // Isolated strip bottom anchor
            } else {
              r = STRIP_COLORS[s][0];
              g = STRIP_COLORS[s][1];
              b = STRIP_COLORS[s][2];
            }
          }
          strip.setPixelColor(c.physIdx, strip.Color(r, g, b));
        } else {
          // Center Rod Spiral
          uint8_t r = 14, g = 8, b = 0;
          float hd = fabsf(c.height - riseHeight);
          if (hd < 0.16f) {
            float k = 1.0f - (hd / 0.16f);
            r = (uint8_t)(40 + 215 * k);
            g = (uint8_t)(20 + 155 * k);
            b = 0;
          }
          if (c.height <= 0.22f) {
            if (circDist(c.angle, 0.0f) < 0.065f) {
              r = 255; g = 20; b = 20;
            } else if (circDist(c.angle, 0.25f) < 0.065f) {
              r = 20; g = 255; b = 60;
            }
          }
          strip.setPixelColor(c.physIdx, strip.Color(r, g, b));
        }
      }
    }

    strip.show();
  }

  static inline uint8_t qadd8(uint8_t i, uint8_t j) {
    int t = i + j;
    if (t > 255) t = 255;
    return (uint8_t)t;
  }
};
