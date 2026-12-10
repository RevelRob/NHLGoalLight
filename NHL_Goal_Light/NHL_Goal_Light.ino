#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <esp_system.h>

#include "Config.h"
#include "Teams.h"
#include "EventLog.h"
#include "LedEngine.h"
#include "AudioEngine.h"
#include "DisplayEngine.h"
#include "NhlClient.h"
#include "ImprovSerial.h"
#include "WebPortal.h"
#include "AppIcon.h"

// =====================================================
// GLOBAL OBJECTS
// =====================================================
Preferences prefs;
WebServer server(80);
DNSServer dnsServer;
EventLogManager eventLog;

LedEngine leds;
AudioEngine audio;
DisplayEngine display;
NhlClient nhl;
ImprovSerial improv;
SystemConfig config;
unsigned long lastScanStartMs = 0;

uint32_t cachedSketchBytes = 0;
uint32_t cachedOtaSlotBytes = 0;
void ensureFlashMetrics() {
  if (cachedOtaSlotBytes == 0) {
    cachedSketchBytes = ESP.getSketchSize();
    cachedOtaSlotBytes = ESP.getFreeSketchSpace(); // Returns next OTA partition size (1310720 on default, 1966080 on min_spiffs)
  }
}
const char* getPartitionSchemeName() {
  ensureFlashMetrics();
  return (cachedOtaSlotBytes >= 1800000UL) ? "min_spiffs" : "default";
}
const char* resetReasonName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:  return "POWERON";
    case ESP_RST_SW:       return "SW";
    case ESP_RST_PANIC:    return "PANIC";
    case ESP_RST_INT_WDT:  return "INT_WDT";
    case ESP_RST_TASK_WDT: return "TASK_WDT";
    case ESP_RST_WDT:      return "WDT";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    default:               return "OTHER";
  }
}

const byte DNS_PORT = 53;
bool isApMode = false;

// Button state tracking
bool buttonWasDown = false;
unsigned long buttonDownTime = 0;
unsigned long lastReleaseTime = 0;
unsigned long buttonLockoutUntil = 0;
int pressCount = 0;
unsigned long scheduledRestartTime = 0;

// TV Broadcast Delay Celebration Queue
unsigned long pendingGoalCelebrationTime = 0;
unsigned long pendingOpponentGoalTime = 0;
unsigned long pendingPowerPlayTime = 0;
unsigned long pendingPeriodActionTime = 0;
bool pendingIntermissionScheduled = false;
unsigned long pendingIntermissionTime = 0;
bool pendingIntermissionTarget = false;
unsigned long lastDelayCalibratedMillis = 0;

// Granular Per-Game Mute State (auto-clears on next game)
static constexpr uint8_t MUTE_AUDIO   = 0x01;
static constexpr uint8_t MUTE_LIGHTS  = 0x02;
static constexpr uint8_t MUTE_DISPLAY = 0x04;
int mutedGameId = 0;
uint8_t gameMuteMask = 0;

inline bool isGameAudioMuted()   { return (gameMuteMask & MUTE_AUDIO) != 0; }
inline bool isGameLightsMuted()  { return (gameMuteMask & MUTE_LIGHTS) != 0; }
inline bool isGameDisplayMuted() { return (gameMuteMask & MUTE_DISPLAY) != 0; }

char cheerTeam[8] = "";
bool gameArmed = true;
int lastNtfyGameId = 0;
bool autoDisarmedThisFinal = false;
volatile bool ntfyTestRequested = false;
volatile bool ntfyPreGameRequested = false;
char ntfyMatchupBuf[32] = "";
File hornUploadFile;
uint32_t hornUploadBytes = 0;
bool hornUploadErr = false;
uint8_t hornUploadSlot = 0;
bool goalSoundExplicitlySet = false;

const char* getActiveTeamAbbrev() {
  return (cheerTeam[0] != '\0') ? cheerTeam : config.primary_team;
}
inline bool isDeviceDisarmed() {
  return config.ask_before_game && !gameArmed;
}
void syncMuteAndStandbyOutputs() {
  bool standby = isDeviceDisarmed();
  leds.setGameMuted(isGameLightsMuted() || standby);
  display.setGameMuted(isGameDisplayMuted() || standby);
  if (isGameAudioMuted() || standby) audio.stop();
}

void checkGameMuteAutoClear(const GameStatus &gs) {
  if (gameMuteMask != 0 && mutedGameId != 0 && gs.gameId != 0 && gs.gameId != mutedGameId) {
    gameMuteMask = 0;
    mutedGameId = 0;
    leds.setGameMuted(false);
    display.setGameMuted(false);
    eventLog.log("[MUTE] New game %d detected — auto-cleared game mute", gs.gameId);
  }
}

String buildGameMuteJson() {
  String s = "{";
  s += "\"active\":" + String(gameMuteMask != 0 ? "true" : "false") + ",";
  s += "\"gameId\":" + String(mutedGameId) + ",";
  s += "\"audio\":" + String(isGameAudioMuted() ? "true" : "false") + ",";
  s += "\"lights\":" + String(isGameLightsMuted() ? "true" : "false") + ",";
  s += "\"display\":" + String(isGameDisplayMuted() ? "true" : "false");
  s += "}";
  return s;
}

// =====================================================
// FORWARD DECLARATIONS
// =====================================================
void loadConfiguration();
void saveConfiguration();
void setupNetwork();
void setupWebServer();
void handleButton(unsigned long now);
void triggerGoalCelebration();
void triggerOpponentGoal();
void triggerPowerPlay();
void triggerGameWin();
void triggerPeriodAction();
void parseStripMappingJson(const String &body, SystemConfig &cfg);
void parseAnimSpeedJson(const String &body, SystemConfig &cfg);
void parseWledDevicesJson(const String &body, SystemConfig &cfg);
void parseSoundNamesJson(const String &body, SystemConfig &cfg);
void applyTimezoneConfig();
bool evaluateDisplayPolicySleep(const GameStatus &gs);

// =====================================================
// SAFE STRING & JSON HELPERS
// =====================================================
void safeStrCopy(char *dst, const char *src, size_t dstSize) {
  if (!dst || dstSize == 0) return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  strncpy(dst, src, dstSize - 1);
  dst[dstSize - 1] = '\0';
}

String jsonEscape(const String &s) {
  String out;
  out.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '\\') out += "\\\\";
    else if (c == '"') out += "\\\"";
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if (c == '\t') out += "\\t";
    else if ((uint8_t)c >= 0x20) out += c;
  }
  return out;
}

int jsonFindKey(const String &body, const char *key) {
  String pat = String("\"") + key + "\"";
  int search = 0;
  while (search < (int)body.length()) {
    int p = body.indexOf(pat, search);
    if (p < 0) return -1;
    // Ensure not inside an escaped string by checking colon right after optional whitespace
    int after = p + pat.length();
    while (after < (int)body.length() && (body[after] == ' ' || body[after] == '\t')) after++;
    if (after < (int)body.length() && body[after] == ':') {
      after++;
      while (after < (int)body.length() && (body[after] == ' ' || body[after] == '\t')) after++;
      return after;
    }
    search = p + pat.length();
  }
  return -1;
}

bool jsonExtractString(const String &body, const char *key, String &out) {
  int valPos = jsonFindKey(body, key);
  if (valPos < 0 || valPos >= (int)body.length() || body[valPos] != '"') return false;
  out = "";
  for (int i = valPos + 1; i < (int)body.length(); i++) {
    char c = body[i];
    if (c == '\\' && i + 1 < (int)body.length()) {
      char n = body[i + 1];
      if (n == '"' || n == '\\' || n == '/') out += n;
      else if (n == 'n') out += '\n';
      else if (n == 'r') out += '\r';
      else if (n == 't') out += '\t';
      else out += n;
      i++;
    } else if (c == '"') {
      return true;
    } else {
      out += c;
    }
  }
  return false;
}

bool jsonExtractInt(const String &body, const char *key, long &out) {
  int valPos = jsonFindKey(body, key);
  if (valPos < 0 || valPos >= (int)body.length()) return false;
  bool neg = false;
  if (body[valPos] == '-') {
    neg = true;
    valPos++;
  }
  if (valPos >= (int)body.length() || !isDigit(body[valPos])) return false;
  long val = 0;
  while (valPos < (int)body.length() && isDigit(body[valPos])) {
    val = val * 10 + (body[valPos] - '0');
    valPos++;
  }
  out = neg ? -val : val;
  return true;
}

bool jsonExtractBool(const String &body, const char *key, bool &out) {
  int valPos = jsonFindKey(body, key);
  if (valPos < 0 || valPos >= (int)body.length()) return false;
  if (body.startsWith("true", valPos)) {
    out = true;
    return true;
  }
  if (body.startsWith("false", valPos)) {
    out = false;
    return true;
  }
  return false;
}

void generateHostname(const char* name, char* out, size_t maxLen) {
  if (name == nullptr || strlen(name) == 0) {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    snprintf(out, maxLen, "%s-%02x%02x", MDNS_HOSTNAME, mac[4], mac[5]);
    return;
  }

  const char* suffix = nullptr;
  if (strncasecmp(name, "NHL Goal Light", 14) == 0) {
    const char* p = name + 14;
    while (*p == ' ' || *p == '-' || *p == '_') p++;
    if (*p != '\0') {
      suffix = p;
    } else {
      uint8_t mac[6];
      WiFi.macAddress(mac);
      snprintf(out, maxLen, "%s-%02x%02x", MDNS_HOSTNAME, mac[4], mac[5]);
      return;
    }
  } else if (strncasecmp(name, "Goal Light", 10) == 0) {
    const char* p = name + 10;
    while (*p == ' ' || *p == '-' || *p == '_') p++;
    if (*p != '\0') {
      suffix = p;
    } else {
      uint8_t mac[6];
      WiFi.macAddress(mac);
      snprintf(out, maxLen, "%s-%02x%02x", MDNS_HOSTNAME, mac[4], mac[5]);
      return;
    }
  }

  if (suffix != nullptr) {
    size_t j = 0;
    const char* prefix = MDNS_HOSTNAME;
    while (prefix[j] != '\0' && j < maxLen - 1) {
      out[j] = prefix[j];
      j++;
    }
    if (j < maxLen - 1) out[j++] = '-';

    for (size_t i = 0; suffix[i] != '\0' && j < maxLen - 1; i++) {
      char c = suffix[i];
      if (isalnum(c)) {
        out[j++] = tolower(c);
      } else if (c == ' ' || c == '_' || c == '-') {
        if (j > 0 && out[j - 1] != '-') {
          out[j++] = '-';
        }
      }
    }
    if (j > 0 && out[j - 1] == '-') j--;
    out[j] = '\0';
    return;
  }

  size_t j = 0;
  for (size_t i = 0; name[i] != '\0' && j < maxLen - 1; i++) {
    char c = name[i];
    if (isalnum(c)) {
      out[j++] = tolower(c);
    } else if (c == ' ' || c == '_' || c == '-') {
      if (j > 0 && out[j - 1] != '-') {
        out[j++] = '-';
      }
    }
  }
  if (j > 0 && out[j - 1] == '-') j--;
  out[j] = '\0';
  if (strlen(out) == 0) {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    snprintf(out, maxLen, "%s-%02x%02x", MDNS_HOSTNAME, mac[4], mac[5]);
  }
}

// =====================================================
// CLOUD OTA PROGRESS STATE
// =====================================================
struct CloudOtaProgress {
  volatile bool inProgress = false;
  volatile int percent = 0;
  volatile size_t bytesWritten = 0;
  volatile size_t totalBytes = 0;
  volatile bool success = false;
  volatile bool failed = false;
  char message[96] = {0};
};
CloudOtaProgress otaProgress;
portMUX_TYPE otaMux = portMUX_INITIALIZER_UNLOCKED;
String cloudOtaTargetUrl = "";

void setOtaMessage(const char* msg) {
  portENTER_CRITICAL(&otaMux);
  safeStrCopy(otaProgress.message, msg, sizeof(otaProgress.message));
  portEXIT_CRITICAL(&otaMux);
}

// =====================================================
// BACKGROUND GITHUB RELEASE CHECKER (STABLE & BETA)
// =====================================================
struct OtaCheckState {
  bool checking = false;
  bool checkedOnce = false;
  bool updateAvailable = false;
  bool stableRollbackAvailable = false;
  bool isPrerelease = false;
  char latestTag[32] = {0};
  char assetUrl[200] = {0};
  char htmlUrl[160] = {0};
  char lastError[64] = {0};
  unsigned long lastCheckEpoch = 0;
  unsigned long lastCheckMs = 0;
};
OtaCheckState otaCheckState;
portMUX_TYPE otaCheckMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool otaCheckRequested = false;
volatile bool otaCheckInProgress = false;

int compareSemVer(const char* a, const char* b) {
  if (!a) a = "";
  if (!b) b = "";
  if (*a == 'v' || *a == 'V') a++;
  if (*b == 'v' || *b == 'V') b++;

  int pa[4] = {0, 0, 0, 0};
  int pb[4] = {0, 0, 0, 0};

  const char* p = a;
  for (int i = 0; i < 4 && *p && *p != '-'; i++) {
    while (*p == '.') p++;
    if (!isDigit(*p)) break;
    while (isDigit(*p)) {
      pa[i] = pa[i] * 10 + (*p - '0');
      p++;
    }
    if (*p == '.') p++;
  }
  p = b;
  for (int i = 0; i < 4 && *p && *p != '-'; i++) {
    while (*p == '.') p++;
    if (!isDigit(*p)) break;
    while (isDigit(*p)) {
      pb[i] = pb[i] * 10 + (*p - '0');
      p++;
    }
    if (*p == '.') p++;
  }

  for (int i = 0; i < 4; i++) {
    if (pa[i] != pb[i]) return (pa[i] > pb[i]) ? 1 : -1;
  }

  // Stable (no '-') beats Pre-release (has '-') when numeric versions are equal
  const char* preA = strchr(a, '-');
  const char* preB = strchr(b, '-');
  if (!preA && preB) return 1;
  if (preA && !preB) return -1;
  if (preA && preB) {
    int cmp = strcmp(preA + 1, preB + 1);
    return (cmp > 0) ? 1 : ((cmp < 0) ? -1 : 0);
  }
  return 0;
}

String findBestFirmwareAssetUrl(const String &relChunk, const String &tag) {
  String fallbackUrl = "";
  int searchPos = 0;
  int assetsMarker = relChunk.indexOf("\"assets\":");
  if (assetsMarker >= 0) searchPos = assetsMarker;

  while (true) {
    int namePos = relChunk.indexOf("\"name\":\"", searchPos);
    if (namePos < 0) break;
    int nameStart = namePos + 8;
    int nameEnd = relChunk.indexOf("\"", nameStart);
    if (nameEnd < 0) break;
    String assetName = relChunk.substring(nameStart, nameEnd);

    int dlPos = relChunk.indexOf("\"browser_download_url\":\"", nameEnd);
    if (dlPos < 0) break;
    int dlStart = dlPos + 24;
    int dlEnd = relChunk.indexOf("\"", dlStart);
    if (dlEnd < 0) break;
    String dlUrl = relChunk.substring(dlStart, dlEnd);

    if (assetName == "firmware.bin") {
      return dlUrl;
    }
    if (assetName.endsWith(".bin") &&
        assetName.indexOf("merged") < 0 &&
        assetName.indexOf("bootloader") < 0 &&
        assetName.indexOf("partitions") < 0 &&
        fallbackUrl.length() == 0) {
      fallbackUrl = dlUrl;
    }
    searchPos = dlEnd;
  }

  if (fallbackUrl.length() > 0) return fallbackUrl;
  return "https://github.com/" GITHUB_REPO "/releases/download/" + tag + "/firmware.bin";
}

void runGithubUpdateCheck(bool includeBeta) {
  portENTER_CRITICAL(&otaCheckMux);
  otaCheckState.checking = true;
  otaCheckState.lastError[0] = '\0';
  portEXIT_CRITICAL(&otaCheckMux);

  otaCheckInProgress = true;
  vTaskDelay(pdMS_TO_TICKS(150));

  String url = includeBeta
    ? ("https://api.github.com/repos/" GITHUB_REPO "/releases?per_page=8")
    : ("https://api.github.com/repos/" GITHUB_REPO "/releases/latest");

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(10000);

  String bestTag = "";
  String bestUrl = "";
  bool bestPre = false;
  String errStr = "";

  if (http.begin(client, url)) {
    http.setUserAgent("NHL-GoalLight/" FIRMWARE_VERSION);
    int code = http.GET();
    if (code == HTTP_CODE_OK) {
      String payload = http.getString();
      int pos = 0;
      while (true) {
        int start = payload.indexOf("\"assets_url\":\"", pos);
        if (start < 0) start = (pos == 0) ? 0 : -1;
        if (start < 0) break;
        int next = payload.indexOf("\"assets_url\":\"", start + 14);
        String chunk = (next > 0) ? payload.substring(start, next) : payload.substring(start);

        String tag = "";
        int tPos = chunk.indexOf("\"tag_name\":\"");
        if (tPos >= 0) {
          int tEnd = chunk.indexOf("\"", tPos + 12);
          if (tEnd > tPos) tag = chunk.substring(tPos + 12, tEnd);
        }
        bool isPre = (chunk.indexOf("\"prerelease\":true") >= 0) ||
                     (tag.indexOf("beta") >= 0) || (tag.indexOf("rc") >= 0);

        if (tag.length() > 0 && (includeBeta || !isPre)) {
          if (bestTag.length() == 0 || compareSemVer(tag.c_str(), bestTag.c_str()) > 0) {
            bestTag = tag;
            bestPre = isPre;
            bestUrl = findBestFirmwareAssetUrl(chunk, tag);
          }
        }
        if (next < 0) break;
        pos = next;
      }
      if (bestTag.length() == 0) {
        errStr = "No matching release found";
      }
    } else {
      errStr = "GitHub HTTP " + String(code);
    }
    http.end();
  } else {
    errStr = "HTTP begin failed";
  }

  otaCheckInProgress = false;

  time_t nowEp = time(nullptr);
  bool curIsPre = (strchr(FIRMWARE_VERSION, '-') != nullptr);
  bool avail = (bestTag.length() > 0 && compareSemVer(bestTag.c_str(), FIRMWARE_VERSION) > 0);
  bool rollback = (!includeBeta && curIsPre && bestTag.length() > 0 && !bestPre && !avail);
  String relHtml = bestTag.length() > 0
    ? ("https://github.com/" GITHUB_REPO "/releases/tag/" + bestTag)
    : ("https://github.com/" GITHUB_REPO "/releases");

  portENTER_CRITICAL(&otaCheckMux);
  otaCheckState.checking = false;
  otaCheckState.checkedOnce = (errStr.length() == 0);
  otaCheckState.updateAvailable = avail;
  otaCheckState.stableRollbackAvailable = rollback;
  otaCheckState.isPrerelease = bestPre;
  safeStrCopy(otaCheckState.latestTag, bestTag.c_str(), sizeof(otaCheckState.latestTag));
  safeStrCopy(otaCheckState.assetUrl, bestUrl.c_str(), sizeof(otaCheckState.assetUrl));
  safeStrCopy(otaCheckState.htmlUrl, relHtml.c_str(), sizeof(otaCheckState.htmlUrl));
  safeStrCopy(otaCheckState.lastError, errStr.c_str(), sizeof(otaCheckState.lastError));
  otaCheckState.lastCheckMs = millis();
  otaCheckState.lastCheckEpoch = (nowEp > 1700000000) ? (unsigned long)nowEp : 0;
  portEXIT_CRITICAL(&otaCheckMux);

  if (errStr.length() > 0) {
    eventLog.log("[OTA] Update check failed: %s", errStr.c_str());
  } else if (avail) {
    eventLog.log("[OTA] Update available: %s (cur %s)", bestTag.c_str(), FIRMWARE_VERSION);
  } else if (rollback) {
    eventLog.log("[OTA] Stable %s available to switch from %s", bestTag.c_str(), FIRMWARE_VERSION);
  } else {
    eventLog.log("[OTA] Up to date (%s, latest %s)", FIRMWARE_VERSION, bestTag.c_str());
  }
}

