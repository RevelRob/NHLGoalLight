#pragma once
#include <Arduino.h>

#define FIRMWARE_VERSION     "1.1.0.41-beta"
#define GITHUB_REPO          "RevelRob/NHLGoalLight"
#define MAX_WLED_DEVICES     4

// =====================================================
// PIN DEFINITIONS - Tailored for ESP32-S3 Super Mini
// =====================================================

#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(ARDUINO_ESP32S3_DEV)
  // ESP32-S3 Super Mini Default Pinout (Matches V3 Carrier PCB Rev 4.12)
  #define PIN_STATUS_LED   8   // Built-in blue LED on Super Mini (active LOW)
  #define PIN_NEOPIXEL     4   // GPIO 4 -> NeoPixel DIN (via 330 ohm resistor R1)
  #define PIN_BUTTON       9   // GPIO 9 -> Tactile Switch to GND (INPUT_PULLUP)

  // MAX98357A I2S Class-D DAC Pins (No external controller needed!)
  #define PIN_I2S_BCLK     1   // GPIO 1 -> MAX98357A BCLK (Bit Clock)
  #define PIN_I2S_LRC      2   // GPIO 2 -> MAX98357A LRC / WS (Word Select)
  #define PIN_I2S_DOUT     3   // GPIO 3 -> MAX98357A DIN (Audio Data In)

  // Optional MicroSD Card Module (Standard SPI, works with or without SD)
  #define ENABLE_MICROSD_MODULE 0  // 0 = Lean native I2S synthesizer (saves ~75KB flash), 1 = Enable SPI SD card FATFS
  #define PIN_SD_CS        10  // GPIO 10 -> MicroSD CS
  #define PIN_SD_MOSI      11  // GPIO 11 -> MicroSD MOSI
  #define PIN_SD_SCK       12  // GPIO 12 -> MicroSD SCK
  #define PIN_SD_MISO      13  // GPIO 13 -> MicroSD MISO

  // Phase 3: Round Display (Optional / Future)
  #define PIN_LCD_CS       7   // Display CS
  #define PIN_LCD_DC       6   // Display DC
  #define PIN_LCD_RST      5   // Reset

#elif defined(CONFIG_IDF_TARGET_ESP32C3) || defined(ARDUINO_SEEED_XIAO_ESP32C3)
  // Seeed XIAO ESP32-C3 Pins
  #define PIN_NEOPIXEL     D3  // GPIO 5
  #define PIN_BUTTON       D4  // GPIO 6
  #define PIN_I2S_BCLK     D7  // GPIO 21
  #define PIN_I2S_LRC      D6  // GPIO 20
  #define PIN_I2S_DOUT     D8  // GPIO 8
  #define PIN_SD_CS        D2  // GPIO 4
  #define PIN_SD_MOSI      D10 // GPIO 10
  #define PIN_SD_SCK       D9  // GPIO 9
  #define PIN_SD_MISO      D1  // GPIO 3

#else
  // Standard ESP32-WROOM-32 DevKit Pins
  #define PIN_NEOPIXEL     18
  #define PIN_BUTTON       4
  #define PIN_I2S_BCLK     26
  #define PIN_I2S_LRC      25
  #define PIN_I2S_DOUT     22
  #define PIN_SD_CS        5
  #define PIN_SD_MOSI      23
  #define PIN_SD_SCK       18
  #define PIN_SD_MISO      19
#endif

// =====================================================
// HARDWARE DEFAULTS & LED GEOMETRY ENUM
// =====================================================
#define NUM_LEDS_DEFAULT     16     // 16 or 24 LED NeoPixel ring
#define MAX_TOTAL_LEDS       300
#define DEFAULT_BRIGHTNESS   180    // 0-255 scale
#define DEFAULT_VOLUME_IDX   3      // 0-5 volume preset
#define DEFAULT_HORN_SEC     12     // Goal celebration duration

enum LedLayoutType : uint8_t {
  LED_LAYOUT_RING         = 0, // Ring Only (16/24 NeoPixel Ring)
  LED_LAYOUT_STRIPS4      = 1, // 4 Parallel Vertical Strips
  LED_LAYOUT_SPIRAL       = 2, // Center Rod Upward Spiral (Part 11)
  LED_LAYOUT_RING_STRIPS4 = 3, // Ring + 4 Parallel Strips
  LED_LAYOUT_RING_SPIRAL  = 4  // Ring + Center Rod Spiral
};

