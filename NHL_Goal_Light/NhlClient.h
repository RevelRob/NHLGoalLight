#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "Config.h"
#include "EventLog.h"

enum NhlGameState {
  STATE_UNKNOWN,
  STATE_NO_GAME,
  STATE_FUTURE,
  STATE_PREGAME,
  STATE_LIVE,
  STATE_FINAL
};

#define MAX_RECENT_PLAYS 6
#define MAX_RECENT_RESUMES 6

struct PlayHistoryItem {
  String desc;
  unsigned long arrivalMillis;
  unsigned long arrivalEpoch;
};

struct GameStatus {
  NhlGameState state;
  int gameId;
  String homeAbbrev;
  String awayAbbrev;
  int homeScore;
  int awayScore;
  int period;
  String timeRemaining;
  int secondsRemaining;
  bool clockRunning;
  bool inIntermission;
  bool powerPlayActive;
  uint8_t ppSide;   // 0=none, 1=away power play, 2=home power play
  uint8_t ppManAdv; // 0=none, 1=1-man PP, 2=2-man adv (e.g. 5v3)
  String situationCode;
  String lastPlay;
  unsigned long lastPlayMillis;
  unsigned long lastPlayEpoch;
  PlayHistoryItem recentPlays[MAX_RECENT_PLAYS];
  uint8_t recentPlayCount;
  unsigned long lastPollEpoch;
  String apiServerDate;
  int apiCacheAge;
  unsigned long lastStoppageMillis;
  unsigned long lastResumeMillis;
  int stoppageSecondsRemaining;
  unsigned long recentResumes[MAX_RECENT_RESUMES];
  uint8_t recentResumeCount;
  unsigned long lastGoalDetectedMillis;
  int lastGoalCacheAge;
  bool lastGoalWasTeam;
};

struct UpcomingGame {
  bool valid;
  int gameId;
  String date;         // e.g. "2026-10-19"
  String timeUTC;      // e.g. "2026-10-19T23:30:00Z"
  String gameState;    // e.g. "FUT", "PRE", "LIVE", "FINAL"
  String opponent;     // e.g. "SJS"
  String opponentName; // e.g. "Sharks"
  String homeAbbrev;   // e.g. "TOR"
  String awayAbbrev;   // e.g. "SJS"
  String homeName;     // e.g. "Maple Leafs"
  String awayName;     // e.g. "Sharks"
  String venue;        // e.g. "Scotiabank Arena"
  String broadcasts;   // e.g. "SN+, TVAS, NBCSCA"
  bool isHome;         // true if teamAbbrev is home team
};

struct NhlEvents {
  bool teamGoal;
  bool opponentGoal;
  bool teamGoalCancelled;
  bool opponentGoalCancelled;
  bool powerPlay;
  bool gameWin;
  bool periodStart;
  bool intermissionChanged;
  bool inIntermission;
};

class NhlClient {
private:
  String teamAbbrev;
  GameStatus currentStatus;
  UpcomingGame upcoming;
  NhlEvents pendingEvents;
  int lastWatchedScore;
  int lastOpponentScore;
  unsigned long lastPollTime;
  unsigned long pollIntervalMs;
  unsigned long lastClockTick;
  bool initialSnapshot;
  uint16_t broadcastDelaySec;
  uint8_t postGameDelayMin;
  unsigned long finalDetectedMillis;
  unsigned long finalEnteredMillis;
  bool winCelebrated;
  volatile bool paused;
  volatile bool forcePollRequested;
  volatile uint32_t stateGeneration;
  SemaphoreHandle_t stateMutex;
  TaskHandle_t pollTaskHandle;

  struct TvHistorySample {
    unsigned long tsMs;
    uint16_t secondsRemaining;
    uint8_t period;
    uint8_t awayScore;
    uint8_t homeScore;
    uint8_t flags; // bit0=running, bit1=inIntermission, bits2..3=ppSide(0..2), bit4=ppTwoMan
  };
  static constexpr int MAX_TV_HISTORY = 220;
  TvHistorySample tvHistory[MAX_TV_HISTORY];
  int tvHistHead;
  int tvHistCount;

  void recordTvSampleLocked(unsigned long nowMs) {
    if (currentStatus.state != STATE_LIVE || currentStatus.timeRemaining.length() == 0 || currentStatus.timeRemaining == "--:--") {
      return;
    }
    uint8_t flags = (currentStatus.clockRunning ? 1 : 0) |
                    (currentStatus.inIntermission ? 2 : 0) |
                    ((currentStatus.ppSide & 0x03) << 2) |
                    ((currentStatus.ppManAdv >= 2) ? 0x10 : 0);
    uint16_t secVal = (uint16_t)max(0, currentStatus.secondsRemaining);
    uint8_t pVal = (uint8_t)max(0, currentStatus.period);
    uint8_t aSc = (uint8_t)max(0, currentStatus.awayScore);
    uint8_t hSc = (uint8_t)max(0, currentStatus.homeScore);

    if (tvHistCount > 0) {
      int prevIdx = (tvHistHead + tvHistCount - 1) % MAX_TV_HISTORY;
      const TvHistorySample &prev = tvHistory[prevIdx];
      unsigned long headSpan = (nowMs >= tvHistory[tvHistHead].tsMs) ? (nowMs - tvHistory[tvHistHead].tsMs) : 0;
      if (tvHistCount <= 4 && headSpan < 12000UL && prev.period == pVal &&
          (prev.flags & 1) && (flags & 1) &&
          abs((int)prev.secondsRemaining - (int)secVal) > 6) {
        tvHistHead = 0;
        tvHistCount = 0;
      } else if (prev.secondsRemaining == secVal && prev.period == pVal &&
                 prev.awayScore == aSc && prev.homeScore == hSc &&
                 prev.flags == flags && (nowMs - prev.tsMs) < 950UL) {
        return;
      }
    }

    int writeIdx;
    if (tvHistCount < MAX_TV_HISTORY) {
      writeIdx = (tvHistHead + tvHistCount) % MAX_TV_HISTORY;
      tvHistCount++;
    } else {
      writeIdx = tvHistHead;
      tvHistHead = (tvHistHead + 1) % MAX_TV_HISTORY;
    }
    tvHistory[writeIdx] = { nowMs, secVal, pVal, aSc, hSc, flags };
  }

  void retroClampStoppageLocked(int stopSec, int period, unsigned long nowMs) {
    if (stopSec < 0 || tvHistCount == 0) return;
    for (int k = tvHistCount - 1; k >= 0; k--) {
      TvHistorySample &s = tvHistory[(tvHistHead + k) % MAX_TV_HISTORY];
      if (nowMs >= s.tsMs && (nowMs - s.tsMs) > 25000UL) break;
      if (s.period != (uint8_t)period || (s.flags & 2)) break;
      if ((int)s.secondsRemaining > stopSec) break;
      s.secondsRemaining = (uint16_t)stopSec;
      s.flags &= (uint8_t)~1; // stopped
    }
  }

  void retroBackfillResumeLocked(int stopSec, int curSec, int period, unsigned long resumeMs, unsigned long nowMs) {
    if (tvHistCount == 0 || stopSec <= curSec || (stopSec - curSec) > 30) return;
    int firstK = -1;
    for (int k = 0; k < tvHistCount; k++) {
      const TvHistorySample &s = tvHistory[(tvHistHead + k) % MAX_TV_HISTORY];
      if (s.tsMs >= resumeMs && s.period == (uint8_t)period && !(s.flags & 2) && !(s.flags & 1)) {
        firstK = k;
        break;
      }
    }
    if (firstK < 0) return;
    int firstIdx = (tvHistHead + firstK) % MAX_TV_HISTORY;
    if (firstK == 0 || tvHistory[(tvHistHead + firstK - 1) % MAX_TV_HISTORY].tsMs < resumeMs) {
      tvHistory[firstIdx].tsMs = resumeMs;
    }
    for (int k = firstK; k < tvHistCount; k++) {
      TvHistorySample &s = tvHistory[(tvHistHead + k) % MAX_TV_HISTORY];
      if (s.period != (uint8_t)period || (s.flags & 2)) break;
      int elap = (s.tsMs >= resumeMs) ? (int)((s.tsMs - resumeMs) / 1000UL) : 0;
      s.secondsRemaining = (uint16_t)max(curSec, stopSec - elap);
      s.flags |= 1; // running
    }
  }

