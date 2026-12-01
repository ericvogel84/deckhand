#!/usr/bin/env python3
"""Fake Home Assistant WebSocket API for the T-019c tests (stdlib only, made-up entities).

Usage: fake_ha_ws.py PORT LOG [MODE]
  LOG  : every text message the client sends is appended as one line of JSON.
  MODE : normal (default) | drop_once (closes the first connection right after the first event)
Behavior: auth_required -> auth (token "test-token" ok, else auth_invalid) -> subscribe_entities -> result +
one "a" event for the requested entities, sent FRAGMENTED in two frames, then a server ping, then one "c" event
200 ms later. call_service on light.* -> success + a "c" event flipping the light; on anything else -> error result.
"""
import base64
import hashlib
import json
import socket
import struct
import sys
import threading
import time

TOKEN = "test-token"
GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
STATES = {
    "light.porch": {"s": "off", "a": {"friendly_name": "Porch"}},
    "lock.front": {"s": "locked", "a": {}},
    "sensor.solar_power": {"s": "1534", "a": {"unit_of_measurement": "W"}},
}

PORT, LOG = int(sys.argv[1]), sys.argv[2]
MODE = sys.argv[3] if len(sys.argv) > 3 else "normal"
connections = 0
log_lock = threading.Lock()


def log(text):
    with log_lock, open(LOG, "a") as f:
        f.write(text + "\n")


def recv_exact(conn, n):
    data = b""
    while len(data) < n:
        chunk = conn.recv(n - len(data))
        if not chunk:
            raise ConnectionError("closed")
        data += chunk
    return data


def read_frame(conn):
    b0, b1 = recv_exact(conn, 2)
    op, masked, ln = b0 & 0x0F, b1 & 0x80, b1 & 0x7F
    if not masked:
        raise ValueError("client frame not masked")
    if ln == 126:
        ln = struct.unpack(">H", recv_exact(conn, 2))[0]
    elif ln == 127:
        ln = struct.unpack(">Q", recv_exact(conn, 8))[0]
    mask = recv_exact(conn, 4)
    data = bytes(c ^ mask[i % 4] for i, c in enumerate(recv_exact(conn, ln)))
    return op, bool(b0 & 0x80), data


def frame(op, data, fin=True):
    head = bytes([(0x80 if fin else 0) | op])
    n = len(data)
    if n < 126:
        head += bytes([n])
    elif n < 65536:
        head += bytes([126]) + struct.pack(">H", n)
    else:
        head += bytes([127]) + struct.pack(">Q", n)
    return head + data


def send_json(conn, obj):
    conn.sendall(frame(1, json.dumps(obj, separators=(",", ":")).encode()))


def read_message(conn):
    """Next text message; answers pings, records pongs."""
    while True:
        op, fin, data = read_frame(conn)
        if op == 9:
            conn.sendall(frame(10, data))
        elif op == 10:
            log(json.dumps({"_pong": data.decode()}))
        elif op == 8:
            raise ConnectionError("client closed")
        elif op == 1:
            if not fin:
                raise ValueError("fragmented client message")
            text = data.decode()
            log(text)
            return json.loads(text)


def handle(conn):
    global connections
    req = b""
    while b"\r\n\r\n" not in req:
        chunk = conn.recv(4096)
        if not chunk:
            return
        req += chunk
    head = req.decode(errors="replace")
    key = ""
    for line in head.split("\r\n")[1:]:
        if line.lower().startswith("sec-websocket-key:"):
            key = line.split(":", 1)[1].strip()
    if not head.startswith("GET /api/websocket ") or not key:
        conn.sendall(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n")
        return
    accept = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()
    conn.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                  "Sec-WebSocket-Accept: %s\r\n\r\n" % accept).encode())
    connections += 1  # count only real WebSocket clients (not the nc -z readiness probe)
    my_number = connections
    send_json(conn, {"type": "auth_required", "ha_version": "2026.11.0"})
    msg = read_message(conn)
    if msg.get("type") != "auth" or msg.get("access_token") != TOKEN:
        send_json(conn, {"type": "auth_invalid", "message": "Invalid access token or password"})
        return
    send_json(conn, {"type": "auth_ok", "ha_version": "2026.11.0"})
    sub_id = None
    while True:
        msg = read_message(conn)
        mid, mtype = msg.get("id"), msg.get("type")
        if mtype == "subscribe_entities":
            sub_id = mid
            send_json(conn, {"id": mid, "type": "result", "success": True, "result": None})
            added = {e: STATES[e] for e in msg.get("entity_ids", []) if e in STATES}
            text = json.dumps({"id": mid, "type": "event", "event": {"a": added}}).encode()
            half = len(text) // 2
            conn.sendall(frame(1, text[:half], fin=False) + frame(0, text[half:], fin=True))
            if MODE == "drop_once" and my_number == 1:
                time.sleep(0.2)
                conn.close()
                return
            conn.sendall(frame(9, b"hi"))
            time.sleep(0.2)
            send_json(conn, {"id": mid, "type": "event",
                             "event": {"c": {"sensor.solar_power": {"+": {"s": "2100", "lc": 1.0}}}}})
        elif mtype == "call_service":
            entity = msg.get("target", {}).get("entity_id", "")
            if msg.get("domain") == "light" and entity in STATES:
                send_json(conn, {"id": mid, "type": "result", "success": True, "result": {}})
                new = "on" if STATES[entity]["s"] == "off" else "off"
                STATES[entity]["s"] = new
                if sub_id is not None:
                    send_json(conn, {"id": sub_id, "type": "event", "event": {"c": {entity: {"+": {"s": new}}}}})
            else:
                send_json(conn, {"id": mid, "type": "result", "success": False,
                                 "error": {"code": "not_found", "message": "Service not found."}})
        elif mtype == "ping":
            send_json(conn, {"id": mid, "type": "pong"})


def serve():
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", PORT))
    srv.listen(5)
    while True:
        conn, _ = srv.accept()

        def run(c=conn):
            try:
                handle(c)
            except (ConnectionError, ValueError, OSError) as e:
                log(json.dumps({"_server_error": str(e)}))
            finally:
                try:
                    c.close()
                except OSError:
                    pass
        threading.Thread(target=run, daemon=True).start()


if __name__ == "__main__":
    serve()
