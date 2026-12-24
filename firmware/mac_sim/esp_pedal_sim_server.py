#!/usr/bin/env python3
"""esp-pedal desktop simulator - local server + browser UI.

Uses only the Python 3 standard library (macOS ships /usr/bin/python3 with the
Xcode Command Line Tools) and the compiled C11 DSP library
(libesp_pedal.dylib on macOS, libesp_pedal.so on Linux), loaded with ctypes.

The browser UI (web/) plays audio through the Web Audio API: an AudioWorklet
asks this server for processed PCM blocks over HTTP, and every block is
processed by the real C11 engine (effects + pre-FX tuner + post-FX level meter).

  python3 esp_pedal_sim_server.py [--port 8765] [--no-browser]
"""
import argparse
import ctypes
import json
import os
import sys
import tempfile
import threading
import time
import urllib.parse
import webbrowser
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.join(HERE, "web")
SAMPLES = os.path.join(HERE, "samples")
# Real CC0 electric-guitar DI recordings (see samples/SOURCES.md), listed in menu order.
DEFAULT_SAMPLE = "real_single_coil_riff.wav"
SAMPLE_ORDER = [DEFAULT_SAMPLE, "real_humbucker_chords.wav", "real_clean_lead.wav", "real_open_strings.wav"]


def list_samples():
    """All *.wav files currently in samples/, known ones first in SAMPLE_ORDER, then any extras A-Z."""
    found = [f for f in os.listdir(SAMPLES) if f.lower().endswith(".wav")] if os.path.isdir(SAMPLES) else []
    known = [f for f in SAMPLE_ORDER if f in found]
    return known + sorted(f for f in found if f not in SAMPLE_ORDER)
NUM_FX = 6
STATE_N = 64


def find_library():
    names = ["libesp_pedal.dylib", "libesp_pedal.so"]
    if sys.platform == "darwin":
        names.reverse()
        names.reverse()
    for n in names:
        p = os.path.join(HERE, n)
        if os.path.exists(p):
            return p
    raise SystemExit("DSP library not found. Run ./build_and_launch_mac.sh (or 'make') first.")