bool sendNtfyNotification(const char *title, const char *body, bool includeActions) {
  if (WiFi.status() != WL_CONNECTED || config.ntfy_topic[0] == '\0') return false;
  String topic = String(config.ntfy_topic);
  topic.trim();
  while (topic.startsWith("/")) topic.remove(0, 1);
  if (topic.length() == 0) return false;

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  String url = "https://ntfy.sh/" + topic;
  if (!http.begin(client, url)) return false;

  http.setUserAgent("NHL-GoalLight/" FIRMWARE_VERSION);
  http.addHeader("Title", title);
  http.addHeader("Tags", "hockey,rotating_light");
  if (includeActions) {
    String devIp = WiFi.localIP().toString();
    String act = "http, Turn On, http://" + devIp + "/api/arm?on=1, method=POST, clear=true; "
                 "http, Skip, http://" + devIp + "/api/arm?on=0, method=POST, clear=true; "
                 "view, Open Portal, http://" + devIp + "/";
    http.addHeader("Actions", act);
  }
  int code = http.POST(String(body));
  http.end();
  return (code >= 200 && code < 300);
}

void otaCheckWorkerTask(void *pv) {
  vTaskDelay(pdMS_TO_TICKS(15000)); // Let Wi-Fi, NTP, and initial NHL poll settle first
  unsigned long lastPeriodicMs = 0;
  const unsigned long PERIODIC_INTERVAL_MS = 21600000UL; // Every 6 hours

  while (true) {
    unsigned long now = millis();
    bool canNet = !isApMode && WiFi.status() == WL_CONNECTED &&
                  !otaProgress.inProgress && !leds.isCelebrating();

    if (canNet && ntfyTestRequested) {
      ntfyTestRequested = false;
      String msg = String("NHL Goal Light notifications are active (Team: ") + getActiveTeamAbbrev() + ").";
      bool ok = sendNtfyNotification("NHL Goal Light Test", msg.c_str(), config.ask_before_game);
      eventLog.log("[NTFY] Test push %s (topic=%s)", ok ? "sent" : "failed", config.ntfy_topic);
    }

    if (canNet && ntfyPreGameRequested) {
      ntfyPreGameRequested = false;
      char mCopy[32];
      safeStrCopy(mCopy, ntfyMatchupBuf, sizeof(mCopy));
      String body = String(mCopy[0] ? mCopy : getActiveTeamAbbrev()) + " is about to drop the puck. Watching tonight?";
      bool ok = sendNtfyNotification("Watching Tonight?", body.c_str(), true);
      eventLog.log("[NTFY] Pre-game push %s (%s)", ok ? "sent" : "failed", mCopy);
    }

    bool due = canNet && (otaCheckRequested || lastPeriodicMs == 0 || (now - lastPeriodicMs >= PERIODIC_INTERVAL_MS));

    if (due) {
      otaCheckRequested = false;
      lastPeriodicMs = now;
      runGithubUpdateCheck(config.ota_beta_channel);
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// =====================================================
// SETUP
// =====================================================
void setup() {
  Serial.begin(115200);
  delay(100);

  Serial.println("\n=================================");
  Serial.println("🚨 NHL Goal Light Initialising");
  Serial.printf("📦 Firmware Version: %s\n", FIRMWARE_VERSION);
  Serial.println("=================================");

#ifdef PIN_STATUS_LED
  pinMode(PIN_STATUS_LED, OUTPUT);
  digitalWrite(PIN_STATUS_LED, LOW); // Turn on built-in blue LED (active LOW)
#endif

  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(0, INPUT_PULLUP); // On-board BOOT button on ESP32-S3 Super Mini

  // Load persistent configuration from NVS
  loadConfiguration();
  if (config.ntfy_topic[0] == '\0') {
    uint64_t mac = ESP.getEfuseMac();
    uint32_t macLow = (uint32_t)((mac >> 24) & 0xFFFFFFULL);
    snprintf(config.ntfy_topic, sizeof(config.ntfy_topic), "nhlgl-%06lx", (unsigned long)macLow);
  }
  if (config.ask_before_game) {
    gameArmed = false;
  }

  // Initialise LED & Display Engines
  const TeamData* team = findTeam(getActiveTeamAbbrev());
  leds.begin();
  leds.configure(config);
  leds.setTeam(team);
  display.begin(config);
  display.setTeam(team);
  syncMuteAndStandbyOutputs();

  // Initialise Audio (Core 0 FreeRTOS worker)
  audio.begin();
  audio.setVolumeIndex(config.volume_index);
  if (audio.didMigrateLegacyHorn() && !goalSoundExplicitlySet) {
    config.goal_sound_id = 10;
    prefs.begin("goallight", false);
    prefs.putUChar("g_snd", config.goal_sound_id);
    prefs.end();
  }

  // Initialise NHL API Client
  nhl.setTeam(getActiveTeamAbbrev());
  nhl.setBroadcastDelay(config.broadcast_delay_sec);
  nhl.setPostGameDelayMin(config.post_game_delay_min);

  // Network Setup
  setupNetwork();

  // Web Server Routes
  setupWebServer();

  // Start non-blocking Core 0 NHL polling & periodic GitHub OTA check tasks
  nhl.setPaused(isApMode);
  nhl.startBackgroundTask();
  xTaskCreatePinnedToCore(otaCheckWorkerTask, "otaCheckTask", 12288, NULL, 1, NULL, 0);

  ensureFlashMetrics();
  const char *rstName = resetReasonName(esp_reset_reason());
  Serial.printf("[Flash] Sketch %lu KB / OTA slot %lu KB (%s)\n",
                (unsigned long)(cachedSketchBytes / 1024UL),
                (unsigned long)(cachedOtaSlotBytes / 1024UL),
                getPartitionSchemeName());
  eventLog.log("[Flash] Sketch %u KB / OTA slot %u KB (%s)",
               (unsigned int)(cachedSketchBytes / 1024UL),
               (unsigned int)(cachedOtaSlotBytes / 1024UL),
               getPartitionSchemeName());

  eventLog.log("[BOOT] Ready v%s | Reset %s | Team %s | Delay %us",
               FIRMWARE_VERSION, rstName, config.primary_team, config.broadcast_delay_sec);
}

bool improvIsConnected(String &outUrl) {
  if (!isApMode && WiFi.status() == WL_CONNECTED) {
    outUrl = "http://" + WiFi.localIP().toString();
    return true;
  }
  return false;
}

bool improvProvision(const String &ssid, const String &pass, String &outUrl) {
  String s = ssid;
  s.trim();
  if (s.length() == 0) return false;
  safeStrCopy(config.wifi_ssid, s.c_str(), sizeof(config.wifi_ssid));
  safeStrCopy(config.wifi_pass, pass.c_str(), sizeof(config.wifi_pass));
  saveConfiguration();

  char hostSlug[33];
  generateHostname(config.device_name, hostSlug, sizeof(hostSlug));

  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_11dBm);
  WiFi.setHostname(hostSlug);
  WiFi.begin(config.wifi_ssid, config.wifi_pass);

  unsigned long startAttempt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 15000UL) {
    leds.update();
    delay(100);
  }

  if (WiFi.status() == WL_CONNECTED) {
    isApMode = false;
    applyTimezoneConfig();
    if (MDNS.begin(hostSlug)) {
      MDNS.setInstanceName(config.device_name);
      MDNS.addService("http", "tcp", 80);
    }
    nhl.setPaused(false);
    nhl.requestImmediatePoll();
    leds.returnToIdle();
#ifdef PIN_STATUS_LED
    digitalWrite(PIN_STATUS_LED, HIGH);
#endif
    outUrl = "http://" + WiFi.localIP().toString();
    eventLog.log("[IMPROV] Connected '%s' | IP %s | http://%s.local",
                 config.wifi_ssid, WiFi.localIP().toString().c_str(), hostSlug);
    return true;
  }

  isApMode = true;
  setupNetwork();
  return false;
}

// =====================================================
// MAIN LOOP (Non-blocking Core 1)
// =====================================================
void loop() {
  unsigned long now = millis();

  // 0. Process Improv Wi-Fi Serial provisioning packets
  improv.handleSerial(config.device_name, improvIsConnected, improvProvision);

  // Check for scheduled restart
  if (scheduledRestartTime > 0 && now >= scheduledRestartTime) {
    Serial.println("[System] Executing scheduled reboot...");
    scheduledRestartTime = 0;
    delay(100);
    ESP.restart();
  }

  // 1. Process physical button (supports external pin 9 and on-board pin 0)
  handleButton(now);

  // 2. Process DNS server if in AP mode (captive portal)
  if (isApMode || WiFi.getMode() == WIFI_MODE_AP || WiFi.getMode() == WIFI_MODE_APSTA) {
    dnsServer.processNextRequest();
  }

  // 3. Process Web Server requests & interleave LED frames for WLED-smooth 71 FPS
  leds.update();
  server.handleClient();
  leds.update();

  // 5. Update NHL Game Clock ticker & GC9A01 Display (plus sleep policy check)
  nhl.tick();
  static unsigned long lastDispTickMs = 0;
  static unsigned long lastPolicyEvalMs = 0;
  if (!otaProgress.inProgress && (now - lastDispTickMs >= 250UL)) {
    lastDispTickMs = now;
    GameStatus dGs;
    UpcomingGame dUp;
    nhl.getTvDelayedStatus(dGs, config.broadcast_delay_sec);
    nhl.getUpcomingCopy(dUp);
    if (now - lastPolicyEvalMs >= 1000UL || lastPolicyEvalMs == 0) {
      lastPolicyEvalMs = now;
      display.setPolicySleep(evaluateDisplayPolicySleep(dGs));
    }
    display.update(now, dGs, dUp, isApMode);
  }

  // Periodic Serial heartbeat
  static unsigned long lastHeartbeat = 0;
  if (now - lastHeartbeat >= 5000) {
    lastHeartbeat = now;
    if (!isApMode) {
      GameStatus hbGs;
      nhl.getStatusCopy(hbGs);
      checkGameMuteAutoClear(hbGs);

      if (hbGs.state == STATE_PREGAME && hbGs.gameId > 0 && hbGs.gameId != lastNtfyGameId) {
        lastNtfyGameId = hbGs.gameId;
        autoDisarmedThisFinal = false;
        if (config.ntfy_enabled && config.ntfy_topic[0] != '\0' && (!config.ask_before_game || !gameArmed)) {
          UpcomingGame up;
          nhl.getUpcomingCopy(up);
          if (up.valid && up.awayAbbrev.length() && up.homeAbbrev.length()) {
            snprintf(ntfyMatchupBuf, sizeof(ntfyMatchupBuf), "%s @ %s", up.awayAbbrev.c_str(), up.homeAbbrev.c_str());
          } else {
            safeStrCopy(ntfyMatchupBuf, getActiveTeamAbbrev(), sizeof(ntfyMatchupBuf));
          }
          ntfyPreGameRequested = true;
        }
      } else if (hbGs.state == STATE_LIVE) {
        autoDisarmedThisFinal = false;
      } else if (hbGs.state == STATE_FINAL && !leds.isCelebrating() && !autoDisarmedThisFinal) {
        autoDisarmedThisFinal = true;
        if (config.ask_before_game && gameArmed) {
          gameArmed = false;
          syncMuteAndStandbyOutputs();
          eventLog.log("[ARM] Game finished — auto-switched to standby");
        }
      }
    }
    if (!improv.isRecentlyActive()) {
      Serial.printf("🏒 [NHL Goal Light] Alive! Mode: %s | Free RAM: %u bytes | IP: %s\n",
                    isApMode ? "AP (SSID: NHL-Goal-Light-Setup)" : "Station Mode",
                    ESP.getFreeHeap(),
                    isApMode ? "192.168.4.1" : WiFi.localIP().toString().c_str());
    }
  }

  // Execute delayed TV-sync celebrations & events
  if (pendingGoalCelebrationTime > 0 && now >= pendingGoalCelebrationTime) {
    pendingGoalCelebrationTime = 0;
    if (!isDeviceDisarmed()) triggerGoalCelebration();
  }
  if (pendingOpponentGoalTime > 0 && now >= pendingOpponentGoalTime) {
    pendingOpponentGoalTime = 0;
    if (!isDeviceDisarmed()) triggerOpponentGoal();
  }
  if (pendingPowerPlayTime > 0 && now >= pendingPowerPlayTime) {
    pendingPowerPlayTime = 0;
    if (!isDeviceDisarmed()) triggerPowerPlay();
  }
  if (pendingPeriodActionTime > 0 && now >= pendingPeriodActionTime) {
    pendingPeriodActionTime = 0;
    if (!isDeviceDisarmed()) triggerPeriodAction();
  }
  if (pendingIntermissionScheduled && now >= pendingIntermissionTime) {
    pendingIntermissionScheduled = false;
    leds.setIntermissionActive(!isDeviceDisarmed() && config.alert_intermission && pendingIntermissionTarget);
  }

  // Pause background NHL polling while in AP mode, celebrating, flashing OTA, or checking releases
  nhl.setPaused(isApMode || leds.isCelebrating() || otaProgress.inProgress || otaCheckInProgress);

  if (isApMode) {
    return;
  }

  // 6. Check Wi-Fi reconnection if lost; if lost > 45s, activate Captive Portal AP
  static unsigned long disconnectStartTime = 0;
  if (WiFi.status() != WL_CONNECTED) {
    if (disconnectStartTime == 0) {
      disconnectStartTime = now;
      Serial.println("[Network] Wi-Fi lost! Attempting auto-reconnect...");
    }
    if (now - disconnectStartTime > 45000) {
      Serial.println("[Network] Reconnection timed out (45s). Activating Captive Portal Access Point...");
      disconnectStartTime = 0;
      isApMode = true;
      nhl.setPaused(true);
      setupNetwork();
    }
    return;
  } else {
    disconnectStartTime = 0;
  }

  // 7. Drain events produced by Core 0 nhlPollTask without blocking
  NhlEvents ev;
  if (nhl.takeEvents(ev)) {
    GameStatus gs;
    nhl.getStatusCopy(gs);
    checkGameMuteAutoClear(gs);

    if (ev.teamGoalCancelled && pendingGoalCelebrationTime > 0) {
      pendingGoalCelebrationTime = 0;
      eventLog.log("[GOAL] Overturned — cancelled queued celebration");
    }
    if (ev.opponentGoalCancelled && pendingOpponentGoalTime > 0) {
      pendingOpponentGoalTime = 0;
      eventLog.log("[OPPONENT GOAL] Overturned — cancelled queued alert");
    }

    unsigned long elapsedSinceGoalMs = 0;
    if (gs.lastStoppageMillis > 0 && (now >= gs.lastStoppageMillis)) {
      elapsedSinceGoalMs = now - gs.lastStoppageMillis;
      if (elapsedSinceGoalMs > 60000UL) elapsedSinceGoalMs = 0;
    }
    long cacheMs = (long)max(0, gs.apiCacheAge) * 1000L;
    long feedMs = (long)config.feed_lag_sec * 1000L;
    long goalLeadMs = max((long)elapsedSinceGoalMs + cacheMs, feedMs + cacheMs);
    long remainingDelayMs = ((long)config.broadcast_delay_sec * 1000L) - goalLeadMs;
    int logSec = (remainingDelayMs > 0) ? (int)((remainingDelayMs + 500) / 1000) : 0;
    long eventDelayMs = ((long)config.broadcast_delay_sec * 1000L) - cacheMs - feedMs;
    if (eventDelayMs < 0) eventDelayMs = 0;
    int evLogSec = (int)((eventDelayMs + 500) / 1000);

    if (ev.teamGoal) {
      if (isDeviceDisarmed()) {
        eventLog.log("[GOAL] Suppressed in Standby");
      } else if (config.broadcast_delay_sec == 0 || remainingDelayMs <= 0) {
        triggerGoalCelebration();
        eventLog.log("[GOAL] Scored! (Instant)");
      } else {
        pendingGoalCelebrationTime = now + (unsigned long)remainingDelayMs;
        eventLog.log("[GOAL] Scored! Delayed %ds for TV (cache %ds, lag %us)",
                     logSec, gs.apiCacheAge, config.feed_lag_sec);
      }
    }

    if (ev.opponentGoal && config.alert_opponent_goal && !isDeviceDisarmed()) {
      if (config.broadcast_delay_sec == 0 || remainingDelayMs <= 0) {
        triggerOpponentGoal();
        eventLog.log("[OPPONENT GOAL] Alert! (Instant)");
      } else {
        pendingOpponentGoalTime = now + (unsigned long)remainingDelayMs;
        eventLog.log("[OPPONENT GOAL] Delayed %ds for TV", logSec);
      }
    }

    if (ev.powerPlay && config.alert_power_play && !isDeviceDisarmed()) {
      if (config.broadcast_delay_sec == 0 || eventDelayMs <= 0) {
        triggerPowerPlay();
      } else {
        pendingPowerPlayTime = now + (unsigned long)eventDelayMs;
        eventLog.log("[POWER PLAY] Delayed %ds for TV", evLogSec);
      }
    }

    if (ev.gameWin && config.alert_game_win && !isDeviceDisarmed()) {
      triggerGameWin();
      eventLog.log("[WIN] Final Victory Celebration!");
    }

    if (ev.periodStart && config.alert_period_buzzer && !isDeviceDisarmed()) {
      if (config.broadcast_delay_sec == 0 || eventDelayMs <= 0) {
        triggerPeriodAction();
      } else {
        pendingPeriodActionTime = now + (unsigned long)eventDelayMs;
        eventLog.log("[PERIOD] Buzzer delayed %ds for TV", evLogSec);
      }
    }

    if (ev.intermissionChanged) {
      if (config.broadcast_delay_sec == 0 || eventDelayMs <= 0) {
        leds.setIntermissionActive(!isDeviceDisarmed() && config.alert_intermission && ev.inIntermission);
      } else {
        pendingIntermissionTarget = ev.inIntermission;
        pendingIntermissionTime = now + (unsigned long)eventDelayMs;
        pendingIntermissionScheduled = true;
      }
    }
  }
}

// =====================================================
// DISPLAY SLEEP POLICY & EVENT ACTIONS
// =====================================================
void applyTimezoneConfig() {
  configTime((long)config.tz_offset_min * 60L, 0, "pool.ntp.org", "time.google.com");
}

bool evaluateDisplayPolicySleep(const GameStatus &gs) {
  if (!config.hw_display_enabled) return false;
  if (config.display_manual_off) return true;
  if (config.display_sleep_policy == 0 || isApMode) return false;

  if (config.display_sleep_policy == 2) {
    return (gs.state != STATE_LIVE && gs.state != STATE_PREGAME);
  }

  time_t nowEp = time(nullptr);
  if (nowEp < 1700000000L) return false; // Wait until NTP syncs
  struct tm tInfo;
  localtime_r(&nowEp, &tInfo);

  if (config.display_sleep_policy == 1) {
    char ymd[16];
    snprintf(ymd, sizeof(ymd), "%04d-%02d-%02d", tInfo.tm_year + 1900, tInfo.tm_mon + 1, tInfo.tm_mday);
    return !nhl.isGameToday(String(ymd));
  }

  if (config.display_sleep_policy == 3) {
    uint8_t h = (uint8_t)tInfo.tm_hour;
    uint8_t st = config.display_quiet_start;
    uint8_t en = config.display_quiet_end;
    if (st == en) return false;
    if (st < en) return (h >= st && h < en);
    return (h >= st || h < en);
  }
  return false;
}

void triggerGoalCelebration() {
  eventLog.log("[EVENT] GOAL celebration (%us, style=%u, snd=%u, mute=0x%02X)",
               config.celebration_sec, config.effect_style, config.goal_sound_id, gameMuteMask);

  uint32_t durMs = (uint32_t)config.celebration_sec * 1000UL;
  if (durMs < 1000) durMs = 12000;

  if (config.hw_speaker_enabled && config.goal_sound_id > 0 && !isGameAudioMuted()) {
    audio.playSoundId(config.goal_sound_id, durMs, config.goal_volume);
  }

  if (config.hw_lights_enabled && config.goal_lights_enabled && !isGameLightsMuted()) {
    leds.setMode(LedEngine::goalStyleToMode(config.effect_style), durMs, 0, -1, 0);
  }

  if (config.hw_display_enabled && config.goal_display_enabled && !isGameDisplayMuted()) {
    display.showEvent(DISP_EVENT_GOAL, durMs);
  }
}

void triggerOpponentGoal() {
  eventLog.log("[EVENT] Opponent goal alert (fx=%u, snd=%u, mute=0x%02X)",
               config.opp_effect, config.opp_sound_id, gameMuteMask);
  if (config.hw_speaker_enabled && config.opp_sound_id > 0 && !isGameAudioMuted()) {
    audio.playSoundId(config.opp_sound_id, 2500, config.opp_volume);
  }
  if (config.hw_lights_enabled && config.opp_lights_enabled && !isGameLightsMuted()) {
    LedMode m = LedEngine::eventEffectToMode(LED_OPPONENT_GOAL, config.opp_effect);
    leds.setMode(m, 3500, 0, SPD_OPPONENT, 1);
  }
  if (config.hw_display_enabled && config.opp_display_enabled && !isGameDisplayMuted()) {
    display.showEvent(DISP_EVENT_OPP, 3500);
  }
}

void triggerPowerPlay() {
  eventLog.log("[EVENT] Power play alert (fx=%u, snd=%u, mute=0x%02X)",
               config.pp_effect, config.pp_sound_id, gameMuteMask);
  if (config.hw_speaker_enabled && config.pp_sound_id > 0 && !isGameAudioMuted()) {
    audio.playSoundId(config.pp_sound_id, 3500, config.pp_volume);
  }
  if (config.hw_lights_enabled && config.pp_lights_enabled && !isGameLightsMuted()) {
    LedMode m = LedEngine::eventEffectToMode(LED_POWER_PLAY, config.pp_effect);
    leds.setMode(m, 8000, 0, SPD_POWERPLAY, 2);
  }
  if (config.hw_display_enabled && config.pp_display_enabled && !isGameDisplayMuted()) {
    display.showEvent(DISP_EVENT_PP, 8000);
  }
}

void triggerGameWin() {
  eventLog.log("[EVENT] Game victory celebration (fx=%u, snd=%u, mute=0x%02X)",
               config.alert_game_win_effect, config.win_sound_id, gameMuteMask);
  if (config.hw_speaker_enabled && config.win_sound_id > 0 && !isGameAudioMuted()) {
    audio.playSoundId(config.win_sound_id, 15000, config.win_volume);
  }
  if (config.hw_lights_enabled && config.win_lights_enabled && !isGameLightsMuted()) {
    LedMode m = LedEngine::eventEffectToMode(LED_VICTORY_RAINBOW, config.alert_game_win_effect);
    leds.setMode(m, 20000, 0, SPD_VICTORY, (config.alert_game_win_effect == 0) ? -1 : 4);
  }
  if (config.hw_display_enabled && config.win_display_enabled && !isGameDisplayMuted()) {
    display.showEvent(DISP_EVENT_WIN, 20000);
  }
}

void triggerPeriodAction() {
  if (config.hw_speaker_enabled && config.buzzer_sound_id > 0 && !isGameAudioMuted()) {
    audio.playSoundId(config.buzzer_sound_id, 3000, config.buzzer_volume);
  }
  if (config.hw_lights_enabled && config.buzzer_lights_enabled && !isGameLightsMuted()) {
    LedMode m = LedEngine::eventEffectToMode(LED_PERIOD_BUZZER, config.buzzer_effect);
    leds.setMode(m, 2500, 0, SPD_BUZZER, 3);
  }
  if (config.hw_display_enabled && config.buzzer_display_enabled && !isGameDisplayMuted()) {
    display.showEvent(DISP_EVENT_BUZZER, 2500);
  }
  eventLog.log("[EVENT] Period buzzer alert (fx=%u, snd=%u, mute=0x%02X)",
               config.buzzer_effect, config.buzzer_sound_id, gameMuteMask);
}

// =====================================================
// BUTTON LOGIC
// =====================================================
void handleButton(unsigned long now) {
  if (now < buttonLockoutUntil) return;

  bool isDown = (digitalRead(PIN_BUTTON) == LOW) || (digitalRead(0) == LOW);

  if (isDown && !buttonWasDown) {
    buttonWasDown = true;
    buttonDownTime = now;
  }

  if (!isDown && buttonWasDown) {
    buttonWasDown = false;
    unsigned long duration = now - buttonDownTime;

    if (duration > 4000) {
      Serial.println("[Button] Long press detected. Switching to AP mode & resetting Wi-Fi...");
      isApMode = true;
      nhl.setPaused(true);
      config.wifi_ssid[0] = '\0';
      config.wifi_pass[0] = '\0';
      saveConfiguration();
      setupNetwork();
      return;
    }

    if (duration > 50) {
      pressCount++;
      lastReleaseTime = now;
    }
  }

  if (pressCount > 0 && now - lastReleaseTime > 400) {
    int count = pressCount;
    pressCount = 0;
    buttonLockoutUntil = now + 300;

    if (count == 1) {
      if (config.hw_speaker_enabled) {
        uint8_t nextVol = (audio.getVolumeIndex() + 1) % 6;
        audio.setVolumeIndex(nextVol);
        config.volume_index = nextVol;
        saveConfiguration();
        Serial.printf("[Button] Single press: Volume index %d\n", nextVol);
      }
    } else if (count == 2) {
      Serial.println("[Button] Double press: Test Goal Celebration!");
      triggerGoalCelebration();
    }
  }
}

// =====================================================
// NETWORK & WEB SERVER
// =====================================================
void setupNetwork() {
  IPAddress apIP(192, 168, 4, 1);
  IPAddress netMsk(255, 255, 255, 0);

  char hostSlug[33];
  generateHostname(config.device_name, hostSlug, sizeof(hostSlug));

  if (isApMode || strlen(config.wifi_ssid) == 0) {
    isApMode = true;
    Serial.println("[Network] Starting Access Point (AP+STA for Wi-Fi scan): " AP_SSID);
    WiFi.mode(WIFI_AP_STA);
    WiFi.setTxPower(WIFI_POWER_11dBm);
    WiFi.disconnect(false);
    delay(50);
    WiFi.softAPConfig(apIP, apIP, netMsk);
    bool apSuccess = false;
    if (strlen(config.ap_password) >= 8) {
      apSuccess = WiFi.softAP(AP_SSID, config.ap_password);
      Serial.printf("[Network] AP '%s' (WPA2 secured) status: %s (IP: 192.168.4.1)\n", AP_SSID, apSuccess ? "ACTIVE" : "FAILED");
    } else {
      apSuccess = WiFi.softAP(AP_SSID);
      Serial.printf("[Network] AP '%s' (Open network) status: %s (IP: 192.168.4.1)\n", AP_SSID, apSuccess ? "ACTIVE" : "FAILED");
    }
    delay(100);

    dnsServer.start(DNS_PORT, "*", apIP);
    WiFi.scanNetworks(true, false, false, 120);
    lastScanStartMs = millis();

    leds.setMode(LED_AP_CONFIG);
#ifdef PIN_STATUS_LED
    digitalWrite(PIN_STATUS_LED, LOW);
#endif
  } else {
    Serial.printf("[Network] Connecting to Wi-Fi '%s' as '%s.local'...\n", config.wifi_ssid, hostSlug);
    WiFi.disconnect(false);
    delay(100);
    WiFi.mode(WIFI_STA);
    WiFi.setTxPower(WIFI_POWER_11dBm);
    WiFi.setHostname(hostSlug);
    WiFi.begin(config.wifi_ssid, config.wifi_pass);

    unsigned long startAttempt = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 16000) {
      delay(250);
      Serial.print(".");
#ifdef PIN_STATUS_LED
      digitalWrite(PIN_STATUS_LED, !digitalRead(PIN_STATUS_LED));
#endif
    }

    if (WiFi.status() == WL_CONNECTED) {
      applyTimezoneConfig();

      isApMode = false;

      if (MDNS.begin(hostSlug)) {
        MDNS.setInstanceName(config.device_name);
        MDNS.addService("http", "tcp", 80);
      }
      eventLog.log("[WIFI] Connected '%s' | IP %s | http://%s.local | %d dBm",
                   config.wifi_ssid, WiFi.localIP().toString().c_str(),
                   hostSlug, WiFi.RSSI());
      leds.returnToIdle();
#ifdef PIN_STATUS_LED
      digitalWrite(PIN_STATUS_LED, HIGH);
#endif
    } else {
      Serial.printf("\n[Network] Could not connect to '%s'. Starting fallback Captive Portal (192.168.4.1)...\n", config.wifi_ssid);
      isApMode = true;
      WiFi.mode(WIFI_AP_STA);
      WiFi.setTxPower(WIFI_POWER_11dBm);
      WiFi.disconnect(false);
      delay(50);
      WiFi.softAPConfig(apIP, apIP, netMsk);
      if (strlen(config.ap_password) >= 8) {
        WiFi.softAP(AP_SSID, config.ap_password);
      } else {
        WiFi.softAP(AP_SSID);
      }
      dnsServer.start(DNS_PORT, "*", apIP);
      WiFi.scanNetworks(true, false, false, 120);
      lastScanStartMs = millis();
      leds.setMode(LED_AP_CONFIG);
#ifdef PIN_STATUS_LED
      digitalWrite(PIN_STATUS_LED, LOW);
#endif
    }
  }
}

