#pragma once
#include <Arduino.h>
#include <SPI.h>
#include "Config.h"
#include "Teams.h"
#include "NhlClient.h"

enum DispMode : uint8_t {
  DISP_OFF = 0,
  DISP_IDLE,
  DISP_LIVE,
  DISP_EVENT_GOAL,
  DISP_EVENT_OPP,
  DISP_EVENT_PP,
  DISP_EVENT_BUZZER,
  DISP_EVENT_WIN,
  DISP_TEST_COLORS,
  DISP_TEST_ALIGN,
  DISP_TEST_MOCK,
  DISP_TEST_SLEEP
};

// Compact 5x7 font covering ASCII 0x20..0x5F (lowercase folds to uppercase)
static const uint8_t FONT5X7_PROGMEM[64][5] PROGMEM = {
  {0x00,0x00,0x00,0x00,0x00}, // ' ' 0x20
  {0x00,0x00,0x5F,0x00,0x00}, // '!' 0x21
  {0x00,0x07,0x00,0x07,0x00}, // '"' 0x22
  {0x14,0x7F,0x14,0x7F,0x14}, // '#' 0x23
  {0x24,0x2A,0x7F,0x2A,0x12}, // '$' 0x24
  {0x23,0x13,0x08,0x64,0x62}, // '%' 0x25
  {0x36,0x49,0x55,0x22,0x50}, // '&' 0x26
  {0x00,0x05,0x03,0x00,0x00}, // '\'' 0x27
  {0x00,0x1C,0x22,0x41,0x00}, // '(' 0x28
  {0x00,0x41,0x22,0x1C,0x00}, // ')' 0x29
  {0x14,0x08,0x3E,0x08,0x14}, // '*' 0x2A
  {0x08,0x08,0x3E,0x08,0x08}, // '+' 0x2B
  {0x00,0x50,0x30,0x00,0x00}, // ',' 0x2C
  {0x08,0x08,0x08,0x08,0x08}, // '-' 0x2D
  {0x00,0x60,0x60,0x00,0x00}, // '.' 0x2E
  {0x20,0x10,0x08,0x04,0x02}, // '/' 0x2F
  {0x3E,0x51,0x49,0x45,0x3E}, // '0' 0x30
  {0x00,0x42,0x7F,0x40,0x00}, // '1' 0x31
  {0x42,0x61,0x51,0x49,0x46}, // '2' 0x32
  {0x21,0x41,0x45,0x4B,0x31}, // '3' 0x33
  {0x18,0x14,0x12,0x7F,0x10}, // '4' 0x34
  {0x27,0x45,0x45,0x45,0x39}, // '5' 0x35
  {0x3C,0x4A,0x49,0x49,0x30}, // '6' 0x36
  {0x01,0x71,0x09,0x05,0x03}, // '7' 0x37
  {0x36,0x49,0x49,0x49,0x36}, // '8' 0x38
  {0x06,0x49,0x49,0x29,0x1E}, // '9' 0x39
  {0x00,0x36,0x36,0x00,0x00}, // ':' 0x3A
  {0x00,0x56,0x36,0x00,0x00}, // ';' 0x3B
  {0x08,0x14,0x22,0x41,0x00}, // '<' 0x3C
  {0x14,0x14,0x14,0x14,0x14}, // '=' 0x3D
  {0x00,0x41,0x22,0x14,0x08}, // '>' 0x3E
  {0x02,0x01,0x51,0x09,0x06}, // '?' 0x3F
  {0x32,0x49,0x79,0x41,0x3E}, // '@' 0x40
  {0x7E,0x11,0x11,0x11,0x7E}, // 'A' 0x41
  {0x7F,0x49,0x49,0x49,0x36}, // 'B' 0x42
  {0x3E,0x41,0x41,0x41,0x22}, // 'C' 0x43
  {0x7F,0x41,0x41,0x22,0x1C}, // 'D' 0x44
  {0x7F,0x49,0x49,0x49,0x41}, // 'E' 0x45
  {0x7F,0x09,0x09,0x09,0x01}, // 'F' 0x46
  {0x3E,0x41,0x49,0x49,0x7A}, // 'G' 0x47
  {0x7F,0x08,0x08,0x08,0x7F}, // 'H' 0x48
  {0x00,0x41,0x7F,0x41,0x00}, // 'I' 0x49
  {0x20,0x40,0x41,0x3F,0x01}, // 'J' 0x4A
  {0x7F,0x08,0x14,0x22,0x41}, // 'K' 0x4B
  {0x7F,0x40,0x40,0x40,0x40}, // 'L' 0x4C
  {0x7F,0x02,0x0C,0x02,0x7F}, // 'M' 0x4D
  {0x7F,0x04,0x08,0x10,0x7F}, // 'N' 0x4E
  {0x3E,0x41,0x41,0x41,0x3E}, // 'O' 0x4F
  {0x7F,0x09,0x09,0x09,0x06}, // 'P' 0x50
  {0x3E,0x41,0x51,0x21,0x5E}, // 'Q' 0x51
  {0x7F,0x09,0x19,0x29,0x46}, // 'R' 0x52
  {0x46,0x49,0x49,0x49,0x31}, // 'S' 0x53
  {0x01,0x01,0x7F,0x01,0x01}, // 'T' 0x54
  {0x3F,0x40,0x40,0x40,0x3F}, // 'U' 0x55
  {0x1F,0x20,0x40,0x20,0x1F}, // 'V' 0x56
  {0x3F,0x40,0x38,0x40,0x3F}, // 'W' 0x57
  {0x63,0x14,0x08,0x14,0x63}, // 'X' 0x58
  {0x07,0x08,0x70,0x08,0x07}, // 'Y' 0x59
  {0x61,0x51,0x49,0x45,0x43}, // 'Z' 0x5A
  {0x00,0x7F,0x41,0x41,0x00}, // '[' 0x5B
  {0x02,0x04,0x08,0x10,0x20}, // '\' 0x5C
  {0x00,0x41,0x41,0x7F,0x00}, // ']' 0x5D
  {0x04,0x02,0x01,0x02,0x04}, // '^' 0x5E
  {0x40,0x40,0x40,0x40,0x40}  // '_' 0x5F
};

