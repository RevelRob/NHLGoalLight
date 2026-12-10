#pragma once
#include <Arduino.h>
#include <ESP_I2S.h>
#include <LittleFS.h>
#include <math.h>
#include "Config.h"

#if ENABLE_MICROSD_MODULE
#include <SPI.h>
#include <SD.h>
#endif

// 6 volume presets (0 = Mute, 1 = 15%, 2 = 35%, 3 = 60%, 4 = 85%, 5 = 100%)
const float VOLUME_FACTORS[6] = {0.0f, 0.15f, 0.35f, 0.60f, 0.85f, 1.0f};

enum SoundTrack {
  TRACK_NONE          = 0,
  TRACK_GOAL_HORN     = 1,
  TRACK_GAME_START    = 2,
  TRACK_PERIOD_HORN   = 3,
  TRACK_WIN_FANFARE   = 4,
  TRACK_TEST_HORN     = 5,
  TRACK_OPPONENT_BUZZ = 6,
  TRACK_SWEEP         = 7
};

class AudioEngine {
private:
  static constexpr const char* CUSTOM_HORN_PATH = "/horn.adpcm";
  static constexpr size_t CUSTOM_HORN_MAX_BYTES = 104000;

  I2SClass i2s;
  bool i2sReady;
  bool sdReady;
  bool fsReady;
  bool customHornReady;
  uint32_t customHornSize;
  uint16_t customHornMs;
  volatile uint8_t volumeIndex;
  volatile bool isPlaying;
  volatile SoundTrack currentTrack;
  volatile unsigned long trackStartTime;
  volatile uint32_t trackDurationMs;
  volatile bool chirpRequested;
  volatile bool stopRequested;
  volatile bool filesPaused;
  volatile uint32_t playSeq;
  portMUX_TYPE audioMux = portMUX_INITIALIZER_UNLOCKED;
  TaskHandle_t audioTaskHandle;

  static int16_t adpcmDecodeNibble(uint8_t code, int32_t &pred, int &idx) {
    static const int16_t STEP_TABLE[89] = {
      7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,
      50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,
      598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,
      4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,
      20350,22385,24623,27086,29794,32767
    };
    static const int8_t INDEX_TABLE[8] = {-1,-1,-1,-1,2,4,6,8};
    int32_t step = STEP_TABLE[idx];
    int32_t diff = step >> 3;
    if (code & 4) diff += step;
    if (code & 2) diff += step >> 1;
    if (code & 1) diff += step >> 2;
    pred += (code & 8) ? -diff : diff;
    if (pred > 32767) pred = 32767;
    else if (pred < -32768) pred = -32768;
    idx += INDEX_TABLE[code & 7];
    if (idx < 0) idx = 0;
    else if (idx > 88) idx = 88;
    return (int16_t)pred;
  }

  // Background audio worker task on Core 0 (sole owner of i2s.write calls)
  static void audioWorkerTask(void *param) {
    AudioEngine *engine = static_cast<AudioEngine*>(param);
    engine->runAudioLoop();
  }

  void writeSilenceCutoff() {
    if (!i2sReady) return;
    int16_t zeroBuf[64 * 2] = {0};
    i2s.write((const uint8_t*)zeroBuf, sizeof(zeroBuf));
  }

  // Synthesizes a 60 ms ascending 1200->2400 Hz feedback chirp inside Core 0's worker buffer
  void renderChirpOnWorker(int16_t *buffer, size_t chunkSamples, float sampleRate, float twoPi) {
    const size_t CHIRP_SAMPLES = 1320; // ~60ms at 22050 Hz
    float phase = 0.0f;
    float vol = VOLUME_FACTORS[volumeIndex];
    if (!i2sReady || vol <= 0.0f) return;

    size_t pos = 0;
    while (pos < CHIRP_SAMPLES) {
      size_t n = CHIRP_SAMPLES - pos;
      if (n > chunkSamples) n = chunkSamples;
      for (size_t i = 0; i < n; i++) {
        float progress = (float)(pos + i) / (float)CHIRP_SAMPLES;
        float freq = 1200.0f + (progress * 1200.0f);
        float env = sinf(progress * 3.14159265f);
        int16_t s = (int16_t)(sinf(phase) * env * vol * 22000.0f);
        buffer[i * 2]     = s;
        buffer[i * 2 + 1] = s;
        phase += (twoPi * freq) / sampleRate;
        if (phase >= twoPi) phase -= twoPi;
      }
      i2s.write((const uint8_t*)buffer, n * 2 * sizeof(int16_t));
      pos += n;
    }
    writeSilenceCutoff();
  }

