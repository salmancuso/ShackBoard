#!/usr/bin/env python3
"""Offline tests for psk_probe.py. Uses a pretend PSK Reporter on 127.0.0.1, so no real requests.
Run: python3 tools/test_psk_probe.py
"""
from __future__ import annotations
import io, threading, unittest, tempfile
from contextlib import redirect_stdout
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
import psk_probe as pp

XML = b"""<?xml version="1.0" encoding="UTF-8"?>
<receptionReports currentSeconds="1797355000">
 <receptionReport receiverCallsign="JA1XYZ" receiverLocator="PM95" senderCallsign="K6LOCAL"
   senderLocator="CM97bg" frequency="14074123" flowStartSeconds="1797354900" mode="FT8" sNR="8"/>
 <receptionReport receiverCallsign="VK3ABC" receiverLocator="QF22" senderCallsign="K6LOCAL"
   senderLocator="CM97ab" frequency="14074000" flowStartSeconds="1797354880" mode="FT8" sNR="3"/>
 <receptionReport receiverCallsign="W6SAL" receiverLocator="CM97bg" senderCallsign="JA7PQR"
   senderLocator="PM95" frequency="14074000" flowStartSeconds="1797354870" mode="FT8" sNR="14"/>
 <receptionReport receiverCallsign="W6SAL" receiverLocator="CM97bg" senderCallsign="DL4GHI"
   senderLocator="JO40" frequency="7074000" flowStartSeconds="1797354860" mode="FT8"/>
 <receptionReport receiverCallsign="K6NEAR" receiverLocator="CM97xx" senderCallsign="K6LOCAL"
   senderLocator="CM97bg" frequency="7074000" flowStartSeconds="1797354850" mode="FT8" sNR="20"/>
 <receptionReport receiverCallsign="N7FAR" receiverLocator="DN41" senderCallsign="K6LOCAL"
   senderLocator="CM97bg" frequency="10136000" flowStartSeconds="1797354840" mode="FT4" sNR="-2"/>
 <receptionReport receiverCallsign="W6SAL" receiverLocator="CM97bg" senderCallsign="XE2ABC"
   senderLocator="DL80" frequency="99999000" flowStartSeconds="1797354830" mode="FT8" sNR="1"/>
</receptionReports>"""


class Fake(BaseHTTPRequestHandler):
    last_path = ""
    last_ua = ""
    def log_message(self, *a): pass
    def do_GET(self):
        Fake.last_path = self.path
        Fake.last_ua = self.headers.get("User-Agent", "")
        self.send_response(200); self.send_header("Content-Type", "text/xml")
        self.send_header("Content-Length", str(len(XML))); self.end_headers(); self.wfile.write(XML)


