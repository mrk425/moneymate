"""Authenticated notification list/read checks."""

import json
import os
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

SECRET = "test-only-secret-0123456789abcdef0123456789abcdef"


def request(base, method, route, body=None, token=None):
    headers = {}
    payload = None
    if body is not None:
        headers["Content-Type"] = "application/json"
        payload = json.dumps(body).encode()
    if token:
        headers["Authorization"] = f"Bearer {token}"
    call = urllib.request.Request(base + route, payload, headers, method=method)
    try:
        with urllib.request.urlopen(call, timeout=5) as response:
            data = response.read()
            return response.status, json.loads(data) if data else None
    except urllib.error.HTTPError as error:
        return error.code, json.loads(error.read())


def register(base, name, email, username):
    status, body = request(base, "POST", "/api/v1/auth/register", {
        "name": name, "email": email, "username": username, "password": "strong test password",
    })
    assert status == 201, (status, body)
    return body


def start(server, directory, port):
    env = os.environ.copy()
    env.update({"MONEYMATE_DB_PATH": str(directory / "data.sqlite3"),
                "MONEYMATE_UPLOAD_DIR": str(directory / "uploads"),
                "MONEYMATE_JWT_SECRET": SECRET, "MONEYMATE_PORT": str(port)})
    process = subprocess.Popen([server], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    base = f"http://127.0.0.1:{port}"
    for _ in range(100):
        if process.poll() is not None:
            raise AssertionError("server exited")
        try:
            if request(base, "GET", "/health") == (200, {"status": "ok"}): return process, base
        except (urllib.error.URLError, TimeoutError):
            pass
        time.sleep(0.1)
    raise AssertionError("server never became healthy")


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-notifications-integration-") as raw:
        directory = Path(raw)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0)); port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            alice = register(base, "Alice", "alice@example.com", "alice")
            bob = register(base, "Bob", "bob@example.com", "bob")
            # Insert fixtures through SQLite because public notification creation is intentionally absent.
            import sqlite3
            db = sqlite3.connect(directory / "data.sqlite3")
            db.execute("INSERT INTO notifications(user_id,type,message,is_read,created_at) VALUES(?,?,?,?,?)",
                       (alice["user"]["id"], "group_invite", "Join", 0, "2026-11-17T12:00:00Z"))
            notification_id = db.execute("SELECT last_insert_rowid()").fetchone()[0]
            db.commit(); db.close()
            assert request(base, "GET", "/api/v1/notifications")[0] == 401
            status, listed = request(base, "GET", "/api/v1/notifications", token=alice["token"])
            assert status == 200 and len(listed["items"]) == 1, (status, listed)
            status, read = request(base, "PUT", f"/api/v1/notifications/{notification_id}/read",
                                   token=alice["token"])
            assert status == 200 and read["is_read"] is True, (status, read)
            status, error = request(base, "PUT", f"/api/v1/notifications/{notification_id}/read",
                                    token=bob["token"])
            assert status == 404 and error["error"]["code"] == "notification_not_found", (status, error)
        finally:
            process.terminate(); process.wait(timeout=5)


if __name__ == "__main__": run(sys.argv[1])