// =====================================================
// NETWORK DEFAULTS
// =====================================================
#define AP_SSID              "NHL-Goal-Light-Setup"
#define AP_PASSWORD          ""     // Open network for quick mobile setup
#define MDNS_HOSTNAME        "goallight"

// =====================================================
// PERSISTENT CONFIGURATION STRUCT
// =====================================================
enum AnimSpeedSlot : uint8_t {
  SPD_GOAL_BEACON    = 0,
  SPD_GOAL_STROBE    = 1,
  SPD_GOAL_BREATHE   = 2,
  SPD_GOAL_SIREN     = 3,
  SPD_GOAL_HEARTBEAT = 4,
  SPD_OPPONENT       = 5,
  SPD_POWERPLAY      = 6,
  SPD_BUZZER         = 7,
  SPD_INTERMISSION   = 8,
  SPD_VICTORY        = 9,
  SPD_IDLE_BREATHE   = 10,
  SPD_IDLE_CANDLE    = 11,
  SPD_IDLE_ORBIT     = 12,
  SPD_IDLE_STRIPES   = 13,
  SPD_IDLE_AURORA    = 14,
  SPD_IDLE_FIRE      = 15,
  SPD_IDLE_SNOW      = 16,
  SPD_GOAL_CHASE     = 17,
  SPD_GOAL_FIREWORKS = 18,
  SPD_GOAL_SCANNER   = 19,
  SPD_IDLE_ICEWAVES  = 20,
  SPD_IDLE_COLORWAVES= 21,
  SPD_IDLE_METEOR    = 22,
  ANIM_SPEED_COUNT   = 23
};

struct WledDeviceConfig {
  bool enabled;
  char name[24];
  char host[48];
  uint8_t mode;       // 0 = DNRGB LED Range (UDP 21324), 1 = JSON Segment / Preset (/json/state)
  bool events_only;   // true = Events Only, false = Always Mirror
  uint16_t start_led; // 0..999 (DNRGB start LED index)
  uint16_t led_count; // 1..300
  uint8_t segment_id; // 0..15 (WLED JSON segment id)
  uint8_t preset_id;  // 0 = auto team/event color & fx, 1..250 = WLED preset ID
};

struct SystemConfig {
  char device_name[33];      // Friendly name (e.g. "NHL Goal Light", "Living Room Beacon")
  char wifi_ssid[33];
  char wifi_pass[65];
  char ap_password[33];      // SoftAP password (empty = open, min 8 chars = WPA2)
  char primary_team[4];      // e.g. "TOR"

  // Hardware Module Enablement
  bool hw_lights_enabled;    // WS2812B RGB LEDs attached
  bool hw_speaker_enabled;   // MAX98357A I2S audio DAC attached
  bool hw_display_enabled;   // GC9A01 circular LCD attached (Phase 3)
  uint8_t display_rotation;  // GC9A01 orientation 0..3 (0/90/180/270 deg)
  bool display_mirror;       // Flip horizontal scan (alternate GC9A01 glass)
  uint8_t display_brightness;// GC9A01 software color brightness 20..255
  uint8_t display_sleep_policy; // 0=Always On, 1=Game Day Only, 2=Active Game Only, 3=Night Quiet Hours
  uint8_t display_quiet_start;  // 0..23 hour local
  uint8_t display_quiet_end;    // 0..23 hour local
  bool display_manual_off;      // Instant software Display On/Off toggle
  int16_t tz_offset_min;        // Browser local UTC offset in minutes (default -300 EST)