class Engine:
    def __init__(self):
        self.lib = ctypes.CDLL(find_library())
        L = self.lib
        vp = ctypes.c_void_p
        L.ep_sim_create.restype = vp
        L.ep_sim_destroy.argtypes = [vp]
        L.ep_sim_load_wav.argtypes = [vp, ctypes.c_char_p, ctypes.c_int]
        L.ep_sim_load_wav.restype = ctypes.c_int
        L.ep_sim_set_effect.argtypes = [vp, ctypes.c_int]
        L.ep_sim_set_bypass.argtypes = [vp, ctypes.c_int]
        L.ep_sim_set_pot.argtypes = [vp, ctypes.c_int, ctypes.c_float]
        L.ep_sim_set_led_mode.argtypes = [vp, ctypes.c_int]
        L.ep_sim_set_playing.argtypes = [vp, ctypes.c_int]
        L.ep_sim_set_loop.argtypes = [vp, ctypes.c_int]
        L.ep_sim_seek.argtypes = [vp, ctypes.c_float]
        L.ep_sim_set_input_gain_db.argtypes = [vp, ctypes.c_float]
        L.ep_sim_set_param.argtypes = [vp, ctypes.c_int, ctypes.c_int, ctypes.c_int]
        L.ep_sim_get_param.argtypes = [vp, ctypes.c_int, ctypes.c_int]
        L.ep_sim_get_param.restype = ctypes.c_int
        L.ep_sim_footswitch.argtypes = [vp, ctypes.c_int, ctypes.c_int]
        L.ep_sim_process_block.argtypes = [vp, ctypes.POINTER(ctypes.c_float), ctypes.c_int]
        L.ep_sim_get_state.argtypes = [vp, ctypes.POINTER(ctypes.c_float)]
        L.ep_sim_get_scope.argtypes = [vp, ctypes.c_int, ctypes.POINTER(ctypes.c_float), ctypes.c_int]
        L.ep_sim_get_scope.restype = ctypes.c_int
        L.ep_sim_get_spectrum.argtypes = [vp, ctypes.POINTER(ctypes.c_float), ctypes.c_int]
        L.ep_sim_get_spectrum.restype = ctypes.c_int
        L.ep_sim_effect_name.argtypes = [ctypes.c_int]
        L.ep_sim_effect_name.restype = ctypes.c_char_p
        L.ep_sim_pot_name.argtypes = [ctypes.c_int, ctypes.c_int]
        L.ep_sim_pot_name.restype = ctypes.c_char_p
        L.ep_sim_format_pot.argtypes = [vp, ctypes.c_int, ctypes.c_char_p, ctypes.c_int]
        L.ep_sim_tuner_note.argtypes = [vp, ctypes.c_char_p, ctypes.c_int]
        L.ep_sim_status_text.argtypes = [vp, ctypes.c_char_p, ctypes.c_int]
        L.ep_sim_version.restype = ctypes.c_char_p
        L.ep_sim_render_wav.argtypes = [vp, ctypes.c_char_p]
        L.ep_sim_render_wav.restype = ctypes.c_int
        self.h = L.ep_sim_create()
        self.lock = threading.Lock()
        self.source_name = ""
        self.source_bytes = b""

    # ---- helpers
    def names(self):
        return {
            "effects": [self.lib.ep_sim_effect_name(i).decode() for i in range(NUM_FX)],
            "pots": [[self.lib.ep_sim_pot_name(i, p).decode() for p in range(3)] for i in range(NUM_FX)],
            "version": self.lib.ep_sim_version().decode(),
        }

    def load_wav_bytes(self, data, name):
        rc = self.lib.ep_sim_load_wav(self.h, data, len(data))
        if rc == 0:
            self.source_name = name
            self.source_bytes = data
        return rc

    def process(self, n):
        buf = (ctypes.c_float * n)()
        self.lib.ep_sim_process_block(self.h, buf, n)
        return buf

    def state(self):
        st = (ctypes.c_float * STATE_N)()
        self.lib.ep_sim_get_state(self.h, st)
        s = list(st)
        fx = int(s[0])
        b = ctypes.create_string_buffer(64)
        self.lib.ep_sim_tuner_note(self.h, b, 64)
        note = b.value.decode(errors="replace")
        pots = []
        for p in range(3):
            self.lib.ep_sim_format_pot(self.h, p, b, 64)
            pots.append(b.value.decode(errors="replace"))
        self.lib.ep_sim_status_text(self.h, b, 64)
        status = b.value.decode(errors="replace")
        scope_in = (ctypes.c_float * 256)()
        scope_out = (ctypes.c_float * 256)()
        spec = (ctypes.c_float * 48)()
        self.lib.ep_sim_get_scope(self.h, 0, scope_in, 256)
        self.lib.ep_sim_get_scope(self.h, 1, scope_out, 256)
        self.lib.ep_sim_get_spectrum(self.h, spec, 48)
        leds = [[int(s[24 + 3 * i]), int(s[25 + 3 * i]), int(s[26 + 3 * i])] for i in range(8)]
        return {
            "effect": fx,
            "effect_name": self.lib.ep_sim_effect_name(fx).decode(),
            "bypass": bool(s[1]),
            "led_mode": int(s[2]),
            "pot": [s[3], s[4], s[5]],
            "pot_names": [self.lib.ep_sim_pot_name(fx, p).decode() for p in range(3)],
            "pot_text": pots,
            "tuner": {"hz": s[6], "cents": s[7], "midi": int(s[8]), "valid": bool(s[9]), "note": note},
            "level": {"rms_db": s[10], "peak_db": s[11], "peak_hold_db": s[12], "clip": bool(s[13])},
            "playing": bool(s[14]),
            "position": s[15],
            "length_sec": s[16],
            "loop": bool(s[18]),
            "input_gain_db": s[19],
            "leds": leds,
            "cpu_load": s[49],
            "nan_count": int(s[50]),
            "status": status,
            "source": self.source_name,
            "scope_in": [round(v, 4) for v in scope_in],
            "scope_out": [round(v, 4) for v in scope_out],
            "spectrum": [round(v, 1) for v in spec],
        }