bool performCloudOta(const String &url) {
  otaProgress.inProgress = true;
  otaProgress.percent = 0;
  otaProgress.bytesWritten = 0;
  otaProgress.totalBytes = 0;
  otaProgress.success = false;
  otaProgress.failed = false;
  setOtaMessage("Connecting to firmware server...");
  nhl.setPaused(true);
  vTaskDelay(pdMS_TO_TICKS(250));

  Serial.printf("[Cloud-OTA] Connecting to: %s\n", url.c_str());
  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(30000);

  if (!http.begin(client, url)) {
    otaProgress.failed = true;
    otaProgress.inProgress = false;
    setOtaMessage("HTTP begin failed");
    Serial.println("[Cloud-OTA] HTTP begin failed.");
    return false;
  }

  http.setUserAgent("NHL-GoalLight-OTA/" FIRMWARE_VERSION);
  int httpCode = http.GET();
  if (httpCode != HTTP_CODE_OK) {
    otaProgress.failed = true;
    otaProgress.inProgress = false;
    char msgBuf[48];
    snprintf(msgBuf, sizeof(msgBuf), "HTTP error %d", httpCode);
    setOtaMessage(msgBuf);
    Serial.printf("[Cloud-OTA] HTTP GET returned: %d\n", httpCode);
    http.end();
    return false;
  }

  int contentLength = http.getSize();
  if (contentLength <= 0) {
    otaProgress.failed = true;
    otaProgress.inProgress = false;
    setOtaMessage("Invalid binary size");
    Serial.printf("[Cloud-OTA] Invalid binary size: %d\n", contentLength);
    http.end();
    return false;
  }

  ensureFlashMetrics();
  if (cachedOtaSlotBytes > 0 && (uint32_t)contentLength > cachedOtaSlotBytes) {
    otaProgress.failed = true;
    otaProgress.inProgress = false;
    setOtaMessage("Image exceeds 1.25MB slot - USB Web Flash once");
    Serial.printf("[Cloud-OTA] Binary %d B exceeds OTA slot %lu B.\n", contentLength, (unsigned long)cachedOtaSlotBytes);
    eventLog.log("[Cloud-OTA] Binary %d B exceeds %u B OTA slot — USB Web Flash once",
                 contentLength, (unsigned int)cachedOtaSlotBytes);
    http.end();
    return false;
  }

  otaProgress.totalBytes = contentLength;
  setOtaMessage("Flashing partition...");
  Serial.printf("[Cloud-OTA] Binary size: %d bytes. Flashing partition...\n", contentLength);
  if (!Update.begin(contentLength)) {
    otaProgress.failed = true;
    otaProgress.inProgress = false;
    if (Update.getError() == UPDATE_ERROR_SPACE) {
      setOtaMessage("Not enough OTA space - USB Web Flash once");
    } else {
      setOtaMessage("Not enough OTA partition space");
    }
    Serial.println("[Cloud-OTA] Not enough space for OTA.");
    Update.printError(Serial);
    http.end();
    return false;
  }

  WiFiClient *stream = http.getStreamPtr();
  uint8_t buff[2048];
  size_t written = 0;
  unsigned long lastActivity = millis();

  while (http.connected() && (written < (size_t)contentLength)) {
    size_t sizeAvailable = stream->available();
    if (sizeAvailable) {
      int c = stream->readBytes(buff, ((sizeAvailable > sizeof(buff)) ? sizeof(buff) : sizeAvailable));
      if (c > 0) {
        Update.write(buff, c);
        written += c;
        otaProgress.bytesWritten = written;
        otaProgress.percent = (written * 100) / contentLength;
        lastActivity = millis();
      }
    } else {
      if (millis() - lastActivity > 15000) {
        otaProgress.failed = true;
        otaProgress.inProgress = false;
        setOtaMessage("Stream timeout after 15s");
        Serial.println("[Cloud-OTA] Stream timeout.");
        Update.abort();
        http.end();
        return false;
      }
      vTaskDelay(pdMS_TO_TICKS(1));
    }
    yield();
  }

  if (written != (size_t)contentLength) {
    otaProgress.failed = true;
    otaProgress.inProgress = false;
    setOtaMessage("Download size mismatch");
    Serial.printf("[Cloud-OTA] Stream write mismatch: %u / %d\n", (unsigned int)written, contentLength);
    Update.printError(Serial);
    http.end();
    return false;
  }

  if (!Update.end(true)) {
    otaProgress.failed = true;
    otaProgress.inProgress = false;
    setOtaMessage("Update verification failed");
    Serial.println("[Cloud-OTA] Update.end() failed.");
    Update.printError(Serial);
    http.end();
    return false;
  }

  otaProgress.percent = 100;
  otaProgress.success = true;
  otaProgress.inProgress = false;
  setOtaMessage("Flash complete! Rebooting...");
  Serial.println("[Cloud-OTA] Flash successful! Rebooting in 1.5s...");
  http.end();
  delay(1500);
  ESP.restart();
  return true;
}

void cloudOtaTask(void *pv) {
  performCloudOta(cloudOtaTargetUrl);
  vTaskDelete(NULL);
}

void parseStripMappingJson(const String &body, SystemConfig &cfg) {
  long iVal;
  char keyPos[12];
  char keyDir[12];
  for (int i = 0; i < 4; i++) {
    snprintf(keyPos, sizeof(keyPos), "stripPos%d", i);
    snprintf(keyDir, sizeof(keyDir), "stripDir%d", i);
    if (jsonExtractInt(body, keyPos, iVal)) cfg.strip_pos[i] = (uint8_t)(iVal & 0x03);
    if (jsonExtractInt(body, keyDir, iVal)) cfg.strip_top_down[i] = (iVal != 0);
  }
}

void parseAnimSpeedJson(const String &body, SystemConfig &cfg) {
  int valPos = jsonFindKey(body, "animSpeed");
  if (valPos < 0 || valPos >= (int)body.length() || body[valPos] != '[') return;
  int idx = 0;
  int i = valPos + 1;
  while (i < (int)body.length() && body[i] != ']' && idx < ANIM_SPEED_COUNT) {
    while (i < (int)body.length() && (body[i] == ' ' || body[i] == ',' || body[i] == '\t')) i++;
    if (i >= (int)body.length() || body[i] == ']') break;
    long val = 0;
    bool hasDigit = false;
    while (i < (int)body.length() && isDigit(body[i])) {
      val = val * 10 + (body[i] - '0');
      hasDigit = true;
      i++;
    }
    if (hasDigit) {
      cfg.anim_speed[idx] = (uint8_t)constrain(val, 25L, 250L);
    }
    idx++;
    while (i < (int)body.length() && body[i] != ',' && body[i] != ']') i++;
  }
}

void parseWledDevicesJson(const String &body, SystemConfig &cfg) {
  int arrPos = jsonFindKey(body, "wledDevices");
  if (arrPos < 0 || arrPos >= (int)body.length() || body[arrPos] != '[') return;
  int pos = arrPos + 1;
  int idx = 0;
  while (pos < (int)body.length() && idx < MAX_WLED_DEVICES) {
    int objStart = body.indexOf('{', pos);
    int arrEnd = body.indexOf(']', pos);
    if (objStart < 0 || (arrEnd >= 0 && objStart > arrEnd)) break;
    int depth = 0, objEnd = -1;
    for (int k = objStart; k < (int)body.length(); k++) {
      if (body[k] == '{') depth++;
      else if (body[k] == '}') { depth--; if (depth == 0) { objEnd = k; break; } }
    }
    if (objEnd < 0) break;
    String obj = body.substring(objStart, objEnd + 1);
    pos = objEnd + 1;

    WledDeviceConfig &d = cfg.wled_devices[idx];
    bool bv = false;
    long iv = 0;
    String sv = "";
    if (jsonExtractBool(obj, "enabled", bv)) d.enabled = bv;
    if (jsonExtractString(obj, "name", sv)) safeStrCopy(d.name, sv.c_str(), sizeof(d.name));
    if (jsonExtractString(obj, "host", sv)) { sv.trim(); safeStrCopy(d.host, sv.c_str(), sizeof(d.host)); }
    if (jsonExtractInt(obj, "mode", iv)) d.mode = (uint8_t)constrain(iv, 0, 1);
    if (jsonExtractBool(obj, "eventsOnly", bv)) d.events_only = bv;
    if (jsonExtractInt(obj, "startLed", iv)) d.start_led = (uint16_t)constrain(iv, 0, 999);
    if (jsonExtractInt(obj, "ledCount", iv)) d.led_count = (uint16_t)constrain(iv, 1, 300);
    if (jsonExtractInt(obj, "segmentId", iv)) d.segment_id = (uint8_t)constrain(iv, 0, 15);
    if (jsonExtractInt(obj, "presetId", iv)) d.preset_id = (uint8_t)constrain(iv, 0, 250);
    idx++;
  }
  for (int k = idx; k < MAX_WLED_DEVICES; k++) {
    cfg.wled_devices[k].enabled = false;
    snprintf(cfg.wled_devices[k].name, sizeof(cfg.wled_devices[k].name), "WLED %d", k + 1);
    cfg.wled_devices[k].host[0] = '\0';
    cfg.wled_devices[k].mode = 0;
    cfg.wled_devices[k].events_only = true;
    cfg.wled_devices[k].start_led = 0;
    cfg.wled_devices[k].led_count = 60;
    cfg.wled_devices[k].segment_id = 0;
    cfg.wled_devices[k].preset_id = 0;
  }
}

void parseSoundNamesJson(const String &body, SystemConfig &cfg) {
  int arrPos = jsonFindKey(body, "soundNames");
  if (arrPos < 0 || arrPos >= (int)body.length() || body[arrPos] != '[') return;
  int i = arrPos + 1;
  int idx = 0;
  while (i < (int)body.length() && body[i] != ']' && idx < 4) {
    while (i < (int)body.length() && body[i] != '"' && body[i] != ']') i++;
    if (i >= (int)body.length() || body[i] == ']') break;
    i++;
    String nm = "";
    while (i < (int)body.length() && body[i] != '"') {
      if (body[i] == '\\' && i + 1 < (int)body.length()) i++;
      nm += body[i++];
    }
    if (i < (int)body.length() && body[i] == '"') i++;
    nm.trim();
    if (nm.length() > 0) safeStrCopy(cfg.sound_names[idx], nm.c_str(), sizeof(cfg.sound_names[idx]));
    idx++;
  }
}

String buildOtaStateJson() {
  OtaCheckState snap;
  portENTER_CRITICAL(&otaCheckMux);
  snap = otaCheckState;
  portEXIT_CRITICAL(&otaCheckMux);

  String json = "{";
  json += "\"channel\":\"" + String(config.ota_beta_channel ? "beta" : "stable") + "\",";
  json += "\"betaChannel\":" + String(config.ota_beta_channel ? "true" : "false") + ",";
  json += "\"checking\":" + String(snap.checking ? "true" : "false") + ",";
  json += "\"checkedOnce\":" + String(snap.checkedOnce ? "true" : "false") + ",";
  json += "\"updateAvailable\":" + String(snap.updateAvailable ? "true" : "false") + ",";
  json += "\"stableRollbackAvailable\":" + String(snap.stableRollbackAvailable ? "true" : "false") + ",";
  json += "\"isPrerelease\":" + String(snap.isPrerelease ? "true" : "false") + ",";
  json += "\"latestTag\":\"" + jsonEscape(String(snap.latestTag)) + "\",";
  json += "\"assetUrl\":\"" + jsonEscape(String(snap.assetUrl)) + "\",";
  json += "\"htmlUrl\":\"" + jsonEscape(String(snap.htmlUrl)) + "\",";
  json += "\"lastError\":\"" + jsonEscape(String(snap.lastError)) + "\",";
  json += "\"lastCheckEpoch\":" + String(snap.lastCheckEpoch) + ",";
  json += "\"lastCheckAgeSec\":" + String(snap.lastCheckMs > 0 ? ((millis() - snap.lastCheckMs) / 1000UL) : 0);
  json += "}";
  return json;
}