  void retroBackfillScoreLocked(int awaySc, int homeSc, int period, unsigned long sinceMs, unsigned long nowMs) {
    if (tvHistCount == 0 || sinceMs == 0 || nowMs < sinceMs || (nowMs - sinceMs) > 30000UL) return;
    for (int k = tvHistCount - 1; k >= 0; k--) {
      TvHistorySample &s = tvHistory[(tvHistHead + k) % MAX_TV_HISTORY];
      if (s.tsMs < sinceMs || s.period != (uint8_t)period) break;
      s.awayScore = (uint8_t)max(0, awaySc);
      s.homeScore = (uint8_t)max(0, homeSc);
    }
  }

  void lock() {
    if (stateMutex) xSemaphoreTake(stateMutex, portMAX_DELAY);
  }

  void unlock() {
    if (stateMutex) xSemaphoreGive(stateMutex);
  }

  void resetInternal() {
    stateGeneration++;
    lastWatchedScore = -1;
    lastOpponentScore = -1;
    initialSnapshot = true;
    currentStatus.state = STATE_UNKNOWN;
    currentStatus.gameId = 0;
    currentStatus.homeAbbrev = "";
    currentStatus.awayAbbrev = "";
    currentStatus.homeScore = 0;
    currentStatus.awayScore = 0;
    currentStatus.period = 0;
    currentStatus.timeRemaining = "--:--";
    currentStatus.secondsRemaining = 0;
    currentStatus.clockRunning = false;
    currentStatus.inIntermission = false;
    currentStatus.powerPlayActive = false;
    currentStatus.ppSide = 0;
    currentStatus.ppManAdv = 0;
    currentStatus.situationCode = "";
    currentStatus.lastPlay = "";
    currentStatus.lastPlayMillis = 0;
    currentStatus.lastPlayEpoch = 0;
    currentStatus.recentPlayCount = 0;
    for (int i = 0; i < MAX_RECENT_PLAYS; i++) currentStatus.recentPlays[i].desc = "";
    currentStatus.lastPollEpoch = 0;
    currentStatus.apiServerDate = "";
    currentStatus.apiCacheAge = 0;
    currentStatus.lastStoppageMillis = 0;
    currentStatus.lastResumeMillis = 0;
    currentStatus.stoppageSecondsRemaining = 0;
    currentStatus.recentResumeCount = 0;
    for (int i = 0; i < MAX_RECENT_RESUMES; i++) currentStatus.recentResumes[i] = 0;
    currentStatus.lastGoalDetectedMillis = 0;
    currentStatus.lastGoalCacheAge = 0;
    currentStatus.lastGoalWasTeam = false;
    lastClockTick = 0;
    upcoming.valid = false;
    pollIntervalMs = 2000;
    lastPollTime = 0;
    finalDetectedMillis = 0;
    finalEnteredMillis = 0;
    winCelebrated = false;
    tvHistHead = 0;
    tvHistCount = 0;
    memset(&pendingEvents, 0, sizeof(pendingEvents));
  }

public:
  NhlClient() : teamAbbrev("TOR"),
                lastWatchedScore(-1),
                lastOpponentScore(-1),
                lastPollTime(0),
                pollIntervalMs(2000),
                lastClockTick(0),
                initialSnapshot(true),
                broadcastDelaySec(0),
                postGameDelayMin(10),
                finalDetectedMillis(0),
                finalEnteredMillis(0),
                winCelebrated(false),
                paused(false),
                forcePollRequested(false),
                stateGeneration(0),
                stateMutex(nullptr),
                pollTaskHandle(nullptr),
                tvHistHead(0),
                tvHistCount(0) {
    stateMutex = xSemaphoreCreateMutex();
    resetInternal();
  }

  void startBackgroundTask() {
    if (pollTaskHandle != nullptr) return;
    xTaskCreatePinnedToCore(
      pollWorkerTask,
      "nhlPollTask",
      16384,
      this,
      1,
      &pollTaskHandle,
      0
    );
  }

  void setPaused(bool p) {
    paused = p;
  }

  void requestImmediatePoll() {
    forcePollRequested = true;
  }

  void setTeam(const char* abbrev) {
    lock();
    teamAbbrev = String(abbrev);
    resetInternal();
    unlock();
  }

  void setBroadcastDelay(uint16_t delaySec) {
    lock();
    broadcastDelaySec = delaySec;
    unlock();
  }

  void setPostGameDelayMin(uint8_t mins) {
    lock();
    postGameDelayMin = (mins > 60) ? 60 : mins;
    unlock();
  }

  bool isGameToday(const String &ymd) {
    lock();
    bool res = (currentStatus.state == STATE_LIVE ||
                currentStatus.state == STATE_PREGAME ||
                (upcoming.valid && ymd.length() == 10 && upcoming.date == ymd));
    unlock();
    return res;
  }

  void reset() {
    lock();
    resetInternal();
    unlock();
  }

  void getStatusCopy(GameStatus &out) {
    lock();
    out = currentStatus;
    unlock();
  }

