#!/usr/bin/env python3
# Pretend ScreenScraper API for tests (stdlib only).
#   tools/ss-mock.py PORT [BUSY_FILE]
# While BUSY_FILE exists, the next game lookup gets 429 ("too many at once")
# and the file is removed, so the one after works again.
# Account player / secret, developer key dev / devsecret. Knows a few games;
# everything else is 404. /libretro/... is always 404, so with
# SPARK_ART_BASE=http://127.0.0.1:PORT/libretro every game falls through
# to ScreenScraper.
import json
import os
import struct
import sys
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

KNOWN = {"galaga.zip", "Duck Tales (USA).nes", "Pitfall! (USA).a26", "Chrono Trigger (USA).sfc"}
# Real cartridge pictures: a photo for some games, only a label scan for others.
CART = {"Duck Tales (USA).nes", "Chrono Trigger (USA).sfc"}
LABEL = {"Pitfall! (USA).a26"}


def png(w=60, h=80, rgb=(200, 60, 40)):
    raw = b"".join(b"\x00" + bytes(rgb) * w for _ in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


class H(BaseHTTPRequestHandler):
    def send(self, code, body, ctype="application/json"):
        b = body if isinstance(body, bytes) else body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)

    def do_GET(self):
        u = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(u.query).items()}
        sys.stderr.write("mock: %s %s\n" % (u.path, q.get("romnom", "")))
        if u.path.startswith("/media/"):
            return self.send(200, png(), "image/png")
        if not u.path.startswith("/api2/"):
            return self.send(404, "not found", "text/plain")
        if q.get("devid") != "dev" or q.get("devpassword") != "devsecret":
            return self.send(403, "Erreur de login : Vérifier vos identifiants développeur !", "text/plain")
        if q.get("ssid") != "player" or q.get("sspassword") != "secret":
            return self.send(403, "Erreur de login : Vérifier vos identifiants utilisateur !", "text/plain")
        user = {"id": "player", "maxthreads": "1", "requeststoday": "12", "maxrequestsperday": "20000"}
        if u.path == "/api2/ssuserInfos.php":
            return self.send(200, json.dumps({"header": {}, "response": {"ssuser": user}}))
        if u.path == "/api2/jeuInfos.php":
            busy = sys.argv[2] if len(sys.argv) > 2 else ""
            if busy and os.path.exists(busy):
                os.remove(busy)
                sys.stderr.write("mock: busy\n")
                return self.send(429, "Le nombre maximal de threads est atteint", "text/plain")
            name = q.get("romnom", "")
            if name not in KNOWN:
                return self.send(404, "Erreur : Rom/Iso/Dossier non trouvée !", "text/plain")
            port = self.server.server_address[1]
            medias = [
                {"type": "ss", "region": "us", "url": "http://127.0.0.1:%d/media/ss" % port},
                {"type": "box-2D", "region": "jp", "url": "http://127.0.0.1:%d/media/jp?x=1" % port},
                {"type": "box-2D", "region": "us", "url": "http://127.0.0.1:%d/media/us?x=1" % port},
            ]
            if name in CART:
                medias.append({"type": "support-2D", "region": "us", "url": "http://127.0.0.1:%d/media/cart" % port})
            if name in LABEL:
                medias.append({"type": "support-texture", "region": "us", "url": "http://127.0.0.1:%d/media/label" % port})
            return self.send(200, json.dumps({"response": {"ssuser": user, "jeu": {"medias": medias}}}))
        return self.send(400, "bad", "text/plain")

    def log_message(self, *a):
        pass


ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), H).serve_forever()