// Standard GC9A01A 240x240 init sequence: {cmd, numArgs, args...}
static const uint8_t GC9A01_INIT_CMDS[] PROGMEM = {
  0xEF, 0,
  0xEB, 1, 0x14,
  0xFE, 0,
  0xEF, 0,
  0xEB, 1, 0x14,
  0x84, 1, 0x40,
  0x85, 1, 0xFF,
  0x86, 1, 0xFF,
  0x87, 1, 0xFF,
  0x88, 1, 0x0A,
  0x89, 1, 0x21,
  0x8A, 1, 0x00,
  0x8B, 1, 0x80,
  0x8C, 1, 0x01,
  0x8D, 1, 0x01,
  0x8E, 1, 0xFF,
  0x8F, 1, 0xFF,
  0xB6, 2, 0x00, 0x20,
  0x36, 1, 0x48,
  0x3A, 1, 0x05,
  0x90, 4, 0x08, 0x08, 0x08, 0x08,
  0xBD, 1, 0x06,
  0xBC, 1, 0x00,
  0xFF, 3, 0x60, 0x01, 0x04,
  0xC3, 1, 0x13,
  0xC4, 1, 0x13,
  0xC9, 1, 0x22,
  0xBE, 1, 0x11,
  0xE1, 2, 0x10, 0x0E,
  0xDF, 3, 0x21, 0x0C, 0x02,
  0xF0, 6, 0x45, 0x09, 0x08, 0x08, 0x26, 0x2A,
  0xF1, 6, 0x43, 0x70, 0x72, 0x36, 0x37, 0x6F,
  0xF2, 6, 0x45, 0x09, 0x08, 0x08, 0x26, 0x2A,
  0xF3, 6, 0x43, 0x70, 0x72, 0x36, 0x37, 0x6F,
  0xED, 2, 0x1B, 0x0B,
  0xAE, 1, 0x77,
  0xCD, 1, 0x63,
  0x70, 9, 0x07, 0x07, 0x04, 0x0E, 0x0F, 0x09, 0x07, 0x08, 0x03,
  0xE8, 1, 0x34,
  0x62, 12, 0x18, 0x0D, 0x71, 0xED, 0x70, 0x70, 0x18, 0x0F, 0x71, 0xEF, 0x70, 0x70,
  0x63, 12, 0x18, 0x11, 0x71, 0xF1, 0x70, 0x70, 0x18, 0x13, 0x71, 0xF3, 0x70, 0x70,
  0x64, 7, 0x28, 0x29, 0xF1, 0x01, 0xF1, 0x00, 0x07,
  0x66, 10, 0x3C, 0x00, 0xCD, 0x67, 0x45, 0x45, 0x10, 0x00, 0x00, 0x00,
  0x67, 10, 0x00, 0x3C, 0x00, 0x00, 0x00, 0x01, 0x54, 0x10, 0x32, 0x98,
  0x74, 7, 0x10, 0x85, 0x80, 0x00, 0x00, 0x4E, 0x00,
  0x98, 2, 0x3E, 0x07,
  0x35, 0,
  0x21, 0,
  0x00 // Sentinel end
};