  void getTvDelayedStatus(GameStatus &out, uint16_t delaySec, uint16_t *outBufferedSec = nullptr) {
    lock();
    out = currentStatus;
    unsigned long now = millis();
    if (outBufferedSec) {
      if (tvHistCount >= 2) {
        const TvHistorySample &o = tvHistory[tvHistHead];
        const TvHistorySample &n = tvHistory[(tvHistHead + tvHistCount - 1) % MAX_TV_HISTORY];
        *outBufferedSec = (n.tsMs >= o.tsMs) ? (uint16_t)((n.tsMs - o.tsMs) / 1000UL) : 0;
      } else {
        *outBufferedSec = 0;
      }
    }
    if (delaySec == 0 || out.state != STATE_LIVE || tvHistCount == 0) {
      unlock();
      return;
    }

    unsigned long delayMs = (unsigned long)delaySec * 1000UL;
    const TvHistorySample &oldest = tvHistory[tvHistHead];
    unsigned long spanSinceOldestMs = (now >= oldest.tsMs) ? (now - oldest.tsMs) : 0;

    if (spanSinceOldestMs < delayMs) {
      unsigned long dtOldSec = (delayMs - spanSinceOldestMs) / 1000UL;
      bool oldRun = (oldest.flags & 1) != 0;
      bool oldInt = (oldest.flags & 2) != 0;
      uint8_t oldPpSide = (oldest.flags >> 2) & 0x03;
      uint8_t oldPpAdv = (oldPpSide > 0) ? ((oldest.flags & 0x10) ? 2 : 1) : 0;
      bool favIsHome = (oldest.homeScore || oldest.awayScore) ? (out.homeAbbrev == teamAbbrev) : (out.homeAbbrev == teamAbbrev);
      int periodMax = (oldest.period > 3 && !oldInt) ? 300 : 1200;
      out.period = oldest.period;
      out.awayScore = oldest.awayScore;
      out.homeScore = oldest.homeScore;
      out.inIntermission = oldInt;
      out.clockRunning = oldRun && !oldInt;
      out.ppSide = oldPpSide;
      out.ppManAdv = oldPpAdv;
      out.powerPlayActive = (oldPpSide == (favIsHome ? 2 : 1));
      out.secondsRemaining = (oldRun || oldInt)
        ? min(periodMax, (int)oldest.secondsRemaining + (int)dtOldSec)
        : (int)oldest.secondsRemaining;
    } else {
      unsigned long targetMs = now - delayMs;
      int matchK = 0;
      for (int k = tvHistCount - 1; k >= 0; k--) {
        int idx = (tvHistHead + k) % MAX_TV_HISTORY;
        if (tvHistory[idx].tsMs <= targetMs) {
          matchK = k;
          break;
        }
      }
      int idx = (tvHistHead + matchK) % MAX_TV_HISTORY;
      const TvHistorySample &snap = tvHistory[idx];
      bool hasNext = (matchK + 1 < tvHistCount);
      int nextIdx = hasNext ? ((tvHistHead + matchK + 1) % MAX_TV_HISTORY) : -1;

      bool sRun = (snap.flags & 1) != 0;
      bool sInt = (snap.flags & 2) != 0;
      uint8_t sPpSide = (snap.flags >> 2) & 0x03;
      uint8_t sPpAdv = (sPpSide > 0) ? ((snap.flags & 0x10) ? 2 : 1) : 0;
      bool favIsHome = (out.homeAbbrev == teamAbbrev);
      unsigned long dtSec = (targetMs >= snap.tsMs) ? ((targetMs - snap.tsMs) / 1000UL) : 0;

      out.period = snap.period;
      out.awayScore = snap.awayScore;
      out.homeScore = snap.homeScore;
      out.inIntermission = sInt;
      out.ppSide = sPpSide;
      out.ppManAdv = sPpAdv;
      out.powerPlayActive = (sPpSide == (favIsHome ? 2 : 1));
      if (sInt) {
        out.clockRunning = false;
        out.secondsRemaining = (snap.secondsRemaining > dtSec) ? (int)(snap.secondsRemaining - dtSec) : 0;
      } else if (!sRun) {
        out.clockRunning = false;
        out.secondsRemaining = snap.secondsRemaining;
      } else {
        out.clockRunning = true;
        int rem = (snap.secondsRemaining > dtSec) ? (int)(snap.secondsRemaining - dtSec) : 0;
        if (hasNext) {
          const TvHistorySample &nx = tvHistory[nextIdx];
          if (!(nx.flags & 1) && !(nx.flags & 2) && nx.period == snap.period && rem < (int)nx.secondsRemaining) {
            rem = nx.secondsRemaining;
            out.clockRunning = false;
          }
        }
        out.secondsRemaining = max(0, rem);
      }
    }

    if (out.inIntermission && out.secondsRemaining == 0) {
      out.timeRemaining = "Intermission";
    } else {
      char buf[16];
      snprintf(buf, sizeof(buf), "%02d:%02d", out.secondsRemaining / 60, out.secondsRemaining % 60);
      out.timeRemaining = String(buf);
    }
    unlock();
  }

  void getUpcomingCopy(UpcomingGame &out) {
    lock();
    out = upcoming;
    unlock();
  }

  bool takeEvents(NhlEvents &out) {
    lock();
    out = pendingEvents;
    bool any = out.teamGoal || out.opponentGoal || out.teamGoalCancelled || out.opponentGoalCancelled ||
               out.powerPlay || out.gameWin || out.periodStart || out.intermissionChanged;
    memset(&pendingEvents, 0, sizeof(pendingEvents));
    unlock();
    return any;
  }

  // Ticks the game clock down second-by-second when play is active or during intermission
  void tick() {
    lock();
    if (currentStatus.state != STATE_LIVE) {
      unlock();
      return;
    }
    if (!currentStatus.clockRunning && !currentStatus.inIntermission) {
      unlock();
      return;
    }
    unsigned long now = millis();
    if (lastClockTick == 0) {
      lastClockTick = now;
      unlock();
      return;
    }
    if (now - lastClockTick > 10000) {
      lastClockTick = now - 1000;
    }
    bool ticked = false;
    while (now - lastClockTick >= 1000) {
      lastClockTick += 1000;
      ticked = true;
      if (currentStatus.secondsRemaining > 0) {
        currentStatus.secondsRemaining--;
        int mins = currentStatus.secondsRemaining / 60;
        int secs = currentStatus.secondsRemaining % 60;
        char buf[16];
        snprintf(buf, sizeof(buf), "%02d:%02d", mins, secs);
        currentStatus.timeRemaining = String(buf);
      } else {
        // Hold at 00:00 until NHL API reports STOP or INT so a trailing 00:04(RUN) poll won't trigger a false puck drop
        break;
      }
    }
    if (ticked) {
      recordTvSampleLocked(millis());
    }
    unlock();
  }

private:
  void recordResumeTimestamp(unsigned long ts) {
    if (ts == 0) return;
    if (currentStatus.recentResumeCount > 0) {
      unsigned long prev = currentStatus.recentResumes[0];
      unsigned long diff = (ts >= prev) ? (ts - prev) : (prev - ts);
      if (diff < 4000UL) return;
    }
    for (int i = MAX_RECENT_RESUMES - 1; i > 0; i--) {
      currentStatus.recentResumes[i] = currentStatus.recentResumes[i - 1];
    }
    currentStatus.recentResumes[0] = ts;
    if (currentStatus.recentResumeCount < MAX_RECENT_RESUMES) {
      currentStatus.recentResumeCount++;
    }
  }

  static void pollWorkerTask(void *param) {
    NhlClient *client = static_cast<NhlClient*>(param);
    while (true) {
      client->runPollCycle();
      vTaskDelay(pdMS_TO_TICKS(250));
    }
  }

  void runPollCycle() {
    if (paused || WiFi.status() != WL_CONNECTED) {
      return;
    }

    unsigned long now = millis();
    lock();
    bool due = (lastPollTime == 0 || forcePollRequested || (now - lastPollTime >= pollIntervalMs));
    if (!due) {
      unlock();
      return;
    }
    forcePollRequested = false;
    lastPollTime = now;
    uint32_t genSnapshot = stateGeneration;
    String teamSnapshot = teamAbbrev;
    int gameIdSnapshot = currentStatus.gameId;
    NhlGameState stateSnapshot = currentStatus.state;
    unsigned long finalDetSnapshot = finalDetectedMillis;
    unsigned long finalEntSnapshot = finalEnteredMillis;
    uint8_t postDelaySnap = postGameDelayMin;
    unlock();

    bool finalReadyToAdvance = false;
    if (stateSnapshot == STATE_FINAL && finalDetSnapshot == 0) {
      unsigned long waitMs = (unsigned long)postDelaySnap * 60000UL;
      finalReadyToAdvance = (finalEntSnapshot == 0) || (now >= finalEntSnapshot && (now - finalEntSnapshot) >= waitMs);
    }

    if (gameIdSnapshot == 0 || finalReadyToAdvance || stateSnapshot == STATE_NO_GAME) {
      discoverGame(teamSnapshot, genSnapshot);
    } else {
      pollGameCenter(teamSnapshot, gameIdSnapshot, genSnapshot);
    }
  }

  void adjustInterval() {
    switch (currentStatus.state) {
      case STATE_NO_GAME:
        pollIntervalMs = 60000UL * 30; // 30 min
        break;
      case STATE_FUTURE:
        pollIntervalMs = 60000UL * 10; // 10 min
        break;
      case STATE_PREGAME:
        pollIntervalMs = 15000;        // 15 sec
        break;
      case STATE_LIVE:
        pollIntervalMs = (finalDetectedMillis > 0) ? 3000 : (currentStatus.inIntermission ? 15000 : 3000);
        break;
      case STATE_FINAL:
        pollIntervalMs = (finalEnteredMillis > 0) ? 30000UL : (60000UL * 30);
        break;
      default:
        pollIntervalMs = 15000;
        break;
    }
  }

