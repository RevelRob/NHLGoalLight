#!/usr/bin/env python3
"""
Live NHL Goal Light telemetry watcher, verbose logger & guided TV-clock sync debugger.

Examples:
  python3 Firmware/scripts/watch_live.py http://goallight-main.local
  python3 Firmware/scripts/watch_live.py 192.168.1.50 --verbose
  python3 Firmware/scripts/watch_live.py http://goallight-main.local --once
"""

import argparse
import datetime
import json
import os
import select
import statistics
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

try:
    import termios
    import tty
    HAS_TTY = True
except ImportError:
    HAS_TTY = False


def normalize_base_url(target: str) -> str:
    t = target.strip().rstrip("/")
    if not t.startswith("http://") and not t.startswith("https://"):
        t = "http://" + t
    return t


def now_ts_ms() -> str:
    return datetime.datetime.now().strftime("%H:%M:%S.%f")[:-3]


def fmt_mmss(sec: int) -> str:
    sec = max(0, int(sec))
    return f"{sec // 60:02d}:{sec % 60:02d}"


def fmt_pending(pend: dict) -> str:
    parts = []
    now_dt = datetime.datetime.now()
    for key, label in [
        ("goalMs", "GOAL"),
        ("opponentMs", "OPP"),
        ("powerPlayMs", "PP"),
        ("periodMs", "PERIOD"),
    ]:
        val = pend.get(key, -1)
        if isinstance(val, (int, float)) and val >= 0:
            fire_at = (now_dt + datetime.timedelta(milliseconds=val)).strftime("%H:%M:%S")
            parts.append(f"{label}={val/1000:.1f}s(@{fire_at})")
    im = pend.get("intermissionMs", -1)
    if isinstance(im, (int, float)) and im >= 0:
        tgt = "ON" if pend.get("intermissionTarget") else "OFF"
        fire_at = (now_dt + datetime.timedelta(milliseconds=im)).strftime("%H:%M:%S")
        parts.append(f"INTERM({tgt})={im/1000:.1f}s(@{fire_at})")
    return " | ".join(parts) if parts else "none"


def fmt_state_line(t: dict, poll_ms: float, verbose: bool = False) -> str:
    sys_info = t.get("system", {})
    game = t.get("game", {})
    pend = t.get("pending", {})
    state = game.get("state", "IDLE")
    away = game.get("awayAbbrev") or "---"
    home = game.get("homeAbbrev") or "---"
    a_sc = game.get("awayScore", 0)
    h_sc = game.get("homeScore", 0)
    period = game.get("period", 0)
    rem = game.get("timeRemaining", "--:--")
    run_str = "INT" if game.get("inIntermission") else ("RUN" if game.get("running") else "STOP")
    pp_tm = game.get("ppTeam") or ""
    pp_adv = game.get("ppManAdv") or 0
    if pp_tm and pp_adv > 0:
        pp_str = f" {pp_tm}-5v3" if pp_adv >= 2 else f" {pp_tm}-PP"
    else:
        pp_str = " PP" if game.get("powerPlayActive") else ""
    delay = game.get("broadcastDelay", 0)
    feed_lag = game.get("feedLagSec", 0)
    age = game.get("apiAge", 0)
    tv_p = game.get("tvPeriod", period)
    tv_rem = game.get("tvTimeRemaining")
    tv_run = "INT" if game.get("tvInIntermission") else ("RUN" if game.get("tvRunning") else "STOP")
    tv_pp_tm = game.get("tvPpTeam") or ""
    tv_pp_adv = game.get("tvPpManAdv") or 0
    tv_pp_str = (f" {tv_pp_tm}-5v3" if tv_pp_adv >= 2 else f" {tv_pp_tm}-PP") if (tv_pp_tm and tv_pp_adv > 0) else ""
    tv_a = game.get("tvAwayScore", a_sc)
    tv_h = game.get("tvHomeScore", h_sc)
    if delay > 0 and tv_rem:
        clk_str = f"NHL=P{period} {rem}({run_str}{pp_str}) TV=P{tv_p} {tv_rem}({tv_run}{tv_pp_str})"
        if (tv_a, tv_h) != (a_sc, h_sc):
            clk_str += f" TVScore={tv_a}-{tv_h}"
    else:
        clk_str = f"P{period} {rem} ({run_str}{pp_str})"
    led_mode = sys_info.get("ledMode", "?")
    aud = f"track#{sys_info.get('audioTrack', 0)}" if sys_info.get("audioPlaying") else "idle"

    base = (
        f"[{state}] {away} {a_sc} - {h_sc} {home} {clk_str} | "
        f"delay={delay}s lag={feed_lag}s age={age}s | LED={led_mode} AUDIO={aud} | queue={fmt_pending(pend)}"
    )
    if verbose:
        tv_hist = game.get("tvHistorySec", 0)
        stop_el = game.get("stoppageElapsed", 9999)
        res_el = game.get("resumeElapsed", 9999)
        heap = sys_info.get("freeHeap", 0)
        rssi = sys_info.get("rssi", 0)
        base += (
            f" | poll={poll_ms:.0f}ms tvBuf={tv_hist}s "
            f"stopEl={stop_el}s resEl={res_el}s rssi={rssi}dBm heap={heap}"
        )
    return base