class DisplayEngine {
private:
  bool hwReady;
  bool enabled;
  bool gameMuted;
  bool policySleeping;
  bool sleeping;
  bool forceActiveForTest;
  uint8_t rotation;
  bool mirror;
  uint8_t brightness;
  const TeamData *activeTeam;

  DispMode activeMode;
  DispMode lastRenderedMode;
  unsigned long modeUntilMs;
  unsigned long lastRedrawMs;
  bool dirty;
  uint8_t animPhase;

  String lastSig;
  uint16_t lineBuf[240];

#ifdef PIN_LCD_CS
  SPISettings spiCfg;

  inline void writeCmd(uint8_t cmd) {
    SPI.beginTransaction(spiCfg);
    digitalWrite(PIN_LCD_DC, LOW);
    digitalWrite(PIN_LCD_CS, LOW);
    SPI.transfer(cmd);
    digitalWrite(PIN_LCD_CS, HIGH);
    SPI.endTransaction();
  }

  inline void writeCmdData(uint8_t cmd, const uint8_t *data, uint8_t len) {
    SPI.beginTransaction(spiCfg);
    digitalWrite(PIN_LCD_DC, LOW);
    digitalWrite(PIN_LCD_CS, LOW);
    SPI.transfer(cmd);
    if (len > 0 && data != nullptr) {
      digitalWrite(PIN_LCD_DC, HIGH);
      for (uint8_t i = 0; i < len; i++) SPI.transfer(data[i]);
    }
    digitalWrite(PIN_LCD_CS, HIGH);
    SPI.endTransaction();
  }

  inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b, bool applyDim = true) const {
    if (applyDim && brightness < 255) {
      r = (uint8_t)(((uint16_t)r * brightness) / 255U);
      g = (uint8_t)(((uint16_t)g * brightness) / 255U);
      b = (uint8_t)(((uint16_t)b * brightness) / 255U);
    }
    uint16_t c = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
    return (uint16_t)((c >> 8) | (c << 8)); // Big-endian for SPI byte stream
  }

  void setAddrWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    uint8_t col[4] = { (uint8_t)(x0 >> 8), (uint8_t)(x0 & 0xFF), (uint8_t)(x1 >> 8), (uint8_t)(x1 & 0xFF) };
    uint8_t row[4] = { (uint8_t)(y0 >> 8), (uint8_t)(y0 & 0xFF), (uint8_t)(y1 >> 8), (uint8_t)(y1 & 0xFF) };
    writeCmdData(0x2A, col, 4);
    writeCmdData(0x2B, row, 4);
  }

  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t colorBE) {
    if (!hwReady || w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x >= 240 || y >= 240) return;
    if (x + w > 240) w = 240 - x;
    if (y + h > 240) h = 240 - y;
    if (w <= 0 || h <= 0) return;

    for (int16_t i = 0; i < w; i++) lineBuf[i] = colorBE;

    SPI.beginTransaction(spiCfg);
    uint8_t col[4] = { 0, (uint8_t)x, 0, (uint8_t)(x + w - 1) };
    uint8_t row[4] = { 0, (uint8_t)y, 0, (uint8_t)(y + h - 1) };
    digitalWrite(PIN_LCD_CS, LOW);
    digitalWrite(PIN_LCD_DC, LOW); SPI.transfer(0x2A);
    digitalWrite(PIN_LCD_DC, HIGH); SPI.writeBytes(col, 4);
    digitalWrite(PIN_LCD_DC, LOW); SPI.transfer(0x2B);
    digitalWrite(PIN_LCD_DC, HIGH); SPI.writeBytes(row, 4);
    digitalWrite(PIN_LCD_DC, LOW); SPI.transfer(0x2C);
    digitalWrite(PIN_LCD_DC, HIGH);
    for (int16_t r = 0; r < h; r++) {
      SPI.writeBytes((const uint8_t*)lineBuf, (uint32_t)w * 2);
    }
    digitalWrite(PIN_LCD_CS, HIGH);
    SPI.endTransaction();
  }

  void fillScreen(uint16_t colorBE) {
    fillRect(0, 0, 240, 240, colorBE);
  }

  void fillCircle(int16_t cx, int16_t cy, int16_t r, uint16_t colorBE) {
    int32_t r2 = (int32_t)r * r;
    for (int16_t dy = -r; dy <= r; dy++) {
      int32_t dxMax = (int32_t)sqrtf((float)(r2 - (int32_t)dy * dy));
      fillRect(cx - dxMax, cy + dy, (dxMax * 2) + 1, 1, colorBE);
    }
  }

  void drawRing(int16_t cx, int16_t cy, int16_t rOut, int16_t rIn, uint16_t colorBE) {
    int32_t ro2 = (int32_t)rOut * rOut;
    int32_t ri2 = (int32_t)rIn * rIn;
    for (int16_t dy = -rOut; dy <= rOut; dy++) {
      int32_t dy2 = (int32_t)dy * dy;
      int16_t xOut = (int16_t)sqrtf((float)(ro2 - dy2));
      if (dy2 >= ri2) {
        fillRect(cx - xOut, cy + dy, (xOut * 2) + 1, 1, colorBE);
      } else {
        int16_t xIn = (int16_t)sqrtf((float)(ri2 - dy2));
        int16_t span = xOut - xIn;
        if (span > 0) {
          fillRect(cx - xOut, cy + dy, span, 1, colorBE);
          fillRect(cx + xIn + 1, cy + dy, span, 1, colorBE);
        }
      }
    }
  }

  void drawChar(int16_t x, int16_t y, char c, uint8_t scale, uint16_t fgBE, uint16_t bgBE) {
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c < 0x20 || c > 0x5F) c = '?';
    uint8_t idx = (uint8_t)(c - 0x20);
    for (uint8_t col = 0; col < 5; col++) {
      uint8_t line = pgm_read_byte(&FONT5X7_PROGMEM[idx][col]);
      for (uint8_t row = 0; row < 7; row++) {
        uint16_t colColor = (line & (1 << row)) ? fgBE : bgBE;
        if (colColor != bgBE || fgBE == bgBE) {
          fillRect(x + col * scale, y + row * scale, scale, scale, colColor);
        } else {
          fillRect(x + col * scale, y + row * scale, scale, scale, bgBE);
        }
      }
    }
  }

  void drawTextCentered(int16_t y, const char *txt, uint8_t scale, uint16_t fgBE, uint16_t bgBE) {
    if (!txt) return;
    size_t n = strlen(txt);
    if (n == 0) return;
    int16_t charStep = 6 * scale;
    int16_t totalW = (int16_t)n * charStep - scale;
    int16_t x = (240 - totalW) / 2;
    for (size_t i = 0; i < n; i++) {
      drawChar(x + (int16_t)i * charStep, y, txt[i], scale, fgBE, bgBE);
      if (i + 1 < n) fillRect(x + (int16_t)i * charStep + 5 * scale, y, scale, 7 * scale, bgBE);
    }
  }

  void setRotationHw(uint8_t r, bool mir) {
    static constexpr uint8_t MADCTL_NORM[4] = { 0x08, 0xA8, 0xC8, 0x68 }; // Unmirrored 7-pin GC9A01
    static constexpr uint8_t MADCTL_FLIP[4] = { 0x48, 0x28, 0x88, 0xE8 }; // Alternate mirrored glass
    uint8_t m = mir ? MADCTL_FLIP[r & 0x03] : MADCTL_NORM[r & 0x03];
    writeCmdData(0x36, &m, 1);
  }

  void setSleeping(bool sleep) {
    if (!hwReady || sleeping == sleep) return;
    if (sleep) {
      fillScreen(0);
      writeCmd(0x28); // DISPOFF
      writeCmd(0x10); // SLPIN
      sleeping = true;
    } else {
      writeCmd(0x11); // SLPOUT
      delay(120);
      writeCmd(0x29); // DISPON
      sleeping = false;
      dirty = true;
    }
  }