  // LED Geometry & Orientation (Lights Tab)
  uint16_t num_leds;           // Derived total pixel count (4 to 300)
  uint8_t led_layout;          // LedLayoutType (0..4)
  uint16_t ring_leds;          // Pixels in base ring (4..120)
  uint16_t strip_leds;         // Pixels per vertical strip in 4-strip modes (2..60)
  uint16_t spiral_leds;        // Total pixels wrapped around center rod spiral (4..240)
  uint8_t spiral_turns;        // Number of full upward wraps around rod (1..12)
  bool led_ring_first;         // Combined modes: true=Ring wired first, false=Tower wired first
  uint16_t led_ring_offset;    // Ring pixel index facing Front / 12 o'clock (0..ring_leds-1)
  bool led_reverse;            // Reverse ring CW/CCW direction
  uint8_t led_strip_offset;    // Spiral start quadrant (0..3)
  bool led_strip_reverse;      // Reverse spiral CW/CCW direction
  bool led_strip_serpentine;   // Legacy serpentine flag (migrated to strip_top_down[])
  bool led_vertical_flip;      // Flip Bottom <-> Top for spiral
  uint8_t strip_pos[4];        // Physical 45° corner (0=45° FL, 1=135° BL, 2=225° BR, 3=315° FR) per wired segment 0..3
  bool strip_top_down[4];      // Wired direction per segment 0..3 (false=Bottom->Top, true=Top->Bottom)
  uint8_t idle_effect;         // 0=Dark, 1=Breathe, 2=Solid, 3=Candle, 4=Orbit, 5=Stripes, 6=Aurora, 7=Fire, 8=Snow, 9=IceWaves, 10=Colorwaves, 11=Meteor

  // Master Levels & Celebration
  uint8_t brightness;          // 0-255 scale
  uint8_t volume_index;        // 0-5 scale
  uint8_t celebration_sec;     // 5-30 seconds
  uint8_t effect_style;        // 0=Halogen, 1=Strobe, 2=Breathe, 3=DualSiren, 4=Heartbeat, 5=Chase, 6=Fireworks, 7=Scanner
  bool goal_classic_red;       // false=Team Colours, true=Classic Goal Light Red
  uint8_t beacon_profile;      // 0=Classic Halogen, 1=Symmetric Smooth, 2=Sharp Tail
  bool beacon_dual;            // false=Single reflector, true=Dual opposed reflectors (180 deg)
  bool goal_lights_enabled;
  bool goal_display_enabled;
  uint8_t goal_sound_id;       // 0=None, 1..7=Synths, 10..13=Custom Slots 0..3
  uint8_t goal_volume;         // 0=Master, 1..5=Override

  // Event Action Flags & Options (Events Tab)
  bool alert_opponent_goal;       // Alert on opponent goals
  bool alert_opponent_sound;      // Legacy mirrored from opp_sound_id != 0
  uint8_t alert_opponent_color;   // 0=Subdued Amber, 1=Red Warning
  bool opp_lights_enabled;
  bool opp_display_enabled;
  uint8_t opp_effect;             // 0=Native, 1..8=Goal celebration patterns
  uint8_t opp_sound_id;
  uint8_t opp_volume;

  bool alert_power_play;          // Alert on power play
  bool alert_power_play_sound;    // Legacy mirrored from pp_sound_id != 0
  uint8_t alert_power_play_color; // 0=Vibrant Gold, 1=Team Colours
  bool pp_lights_enabled;
  bool pp_display_enabled;
  uint8_t pp_effect;
  uint8_t pp_sound_id;
  uint8_t pp_volume;

  bool alert_period_buzzer;       // Buzzer on period end/start
  bool alert_period_buzzer_sound; // Legacy mirrored from buzzer_sound_id != 0
  uint8_t alert_period_buzzer_color; // 0=Classic Red, 1=Team Colours
  bool buzzer_lights_enabled;
  bool buzzer_display_enabled;
  uint8_t buzzer_effect;
  uint8_t buzzer_sound_id;
  uint8_t buzzer_volume;

  bool alert_intermission;        // Intermission lighting mode
  uint8_t alert_intermission_style; // 0=Calm Breathe, 1=Dim Solid, 2=Dark Off
  bool intermission_display_enabled;
  uint8_t intermission_sound_id;
  uint8_t intermission_volume;

  bool alert_game_win;            // Extended victory celebration
  bool alert_game_win_sound;      // Legacy mirrored from win_sound_id != 0
  uint8_t alert_game_win_effect;  // 0=Rainbow Wheel, 1..8=Goal celebration patterns
  bool win_lights_enabled;
  bool win_display_enabled;
  uint8_t win_sound_id;
  uint8_t win_volume;

