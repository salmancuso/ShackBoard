#!/usr/bin/env python3
"""PSK Reporter probe for the shack board.  (ADDED: new file)

Answers the question the board is built on: for one grid square, how many stations heard it (OUT)
and how many stations inside it heard someone else (IN), band by band. One request returns both
directions, so the board stays inside PSK Reporter's budget.

READ ONLY. It asks PSK Reporter for reception reports and prints what it got.

Run (from the project folder):
    python3 tools/psk_probe.py
    python3 tools/psk_probe.py --watch 12      # every 5 min for 12 hours, logged to CSV

Options:
    --grid CM97bg     the grid to ask about (4 or 6 characters; 4 is used for matching either way)
    --window 900      how far back, in seconds (900 = the last 15 minutes)
    --watch HOURS     keep going, one request every 5 minutes, writing docs/psk/psk-log.csv
    --save            keep the raw XML under docs/psk/
    --quiet           only the summary line (useful with --watch)

PSK Reporter's rule: ONE request every 5 minutes, counting everything from this address. This script
enforces that with a timestamp file (docs/psk/.last-request) and refuses to go early, so running it
beside SkipWatch on the same network is still within the rule as long as you do not run both at once.
"""
from __future__ import annotations

import argparse
import csv
import datetime as dt
import sys
import time
import urllib.error
import urllib.request
import xml.etree.ElementTree as ET
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import Optional

BASE = "https://retrieve.pskreporter.info/query"
# CHANGED 2026-12-16 (public release): the User-Agent carries the callsign given with --call (was W6SAL's).
UA = "ShackBoard-tools/0.2 (callsign not set)"   # replaced from --call; PSK Reporter and NWS ask for contact details
MIN_SECONDS_BETWEEN = 300
RESULT_CAP = 1519   # one answer holds about this many spots; at the cap, assume it was cut off

# band edges in Hz: (name, low, high)
BANDS = [("160m", 1_800_000, 2_000_000), ("80m", 3_500_000, 4_000_000), ("60m", 5_250_000, 5_450_000),
         ("40m", 7_000_000, 7_300_000), ("30m", 10_100_000, 10_150_000), ("20m", 14_000_000, 14_350_000),
         ("17m", 18_068_000, 18_168_000), ("15m", 21_000_000, 21_450_000), ("12m", 24_890_000, 24_990_000),
         ("10m", 28_000_000, 29_700_000), ("6m", 50_000_000, 54_000_000), ("2m", 144_000_000, 148_000_000)]
BAND_ORDER = [b[0] for b in BANDS]


def band_of(freq_hz: int) -> Optional[str]:
    for name, lo, hi in BANDS:
        if lo <= freq_hz <= hi:
            return name
    return None


@dataclass
class Spot:
    sender: str
    receiver: str
    sender_grid: str
    receiver_grid: str
    sender_dxcc: str
    receiver_dxcc: str
    band: Optional[str]
    mode: str
    snr: Optional[int]
    when: int


def query_url(grid: str, window: int) -> str:
    # The query has to use the FOUR character grid. Asking for CM97bg returns almost nothing, because only
    # a fraction of stations report a six character locator. Settings may hold six; the query truncates.
    from urllib.parse import urlencode
    return BASE + "?" + urlencode({"callsign": grid.strip()[:4].upper(), "modify": "grid",
                                   "flowStartSeconds": f"-{window}", "rronly": "1"})


def fetch(url: str, timeout: int = 40) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def parse(xml: bytes) -> list[Spot]:
    root = ET.fromstring(xml)
    out: list[Spot] = []
    for e in root.iter():
        if not e.tag.endswith("receptionReport"):
            continue
        g = e.get
        try:
            freq = int(float(g("frequency", "0")))
        except ValueError:
            freq = 0
        snr = g("sNR")
        try:
            snr_i = int(snr) if snr not in (None, "") else None
        except ValueError:
            snr_i = None
        try:
            when = int(g("flowStartSeconds", "0"))
        except ValueError:
            when = 0
        out.append(Spot(g("senderCallsign", ""), g("receiverCallsign", ""),
                        (g("senderLocator") or "").strip(), (g("receiverLocator") or "").strip(),
                        (g("senderDXCC") or "").strip(), (g("receiverDXCC") or "").strip(),
                        band_of(freq), g("mode", "") or "", snr_i, when))
    return out


