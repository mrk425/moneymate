"""End-to-end checks against a temporary, isolated server and SQLite file.

Tests the following functions:
- registration 
- login 
- profile reads and updates
- invalid or expired tokens
- error responses
- whether users and migrations persist after a server restart.
"""

import base64
import hashlib
import hmac
import json
import os
import socket
import sqlite3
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
            return response.status, json.loads(response.read())
    except urllib.error.HTTPError as error:
        return error.code, json.loads(error.read())


def signed_expired_token(user_id):
    def encode(data):
        return base64.urlsafe_b64encode(json.dumps(data, separators=(",", ":")).encode()).rstrip(b"=")

    head = encode({"alg": "HS256", "typ": "JWT"})
    body = encode({"iss": "moneymate", "aud": "moneymate-api", "sub": str(user_id),
                   "iat": 1, "exp": 2})
    message = head + b"." + body
    signature = base64.urlsafe_b64encode(hmac.new(SECRET.encode(), message, hashlib.sha256).digest()).rstrip(b"=")
    return (message + b"." + signature).decode()


def start(server, directory, port):
    environment = os.environ.copy()
    environment.update({"MONEYMATE_DB_PATH": str(directory / "data.sqlite3"),
                        "MONEYMATE_UPLOAD_DIR": str(directory / "uploads"),
                        "MONEYMATE_JWT_SECRET": SECRET,
                        "MONEYMATE_PORT": str(port)})
    process = subprocess.Popen([server], env=environment, stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
    base = f"http://127.0.0.1:{port}"
    for _ in range(100):
        if process.poll() is not None:
            raise AssertionError("server exited during startup")
        try:
            if request(base, "GET", "/health") == (200, {"status": "ok"}):
                return process, base
        except (urllib.error.URLError, TimeoutError):
            pass
        time.sleep(0.1)
    raise AssertionError("server never became healthy")


def expect_error(status, body, wanted_status, code):
    assert status == wanted_status, (status, body)
    assert body["error"]["code"] == code, body
    assert isinstance(body["error"]["message"], str)


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-integration-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            status, missing = request(base, "GET", "/api/v1/profile")
            expect_error(status, missing, 401, "missing_token")
            status, first = request(base, "POST", "/api/v1/auth/register", {
                "name": " Taylor ", "email": "Taylor@Example.com", "password": "strong password 123"})
            assert status == 201, (status, first)
            assert first["user"]["email"] == "taylor@example.com"
            assert first["user"]["name"] == "Taylor"
            assert "password_hash" not in str(first)
            first_token = first["token"]
            status, second = request(base, "POST", "/api/v1/auth/register", {
                "name": "Second", "email": "second@example.com", "password": "another good password"})
            assert status == 201, (status, second)
            status, duplicate = request(base, "POST", "/api/v1/auth/register", {
                "name": "Copy", "email": "TAYLOR@example.com", "password": "strong password 123"})
            expect_error(status, duplicate, 409, "email_in_use")
            status, invalid = request(base, "POST", "/api/v1/auth/register", {
                "name": "Short", "email": "short@example.com", "password": "too short"})
            expect_error(status, invalid, 400, "invalid_password")
            status, wrong = request(base, "POST", "/api/v1/auth/login", {
                "email": "taylor@example.com", "password": "incorrect password"})
            expect_error(status, wrong, 401, "invalid_credentials")
            status, logged_in = request(base, "POST", "/api/v1/auth/login", {
                "email": "TAYLOR@example.com", "password": "strong password 123"})
            assert status == 200 and logged_in["user"]["id"] == first["user"]["id"]
            status, profile = request(base, "GET", "/api/v1/profile", token=first_token)
            assert status == 200 and profile["id"] == first["user"]["id"]
            status, changed = request(base, "PUT", "/api/v1/profile", {
                "name": "Taylor E", "preferences": {"currency": "CAD"}}, first_token)
            assert status == 200 and changed["preferences"] == {"currency": "CAD"}
            status, changed = request(base, "PUT", "/api/v1/profile", {
                "preferences": {"theme": "dark"}}, first_token)
            assert status == 200 and changed["preferences"] == {"theme": "dark"}
            status, other_profile = request(base, "GET", "/api/v1/profile", token=second["token"])
            assert status == 200 and other_profile["id"] != changed["id"]
            assert other_profile["preferences"] == {}
            status, tampered = request(base, "GET", "/api/v1/profile", token=first_token + "a")
            expect_error(status, tampered, 401, "invalid_token")
            status, expired = request(base, "GET", "/api/v1/profile",
                                      token=signed_expired_token(first["user"]["id"]))
            expect_error(status, expired, 401, "invalid_token")
        finally:
            process.terminate()
            process.wait(timeout=5)

        with sqlite3.connect(directory / "data.sqlite3") as connection:
            assert connection.execute("SELECT count(*) FROM users").fetchone()[0] == 2
            assert connection.execute("SELECT count(*) FROM schema_migrations").fetchone()[0] == 1
        process, base = start(server, directory, port)
        try:
            status, logged_in = request(base, "POST", "/api/v1/auth/login", {
                "email": "taylor@example.com", "password": "strong password 123"})
            assert status == 200 and logged_in["user"]["preferences"] == {"theme": "dark"}
        finally:
            process.terminate()
            process.wait(timeout=5)
        with sqlite3.connect(directory / "data.sqlite3") as connection:
            assert connection.execute("SELECT count(*) FROM schema_migrations").fetchone()[0] == 1


if __name__ == "__main__":
    run(sys.argv[1])