#endif

  void getLiftedTeamRgb(uint8_t &r, uint8_t &g, uint8_t &b) const {
    uint8_t tr = activeTeam->primaryR, tg = activeTeam->primaryG, tb = activeTeam->primaryB;
    uint8_t pk = max(tr, max(tg, tb));
    if (pk == 0) { r = 230; g = 57; b = 70; return; }
    if (pk >= 230) { r = tr; g = tg; b = tb; return; }
    r = (uint8_t)min(255, ((int)tr * 235) / pk);
    g = (uint8_t)min(255, ((int)tg * 235) / pk);
    b = (uint8_t)min(255, ((int)tb * 235) / pk);
  }

  bool isTestMode(DispMode m) const {
    return m == DISP_TEST_COLORS || m == DISP_TEST_ALIGN || m == DISP_TEST_MOCK || m == DISP_TEST_SLEEP;
  }

  bool isEventMode(DispMode m) const {
    return m == DISP_EVENT_GOAL || m == DISP_EVENT_OPP || m == DISP_EVENT_PP ||
           m == DISP_EVENT_BUZZER || m == DISP_EVENT_WIN;
  }

public:
  DisplayEngine() : hwReady(false),
                    enabled(false),
                    gameMuted(false),
                    policySleeping(false),
                    sleeping(false),
                    forceActiveForTest(false),
                    rotation(0),
                    mirror(false),
                    brightness(220),
                    activeTeam(&NHL_TEAMS[26]),
                    activeMode(DISP_IDLE),
                    lastRenderedMode(DISP_OFF),
                    modeUntilMs(0),
                    lastRedrawMs(0),
                    dirty(true),
                    animPhase(0)
#ifdef PIN_LCD_CS
                    , spiCfg(40000000, MSBFIRST, SPI_MODE0)
#endif
  {}

  void begin(const SystemConfig &cfg) {
    enabled = cfg.hw_display_enabled;
    rotation = cfg.display_rotation & 0x03;
    mirror = cfg.display_mirror;
    brightness = (cfg.display_brightness >= 20) ? cfg.display_brightness : 220;

#ifdef PIN_LCD_CS
    pinMode(PIN_LCD_CS, OUTPUT);
    pinMode(PIN_LCD_DC, OUTPUT);
    pinMode(PIN_LCD_RST, OUTPUT);
    digitalWrite(PIN_LCD_CS, HIGH);
    digitalWrite(PIN_LCD_DC, HIGH);

    SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, -1);

    digitalWrite(PIN_LCD_RST, HIGH);
    delay(5);
    digitalWrite(PIN_LCD_RST, LOW);
    delay(20);
    digitalWrite(PIN_LCD_RST, HIGH);
    delay(150);

    size_t idx = 0;
    while (true) {
      uint8_t cmd = pgm_read_byte(&GC9A01_INIT_CMDS[idx++]);
      if (cmd == 0x00) break;
      uint8_t argc = pgm_read_byte(&GC9A01_INIT_CMDS[idx++]);
      uint8_t args[16];
      for (uint8_t i = 0; i < argc && i < sizeof(args); i++) {
        args[i] = pgm_read_byte(&GC9A01_INIT_CMDS[idx++]);
      }
      writeCmdData(cmd, args, argc);
    }
    writeCmd(0x11); // SLPOUT
    delay(120);
    writeCmd(0x29); // DISPON

    hwReady = true;
    setRotationHw(rotation, mirror);
    sleeping = false;

    if (!enabled) {
      setSleeping(true);
    } else {
      fillScreen(0);
    }
    Serial.println("[Display] GC9A01 240x240 IPS SPI driver initialised.");