def in_grid(locator: str, grid4: str) -> bool:
    return locator[:4].upper() == grid4.upper()


@dataclass
class BandRow:
    out: int = 0
    inn: int = 0
    out_calls: set = None
    in_calls: set = None
    best_out: Optional[int] = None
    best_in: Optional[int] = None
    dest: defaultdict = None     # countries that heard us
    src: defaultdict = None      # countries we heard
    modes: defaultdict = None

    def __post_init__(self):
        self.out_calls = set(); self.in_calls = set()
        self.dest = defaultdict(int); self.src = defaultdict(int); self.modes = defaultdict(int)


def summarize(spots: list[Spot], grid4: str) -> tuple[dict[str, BandRow], int, int]:
    rows: dict[str, BandRow] = {b: BandRow() for b in BAND_ORDER}
    other = 0
    for s in spots:
        if s.band is None:
            other += 1
            continue
        r = rows[s.band]
        ours_sends = in_grid(s.sender_grid, grid4)
        ours_hears = in_grid(s.receiver_grid, grid4)
        if ours_sends and not ours_hears:          # someone out there heard our grid
            r.out += 1
            r.out_calls.add(s.receiver)
            if s.snr is not None and (r.best_out is None or s.snr > r.best_out):
                r.best_out = s.snr
            r.dest[s.receiver_dxcc or (s.receiver_grid[:2].upper() or "unknown")] += 1
            if s.mode:
                r.modes[s.mode] += 1
        elif ours_hears and not ours_sends:        # our grid heard someone out there
            r.inn += 1
            r.in_calls.add(s.sender)
            if s.snr is not None and (r.best_in is None or s.snr > r.best_in):
                r.best_in = s.snr
            r.src[s.sender_dxcc or (s.sender_grid[:2].upper() or "unknown")] += 1
            if s.mode:
                r.modes[s.mode] += 1
        # both ends inside the grid: local, ignored for band openness
    return rows, other, len(spots)


def status(out: int, inn: int) -> str:
    n = out if out >= 3 else (3 if inn >= 10 else 0)
    return "OPEN" if n >= 10 else "SOME" if n >= 3 else "CLOSED"


def top_places(counter, n=3, width=34):
    """ "United States 39, Canada 6" the way SkipWatch words it. """
    parts = [f"{k} {v}" for k, v in sorted(counter.items(), key=lambda kv: -kv[1])[:n]]
    text = ", ".join(parts) or "-"
    return text if len(text) <= width else text[:width - 1] + "\u2026"


def print_report(rows, grid, total, other, window):
    print(f"\n{'BAND':<6}{'OUT':>5}{'IN':>6}  {'STATUS':<8}{'BEST':>6}  {'HEARD US':<34}{'WE HEARD':<34}{'MODES'}")
    print("-" * 132)
    for b in BAND_ORDER:
        r = rows[b]
        modes = ", ".join(k for k, _ in sorted(r.modes.items(), key=lambda kv: -kv[1])[:3]) or "-"
        bo = f"{r.best_out:+d}" if r.best_out is not None else "-"
        print(f"{b:<6}{r.out:>5}{r.inn:>6}  {status(r.out, r.inn):<8}{bo:>6}  "
              f"{top_places(r.dest):<34}{top_places(r.src):<34}{modes}")
    tot_out = sum(r.out for r in rows.values())
    tot_in = sum(r.inn for r in rows.values())
    print("-" * 132)
    print(f"{'TOTAL':<6}{tot_out:>5}{tot_in:>6}   spots in answer: {total}   outside the ham bands or unknown: {other}")
    if total >= RESULT_CAP - 20:
        print(f"WARNING: {total} spots is at PSK Reporter's cap of about {RESULT_CAP}, so the answer was cut off and\n"
              f"         these counts are low. Use a shorter window: --window 300.")
    if tot_out == 0:
        print("NOTE: nobody heard this grid in that window. That means no local station was transmitting, NOT that the bands are shut.")
    return tot_out, tot_in


