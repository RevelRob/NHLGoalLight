#!/usr/bin/env python3
"""
Live NHL Goal Light telemetry & event-log watcher.

Usage:
  python3 Firmware/scripts/watch_live.py http://goallight-main.local
  python3 Firmware/scripts/watch_live.py 192.168.1.50 --interval 1.0 --once
"""

import argparse
import datetime
import json
import sys
import time
import urllib.error
import urllib.request


def normalize_base_url(target: str) -> str:
    t = target.strip().rstrip("/")
    if not t.startswith("http://") and not t.startswith("https://"):
        t = "http://" + t
    return t


def fmt_pending(pend: dict) -> str:
    parts = []
    if pend.get("goalMs", -1) >= 0:
        parts.append(f"GOAL={pend['goalMs']/1000:.1f}s")
    if pend.get("opponentMs", -1) >= 0:
        parts.append(f"OPP={pend['opponentMs']/1000:.1f}s")
    if pend.get("powerPlayMs", -1) >= 0:
        parts.append(f"PP={pend['powerPlayMs']/1000:.1f}s")
    if pend.get("periodMs", -1) >= 0:
        parts.append(f"PERIOD={pend['periodMs']/1000:.1f}s")
    if pend.get("intermissionMs", -1) >= 0:
        tgt = "ON" if pend.get("intermissionTarget") else "OFF"
        parts.append(f"INTERM({tgt})={pend['intermissionMs']/1000:.1f}s")
    return " | ".join(parts) if parts else "none"


def fmt_state_line(t: dict) -> str:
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
    return (
        f"[{state}] {away} {a_sc} - {h_sc} {home} {clk_str} | "
        f"delay={delay}s age={age}s | LED={led_mode} AUDIO={aud} | queue={fmt_pending(pend)}"
    )


def fetch_telemetry(base_url: str, since_seq: int, timeout: float = 4.0) -> dict:
    url = f"{base_url}/api/telemetry?since={since_seq}"
    req = urllib.request.Request(url, headers={"Accept": "application/json"})
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return json.loads(resp.read().decode("utf-8", errors="replace"))


def main() -> int:
    parser = argparse.ArgumentParser(description="Watch live NHL Goal Light telemetry & logs.")
    parser.add_argument("host", help="Device URL, hostname (.local), or IP address")
    parser.add_argument("--interval", type=float, default=1.0, help="Poll interval in seconds (default: 1.0)")
    parser.add_argument("--once", action="store_true", help="Fetch a single snapshot and exit")
    args = parser.parse_args()

    base_url = normalize_base_url(args.host)
    since_seq = 0
    last_state_sig = ""
    consecutive_errors = 0

    print(f"Watching NHL Goal Light telemetry at {base_url}/api/telemetry (Ctrl+C to stop)...", flush=True)

    while True:
        try:
            t = fetch_telemetry(base_url, since_seq)
            consecutive_errors = 0

            line = fmt_state_line(t)
            sig = line
            if sig != last_state_sig:
                now_str = datetime.datetime.now().strftime("%H:%M:%S")
                print(f"{now_str} STATUS {line}", flush=True)
                last_state_sig = sig

            for entry in t.get("logs", []):
                seq = entry.get("seq", 0)
                up_s = int(entry.get("ms", 0) // 1000)
                text = entry.get("text", "")
                print(f"         LOG [+{up_s//3600:02d}:{(up_s//60)%60:02d}:{up_s%60:02d} #{seq}] {text}", flush=True)

            last_seq = t.get("lastSeq")
            if isinstance(last_seq, int):
                if last_seq < since_seq:
                    now_str = datetime.datetime.now().strftime("%H:%M:%S")
                    print(f"{now_str} WARN  device rebooted (log seq reset {since_seq} -> {last_seq})", flush=True)
                    since_seq = 0
                    continue
                elif last_seq > since_seq:
                    since_seq = last_seq

            if args.once:
                return 0
        except KeyboardInterrupt:
            print("\nStopped.", flush=True)
            return 0
        except (urllib.error.URLError, TimeoutError, json.JSONDecodeError, OSError) as exc:
            consecutive_errors += 1
            if consecutive_errors == 1 or consecutive_errors % 5 == 0:
                now_str = datetime.datetime.now().strftime("%H:%M:%S")
                print(f"{now_str} WARN  connection error ({consecutive_errors}): {exc}", file=sys.stderr, flush=True)
            if args.once:
                return 1

        time.sleep(max(0.25, args.interval))


if __name__ == "__main__":
    raise SystemExit(main())