String buildGameStatusJson(const GameStatus &gs) {
  unsigned long now = millis();
  String json = "{";
  json += "\"state\":\"" + String(gs.state == STATE_LIVE ? "LIVE" : (gs.state == STATE_FINAL ? "FINAL" : (gs.state == STATE_PREGAME ? "PREGAME" : "IDLE"))) + "\",";
  json += "\"gameId\":" + String(gs.gameId) + ",";
  json += "\"homeAbbrev\":\"" + jsonEscape(gs.homeAbbrev) + "\",";
  json += "\"awayAbbrev\":\"" + jsonEscape(gs.awayAbbrev) + "\",";
  json += "\"homeScore\":" + String(gs.homeScore) + ",";
  json += "\"awayScore\":" + String(gs.awayScore) + ",";
  json += "\"period\":" + String(gs.period) + ",";
  json += "\"timeRemaining\":\"" + jsonEscape(gs.timeRemaining) + "\",";
  json += "\"secondsRemaining\":" + String(gs.secondsRemaining) + ",";
  json += "\"running\":" + String(gs.clockRunning ? "true" : "false") + ",";
  json += "\"inIntermission\":" + String(gs.inIntermission ? "true" : "false") + ",";
  json += "\"powerPlayActive\":" + String(gs.powerPlayActive ? "true" : "false") + ",";
  String ppTeamOff = (gs.ppSide == 1) ? gs.awayAbbrev : ((gs.ppSide == 2) ? gs.homeAbbrev : String(""));
  json += "\"ppTeam\":\"" + jsonEscape(ppTeamOff) + "\",";
  json += "\"ppManAdv\":" + String(gs.ppManAdv) + ",";
  json += "\"situationCode\":\"" + jsonEscape(gs.situationCode) + "\",";
  json += "\"lastPlay\":\"" + jsonEscape(gs.lastPlay) + "\",";
  json += "\"broadcastDelay\":" + String(config.broadcast_delay_sec) + ",";
  json += "\"feedLagSec\":" + String(config.feed_lag_sec) + ",";
  unsigned long stopElapsed = (gs.lastStoppageMillis > 0) ? ((now - gs.lastStoppageMillis) / 1000UL) : 9999;
  unsigned long resumeElapsed = (gs.lastResumeMillis > 0) ? ((now - gs.lastResumeMillis) / 1000UL) : 9999;
  unsigned long playElapsed = (gs.lastPlayMillis > 0) ? ((now - gs.lastPlayMillis) / 1000UL) : 0;
  long goalElapsed = (gs.lastGoalDetectedMillis > 0 && (now - gs.lastGoalDetectedMillis) <= 240000UL)
    ? (long)((now - gs.lastGoalDetectedMillis) / 1000UL) : -1L;
  json += "\"stoppageElapsed\":" + String(stopElapsed) + ",";
  json += "\"resumeElapsed\":" + String(resumeElapsed) + ",";
  json += "\"stoppageSeconds\":" + String(gs.stoppageSecondsRemaining) + ",";
  json += "\"lastPlayElapsed\":" + String(playElapsed) + ",";
  json += "\"lastGoalElapsed\":" + String(goalElapsed) + ",";
  json += "\"lastPlayEpoch\":" + String(gs.lastPlayEpoch) + ",";
  json += "\"espEpoch\":" + String((unsigned long)time(nullptr)) + ",";
  json += "\"apiDate\":\"" + jsonEscape(gs.apiServerDate) + "\",";
  json += "\"apiAge\":" + String(gs.apiCacheAge) + ",";
  json += "\"recentResumes\":[";
  int resAdded = 0;
  for (int i = 0; i < gs.recentResumeCount; i++) {
    if (gs.recentResumes[i] > 0 && now >= gs.recentResumes[i]) {
      unsigned long e = (now - gs.recentResumes[i]) / 1000UL;
      if (e <= 300) {
        if (resAdded > 0) json += ",";
        json += String(e);
        resAdded++;
      }
    }
  }
  json += "],";
  GameStatus tvGs;
  uint16_t tvBufSec = 0;
  nhl.getTvDelayedStatus(tvGs, config.broadcast_delay_sec, &tvBufSec);
  json += "\"tvPeriod\":" + String(tvGs.period) + ",";
  json += "\"tvTimeRemaining\":\"" + jsonEscape(tvGs.timeRemaining) + "\",";
  json += "\"tvSecondsRemaining\":" + String(tvGs.secondsRemaining) + ",";
  json += "\"tvRunning\":" + String(tvGs.clockRunning ? "true" : "false") + ",";
  json += "\"tvInIntermission\":" + String(tvGs.inIntermission ? "true" : "false") + ",";
  json += "\"tvAwayScore\":" + String(tvGs.awayScore) + ",";
  json += "\"tvHomeScore\":" + String(tvGs.homeScore) + ",";
  json += "\"tvPowerPlayActive\":" + String(tvGs.powerPlayActive ? "true" : "false") + ",";
  String ppTeamTv = (tvGs.ppSide == 1) ? tvGs.awayAbbrev : ((tvGs.ppSide == 2) ? tvGs.homeAbbrev : String(""));
  json += "\"tvPpTeam\":\"" + jsonEscape(ppTeamTv) + "\",";
  json += "\"tvPpManAdv\":" + String(tvGs.ppManAdv) + ",";
  json += "\"tvHistorySec\":" + String(tvBufSec) + ",";
  json += "\"recentPlays\":[";
  for (int i = 0; i < gs.recentPlayCount; i++) {
    if (i > 0) json += ",";
    unsigned long rElapsed = (gs.recentPlays[i].arrivalMillis > 0) ? ((now - gs.recentPlays[i].arrivalMillis) / 1000UL) : 0;
    json += "{\"desc\":\"" + jsonEscape(gs.recentPlays[i].desc) + "\",\"elapsed\":" + String(rElapsed) + "}";
  }
  json += "]";
  json += "}";
  return json;
}