  void runAudioLoop() {
    const size_t CHUNK_SAMPLES = 256;
    int16_t buffer[CHUNK_SAMPLES * 2]; // 16-bit stereo interleaved (Left, Right)
    float phase1 = 0.0f;
    float phase2 = 0.0f;
    float phase3 = 0.0f;
    const float sampleRate = 22050.0f;
    const float twoPi = 6.283185307f;

    File hornFile;
    bool hornFileOpen = false;
    uint32_t openedPlaySeq = 0;
    uint16_t hornRate = 16000;
    uint32_t hornSamplesTotal = 0;
    uint32_t hornSampleIdx = 0;
    int32_t adpcmPred = 0;
    int adpcmIdx = 0;
    uint8_t curByte = 0;
    bool needHighNibble = false;
    uint8_t fileBuf[256];
    size_t fileBufLen = 0;
    size_t fileBufPos = 0;
    int16_t prevSample = 0;
    int16_t nextSample = 0;
    float fracPos = 0.0f;

    auto closeHornFile = [&]() {
      if (hornFileOpen) {
        hornFile.close();
        hornFileOpen = false;
      }
      fileBufLen = 0;
      fileBufPos = 0;
    };

    auto nextAdpcmSample = [&]() -> int16_t {
      if (!hornFileOpen || hornSamplesTotal == 0) return 0;
      if (hornSampleIdx >= hornSamplesTotal) {
        hornFile.seek(12);
        fileBufLen = 0;
        fileBufPos = 0;
        hornSampleIdx = 0;
        adpcmPred = 0;
        adpcmIdx = 0;
        needHighNibble = false;
      }
      uint8_t code = 0;
      if (!needHighNibble) {
        if (fileBufPos >= fileBufLen) {
          int nRead = hornFile.read(fileBuf, sizeof(fileBuf));
          if (nRead <= 0) {
            hornFile.seek(12);
            nRead = hornFile.read(fileBuf, sizeof(fileBuf));
            hornSampleIdx = 0;
            adpcmPred = 0;
            adpcmIdx = 0;
          }
          fileBufLen = (nRead > 0) ? (size_t)nRead : 0;
          fileBufPos = 0;
          if (fileBufLen == 0) return 0;
        }
        curByte = fileBuf[fileBufPos++];
        code = curByte & 0x0F;
        needHighNibble = true;
      } else {
        code = (curByte >> 4) & 0x0F;
        needHighNibble = false;
      }
      hornSampleIdx++;
      return adpcmDecodeNibble(code, adpcmPred, adpcmIdx);
    };

    while (true) {
      bool doStop = false;
      bool doChirp = false;
      bool active = false;
      SoundTrack track = TRACK_NONE;
      unsigned long startMs = 0;
      uint32_t durMs = 0;
      uint8_t volIdx = 0;
      uint32_t seqSnap = 0;
      bool pauseFilesSnap = false;

      portENTER_CRITICAL(&audioMux);
      doStop = stopRequested;
      if (doStop) {
        stopRequested = false;
        isPlaying = false;
        currentTrack = TRACK_NONE;
      }
      doChirp = chirpRequested;
      if (doChirp) {
        chirpRequested = false;
      }
      active = isPlaying;
      track = currentTrack;
      startMs = trackStartTime;
      durMs = trackDurationMs;
      volIdx = volumeIndex;
      seqSnap = playSeq;
      pauseFilesSnap = filesPaused;
      portEXIT_CRITICAL(&audioMux);

      if (doStop) {
        phase1 = phase2 = phase3 = 0.0f;
        closeHornFile();
        writeSilenceCutoff();
      }

      if (doChirp && !active && volIdx > 0) {
        renderChirpOnWorker(buffer, CHUNK_SAMPLES, sampleRate, twoPi);
      }

      if (!active || track == TRACK_NONE || volIdx == 0) {
        closeHornFile();
        vTaskDelay(pdMS_TO_TICKS(15));
        continue;
      }

      if (pauseFilesSnap && hornFileOpen) {
        closeHornFile();
      }

      unsigned long elapsed = millis() - startMs;
      if (durMs > 0 && elapsed >= durMs) {
        portENTER_CRITICAL(&audioMux);
        isPlaying = false;
        currentTrack = TRACK_NONE;
        portEXIT_CRITICAL(&audioMux);
        phase1 = phase2 = phase3 = 0.0f;
        closeHornFile();
        writeSilenceCutoff();
        vTaskDelay(pdMS_TO_TICKS(10));
        continue;
      }

      float vol = VOLUME_FACTORS[volIdx];
      bool useCustomHorn = (track == TRACK_GOAL_HORN || track == TRACK_TEST_HORN) &&
                           customHornReady && !pauseFilesSnap;

      if (useCustomHorn) {
        if (!hornFileOpen || openedPlaySeq != seqSnap) {
          closeHornFile();
          hornFile = LittleFS.open(CUSTOM_HORN_PATH, "r");
          uint8_t hdr[12];
          if (hornFile && hornFile.read(hdr, 12) == 12 && memcmp(hdr, "GLH1", 4) == 0) {
            uint16_t sr = (uint16_t)(hdr[4] | (hdr[5] << 8));
            uint32_t sc = (uint32_t)(hdr[8] | (hdr[9] << 8) | (hdr[10] << 16) | (hdr[11] << 24));
            if (sr >= 8000 && sr <= 22050 && sc > 0) {
              hornFileOpen = true;
              openedPlaySeq = seqSnap;
              hornRate = sr;
              hornSamplesTotal = sc;
              hornSampleIdx = 0;
              adpcmPred = 0;
              adpcmIdx = 0;
              needHighNibble = false;
              prevSample = nextAdpcmSample();
              nextSample = nextAdpcmSample();
              fracPos = 0.0f;
            }
          }
          if (!hornFileOpen) {
            closeHornFile();
            useCustomHorn = false;
          }
        }
      } else if (hornFileOpen) {
        closeHornFile();
      }

      float stepRatio = (float)hornRate / sampleRate;

      for (size_t i = 0; i < CHUNK_SAMPLES; i++) {
        int16_t sample = 0;

        if (useCustomHorn) {
          while (fracPos >= 1.0f) {
            prevSample = nextSample;
            nextSample = nextAdpcmSample();
            fracPos -= 1.0f;
          }
          float interp = (float)prevSample + ((float)nextSample - (float)prevSample) * fracPos;
          float scaled = interp * vol;
          if (scaled > 32767.0f) scaled = 32767.0f;
          else if (scaled < -32768.0f) scaled = -32768.0f;
          sample = (int16_t)scaled;
          fracPos += stepRatio;
        } else if (track == TRACK_GOAL_HORN || track == TRACK_TEST_HORN) {
          // Authentic NHL Stadium Air Horn: 285Hz + 356Hz + 440Hz harmonics
          float s1 = sinf(phase1);
          float s2 = sinf(phase2);
          float s3 = sinf(phase3);
          float mixed = (s1 * 0.50f) + (s2 * 0.32f) + (s3 * 0.18f);
          if (mixed > 0.85f) mixed = 0.85f + (mixed - 0.85f) * 0.3f;
          else if (mixed < -0.85f) mixed = -0.85f + (mixed + 0.85f) * 0.3f;

          sample = (int16_t)(mixed * vol * 24000.0f);
          phase1 += (twoPi * 285.0f) / sampleRate;
          phase2 += (twoPi * 356.0f) / sampleRate;
          phase3 += (twoPi * 440.0f) / sampleRate;
          if (phase1 >= twoPi) phase1 -= twoPi;
          if (phase2 >= twoPi) phase2 -= twoPi;
          if (phase3 >= twoPi) phase3 -= twoPi;

        } else if (track == TRACK_PERIOD_HORN) {
          // Classic Arena Buzzer: Harsh 120Hz + 360Hz buzz
          float s1 = (sinf(phase1) > 0 ? 0.7f : -0.7f);
          float s2 = (sinf(phase2) > 0 ? 0.4f : -0.4f);
          float mixed = (s1 * 0.65f) + (s2 * 0.35f);
          sample = (int16_t)(mixed * vol * 22000.0f);

          phase1 += (twoPi * 120.0f) / sampleRate;
          phase2 += (twoPi * 360.0f) / sampleRate;
          if (phase1 >= twoPi) phase1 -= twoPi;
          if (phase2 >= twoPi) phase2 -= twoPi;

        } else if (track == TRACK_OPPONENT_BUZZ) {
          // Subdued two-step descending warning tone (195Hz -> 145Hz)
          float freq = (elapsed < 650) ? 195.0f : 145.0f;
          float env = (elapsed > 1100 && durMs > 1100) ? max(0.0f, 1.0f - ((float)(elapsed - 1100) / 400.0f)) : 1.0f;
          float mixed = (sinf(phase1) * 0.75f) + (sinf(phase2) * 0.25f);
          sample = (int16_t)(mixed * env * vol * 16500.0f);

          phase1 += (twoPi * freq) / sampleRate;
          phase2 += (twoPi * freq * 0.5f) / sampleRate;
          if (phase1 >= twoPi) phase1 -= twoPi;
          if (phase2 >= twoPi) phase2 -= twoPi;

        } else if (track == TRACK_GAME_START || track == TRACK_WIN_FANFARE) {
          // Uplifting Arena Charge Fanfare: Arpeggiated melodic notes
          unsigned long tSec = elapsed / 280;
          float freq = 392.0f; // G4
          switch (tSec % 6) {
            case 0: freq = 392.0f; break;   // G4
            case 1: freq = 523.25f; break;  // C5
            case 2: freq = 659.25f; break;  // E5
            case 3: freq = 783.99f; break;  // G5
            case 4: freq = 659.25f; break;  // E5
            case 5: freq = 783.99f; break;  // G5
          }
          sample = (int16_t)(sinf(phase1) * vol * 20000.0f);
          phase1 += (twoPi * freq) / sampleRate;
          if (phase1 >= twoPi) phase1 -= twoPi;
        } else if (track == TRACK_SWEEP) {
          float prog = (durMs > 0) ? ((float)elapsed / (float)durMs) : 0.0f;
          if (prog > 1.0f) prog = 1.0f;
          float freq = 180.0f + prog * 1620.0f;
          sample = (int16_t)(sinf(phase1) * vol * 18000.0f);
          phase1 += (twoPi * freq) / sampleRate;
          if (phase1 >= twoPi) phase1 -= twoPi;
        }

        buffer[i * 2]     = sample;
        buffer[i * 2 + 1] = sample;
      }

      if (i2sReady) {
        i2s.write((const uint8_t*)buffer, sizeof(buffer));
      }
      vTaskDelay(pdMS_TO_TICKS(1));
    }
  }

public:
  AudioEngine() : i2sReady(false),
                  sdReady(false),
                  fsReady(false),
                  customHornReady(false),
                  customHornSize(0),
                  customHornMs(0),
                  volumeIndex(DEFAULT_VOLUME_IDX),
                  isPlaying(false),
                  currentTrack(TRACK_NONE),
                  trackStartTime(0),
                  trackDurationMs(0),
                  chirpRequested(false),
                  stopRequested(false),
                  filesPaused(false),
                  playSeq(0),
                  audioTaskHandle(nullptr) {}

