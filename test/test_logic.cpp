#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

// Standalone host verification for core NHL Goal Light logic & IMA ADPCM codec
namespace gltest {

struct TvHistorySample {
  unsigned long tsMs;
  uint16_t secondsRemaining;
  uint8_t period;
  uint8_t awayScore;
  uint8_t homeScore;
  uint8_t flags; // bit0=running, bit1=inIntermission, bits2..3=ppSide(0..2), bit4=ppTwoMan
};

struct PpEval {
  uint8_t ppSide;   // 0=none, 1=away, 2=home
  uint8_t ppManAdv; // 0=none, 1=1-man PP, 2=2-man adv
};

PpEval evalSitCode(const char *sitCode, bool live, bool inInterm) {
  PpEval res{0, 0};
  if (!live || inInterm || !sitCode || std::strlen(sitCode) != 4) return res;
  int awayG = sitCode[0] - '0';
  int awaySk = sitCode[1] - '0';
  int homeSk = sitCode[2] - '0';
  int homeG = sitCode[3] - '0';
  if (awaySk > homeSk && homeSk < 5) {
    int effAdv = (awayG == 0 ? (awaySk - 1) : awaySk) - homeSk;
    if (effAdv >= 1) {
      res.ppSide = 1;
      res.ppManAdv = (effAdv >= 2) ? 2 : 1;
    }
  } else if (homeSk > awaySk && awaySk < 5) {
    int effAdv = (homeG == 0 ? (homeSk - 1) : homeSk) - awaySk;
    if (effAdv >= 1) {
      res.ppSide = 2;
      res.ppManAdv = (effAdv >= 2) ? 2 : 1;
    }
  }
  return res;
}

class ClockModel {
public:
  std::vector<TvHistorySample> hist;

  void addSample(unsigned long tsMs, uint16_t sec, uint8_t period, uint8_t aSc, uint8_t hSc,
                 bool running, bool interm, uint8_t ppSide = 0, uint8_t ppAdv = 0) {
    uint8_t f = (running ? 1 : 0) | (interm ? 2 : 0) | ((ppSide & 3) << 2) | (ppAdv >= 2 ? 0x10 : 0);
    hist.push_back({tsMs, sec, period, aSc, hSc, f});
  }

  void retroClampStoppage(uint16_t stopSec, uint8_t period, unsigned long nowMs) {
    for (int k = (int)hist.size() - 1; k >= 0; k--) {
      auto &s = hist[k];
      if (nowMs >= s.tsMs && (nowMs - s.tsMs) > 25000UL) break;
      if (s.period != period || (s.flags & 2)) break;
      if (s.secondsRemaining > stopSec) break;
      s.secondsRemaining = stopSec;
      s.flags &= (uint8_t)~1;
    }
  }

  void retroBackfillResume(uint16_t stopSec, uint16_t curSec, uint8_t period, unsigned long resumeMs) {
    if (stopSec <= curSec || (stopSec - curSec) > 30) return;
    int firstK = -1;
    for (int k = 0; k < (int)hist.size(); k++) {
      if (hist[k].tsMs >= resumeMs && hist[k].period == period && !(hist[k].flags & 2) && !(hist[k].flags & 1)) {
        firstK = k;
        break;
      }
    }
    if (firstK < 0) return;
    if (firstK == 0 || hist[firstK - 1].tsMs < resumeMs) hist[firstK].tsMs = resumeMs;
    for (int k = firstK; k < (int)hist.size(); k++) {
      if (hist[k].period != period || (hist[k].flags & 2)) break;
      int elap = (hist[k].tsMs >= resumeMs) ? (int)((hist[k].tsMs - resumeMs) / 1000UL) : 0;
      hist[k].secondsRemaining = (uint16_t)std::max<int>(curSec, (int)stopSec - elap);
      hist[k].flags |= 1;
    }
  }

  void retroBackfillScore(uint8_t aSc, uint8_t hSc, uint8_t period, unsigned long sinceMs, unsigned long nowMs) {
    if (sinceMs == 0 || nowMs < sinceMs || (nowMs - sinceMs) > 30000UL) return;
    for (int k = (int)hist.size() - 1; k >= 0; k--) {
      if (hist[k].tsMs < sinceMs || hist[k].period != period) break;
      hist[k].awayScore = aSc;
      hist[k].homeScore = hSc;
    }
  }