class Tests(unittest.TestCase):
    def test_url(self):
        u = pp.query_url("CM97bg", 900)
        self.assertIn("callsign=CM97", u)          # six characters returns almost nothing: always ask for four
        self.assertNotIn("CM97bg", u)
        self.assertIn("modify=grid", u)
        self.assertIn("flowStartSeconds=-900", u)
        self.assertIn("rronly=1", u)
        self.assertTrue(u.startswith("https://retrieve.pskreporter.info/query?"))

    def test_bands(self):
        self.assertEqual(pp.band_of(14074000), "20m")
        self.assertEqual(pp.band_of(7074000), "40m")
        self.assertEqual(pp.band_of(1840000), "160m")
        self.assertEqual(pp.band_of(144174000), "2m")
        self.assertIsNone(pp.band_of(99999000))

    def test_split_directions(self):
        spots = pp.parse(XML)
        self.assertEqual(len(spots), 7)
        rows, other, total = pp.summarize(spots, "CM97")
        self.assertEqual(other, 1)                      # the out-of-band one
        self.assertEqual(rows["20m"].out, 2)            # JA and VK heard our grid
        self.assertEqual(rows["20m"].inn, 1)            # we heard JA
        self.assertEqual(rows["20m"].best_out, 8)
        self.assertEqual(rows["20m"].best_in, 14)
        self.assertEqual(rows["40m"].out, 0)            # CM97 to CM97 is local, counted in neither
        self.assertEqual(rows["40m"].inn, 1)            # we heard DL, with no report given
        self.assertEqual(rows["30m"].out, 1)
        self.assertEqual(sorted(rows["20m"].dest), ["PM", "QF"])   # no DXCC in the fixture: falls back to the grid prefix
        self.assertEqual(rows["160m"].out, 0)

    def test_countries_and_blank_modes(self):
        xml = (b'<receptionReports>'
               b'<receptionReport receiverCallsign="A" receiverLocator="PM95" senderCallsign="K6L" senderLocator="CM97bg"'
               b' frequency="14074000" mode="FT8" senderDXCC="United States" receiverDXCC="Japan" sNR="5"/>'
               b'<receptionReport receiverCallsign="B" receiverLocator="QF22" senderCallsign="K6L" senderLocator="CM97bg"'
               b' frequency="14074000" mode="" senderDXCC="United States" receiverDXCC="Australia" sNR="1"/>'
               b'<receptionReport receiverCallsign="W6SAL" receiverLocator="CM97bg" senderCallsign="JA7" senderLocator="PM95"'
               b' frequency="14074000" mode="FT8" senderDXCC="Japan" receiverDXCC="United States" sNR="9"/>'
               b'</receptionReports>')
        rows, _, _ = pp.summarize(pp.parse(xml), "CM97")
        self.assertEqual(dict(rows["20m"].dest), {"Japan": 1, "Australia": 1})
        self.assertEqual(dict(rows["20m"].src), {"Japan": 1})
        self.assertEqual(dict(rows["20m"].modes), {"FT8": 2})      # both directions count; the blank mode is left out
        self.assertIn("Japan 1", pp.top_places(rows["20m"].dest))

    def test_status_thresholds(self):
        self.assertEqual(pp.status(10, 0), "OPEN")
        self.assertEqual(pp.status(3, 0), "SOME")
        self.assertEqual(pp.status(2, 0), "CLOSED")
        self.assertEqual(pp.status(0, 10), "SOME")      # heard nobody out, but plenty coming in
        self.assertEqual(pp.status(0, 9), "CLOSED")

    def test_end_to_end(self):
        srv = HTTPServer(("127.0.0.1", 0), Fake)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        port = srv.server_address[1]
        try:
            with tempfile.TemporaryDirectory() as d:
                buf = io.StringIO()
                old = pp.Path
                with redirect_stdout(buf):
                    code = pp.main(["--url", f"http://127.0.0.1:{port}/query", "--grid", "CM97bg"])
                out = buf.getvalue()
                self.assertEqual(code, 0, out)
                self.assertIn("20m", out)
                self.assertIn("TOTAL", out)
                self.assertIn("ShackBoard", Fake.last_ua)
                self.assertTrue(old)
        finally:
            srv.shutdown()

    def test_log_and_cap_warning(self):
        rows, other, total = pp.summarize(pp.parse(XML), "CM97")
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "log.csv"
            import datetime as dt
            pp.log_row(p, dt.datetime(2026, 12, 15, 13, 41, tzinfo=dt.timezone.utc), rows, total)
            pp.log_row(p, dt.datetime(2026, 12, 15, 13, 46, tzinfo=dt.timezone.utc), rows, total)
            lines = p.read_text().strip().splitlines()
            self.assertEqual(len(lines), 3)
            self.assertIn("20m_out", lines[0])
        buf = io.StringIO()
        with redirect_stdout(buf):
            pp.print_report(rows, "CM97bg", pp.RESULT_CAP, other, 900)
        self.assertIn("cut off", buf.getvalue())

    def test_quiet_grid_message(self):
        rows, other, total = pp.summarize([], "CM97")
        buf = io.StringIO()
        with redirect_stdout(buf):
            pp.print_report(rows, "CM97bg", 0, 0, 900)
        self.assertIn("NOT that the bands are shut", buf.getvalue())


if __name__ == "__main__":
    unittest.main(verbosity=2)