def fetch_telemetry(base_url: str, since_seq: int, timeout: float = 4.0) -> tuple[dict, float]:
    url = f"{base_url}/api/telemetry?since={since_seq}"
    req = urllib.request.Request(url, headers={"Accept": "application/json"})
    t0 = time.monotonic()
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        data = json.loads(resp.read().decode("utf-8", errors="replace"))
    poll_ms = (time.monotonic() - t0) * 1000.0
    return data, poll_ms


class SessionLogger:
    """Writes human-readable .log and structured .jsonl files for Antigravity debugging."""

    def __init__(self, log_dir: Path | None):
        self.log_fp = None
        self.jsonl_fp = None
        self.log_path: Path | None = None
        self.jsonl_path: Path | None = None
        if log_dir is not None:
            log_dir.mkdir(parents=True, exist_ok=True)
            stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
            self.log_path = log_dir / f"goal_light_{stamp}.log"
            self.jsonl_path = log_dir / f"goal_light_{stamp}.jsonl"
            self.log_fp = self.log_path.open("a", encoding="utf-8")
            self.jsonl_fp = self.jsonl_path.open("a", encoding="utf-8")

    def line(self, text: str, print_stdout: bool = True) -> None:
        if print_stdout:
            print(text, flush=True)
        if self.log_fp:
            self.log_fp.write(text + "\n")
            self.log_fp.flush()

    def event(self, kind: str, payload: dict) -> None:
        if self.jsonl_fp:
            rec = {
                "ts": datetime.datetime.now().isoformat(timespec="milliseconds"),
                "kind": kind,
                **payload,
            }
            self.jsonl_fp.write(json.dumps(rec, separators=(",", ":")) + "\n")
            self.jsonl_fp.flush()

    def close(self) -> None:
        if self.log_fp:
            self.log_fp.close()
        if self.jsonl_fp:
            self.jsonl_fp.close()


class KeyReader:
    """Non-blocking single-key reader for macOS/Linux terminals."""

    def __init__(self, enabled: bool):
        self.enabled = enabled and HAS_TTY and sys.stdin.isatty()
        self.fd = sys.stdin.fileno() if self.enabled else -1
        self.old_settings = None

    def __enter__(self):
        if self.enabled:
            self.old_settings = termios.tcgetattr(self.fd)
            tty.setcbreak(self.fd)
        return self

    def __exit__(self, exc_type, exc, tb):
        if self.enabled and self.old_settings is not None:
            termios.tcsetattr(self.fd, termios.TCSADRAIN, self.old_settings)

    def poll_key(self, wait_sec: float = 0.0) -> str | None:
        if not self.enabled:
            if wait_sec > 0:
                time.sleep(wait_sec)
            return None
        r, _, _ = select.select([sys.stdin], [], [], max(0.0, wait_sec))
        if r:
            ch = os.read(self.fd, 1).decode("utf-8", errors="ignore")
            return ch
        return None