void setupWebServer() {
  // Main page (gzipped PROGMEM HTML)
  server.on("/", []() {
    server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
    server.sendHeader("Pragma", "no-cache");
    server.sendHeader("Expires", "0");
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "text/html; charset=utf-8", (const char*)INDEX_HTML_GZ, INDEX_HTML_GZ_LEN);
  });

  // Static: App Icons for iOS & Android
  auto sendAppIcon = []() {
    server.sendHeader("Cache-Control", "public, max-age=604800");
    server.send_P(200, "image/png", (const char*)ICON_192_PNG, sizeof(ICON_192_PNG));
  };
  server.on("/icon.png", sendAppIcon);
  server.on("/apple-touch-icon.png", sendAppIcon);
  server.on("/apple-touch-icon-precomposed.png", sendAppIcon);
  server.on("/apple-touch-icon-180x180.png", sendAppIcon);
  server.on("/apple-touch-icon-180x180-precomposed.png", sendAppIcon);
  server.on("/apple-touch-icon-120x120.png", sendAppIcon);
  server.on("/apple-touch-icon-120x120-precomposed.png", sendAppIcon);
  server.on("/favicon.ico", sendAppIcon);

  // Web App Manifest for PWA
  server.on("/manifest.json", []() {
    server.sendHeader("Cache-Control", "public, max-age=86400");
    server.send_P(200, "application/manifest+json", PWA_MANIFEST_JSON);
  });

  // REST API: Wi-Fi Scanner (GET)
  server.on("/api/scan", HTTP_GET, []() {
    if (WiFi.getMode() == WIFI_MODE_AP) {
      WiFi.mode(WIFI_AP_STA);
      delay(50);
    }
    int16_t scanStatus = WiFi.scanComplete();
    if (scanStatus == WIFI_SCAN_RUNNING) {
      server.send(202, "application/json", "{\"scanning\":true}");
      return;
    }
    if (scanStatus == WIFI_SCAN_FAILED) {
      if (lastScanStartMs == 0 || (millis() - lastScanStartMs > 3000UL)) {
        WiFi.scanNetworks(true, false, false, 120);
        lastScanStartMs = millis();
        server.send(202, "application/json", "{\"scanning\":true}");
      } else {
        server.send(200, "application/json", "[]");
      }
      return;
    }

    lastScanStartMs = 0;
    String json = "[";
    int count = scanStatus;
    int added = 0;
    for (int i = 0; i < count; ++i) {
      String ssid = WiFi.SSID(i);
      if (ssid.length() == 0) continue;

      if (added > 0) json += ",";
      json += "{\"ssid\":\"" + jsonEscape(ssid) + "\",";
      json += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
      json += "\"secure\":" + String(WiFi.encryptionType(i) != WIFI_AUTH_OPEN ? "true" : "false") + "}";
      added++;
    }
    json += "]";
    server.send(200, "application/json", json);
  });

  // REST API: Wi-Fi Scanner (POST)
  server.on("/api/scan", HTTP_POST, []() {
    if (WiFi.getMode() == WIFI_MODE_AP) {
      WiFi.mode(WIFI_AP_STA);
      delay(50);
    }
    WiFi.scanDelete();
    WiFi.scanNetworks(true, false, false, 120);
    lastScanStartMs = millis();
    server.send(202, "application/json", "{\"scanning\":true}");
  });

  // REST API: Config GET
  server.on("/api/config", HTTP_GET, []() {
    String json = "{";
    json += "\"deviceName\":\"" + jsonEscape(String(config.device_name)) + "\",";
    json += "\"team\":\"" + jsonEscape(String(getActiveTeamAbbrev())) + "\",";
    json += "\"primaryTeam\":\"" + jsonEscape(String(config.primary_team)) + "\",";
    json += "\"cheerOverride\":" + String(cheerTeam[0] != '\0' ? "true" : "false") + ",";
    json += "\"armed\":" + String(gameArmed ? "true" : "false") + ",";
    json += "\"askBeforeGame\":" + String(config.ask_before_game ? "true" : "false") + ",";
    json += "\"ntfyEnabled\":" + String(config.ntfy_enabled ? "true" : "false") + ",";
    json += "\"customHorn\":" + String(audio.hasCustomHorn() ? "true" : "false") + ",";
    json += "\"hwLights\":" + String(config.hw_lights_enabled ? "true" : "false") + ",";
    json += "\"hwSpeaker\":" + String(config.hw_speaker_enabled ? "true" : "false") + ",";
    json += "\"hwDisplay\":" + String(config.hw_display_enabled ? "true" : "false") + ",";
    json += "\"displayRotation\":" + String(config.display_rotation) + ",";
    json += "\"displayMirror\":" + String(config.display_mirror ? "true" : "false") + ",";
    json += "\"displayBrightness\":" + String(config.display_brightness) + ",";
    json += "\"displaySleepPolicy\":" + String(config.display_sleep_policy) + ",";
    json += "\"displayQuietStart\":" + String(config.display_quiet_start) + ",";
    json += "\"displayQuietEnd\":" + String(config.display_quiet_end) + ",";
    json += "\"displayManualOff\":" + String(config.display_manual_off ? "true" : "false") + ",";
    json += "\"tzOffsetMin\":" + String(config.tz_offset_min) + ",";
    json += "\"numLeds\":" + String(config.num_leds) + ",";
    json += "\"ledLayout\":" + String(config.led_layout) + ",";
    json += "\"ringLeds\":" + String(config.ring_leds) + ",";
    json += "\"stripLeds\":" + String(config.strip_leds) + ",";
    json += "\"spiralLeds\":" + String(config.spiral_leds) + ",";
    json += "\"spiralTurns\":" + String(config.spiral_turns) + ",";
    json += "\"ringFirst\":" + String(config.led_ring_first ? "true" : "false") + ",";
    json += "\"ringOffset\":" + String(config.led_ring_offset) + ",";
    json += "\"ledReverse\":" + String(config.led_reverse ? "true" : "false") + ",";
    json += "\"stripOffset\":" + String(config.led_strip_offset) + ",";
    json += "\"stripReverse\":" + String(config.led_strip_reverse ? "true" : "false") + ",";
    json += "\"stripSerpentine\":" + String(config.led_strip_serpentine ? "true" : "false") + ",";
    json += "\"verticalFlip\":" + String(config.led_vertical_flip ? "true" : "false") + ",";
    for (int i = 0; i < 4; i++) {
      json += "\"stripPos" + String(i) + "\":" + String(config.strip_pos[i]) + ",";
      json += "\"stripDir" + String(i) + "\":" + String(config.strip_top_down[i] ? 1 : 0) + ",";
    }
    json += "\"idleEffect\":" + String(config.idle_effect) + ",";
    json += "\"brightness\":" + String(config.brightness) + ",";
    json += "\"volume\":" + String(config.volume_index) + ",";
    json += "\"hornDuration\":" + String(config.celebration_sec) + ",";
    json += "\"effectStyle\":" + String(config.effect_style) + ",";
    json += "\"goalClassicRed\":" + String(config.goal_classic_red ? "true" : "false") + ",";
    json += "\"beaconProfile\":" + String(config.beacon_profile) + ",";
    json += "\"beaconDual\":" + String(config.beacon_dual ? "true" : "false") + ",";
    json += "\"goalLightsEnabled\":" + String(config.goal_lights_enabled ? "true" : "false") + ",";
    json += "\"goalDisplayEnabled\":" + String(config.goal_display_enabled ? "true" : "false") + ",";
    json += "\"goalSoundId\":" + String(config.goal_sound_id) + ",";
    json += "\"goalVolume\":" + String(config.goal_volume) + ",";
    json += "\"alertOpponent\":" + String(config.alert_opponent_goal ? "true" : "false") + ",";
    json += "\"alertOpponentSound\":" + String(config.opp_sound_id != 0 ? "true" : "false") + ",";
    json += "\"oppLightsEnabled\":" + String(config.opp_lights_enabled ? "true" : "false") + ",";
    json += "\"oppDisplayEnabled\":" + String(config.opp_display_enabled ? "true" : "false") + ",";
    json += "\"oppEffect\":" + String(config.opp_effect) + ",";
    json += "\"oppColor\":" + String(config.alert_opponent_color) + ",";
    json += "\"oppSoundId\":" + String(config.opp_sound_id) + ",";
    json += "\"oppVolume\":" + String(config.opp_volume) + ",";
    json += "\"alertPowerPlay\":" + String(config.alert_power_play ? "true" : "false") + ",";
    json += "\"alertPowerPlaySound\":" + String(config.pp_sound_id != 0 ? "true" : "false") + ",";
    json += "\"ppLightsEnabled\":" + String(config.pp_lights_enabled ? "true" : "false") + ",";
    json += "\"ppDisplayEnabled\":" + String(config.pp_display_enabled ? "true" : "false") + ",";
    json += "\"ppEffect\":" + String(config.pp_effect) + ",";
    json += "\"ppColor\":" + String(config.alert_power_play_color) + ",";
    json += "\"ppSoundId\":" + String(config.pp_sound_id) + ",";
    json += "\"ppVolume\":" + String(config.pp_volume) + ",";
    json += "\"alertBuzzer\":" + String(config.alert_period_buzzer ? "true" : "false") + ",";
    json += "\"alertBuzzerSound\":" + String(config.buzzer_sound_id != 0 ? "true" : "false") + ",";
    json += "\"buzzerLightsEnabled\":" + String(config.buzzer_lights_enabled ? "true" : "false") + ",";
    json += "\"buzzerDisplayEnabled\":" + String(config.buzzer_display_enabled ? "true" : "false") + ",";
    json += "\"buzzerEffect\":" + String(config.buzzer_effect) + ",";
    json += "\"buzzerColor\":" + String(config.alert_period_buzzer_color) + ",";
    json += "\"buzzerSoundId\":" + String(config.buzzer_sound_id) + ",";
    json += "\"buzzerVolume\":" + String(config.buzzer_volume) + ",";
    json += "\"alertIntermission\":" + String(config.alert_intermission ? "true" : "false") + ",";
    json += "\"intermStyle\":" + String(config.alert_intermission_style) + ",";
    json += "\"intermDisplayEnabled\":" + String(config.intermission_display_enabled ? "true" : "false") + ",";
    json += "\"intermSoundId\":" + String(config.intermission_sound_id) + ",";
    json += "\"intermVolume\":" + String(config.intermission_volume) + ",";
    json += "\"alertWin\":" + String(config.alert_game_win ? "true" : "false") + ",";
    json += "\"alertWinSound\":" + String(config.win_sound_id != 0 ? "true" : "false") + ",";
    json += "\"winLightsEnabled\":" + String(config.win_lights_enabled ? "true" : "false") + ",";
    json += "\"winDisplayEnabled\":" + String(config.win_display_enabled ? "true" : "false") + ",";
    json += "\"winEffect\":" + String(config.alert_game_win_effect) + ",";
    json += "\"winSoundId\":" + String(config.win_sound_id) + ",";
    json += "\"winVolume\":" + String(config.win_volume) + ",";
    json += "\"broadcastDelay\":" + String(config.broadcast_delay_sec) + ",";
    json += "\"feedLagSec\":" + String(config.feed_lag_sec) + ",";
    json += "\"postGameDelayMin\":" + String(config.post_game_delay_min) + ",";
    json += "\"wledEnabled\":" + String(config.wled_enabled ? "true" : "false") + ",";
    json += "\"wledDevices\":[";
    for (int i = 0; i < MAX_WLED_DEVICES; i++) {
      if (i > 0) json += ",";
      const WledDeviceConfig &d = config.wled_devices[i];
      json += "{\"enabled\":" + String(d.enabled ? "true" : "false") + ",";
      json += "\"name\":\"" + jsonEscape(String(d.name)) + "\",";
      json += "\"host\":\"" + jsonEscape(String(d.host)) + "\",";
      json += "\"mode\":" + String(d.mode) + ",";
      json += "\"eventsOnly\":" + String(d.events_only ? "true" : "false") + ",";
      json += "\"startLed\":" + String(d.start_led) + ",";
      json += "\"ledCount\":" + String(d.led_count) + ",";
      json += "\"segmentId\":" + String(d.segment_id) + ",";
      json += "\"presetId\":" + String(d.preset_id) + "}";
    }
    json += "],";
    json += "\"soundNames\":[";
    for (int i = 0; i < 4; i++) {
      if (i > 0) json += ",";
      json += "\"" + jsonEscape(String(config.sound_names[i])) + "\"";
    }
    json += "],";
    json += "\"ntfyEnabled\":" + String(config.ntfy_enabled ? "true" : "false") + ",";
    json += "\"ntfyTopic\":\"" + jsonEscape(String(config.ntfy_topic)) + "\",";
    json += "\"askBeforeGame\":" + String(config.ask_before_game ? "true" : "false") + ",";
    json += "\"otaBetaChannel\":" + String(config.ota_beta_channel ? "true" : "false") + ",";
    json += "\"animSpeed\":[";
    for (int i = 0; i < ANIM_SPEED_COUNT; i++) {
      if (i > 0) json += ",";
      json += String(config.anim_speed[i]);
    }
    json += "],";
    json += "\"ssid\":\"" + jsonEscape(String(config.wifi_ssid)) + "\",";
    json += "\"hasPass\":" + String(strlen(config.wifi_pass) > 0 ? "true" : "false") + ",";
    json += "\"apPass\":\"" + jsonEscape(String(config.ap_password)) + "\"";
    json += "}";
    server.send(200, "application/json", json);
  });

  // REST API: Config POST
  server.on("/api/config", HTTP_POST, []() {
    if (!server.hasArg("plain")) {
      server.send(400, "text/plain", "Bad Request");
      return;
    }
    String body = server.arg("plain");
    bool wifiConfigured = false;
    String sVal;
    long iVal;
    bool bVal;

    if (jsonExtractString(body, "deviceName", sVal)) {
      sVal.trim();
      if (sVal.length() > 0) safeStrCopy(config.device_name, sVal.c_str(), sizeof(config.device_name));
    }

    if (jsonExtractString(body, "team", sVal) && sVal.length() > 0) {
      if (strcmp(config.primary_team, sVal.c_str()) != 0) {
        safeStrCopy(config.primary_team, sVal.c_str(), sizeof(config.primary_team));
        cheerTeam[0] = '\0';
        const TeamData* tmPtr = findTeam(config.primary_team);
        leds.setTeam(tmPtr);
        display.setTeam(tmPtr);
        nhl.setTeam(config.primary_team);
      }
    }

    if (jsonExtractBool(body, "hwLights", bVal)) config.hw_lights_enabled = bVal;
    if (jsonExtractBool(body, "hwSpeaker", bVal)) config.hw_speaker_enabled = bVal;
    if (jsonExtractBool(body, "hwDisplay", bVal)) config.hw_display_enabled = bVal;
    if (jsonExtractInt(body, "displayRotation", iVal)) config.display_rotation = (uint8_t)constrain(iVal, 0, 3);
    if (jsonExtractBool(body, "displayMirror", bVal)) config.display_mirror = bVal;
    if (jsonExtractInt(body, "displayBrightness", iVal)) config.display_brightness = (uint8_t)constrain(iVal, 20, 255);
    if (jsonExtractInt(body, "displaySleepPolicy", iVal)) config.display_sleep_policy = (uint8_t)constrain(iVal, 0, 3);
    if (jsonExtractInt(body, "displayQuietStart", iVal)) config.display_quiet_start = (uint8_t)constrain(iVal, 0, 23);
    if (jsonExtractInt(body, "displayQuietEnd", iVal)) config.display_quiet_end = (uint8_t)constrain(iVal, 0, 23);
    if (jsonExtractBool(body, "displayManualOff", bVal)) config.display_manual_off = bVal;
    if (jsonExtractInt(body, "tzOffsetMin", iVal)) {
      int16_t tz = (int16_t)constrain(iVal, -720, 840);
      if (tz != config.tz_offset_min) {
        config.tz_offset_min = tz;
        if (!isApMode && WiFi.status() == WL_CONNECTED) applyTimezoneConfig();
      }
    }

    if (jsonExtractInt(body, "ledLayout", iVal)) config.led_layout = (uint8_t)constrain(iVal, 0, 4);
    if (jsonExtractInt(body, "ringLeds", iVal)) config.ring_leds = (uint16_t)constrain(iVal, 4, 120);
    if (jsonExtractInt(body, "stripLeds", iVal)) config.strip_leds = (uint16_t)constrain(iVal, 2, 60);
    if (jsonExtractInt(body, "spiralLeds", iVal)) config.spiral_leds = (uint16_t)constrain(iVal, 4, 240);
    if (jsonExtractInt(body, "spiralTurns", iVal)) config.spiral_turns = (uint8_t)constrain(iVal, 1, 12);
    if (jsonExtractBool(body, "ringFirst", bVal)) config.led_ring_first = bVal;
    if (jsonExtractInt(body, "ringOffset", iVal)) config.led_ring_offset = (uint16_t)max(0L, iVal);
    if (jsonExtractBool(body, "ledReverse", bVal)) config.led_reverse = bVal;
    if (jsonExtractInt(body, "stripOffset", iVal)) config.led_strip_offset = (uint8_t)(iVal & 0x03);
    if (jsonExtractBool(body, "stripReverse", bVal)) config.led_strip_reverse = bVal;
    if (jsonExtractBool(body, "stripSerpentine", bVal)) config.led_strip_serpentine = bVal;
    if (jsonExtractBool(body, "verticalFlip", bVal)) config.led_vertical_flip = bVal;
    parseStripMappingJson(body, config);
    if (jsonExtractInt(body, "idleEffect", iVal)) config.idle_effect = (uint8_t)constrain(iVal, 0, 11);

    if (jsonExtractInt(body, "brightness", iVal)) config.brightness = (uint8_t)constrain(iVal, 5, 255);
    if (jsonExtractInt(body, "volume", iVal)) {
      config.volume_index = (uint8_t)constrain(iVal, 0, 5);
      audio.setVolumeIndex(config.volume_index);
    }
    if (jsonExtractInt(body, "hornDuration", iVal)) config.celebration_sec = (uint8_t)constrain(iVal, 5, 30);
    if (jsonExtractInt(body, "effectStyle", iVal)) config.effect_style = (uint8_t)constrain(iVal, 0, 7);
    if (jsonExtractBool(body, "goalClassicRed", bVal)) config.goal_classic_red = bVal;
    if (jsonExtractInt(body, "beaconProfile", iVal)) config.beacon_profile = (uint8_t)constrain(iVal, 0, 2);
    if (jsonExtractBool(body, "beaconDual", bVal)) config.beacon_dual = bVal;
    if (jsonExtractBool(body, "goalLightsEnabled", bVal)) config.goal_lights_enabled = bVal;
    if (jsonExtractBool(body, "goalDisplayEnabled", bVal)) config.goal_display_enabled = bVal;
    if (jsonExtractInt(body, "goalSoundId", iVal)) config.goal_sound_id = (uint8_t)constrain(iVal, 0, 13);
    if (jsonExtractInt(body, "goalVolume", iVal)) config.goal_volume = (uint8_t)constrain(iVal, 0, 5);

    if (jsonExtractBool(body, "alertOpponent", bVal)) config.alert_opponent_goal = bVal;
    if (jsonExtractBool(body, "oppLightsEnabled", bVal)) config.opp_lights_enabled = bVal;
    if (jsonExtractBool(body, "oppDisplayEnabled", bVal)) config.opp_display_enabled = bVal;
    if (jsonExtractInt(body, "oppEffect", iVal)) config.opp_effect = (uint8_t)constrain(iVal, 0, 8);
    if (jsonExtractInt(body, "oppColor", iVal)) config.alert_opponent_color = (uint8_t)constrain(iVal, 0, 1);
    if (jsonExtractInt(body, "oppSoundId", iVal)) config.opp_sound_id = (uint8_t)constrain(iVal, 0, 13);
    else if (jsonExtractBool(body, "alertOpponentSound", bVal)) config.opp_sound_id = bVal ? 7 : 0;
    if (jsonExtractInt(body, "oppVolume", iVal)) config.opp_volume = (uint8_t)constrain(iVal, 0, 5);
    config.alert_opponent_sound = (config.opp_sound_id != 0);

    if (jsonExtractBool(body, "alertPowerPlay", bVal)) config.alert_power_play = bVal;
    if (jsonExtractBool(body, "ppLightsEnabled", bVal)) config.pp_lights_enabled = bVal;
    if (jsonExtractBool(body, "ppDisplayEnabled", bVal)) config.pp_display_enabled = bVal;
    if (jsonExtractInt(body, "ppEffect", iVal)) config.pp_effect = (uint8_t)constrain(iVal, 0, 8);
    if (jsonExtractInt(body, "ppColor", iVal)) config.alert_power_play_color = (uint8_t)constrain(iVal, 0, 1);
    if (jsonExtractInt(body, "ppSoundId", iVal)) config.pp_sound_id = (uint8_t)constrain(iVal, 0, 13);
    else if (jsonExtractBool(body, "alertPowerPlaySound", bVal)) config.pp_sound_id = bVal ? 4 : 0;
    if (jsonExtractInt(body, "ppVolume", iVal)) config.pp_volume = (uint8_t)constrain(iVal, 0, 5);
    config.alert_power_play_sound = (config.pp_sound_id != 0);

    if (jsonExtractBool(body, "alertBuzzer", bVal)) config.alert_period_buzzer = bVal;
    if (jsonExtractBool(body, "buzzerLightsEnabled", bVal)) config.buzzer_lights_enabled = bVal;
    if (jsonExtractBool(body, "buzzerDisplayEnabled", bVal)) config.buzzer_display_enabled = bVal;
    if (jsonExtractInt(body, "buzzerEffect", iVal)) config.buzzer_effect = (uint8_t)constrain(iVal, 0, 8);
    if (jsonExtractInt(body, "buzzerColor", iVal)) config.alert_period_buzzer_color = (uint8_t)constrain(iVal, 0, 1);
    if (jsonExtractInt(body, "buzzerSoundId", iVal)) config.buzzer_sound_id = (uint8_t)constrain(iVal, 0, 13);
    else if (jsonExtractBool(body, "alertBuzzerSound", bVal)) config.buzzer_sound_id = bVal ? 5 : 0;
    if (jsonExtractInt(body, "buzzerVolume", iVal)) config.buzzer_volume = (uint8_t)constrain(iVal, 0, 5);
    config.alert_period_buzzer_sound = (config.buzzer_sound_id != 0);

    if (jsonExtractBool(body, "alertIntermission", bVal)) config.alert_intermission = bVal;
    if (jsonExtractInt(body, "intermStyle", iVal)) config.alert_intermission_style = (uint8_t)constrain(iVal, 0, 2);
    if (jsonExtractBool(body, "intermDisplayEnabled", bVal)) config.intermission_display_enabled = bVal;
    if (jsonExtractInt(body, "intermSoundId", iVal)) config.intermission_sound_id = (uint8_t)constrain(iVal, 0, 13);
    if (jsonExtractInt(body, "intermVolume", iVal)) config.intermission_volume = (uint8_t)constrain(iVal, 0, 5);

    if (jsonExtractBool(body, "alertWin", bVal)) config.alert_game_win = bVal;
    if (jsonExtractBool(body, "winLightsEnabled", bVal)) config.win_lights_enabled = bVal;
    if (jsonExtractBool(body, "winDisplayEnabled", bVal)) config.win_display_enabled = bVal;
    if (jsonExtractInt(body, "winEffect", iVal)) config.alert_game_win_effect = (uint8_t)constrain(iVal, 0, 8);
    if (jsonExtractInt(body, "winSoundId", iVal)) config.win_sound_id = (uint8_t)constrain(iVal, 0, 13);
    else if (jsonExtractBool(body, "alertWinSound", bVal)) config.win_sound_id = bVal ? 6 : 0;
    if (jsonExtractInt(body, "winVolume", iVal)) config.win_volume = (uint8_t)constrain(iVal, 0, 5);
    config.alert_game_win_sound = (config.win_sound_id != 0);

    if (jsonExtractInt(body, "broadcastDelay", iVal)) {
      config.broadcast_delay_sec = (uint16_t)constrain(iVal, 0, 180);
      nhl.setBroadcastDelay(config.broadcast_delay_sec);
      lastDelayCalibratedMillis = millis();
    }
    if (jsonExtractInt(body, "feedLagSec", iVal)) config.feed_lag_sec = (uint8_t)constrain(iVal, 0, 25);
    if (jsonExtractInt(body, "postGameDelayMin", iVal)) {
      config.post_game_delay_min = (uint8_t)constrain(iVal, 0, 60);
      nhl.setPostGameDelayMin(config.post_game_delay_min);
    }
    if (jsonExtractBool(body, "wledEnabled", bVal)) config.wled_enabled = bVal;
    parseWledDevicesJson(body, config);
    parseSoundNamesJson(body, config);
    if (jsonExtractBool(body, "ntfyEnabled", bVal)) config.ntfy_enabled = bVal;
    if (jsonExtractString(body, "ntfyTopic", sVal)) {
      sVal.trim();
      while (sVal.startsWith("/")) sVal.remove(0, 1);
      safeStrCopy(config.ntfy_topic, sVal.c_str(), sizeof(config.ntfy_topic));
    }
    if (jsonExtractBool(body, "askBeforeGame", bVal)) {
      if (config.ask_before_game != bVal) {
        config.ask_before_game = bVal;
        gameArmed = !bVal;
        syncMuteAndStandbyOutputs();
      }
    }

    parseAnimSpeedJson(body, config);
    if (jsonExtractBool(body, "otaBetaChannel", bVal)) {
      if (config.ota_beta_channel != bVal) {
        config.ota_beta_channel = bVal;
        otaCheckRequested = true;
      }
    }

    if (jsonExtractString(body, "ssid", sVal)) {
      sVal.trim();
      if (sVal.length() > 0) {
        if (strcmp(config.wifi_ssid, sVal.c_str()) != 0) {
          wifiConfigured = true;
        }
        safeStrCopy(config.wifi_ssid, sVal.c_str(), sizeof(config.wifi_ssid));
      }
    }

    if (jsonExtractString(body, "pass", sVal)) {
      if (sVal.length() > 0) {
        if (strcmp(config.wifi_pass, sVal.c_str()) != 0) {
          wifiConfigured = true;
        }
        safeStrCopy(config.wifi_pass, sVal.c_str(), sizeof(config.wifi_pass));
      }
    }

    if (jsonExtractString(body, "apPass", sVal)) {
      sVal.trim();
      safeStrCopy(config.ap_password, sVal.c_str(), sizeof(config.ap_password));
    }

    clampGeometryConfig(config);

    // Sync live intermission state immediately with updated toggle
    GameStatus gs;
    nhl.getStatusCopy(gs);
    leds.setIntermissionActive(config.alert_intermission && gs.inIntermission);

    // Exit alignment preview mode if active and apply saved geometry
    if (leds.getMode() == LED_ALIGN_TEST) {
      leds.setAlignmentMode(false);
    }
    leds.configure(config);
    display.configure(config);
    display.setPolicySleep(evaluateDisplayPolicySleep(gs));
    saveConfiguration();
    eventLog.log("[CONFIG] Saved (layout=%u, delay=%us, ch=%s)",
                 config.led_layout, config.broadcast_delay_sec,
                 config.ota_beta_channel ? "beta" : "stable");

    bool shouldRestart = (isApMode && strlen(config.wifi_ssid) > 0) || wifiConfigured;
    if (shouldRestart) {
      scheduledRestartTime = millis() + 1500;
      Serial.printf("[Config] Wi-Fi settings saved. Rebooting in 1.5s to connect to '%s'...\n", config.wifi_ssid);
      server.send(200, "application/json", "{\"success\":true,\"restart\":true}");
    } else {
      server.send(200, "application/json", "{\"success\":true,\"restart\":false}");
    }
  });

  // REST API: Quick Levels & Team Instant Adjustment (with fixed NVS open/close!)
  server.on("/api/quick-set", HTTP_POST, []() {
    if (!server.hasArg("plain")) {
      server.send(400, "text/plain", "Bad Request");
      return;
    }
    String body = server.arg("plain");
    long iVal;
    String sVal;
    bool bVal;

    prefs.begin("goallight", false);

    if (jsonExtractInt(body, "brightness", iVal)) {
      config.brightness = (uint8_t)constrain(iVal, 5, 255);
      leds.setBrightness(config.brightness);
      prefs.putUChar("bright", config.brightness);
    }

    if (jsonExtractInt(body, "displayBrightness", iVal)) {
      config.display_brightness = (uint8_t)constrain(iVal, 20, 255);
      display.configure(config);
      prefs.putUChar("disp_bri", config.display_brightness);
    }

    if (jsonExtractInt(body, "displayRotation", iVal)) {
      config.display_rotation = (uint8_t)constrain(iVal, 0, 3);
      display.configure(config);
      prefs.putUChar("disp_rot", config.display_rotation);
    }

    if (jsonExtractBool(body, "displayMirror", bVal)) {
      config.display_mirror = bVal;
      display.configure(config);
      prefs.putBool("disp_mir", config.display_mirror);
    }

    if (jsonExtractInt(body, "volume", iVal)) {
      config.volume_index = (uint8_t)constrain(iVal, 0, 5);
      audio.setVolumeIndex(config.volume_index);
      prefs.putUChar("vol", config.volume_index);
    }

    if (jsonExtractInt(body, "broadcastDelay", iVal)) {
      config.broadcast_delay_sec = (uint16_t)constrain(iVal, 0, 180);
      nhl.setBroadcastDelay(config.broadcast_delay_sec);
      lastDelayCalibratedMillis = millis();
      prefs.putUShort("b_delay", config.broadcast_delay_sec);
      eventLog.log("[USER] Delay set to %ds", config.broadcast_delay_sec);
    }

    if (jsonExtractInt(body, "feedLagSec", iVal)) {
      config.feed_lag_sec = (uint8_t)constrain(iVal, 0, 25);
      prefs.putUChar("feed_lag", config.feed_lag_sec);
      eventLog.log("[USER] Feed lag set to %us", config.feed_lag_sec);
    }

    if (jsonExtractString(body, "team", sVal) && sVal.length() > 0) {
      if (strcmp(config.primary_team, sVal.c_str()) != 0) {
        safeStrCopy(config.primary_team, sVal.c_str(), sizeof(config.primary_team));
        const TeamData* tmPtr = findTeam(config.primary_team);
        leds.setTeam(tmPtr);
        display.setTeam(tmPtr);
        nhl.setTeam(config.primary_team);
        prefs.putString("team", config.primary_team);
        eventLog.log("[USER] Team switched to %s", config.primary_team);
      }
    }

    prefs.end();

    if (jsonExtractBool(body, "chirp", bVal) && bVal && config.hw_speaker_enabled) {
      audio.playChirp();
    }

    server.send(200, "application/json", "{\"success\":true}");
  });

  // REST API: Live Visual LED Alignment Test & Preview
  server.on("/api/led-align", HTTP_POST, []() {
    if (!server.hasArg("plain")) {
      server.send(400, "text/plain", "Bad Request");
      return;
    }
    String body = server.arg("plain");
    bool active = true;
    long subMode = 0;
    long alignStrip = -1;
    long iVal;
    bool bVal;

    jsonExtractBool(body, "active", active);
    if (jsonExtractInt(body, "subMode", iVal)) subMode = constrain(iVal, 0, 2);
    if (jsonExtractInt(body, "alignStrip", iVal)) alignStrip = constrain(iVal, -1, 3);

    if (!active) {
      leds.configure(config);
      leds.setAlignmentMode(false);
      server.send(200, "application/json", "{\"success\":true,\"active\":false}");
      return;
    }

    SystemConfig preview = config;
    if (jsonExtractInt(body, "ledLayout", iVal)) preview.led_layout = (uint8_t)constrain(iVal, 0, 4);
    if (jsonExtractInt(body, "ringLeds", iVal)) preview.ring_leds = (uint16_t)constrain(iVal, 4, 120);
    if (jsonExtractInt(body, "stripLeds", iVal)) preview.strip_leds = (uint16_t)constrain(iVal, 2, 60);
    if (jsonExtractInt(body, "spiralLeds", iVal)) preview.spiral_leds = (uint16_t)constrain(iVal, 4, 240);
    if (jsonExtractInt(body, "spiralTurns", iVal)) preview.spiral_turns = (uint8_t)constrain(iVal, 1, 12);
    if (jsonExtractBool(body, "ringFirst", bVal)) preview.led_ring_first = bVal;
    if (jsonExtractInt(body, "ringOffset", iVal)) preview.led_ring_offset = (uint16_t)max(0L, iVal);
    if (jsonExtractBool(body, "ledReverse", bVal)) preview.led_reverse = bVal;
    if (jsonExtractInt(body, "stripOffset", iVal)) preview.led_strip_offset = (uint8_t)(iVal & 0x03);
    if (jsonExtractBool(body, "stripReverse", bVal)) preview.led_strip_reverse = bVal;
    if (jsonExtractBool(body, "stripSerpentine", bVal)) preview.led_strip_serpentine = bVal;
    if (jsonExtractBool(body, "verticalFlip", bVal)) preview.led_vertical_flip = bVal;
    parseStripMappingJson(body, preview);
    clampGeometryConfig(preview);

    leds.previewGeometry(preview);
    leds.setAlignmentMode(true, (uint8_t)subMode, (int8_t)alignStrip);
    server.send(200, "application/json", "{\"success\":true,\"active\":true}");
  });

  // REST API: Dedicated Graceful Reboot
  server.on("/api/reboot", HTTP_POST, []() {
    eventLog.log("[SYSTEM] Reboot requested via portal");
    server.send(200, "application/json", "{\"success\":true}");
    scheduledRestartTime = millis() + 600;
  });

  // REST API: Factory Reset (Wipe NVS & reboot into Captive Portal)
  server.on("/api/factory-reset", HTTP_POST, []() {
    eventLog.log("[SYSTEM] Factory reset requested");
    prefs.begin("goallight", false);
    prefs.clear();
    prefs.end();
    server.send(200, "application/json", "{\"success\":true}");
    scheduledRestartTime = millis() + 600;
  });

  // REST API: Trigger immediate NHL API poll on Core 0
  server.on("/api/nhl-poll", HTTP_POST, []() {
    nhl.requestImmediatePoll();
    eventLog.log("[USER] Immediate NHL poll requested");
    server.send(200, "application/json", "{\"success\":true}");
  });

  // REST API: Granular Per-Game Mute (Audio / Lights / Display)
  server.on("/api/game-mute", HTTP_POST, []() {
    if (!server.hasArg("plain")) {
      server.send(400, "text/plain", "Bad Request");
      return;
    }
    String body = server.arg("plain");
    GameStatus gs;
    UpcomingGame up;
    nhl.getStatusCopy(gs);
    nhl.getUpcomingCopy(up);
    checkGameMuteAutoClear(gs);

    bool bVal;
    if (jsonExtractBool(body, "clear", bVal) && bVal) {
      gameMuteMask = 0;
    } else if (jsonExtractBool(body, "all", bVal)) {
      if (bVal) {
        gameMuteMask = 0;
        if (config.hw_speaker_enabled) gameMuteMask |= MUTE_AUDIO;
        if (config.hw_lights_enabled)  gameMuteMask |= MUTE_LIGHTS;
        if (config.hw_display_enabled) gameMuteMask |= MUTE_DISPLAY;
      } else {
        gameMuteMask = 0;
      }
    } else {
      if (jsonExtractBool(body, "audio", bVal)) {
        if (bVal) gameMuteMask |= MUTE_AUDIO; else gameMuteMask &= ~MUTE_AUDIO;
      }
      if (jsonExtractBool(body, "lights", bVal)) {
        if (bVal) gameMuteMask |= MUTE_LIGHTS; else gameMuteMask &= ~MUTE_LIGHTS;
      }
      if (jsonExtractBool(body, "display", bVal)) {
        if (bVal) gameMuteMask |= MUTE_DISPLAY; else gameMuteMask &= ~MUTE_DISPLAY;
      }
    }

    if (gameMuteMask != 0) {
      mutedGameId = (gs.gameId != 0) ? gs.gameId : (up.valid ? up.gameId : 0);
    } else {
      mutedGameId = 0;
    }
    if (isGameAudioMuted()) audio.stop();
    leds.setGameMuted(isGameLightsMuted());
    display.setGameMuted(isGameDisplayMuted());
    eventLog.log("[MUTE] Game %d mask=0x%02X (audio=%d lights=%d display=%d)",
                 mutedGameId, gameMuteMask, isGameAudioMuted(), isGameLightsMuted(), isGameDisplayMuted());
    server.send(200, "application/json", "{\"success\":true,\"gameMute\":" + buildGameMuteJson() + "}");
  });

  // REST API: "I Just Saw the Goal on TV!" Smart Feed-Lag / Delay Calibration
  server.on("/api/sync-saw-goal", HTTP_POST, []() {
    GameStatus gs;
    nhl.getStatusCopy(gs);
    unsigned long now = millis();
    if (gs.lastGoalDetectedMillis == 0 || (now - gs.lastGoalDetectedMillis) > 240000UL) {
      server.send(200, "application/json", "{\"success\":false,\"message\":\"No recent goal detected in the last 4 minutes.\"}");
      return;
    }
    long seenSec = (long)((now - gs.lastGoalDetectedMillis + 500UL) / 1000UL);
    bool recentCal = (lastDelayCalibratedMillis > 0 && (now - lastDelayCalibratedMillis) < 21600000UL && config.broadcast_delay_sec > 0);

    prefs.begin("goallight", false);
    if (recentCal && seenSec <= (long)config.broadcast_delay_sec) {
      long obsLag = (long)config.broadcast_delay_sec - seenSec - (long)max(0, gs.lastGoalCacheAge);
      if (obsLag >= 0 && obsLag <= 25) {
        config.feed_lag_sec = (uint8_t)constrain(((int)config.feed_lag_sec + (int)obsLag + 1) / 2, 0, 25);
        prefs.putUChar("feed_lag", config.feed_lag_sec);
        prefs.end();
        eventLog.log("[SYNC] Goal tap tuned feed lag -> %us (delay kept %us)", config.feed_lag_sec, config.broadcast_delay_sec);
        String msg = "Tuned API feed lag to " + String(config.feed_lag_sec) + "s (keeps " + String(config.broadcast_delay_sec) + "s TV delay)";
        server.send(200, "application/json",
                    "{\"success\":true,\"mode\":\"lag\",\"broadcastDelay\":" + String(config.broadcast_delay_sec) +
                    ",\"feedLagSec\":" + String(config.feed_lag_sec) + ",\"message\":\"" + msg + "\"}");
        return;
      }
    }

    uint16_t newD = (uint16_t)constrain(seenSec + (long)config.feed_lag_sec + (long)max(0, gs.lastGoalCacheAge), 0L, 180L);
    config.broadcast_delay_sec = newD;
    nhl.setBroadcastDelay(newD);
    lastDelayCalibratedMillis = now;
    prefs.putUShort("b_delay", newD);
    prefs.end();
    eventLog.log("[SYNC] Goal tap calibrated delay -> %us (seen %lds + lag %us + cache %ds)",
                 newD, seenSec, config.feed_lag_sec, gs.lastGoalCacheAge);
    String msg = "TV delay calibrated to " + String(newD) + "s from goal!";
    server.send(200, "application/json",
                "{\"success\":true,\"mode\":\"delay\",\"broadcastDelay\":" + String(newD) +
                ",\"feedLagSec\":" + String(config.feed_lag_sec) + ",\"message\":\"" + msg + "\"}");
  });

  // REST API: OTA Release Check State (GET cached / POST trigger fresh check & optional channel update)
  server.on("/api/update-check", HTTP_GET, []() {
    server.send(200, "application/json", buildOtaStateJson());
  });

  server.on("/api/update-check", HTTP_POST, []() {
    if (server.hasArg("plain")) {
      bool bVal;
      if (jsonExtractBool(server.arg("plain"), "beta", bVal)) {
        if (config.ota_beta_channel != bVal) {
          config.ota_beta_channel = bVal;
          prefs.begin("goallight", false);
          prefs.putBool("ota_beta", config.ota_beta_channel);
          prefs.end();
          eventLog.log("[OTA] Channel switched to %s", bVal ? "beta" : "stable");
        }
      }
    }
    portENTER_CRITICAL(&otaCheckMux);
    otaCheckState.checking = true;
    otaCheckState.updateAvailable = false;
    otaCheckState.stableRollbackAvailable = false;
    portEXIT_CRITICAL(&otaCheckMux);
    otaCheckRequested = true;
    server.send(200, "application/json", "{\"success\":true,\"checking\":true}");
  });

  // REST API: Verbose Diagnostics Log (supports ?since=<seq>&format=json)
  server.on("/api/logs", HTTP_GET, []() {
    uint32_t sinceSeq = server.hasArg("since") ? (uint32_t)strtoul(server.arg("since").c_str(), nullptr, 10) : 0;
    if (server.hasArg("format") && server.arg("format") == "json") {
      uint32_t lastSeq = 0;
      String logsJson = eventLog.getJsonSince(sinceSeq, lastSeq);
      String out = "{\"lastSeq\":" + String(lastSeq) + ",\"logs\":" + logsJson + "}";
      server.send(200, "application/json", out);
    } else {
      server.send(200, "text/plain", eventLog.getText(sinceSeq));
    }
  });

  // REST API: Unified Live Telemetry & Incremental Log Cursor Stream (?since=<seq>)
  server.on("/api/telemetry", HTTP_GET, []() {
    uint32_t sinceSeq = server.hasArg("since") ? (uint32_t)strtoul(server.arg("since").c_str(), nullptr, 10) : 0;
    unsigned long now = millis();
    GameStatus gs;
    nhl.getStatusCopy(gs);

    char hostSlug[33];
    generateHostname(config.device_name, hostSlug, sizeof(hostSlug));
    uint32_t lastSeq = 0;
    String logsJson = eventLog.getJsonSince(sinceSeq, lastSeq);

    auto pendingRemMs = [now](unsigned long target) -> long {
      return (target > 0) ? (long)(target > now ? (target - now) : 0) : -1L;
    };

    ensureFlashMetrics();
    String json = "{";
    json += "\"system\":{";
    json += "\"version\":\"" + String(FIRMWARE_VERSION) + "\",";
    json += "\"uptimeSec\":" + String(now / 1000UL) + ",";
    json += "\"freeHeap\":" + String(ESP.getFreeHeap()) + ",";
    json += "\"minFreeHeap\":" + String(ESP.getMinFreeHeap()) + ",";
    json += "\"sketchBytes\":" + String(cachedSketchBytes) + ",";
    json += "\"otaSlotBytes\":" + String(cachedOtaSlotBytes) + ",";
    json += "\"partitionScheme\":\"" + String(getPartitionSchemeName()) + "\",";
    json += "\"connected\":" + String(WiFi.status() == WL_CONNECTED ? "true" : "false") + ",";
    json += "\"isApMode\":" + String(isApMode ? "true" : "false") + ",";
    json += "\"ssid\":\"" + jsonEscape(String(config.wifi_ssid)) + "\",";
    json += "\"ip\":\"" + String(isApMode ? "192.168.4.1" : WiFi.localIP().toString()) + "\",";
    json += "\"rssi\":" + String(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0) + ",";
    json += "\"hostname\":\"" + jsonEscape(String(hostSlug)) + ".local\",";
    json += "\"deviceName\":\"" + jsonEscape(String(config.device_name)) + "\",";
    json += "\"team\":\"" + jsonEscape(String(getActiveTeamAbbrev())) + "\",";
    json += "\"primaryTeam\":\"" + jsonEscape(String(config.primary_team)) + "\",";
    json += "\"cheerOverride\":" + String(cheerTeam[0] != '\0' ? "true" : "false") + ",";
    json += "\"armed\":" + String(gameArmed ? "true" : "false") + ",";
    json += "\"askBeforeGame\":" + String(config.ask_before_game ? "true" : "false") + ",";
    json += "\"ntfyEnabled\":" + String(config.ntfy_enabled ? "true" : "false") + ",";
    json += "\"customHorn\":" + String(audio.hasCustomHorn() ? "true" : "false") + ",";
    json += "\"ledLayout\":" + String(config.led_layout) + ",";
    json += "\"numLeds\":" + String(config.num_leds) + ",";
    json += "\"ledMode\":\"" + String(leds.getModeName()) + "\",";
    json += "\"displayManualOff\":" + String(config.display_manual_off ? "true" : "false") + ",";
    json += "\"displaySleeping\":" + String(display.isSleeping() ? "true" : "false") + ",";
    json += "\"audioPlaying\":" + String(audio.isAudioPlaying() ? "true" : "false") + ",";
    json += "\"audioTrack\":" + String(audio.getCurrentTrack());
    json += "},";
    json += "\"game\":" + buildGameStatusJson(gs) + ",";
    json += "\"gameMute\":" + buildGameMuteJson() + ",";
    json += "\"pending\":{";
    json += "\"goalMs\":" + String(pendingRemMs(pendingGoalCelebrationTime)) + ",";
    json += "\"opponentMs\":" + String(pendingRemMs(pendingOpponentGoalTime)) + ",";
    json += "\"powerPlayMs\":" + String(pendingRemMs(pendingPowerPlayTime)) + ",";
    json += "\"periodMs\":" + String(pendingRemMs(pendingPeriodActionTime)) + ",";
    json += "\"intermissionMs\":" + String(pendingIntermissionScheduled ? pendingRemMs(pendingIntermissionTime) : -1L) + ",";
    json += "\"intermissionTarget\":" + String(pendingIntermissionTarget ? "true" : "false");
    json += "},";
    json += "\"ota\":" + buildOtaStateJson() + ",";
    json += "\"lastSeq\":" + String(lastSeq) + ",";
    json += "\"logs\":" + logsJson;
    json += "}";
    server.send(200, "application/json", json);
  });

  // REST API: Test Celebration & Events
  server.on("/api/test", HTTP_POST, []() {
    bool horn = true;
    bool light = true;
    bool useDisp = true;
    String eventType = "goal";
    long effectOverride = -1;
    uint8_t testSpeed = 0;
    long soundOverride = -1;
    uint8_t volOverride = 0;
    int8_t testBcnProf = -1;
    int8_t testBcnDual = -1;
    int8_t testGoalRed = -1;

    if (server.hasArg("plain")) {
      String body = server.arg("plain");
      bool bVal;
      long iVal;
      String sVal;
      if (jsonExtractBool(body, "horn", bVal)) horn = bVal;
      if (jsonExtractBool(body, "light", bVal)) light = bVal;
      if (jsonExtractBool(body, "display", bVal)) useDisp = bVal;
      if (jsonExtractString(body, "event", sVal)) eventType = sVal;
      if (jsonExtractInt(body, "effect", iVal)) effectOverride = constrain(iVal, 0, 8);
      if (jsonExtractInt(body, "speed", iVal)) testSpeed = (uint8_t)constrain(iVal, 25, 250);
      if (jsonExtractInt(body, "soundId", iVal)) soundOverride = constrain(iVal, 0, 13);
      if (jsonExtractInt(body, "volume", iVal)) volOverride = (uint8_t)constrain(iVal, 0, 5);
      if (jsonExtractInt(body, "beaconProfile", iVal)) testBcnProf = (int8_t)constrain(iVal, 0, 2);
      if (jsonExtractBool(body, "beaconDual", bVal)) testBcnDual = bVal ? 1 : 0;
      if (jsonExtractBool(body, "goalClassicRed", bVal)) testGoalRed = bVal ? 1 : 0;
    }

    if (eventType == "stop") {
      leds.returnToIdle();
      display.clearEvent();
      audio.stop();
      eventLog.log("[TEST] Stopped active celebration");
      server.send(200, "application/json", "{\"success\":true,\"stopped\":true}");
      return;
    }

    eventLog.log("[TEST] Event '%s' (fx=%ld, spd=%u, snd=%ld)", eventType.c_str(), effectOverride, testSpeed, soundOverride);

    if (eventType == "opponent") {
      uint8_t eff = (effectOverride >= 0) ? (uint8_t)constrain(effectOverride, 0, 8) : config.opp_effect;
      uint8_t snd = (soundOverride >= 0) ? (uint8_t)soundOverride : config.opp_sound_id;
      uint8_t vol = (volOverride > 0) ? volOverride : config.opp_volume;
      if (light && config.hw_lights_enabled) leds.setMode(LedEngine::eventEffectToMode(LED_OPPONENT_GOAL, eff), 4000, testSpeed, SPD_OPPONENT, 1);
      if (horn && snd > 0 && config.hw_speaker_enabled) audio.playSoundId(snd, 2500, vol);
      if (useDisp && config.hw_display_enabled) display.showEvent(DISP_EVENT_OPP, 4000, true);
    } else if (eventType == "powerplay") {
      uint8_t eff = (effectOverride >= 0) ? (uint8_t)constrain(effectOverride, 0, 8) : config.pp_effect;
      uint8_t snd = (soundOverride >= 0) ? (uint8_t)soundOverride : config.pp_sound_id;
      uint8_t vol = (volOverride > 0) ? volOverride : config.pp_volume;
      if (light && config.hw_lights_enabled) leds.setMode(LedEngine::eventEffectToMode(LED_POWER_PLAY, eff), 8000, testSpeed, SPD_POWERPLAY, 2);
      if (horn && snd > 0 && config.hw_speaker_enabled) audio.playSoundId(snd, 3500, vol);
      if (useDisp && config.hw_display_enabled) display.showEvent(DISP_EVENT_PP, 8000, true);
    } else if (eventType == "buzzer") {
      uint8_t eff = (effectOverride >= 0) ? (uint8_t)constrain(effectOverride, 0, 8) : config.buzzer_effect;
      uint8_t snd = (soundOverride >= 0) ? (uint8_t)soundOverride : config.buzzer_sound_id;
      uint8_t vol = (volOverride > 0) ? volOverride : config.buzzer_volume;
      if (light && config.hw_lights_enabled) leds.setMode(LedEngine::eventEffectToMode(LED_PERIOD_BUZZER, eff), 3000, testSpeed, SPD_BUZZER, 3);
      if (horn && snd > 0 && config.hw_speaker_enabled) audio.playSoundId(snd, 3000, vol);
      if (useDisp && config.hw_display_enabled) display.showEvent(DISP_EVENT_BUZZER, 3000, true);
    } else if (eventType == "win") {
      uint8_t eff = (effectOverride >= 0) ? (uint8_t)constrain(effectOverride, 0, 8) : config.alert_game_win_effect;
      uint8_t snd = (soundOverride >= 0) ? (uint8_t)soundOverride : config.win_sound_id;
      uint8_t vol = (volOverride > 0) ? volOverride : config.win_volume;
      if (light && config.hw_lights_enabled) leds.setMode(LedEngine::eventEffectToMode(LED_VICTORY_RAINBOW, eff), 20000, testSpeed, SPD_VICTORY, (eff == 0) ? -1 : 4);
      if (horn && snd > 0 && config.hw_speaker_enabled) audio.playSoundId(snd, 15000, vol);
      if (useDisp && config.hw_display_enabled) display.showEvent(DISP_EVENT_WIN, 20000, true);
    } else if (eventType == "intermission") {
      uint8_t snd = (soundOverride >= 0) ? (uint8_t)soundOverride : config.intermission_sound_id;
      uint8_t vol = (volOverride > 0) ? volOverride : config.intermission_volume;
      if (light && config.hw_lights_enabled) leds.setMode(LED_INTERMISSION, 10000, testSpeed, SPD_INTERMISSION, -1);
      if (horn && snd > 0 && config.hw_speaker_enabled) audio.playSoundId(snd, 3000, vol);
      if (useDisp && config.hw_display_enabled) display.showEvent(DISP_IDLE, 10000, true);
    } else {
      uint32_t durMs = (uint32_t)config.celebration_sec * 1000UL;
      uint8_t eff = (effectOverride >= 0) ? (uint8_t)constrain(effectOverride, 0, 7) : config.effect_style;
      uint8_t snd = (soundOverride >= 0) ? (uint8_t)soundOverride : config.goal_sound_id;
      uint8_t vol = (volOverride > 0) ? volOverride : config.goal_volume;
      if (horn && snd > 0 && config.hw_speaker_enabled) {
        audio.playSoundId(snd, durMs, vol);
      }
      if (light && config.hw_lights_enabled) {
        LedMode mode = LedEngine::goalStyleToMode(eff);
        leds.setMode(mode, durMs, testSpeed, -1, 0);
        leds.setGoalRedTestOverride(testGoalRed);
        if (mode == LED_BEACON_GOAL) {
          leds.setBeaconTestOverride(testBcnProf, testBcnDual);
        }
      }
      if (useDisp && config.hw_display_enabled) {
        display.showEvent(DISP_EVENT_GOAL, durMs, true);
      }
    }
    server.send(200, "application/json", "{\"success\":true}");
  });

  // REST API: Direct Software Display On/Off Toggle & WLED Device Test
  server.on("/api/display-power", HTTP_POST, []() {
    bool off = !config.display_manual_off;
    if (server.hasArg("plain")) {
      jsonExtractBool(server.arg("plain"), "off", off);
    } else if (server.hasArg("off")) {
      off = (server.arg("off") == "1" || server.arg("off") == "true");
    }
    config.display_manual_off = off;
    prefs.begin("goallight", false);
    prefs.putBool("disp_off", config.display_manual_off);
    prefs.end();
    GameStatus dGs;
    nhl.getStatusCopy(dGs);
    display.setPolicySleep(evaluateDisplayPolicySleep(dGs));
    eventLog.log("[DISP] Software power -> %s", config.display_manual_off ? "OFF (SLPIN)" : "ON");
    server.send(200, "application/json",
                "{\"success\":true,\"displayOff\":" + String(config.display_manual_off ? "true" : "false") +
                ",\"sleeping\":" + String(display.isSleeping() ? "true" : "false") + "}");
  });

  server.on("/api/wled-test", HTTP_POST, []() {
    long idx = 0;
    if (server.hasArg("idx")) idx = server.arg("idx").toInt();
    else if (server.hasArg("plain")) jsonExtractInt(server.arg("plain"), "idx", idx);
    idx = constrain(idx, 0L, (long)(MAX_WLED_DEVICES - 1));
    leds.testWledDevice((uint8_t)idx);
    eventLog.log("[WLED] Test sent to controller #%ld (%s)", idx + 1, config.wled_devices[idx].host);
    server.send(200, "application/json", "{\"success\":true}");
  });

  // REST API: Direct Hardware Bench Test (Speaker sounds + GC9A01 display patterns)
  server.on("/api/bench-test", HTTP_POST, []() {
    if (!server.hasArg("plain")) {
      server.send(400, "text/plain", "Bad Request");
      return;
    }
    String kind = "";
    jsonExtractString(server.arg("plain"), "type", kind);

    if (kind.startsWith("audio_")) {
      if (kind == "audio_stop") {
        audio.stop();
        server.send(200, "application/json", "{\"success\":true,\"message\":\"Audio stopped\"}");
        return;
      }
      if (audio.getVolumeIndex() == 0) {
        server.send(200, "application/json", "{\"success\":false,\"message\":\"Speaker volume is muted (Level 0)\"}");
        return;
      }
      if (kind == "audio_chirp") audio.playChirp();
      else if (kind == "audio_sweep") audio.play(TRACK_SWEEP, 3000);
      else if (kind == "audio_horn") audio.play(TRACK_TEST_HORN, 3500);
      else if (kind == "audio_buzzer") audio.play(TRACK_PERIOD_HORN, 2500);
      else if (kind == "audio_pp") audio.play(TRACK_GAME_START, 3500);
      else if (kind == "audio_opp") audio.play(TRACK_OPPONENT_BUZZ, 1500);
      else if (kind == "audio_win") audio.play(TRACK_WIN_FANFARE, 5000);
      eventLog.log("[BENCH] %s", kind.c_str());
      server.send(200, "application/json", "{\"success\":true,\"message\":\"Playing " + kind + "\"}");
      return;
    }

    if (kind == "disp_colors") display.showEvent(DISP_TEST_COLORS, 60000, true);
    else if (kind == "disp_align") display.showEvent(DISP_TEST_ALIGN, 60000, true);
    else if (kind == "disp_mock") display.showEvent(DISP_TEST_MOCK, 60000, true);
    else if (kind == "disp_goal") display.showEvent(DISP_EVENT_GOAL, 10000, true);
    else if (kind == "disp_sleep") display.showEvent(DISP_TEST_SLEEP, 30000, true);
    else display.clearEvent();

    eventLog.log("[BENCH] %s", kind.c_str());
    server.send(200, "application/json", "{\"success\":true,\"message\":\"Display -> " + kind + "\"}");
  });

  // REST API: Live Game & System Status
  server.on("/api/status", HTTP_GET, []() {
    GameStatus gs;
    UpcomingGame up;
    nhl.getStatusCopy(gs);
    nhl.getUpcomingCopy(up);

    char hostSlug[33];
    generateHostname(config.device_name, hostSlug, sizeof(hostSlug));
    ensureFlashMetrics();
    String json = "{";
    json += "\"system\":{";
    json += "\"connected\":" + String(WiFi.status() == WL_CONNECTED ? "true" : "false") + ",";
    json += "\"isApMode\":" + String(isApMode ? "true" : "false") + ",";
    json += "\"hostname\":\"" + jsonEscape(String(hostSlug)) + ".local\",";
    json += "\"deviceName\":\"" + jsonEscape(String(config.device_name)) + "\",";
    json += "\"team\":\"" + jsonEscape(String(getActiveTeamAbbrev())) + "\",";
    json += "\"primaryTeam\":\"" + jsonEscape(String(config.primary_team)) + "\",";
    json += "\"cheerOverride\":" + String(cheerTeam[0] != '\0' ? "true" : "false") + ",";
    json += "\"armed\":" + String(gameArmed ? "true" : "false") + ",";
    json += "\"askBeforeGame\":" + String(config.ask_before_game ? "true" : "false") + ",";
    json += "\"ntfyEnabled\":" + String(config.ntfy_enabled ? "true" : "false") + ",";
    json += "\"customHorn\":" + String(audio.hasCustomHorn() ? "true" : "false") + ",";
    json += "\"freeHeap\":" + String(ESP.getFreeHeap()) + ",";
    json += "\"minFreeHeap\":" + String(ESP.getMinFreeHeap()) + ",";
    json += "\"sketchBytes\":" + String(cachedSketchBytes) + ",";
    json += "\"otaSlotBytes\":" + String(cachedOtaSlotBytes) + ",";
    json += "\"partitionScheme\":\"" + String(getPartitionSchemeName()) + "\",";
    json += "\"uptimeSec\":" + String(millis() / 1000UL) + ",";
    json += "\"rssi\":" + String(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0) + ",";
    json += "\"ip\":\"" + String(isApMode ? "192.168.4.1" : WiFi.localIP().toString()) + "\",";
    json += "\"ledMode\":\"" + String(leds.getModeName()) + "\",";
    json += "\"displayManualOff\":" + String(config.display_manual_off ? "true" : "false") + ",";
    json += "\"displaySleeping\":" + String(display.isSleeping() ? "true" : "false") + ",";
    json += "\"audioPlaying\":" + String(audio.isAudioPlaying() ? "true" : "false") + ",";
    json += "\"version\":\"" + String(FIRMWARE_VERSION) + "\"";
    json += "},";
    json += "\"game\":" + buildGameStatusJson(gs) + ",";
    json += "\"gameMute\":" + buildGameMuteJson() + ",";
    json += "\"ota\":" + buildOtaStateJson() + ",";
    json += "\"upcoming\":{";
    json += "\"valid\":" + String(up.valid ? "true" : "false") + ",";
    json += "\"gameId\":" + String(up.gameId) + ",";
    json += "\"date\":\"" + jsonEscape(up.date) + "\",";
    json += "\"timeUTC\":\"" + jsonEscape(up.timeUTC) + "\",";
    json += "\"opponent\":\"" + jsonEscape(up.opponent) + "\",";
    json += "\"opponentName\":\"" + jsonEscape(up.opponentName) + "\",";
    json += "\"isHome\":" + String(up.isHome ? "true" : "false") + ",";
    json += "\"venue\":\"" + jsonEscape(up.venue) + "\",";
    json += "\"broadcasts\":\"" + jsonEscape(up.broadcasts) + "\",";
    json += "\"gameState\":\"" + jsonEscape(up.gameState) + "\"";
    json += "}}";
    server.send(200, "application/json", json);
  });

  // REST API: Manual OTA Firmware Upload
  server.on("/api/update", HTTP_POST, []() {
    server.sendHeader("Connection", "close");
    if (Update.hasError()) {
      if (Update.getError() == UPDATE_ERROR_SPACE) {
        server.send(500, "application/json", "{\"success\":false,\"error\":\"Firmware too large for 1.25 MB partition. Do a 1-time USB flash via the Web Flasher to upgrade to 1.9 MB Dual-OTA.\"}");
      } else {
        server.send(500, "application/json", "{\"success\":false,\"error\":\"OTA flashing failed. Ensure you selected firmware.bin, not merged.bin.\"}");
      }
      return;
    }
    server.send(200, "application/json", "{\"success\":true}");
    delay(1000);
    ESP.restart();
  }, []() {
    HTTPUpload& upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
      Serial.printf("[OTA] Manual upload started: %s\n", upload.filename.c_str());
      if (upload.filename.indexOf("merged") >= 0) {
        Serial.println("[OTA] Error: User selected merged.bin! Aborting OTA.");
        return;
      }
      if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
        Update.printError(Serial);
      }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
        Update.printError(Serial);
      }
    } else if (upload.status == UPLOAD_FILE_END) {
      if (Update.end(true)) {
        Serial.printf("[OTA] Manual upload success: %u bytes\n", upload.totalSize);
      } else {
        Update.printError(Serial);
      }
    }
  });

  // REST API: Cloud 1-Click OTA Initiator
  server.on("/api/ota-cloud", HTTP_POST, []() {
    String url = "https://revelrob.github.io/NHLGoalLight/builds/firmware.bin";
    if (server.hasArg("plain")) {
      String body = server.arg("plain");
      String parsedUrl;
      if (jsonExtractString(body, "url", parsedUrl) && parsedUrl.startsWith("http")) {
        url = parsedUrl;
      }
    }

    cloudOtaTargetUrl = url;
    otaProgress.inProgress = true;
    otaProgress.percent = 0;
    otaProgress.bytesWritten = 0;
    otaProgress.totalBytes = 0;
    otaProgress.success = false;
    otaProgress.failed = false;
    setOtaMessage("Initiating cloud OTA...");
    nhl.setPaused(true);

    server.send(200, "application/json", "{\"success\":true,\"message\":\"Cloud OTA started\"}");

    xTaskCreatePinnedToCore(cloudOtaTask, "CloudOtaTask", 12288, NULL, 1, NULL, 1);
  });

  // REST API: Real-Time OTA Progress Status
  server.on("/api/ota-status", HTTP_GET, []() {
    char msgSnap[96];
    portENTER_CRITICAL(&otaMux);
    safeStrCopy(msgSnap, otaProgress.message, sizeof(msgSnap));
    portEXIT_CRITICAL(&otaMux);

    String json = "{";
    json += "\"inProgress\":" + String(otaProgress.inProgress ? "true" : "false") + ",";
    json += "\"percent\":" + String(otaProgress.percent) + ",";
    json += "\"bytesWritten\":" + String(otaProgress.bytesWritten) + ",";
    json += "\"totalBytes\":" + String(otaProgress.totalBytes) + ",";
    json += "\"success\":" + String(otaProgress.success ? "true" : "false") + ",";
    json += "\"failed\":" + String(otaProgress.failed ? "true" : "false") + ",";
    json += "\"message\":\"" + jsonEscape(String(msgSnap)) + "\"";
    json += "}";
    server.send(200, "application/json", json);
  });

  // REST API: Sounds Library, Multi-Slot LittleFS Upload & Preview
  server.on("/api/sounds", HTTP_GET, []() {
    String j = "{";
    j += "\"fsReady\":" + String(audio.isFsReady() ? "true" : "false") + ",";
    j += "\"fsUsed\":" + String((unsigned long)audio.getFsUsedBytes()) + ",";
    j += "\"fsTotal\":" + String((unsigned long)audio.getFsTotalBytes()) + ",";
    j += "\"slots\":[";
    for (uint8_t s = 0; s < AudioEngine::MAX_CUSTOM_SLOTS; s++) {
      if (s > 0) j += ",";
      j += "{\"slot\":" + String(s) + ",\"soundId\":" + String(10 + s) + ",";
      j += "\"name\":\"" + jsonEscape(String(config.sound_names[s])) + "\",";
      j += "\"ready\":" + String(audio.hasSlot(s) ? "true" : "false") + ",";
      j += "\"sizeBytes\":" + String(audio.getSlotSize(s)) + ",";
      j += "\"durationMs\":" + String(audio.getSlotMs(s)) + ",";
      j += "\"sampleRate\":" + String(audio.getSlotRate(s)) + "}";
    }
    j += "]}";
    server.send(200, "application/json", j);
  });

  auto handleSoundUploadComplete = []() {
    audio.pauseFiles(false);
    if (hornUploadErr || !audio.hasSlot(hornUploadSlot)) {
      server.send(400, "application/json", "{\"success\":false,\"error\":\"Invalid or oversized ADPCM sound clip (or LittleFS full).\"}");
      return;
    }
    if (server.hasArg("name")) {
      String nm = server.arg("name");
      nm.trim();
      if (nm.length() > 0) {
        safeStrCopy(config.sound_names[hornUploadSlot], nm.c_str(), sizeof(config.sound_names[hornUploadSlot]));
        prefs.begin("goallight", false);
        char nk[12]; snprintf(nk, sizeof(nk), "snd_n%u", (unsigned)hornUploadSlot);
        prefs.putString(nk, config.sound_names[hornUploadSlot]);
        prefs.end();
      }
    }
    eventLog.log("[AUDIO] Sound slot %u saved (%u B, %.1fs)",
                 (unsigned)hornUploadSlot + 1,
                 (unsigned int)audio.getSlotSize(hornUploadSlot),
                 audio.getSlotMs(hornUploadSlot) / 1000.0f);
    server.send(200, "application/json",
                "{\"success\":true,\"slot\":" + String(hornUploadSlot) +
                ",\"soundId\":" + String(10 + hornUploadSlot) +
                ",\"sizeBytes\":" + String(audio.getSlotSize(hornUploadSlot)) +
                ",\"durationMs\":" + String(audio.getSlotMs(hornUploadSlot)) + "}");
  };

  auto handleSoundUploadChunk = []() {
    HTTPUpload& upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
      hornUploadSlot = server.hasArg("slot") ? (uint8_t)constrain(server.arg("slot").toInt(), 0, 3) : 0;
      hornUploadBytes = 0;
      hornUploadErr = false;
      audio.pauseFiles(true);
      if (!audio.isFsReady()) {
        hornUploadErr = true;
        return;
      }
      char tmpPath[20];
      snprintf(tmpPath, sizeof(tmpPath), "/snd_%u.tmp", (unsigned)hornUploadSlot);
      LittleFS.remove(tmpPath);
      hornUploadFile = LittleFS.open(tmpPath, "w");
      if (!hornUploadFile) hornUploadErr = true;
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      if (!hornUploadErr && hornUploadFile) {
        if (hornUploadBytes + upload.currentSize > AudioEngine::CUSTOM_HORN_MAX_BYTES) {
          hornUploadErr = true;
          hornUploadFile.close();
          char tmpPath[20];
          snprintf(tmpPath, sizeof(tmpPath), "/snd_%u.tmp", (unsigned)hornUploadSlot);
          LittleFS.remove(tmpPath);
        } else {
          size_t w = hornUploadFile.write(upload.buf, upload.currentSize);
          hornUploadBytes += (uint32_t)w;
          if (w != upload.currentSize) hornUploadErr = true;
        }
      }
    } else if (upload.status == UPLOAD_FILE_END) {
      if (hornUploadFile) hornUploadFile.close();
      char tmpPath[20], dstPath[20];
      snprintf(tmpPath, sizeof(tmpPath), "/snd_%u.tmp", (unsigned)hornUploadSlot);
      snprintf(dstPath, sizeof(dstPath), "/snd_%u.glh", (unsigned)hornUploadSlot);
      if (!hornUploadErr) {
        File chk = LittleFS.open(tmpPath, "r");
        uint8_t hdr[12];
        bool okHdr = false;
        if (chk && chk.read(hdr, 12) == 12 && memcmp(hdr, "GLH1", 4) == 0) {
          uint16_t sr = (uint16_t)(hdr[4] | (hdr[5] << 8));
          uint32_t sc = (uint32_t)(hdr[8] | (hdr[9] << 8) | (hdr[10] << 16) | (hdr[11] << 24));
          okHdr = (sr >= 8000 && sr <= 22050 && sc > 0 && chk.size() > 12);
        }
        if (chk) chk.close();
        if (okHdr) {
          LittleFS.remove(dstPath);
          if (LittleFS.rename(tmpPath, dstPath)) {
            audio.refreshCustomSlot(hornUploadSlot);
          } else {
            LittleFS.remove(tmpPath);
            hornUploadErr = true;
          }
        } else {
          LittleFS.remove(tmpPath);
          hornUploadErr = true;
        }
      } else {
        LittleFS.remove(tmpPath);
      }
      audio.pauseFiles(false);
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
      if (hornUploadFile) hornUploadFile.close();
      char tmpPath[20];
      snprintf(tmpPath, sizeof(tmpPath), "/snd_%u.tmp", (unsigned)hornUploadSlot);
      LittleFS.remove(tmpPath);
      hornUploadErr = true;
      audio.pauseFiles(false);
    }
  };

  server.on("/api/sound-upload", HTTP_POST, handleSoundUploadComplete, handleSoundUploadChunk);
  server.on("/api/horn-upload", HTTP_POST, handleSoundUploadComplete, handleSoundUploadChunk);

  server.on("/api/sound-delete", HTTP_POST, []() {
    long slot = 0;
    if (server.hasArg("slot")) slot = server.arg("slot").toInt();
    else if (server.hasArg("plain")) jsonExtractInt(server.arg("plain"), "slot", slot);
    slot = constrain(slot, 0L, 3L);
    audio.deleteSlot((uint8_t)slot);
    eventLog.log("[AUDIO] Deleted custom sound slot %ld", slot + 1);
    server.send(200, "application/json", "{\"success\":true}");
  });

  server.on("/api/sound-preview", HTTP_POST, []() {
    long soundId = 1, vol = 0, durMs = 3500;
    bool stopFlag = false;
    if (server.hasArg("plain")) {
      const String &body = server.arg("plain");
      jsonExtractBool(body, "stop", stopFlag);
      if (jsonExtractInt(body, "soundId", soundId)) soundId = constrain(soundId, 0L, 13L);
      if (jsonExtractInt(body, "volume", vol)) vol = constrain(vol, 0L, 5L);
      if (jsonExtractInt(body, "durationMs", durMs)) durMs = constrain(durMs, 500L, 15000L);
    }
    if (stopFlag || soundId == 0) {
      audio.stop();
      server.send(200, "application/json", "{\"success\":true,\"stopped\":true}");
      return;
    }
    if (!config.hw_speaker_enabled || audio.getVolumeIndex() == 0) {
      server.send(200, "application/json", "{\"success\":false,\"message\":\"Speaker disabled or muted\"}");
      return;
    }
    audio.playSoundId((uint8_t)soundId, (uint32_t)durMs, (uint8_t)vol);
    server.send(200, "application/json", "{\"success\":true}");
  });

  // Legacy custom horn info / delete aliases (slot 0)
  server.on("/api/horn-info", HTTP_GET, []() {
    String j = "{";
    j += "\"fsReady\":" + String(audio.isFsReady() ? "true" : "false") + ",";
    j += "\"hasCustom\":" + String(audio.hasCustomHorn() ? "true" : "false") + ",";
    j += "\"sizeBytes\":" + String(audio.getCustomHornSize()) + ",";
    j += "\"durationMs\":" + String(audio.getCustomHornMs()) + ",";
    j += "\"fsUsed\":" + String((unsigned long)audio.getFsUsedBytes()) + ",";
    j += "\"fsTotal\":" + String((unsigned long)audio.getFsTotalBytes());
    j += "}";
    server.send(200, "application/json", j);
  });

  server.on("/api/horn-delete", HTTP_POST, []() {
    audio.deleteSlot(0);
    eventLog.log("[HORN] Custom horn removed — slot 1 cleared");
    server.send(200, "application/json", "{\"success\":true}");
  });

  // REST API: Today's NHL Slate & Temporary Cheer Override (supports ?date=YYYY-MM-DD to avoid /score/now rollover lag)
  server.on("/api/today-games", HTTP_GET, []() {
    if (isApMode || WiFi.status() != WL_CONNECTED || otaProgress.inProgress) {
      server.send(200, "application/json", "{\"games\":[],\"offline\":true}");
      return;
    }
    String reqDate = server.hasArg("date") ? server.arg("date") : "";
    bool validDate = (reqDate.length() == 10 && reqDate[4] == '-' && reqDate[7] == '-');
    for (int i = 0; validDate && i < 10; i++) {
      if (i != 4 && i != 7 && !isDigit(reqDate[i])) validDate = false;
    }
    String url = validDate
      ? ("https://api-web.nhle.com/v1/score/" + reqDate)
      : String("https://api-web.nhle.com/v1/score/now");

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
    http.setTimeout(8000);
    if (!http.begin(client, url)) {
      server.send(500, "application/json", "{\"games\":[],\"error\":\"begin\"}");
      return;
    }
    http.setUserAgent("NHL-GoalLight/" FIRMWARE_VERSION);
    int code = http.GET();
    if (code != 200) {
      http.end();
      server.send(200, "application/json", "{\"games\":[],\"httpCode\":" + String(code) + "}");
      return;
    }
    String payload = http.getString();
    http.end();

    String apiCurDate = "";
    jsonExtractString(payload, "currentDate", apiCurDate);
    if (apiCurDate.length() == 0 && validDate) apiCurDate = reqDate;

    String out = "{\"date\":\"" + jsonEscape(apiCurDate) + "\",\"games\":[";
    int gPos = payload.indexOf("\"games\":[");
    bool first = true;
    if (gPos >= 0) {
      int searchPos = gPos + 8;
      int count = 0;
      while (searchPos < (int)payload.length() && count < 18) {
        int gameStart = payload.indexOf("{\"id\":", searchPos);
        if (gameStart < 0) break;
        int depth = 0, gameEnd = -1;
        for (int i = gameStart; i < (int)payload.length(); i++) {
          if (payload[i] == '{') depth++;
          else if (payload[i] == '}') { depth--; if (depth == 0) { gameEnd = i; break; } }
        }
        if (gameEnd < 0) break;
        String gObj = payload.substring(gameStart, gameEnd + 1);
        searchPos = gameEnd + 1;

        long gId = 0; String gState = "", utc = "";
        jsonExtractInt(gObj, "id", gId);
        jsonExtractString(gObj, "gameState", gState);
        jsonExtractString(gObj, "startTimeUTC", utc);

        auto extObj = [&](const char *key) -> String {
          int p = jsonFindKey(gObj, key);
          if (p < 0) return "";
          int o = gObj.indexOf('{', p);
          if (o < 0) return "";
          int d = 0;
          for (int k = o; k < (int)gObj.length(); k++) {
            if (gObj[k] == '{') d++;
            else if (gObj[k] == '}') { d--; if (d == 0) return gObj.substring(o, k + 1); }
          }
          return "";
        };
        String aObj = extObj("awayTeam");
        String hObj = extObj("homeTeam");
        String cObj = extObj("clock");
        String aAb = "", hAb = "", clkRem = "";
        long aSc = 0, hSc = 0, pd = 0;
        jsonExtractString(aObj, "abbrev", aAb);
        jsonExtractString(hObj, "abbrev", hAb);
        jsonExtractInt(aObj, "score", aSc);
        jsonExtractInt(hObj, "score", hSc);
        jsonExtractInt(gObj, "period", pd);
        jsonExtractString(cObj, "timeRemaining", clkRem);

        if (aAb.length() > 0 && hAb.length() > 0) {
          if (!first) out += ",";
          first = false;
          count++;
          out += "{\"id\":" + String(gId) + ",";
          out += "\"state\":\"" + jsonEscape(gState) + "\",";
          out += "\"away\":\"" + jsonEscape(aAb) + "\",";
          out += "\"awayScore\":" + String(aSc) + ",";
          out += "\"home\":\"" + jsonEscape(hAb) + "\",";
          out += "\"homeScore\":" + String(hSc) + ",";
          out += "\"period\":" + String(pd) + ",";
          out += "\"clock\":\"" + jsonEscape(clkRem) + "\",";
          out += "\"startTimeUTC\":\"" + jsonEscape(utc) + "\"}";
        }
      }
    }
    out += "]}";
    server.send(200, "application/json", out);
  });

  server.on("/api/cheer-team", HTTP_POST, []() {
    String tm = "";
    if (server.hasArg("plain")) {
      jsonExtractString(server.arg("plain"), "team", tm);
    } else if (server.hasArg("team")) {
      tm = server.arg("team");
    }
    tm.trim();
    tm.toUpperCase();
    if (tm.length() == 0 || tm == String(config.primary_team)) {
      cheerTeam[0] = '\0';
      eventLog.log("[CHEER] Reverted to primary team %s", config.primary_team);
    } else {
      safeStrCopy(cheerTeam, tm.c_str(), sizeof(cheerTeam));
      eventLog.log("[CHEER] Tonight cheering for %s (primary %s)", cheerTeam, config.primary_team);
    }
    const TeamData *tmPtr = findTeam(getActiveTeamAbbrev());
    leds.setTeam(tmPtr);
    display.setTeam(tmPtr);
    nhl.setTeam(getActiveTeamAbbrev());
    nhl.requestImmediatePoll();
    server.send(200, "application/json",
                "{\"success\":true,\"activeTeam\":\"" + jsonEscape(String(getActiveTeamAbbrev())) +
                "\",\"primaryTeam\":\"" + jsonEscape(String(config.primary_team)) +
                "\",\"cheerOverride\":" + String(cheerTeam[0] != '\0' ? "true" : "false") + "}");
  });

  // REST API: Standby Arm / Disarm & ntfy Push Test
  server.on("/api/arm", HTTP_ANY, []() {
    bool newArm = gameArmed;
    if (server.hasArg("on")) {
      newArm = (server.arg("on") == "1" || server.arg("on") == "true");
    } else if (server.hasArg("plain")) {
      bool bVal;
      if (jsonExtractBool(server.arg("plain"), "armed", bVal)) newArm = bVal;
    }
    gameArmed = newArm;
    syncMuteAndStandbyOutputs();
    eventLog.log("[ARM] %s", gameArmed ? "Turned ON for game" : "Switched to STANDBY");
    server.send(200, "application/json",
                "{\"success\":true,\"armed\":" + String(gameArmed ? "true" : "false") +
                ",\"askBeforeGame\":" + String(config.ask_before_game ? "true" : "false") + "}");
  });

  server.on("/api/ntfy-test", HTTP_POST, []() {
    if (server.hasArg("plain")) {
      String tVal;
      if (jsonExtractString(server.arg("plain"), "topic", tVal)) {
        tVal.trim();
        while (tVal.startsWith("/")) tVal.remove(0, 1);
        if (tVal.length() > 0) safeStrCopy(config.ntfy_topic, tVal.c_str(), sizeof(config.ntfy_topic));
      }
    }
    if (!config.ntfy_topic[0]) {
      server.send(400, "application/json", "{\"success\":false,\"message\":\"Enter an ntfy topic first.\"}");
      return;
    }
    ntfyTestRequested = true;
    server.send(200, "application/json", "{\"success\":true,\"message\":\"Sending test ntfy push...\"}");
  });

  // Captive portal fallback
  server.onNotFound([]() {
    server.sendHeader("Location", "/", true);
    server.send(302, "text/plain", "");
  });

  server.begin();
  Serial.println("[WebServer] HTTP server started on port 80.");
}