  void refreshCustomHorn() {
    customHornReady = false;
    customHornSize = 0;
    customHornMs = 0;
    if (!fsReady || !LittleFS.exists(CUSTOM_HORN_PATH)) return;
    File f = LittleFS.open(CUSTOM_HORN_PATH, "r");
    if (!f) return;
    uint8_t hdr[12];
    size_t fsz = f.size();
    if (f.read(hdr, 12) == 12 && memcmp(hdr, "GLH1", 4) == 0 && fsz > 12 && fsz <= CUSTOM_HORN_MAX_BYTES) {
      uint16_t sr = (uint16_t)(hdr[4] | (hdr[5] << 8));
      uint16_t dms = (uint16_t)(hdr[6] | (hdr[7] << 8));
      uint32_t sc = (uint32_t)(hdr[8] | (hdr[9] << 8) | (hdr[10] << 16) | (hdr[11] << 24));
      if (sr >= 8000 && sr <= 22050 && sc > 0) {
        customHornReady = true;
        customHornSize = (uint32_t)fsz;
        customHornMs = (dms > 0) ? dms : (uint16_t)(((uint64_t)sc * 1000ULL) / sr);
      }
    }
    f.close();
  }

  void begin() {
    Serial.println("[Audio] Initialising MAX98357A I2S Class-D DAC...");
    i2s.setPins(PIN_I2S_BCLK, PIN_I2S_LRC, PIN_I2S_DOUT);

    if (i2s.begin(I2S_MODE_STD, 22050, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) {
      i2sReady = true;
      Serial.println("[Audio] MAX98357A I2S DAC connected successfully (BCLK:1, LRC:2, DIN:3).");
    } else {
      i2sReady = false;
      Serial.println("[Audio] Failed to initialise I2S interface. Audio output unavailable.");
    }

    fsReady = LittleFS.begin(true);
    if (fsReady) {
      refreshCustomHorn();
      Serial.printf("[Audio] LittleFS ready (%u / %u KB)%s\n",
                    (unsigned)(LittleFS.usedBytes() / 1024),
                    (unsigned)(LittleFS.totalBytes() / 1024),
                    customHornReady ? " • Custom horn loaded" : "");
    }

#if ENABLE_MICROSD_MODULE
    SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
    if (SD.begin(PIN_SD_CS)) {
      sdReady = true;
      Serial.println("[Audio] MicroSD module detected. Custom audio clips supported.");
    } else {
      sdReady = false;
      Serial.println("[Audio] No MicroSD module detected. Using built-in I2S real-time audio synthesizer.");
    }
#else
    sdReady = false;
    Serial.println("[Audio] Real-time MAX98357A I2S harmonic audio synthesizer active.");
#endif

    // Start background FreeRTOS audio worker task on Core 0 at priority 2
    xTaskCreatePinnedToCore(
      audioWorkerTask,
      "audioWorker",
      4096,
      this,
      2,
      &audioTaskHandle,
      0
    );
  }

  bool isConnected() const { return i2sReady; }
  bool hasMicroSd() const { return sdReady; }
  bool isFsReady() const { return fsReady; }
  bool hasCustomHorn() const { return customHornReady; }
  uint32_t getCustomHornSize() const { return customHornSize; }
  uint16_t getCustomHornMs() const { return customHornMs; }
  size_t getFsUsedBytes() const { return fsReady ? LittleFS.usedBytes() : 0; }
  size_t getFsTotalBytes() const { return fsReady ? LittleFS.totalBytes() : 0; }
  bool isAudioPlaying() const { return isPlaying; }
  uint8_t getCurrentTrack() const { return (uint8_t)currentTrack; }

  void pauseFiles(bool pause) {
    portENTER_CRITICAL(&audioMux);
    filesPaused = pause;
    portEXIT_CRITICAL(&audioMux);
    if (pause) delay(30);
  }

  void setVolumeIndex(uint8_t idx) {
    if (idx > 5) idx = 3;
    portENTER_CRITICAL(&audioMux);
    volumeIndex = idx;
    portEXIT_CRITICAL(&audioMux);
    Serial.printf("[Audio] Volume set to level %d (%d%%)\n", idx, (int)(VOLUME_FACTORS[idx] * 100.0f));
  }

  uint8_t getVolumeIndex() const { return volumeIndex; }

  void play(SoundTrack track, uint32_t durationMs = 0) {
    if (!i2sReady || volumeIndex == 0) return;

    if (durationMs == 0) {
      if (track == TRACK_GOAL_HORN) durationMs = 12000;
      else if (track == TRACK_TEST_HORN) durationMs = 3500;
      else if (track == TRACK_PERIOD_HORN) durationMs = 3000;
      else if (track == TRACK_OPPONENT_BUZZ) durationMs = 1500;
      else if (track == TRACK_WIN_FANFARE) durationMs = 15000;
      else if (track == TRACK_SWEEP) durationMs = 3000;
      else durationMs = 4000;
    }

    portENTER_CRITICAL(&audioMux);
    currentTrack = track;
    trackDurationMs = durationMs;
    trackStartTime = millis();
    isPlaying = true;
    stopRequested = false;
    playSeq = playSeq + 1;
    portEXIT_CRITICAL(&audioMux);
    Serial.printf("[Audio] Playing track %d for %u ms via MAX98357A\n", (int)track, (unsigned int)durationMs);
  }

  // Thread-safe request for Core 0 audio worker to emit feedback chirp
  void playChirp() {
    if (!i2sReady || volumeIndex == 0) return;
    portENTER_CRITICAL(&audioMux);
    chirpRequested = true;
    portEXIT_CRITICAL(&audioMux);
  }

  // Thread-safe stop request processed cleanly by Core 0 audio worker
  void stop() {
    portENTER_CRITICAL(&audioMux);
    stopRequested = true;
    isPlaying = false;
    currentTrack = TRACK_NONE;
    portEXIT_CRITICAL(&audioMux);
  }
};