class TvSyncAssistant:
    """Guides the user through TV-clock sync checkpoints and computes delay/drift recommendations."""

    def __init__(self, samples_per_round: int = 3, prompt_lead_sec: int = 12):
        self.samples_per_round = samples_per_round
        self.prompt_lead_sec = prompt_lead_sec
        self.active_prompt: dict | None = None
        self.awaiting_confirm: dict | None = None
        self.round_num = 1
        self.round_samples = 0
        self.cooldown_until = 0.0
        self.all_samples: list[dict] = []
        self.clock_jumps: list[dict] = []

    def notify_clock_jump(self, jump_info: dict, logger: SessionLogger) -> None:
        self.clock_jumps.append(jump_info)
        # If we already finished a round, start a fresh round after a clock jump to measure post-jump drift
        if self.round_samples >= self.samples_per_round and self.active_prompt is None and self.awaiting_confirm is None:
            self.round_num += 1
            self.round_samples = 0
            self.cooldown_until = time.monotonic() + 6.0
            logger.line(
                f"{now_ts_ms()} SYNC  API clock jump detected ({jump_info['nhlJumpSec']:+.1f}s). "
                f"Starting verification round #{self.round_num} shortly..."
            )

    def maybe_prompt(self, t: dict, logger: SessionLogger, interactive: bool) -> None:
        if not interactive or self.active_prompt or self.awaiting_confirm:
            return
        if self.round_samples >= self.samples_per_round:
            return
        if time.monotonic() < self.cooldown_until:
            return

        game = t.get("game", {})
        if game.get("state") != "LIVE" or game.get("inIntermission") or not game.get("running"):
            return

        # Pick a clean upcoming 5-second target based on the Goal Light's current TV-delayed clock
        tv_sec = game.get("tvSecondsRemaining")
        nhl_sec = game.get("secondsRemaining")
        period = game.get("tvPeriod") or game.get("period", 0)
        if not isinstance(tv_sec, int) or tv_sec < 25:
            return

        raw_target = tv_sec - self.prompt_lead_sec
        target_sec = (raw_target // 5) * 5
        if target_sec < 10:
            return

        self.active_prompt = {
            "round": self.round_num,
            "sampleIdx": self.round_samples + 1,
            "period": period,
            "targetSec": target_sec,
            "targetStr": fmt_mmss(target_sec),
            "createdAt": time.monotonic(),
            "expiresAt": time.monotonic() + self.prompt_lead_sec + 35.0,
        }
        logger.line(
            f"\n>>> TV SYNC (Round {self.round_num}, Sample {self.round_samples + 1}/{self.samples_per_round}): "
            f"Press [T] when your TV clock shows P{period} {fmt_mmss(target_sec)}  (or [S] to skip)"
        )

    def check_timeout(self, logger: SessionLogger) -> None:
        if self.active_prompt and time.monotonic() > self.active_prompt["expiresAt"]:
            logger.line(f"{now_ts_ms()} SYNC  Prompt for {self.active_prompt['targetStr']} expired; will pick a fresh time soon.")
            self.active_prompt = None
            self.cooldown_until = time.monotonic() + 8.0

    def record_tap(self, t: dict, logger: SessionLogger) -> None:
        if not self.active_prompt:
            logger.line(f"{now_ts_ms()} SYNC  No active TV prompt right now (wait for a live running clock, or press [G]/[F]/[W]/[M] for markers).")
            return

        game = t.get("game", {})
        target_sec = self.active_prompt["targetSec"]
        nhl_sec = game.get("secondsRemaining", 0)
        tv_sec = game.get("tvSecondsRemaining", nhl_sec)
        delay = game.get("broadcastDelay", 0)
        feed_lag = game.get("feedLagSec", 0)
        age = game.get("apiAge", 0)

        # Positive tvClockErrorSec means Goal Light's displayed TV clock is BEHIND the real TV (shows more time remaining)
        # Negative tvClockErrorSec means Goal Light's displayed TV clock is AHEAD of the real TV (shows less time remaining)
        tv_clock_error = tv_sec - target_sec
        # Implied total delay between NHL live clock and real TV clock
        implied_total_delay = target_sec - nhl_sec + age + feed_lag

        sample = {
            "round": self.active_prompt["round"],
            "period": self.active_prompt["period"],
            "targetSec": target_sec,
            "targetStr": self.active_prompt["targetStr"],
            "nhlSec": nhl_sec,
            "tvSec": tv_sec,
            "broadcastDelay": delay,
            "feedLagSec": feed_lag,
            "apiAge": age,
            "tvClockErrorSec": tv_clock_error,
            "impliedDelaySec": implied_total_delay,
            "ts": datetime.datetime.now().isoformat(timespec="milliseconds"),
        }
        self.awaiting_confirm = sample
        self.active_prompt = None

        direction = (
            "spot-on"
            if tv_clock_error == 0
            else (f"Goal Light TV clock is {abs(tv_clock_error)}s BEHIND your TV" if tv_clock_error > 0
                  else f"Goal Light TV clock is {abs(tv_clock_error)}s AHEAD of your TV")
        )
        logger.line(
            f"{now_ts_ms()} SYNC  Tapped for {sample['targetStr']} | Goal Light TV={fmt_mmss(tv_sec)} "
            f"NHL={fmt_mmss(nhl_sec)} ({direction})"
        )
        logger.line(">>> Were you on time? Press [Y] to keep this sample, or [N] to discard it:")

    def handle_confirm(self, keep: bool, t: dict, logger: SessionLogger) -> None:
        if not self.awaiting_confirm:
            return
        sample = self.awaiting_confirm
        self.awaiting_confirm = None
        if keep:
            self.all_samples.append(sample)
            self.round_samples += 1
            logger.line(f"{now_ts_ms()} SYNC  Saved sample #{len(self.all_samples)} (implied delay ~{sample['impliedDelaySec']}s).")
            logger.event("tv_sync_sample", {"sample": sample, "telemetry": t})
            if self.round_samples >= self.samples_per_round:
                self.print_report(logger)
            else:
                self.cooldown_until = time.monotonic() + 8.0
        else:
            logger.line(f"{now_ts_ms()} SYNC  Discarded sample. Will prompt again shortly.")
            logger.event("tv_sync_discarded", {"sample": sample})
            self.cooldown_until = time.monotonic() + 6.0

    def skip_prompt(self, logger: SessionLogger) -> None:
        if self.active_prompt:
            logger.line(f"{now_ts_ms()} SYNC  Skipped prompt for {self.active_prompt['targetStr']}.")
            self.active_prompt = None
            self.cooldown_until = time.monotonic() + 15.0

    def print_report(self, logger: SessionLogger) -> None:
        logger.line("\n================ TV CLOCK SYNC SUMMARY ================")
        if not self.all_samples:
            logger.line("No confirmed TV sync samples recorded yet.")
        else:
            errs = [s["tvClockErrorSec"] for s in self.all_samples]
            implied = [s["impliedDelaySec"] for s in self.all_samples]
            avg_err = statistics.mean(errs)
            med_err = statistics.median(errs)
            rec_delay = round(statistics.median(implied))
            cur_delay = self.all_samples[-1]["broadcastDelay"]
            cur_lag = self.all_samples[-1]["feedLagSec"]

            logger.line(f"Confirmed samples : {len(self.all_samples)} (across {self.round_num} round(s))")
            logger.line(f"Current settings  : broadcastDelay={cur_delay}s, feedLagSec={cur_lag}s")
            logger.line(f"Avg / Median diff : {avg_err:+.1f}s / {med_err:+.1f}s  (+ means Goal Light TV clock is behind TV)")
            logger.line(f"Recommended delay : ~{max(0, min(180, rec_delay))}s  (change of {rec_delay - cur_delay:+d}s)")
            if len(self.all_samples) >= 2:
                spread = max(errs) - min(errs)
                logger.line(f"Sample spread     : {spread}s (smaller = steadier clock)")
            if self.clock_jumps:
                jumps_str = ", ".join(f"{j['nhlJumpSec']:+.1f}s" for j in self.clock_jumps[-6:])
                logger.line(f"API clock jumps   : {len(self.clock_jumps)} detected (recent: {jumps_str})")

            if abs(med_err) <= 1.0:
                logger.line("Verdict           : Your delayed clock is tightly synced (within ~1s)!")
            elif med_err > 1.0:
                logger.line(
                    f"Verdict           : Goal Light TV clock is ~{abs(med_err):.1f}s BEHIND your TV. "
                    f"Try lowering broadcastDelay by ~{round(abs(med_err))}s."
                )
            else:
                logger.line(
                    f"Verdict           : Goal Light TV clock is ~{abs(med_err):.1f}s AHEAD of your TV. "
                    f"Try raising broadcastDelay by ~{round(abs(med_err))}s."
                )
            logger.event("tv_sync_summary", {
                "samples": len(self.all_samples),
                "avgErrorSec": round(avg_err, 2),
                "medianErrorSec": round(med_err, 2),
                "recommendedDelaySec": max(0, min(180, rec_delay)),
                "clockJumpCount": len(self.clock_jumps),
            })
        logger.line("=======================================================\n")


def main() -> int:
    default_log_dir = Path(__file__).resolve().parents[2] / "telemetry_logs"

    parser = argparse.ArgumentParser(
        description="Watch live NHL Goal Light telemetry, log verbose timing data, and run guided TV clock sync."
    )
    parser.add_argument("host", help="Device URL, hostname (.local), or IP address")
    parser.add_argument("--interval", type=float, default=1.0, help="Poll interval in seconds (default: 1.0)")
    parser.add_argument("--once", action="store_true", help="Fetch a single snapshot and exit")
    parser.add_argument("--verbose", "-v", action="store_true", help="Show extra timing/memory/Wi-Fi metrics on every status line")
    parser.add_argument("--no-sync", action="store_true", help="Disable guided interactive TV clock sync prompts")
    parser.add_argument("--no-log", action="store_true", help="Disable automatic session log files")
    parser.add_argument("--log-dir", type=Path, default=default_log_dir, help=f"Directory for session logs (default: {default_log_dir})")
    parser.add_argument("--samples", type=int, default=3, help="Confirmed TV sync samples per round (default: 3)")
    args = parser.parse_args()

    base_url = normalize_base_url(args.host)
    interactive = (not args.once) and (not args.no_sync) and HAS_TTY and sys.stdin.isatty()
    logger = SessionLogger(None if (args.no_log or args.once) else args.log_dir)
    syncer = TvSyncAssistant(samples_per_round=max(1, args.samples))

    since_seq = 0
    last_state_sig = ""
    consecutive_errors = 0
    last_telemetry: dict | None = None
    prev_poll_mono: float | None = None
    prev_nhl_sec: int | None = None
    prev_nhl_running: bool | None = None
    prev_period: int | None = None
    prev_goal_ms: int = -1

    logger.line(f"Watching NHL Goal Light telemetry at {base_url}/api/telemetry (Ctrl+C or [Q] to stop)...")
    if logger.log_path:
        logger.line(f"Logging session to: {logger.log_path}")
        logger.line(f"Structured JSONL  : {logger.jsonl_path}")
    if interactive:
        logger.line(
            "Hotkeys: [T] Tap TV sync | [Y]/[N] Confirm sample | [S] Skip | "
            "[G] Goal on TV | [F] Faceoff | [W] Whistle | [M] Mark | [R] Sync Report | [Q] Quit"
        )

    try:
        with KeyReader(enabled=interactive) as keys:
            while True:
                loop_start = time.monotonic()
                try:
                    t, poll_ms = fetch_telemetry(base_url, since_seq)
                    last_telemetry = t
                    consecutive_errors = 0
                    now_mono = time.monotonic()
                    game = t.get("game", {})
                    pend = t.get("pending", {})

                    # Detect unexpected NHL clock jumps (drift / API re-sync)
                    cur_nhl_sec = game.get("secondsRemaining")
                    cur_running = bool(game.get("running"))
                    cur_period = game.get("period")
                    if (
                        prev_poll_mono is not None
                        and prev_nhl_sec is not None
                        and isinstance(cur_nhl_sec, int)
                        and cur_period == prev_period
                        and cur_running
                        and prev_nhl_running
                        and game.get("state") == "LIVE"
                        and not game.get("inIntermission")
                    ):
                        dt = now_mono - prev_poll_mono
                        expected_sec = prev_nhl_sec - dt
                        jump = cur_nhl_sec - expected_sec
                        if abs(jump) >= 2.0:
                            jump_info = {
                                "prevNhlSec": prev_nhl_sec,
                                "curNhlSec": cur_nhl_sec,
                                "dtSec": round(dt, 2),
                                "nhlJumpSec": round(jump, 2),
                                "apiAge": game.get("apiAge", 0),
                                "tvHistorySec": game.get("tvHistorySec", 0),
                            }
                            logger.line(
                                f"{now_ts_ms()} DRIFT NHL clock jumped {jump:+.1f}s "
                                f"({fmt_mmss(prev_nhl_sec)} -> {fmt_mmss(cur_nhl_sec)} over {dt:.1f}s, "
                                f"age={game.get('apiAge', 0)}s)"
                            )
                            logger.event("clock_jump", {"jump": jump_info, "telemetry": t})
                            syncer.notify_clock_jump(jump_info, logger)

                    prev_poll_mono = now_mono
                    prev_nhl_sec = cur_nhl_sec if isinstance(cur_nhl_sec, int) else None
                    prev_nhl_running = cur_running
                    prev_period = cur_period

                    # Capture full JSON snapshot whenever a goal enters the queue or fires
                    cur_goal_ms = pend.get("goalMs", -1)
                    if cur_goal_ms >= 0 and prev_goal_ms < 0:
                        logger.event("goal_queued", {"telemetry": t})
                    elif cur_goal_ms < 0 and prev_goal_ms >= 0:
                        logger.event("goal_queue_cleared_or_fired", {"telemetry": t})
                    prev_goal_ms = cur_goal_ms

                    line = fmt_state_line(t, poll_ms, verbose=args.verbose)
                    if line != last_state_sig:
                        logger.line(f"{now_ts_ms()} STATUS {line}")
                        logger.event("status", {"pollMs": round(poll_ms, 1), "summary": line, "game": game, "pending": pend})
                        last_state_sig = line

                    for entry in t.get("logs", []):
                        seq = entry.get("seq", 0)
                        up_s = int(entry.get("ms", 0) // 1000)
                        text = entry.get("text", "")
                        logger.line(
                            f"             LOG [+{up_s//3600:02d}:{(up_s//60)%60:02d}:{up_s%60:02d} #{seq}] {text}"
                        )
                        logger.event("device_log", {"seq": seq, "uptimeMs": entry.get("ms", 0), "text": text})

                    last_seq = t.get("lastSeq")
                    if isinstance(last_seq, int):
                        if last_seq < since_seq:
                            logger.line(f"{now_ts_ms()} WARN  device rebooted (log seq reset {since_seq} -> {last_seq})")
                            logger.event("device_reboot", {"fromSeq": since_seq, "toSeq": last_seq})
                            since_seq = 0
                            continue
                        elif last_seq > since_seq:
                            since_seq = last_seq

                    syncer.check_timeout(logger)
                    syncer.maybe_prompt(t, logger, interactive)

                    if args.once:
                        return 0

                except (urllib.error.URLError, TimeoutError, json.JSONDecodeError, OSError) as exc:
                    consecutive_errors += 1
                    if consecutive_errors == 1 or consecutive_errors % 5 == 0:
                        msg = f"{now_ts_ms()} WARN  connection error ({consecutive_errors}): {exc}"
                        print(msg, file=sys.stderr, flush=True)
                        logger.line(msg, print_stdout=False)
                        logger.event("connection_error", {"count": consecutive_errors, "error": str(exc)})
                    if args.once:
                        return 1

                # Poll keyboard responsively while waiting for the next telemetry interval
                target_next = loop_start + max(0.25, args.interval)
                while True:
                    rem = target_next - time.monotonic()
                    if rem <= 0:
                        break
                    ch = keys.poll_key(min(0.08, rem))
                    if not ch:
                        continue
                    k = ch.lower()
                    if k == "q":
                        raise KeyboardInterrupt
                    elif syncer.awaiting_confirm is not None:
                        if k == "y":
                            syncer.handle_confirm(True, last_telemetry or {}, logger)
                        elif k == "n":
                            syncer.handle_confirm(False, last_telemetry or {}, logger)
                    elif k == "t" and last_telemetry is not None:
                        syncer.record_tap(last_telemetry, logger)
                    elif k == "s":
                        syncer.skip_prompt(logger)
                    elif k == "r":
                        syncer.print_report(logger)
                    elif k in ("g", "f", "w", "m") or ch in ("\r", "\n"):
                        label_map = {
                            "g": "GOAL_SEEN_ON_TV",
                            "f": "FACEOFF_CLOCK_STARTED_ON_TV",
                            "w": "WHISTLE_CLOCK_STOPPED_ON_TV",
                            "m": "MANUAL_TV_MARKER",
                            "\r": "MANUAL_TV_MARKER",
                            "\n": "MANUAL_TV_MARKER",
                        }
                        label = label_map.get(k, "MANUAL_TV_MARKER")
                        snap = last_telemetry or {}
                        g_info = snap.get("game", {})
                        p_info = snap.get("pending", {})
                        logger.line(
                            f"{now_ts_ms()} MARK  === {label} === "
                            f"(NHL=P{g_info.get('period', 0)} {g_info.get('timeRemaining', '--:--')} | "
                            f"TV={g_info.get('tvTimeRemaining', '--:--')} | queue={fmt_pending(p_info)})"
                        )
                        logger.event("tv_marker", {"label": label, "telemetry": snap})

    except KeyboardInterrupt:
        if syncer.all_samples:
            syncer.print_report(logger)
        logger.line(f"{now_ts_ms()} Stopped.")
        return 0
    finally:
        logger.close()


if __name__ == "__main__":
    raise SystemExit(main())
