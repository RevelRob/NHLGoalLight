#pragma once
#include <Arduino.h>
#include <time.h>

#define MAX_EVENT_LOGS 160

struct EventLogItem {
  uint32_t seq;
  uint32_t ms;
  uint32_t epoch;
  char text[128];
};

class EventLogManager {
public:
  void log(const char* fmt, ...) {
    char buf[128];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    Serial.println(buf);

    time_t nowEpoch = time(nullptr);
    uint32_t ep = (nowEpoch > 1700000000) ? (uint32_t)nowEpoch : 0;

    portENTER_CRITICAL(&logMux);
    items[head].seq = nextSeq++;
    items[head].ms = millis();
    items[head].epoch = ep;
    strncpy(items[head].text, buf, sizeof(items[head].text) - 1);
    items[head].text[sizeof(items[head].text) - 1] = '\0';

    head = (head + 1) % MAX_EVENT_LOGS;
    if (count < MAX_EVENT_LOGS) count++;
    portEXIT_CRITICAL(&logMux);
  }

  uint32_t getLastSeq() {
    uint32_t s = 0;
    portENTER_CRITICAL(&logMux);
    s = (nextSeq > 1) ? (nextSeq - 1) : 0;
    portEXIT_CRITICAL(&logMux);
    return s;
  }

  String getText(uint32_t sinceSeq = 0) {
    EventLogItem *snapshot = (EventLogItem*)malloc(MAX_EVENT_LOGS * sizeof(EventLogItem));
    if (!snapshot) return String();

    int snapCount = 0;
    int start = 0;

    portENTER_CRITICAL(&logMux);
    snapCount = count;
    start = (count < MAX_EVENT_LOGS) ? 0 : head;
    for (int i = 0; i < snapCount; i++) {
      snapshot[i] = items[(start + i) % MAX_EVENT_LOGS];
    }
    portEXIT_CRITICAL(&logMux);

    String out;
    out.reserve(snapCount * 84 + 160);
    if (sinceSeq == 0) {
      out = "=== NHL GOAL LIGHT LIVE TELEMETRY LOG ===\n";
      out += "Uptime: " + String(millis() / 1000UL) + "s | Buffered: " + String(snapCount) + "\n\n";
    }
    for (int i = 0; i < snapCount; i++) {
      if (snapshot[i].seq <= sinceSeq) continue;
      uint32_t s = snapshot[i].ms / 1000UL;
      char h[36];
      snprintf(h, sizeof(h), "[+%02u:%02u:%02u #%lu] ",
               (unsigned)(s / 3600), (unsigned)((s / 60) % 60), (unsigned)(s % 60),
               (unsigned long)snapshot[i].seq);
      out += String(h) + String(snapshot[i].text) + "\n";
    }
    free(snapshot);
    return out;
  }

  String getJsonSince(uint32_t sinceSeq, uint32_t &outLastSeq) {
    int matchCount = 0;
    portENTER_CRITICAL(&logMux);
    outLastSeq = (nextSeq > 1) ? (nextSeq - 1) : 0;
    int start = (count < MAX_EVENT_LOGS) ? 0 : head;
    for (int i = 0; i < count; i++) {
      if (items[(start + i) % MAX_EVENT_LOGS].seq > sinceSeq) matchCount++;
    }
    portEXIT_CRITICAL(&logMux);

    if (matchCount == 0) {
      return "[]";
    }

    int cap = min(matchCount + 4, MAX_EVENT_LOGS);
    EventLogItem *snapshot = (EventLogItem*)malloc((size_t)cap * sizeof(EventLogItem));
    if (!snapshot) {
      return "[]";
    }

    int snapCount = 0;
    portENTER_CRITICAL(&logMux);
    outLastSeq = (nextSeq > 1) ? (nextSeq - 1) : 0;
    start = (count < MAX_EVENT_LOGS) ? 0 : head;
    for (int i = 0; i < count && snapCount < cap; i++) {
      const EventLogItem &it = items[(start + i) % MAX_EVENT_LOGS];
      if (it.seq > sinceSeq) {
        snapshot[snapCount++] = it;
      }
    }
    portEXIT_CRITICAL(&logMux);

    String out = "[";
    for (int i = 0; i < snapCount; i++) {
      if (i > 0) out += ",";
      out += "{\"seq\":" + String(snapshot[i].seq) + ",";
      out += "\"ms\":" + String(snapshot[i].ms) + ",";
      out += "\"epoch\":" + String(snapshot[i].epoch) + ",";
      out += "\"text\":\"";
      appendJsonEscaped(out, snapshot[i].text);
      out += "\"}";
    }
    out += "]";
    free(snapshot);
    return out;
  }

private:
  EventLogItem items[MAX_EVENT_LOGS];
  int head = 0;
  int count = 0;
  uint32_t nextSeq = 1;
  portMUX_TYPE logMux = portMUX_INITIALIZER_UNLOCKED;

  static void appendJsonEscaped(String &out, const char* s) {
    if (!s) return;
    for (size_t i = 0; s[i] != '\0'; i++) {
      char c = s[i];
      if (c == '\\') out += "\\\\";
      else if (c == '"') out += "\\\"";
      else if (c == '\n') out += "\\n";
      else if (c == '\r') out += "\\r";
      else if (c == '\t') out += "\\t";
      else if ((uint8_t)c >= 0x20) out += c;
    }
  }
};

extern EventLogManager eventLog;