#else
    Serial.println("[Display] No GC9A01 pins defined for this board.");
#endif
  }

  void configure(const SystemConfig &cfg) {
    enabled = cfg.hw_display_enabled;
    brightness = (cfg.display_brightness >= 20) ? cfg.display_brightness : 220;
    uint8_t newRot = cfg.display_rotation & 0x03;
    bool newMir = cfg.display_mirror;
    if (newRot != rotation || newMir != mirror) {
      rotation = newRot;
      mirror = newMir;
#ifdef PIN_LCD_CS
      if (hwReady) setRotationHw(rotation, mirror);
#endif
    }
    dirty = true;
    lastSig = "";
  }

  void setTeam(const TeamData *team) {
    if (team != nullptr && team != activeTeam) {
      activeTeam = team;
      dirty = true;
      lastSig = "";
    }
  }

  void setGameMuted(bool muted) {
    if (gameMuted == muted) return;
    gameMuted = muted;
    dirty = true;
    lastSig = "";
  }

  void setPolicySleep(bool sleep) {
    if (policySleeping == sleep) return;
    policySleeping = sleep;
    dirty = true;
    lastSig = "";
  }

  bool isSleeping() const { return sleeping; }

  void showEvent(DispMode mode, uint32_t durationMs = 5000, bool allowForTest = false) {
    activeMode = mode;
    modeUntilMs = (durationMs > 0) ? (millis() + durationMs) : 0;
    forceActiveForTest = allowForTest || isTestMode(mode);
    animPhase = 0;
    dirty = true;
    lastSig = "";
  }

  void clearEvent() {
    forceActiveForTest = false;
    modeUntilMs = 0;
    activeMode = DISP_IDLE;
    dirty = true;
    lastSig = "";
  }

  void update(unsigned long now, const GameStatus &gs, const UpcomingGame &up, bool isApMode) {
#ifdef PIN_LCD_CS
    if (!hwReady) return;

    if (modeUntilMs > 0 && now >= modeUntilMs) {
      clearEvent();
    }

    bool activeByCfg = (enabled && !gameMuted && !policySleeping) || forceActiveForTest;
    if (!activeByCfg || activeMode == DISP_TEST_SLEEP) {
      setSleeping(true);
      lastRenderedMode = activeByCfg ? DISP_TEST_SLEEP : DISP_OFF;
      return;
    }
    if (sleeping) setSleeping(false);

    DispMode eff = activeMode;
    if (!isTestMode(eff) && !isEventMode(eff)) {
      eff = (gs.state == STATE_LIVE) ? DISP_LIVE : DISP_IDLE;
    }

    bool pulsing = isEventMode(eff);
    if (pulsing) {
      if (!dirty && (now - lastRedrawMs < 260)) return;
      animPhase ^= 1;
      lastRedrawMs = now;
    }

    uint8_t tr, tg, tb;
    getLiftedTeamRgb(tr, tg, tb);
    uint16_t bg = 0;
    uint16_t cWhite = rgb565(255, 255, 255);
    uint16_t cMuted = rgb565(139, 148, 158);
    uint16_t cTeam  = rgb565(tr, tg, tb);
    uint16_t cRed   = rgb565(235, 35, 45);
    uint16_t cGold  = rgb565(255, 190, 20);
    uint16_t cGreen = rgb565(45, 210, 90);
    uint16_t cCyan  = rgb565(75, 195, 255);

    if (eff == DISP_TEST_COLORS) {
      if (!dirty && lastRenderedMode == eff) return;
      uint16_t rRaw = rgb565(255, 0, 0, false);
      uint16_t gRaw = rgb565(0, 255, 0, false);
      uint16_t bRaw = rgb565(0, 0, 255, false);
      uint16_t wRaw = rgb565(255, 255, 255, false);
      fillRect(0, 0, 120, 120, rRaw);
      fillRect(120, 0, 120, 120, gRaw);
      fillRect(0, 120, 120, 120, bRaw);
      fillRect(120, 120, 120, 120, wRaw);
      fillCircle(120, 120, 66, 0);
      drawTextCentered(98, "GC9A01 OK", 2, rgb565(255, 255, 255, false), 0);
      drawTextCentered(126, "R G B W", 2, rgb565(120, 210, 255, false), 0);
      dirty = false;
      lastRenderedMode = eff;
      return;
    }

    if (eff == DISP_TEST_ALIGN) {
      if (!dirty && lastRenderedMode == eff) return;
      fillScreen(bg);
      drawRing(120, 120, 119, 112, cTeam);
      drawRing(120, 120, 78, 75, rgb565(48, 54, 61));
      fillRect(119, 16, 2, 208, rgb565(55, 65, 81));
      fillRect(16, 119, 208, 2, rgb565(55, 65, 81));
      fillRect(108, 12, 24, 16, cRed);
      drawTextCentered(36, "^ TOP ^", 2, cRed, bg);
      char rotBuf[20];
      snprintf(rotBuf, sizeof(rotBuf), "ROT %u (%u DEG)", rotation, (unsigned int)rotation * 90U);
      drawTextCentered(110, rotBuf, 2, cWhite, bg);
      drawTextCentered(142, activeTeam->abbrev, 3, cGold, bg);
      dirty = false;
      lastRenderedMode = eff;
      return;
    }

    if (eff == DISP_TEST_MOCK) {
      if (!dirty && lastRenderedMode == eff) return;
      fillScreen(bg);
      drawRing(120, 120, 119, 111, cTeam);
      drawTextCentered(44, "BENCH TEST", 2, cCyan, bg);
      char scBuf[20];
      snprintf(scBuf, sizeof(scBuf), "%s 4-2 MTL", activeTeam->abbrev);
      drawTextCentered(92, scBuf, 3, cWhite, bg);
      drawTextCentered(142, "P3 02:14", 3, cGold, bg);
      drawTextCentered(184, "LIVE SYNC OK", 1, cGreen, bg);
      dirty = false;
      lastRenderedMode = eff;
      return;
    }

    if (pulsing) {
      bool on = (animPhase == 0);
      if (lastRenderedMode != eff) {
        fillScreen(bg);
      }
      uint16_t ringC = cTeam;
      const char *title = "GOAL!";
      const char *sub = activeTeam->abbrev;
      if (eff == DISP_EVENT_GOAL) {
        ringC = on ? cRed : cTeam;
        title = "GOAL!";
      } else if (eff == DISP_EVENT_OPP) {
        ringC = on ? rgb565(255, 130, 0) : rgb565(80, 30, 0);
        title = "OPP";
        sub = "GOAL";
      } else if (eff == DISP_EVENT_PP) {
        ringC = on ? cGold : cTeam;
        title = "POWER";
        sub = "PLAY";
      } else if (eff == DISP_EVENT_BUZZER) {
        ringC = on ? cRed : cWhite;
        title = "PERIOD";
        sub = "BUZZER";
      } else if (eff == DISP_EVENT_WIN) {
        ringC = on ? cGold : cGreen;
        title = "WIN!";
      }
      drawRing(120, 120, 119, 106, ringC);
      drawTextCentered(76, title, 4, on ? cWhite : ringC, bg);
      drawTextCentered(132, sub, 4, on ? ringC : cWhite, bg);
      dirty = false;
      lastRenderedMode = eff;
      return;
    }

    if (eff == DISP_LIVE) {
      String sig = String(gs.awayAbbrev) + ":" + String(gs.awayScore) + "-" + String(gs.homeScore) + ":" +
                   String(gs.homeAbbrev) + "|P" + String(gs.period) + "|" + gs.timeRemaining + "|" +
                   String(gs.clockRunning ? 1 : 0) + "|" + String(gs.inIntermission ? 1 : 0) + "|" +
                   String(gs.ppSide) + ":" + String(gs.ppManAdv) + "|" + activeTeam->abbrev;
      if (!dirty && lastRenderedMode == eff && sig == lastSig) return;
      lastSig = sig;
      if (lastRenderedMode != eff || dirty) {
        fillScreen(bg);
        drawRing(120, 120, 119, 111, cTeam);
      } else {
        fillRect(38, 54, 164, 132, bg);
      }
      char matchBuf[24];
      snprintf(matchBuf, sizeof(matchBuf), "%s %d - %d %s",
               gs.awayAbbrev.length() ? gs.awayAbbrev.c_str() : "AWY",
               gs.awayScore, gs.homeScore,
               gs.homeAbbrev.length() ? gs.homeAbbrev.c_str() : "HME");
      if (gs.ppSide == 1 || gs.ppSide == 2) {
        const char *ppTm = (gs.ppSide == 1)
          ? (gs.awayAbbrev.length() ? gs.awayAbbrev.c_str() : "AWY")
          : (gs.homeAbbrev.length() ? gs.homeAbbrev.c_str() : "HME");
        char hdrBuf[24];
        if (gs.ppManAdv >= 2) {
          snprintf(hdrBuf, sizeof(hdrBuf), "%s 2-MAN PP", ppTm);
          drawTextCentered(58, hdrBuf, 2, rgb565(255, 145, 20), bg);
        } else {
          snprintf(hdrBuf, sizeof(hdrBuf), "%s POWERPLAY", ppTm);
          drawTextCentered(58, hdrBuf, 2, cGold, bg);
        }
      } else {
        drawTextCentered(58, "LIVE GAME", 2, cRed, bg);
      }
      drawTextCentered(96, matchBuf, 2, cWhite, bg);
      char clkBuf[24];
      if (gs.inIntermission) {
        if (gs.secondsRemaining > 0) snprintf(clkBuf, sizeof(clkBuf), "INT %s", gs.timeRemaining.c_str());
        else snprintf(clkBuf, sizeof(clkBuf), "P%d INT", gs.period);
        drawTextCentered(138, clkBuf, gs.secondsRemaining > 0 ? 2 : 3, cCyan, bg);
      } else {
        snprintf(clkBuf, sizeof(clkBuf), "P%d %s", gs.period, gs.timeRemaining.c_str());
        drawTextCentered(136, clkBuf, 3, cCyan, bg);
      }
      drawTextCentered(174, gs.inIntermission ? "INTERMISSION" : (gs.clockRunning ? "PLAY LIVE" : "CLOCK STOPPED"),
                       1, (!gs.inIntermission && gs.clockRunning) ? cGreen : cMuted, bg);
      dirty = false;
      lastRenderedMode = eff;
      return;
    }

    // DISP_IDLE
    String ipTxt = isApMode ? "192.168.4.1" : (WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : "CONNECTING");
    String upTxt = up.valid ? (String(up.isHome ? "VS " : "@ ") + up.opponent) : "NO GAME";
    String sig = String(activeTeam->abbrev) + "|" + ipTxt + "|" + upTxt + "|" + String(isApMode ? 1 : 0);
    if (!dirty && lastRenderedMode == eff && sig == lastSig) return;
    lastSig = sig;

    fillScreen(bg);
    drawRing(120, 120, 119, 111, isApMode ? cGold : cTeam);
    drawTextCentered(46, isApMode ? "SETUP AP" : "NHL GOAL", 2, isApMode ? cGold : cMuted, bg);
    drawTextCentered(86, activeTeam->abbrev, 5, cWhite, bg);
    drawTextCentered(144, upTxt.c_str(), 2, cCyan, bg);
    drawTextCentered(180, ipTxt.c_str(), 1, cMuted, bg);
    dirty = false;
    lastRenderedMode = eff;
#endif
  }
};
