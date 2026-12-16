#!/usr/bin/env python3
"""Solar and geomagnetic sample fetcher for the shack board.  (ADDED: new file, 2026-12-15)

Round 2 groundwork. Pulls one sample from each candidate source, saves the raw answer under
docs/solar/, and prints a short preview so we can decide NOAA vs hamqsl with real data in hand.
The firmware's solar module and its tests are written against these saved files.

READ ONLY. One request per source, nothing else.

Run (from shack-board-fw):
    python3 tools/fetch_solar.py
    python3 tools/fetch_solar.py --only kp_forecast hamqsl
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import sys
import urllib.error
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path

# CHANGED 2026-12-16 (public release): the User-Agent carries the callsign given with --call (was W6SAL's).
UA = "ShackBoard-tools/0.2 (callsign not set)"   # replaced from --call; PSK Reporter and NWS ask for contact details
TIMEOUT = 20
OUT_DIR = Path(__file__).resolve().parent.parent / "docs" / "solar"

SWPC = "https://services.swpc.noaa.gov"

# (key, url, kind, what it gives the board)
SOURCES = [
    ("daily_indices", f"{SWPC}/text/daily-solar-indices.txt", "text",
     "NOAA daily: SFI, sunspot number, sunspot area, flare counts"),
    # ADDED 2026-12-15: the A and K indices live here, not in daily-solar-indices
    ("daily_geomag", f"{SWPC}/text/daily-geomagnetic-indices.txt", "text",
     "NOAA daily: A index and eight 3 hour K values (Fredericksburg, College, Planetary)"),
    ("f107_now", f"{SWPC}/products/summary/10cm-flux.json", "json",
     "NOAA latest 10.7 cm flux (SFI)"),
    ("kp_recent", f"{SWPC}/products/noaa-planetary-k-index.json", "json",
     "NOAA planetary Kp, last week, 3 hour steps"),
    ("kp_forecast", f"{SWPC}/products/noaa-planetary-k-index-forecast.json", "json",
     "NOAA Kp observed + predicted, 3 hour steps"),
    ("xray", f"{SWPC}/json/goes/primary/xrays-6-hour.json", "json",
     "GOES X-ray flux, last 6 hours"),
    # CHANGED 2026-12-15: products/solar-wind/*-2-hour.json returned 404; real-time solar wind feeds instead
    ("wind_plasma", f"{SWPC}/json/rtsw/rtsw_wind_1m.json", "json",
     "Solar wind speed and density, 1 minute steps"),
    ("wind_mag", f"{SWPC}/json/rtsw/rtsw_mag_1m.json", "json",
     "Solar wind magnetic field (Bt, Bz), 1 minute steps"),
    ("hamqsl", "https://www.hamqsl.com/solarxml.php", "xml",
     "N0NBH all-in-one: SFI, SSN, A, K, X-ray, wind, band ratings"),
]


def fetch(url: str) -> tuple[bytes | None, str]:
    """Return (body, note). body is None on failure; note says what happened."""
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    try:
        with urllib.request.urlopen(req, timeout=TIMEOUT) as resp:
            body = resp.read()
            return body, f"HTTP {resp.status}, {len(body):,} bytes"
    except urllib.error.HTTPError as e:
        return None, f"HTTP {e.code} {e.reason}"
    except (urllib.error.URLError, TimeoutError, OSError) as e:
        return None, f"failed: {e}"


def save(key: str, kind: str, body: bytes, stamp: str) -> Path:
    ext = {"json": "json", "xml": "xml", "text": "txt"}[kind]
    path = OUT_DIR / f"{key}-{stamp}.{ext}"
    path.write_bytes(body)
    return path


def preview_text(body: bytes) -> list[str]:
    """Daily text files: comment header, then one row per day. Show the last 3 days."""
    # CHANGED 2026-12-15: dropped the hard-coded column label, which was wrong; the two files differ
    lines = body.decode("utf-8", "replace").splitlines()
    data = [ln for ln in lines if ln[:4].isdigit()]
    return ["  last 3 days (see the file header for columns):"] + [f"  {ln}" for ln in data[-3:]]


def preview_json(key: str, body: bytes) -> list[str]:
    try:
        data = json.loads(body)
    except json.JSONDecodeError as e:
        return [f"  not JSON: {e}"]
    out: list[str] = []
    # SWPC "products" are a list of lists with a header row first; "json/" feeds are a list of dicts
    if isinstance(data, list) and data and isinstance(data[0], list):
        out.append(f"  columns: {data[0]}")
        out.append(f"  rows: {len(data) - 1}")
        for row in data[-3:]:
            out.append(f"  {row}")
    elif isinstance(data, list) and data and isinstance(data[0], dict):
        out.append(f"  rows: {len(data)}, keys: {list(data[0].keys())}")
        for row in data[-2:]:
            out.append(f"  {row}")
    else:
        out.append(f"  {json.dumps(data)[:300]}")
    return out


def preview_xml(body: bytes) -> list[str]:
    try:
        root = ET.fromstring(body)
    except ET.ParseError as e:
        return [f"  not XML: {e}"]
    sd = root.find("solardata")
    if sd is None:
        return ["  no <solardata> element"]
    fields = ["updated", "solarflux", "sunspots", "aindex", "kindex", "xray", "solarwind", "magneticfield",
              "geomagfield", "signalnoise"]
    out = [f"  {f}: {(sd.findtext(f) or '').strip()}" for f in fields]
    bands = sd.find("calculatedconditions")
    if bands is not None:
        ratings = [f"{b.get('name')} {b.get('time')}={b.text}" for b in bands.findall("band")]
        out.append(f"  band ratings (predicted): {', '.join(ratings)}")
    return out


def run(only: list[str] | None) -> int:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    stamp = dt.datetime.now(dt.timezone.utc).strftime("%Y%m%d-%H%MZ")
    failures = 0
    for key, url, kind, about in SOURCES:
        if only and key not in only:
            continue
        print(f"\n== {key}: {about}\n   {url}")
        body, note = fetch(url)
        print(f"   {note}")
        if body is None:
            failures += 1
            continue
        path = save(key, kind, body, stamp)
        print(f"   saved {path.relative_to(OUT_DIR.parent.parent)}")
        if kind == "text":
            lines = preview_text(body)
        elif kind == "json":
            lines = preview_json(key, body)
        else:
            lines = preview_xml(body)
        print("\n".join(lines))
    print(f"\nDone. {failures} failed. Samples in {OUT_DIR}")
    return 1 if failures else 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--only", nargs="+", choices=[s[0] for s in SOURCES], help="fetch just these sources")
    ap.add_argument("--call", default="", help="your callsign, sent in the User-Agent (ADDED 2026-12-16)")
    args = ap.parse_args()
    global UA
    if args.call:
        UA = f"ShackBoard-tools/0.2 ({args.call.upper()})"
    return run(args.only)


if __name__ == "__main__":
    sys.exit(main())
