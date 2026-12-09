#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include "Config.h"

class ImprovSerial {
public:
  typedef bool (*IsConnectedFn)(String &outUrl);
  typedef bool (*ProvisionFn)(const String &ssid, const String &pass, String &outUrl);

private:
  static constexpr uint8_t VERSION = 0x01;
  static constexpr uint8_t TYPE_CURRENT_STATE = 0x01;
  static constexpr uint8_t TYPE_ERROR_STATE   = 0x02;
  static constexpr uint8_t TYPE_RPC           = 0x03;
  static constexpr uint8_t TYPE_RPC_RESPONSE  = 0x04;

  static constexpr uint8_t STATE_STOPPED      = 0x00;
  static constexpr uint8_t STATE_AWAITING     = 0x01;
  static constexpr uint8_t STATE_AUTHORIZED   = 0x02;
  static constexpr uint8_t STATE_PROVISIONING = 0x03;
  static constexpr uint8_t STATE_PROVISIONED  = 0x04;

  static constexpr uint8_t ERR_NONE              = 0x00;
  static constexpr uint8_t ERR_INVALID_RPC       = 0x01;
  static constexpr uint8_t ERR_UNKNOWN_RPC       = 0x02;
  static constexpr uint8_t ERR_UNABLE_TO_CONNECT = 0x03;

  static constexpr uint8_t CMD_WIFI_SETTINGS  = 0x01;
  static constexpr uint8_t CMD_GET_STATE      = 0x02;
  static constexpr uint8_t CMD_GET_INFO       = 0x03;
  static constexpr uint8_t CMD_GET_NETWORKS   = 0x04;

  uint8_t rxBuf[270];
  uint16_t rxPos = 0;
  uint8_t expectedLen = 0;
  unsigned long lastRxMs = 0;
  unsigned long lastActivityMs = 0;

  void resetRx() {
    rxPos = 0;
    expectedLen = 0;
  }

  void sendPacket(uint8_t type, const uint8_t *payload, uint8_t len) {
    uint8_t hdr[9] = { 'I', 'M', 'P', 'R', 'O', 'V', VERSION, type, len };
    uint32_t sum = 0;
    for (int i = 0; i < 9; i++) sum += hdr[i];
    for (uint8_t i = 0; i < len; i++) sum += payload[i];
    uint8_t csum = (uint8_t)(sum & 0xFF);
    Serial.write(hdr, 9);
    if (len > 0 && payload != nullptr) Serial.write(payload, len);
    Serial.write(csum);
    Serial.write('\n');
  }

  void sendState(uint8_t state) {
    sendPacket(TYPE_CURRENT_STATE, &state, 1);
  }

  void sendError(uint8_t err) {
    sendPacket(TYPE_ERROR_STATE, &err, 1);
  }

  void sendRpcStrings(uint8_t cmd, const String *items, int count) {
    uint8_t buf[255];
    int totalDataLen = 0;
    for (int i = 0; i < count; i++) {
      int sl = items[i].length();
      if (sl > 200) sl = 200;
      if (2 + totalDataLen + 1 + sl > 254) break;
      buf[2 + totalDataLen] = (uint8_t)sl;
      memcpy(&buf[2 + totalDataLen + 1], items[i].c_str(), sl);
      totalDataLen += 1 + sl;
    }
    buf[0] = cmd;
    buf[1] = (uint8_t)totalDataLen;
    sendPacket(TYPE_RPC_RESPONSE, buf, (uint8_t)(2 + totalDataLen));
  }