  // Broadcast Synchronisation & Schedule Rollover
  uint16_t broadcast_delay_sec;   // TV broadcast delay buffer (0 to 180 seconds)
  uint8_t feed_lag_sec;           // Learned NHL API upstream delay compensation (0..25 seconds)
  uint8_t post_game_delay_min;    // Minutes after Final before advancing Upcoming Game (0..60, default 10)

  // Companion WLED Multi-Controller Sync
  bool wled_enabled;
  bool wled_events_only;          // Legacy fallback
  char wled_host[128];            // Legacy fallback
  uint16_t wled_leds;             // Legacy fallback
  WledDeviceConfig wled_devices[MAX_WLED_DEVICES];

  // Custom Sound Slot Names (LittleFS /snd_0.glh .. /snd_3.glh)
  char sound_names[4][24];

  // Pre-Game Notifications (ntfy) & Optional Standby Mode
  bool ntfy_enabled;
  char ntfy_topic[48];
  bool ask_before_game;

  // Animation Speeds (percentage 25..250, 100 = 1.00x) & OTA Update Channel
  uint8_t anim_speed[ANIM_SPEED_COUNT];
  bool ota_beta_channel;          // true = include pre-release/beta + newer stable; false = stable only
};

// Compute clamped total pixel count from layout + component pixel counts
inline uint16_t calcTotalLeds(const SystemConfig &cfg) {
  uint32_t total = 0;
  switch (cfg.led_layout) {
    case LED_LAYOUT_RING:
      total = cfg.ring_leds;
      break;
    case LED_LAYOUT_STRIPS4:
      total = (uint32_t)cfg.strip_leds * 4UL;
      break;
    case LED_LAYOUT_SPIRAL:
      total = cfg.spiral_leds;
      break;
    case LED_LAYOUT_RING_STRIPS4:
      total = (uint32_t)cfg.ring_leds + ((uint32_t)cfg.strip_leds * 4UL);
      break;
    case LED_LAYOUT_RING_SPIRAL:
      total = (uint32_t)cfg.ring_leds + (uint32_t)cfg.spiral_leds;
      break;
    default:
      total = cfg.ring_leds;
      break;
  }
  if (total < 4) total = 4;
  if (total > MAX_TOTAL_LEDS) total = MAX_TOTAL_LEDS;
  return (uint16_t)total;
}