// =====================================================
// NVS STORAGE (PREFERENCES)
// =====================================================
void loadConfiguration() {
  initDefaultConfig(config);
  prefs.begin("goallight", false);

  String devName = prefs.getString("dev_name", "NHL Goal Light");
  String ssid = prefs.getString("ssid", "");
  String pass = prefs.getString("pass", "");
  String apPass = prefs.getString("ap_pass", "");
  String team = prefs.getString("team", "TOR");

  if (devName.length() > 0) safeStrCopy(config.device_name, devName.c_str(), sizeof(config.device_name));
  if (ssid.length() > 0) safeStrCopy(config.wifi_ssid, ssid.c_str(), sizeof(config.wifi_ssid));
  if (pass.length() > 0) safeStrCopy(config.wifi_pass, pass.c_str(), sizeof(config.wifi_pass));
  if (apPass.length() > 0) safeStrCopy(config.ap_password, apPass.c_str(), sizeof(config.ap_password));
  if (team.length() > 0) safeStrCopy(config.primary_team, team.c_str(), sizeof(config.primary_team));

  config.hw_lights_enabled = prefs.getBool("hw_light", true);
  config.hw_speaker_enabled = prefs.getBool("hw_audio", true);
  config.hw_display_enabled = prefs.getBool("hw_disp", false);
  config.display_rotation = prefs.getUChar("disp_rot", 0);
  config.display_mirror = prefs.getBool("disp_mir", false);
  config.display_brightness = prefs.getUChar("disp_bri", 220);
  config.display_sleep_policy = prefs.getUChar("disp_pol", 0);
  config.display_quiet_start = prefs.getUChar("disp_qs", 23);
  config.display_quiet_end = prefs.getUChar("disp_qe", 8);
  config.display_manual_off = prefs.getBool("disp_off", false);
  config.tz_offset_min = (int16_t)prefs.getShort("tz_off", -300);

  config.led_layout = prefs.getUChar("led_lay", LED_LAYOUT_RING);
  uint16_t legacyTotal = prefs.getUShort("n_leds", NUM_LEDS_DEFAULT);
  config.ring_leds = prefs.isKey("ring_leds") ? prefs.getUShort("ring_leds", NUM_LEDS_DEFAULT) : legacyTotal;
  config.strip_leds = prefs.getUShort("strip_leds", 8);
  config.spiral_leds = prefs.getUShort("spiral_leds", 30);
  config.spiral_turns = prefs.getUChar("spiral_turns", 4);
  config.led_ring_first = prefs.getBool("ring_first", true);
  config.led_ring_offset = prefs.getUShort("ring_off", 0);
  config.led_reverse = prefs.getBool("led_rev", false);
  config.led_strip_offset = prefs.getUChar("strip_off", 0);
  config.led_strip_reverse = prefs.getBool("strip_rev", false);
  config.led_strip_serpentine = prefs.getBool("strip_serp", true);
  config.led_vertical_flip = prefs.getBool("vert_flip", false);
  if (prefs.isKey("st_pos")) {
    uint8_t packedPos = prefs.getUChar("st_pos", 0xE4); // 0b11_10_01_00 = {0,1,2,3}
    uint8_t packedDir = prefs.getUChar("st_dir", 0x0A); // 0b1010 = {F,T,F,T}
    for (int i = 0; i < 4; i++) {
      config.strip_pos[i] = (packedPos >> (i * 2)) & 0x03;
      config.strip_top_down[i] = ((packedDir >> i) & 0x01) != 0;
    }
  } else {
    for (int i = 0; i < 4; i++) {
      config.strip_pos[i] = (uint8_t)((config.led_strip_offset + (config.led_strip_reverse ? ((4 - i) % 4) : i)) & 0x03);
      bool serpentineOdd = config.led_strip_serpentine && ((i & 1) != 0);
      config.strip_top_down[i] = config.led_vertical_flip ? !serpentineOdd : serpentineOdd;
    }
  }
  config.idle_effect = prefs.getUChar("idle_eff", 1);

  config.brightness = prefs.getUChar("bright", DEFAULT_BRIGHTNESS);
  config.volume_index = prefs.getUChar("vol", DEFAULT_VOLUME_IDX);
  config.celebration_sec = prefs.getUChar("dur", DEFAULT_HORN_SEC);
  config.effect_style = prefs.getUChar("effect", 0);
  config.goal_classic_red = prefs.getBool("goal_red", false);
  config.beacon_profile = prefs.getUChar("bcn_prof", 0);
  config.beacon_dual = prefs.getBool("bcn_dual", false);
  config.goal_lights_enabled = prefs.getBool("g_lgt", true);
  config.goal_display_enabled = prefs.getBool("g_dsp", true);
  goalSoundExplicitlySet = prefs.isKey("g_snd");
  config.goal_sound_id = prefs.getUChar("g_snd", 1);
  config.goal_volume = prefs.getUChar("g_vol", 0);

  config.alert_opponent_goal = prefs.getBool("opp", false);
  config.alert_opponent_sound = prefs.getBool("opp_snd", true);
  config.opp_lights_enabled = prefs.getBool("o_lgt", true);
  config.opp_display_enabled = prefs.getBool("o_dsp", true);
  config.opp_effect = prefs.getUChar("o_eff", 0);
  config.alert_opponent_color = prefs.getUChar("o_col", 0);
  config.opp_sound_id = prefs.isKey("o_snd") ? prefs.getUChar("o_snd", 7) : (config.alert_opponent_sound ? 7 : 0);
  config.opp_volume = prefs.getUChar("o_vol", 0);

  config.alert_power_play = prefs.getBool("pp", true);
  config.alert_power_play_sound = prefs.getBool("pp_snd", true);
  config.pp_lights_enabled = prefs.getBool("p_lgt", true);
  config.pp_display_enabled = prefs.getBool("p_dsp", true);
  config.pp_effect = prefs.getUChar("p_eff", 0);
  config.alert_power_play_color = prefs.getUChar("p_col", 0);
  config.pp_sound_id = prefs.isKey("p_snd") ? prefs.getUChar("p_snd", 4) : (config.alert_power_play_sound ? 4 : 0);
  config.pp_volume = prefs.getUChar("p_vol", 0);

  config.alert_period_buzzer = prefs.getBool("buzzer", true);
  config.alert_period_buzzer_sound = prefs.getBool("buzz_snd", true);
  config.buzzer_lights_enabled = prefs.getBool("z_lgt", true);
  config.buzzer_display_enabled = prefs.getBool("z_dsp", true);
  config.buzzer_effect = prefs.getUChar("z_eff", 0);
  config.alert_period_buzzer_color = prefs.getUChar("z_col", 0);
  config.buzzer_sound_id = prefs.isKey("z_snd") ? prefs.getUChar("z_snd", 5) : (config.alert_period_buzzer_sound ? 5 : 0);
  config.buzzer_volume = prefs.getUChar("z_vol", 0);

  config.alert_intermission = prefs.getBool("interm", true);
  config.alert_intermission_style = prefs.getUChar("i_sty", 0);
  config.intermission_display_enabled = prefs.getBool("i_dsp", true);
  config.intermission_sound_id = prefs.getUChar("i_snd", 0);
  config.intermission_volume = prefs.getUChar("i_vol", 0);

  config.alert_game_win = prefs.getBool("win", true);
  config.alert_game_win_sound = prefs.getBool("win_snd", true);
  config.win_lights_enabled = prefs.getBool("w_lgt", true);
  config.win_display_enabled = prefs.getBool("w_dsp", true);
  config.alert_game_win_effect = prefs.getUChar("w_eff", 0);
  config.win_sound_id = prefs.isKey("w_snd") ? prefs.getUChar("w_snd", 6) : (config.alert_game_win_sound ? 6 : 0);
  config.win_volume = prefs.getUChar("w_vol", 0);

  config.broadcast_delay_sec = prefs.getUShort("b_delay", 0);
  config.feed_lag_sec = prefs.getUChar("feed_lag", 6);
  config.post_game_delay_min = prefs.getUChar("pg_del", 10);
  config.wled_enabled = prefs.getBool("wled_en", false);
  config.wled_events_only = prefs.getBool("wled_ev", true);
  String wHost = prefs.getString("wled_host", "");
  if (wHost.length() > 0) safeStrCopy(config.wled_host, wHost.c_str(), sizeof(config.wled_host));
  config.wled_leds = prefs.getUShort("wled_n", 60);

  if (prefs.isKey("wled_devs")) {
    size_t wl = prefs.getBytesLength("wled_devs");
    if (wl == sizeof(config.wled_devices)) {
      prefs.getBytes("wled_devs", config.wled_devices, wl);
    }
  } else if (config.wled_host[0] != '\0') {
    // Migrate comma-separated legacy wled_host into structured wled_devices[]
    int slot = 0;
    const char *raw = config.wled_host;
    size_t i = 0;
    while (raw[i] != '\0' && slot < MAX_WLED_DEVICES) {
      while (raw[i] == ',' || raw[i] == ';' || raw[i] == ' ' || raw[i] == '\t') i++;
      if (raw[i] == '\0') break;
      char tok[48]; size_t len = 0;
      while (raw[i] != '\0' && raw[i] != ',' && raw[i] != ';' && raw[i] != ' ' && raw[i] != '\t') {
        if (len < sizeof(tok) - 1) tok[len++] = raw[i];
        i++;
      }
      tok[len] = '\0';
      if (len > 0) {
        config.wled_devices[slot].enabled = true;
        safeStrCopy(config.wled_devices[slot].host, tok, sizeof(config.wled_devices[slot].host));
        config.wled_devices[slot].events_only = config.wled_events_only;
        config.wled_devices[slot].led_count = config.wled_leds;
        slot++;
      }
    }
  }
  for (int i = 0; i < 4; i++) {
    char nk[12]; snprintf(nk, sizeof(nk), "snd_n%d", i);
    String sn = prefs.getString(nk, "");
    if (sn.length() > 0) safeStrCopy(config.sound_names[i], sn.c_str(), sizeof(config.sound_names[i]));
  }
  config.ntfy_enabled = prefs.getBool("ntfy_en", false);
  String nTop = prefs.getString("ntfy_top", "");
  if (nTop.length() > 0) safeStrCopy(config.ntfy_topic, nTop.c_str(), sizeof(config.ntfy_topic));
  config.ask_before_game = prefs.getBool("ask_game", false);
  if (prefs.isKey("anim_spd")) {
    size_t spdLen = prefs.getBytesLength("anim_spd");
    if (spdLen > 0) {
      prefs.getBytes("anim_spd", config.anim_speed, min(spdLen, (size_t)ANIM_SPEED_COUNT));
    }
  }
  config.ota_beta_channel = prefs.getBool("ota_beta", (strstr(FIRMWARE_VERSION, "beta") != nullptr));
  clampGeometryConfig(config);

  prefs.end();
  Serial.println("[Config] Settings loaded from NVS flash.");
}