ENGINE = None
MIME = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8",
        ".css": "text/css; charset=utf-8", ".wav": "audio/wav", ".png": "image/png",
        ".json": "application/json", ".svg": "image/svg+xml"}


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        if os.environ.get("EP_SIM_VERBOSE"):
            super().log_message(fmt, *args)

    def _send(self, code, body, ctype="application/json", extra=None):
        if isinstance(body, str):
            body = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        if extra:
            for k, v in extra.items():
                self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def _json(self, obj, code=200):
        self._send(code, json.dumps(obj), "application/json")

    def _file(self, path):
        if not os.path.isfile(path):
            return self._send(404, "not found", "text/plain")
        ext = os.path.splitext(path)[1]
        with open(path, "rb") as f:
            self._send(200, f.read(), MIME.get(ext, "application/octet-stream"))

    def do_GET(self):
        u = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(u.query)
        p = u.path
        E = ENGINE
        if p == "/" or p == "/index.html":
            return self._file(os.path.join(WEB, "index.html"))
        if p.startswith("/web/"):
            return self._file(os.path.join(WEB, os.path.basename(p)))
        if p.startswith("/samples/"):
            return self._file(os.path.join(SAMPLES, os.path.basename(p)))
        if p == "/api/info":
            info = E.names()
            info["samples"] = list_samples()
            info["default_sample"] = DEFAULT_SAMPLE
            info["platform"] = sys.platform
            return self._json(info)
        if p == "/api/state":
            with E.lock:
                return self._json(E.state())
        if p == "/api/audio":
            n = int(q.get("n", ["2048"])[0])
            n = max(64, min(n, 16384))
            with E.lock:
                buf = E.process(n)
            return self._send(200, bytes(buf), "application/octet-stream")
        if p == "/api/export":
            with E.lock:
                fd, tmp = tempfile.mkstemp(suffix=".wav")
                os.close(fd)
                rc = E.lib.ep_sim_render_wav(E.h, tmp.encode())
                st = E.state()
            if rc != 0:
                os.unlink(tmp)
                return self._json({"error": "nothing loaded", "rc": rc}, 400)
            with open(tmp, "rb") as f:
                data = f.read()
            os.unlink(tmp)
            base = os.path.splitext(E.source_name or "guitar")[0]
            tag = "bypass" if st["bypass"] else st["effect_name"].lower().replace(" ", "_").replace("-", "")
            fname = "%s_%s.wav" % (base, tag)
            return self._send(200, data, "audio/wav", {"Content-Disposition": 'attachment; filename="%s"' % fname})
        return self._send(404, "not found", "text/plain")

    def do_POST(self):
        u = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(u.query)
        n = int(self.headers.get("Content-Length", "0") or 0)
        body = self.rfile.read(n) if n else b""
        E = ENGINE
        if u.path == "/api/load_sample":
            name = os.path.basename(q.get("name", [""])[0])
            path = os.path.join(SAMPLES, name)
            if not os.path.isfile(path):
                return self._json({"error": "no such sample"}, 404)
            with open(path, "rb") as f:
                data = f.read()
            with E.lock:
                rc = E.load_wav_bytes(data, name)
                st = E.state()
            return self._json({"rc": rc, "state": st})
        if u.path == "/api/upload":
            name = os.path.basename(q.get("name", ["upload.wav"])[0])
            with E.lock:
                rc = E.load_wav_bytes(body, name)
                st = E.state()
            if rc != 0:
                return self._json({"error": "unsupported WAV (need PCM 8/16/24/32-bit or float 32/64-bit)", "rc": rc}, 400)
            return self._json({"rc": rc, "state": st})
        if u.path == "/api/control":
            try:
                c = json.loads(body.decode() or "{}")
            except ValueError:
                return self._json({"error": "bad json"}, 400)
            L = E.lib
            with E.lock:
                if "effect" in c:
                    L.ep_sim_set_effect(E.h, int(c["effect"]))
                if "next" in c:
                    st = E.state()
                    L.ep_sim_set_effect(E.h, (st["effect"] + int(c["next"])) % NUM_FX)
                if "bypass" in c:
                    L.ep_sim_set_bypass(E.h, 1 if c["bypass"] else 0)
                if "toggle_bypass" in c:
                    st = E.state()
                    L.ep_sim_set_bypass(E.h, 0 if st["bypass"] else 1)
                if "pot" in c:
                    L.ep_sim_set_pot(E.h, int(c["pot"][0]), float(c["pot"][1]))
                if "led_mode" in c:
                    L.ep_sim_set_led_mode(E.h, int(c["led_mode"]))
                if "toggle_led_mode" in c:
                    L.ep_sim_set_led_mode(E.h, -1)
                if "playing" in c:
                    L.ep_sim_set_playing(E.h, 1 if c["playing"] else 0)
                if "toggle_playing" in c:
                    st = E.state()
                    L.ep_sim_set_playing(E.h, 0 if st["playing"] else 1)
                if "loop" in c:
                    L.ep_sim_set_loop(E.h, 1 if c["loop"] else 0)
                if "seek" in c:
                    L.ep_sim_seek(E.h, float(c["seek"]))
                if "input_gain_db" in c:
                    L.ep_sim_set_input_gain_db(E.h, float(c["input_gain_db"]))
                if "param" in c:
                    L.ep_sim_set_param(E.h, int(c["param"][0]), int(c["param"][1]), int(c["param"][2]))
                if "footswitch" in c:
                    L.ep_sim_footswitch(E.h, int(c["footswitch"][0]), int(c["footswitch"][1]))
                st = E.state()
            return self._json(st)
        return self._send(404, "not found", "text/plain")


def main():
    global ENGINE
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--no-browser", action="store_true")
    a = ap.parse_args()
    ENGINE = Engine()
    # Start with the default real guitar DI sample (fall back to the first WAV found).
    avail = list_samples()
    first_name = DEFAULT_SAMPLE if DEFAULT_SAMPLE in avail else (avail[0] if avail else None)
    if first_name:
        with open(os.path.join(SAMPLES, first_name), "rb") as f:
            ENGINE.load_wav_bytes(f.read(), first_name)
    port = a.port
    srv = None
    for attempt in range(20):
        try:
            srv = ThreadingHTTPServer(("127.0.0.1", port), Handler)
            break
        except OSError:
            port += 1
    if srv is None:
        raise SystemExit("no free port")
    url = "http://127.0.0.1:%d/" % port
    print("esp-pedal simulator:", ENGINE.names()["version"])
    print("Open", url, " in your browser.  Press Ctrl+C here to stop.")
    sys.stdout.flush()
    if not a.no_browser:
        threading.Timer(0.6, lambda: webbrowser.open(url)).start()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        print("\nbye")


if __name__ == "__main__":
    main()