inline void clampGeometryConfig(SystemConfig &cfg) {
  if (cfg.led_layout > LED_LAYOUT_RING_SPIRAL) cfg.led_layout = LED_LAYOUT_RING;
  if (cfg.ring_leds < 4) cfg.ring_leds = 4;
  if (cfg.ring_leds > 120) cfg.ring_leds = 120;
  if (cfg.strip_leds < 2) cfg.strip_leds = 2;
  if (cfg.strip_leds > 60) cfg.strip_leds = 60;
  if (cfg.spiral_leds < 4) cfg.spiral_leds = 4;
  if (cfg.spiral_leds > 240) cfg.spiral_leds = 240;
  if (cfg.spiral_turns < 1) cfg.spiral_turns = 1;
  if (cfg.spiral_turns > 12) cfg.spiral_turns = 12;
  if (cfg.led_ring_offset >= cfg.ring_leds) cfg.led_ring_offset %= cfg.ring_leds;
  cfg.led_strip_offset &= 0x03;
  for (int i = 0; i < 4; i++) {
    cfg.strip_pos[i] &= 0x03;
  }
  for (int i = 0; i < ANIM_SPEED_COUNT; i++) {
    if (cfg.anim_speed[i] == 0) cfg.anim_speed[i] = 100;
    else if (cfg.anim_speed[i] < 25) cfg.anim_speed[i] = 25;
    else if (cfg.anim_speed[i] > 250) cfg.anim_speed[i] = 250;
  }
  if (cfg.idle_effect > 11) cfg.idle_effect = 1;
  if (cfg.effect_style > 7) cfg.effect_style = 0;
  if (cfg.opp_effect > 8) cfg.opp_effect = 0;
  if (cfg.pp_effect > 8) cfg.pp_effect = 0;
  if (cfg.buzzer_effect > 8) cfg.buzzer_effect = 0;
  if (cfg.alert_game_win_effect > 8) cfg.alert_game_win_effect = 0;
  if (cfg.goal_volume > 5) cfg.goal_volume = 0;
  if (cfg.opp_volume > 5) cfg.opp_volume = 0;
  if (cfg.pp_volume > 5) cfg.pp_volume = 0;
  if (cfg.buzzer_volume > 5) cfg.buzzer_volume = 0;
  if (cfg.intermission_volume > 5) cfg.intermission_volume = 0;
  if (cfg.win_volume > 5) cfg.win_volume = 0;
  if (cfg.beacon_profile > 2) cfg.beacon_profile = 0;
  if (cfg.feed_lag_sec > 25) cfg.feed_lag_sec = 25;
  if (cfg.post_game_delay_min > 60) cfg.post_game_delay_min = 60;
  if (cfg.display_sleep_policy > 3) cfg.display_sleep_policy = 0;
  if (cfg.display_quiet_start > 23) cfg.display_quiet_start = 23;
  if (cfg.display_quiet_end > 23) cfg.display_quiet_end = 8;
  if (cfg.wled_leds < 1) cfg.wled_leds = 60;
  else if (cfg.wled_leds > 300) cfg.wled_leds = 300;
  for (int i = 0; i < MAX_WLED_DEVICES; i++) {
    if (cfg.wled_devices[i].mode > 1) cfg.wled_devices[i].mode = 0;
    if (cfg.wled_devices[i].start_led > 999) cfg.wled_devices[i].start_led = 999;
    if (cfg.wled_devices[i].led_count < 1) cfg.wled_devices[i].led_count = 60;
    else if (cfg.wled_devices[i].led_count > 300) cfg.wled_devices[i].led_count = 300;
    if (cfg.wled_devices[i].segment_id > 15) cfg.wled_devices[i].segment_id = 0;
    if (cfg.wled_devices[i].preset_id > 250) cfg.wled_devices[i].preset_id = 0;
    cfg.wled_devices[i].name[sizeof(cfg.wled_devices[i].name) - 1] = '\0';
    cfg.wled_devices[i].host[sizeof(cfg.wled_devices[i].host) - 1] = '\0';
  }
  cfg.display_rotation &= 0x03;
  if (cfg.display_brightness < 20) cfg.display_brightness = 20;
  cfg.num_leds = calcTotalLeds(cfg);
}