  void discoverGame(const String &teamSnapshot, uint32_t genSnapshot) {
    Serial.println("[NHL] Checking schedule for team: " + teamSnapshot);
    String url = "https://api-web.nhle.com/v1/club-schedule/" + teamSnapshot + "/week/now";

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
    http.begin(client, url);
    http.setUserAgent("NHL-GoalLight/1.0");
    http.setTimeout(10000);

    int code = http.GET();
    if (code == 301 || code == 302 || code == 307 || code == 308) {
      String redirectUrl = http.getLocation();
      if (redirectUrl.length() > 0) {
        http.end();
        http.begin(client, redirectUrl);
        code = http.GET();
      }
    }

    if (code != 200) {
      Serial.printf("[NHL] Schedule HTTP error: %d\n", code);
      http.end();
      lock();
      if (stateGeneration == genSnapshot) pollIntervalMs = 30000;
      unlock();
      return;
    }

    String payload = http.getString();
    http.end();

    lock();
    if (stateGeneration == genSnapshot) {
      parseSchedule(payload, teamSnapshot);
      adjustInterval();
    }
    unlock();
  }

  void parseSchedule(const String &payload, const String &team) {
    int gamesPos = payload.indexOf("\"games\":[");
    if (gamesPos < 0) {
      upcoming.valid = false;
      currentStatus.state = STATE_NO_GAME;
      return;
    }

    int searchPos = gamesPos + 8;
    bool foundActive = false;
    UpcomingGame bestFuture;
    bestFuture.valid = false;
    UpcomingGame lastFinished;
    lastFinished.valid = false;

    while (searchPos < (int)payload.length()) {
      int gameStart = payload.indexOf("{\"id\":", searchPos);
      if (gameStart < 0) break;

      int depth = 0;
      int gameEnd = -1;
      for (int i = gameStart; i < (int)payload.length(); i++) {
        if (payload[i] == '{') depth++;
        else if (payload[i] == '}') {
          depth--;
          if (depth == 0) {
            gameEnd = i;
            break;
          }
        }
      }
      if (gameEnd < 0) break;

      String gObj = payload.substring(gameStart, gameEnd + 1);
      searchPos = gameEnd + 1;

      int gId = extractInt(gObj, "\"id\":", 0);
      String gState = extractString(gObj, "\"gameState\":\"", 0);
      String gDate = extractString(gObj, "\"gameDate\":\"", 0);
      String gTime = extractString(gObj, "\"startTimeUTC\":\"", 0);

      String homeBlock = extractObject(gObj, "\"homeTeam\":", 0);
      String awayBlock = extractObject(gObj, "\"awayTeam\":", 0);
      String hAbbrev = extractString(homeBlock, "\"abbrev\":\"", 0);
      String aAbbrev = extractString(awayBlock, "\"abbrev\":\"", 0);
      String hName = extractString(homeBlock, "\"default\":\"", 0);
      String aName = extractString(awayBlock, "\"default\":\"", 0);

      String venueBlock = extractObject(gObj, "\"venue\":", 0);
      String venueName = extractString(venueBlock, "\"default\":\"", 0);

      String bcasts = "";
      int netSearch = 0;
      while ((netSearch = gObj.indexOf("\"network\":\"", netSearch)) >= 0) {
        String net = extractString(gObj, "\"network\":\"", netSearch);
        if (net.length() > 0 && bcasts.indexOf(net) < 0) {
          if (bcasts.length() > 0) bcasts += ", ";
          bcasts += net;
        }
        netSearch += 11;
      }

      bool isHome = (hAbbrev == team);
      String opp = isHome ? aAbbrev : hAbbrev;
      String oppName = isHome ? aName : hName;

      UpcomingGame gCandidate;
      gCandidate.valid = true;
      gCandidate.gameId = gId;
      gCandidate.date = gDate;
      gCandidate.timeUTC = gTime;
      gCandidate.opponent = opp;
      gCandidate.opponentName = oppName;
      gCandidate.homeAbbrev = hAbbrev;
      gCandidate.awayAbbrev = aAbbrev;
      gCandidate.homeName = hName;
      gCandidate.awayName = aName;
      gCandidate.isHome = isHome;
      gCandidate.venue = venueName;
      gCandidate.broadcasts = bcasts;
      gCandidate.gameState = gState;

      if (gState == "LIVE" || gState == "CRIT") {
        upcoming = gCandidate;
        currentStatus.gameId = gId;
        currentStatus.state = STATE_LIVE;
        currentStatus.homeAbbrev = hAbbrev;
        currentStatus.awayAbbrev = aAbbrev;
        foundActive = true;
        pollIntervalMs = 2000;
        Serial.printf("[NHL] LIVE GAME ACTIVE! %s vs %s (ID: %d)\n", aAbbrev.c_str(), hAbbrev.c_str(), gId);
        break;
      }

      if (gState == "PRE" || gState == "FUT") {
        if (!bestFuture.valid) {
          bestFuture = gCandidate;
        }
      } else if (gState == "FINAL" || gState == "OFF" || gState == "OVER") {
        lastFinished = gCandidate;
      }
    }

    if (!foundActive) {
      UpcomingGame picked;
      picked.valid = false;
      if (bestFuture.valid) {
        picked = bestFuture;
      } else if (lastFinished.valid) {
        picked = lastFinished;
      }

      if (picked.valid) {
        upcoming = picked;
        currentStatus.gameId = picked.gameId;
        finalEnteredMillis = 0;
        if (picked.gameState == "PRE") {
          currentStatus.state = STATE_PREGAME;
          pollIntervalMs = 15000;
        } else if (picked.gameState == "FINAL" || picked.gameState == "OFF" || picked.gameState == "OVER") {
          currentStatus.state = STATE_FINAL;
          pollIntervalMs = 60000UL * 30;
        } else {
          currentStatus.state = STATE_FUTURE;
          pollIntervalMs = 60000UL * 10;
        }
        Serial.printf("[NHL] Upcoming: %s vs %s on %s at %s (Venue: %s, TV: %s)\n",
                      picked.isHome ? picked.opponent.c_str() : team.c_str(),
                      picked.isHome ? team.c_str() : picked.opponent.c_str(),
                      picked.date.c_str(), picked.timeUTC.c_str(),
                      picked.venue.c_str(), picked.broadcasts.c_str());
      } else {
        upcoming.valid = false;
        finalEnteredMillis = 0;
        currentStatus.state = STATE_NO_GAME;
        pollIntervalMs = 60000UL * 30;
      }
    }
  }

