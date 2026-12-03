#!/usr/bin/env python3
"""Fake Home Assistant for the dev-server tests. Made-up entities.
Usage: fake_ha.py PORT [CALLS_LOG]  (service calls are appended to CALLS_LOG as "domain.service entity_id")"""
import json
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

TOKEN = "test-token"
STATES = {
    "light.porch": {"entity_id": "light.porch", "state": "on",
                    "attributes": {"friendly_name": "Porch Light"}},
    "sensor.solar_power": {"entity_id": "sensor.solar_power", "state": "1534",
                           "attributes": {"unit_of_measurement": "W", "friendly_name": "Solar Power"}},
    "lock.front_door": {"entity_id": "lock.front_door", "state": "locked",
                        "attributes": {"friendly_name": "Front Door"}},
    # HTML in a friendly name: the page must show it as text, never as markup.
    "sensor.evil": {"entity_id": "sensor.evil", "state": "1",
                    "attributes": {"friendly_name": "<img src=x id=pwned>Evil"}},
    "lock.back_door": {"entity_id": "lock.back_door", "state": "unlocked",
                       "attributes": {"friendly_name": "Back Door"}},
    "lock.shed": {"entity_id": "lock.shed", "state": "jammed",
                  "attributes": {"friendly_name": "Shed"}},
    "media_player.kitchen": {"entity_id": "media_player.kitchen", "state": "playing",
                             "attributes": {"friendly_name": "Kitchen Speaker"}},
    # T-039b: a closed garage door (asks before opening) and an open blind.
    "cover.garage_door": {"entity_id": "cover.garage_door", "state": "closed",
                          "attributes": {"friendly_name": "Garage Door", "device_class": "garage"}},
    "cover.blind": {"entity_id": "cover.blind", "state": "open",
                    "attributes": {"friendly_name": "Blind", "device_class": "blind"}},
}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, code, body, ctype="application/json"):
        data = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def authorized(self):
        if self.headers.get("Authorization") != "Bearer " + TOKEN:
            self.reply(401, '{"message":"Unauthorized"}')
            return False
        return True

    def do_GET(self):
        if not self.authorized():
            return
        prefix = "/api/states/"
        if self.path.startswith(prefix) and self.path[len(prefix):] in STATES:
            self.reply(200, json.dumps(STATES[self.path[len(prefix):]]))
        else:
            self.reply(404, '{"message":"Entity not found."}')

    def do_POST(self):
        if not self.authorized():
            return
        length = int(self.headers.get("Content-Length", "0"))
        body = json.loads(self.rfile.read(length) or b"{}")
        if self.path.startswith("/api/services/"):
            domain, _, service = self.path[len("/api/services/"):].partition("/")
            if CALLS_LOG:
                with open(CALLS_LOG, "a") as f:
                    f.write(f"{domain}.{service} {body.get('entity_id', '')}\n")
            if body.get("entity_id") in STATES:
                self.reply(200, "[]")
            else:
                self.reply(400, '{"message":"unknown entity"}')
        elif self.path == "/api/template" and "template" in body:
            lines = "".join(f"{eid}\t{s['attributes']['friendly_name']}\n" for eid, s in STATES.items())
            self.reply(200, lines, "text/plain; charset=utf-8")
        else:
            self.reply(400, '{"message":"bad request"}')


CALLS_LOG = sys.argv[2] if len(sys.argv) > 2 else None

if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), Handler).serve_forever()