void saveConfiguration() {
  clampGeometryConfig(config);
  prefs.begin("goallight", false);

  prefs.putString("dev_name", config.device_name);
  prefs.putString("ssid", config.wifi_ssid);
  prefs.putString("pass", config.wifi_pass);
  prefs.putString("ap_pass", config.ap_password);
  prefs.putString("team", config.primary_team);

  prefs.putBool("hw_light", config.hw_lights_enabled);
  prefs.putBool("hw_audio", config.hw_speaker_enabled);
  prefs.putBool("hw_disp", config.hw_display_enabled);
  prefs.putUChar("disp_rot", config.display_rotation);
  prefs.putBool("disp_mir", config.display_mirror);
  prefs.putUChar("disp_bri", config.display_brightness);
  prefs.putUChar("disp_pol", config.display_sleep_policy);
  prefs.putUChar("disp_qs", config.display_quiet_start);
  prefs.putUChar("disp_qe", config.display_quiet_end);
  prefs.putBool("disp_off", config.display_manual_off);
  prefs.putShort("tz_off", config.tz_offset_min);

  prefs.putUShort("n_leds", config.num_leds);
  prefs.putUChar("led_lay", config.led_layout);
  prefs.putUShort("ring_leds", config.ring_leds);
  prefs.putUShort("strip_leds", config.strip_leds);
  prefs.putUShort("spiral_leds", config.spiral_leds);
  prefs.putUChar("spiral_turns", config.spiral_turns);
  prefs.putBool("ring_first", config.led_ring_first);
  prefs.putUShort("ring_off", config.led_ring_offset);
  prefs.putBool("led_rev", config.led_reverse);
  prefs.putUChar("strip_off", config.led_strip_offset);
  prefs.putBool("strip_rev", config.led_strip_reverse);
  prefs.putBool("strip_serp", config.led_strip_serpentine);
  prefs.putBool("vert_flip", config.led_vertical_flip);
  uint8_t packedPos = 0;
  uint8_t packedDir = 0;
  for (int i = 0; i < 4; i++) {
    packedPos |= ((config.strip_pos[i] & 0x03) << (i * 2));
    if (config.strip_top_down[i]) packedDir |= (1 << i);
  }
  prefs.putUChar("st_pos", packedPos);
  prefs.putUChar("st_dir", packedDir);
  prefs.putUChar("idle_eff", config.idle_effect);

  prefs.putUChar("bright", config.brightness);
  prefs.putUChar("vol", config.volume_index);
  prefs.putUChar("dur", config.celebration_sec);
  prefs.putUChar("effect", config.effect_style);
  prefs.putBool("goal_red", config.goal_classic_red);
  prefs.putUChar("bcn_prof", config.beacon_profile);
  prefs.putBool("bcn_dual", config.beacon_dual);
  prefs.putBool("g_lgt", config.goal_lights_enabled);
  prefs.putBool("g_dsp", config.goal_display_enabled);
  prefs.putUChar("g_snd", config.goal_sound_id);
  prefs.putUChar("g_vol", config.goal_volume);

  prefs.putBool("opp", config.alert_opponent_goal);
  prefs.putBool("opp_snd", config.opp_sound_id != 0);
  prefs.putBool("o_lgt", config.opp_lights_enabled);
  prefs.putBool("o_dsp", config.opp_display_enabled);
  prefs.putUChar("o_eff", config.opp_effect);
  prefs.putUChar("o_col", config.alert_opponent_color);
  prefs.putUChar("o_snd", config.opp_sound_id);
  prefs.putUChar("o_vol", config.opp_volume);

  prefs.putBool("pp", config.alert_power_play);
  prefs.putBool("pp_snd", config.pp_sound_id != 0);
  prefs.putBool("p_lgt", config.pp_lights_enabled);
  prefs.putBool("p_dsp", config.pp_display_enabled);
  prefs.putUChar("p_eff", config.pp_effect);
  prefs.putUChar("p_col", config.alert_power_play_color);
  prefs.putUChar("p_snd", config.pp_sound_id);
  prefs.putUChar("p_vol", config.pp_volume);

  prefs.putBool("buzzer", config.alert_period_buzzer);
  prefs.putBool("buzz_snd", config.buzzer_sound_id != 0);
  prefs.putBool("z_lgt", config.buzzer_lights_enabled);
  prefs.putBool("z_dsp", config.buzzer_display_enabled);
  prefs.putUChar("z_eff", config.buzzer_effect);
  prefs.putUChar("z_col", config.alert_period_buzzer_color);
  prefs.putUChar("z_snd", config.buzzer_sound_id);
  prefs.putUChar("z_vol", config.buzzer_volume);

  prefs.putBool("interm", config.alert_intermission);
  prefs.putUChar("i_sty", config.alert_intermission_style);
  prefs.putBool("i_dsp", config.intermission_display_enabled);
  prefs.putUChar("i_snd", config.intermission_sound_id);
  prefs.putUChar("i_vol", config.intermission_volume);

  prefs.putBool("win", config.alert_game_win);
  prefs.putBool("win_snd", config.win_sound_id != 0);
  prefs.putBool("w_lgt", config.win_lights_enabled);
  prefs.putBool("w_dsp", config.win_display_enabled);
  prefs.putUChar("w_eff", config.alert_game_win_effect);
  prefs.putUChar("w_snd", config.win_sound_id);
  prefs.putUChar("w_vol", config.win_volume);

  prefs.putUShort("b_delay", config.broadcast_delay_sec);
  prefs.putUChar("feed_lag", config.feed_lag_sec);
  prefs.putUChar("pg_del", config.post_game_delay_min);
  prefs.putBool("wled_en", config.wled_enabled);
  prefs.putBytes("wled_devs", config.wled_devices, sizeof(config.wled_devices));
  for (int i = 0; i < 4; i++) {
    char nk[12]; snprintf(nk, sizeof(nk), "snd_n%d", i);
    prefs.putString(nk, config.sound_names[i]);
  }
  prefs.putBool("ntfy_en", config.ntfy_enabled);
  prefs.putString("ntfy_top", config.ntfy_topic);
  prefs.putBool("ask_game", config.ask_before_game);
  prefs.putBytes("anim_spd", config.anim_speed, ANIM_SPEED_COUNT);
  prefs.putBool("ota_beta", config.ota_beta_channel);

  prefs.end();
  Serial.println("[Config] Settings saved to NVS flash.");
}