def log_row(path: Path, when: dt.datetime, rows, total):
    new = not path.exists()
    with path.open("a", newline="") as f:
        w = csv.writer(f)
        if new:
            w.writerow(["utc", "total_spots"] + [f"{b}_out" for b in BAND_ORDER] + [f"{b}_in" for b in BAND_ORDER])
        w.writerow([when.strftime("%Y-%m-%dT%H:%M:%SZ"), total] +
                   [rows[b].out for b in BAND_ORDER] + [rows[b].inn for b in BAND_ORDER])


def wait_for_budget(stamp: Path, quiet: bool) -> None:
    if not stamp.exists():
        return
    try:
        last = float(stamp.read_text().strip())
    except ValueError:
        return
    left = MIN_SECONDS_BETWEEN - (time.time() - last)
    while left > 0:
        if not quiet:
            print(f"\rPSK Reporter allows one request every 5 minutes. Waiting {int(left)} s...   ", end="", flush=True)
        time.sleep(min(5, left))
        left = MIN_SECONDS_BETWEEN - (time.time() - last)
    if not quiet:
        print("\r" + " " * 70 + "\r", end="")


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Probe PSK Reporter for one grid square (read only).")
    ap.add_argument("--grid", default="CM97bg")
    ap.add_argument("--call", default="", help="your callsign, sent in the User-Agent (ADDED 2026-12-16)")
    ap.add_argument("--window", type=int, default=300)   # matches the 5 minute refresh and stays under the cap
    ap.add_argument("--watch", type=float, default=0, help="keep going for this many hours, one request every 5 min")
    ap.add_argument("--save", action="store_true")
    ap.add_argument("--quiet", action="store_true")
    ap.add_argument("--url", default=None, help="use this URL instead (for testing)")
    args = ap.parse_args(argv)
    global UA
    if args.call:
        UA = f"ShackBoard-tools/0.2 ({args.call.upper()})"

    grid4 = args.grid[:4]
    outdir = Path(__file__).resolve().parent.parent / "docs" / "psk"
    outdir.mkdir(parents=True, exist_ok=True)
    stamp = outdir / ".last-request"
    logfile = outdir / "psk-log.csv"

    stop_at = time.time() + args.watch * 3600 if args.watch else None
    first = True
    while True:
        if args.url is None and (not first or stamp.exists()):
            wait_for_budget(stamp, args.quiet)
        first = False
        url = args.url or query_url(args.grid, args.window)
        if not args.quiet:
            print(f"GET {url}")
        try:
            raw = fetch(url)
            stamp.write_text(str(time.time()))
        except urllib.error.HTTPError as e:
            stamp.write_text(str(time.time()))
            print(f"PSK Reporter said {e.code}. {'Slow down: that is their rate limit.' if e.code in (429, 503) else ''}")
            if not stop_at:
                return 1
            continue
        except Exception as e:
            print(f"Could not reach PSK Reporter: {e}")
            if not stop_at:
                return 1
            continue

        now = dt.datetime.now(dt.timezone.utc)
        if args.save:
            (outdir / f"psk-{now:%Y%m%d-%H%M}.xml").write_bytes(raw)
        try:
            spots = parse(raw)
        except ET.ParseError as e:
            print(f"The answer was not XML we could read: {e}")
            if b"rate" in raw[:400].lower() or b"limit" in raw[:400].lower():
                print("It looks like a rate-limit message. Wait a while before trying again.")
            if not stop_at:
                return 1
            continue

        rows, other, total = summarize(spots, grid4)
        if args.quiet:
            to = sum(r.out for r in rows.values()); ti = sum(r.inn for r in rows.values())
            best = max(BAND_ORDER, key=lambda b: rows[b].out * 2 + rows[b].inn)
            print(f"{now:%H:%M}Z  out {to:>4}  in {ti:>5}  best {best}")
        else:
            print(f"\n{args.grid[:4].upper()}  \u00b7  last {args.window // 60} min  \u00b7  {now:%Y-%m-%d %H:%M}Z")
            print_report(rows, args.grid, total, other, args.window)
        log_row(logfile, now, rows, total)

        if not stop_at or time.time() >= stop_at:
            break
    if not args.quiet:
        print(f"\nLogged to {logfile}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