  void processPacket(const char *deviceName, IsConnectedFn isConnected, ProvisionFn onProvision) {
    uint8_t type = rxBuf[7];
    uint8_t len = rxBuf[8];
    const uint8_t *data = &rxBuf[9];

    uint32_t sum = 0;
    for (uint16_t i = 0; i < (uint16_t)(9 + len); i++) sum += rxBuf[i];
    if ((uint8_t)(sum & 0xFF) != rxBuf[9 + len]) {
      sendError(ERR_INVALID_RPC);
      return;
    }

    lastActivityMs = millis();
    if (type != TYPE_RPC || len < 2) {
      sendError(ERR_INVALID_RPC);
      return;
    }

    uint8_t cmd = data[0];
    uint8_t cmdLen = data[1];
    const uint8_t *cmdData = &data[2];
    if ((uint16_t)(2 + cmdLen) > len) {
      sendError(ERR_INVALID_RPC);
      return;
    }

    if (cmd == CMD_GET_STATE) {
      String url = "";
      if (isConnected && isConnected(url)) {
        sendState(STATE_PROVISIONED);
        sendRpcStrings(CMD_GET_STATE, &url, 1);
      } else {
        sendState(STATE_AUTHORIZED);
      }
    } else if (cmd == CMD_GET_INFO) {
      String info[4] = {
        "NHL Goal Light",
        FIRMWARE_VERSION,
        "ESP32-S3",
        (deviceName && strlen(deviceName) > 0) ? String(deviceName) : String("NHL Goal Light")
      };
      sendRpcStrings(CMD_GET_INFO, info, 4);
    } else if (cmd == CMD_GET_NETWORKS) {
      if (WiFi.getMode() == WIFI_MODE_AP) {
        WiFi.mode(WIFI_AP_STA);
        delay(50);
      }
      int n = WiFi.scanNetworks(false, false);
      if (n > 0) {
        String seenSsid[20];
        int seenRssi[20];
        bool seenSec[20];
        int uniqueCount = 0;
        for (int i = 0; i < n; i++) {
          String s = WiFi.SSID(i);
          if (s.length() == 0) continue;
          int r = WiFi.RSSI(i);
          bool sec = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
          int found = -1;
          for (int k = 0; k < uniqueCount; k++) {
            if (seenSsid[k] == s) { found = k; break; }
          }
          if (found >= 0) {
            if (r > seenRssi[found]) {
              seenRssi[found] = r;
              seenSec[found] = sec;
            }
          } else if (uniqueCount < 20) {
            seenSsid[uniqueCount] = s;
            seenRssi[uniqueCount] = r;
            seenSec[uniqueCount] = sec;
            uniqueCount++;
          }
        }
        for (int i = 0; i < uniqueCount; i++) {
          String row[3] = { seenSsid[i], String(seenRssi[i]), seenSec[i] ? "YES" : "NO" };
          sendRpcStrings(CMD_GET_NETWORKS, row, 3);
        }
      }
      WiFi.scanDelete();
      sendRpcStrings(CMD_GET_NETWORKS, nullptr, 0);
    } else if (cmd == CMD_WIFI_SETTINGS) {
      if (cmdLen < 2) {
        sendError(ERR_INVALID_RPC);
        return;
      }
      uint8_t ssidLen = cmdData[0];
      if (1 + ssidLen >= cmdLen) {
        sendError(ERR_INVALID_RPC);
        return;
      }
      String ssid = "";
      ssid.reserve(ssidLen + 1);
      for (uint8_t i = 0; i < ssidLen; i++) ssid += (char)cmdData[1 + i];

      uint8_t passLen = cmdData[1 + ssidLen];
      if (2 + ssidLen + passLen > cmdLen) {
        sendError(ERR_INVALID_RPC);
        return;
      }
      String pass = "";
      pass.reserve(passLen + 1);
      for (uint8_t i = 0; i < passLen; i++) pass += (char)cmdData[2 + ssidLen + i];

      sendError(ERR_NONE);
      sendState(STATE_PROVISIONING);

      String url = "";
      if (onProvision && onProvision(ssid, pass, url)) {
        sendState(STATE_PROVISIONED);
        sendRpcStrings(CMD_WIFI_SETTINGS, &url, 1);
      } else {
        sendError(ERR_UNABLE_TO_CONNECT);
        sendState(STATE_AUTHORIZED);
      }
    } else {
      sendError(ERR_UNKNOWN_RPC);
    }
  }

public:
  bool isRecentlyActive() const {
    return (lastActivityMs > 0) && (millis() - lastActivityMs < 30000UL);
  }

  void handleSerial(const char *deviceName, IsConnectedFn isConnected, ProvisionFn onProvision) {
    unsigned long now = millis();
    if (rxPos > 0 && (now - lastRxMs > 500UL)) {
      resetRx();
    }

    while (Serial.available() > 0) {
      uint8_t b = (uint8_t)Serial.read();
      lastRxMs = millis();

      if (rxPos < 6) {
        static constexpr char HDR[6] = { 'I', 'M', 'P', 'R', 'O', 'V' };
        if (b == (uint8_t)HDR[rxPos]) {
          rxBuf[rxPos++] = b;
        } else if (b == 'I') {
          rxBuf[0] = 'I';
          rxPos = 1;
        } else {
          resetRx();
        }
        continue;
      }

      rxBuf[rxPos++] = b;

      if (rxPos == 7 && b != VERSION) {
        sendError(ERR_INVALID_RPC);
        resetRx();
        continue;
      }

      if (rxPos == 9) {
        expectedLen = b;
      }

      if (rxPos >= 10 && rxPos == (uint16_t)(10 + expectedLen)) {
        processPacket(deviceName, isConnected, onProvision);
        resetRx();
      } else if (rxPos >= sizeof(rxBuf)) {
        resetRx();
      }
    }
  }
};