inline void initDefaultConfig(SystemConfig &cfg) {
  memset(&cfg, 0, sizeof(SystemConfig));
  strncpy(cfg.device_name, "NHL Goal Light", sizeof(cfg.device_name) - 1);
  strncpy(cfg.wifi_ssid, "", sizeof(cfg.wifi_ssid) - 1);
  strncpy(cfg.wifi_pass, "", sizeof(cfg.wifi_pass) - 1);
  strncpy(cfg.ap_password, "", sizeof(cfg.ap_password) - 1);
  strncpy(cfg.primary_team, "TOR", sizeof(cfg.primary_team) - 1);

  cfg.hw_lights_enabled = true;
  cfg.hw_speaker_enabled = true;
  cfg.hw_display_enabled = false;
  cfg.display_rotation = 0;
  cfg.display_mirror = false;
  cfg.display_brightness = 220;
  cfg.display_sleep_policy = 0;
  cfg.display_quiet_start = 23;
  cfg.display_quiet_end = 8;
  cfg.display_manual_off = false;
  cfg.tz_offset_min = -300;

  cfg.led_layout = LED_LAYOUT_RING;
  cfg.ring_leds = NUM_LEDS_DEFAULT;
  cfg.strip_leds = 8;
  cfg.spiral_leds = 30;
  cfg.spiral_turns = 4;
  cfg.led_ring_first = true;
  cfg.led_ring_offset = 0;
  cfg.led_reverse = false;
  cfg.led_strip_offset = 0;
  cfg.led_strip_reverse = false;
  cfg.led_strip_serpentine = true;
  cfg.led_vertical_flip = false;
  for (int i = 0; i < 4; i++) {
    cfg.strip_pos[i] = (uint8_t)i;          // 45° FL, 135° BL, 225° BR, 315° FR
    cfg.strip_top_down[i] = (i % 2 == 1);   // Default serpentine ↑ ↓ ↑ ↓
  }
  cfg.num_leds = calcTotalLeds(cfg);
  cfg.idle_effect = 1; // Team Colour Breathe

  cfg.brightness = DEFAULT_BRIGHTNESS;
  cfg.volume_index = DEFAULT_VOLUME_IDX;
  cfg.celebration_sec = DEFAULT_HORN_SEC;
  cfg.effect_style = 0; // Rotating Halogen Beacon
  cfg.goal_classic_red = false; // Default to Team Colours (toggle to Classic Red)
  cfg.beacon_profile = 0; // Classic Halogen
  cfg.beacon_dual = false;
  cfg.goal_lights_enabled = true;
  cfg.goal_display_enabled = true;
  cfg.goal_sound_id = 1;
  cfg.goal_volume = 0;

  cfg.alert_opponent_goal = false;
  cfg.alert_opponent_sound = true;
  cfg.alert_opponent_color = 0; // Subdued Amber
  cfg.opp_lights_enabled = true;
  cfg.opp_display_enabled = true;
  cfg.opp_effect = 0;
  cfg.opp_sound_id = 7;
  cfg.opp_volume = 0;

  cfg.alert_power_play = true;
  cfg.alert_power_play_sound = true;
  cfg.alert_power_play_color = 0; // Vibrant Gold
  cfg.pp_lights_enabled = true;
  cfg.pp_display_enabled = true;
  cfg.pp_effect = 0;
  cfg.pp_sound_id = 4;
  cfg.pp_volume = 0;

  cfg.alert_period_buzzer = true;
  cfg.alert_period_buzzer_sound = true;
  cfg.alert_period_buzzer_color = 0; // Classic Red
  cfg.buzzer_lights_enabled = true;
  cfg.buzzer_display_enabled = true;
  cfg.buzzer_effect = 0;
  cfg.buzzer_sound_id = 5;
  cfg.buzzer_volume = 0;

  cfg.alert_intermission = true;
  cfg.alert_intermission_style = 0; // Calm Breathe
  cfg.intermission_display_enabled = true;
  cfg.intermission_sound_id = 0;
  cfg.intermission_volume = 0;

  cfg.alert_game_win = true;
  cfg.alert_game_win_sound = true;
  cfg.alert_game_win_effect = 0; // Rainbow
  cfg.win_lights_enabled = true;
  cfg.win_display_enabled = true;
  cfg.win_sound_id = 6;
  cfg.win_volume = 0;

  cfg.broadcast_delay_sec = 0;
  cfg.feed_lag_sec = 6;
  cfg.post_game_delay_min = 10;
  cfg.wled_enabled = false;
  cfg.wled_events_only = true;
  cfg.wled_host[0] = '\0';
  cfg.wled_leds = 60;
  for (int i = 0; i < MAX_WLED_DEVICES; i++) {
    cfg.wled_devices[i].enabled = false;
    snprintf(cfg.wled_devices[i].name, sizeof(cfg.wled_devices[i].name), "WLED %d", i + 1);
    cfg.wled_devices[i].host[0] = '\0';
    cfg.wled_devices[i].mode = 0;
    cfg.wled_devices[i].events_only = true;
    cfg.wled_devices[i].start_led = 0;
    cfg.wled_devices[i].led_count = 60;
    cfg.wled_devices[i].segment_id = 0;
    cfg.wled_devices[i].preset_id = 0;
  }
  for (int i = 0; i < 4; i++) {
    snprintf(cfg.sound_names[i], sizeof(cfg.sound_names[i]), "Custom Sound %d", i + 1);
  }
  cfg.ntfy_enabled = false;
  cfg.ntfy_topic[0] = '\0';
  cfg.ask_before_game = false;
  for (int i = 0; i < ANIM_SPEED_COUNT; i++) {
    cfg.anim_speed[i] = 100;
  }
  cfg.ota_beta_channel = (strstr(FIRMWARE_VERSION, "beta") != nullptr);
}