  String formatPlayObject(const String &playObj, int homeId, int awayId) {
    int pNum = extractInt(playObj, "\"number\":", 0);
    if (pNum <= 0) pNum = currentStatus.period;
    String trem = extractString(playObj, "\"timeRemaining\":\"", 0);
    if (trem.length() == 0) {
      String tip = extractString(playObj, "\"timeInPeriod\":\"", 0);
      if (tip.length() > 0) {
        int colon = tip.indexOf(':');
        if (colon > 0) {
          int m = tip.substring(0, colon).toInt();
          int s = tip.substring(colon + 1).toInt();
          int totalElapsed = (m * 60) + s;
          int periodTotalSec = (pNum > 3) ? 300 : 1200;
          int remSec = (periodTotalSec > totalElapsed) ? (periodTotalSec - totalElapsed) : 0;
          char buf[16];
          snprintf(buf, sizeof(buf), "%02d:%02d", remSec / 60, remSec % 60);
          trem = String(buf);
        }
      }
    }
    if (trem.length() == 0) trem = currentStatus.timeRemaining;
    String typeDescKey = extractString(playObj, "\"typeDescKey\":\"", 0);
    int ownerId = extractInt(playObj, "\"eventOwnerTeamId\":", 0);
    String tm = (ownerId == homeId) ? currentStatus.homeAbbrev : ((ownerId == awayId) ? currentStatus.awayAbbrev : "");

    String prefix = "P" + String(pNum) + " " + trem + " - ";

    if (typeDescKey == "stoppage") {
      String reason = extractString(playObj, "\"reason\":\"", 0);
      if (reason.length() == 0) reason = "stoppage";
      reason.replace("-", " ");
      if (reason.length() > 0) reason[0] = toupper(reason[0]);
      return prefix + "Stoppage: " + reason;
    } else if (typeDescKey == "shot-on-goal") {
      String shotType = extractString(playObj, "\"shotType\":\"", 0);
      int aSog = extractInt(playObj, "\"awaySOG\":", 0);
      int hSog = extractInt(playObj, "\"homeSOG\":", 0);
      String stStr = (shotType.length() > 0) ? " (" + shotType + ")" : "";
      String sogStr = (aSog >= 0 && hSog >= 0) ? " [SOG: " + currentStatus.awayAbbrev + " " + String(aSog) + " - " + currentStatus.homeAbbrev + " " + String(hSog) + "]" : "";
      return prefix + "Shot on Goal: " + tm + stStr + sogStr;
    } else if (typeDescKey == "goal") {
      String shotType = extractString(playObj, "\"shotType\":\"", 0);
      int aSc = extractInt(playObj, "\"awayScore\":", 0);
      int hSc = extractInt(playObj, "\"homeScore\":", 0);
      String stStr = (shotType.length() > 0) ? " (" + shotType + ")" : "";
      String scStr = (aSc >= 0 && hSc >= 0) ? " [Score: " + currentStatus.awayAbbrev + " " + String(aSc) + " - " + currentStatus.homeAbbrev + " " + String(hSc) + "]" : "";
      return prefix + "GOAL: " + tm + stStr + scStr;
    } else if (typeDescKey == "penalty") {
      String desc = extractString(playObj, "\"descKey\":\"", 0);
      int dur = extractInt(playObj, "\"duration\":", 0);
      if (desc.length() == 0) desc = "penalty";
      desc.replace("-", " ");
      if (desc.length() > 0) desc[0] = toupper(desc[0]);
      return prefix + "Penalty: " + tm + " " + desc + " (" + String(dur > 0 ? dur : 2) + "m)";
    } else if (typeDescKey == "faceoff") {
      return prefix + "Faceoff: Won by " + tm;
    } else if (typeDescKey == "hit") {
      return prefix + "Hit by " + tm;
    } else if (typeDescKey == "blocked-shot") {
      return prefix + "Blocked Shot by " + tm;
    } else if (typeDescKey == "missed-shot") {
      String reason = extractString(playObj, "\"reason\":\"", 0);
      reason.replace("-", " ");
      return prefix + "Missed Shot: " + tm + (reason.length() > 0 ? " (" + reason + ")" : "");
    } else if (typeDescKey == "giveaway") {
      return prefix + "Giveaway: " + tm;
    } else if (typeDescKey == "takeaway") {
      return prefix + "Takeaway: " + tm;
    } else if (typeDescKey == "period-start") {
      return prefix + "Period " + String(pNum) + " Started";
    } else if (typeDescKey == "period-end") {
      return prefix + "Period " + String(pNum) + " Ended";
    } else if (typeDescKey.length() > 0) {
      typeDescKey.replace("-", " ");
      return prefix + typeDescKey;
    }
    return prefix + "Play in Progress";
  }

  static const char* stateName(NhlGameState s) {
    switch (s) {
      case STATE_NO_GAME: return "NO_GAME";
      case STATE_FUTURE:  return "FUTURE";
      case STATE_PREGAME: return "PREGAME";
      case STATE_LIVE:    return "LIVE";
      case STATE_FINAL:   return "FINAL";
      default:            return "UNKNOWN";
    }
  }

  void updateGameState(const String &stateStr) {
    NhlGameState prevState = currentStatus.state;
    if (stateStr == "FUT") currentStatus.state = STATE_FUTURE;
    else if (stateStr == "PRE") currentStatus.state = STATE_PREGAME;
    else if (stateStr == "LIVE" || stateStr == "CRIT") currentStatus.state = STATE_LIVE;
    else if (stateStr == "FINAL" || stateStr == "OFF" || stateStr == "OVER") {
      if (currentStatus.state == STATE_LIVE) {
        if (finalDetectedMillis == 0) finalDetectedMillis = millis();
        if (millis() - finalDetectedMillis >= (unsigned long)broadcastDelaySec * 1000UL) {
          currentStatus.state = STATE_FINAL;
          finalDetectedMillis = 0;
          if (finalEnteredMillis == 0) finalEnteredMillis = millis();
        }
      } else {
        currentStatus.state = STATE_FINAL;
        winCelebrated = true;
      }
    } else {
      finalDetectedMillis = 0;
      winCelebrated = false;
    }
    if (currentStatus.state != prevState) {
      eventLog.log("[NHL] State %s -> %s (%s vs %s, id=%d)",
                   stateName(prevState), stateName(currentStatus.state),
                   currentStatus.awayAbbrev.length() ? currentStatus.awayAbbrev.c_str() : "---",
                   currentStatus.homeAbbrev.length() ? currentStatus.homeAbbrev.c_str() : "---",
                   currentStatus.gameId);
    }
  }

  void checkVictory(int watchedScore, int opponentScore) {
    if (currentStatus.state == STATE_FINAL && !winCelebrated) {
      if (watchedScore > opponentScore) {
        pendingEvents.gameWin = true;
        winCelebrated = true;
        Serial.printf("[NHL] VICTORY! (%d - %d)\n", watchedScore, opponentScore);
      }
    } else if (currentStatus.state == STATE_LIVE) {
      winCelebrated = false;
    }
  }

  // Evaluates 4-digit NHL situationCode ("ABCD": AwayG, AwaySkaters, HomeSkaters, HomeG)
  void evaluateSituationCode(const String &sitCode) {
    if (sitCode.length() != 4) return;
    for (int i = 0; i < 4; i++) {
      if (!isDigit(sitCode[i])) return;
    }
    currentStatus.situationCode = sitCode;

    int awayG = sitCode[0] - '0';
    int awaySkaters = sitCode[1] - '0';
    int homeSkaters = sitCode[2] - '0';
    int homeG = sitCode[3] - '0';

    uint8_t newPpSide = 0;
    uint8_t newPpManAdv = 0;
    if (currentStatus.state == STATE_LIVE && !currentStatus.inIntermission) {
      if (awaySkaters > homeSkaters && homeSkaters < 5) {
        int effAdv = (awayG == 0 ? (awaySkaters - 1) : awaySkaters) - homeSkaters;
        if (effAdv >= 1) {
          newPpSide = 1;
          newPpManAdv = (effAdv >= 2) ? 2 : 1;
        }
      } else if (homeSkaters > awaySkaters && awaySkaters < 5) {
        int effAdv = (homeG == 0 ? (homeSkaters - 1) : homeSkaters) - awaySkaters;
        if (effAdv >= 1) {
          newPpSide = 2;
          newPpManAdv = (effAdv >= 2) ? 2 : 1;
        }
      }
    }

    bool isHome = (currentStatus.homeAbbrev == teamAbbrev);
    bool favNowPP = (newPpSide == (isHome ? 2 : 1));
    if (favNowPP && !currentStatus.powerPlayActive && !initialSnapshot) {
      pendingEvents.powerPlay = true;
    }
    if (newPpSide != currentStatus.ppSide || newPpManAdv != currentStatus.ppManAdv) {
      if (newPpSide > 0) {
        const String &ppTm = (newPpSide == 1) ? currentStatus.awayAbbrev : currentStatus.homeAbbrev;
        eventLog.log("[POWER PLAY] %s %s (%s)",
                     ppTm.length() ? ppTm.c_str() : teamAbbrev.c_str(),
                     (newPpManAdv >= 2) ? "2-man adv" : "power play",
                     sitCode.c_str());
      } else if (currentStatus.ppSide > 0) {
        eventLog.log("[POWER PLAY] Ended (%s)", sitCode.c_str());
      }
    }
    currentStatus.ppSide = newPpSide;
    currentStatus.ppManAdv = newPpManAdv;
    currentStatus.powerPlayActive = favNowPP;
  }

