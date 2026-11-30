#pragma once
#include <Arduino.h>

#define MAX_EVENT_LOGS 80

struct EventLogItem {
  uint32_t ms;
  char text[80];
};

class EventLogManager {
public:
  void log(const char* fmt, ...) {
    char buf[80];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    Serial.println(buf);

    portENTER_CRITICAL(&logMux);
    items[head].ms = millis();
    strncpy(items[head].text, buf, sizeof(items[head].text) - 1);
    items[head].text[sizeof(items[head].text) - 1] = '\0';

    head = (head + 1) % MAX_EVENT_LOGS;
    if (count < MAX_EVENT_LOGS) count++;
    portEXIT_CRITICAL(&logMux);
  }

  String getText() {
    EventLogItem snapshot[MAX_EVENT_LOGS];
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
    out.reserve(snapCount * 64 + 128);
    out = "=== NHL GOAL LIGHT VERBOSE LOG ===\n";
    out += "Uptime: " + String(millis() / 1000UL) + "s | Entries: " + String(snapCount) + "\n\n";
    for (int i = 0; i < snapCount; i++) {
      uint32_t s = snapshot[i].ms / 1000UL;
      char h[24];
      snprintf(h, sizeof(h), "[+%02u:%02u:%02u] ", (s / 3600), (s / 60) % 60, s % 60);
      out += String(h) + String(snapshot[i].text) + "\n";
    }
    return out;
  }

private:
  EventLogItem items[MAX_EVENT_LOGS];
  int head = 0;
  int count = 0;
  portMUX_TYPE logMux = portMUX_INITIALIZER_UNLOCKED;
};

extern EventLogManager eventLog;
