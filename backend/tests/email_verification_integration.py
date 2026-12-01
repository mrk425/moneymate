"""Registration email checks against a local stand-in for the ZeroBounce API.

Tests the following:
- which ZeroBounce answers refuse a registration
- registration still works when ZeroBounce fails or times out
- the address is sent encoded, and only when the rest of the request is acceptable
- login never calls ZeroBounce
- other requests are served while a check is in progress
"""

import json
import os
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit
import socket

from integration import expect_error, request, start

ANSWERS = {
    "valid": (200, {"status": "valid", "sub_status": ""}),
    "catchall": (200, {"status": "catch-all", "sub_status": ""}),
    "role": (200, {"status": "do_not_mail", "sub_status": "role_based"}),
    "abuse": (200, {"status": "abuse", "sub_status": ""}),
    "unknown": (200, {"status": "unknown", "sub_status": "timeout_exceeded"}),
    "nocredits": (200, {"error": "Invalid API key or your account ran out of credits"}),
    "http500": (500, {}),
    "plus+tag&x=1": (200, {"status": "valid", "sub_status": ""}),
    "invalid": (200, {"status": "invalid", "sub_status": "mailbox_not_found"}),
    "spamtrap": (200, {"status": "spamtrap", "sub_status": ""}),
    "disposable": (200, {"status": "do_not_mail", "sub_status": "disposable"}),
}
REFUSED = {"invalid", "spamtrap", "disposable"}
PASSWORD = "strong password 123"
calls = []


class ZeroBounce(BaseHTTPRequestHandler):
    def do_GET(self):
        parts = urlsplit(self.path)
        query = parse_qs(parts.query, keep_blank_values=True)
        calls.append((parts.path, query))
        name = query["email"][0].split("@")[0]
        if name in ("slow", "hang"):
            time.sleep(2 if name == "slow" else 13)
        status, body = ANSWERS.get(name, ANSWERS["valid"])
        payload = json.dumps(body).encode()
        try:
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)
        except OSError:
            pass  # The backend already gave up on this one.

    def log_message(self, *_):
        pass


def register(base, name, timeout=5, **extra):
    return request(base, "POST", "/api/v1/auth/register", {
        "name": "Test", "email": f"{name}@example.com", "password": PASSWORD, **extra}, timeout=timeout)


def run(server):
    stub = ThreadingHTTPServer(("127.0.0.1", 0), ZeroBounce)
    stub.daemon_threads = True
    threading.Thread(target=stub.serve_forever, daemon=True).start()
    os.environ["MONEYMATE_ZEROBOUNCE_API_KEY"] = "test-key"
    os.environ["MONEYMATE_ZEROBOUNCE_URL"] = f"http://127.0.0.1:{stub.server_port}"
    with tempfile.TemporaryDirectory(prefix="moneymate-email-") as raw_dir:
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, Path(raw_dir), port)
        try:
            for name in ANSWERS:
                status, body = register(base, name)
                if name in REFUSED:
                    expect_error(status, body, 400, "undeliverable_email")
                else:
                    assert status == 201, (name, status, body)
                path, query = calls[-1]
                assert path == "/v2/validate"
                assert query["email"] == [f"{name}@example.com"], query
                assert query["api_key"] == ["test-key"]
            assert len(calls) == len(ANSWERS)

            # Nothing below may spend a ZeroBounce credit.
            expect_error(*register(base, "valid"), 409, "email_in_use")
            expect_error(*register(base, "fresh", password="short"), 400, "invalid_password")
            status, _ = request(base, "POST", "/api/v1/auth/login", {
                "email": "valid@example.com", "password": PASSWORD})
            assert status == 200
            expect_error(*request(base, "POST", "/api/v1/auth/login", {
                "email": "invalid@example.com", "password": PASSWORD}), 401, "invalid_credentials")
            assert len(calls) == len(ANSWERS)

            # More slow checks than the server has threads; health must still answer at once.
            results = []
            names = ["slow"] * 6
            threads = [threading.Thread(target=lambda n=n: results.append(register(base, n)[0])) for n in names]
            for thread in threads:
                thread.start()
            time.sleep(0.5)
            for _ in range(10):
                began = time.monotonic()
                assert request(base, "GET", "/health")[0] == 200
                assert time.monotonic() - began < 1
            for thread in threads:
                thread.join()
            # All six used one address: the unique constraint lets exactly one through.
            assert sorted(results) == [201] + [409] * 5, results

            began = time.monotonic()
            status, body = register(base, "hang", timeout=20)
            assert status == 201, (status, body)
            assert 9 < time.monotonic() - began < 12.5

            stub.shutdown()
            stub.server_close()
            status, body = register(base, "offline", timeout=20)
            assert status == 201, (status, body)
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