  // Shared parser for headBlock (gameState, teams/scores, periodDescriptor, clock)
  void parseClockAndScore(const String &headBlock, bool emitPeriodEvent, int &outHomeId, int &outAwayId) {
    String stateStr = extractString(headBlock, "\"gameState\":\"", 0);
    updateGameState(stateStr);

    String homeBlock = extractObject(headBlock, "\"homeTeam\":", 0);
    String awayBlock = extractObject(headBlock, "\"awayTeam\":", 0);

    String hAb = extractString(homeBlock, "\"abbrev\":\"", 0);
    String aAb = extractString(awayBlock, "\"abbrev\":\"", 0);
    if (hAb.length() > 0) currentStatus.homeAbbrev = hAb;
    if (aAb.length() > 0) currentStatus.awayAbbrev = aAb;

    int hSc = extractInt(homeBlock, "\"score\":", 0);
    int aSc = extractInt(awayBlock, "\"score\":", 0);
    if (hSc >= 0) currentStatus.homeScore = hSc;
    if (aSc >= 0) currentStatus.awayScore = aSc;

    outHomeId = extractInt(homeBlock, "\"id\":", 0);
    outAwayId = extractInt(awayBlock, "\"id\":", 0);

    int oldPeriod = currentStatus.period;
    bool wasInterm = currentStatus.inIntermission;

    String periodBlock = extractObject(headBlock, "\"periodDescriptor\":", 0);
    if (periodBlock.length() > 0) {
      int pNum = extractInt(periodBlock, "\"number\":", 0);
      if (pNum > 0) currentStatus.period = pNum;
    }
    if (currentStatus.period <= 0) currentStatus.period = 1;
    bool periodChanged = (currentStatus.period != oldPeriod);

    String clockBlock = extractObject(headBlock, "\"clock\":", 0);
    if (clockBlock.length() > 0) {
      int prevSecBeforeUpdate = currentStatus.secondsRemaining;
      int sec = extractInt(clockBlock, "\"secondsRemaining\":", 0);
      bool running = (clockBlock.indexOf("\"running\":true") >= 0);
      bool interm = (clockBlock.indexOf("\"inIntermission\":true") >= 0);

      if (sec >= 0) {
        if (periodChanged) {
          currentStatus.secondsRemaining = sec;
          lastClockTick = millis();
          if (emitPeriodEvent && !initialSnapshot && oldPeriod > 0 && currentStatus.period > 1) {
            pendingEvents.periodStart = true;
          }
        } else if (interm) {
          if (!wasInterm || currentStatus.secondsRemaining == 0) {
            currentStatus.secondsRemaining = sec;
            lastClockTick = millis();
            if (emitPeriodEvent && !initialSnapshot && !wasInterm && currentStatus.period >= 1) {
              pendingEvents.periodStart = true;
            }
          } else if (sec < currentStatus.secondsRemaining && (currentStatus.secondsRemaining - sec > 3)) {
            currentStatus.secondsRemaining = sec;
          }
        } else if (running && currentStatus.clockRunning) {
          if (sec < currentStatus.secondsRemaining && (currentStatus.secondsRemaining - sec > 3)) {
            currentStatus.secondsRemaining = sec;
          }
        } else if (!running && currentStatus.clockRunning) {
          currentStatus.secondsRemaining = sec;
          currentStatus.stoppageSecondsRemaining = sec;
        } else if (!running && !currentStatus.clockRunning) {
          currentStatus.secondsRemaining = sec;
          currentStatus.stoppageSecondsRemaining = sec;
        } else {
          currentStatus.secondsRemaining = sec;
          lastClockTick = millis();
        }
      }

      if (currentStatus.clockRunning && !running) {
        unsigned long nowMs = millis();
        unsigned long overshootMs = (!interm && sec >= 0 && sec > prevSecBeforeUpdate && (sec - prevSecBeforeUpdate) <= 25)
          ? ((unsigned long)(sec - prevSecBeforeUpdate) * 1000UL) : 0;
        currentStatus.lastStoppageMillis = (nowMs > overshootMs) ? (nowMs - overshootMs) : nowMs;
        currentStatus.lastResumeMillis = 0;
        currentStatus.stoppageSecondsRemaining = currentStatus.secondsRemaining;
        if (!interm && sec >= 0) {
          retroClampStoppageLocked(currentStatus.secondsRemaining, currentStatus.period, nowMs);
        }
        eventLog.log("[WHISTLE] P%d stopped at %02d:%02d", currentStatus.period, currentStatus.secondsRemaining / 60, currentStatus.secondsRemaining % 60);
      } else if (!currentStatus.clockRunning && !running) {
        if (!interm && sec >= 0) {
          retroClampStoppageLocked(currentStatus.secondsRemaining, currentStatus.period, millis());
        }
      } else if (!currentStatus.clockRunning && running) {
        unsigned long nowMs = millis();
        unsigned long stopDuration = (currentStatus.lastStoppageMillis > 0) ? ((nowMs - currentStatus.lastStoppageMillis) / 1000UL) : 0;
        unsigned long elapsedPlayMs = 0;
        if (currentStatus.stoppageSecondsRemaining > sec && currentStatus.stoppageSecondsRemaining <= 1200) {
          elapsedPlayMs = (unsigned long)(currentStatus.stoppageSecondsRemaining - sec) * 1000UL;
        }
        currentStatus.lastResumeMillis = (nowMs > elapsedPlayMs) ? (nowMs - elapsedPlayMs) : nowMs;
        recordResumeTimestamp(currentStatus.lastResumeMillis);
        if (elapsedPlayMs > 0 && elapsedPlayMs <= 30000UL) {
          retroBackfillResumeLocked(currentStatus.stoppageSecondsRemaining, sec, currentStatus.period, currentStatus.lastResumeMillis, nowMs);
        }
        currentStatus.lastStoppageMillis = 0;
        lastClockTick = nowMs;
        eventLog.log("[PUCK DROP] P%d resumed at %02d:%02d (stoppage was %lus)", currentStatus.period, currentStatus.secondsRemaining / 60, currentStatus.secondsRemaining % 60, stopDuration);
      }

      currentStatus.clockRunning = running;
      currentStatus.inIntermission = interm;
      if (wasInterm != interm) {
        pendingEvents.intermissionChanged = true;
        pendingEvents.inIntermission = interm;
        eventLog.log("[NHL] Intermission %s (P%d %02d:%02d)", interm ? "ON" : "OFF",
                     currentStatus.period, currentStatus.secondsRemaining / 60, currentStatus.secondsRemaining % 60);
      } else if (periodChanged && oldPeriod > 0) {
        eventLog.log("[NHL] Period %d started (%02d:%02d)",
                     currentStatus.period, currentStatus.secondsRemaining / 60, currentStatus.secondsRemaining % 60);
      }

      if (currentStatus.inIntermission) {
        currentStatus.clockRunning = false;
        if (sec > 0) {
          char buf[16];
          snprintf(buf, sizeof(buf), "%02d:%02d", sec / 60, sec % 60);
          currentStatus.timeRemaining = String(buf);
        } else {
          String tr = extractString(clockBlock, "\"timeRemaining\":\"", 0);
          if (tr.length() > 0 && tr != "00:00" && tr != "0:00") {
            currentStatus.timeRemaining = tr;
          } else {
            currentStatus.timeRemaining = "Intermission";
          }
        }
      } else if (sec >= 0) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%02d:%02d", currentStatus.secondsRemaining / 60, currentStatus.secondsRemaining % 60);
        currentStatus.timeRemaining = String(buf);
      } else {
        currentStatus.timeRemaining = extractString(clockBlock, "\"timeRemaining\":\"", 0);
      }
    }
  }

  void finalizeScoresAndSignals() {
    int watchedScore = (currentStatus.homeAbbrev == teamAbbrev) ? currentStatus.homeScore : currentStatus.awayScore;
    int opponentScore = (currentStatus.homeAbbrev == teamAbbrev) ? currentStatus.awayScore : currentStatus.homeScore;

    adjustInterval();

    if (initialSnapshot) {
      lastWatchedScore = watchedScore;
      lastOpponentScore = opponentScore;
      initialSnapshot = false;
      eventLog.log("[NHL] Snapshot %s %d - %d %s (P%d %s, age %ds)",
                   currentStatus.awayAbbrev.c_str(), currentStatus.awayScore,
                   currentStatus.homeScore, currentStatus.homeAbbrev.c_str(),
                   currentStatus.period, currentStatus.timeRemaining.c_str(),
                   currentStatus.apiCacheAge);
      return;
    }

    if (watchedScore > lastWatchedScore) {
      eventLog.log("[NHL] TEAM GOAL %s (%d->%d) P%d %s age %ds",
                   teamAbbrev.c_str(), lastWatchedScore, watchedScore,
                   currentStatus.period, currentStatus.timeRemaining.c_str(),
                   currentStatus.apiCacheAge);
      currentStatus.lastGoalDetectedMillis = millis();
      currentStatus.lastGoalCacheAge = currentStatus.apiCacheAge;
      currentStatus.lastGoalWasTeam = true;
      pendingEvents.teamGoal = true;
      retroBackfillScoreLocked(currentStatus.awayScore, currentStatus.homeScore, currentStatus.period,
                               currentStatus.lastStoppageMillis, millis());
    } else if (opponentScore > lastOpponentScore) {
      eventLog.log("[NHL] OPP GOAL (%d->%d) P%d %s age %ds",
                   lastOpponentScore, opponentScore,
                   currentStatus.period, currentStatus.timeRemaining.c_str(),
                   currentStatus.apiCacheAge);
      currentStatus.lastGoalDetectedMillis = millis();
      currentStatus.lastGoalCacheAge = currentStatus.apiCacheAge;
      currentStatus.lastGoalWasTeam = false;
      pendingEvents.opponentGoal = true;
      retroBackfillScoreLocked(currentStatus.awayScore, currentStatus.homeScore, currentStatus.period,
                               currentStatus.lastStoppageMillis, millis());
    }
    if (watchedScore < lastWatchedScore) {
      eventLog.log("[NHL] TEAM GOAL OVERTURNED (%d->%d) P%d %s",
                   lastWatchedScore, watchedScore,
                   currentStatus.period, currentStatus.timeRemaining.c_str());
      pendingEvents.teamGoalCancelled = true;
      retroBackfillScoreLocked(currentStatus.awayScore, currentStatus.homeScore, currentStatus.period,
                               currentStatus.lastStoppageMillis, millis());
    }
    if (opponentScore < lastOpponentScore) {
      eventLog.log("[NHL] OPP GOAL OVERTURNED (%d->%d) P%d %s",
                   lastOpponentScore, opponentScore,
                   currentStatus.period, currentStatus.timeRemaining.c_str());
      pendingEvents.opponentGoalCancelled = true;
      retroBackfillScoreLocked(currentStatus.awayScore, currentStatus.homeScore, currentStatus.period,
                               currentStatus.lastStoppageMillis, millis());
    }

    checkVictory(watchedScore, opponentScore);

    lastWatchedScore = watchedScore;
    lastOpponentScore = opponentScore;
  }

  void pollGameCenter(const String &teamSnapshot, int gameIdSnapshot, uint32_t genSnapshot) {
    String url = "https://api-web.nhle.com/v1/gamecenter/" + String(gameIdSnapshot) + "/play-by-play?_=" + String(millis());

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.begin(client, url);
    http.setUserAgent("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko)");
    http.setTimeout(8000);

    const char *headerKeys[] = {"Date", "Age"};
    http.collectHeaders(headerKeys, 2);

    int code = http.GET();
    if (code != 200) {
      Serial.printf("[NHL] play-by-play error %d, falling back to landing\n", code);
      http.end();
      pollLandingFallback(teamSnapshot, gameIdSnapshot, genSnapshot);
      return;
    }

    String srvDate = http.hasHeader("Date") ? http.header("Date") : "";
    int srvAge = http.hasHeader("Age") ? http.header("Age").toInt() : 0;

    WiFiClient *stream = http.getStreamPtr();
    String headBlock = "";
    headBlock.reserve(3072);

    const size_t ROLLING_CAP = 4096;
    char *rollingBuf = (char*)malloc(ROLLING_CAP + 1);
    uint8_t *buf = (uint8_t*)malloc(1024);
    if (!rollingBuf || !buf) {
      free(buf);
      free(rollingBuf);
      http.end();
      Serial.println("[NHL] OOM allocating stream buffers");
      return;
    }
    size_t rollingLen = 0;
    rollingBuf[0] = '\0';

    unsigned long streamStart = millis();

    while (http.connected() && (millis() - streamStart < 6000)) {
      if (paused) break;
      size_t avail = stream->available();
      if (avail > 0) {
        size_t toRead = (avail > 1023) ? 1023 : avail;
        int c = stream->readBytes((char*)buf, toRead);
        if (c > 0) {
          buf[c] = '\0';
          if (headBlock.length() < 3000) {
            headBlock += (char*)buf;
            if (headBlock.length() > 3000) {
              headBlock = headBlock.substring(0, 3000);
            }
          }

          if (rollingLen + (size_t)c > ROLLING_CAP) {
            size_t keep = (c >= (int)ROLLING_CAP) ? 0 : (ROLLING_CAP - (size_t)c);
            if (keep > 0) {
              memmove(rollingBuf, rollingBuf + (rollingLen - keep), keep);
            }
            size_t copyBytes = (c > (int)ROLLING_CAP) ? ROLLING_CAP : (size_t)c;
            memcpy(rollingBuf + keep, buf + (c - copyBytes), copyBytes);
            rollingLen = keep + copyBytes;
          } else {
            memcpy(rollingBuf + rollingLen, buf, c);
            rollingLen += c;
          }
          rollingBuf[rollingLen] = '\0';

          if (strstr(rollingBuf, "],\"rosterSpots\":") != nullptr) {
            break;
          }
        }
      } else {
        vTaskDelay(pdMS_TO_TICKS(2));
      }
    }
    http.end();
    free(buf);

    if (paused) {
      free(rollingBuf);
      return;
    }

    if (headBlock.length() < 200) {
      free(rollingBuf);
      Serial.println("[NHL] Incomplete payload from play-by-play stream");
      pollLandingFallback(teamSnapshot, gameIdSnapshot, genSnapshot);
      return;
    }

    String rollingStr(rollingBuf);
    free(rollingBuf);

    lock();
    if (stateGeneration != genSnapshot) {
      unlock();
      return;
    }

    if (srvDate.length() > 0) currentStatus.apiServerDate = srvDate;
    currentStatus.apiCacheAge = srvAge;
    currentStatus.lastPollEpoch = (unsigned long)time(nullptr);

    int homeId = 0, awayId = 0;
    parseClockAndScore(headBlock, true, homeId, awayId);

    int rPos = rollingStr.indexOf("],\"rosterSpots\":");
    String playsEnd = (rPos >= 0) ? rollingStr.substring(0, rPos) : rollingStr;
    int lastPlayStart = playsEnd.lastIndexOf("{\"eventId\":");

    String sitCode = "";
    if (lastPlayStart >= 0) {
      String playObj = playsEnd.substring(lastPlayStart);
      sitCode = extractString(playObj, "\"situationCode\":\"", 0);
      String newPlay = formatPlayObject(playObj, homeId, awayId);
      if (newPlay != currentStatus.lastPlay && newPlay.length() > 0) {
        if (currentStatus.recentPlayCount == 0) {
          int prevPlayStart = playsEnd.lastIndexOf("{\"eventId\":", lastPlayStart - 1);
          if (prevPlayStart >= 0) {
            String prevObj = playsEnd.substring(prevPlayStart, lastPlayStart);
            String prevPlay = formatPlayObject(prevObj, homeId, awayId);
            if (prevPlay.length() > 0 && prevPlay != newPlay) {
              currentStatus.recentPlays[1].desc = prevPlay;
              currentStatus.recentPlays[1].arrivalMillis = millis() - 30000;
              currentStatus.recentPlays[1].arrivalEpoch = (unsigned long)time(nullptr) - 30;
              currentStatus.recentPlayCount = 2;
            }
          }
        }
        currentStatus.lastPlay = newPlay;
        currentStatus.lastPlayMillis = millis();
        currentStatus.lastPlayEpoch = (unsigned long)time(nullptr);
        for (int i = MAX_RECENT_PLAYS - 1; i > 0; i--) {
          currentStatus.recentPlays[i] = currentStatus.recentPlays[i - 1];
        }
        currentStatus.recentPlays[0].desc = newPlay;
        currentStatus.recentPlays[0].arrivalMillis = currentStatus.lastPlayMillis;
        currentStatus.recentPlays[0].arrivalEpoch = currentStatus.lastPlayEpoch;
        if (currentStatus.recentPlayCount < MAX_RECENT_PLAYS) currentStatus.recentPlayCount++;
        if (newPlay.indexOf("Faceoff:") >= 0 &&
            (currentStatus.recentResumeCount == 0 || (millis() - currentStatus.recentResumes[0] > 8000UL))) {
          recordResumeTimestamp(millis());
        }
      }
    } else if (currentStatus.state == STATE_LIVE) {
      if (currentStatus.lastPlay.length() == 0) {
        currentStatus.lastPlay = "P" + String(currentStatus.period) + " " + currentStatus.timeRemaining + " - Live Play in Progress";
        currentStatus.lastPlayMillis = millis();
        currentStatus.lastPlayEpoch = (unsigned long)time(nullptr);
      }
    } else if (currentStatus.state == STATE_FINAL) {
      currentStatus.lastPlay = "Game Final: " + currentStatus.awayAbbrev + " " + String(currentStatus.awayScore) + " - " + currentStatus.homeAbbrev + " " + String(currentStatus.homeScore);
    } else if (currentStatus.state == STATE_PREGAME) {
      currentStatus.lastPlay = "Pre-Game Warmups in Progress";
    }

    if (sitCode.length() == 0) {
      sitCode = extractString(headBlock, "\"situationCode\":\"", 0);
    }
    evaluateSituationCode(sitCode);
    finalizeScoresAndSignals();
    recordTvSampleLocked(millis());
    unlock();
  }

  void pollLandingFallback(const String &teamSnapshot, int gameIdSnapshot, uint32_t genSnapshot) {
    String url = "https://api-web.nhle.com/v1/gamecenter/" + String(gameIdSnapshot) + "/landing?_=" + String(millis());

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.begin(client, url);
    http.setUserAgent("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko)");
    http.setTimeout(8000);

    const char *headerKeys[] = {"Date", "Age"};
    http.collectHeaders(headerKeys, 2);

    int code = http.GET();
    if (code != 200) {
      Serial.printf("[NHL] Landing HTTP error: %d\n", code);
      http.end();
      return;
    }

    String srvDate = http.hasHeader("Date") ? http.header("Date") : "";
    int srvAge = http.hasHeader("Age") ? http.header("Age").toInt() : 0;

    // Stream only the top 4KB header block instead of buffering the entire landing JSON
    WiFiClient *stream = http.getStreamPtr();
    String headBlock = "";
    headBlock.reserve(4096);
    uint8_t buf[512];
    unsigned long streamStart = millis();

    while (http.connected() && headBlock.length() < 4096 && (millis() - streamStart < 5000)) {
      if (paused) break;
      size_t avail = stream->available();
      if (avail > 0) {
        size_t toRead = (avail > sizeof(buf) - 1) ? sizeof(buf) - 1 : avail;
        int c = stream->readBytes((char*)buf, toRead);
        if (c > 0) {
          buf[c] = '\0';
          headBlock += (char*)buf;
        }
      } else {
        vTaskDelay(pdMS_TO_TICKS(2));
      }
    }
    http.end();

    if (paused || headBlock.length() < 150) {
      return;
    }

    lock();
    if (stateGeneration != genSnapshot) {
      unlock();
      return;
    }

    if (srvDate.length() > 0) currentStatus.apiServerDate = srvDate;
    currentStatus.apiCacheAge = srvAge;
    currentStatus.lastPollEpoch = (unsigned long)time(nullptr);

    int homeId = 0, awayId = 0;
    parseClockAndScore(headBlock, false, homeId, awayId);

    String sitCode = extractString(headBlock, "\"situationCode\":\"", 0);
    evaluateSituationCode(sitCode);
    finalizeScoresAndSignals();
    recordTvSampleLocked(millis());
    unlock();
  }

  int extractInt(const String &text, const char *marker, int startPos) {
    int pos = text.indexOf(marker, startPos);
    if (pos < 0) return -1;
    pos += strlen(marker);
    while (pos < (int)text.length() && !isDigit(text[pos]) && text[pos] != '-') pos++;
    if (pos >= (int)text.length()) return -1;
    bool neg = false;
    if (text[pos] == '-') {
      neg = true;
      pos++;
    }
    if (pos >= (int)text.length() || !isDigit(text[pos])) return -1;
    int val = 0;
    while (pos < (int)text.length() && isDigit(text[pos])) {
      val = val * 10 + (text[pos] - '0');
      pos++;
    }
    return neg ? -val : val;
  }

  String extractString(const String &text, const char *marker, int startPos) {
    int pos = text.indexOf(marker, startPos);
    if (pos < 0) return "";
    pos += strlen(marker);
    int end = text.indexOf("\"", pos);
    if (end < 0) return "";
    return text.substring(pos, end);
  }

  String extractObject(const String &text, const char *marker, int startPos) {
    int pos = text.indexOf(marker, startPos);
    if (pos < 0) return "";
    int objStart = text.indexOf("{", pos);
    if (objStart < 0) return "";
    int depth = 0;
    for (int i = objStart; i < (int)text.length(); i++) {
      if (text[i] == '{') depth++;
      else if (text[i] == '}') {
        depth--;
        if (depth == 0) return text.substring(objStart, i + 1);
      }
    }
    return "";
  }
};