  TvHistorySample queryDelayed(unsigned long nowMs, unsigned long delaySec) const {
    unsigned long targetMs = nowMs - delaySec * 1000UL;
    int matchK = 0;
    for (int k = (int)hist.size() - 1; k >= 0; k--) {
      if (hist[k].tsMs <= targetMs) {
        matchK = k;
        break;
      }
    }
    TvHistorySample out = hist[matchK];
    bool sRun = (out.flags & 1) != 0;
    bool sInt = (out.flags & 2) != 0;
    unsigned long dtSec = (targetMs >= out.tsMs) ? ((targetMs - out.tsMs) / 1000UL) : 0;
    if (sRun && !sInt) {
      int rem = (out.secondsRemaining > dtSec) ? (int)(out.secondsRemaining - dtSec) : 0;
      if (matchK + 1 < (int)hist.size()) {
        const auto &nx = hist[matchK + 1];
        if (!(nx.flags & 1) && !(nx.flags & 2) && nx.period == out.period && rem < (int)nx.secondsRemaining) {
          rem = nx.secondsRemaining;
          out.flags &= (uint8_t)~1;
        }
      }
      out.secondsRemaining = (uint16_t)std::max(0, rem);
    } else if (sInt) {
      out.secondsRemaining = (out.secondsRemaining > dtSec) ? (uint16_t)(out.secondsRemaining - dtSec) : 0;
      out.flags &= (uint8_t)~1;
    }
    return out;
  }
};

void testSituationCodes() {
  auto r1 = evalSitCode("1451", true, false); // Home 5v4 PP
  assert(r1.ppSide == 2 && r1.ppManAdv == 1);
  auto r2 = evalSitCode("1541", true, false); // Away 5v4 PP
  assert(r2.ppSide == 1 && r2.ppManAdv == 1);
  auto r3 = evalSitCode("1531", true, false); // Away 5v3 2-man adv
  assert(r3.ppSide == 1 && r3.ppManAdv == 2);
  auto r4 = evalSitCode("1351", true, false); // Home 5v3 2-man adv
  assert(r4.ppSide == 2 && r4.ppManAdv == 2);
  auto r5 = evalSitCode("0651", true, false); // Pure pulled goalie 6v5 -> ignored
  assert(r5.ppSide == 0 && r5.ppManAdv == 0);
  auto r6 = evalSitCode("1560", true, false); // Home pulled goalie 6v5 -> ignored
  assert(r6.ppSide == 0 && r6.ppManAdv == 0);
  auto r7 = evalSitCode("1551", true, false); // Even strength
  assert(r7.ppSide == 0 && r7.ppManAdv == 0);
  std::puts("  [PASS] situationCode (1-man, 2-man 5v3, empty-net 6v5 filter)");
}

void testStoppageClampAndGoalScore() {
  ClockModel cm;
  // Simulate P3 ticking 12:00 down to 11:51 (api stop arrived 9s late at 11:57)
  for (int i = 0; i <= 9; i++) {
    cm.addSample(100000UL + i * 1000UL, (uint16_t)(720 - i), 3, 4, 2, true, false, 2, 1);
  }
  // At t=109000, API reports stoppage at 11:57 (717s), i.e., 6s overshoot clamped back
  cm.retroClampStoppage(717, 3, 109000UL);
  // At t=124000, API publishes SJS goal (4-3) -> backfill to stoppage at t=103000
  cm.addSample(124000UL, 717, 3, 4, 3, false, false, 0, 0);
  cm.retroBackfillScore(4, 3, 3, 103000UL, 124000UL);

  // Query 60s later at t=164000..169000: clock stops cleanly at 717 (11:57) and never ticks to 715!
  auto tvBefore = cm.queryDelayed(162000UL, 60); // t=102000 -> 11:58, 4-2
  auto tvAtGoal = cm.queryDelayed(163000UL, 60); // t=103000 -> 11:57 STOP, 4-3
  auto tvLater  = cm.queryDelayed(168000UL, 60); // t=108000 -> STILL 11:57 STOP, 4-3
  assert(tvBefore.secondsRemaining == 718 && tvBefore.homeScore == 2);
  assert(tvAtGoal.secondsRemaining == 717 && !(tvAtGoal.flags & 1) && tvAtGoal.homeScore == 3);
  assert(tvLater.secondsRemaining == 717 && !(tvLater.flags & 1) && tvLater.homeScore == 3);
  std::puts("  [PASS] retroactive stoppage clamp + delayed goal score backfill");
}

void testPuckDropBackfill() {
  ClockModel cm;
  // Stopped at 08:34 (514s); API delayed 13s reporting puck drop until 08:21 (501s) at t=213000
  cm.addSample(200000UL, 514, 1, 3, 1, false, false);
  cm.addSample(203000UL, 514, 1, 3, 1, false, false);
  cm.addSample(206000UL, 514, 1, 3, 1, false, false);
  cm.addSample(209000UL, 514, 1, 3, 1, false, false);
  cm.retroBackfillResume(514, 501, 1, 200000UL);
  cm.addSample(213000UL, 501, 1, 3, 1, true, false);

  auto sMid = cm.queryDelayed(265000UL, 60); // t=205000 -> 509s RUN (smooth, not stuck at 514!)
  assert((sMid.flags & 1) && sMid.secondsRemaining == 509);
  std::puts("  [PASS] retroactive puck-drop backfill");
}

void testEndOfPeriodHold() {
  ClockModel cm;
  // Reaches 00:00 while API still says RUN 00:04 before flipping to Intermission
  cm.addSample(300000UL, 4, 2, 3, 1, true, false);
  cm.addSample(304000UL, 0, 2, 3, 1, true, false); // stays running at 00:00 until STOP/INT
  cm.addSample(308000UL, 0, 2, 3, 1, false, true); // API finally flips intermission ON
  auto sHold = cm.queryDelayed(366000UL, 60); // t=306000 -> 00:00, not bouncing back to 00:06!
  assert(sHold.secondsRemaining == 0);
  std::puts("  [PASS] end-of-period 00:00 hold (no 00:04/00:06 bounce)");
}

void testImaAdpcmRoundTrip() {
  static const int16_t STEP[89] = {
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,
    50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,
    598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,
    4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,
    20350,22385,24623,27086,29794,32767
  };
  static const int8_t IDX[8] = {-1,-1,-1,-1,2,4,6,8};
  const int N = 400;
  std::vector<int16_t> orig(N), dec(N);
  std::vector<uint8_t> nibbles(N);
  int32_t ePred = 0; int eIdx = 0;
  for (int i = 0; i < N; i++) {
    orig[i] = (int16_t)(std::sin(2.0 * 3.14159265 * 300.0 * i / 16000.0) * 18000.0);
    int32_t diff = orig[i] - ePred;
    uint8_t code = 0;
    if (diff < 0) { code = 8; diff = -diff; }
    int32_t step = STEP[eIdx];
    int32_t delta = step >> 3;
    if (diff >= step) { code |= 4; diff -= step; delta += step; }
    if (diff >= (step >> 1)) { code |= 2; diff -= (step >> 1); delta += (step >> 1); }
    if (diff >= (step >> 2)) { code |= 1; delta += (step >> 2); }
    ePred += (code & 8) ? -delta : delta;
    ePred = std::max<int32_t>(-32768, std::min<int32_t>(32767, ePred));
    eIdx = std::max(0, std::min(88, eIdx + IDX[code & 7]));
    nibbles[i] = code;
  }
  int32_t dPred = 0; int dIdx = 0;
  double mse = 0.0;
  for (int i = 0; i < N; i++) {
    uint8_t code = nibbles[i];
    int32_t step = STEP[dIdx];
    int32_t diff = step >> 3;
    if (code & 4) diff += step;
    if (code & 2) diff += step >> 1;
    if (code & 1) diff += step >> 2;
    dPred += (code & 8) ? -diff : diff;
    dPred = std::max<int32_t>(-32768, std::min<int32_t>(32767, dPred));
    dIdx = std::max(0, std::min(88, dIdx + IDX[code & 7]));
    dec[i] = (int16_t)dPred;
    double err = (double)(orig[i] - dec[i]);
    mse += err * err;
  }
  double rmse = std::sqrt(mse / N);
  assert(dPred == ePred && dIdx == eIdx);
  assert(rmse < 1600.0); // Expect bounded 4-bit ADPCM reconstruction + exact encoder/decoder state match
  std::printf("  [PASS] IMA ADPCM encode/decode round-trip (RMSE=%.1f on 18000-peak tone)\n", rmse);
}

void testSchedulePriority() {
  struct SchedItem { int id; const char *state; };
  std::vector<SchedItem> week = {
    {2026020450, "OFF"},
    {2026020465, "FUT"},
    {2026020480, "FUT"}
  };
  int bestFuture = 0, lastFinished = 0;
  for (const auto &g : week) {
    if (std::strcmp(g.state, "PRE") == 0 || std::strcmp(g.state, "FUT") == 0) {
      if (bestFuture == 0) bestFuture = g.id;
    } else if (std::strcmp(g.state, "FINAL") == 0 || std::strcmp(g.state, "OFF") == 0) {
      lastFinished = g.id;
    }
  }
  int picked = bestFuture ? bestFuture : lastFinished;
  assert(picked == 2026020465); // Must skip yesterday's OFF game when FUT exists
  std::puts("  [PASS] schedule priority skips OFF/FINAL when PRE/FUT exists");
}

bool isHourInQuietWindow(int h, int st, int en) {
  if (st == en) return false;
  if (st < en) return (h >= st && h < en);
  return (h >= st || h < en);
}

void testQuietHoursAndDnrgbHeader() {
  assert(isHourInQuietWindow(23, 23, 8));
  assert(isHourInQuietWindow(3, 23, 8));
  assert(!isHourInQuietWindow(8, 23, 8));
  assert(!isHourInQuietWindow(19, 23, 8));
  assert(isHourInQuietWindow(14, 13, 16));
  assert(!isHourInQuietWindow(17, 13, 16));

  uint16_t startLed = 300;
  uint8_t hdr[4] = {4, 2, (uint8_t)((startLed >> 8) & 0xFF), (uint8_t)(startLed & 0xFF)};
  assert(hdr[0] == 4 && hdr[1] == 2 && hdr[2] == 0x01 && hdr[3] == 0x2C);
  std::puts("  [PASS] display quiet hours wrap-around + DNRGB start_led encoding");
}

} // namespace gltest

int main() {
  std::puts("Running NHL Goal Light host logic tests...");
  gltest::testSituationCodes();
  gltest::testStoppageClampAndGoalScore();
  gltest::testPuckDropBackfill();
  gltest::testEndOfPeriodHold();
  gltest::testImaAdpcmRoundTrip();
  gltest::testSchedulePriority();
  gltest::testQuietHoursAndDnrgbHeader();
  std::puts("ALL TESTS PASSED.");
  return 0;
}
