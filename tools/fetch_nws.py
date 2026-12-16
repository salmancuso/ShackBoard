#!/usr/bin/env python3
"""NWS alerts sample fetcher for the shack board.  (ADDED: new file, 2026-12-15)

Round 3 groundwork. The header slot shows the live NWS alert for home, or ALL CLEAR when there is
none. This saves real answers from api.weather.gov under docs/nws/ so the firmware's alert reader
can be written and tested against them:

  alerts_home     active alerts for the board's own point (often empty, which is a case worth having)
  alerts_state    active alerts for a whole state (almost never empty, so we see real alert shapes)

READ ONLY. Two requests.

Run (from shack-board-fw):
    python3 tools/fetch_nws.py
    python3 tools/fetch_nws.py --lat 37.27 --lon -121.88 --state CA --call N0CALL
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import sys
import urllib.error
import urllib.request
from pathlib import Path

# CHANGED 2026-12-16 (public release): the User-Agent carries the callsign given with --call (was W6SAL's).
UA = "ShackBoard-tools/0.2 (callsign not set)"   # replaced from --call; PSK Reporter and NWS ask for contact details
TIMEOUT = 20
OUT_DIR = Path(__file__).resolve().parent.parent / "docs" / "nws"
BASE = "https://api.weather.gov/alerts/active"

# Willow Glen, San Jose. NWS wants no more than 4 decimal places.
HOME_LAT = 37.3080
HOME_LON = -121.8980


def fetch(url: str) -> tuple[bytes | None, str]:
    req = urllib.request.Request(url, headers={"User-Agent": UA, "Accept": "application/geo+json"})
    try:
        with urllib.request.urlopen(req, timeout=TIMEOUT) as resp:
            body = resp.read()
            return body, f"HTTP {resp.status}, {len(body):,} bytes"
    except urllib.error.HTTPError as e:
        return None, f"HTTP {e.code} {e.reason}"
    except (urllib.error.URLError, TimeoutError, OSError) as e:
        return None, f"failed: {e}"


def preview(body: bytes) -> list[str]:
    try:
        data = json.loads(body)
    except json.JSONDecodeError as e:
        return [f"  not JSON: {e}"]
    feats = data.get("features", [])
    out = [f"  alerts: {len(feats)}   title: {data.get('title', '')}"]
    for f in feats[:12]:
        p = f.get("properties", {})
        out.append(f"  - {p.get('event')}  [{p.get('severity')}/{p.get('urgency')}/{p.get('certainty')}]"
                   f"  {p.get('status')} {p.get('messageType')}")
        out.append(f"      onset {p.get('onset')}  ends {p.get('ends')}  expires {p.get('expires')}")
        out.append(f"      {(p.get('headline') or '')[:110]}")
        out.append(f"      area: {(p.get('areaDesc') or '')[:110]}")
    if len(feats) > 12:
        out.append(f"  ... and {len(feats) - 12} more")
    if feats:
        keys = list(feats[0].get("properties", {}).keys())
        out.append(f"  property keys: {keys}")
    return out


def run(lat: float, lon: float, state: str) -> int:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    stamp = dt.datetime.now(dt.timezone.utc).strftime("%Y%m%d-%H%MZ")
    jobs = [
        ("alerts_home", f"{BASE}?point={lat:.4f},{lon:.4f}", "active alerts for home"),
        (f"alerts_{state.lower()}", f"{BASE}?area={state.upper()}", f"active alerts for all of {state.upper()}"),
    ]
    failures = 0
    for key, url, about in jobs:
        print(f"\n== {key}: {about}\n   {url}")
        body, note = fetch(url)
        print(f"   {note}")
        if body is None:
            failures += 1
            continue
        path = OUT_DIR / f"{key}-{stamp}.json"
        path.write_bytes(body)
        print(f"   saved {path.relative_to(OUT_DIR.parent.parent)}")
        print("\n".join(preview(body)))
    print(f"\nDone. {failures} failed. Samples in {OUT_DIR}")
    return 1 if failures else 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--lat", type=float, default=HOME_LAT)
    ap.add_argument("--lon", type=float, default=HOME_LON)
    ap.add_argument("--state", default="CA", help="two letter state for the busy sample")
    ap.add_argument("--call", default="", help="your callsign, sent in the User-Agent (ADDED 2026-12-16)")
    args = ap.parse_args()
    global UA
    if args.call:
        UA = f"ShackBoard-tools/0.2 ({args.call.upper()})"
    return run(args.lat, args.lon, args.state)


if __name__ == "__main__":
    sys.exit(main())
