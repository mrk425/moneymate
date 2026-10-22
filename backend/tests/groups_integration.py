"""End-to-end checks for authenticated group and membership routes."""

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
            return response.status, json.loads(response.read())
    except urllib.error.HTTPError as error:
        return error.code, json.loads(error.read())


def expect_error(result, wanted_status, code):
    status, body = result
    assert status == wanted_status, (status, body)
    assert body["error"]["code"] == code, body


def register(base, name, email, username):
    status, body = request(base, "POST", "/api/v1/auth/register", {
        "name": name,
        "email": email,
        "username": username,
        "password": "strong test password",
    })
    assert status == 201, (status, body)
    return body


def start(server, directory, port):
    environment = os.environ.copy()
    environment.update({
        "MONEYMATE_DB_PATH": str(directory / "data.sqlite3"),
        "MONEYMATE_UPLOAD_DIR": str(directory / "uploads"),
        "MONEYMATE_JWT_SECRET": SECRET,
        "MONEYMATE_PORT": str(port),
    })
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


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-groups-integration-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            owner = register(base, "Zed Owner", "owner@example.com", "owner")
            alpha = register(base, "Alpha", "alpha@example.com", "alpha")
            beta = register(base, "beta", "beta@example.com", "beta")
            outsider = register(base, "Outsider", "outsider@example.com", "outsider")
            owner_token = owner["token"]
            outsider_token = outsider["token"]

            expect_error(request(base, "GET", "/api/v1/groups"), 401, "missing_token")
            expect_error(request(base, "POST", "/api/v1/groups", {"name": "  "}, owner_token),
                         400, "invalid_name")
            expect_error(request(base, "POST", "/api/v1/groups", {"name": "Trip", "extra": True}, owner_token),
                         400, "unknown_field")

            status, first = request(base, "POST", "/api/v1/groups", {"name": " Shared Trip "}, owner_token)
            assert status == 201 and first["name"] == "Shared Trip", (status, first)
            assert first["created_by_user_id"] == owner["user"]["id"]
            status, second = request(base, "POST", "/api/v1/groups", {"name": "Shared Trip"}, owner_token)
            assert status == 201 and second["id"] != first["id"], (status, second)
            status, unrelated = request(base, "POST", "/api/v1/groups", {"name": "Private"}, outsider_token)
            assert status == 201, (status, unrelated)

            status, listing = request(base, "GET", "/api/v1/groups?page=1&page_size=1", token=owner_token)
            assert status == 200, (status, listing)
            assert listing == {"items": [second], "page": 1, "page_size": 1}, listing
            status, listing = request(base, "GET", "/api/v1/groups?page=2&page_size=1", token=owner_token)
            assert status == 200 and [item["id"] for item in listing["items"]] == [first["id"]]
            status, capped = request(base, "GET", "/api/v1/groups?page_size=1000", token=owner_token)
            assert status == 200 and capped["page_size"] == 100
            assert unrelated["id"] not in [item["id"] for item in capped["items"]]
            expect_error(request(base, "GET", "/api/v1/groups?page=0", token=owner_token),
                         400, "invalid_pagination")
            expect_error(request(base, "GET", "/api/v1/groups?page=", token=owner_token),
                         400, "invalid_pagination")

            status, detail = request(base, "GET", f'/api/v1/groups/{first["id"]}', token=owner_token)
            assert status == 200 and [member["username"] for member in detail["members"]] == ["owner"]
            expect_error(request(base, "GET", f'/api/v1/groups/{first["id"]}', token=outsider_token),
                         403, "not_group_member")
            expect_error(request(base, "GET", "/api/v1/groups/999999", token=owner_token),
                         404, "group_not_found")

            expect_error(request(base, "POST", f'/api/v1/groups/{first["id"]}/members',
                                 {"username": "does_not_exist"}, outsider_token),
                         403, "not_group_owner")
            expect_error(request(base, "POST", f'/api/v1/groups/{first["id"]}/members', {}, owner_token),
                         400, "invalid_member_identifier")
            expect_error(request(base, "POST", f'/api/v1/groups/{first["id"]}/members',
                                 {"email": "alpha@example.com", "username": "alpha"}, owner_token),
                         400, "invalid_member_identifier")
            expect_error(request(base, "POST", f'/api/v1/groups/{first["id"]}/members',
                                 {"username": "bad-name"}, owner_token),
                         400, "invalid_username")
            expect_error(request(base, "POST", f'/api/v1/groups/{first["id"]}/members',
                                 {"username": "missing"}, owner_token),
                         404, "user_not_found")

            status, added_beta = request(base, "POST", f'/api/v1/groups/{first["id"]}/members',
                                         {"email": " BETA@EXAMPLE.COM "}, owner_token)
            assert status == 201 and added_beta["username"] == "beta", (status, added_beta)
            status, added_alpha = request(base, "POST", f'/api/v1/groups/{first["id"]}/members',
                                          {"username": "ALPHA"}, owner_token)
            assert status == 201 and added_alpha["email"] == "alpha@example.com", (status, added_alpha)
            assert set(added_alpha) == {"id", "username", "name", "email"}
            expect_error(request(base, "POST", f'/api/v1/groups/{first["id"]}/members',
                                 {"username": "alpha"}, owner_token),
                         409, "member_already_exists")

            status, detail = request(base, "GET", f'/api/v1/groups/{first["id"]}', token=alpha["token"])
            assert status == 200, (status, detail)
            assert [member["username"] for member in detail["members"]] == ["owner", "alpha", "beta"]
            assert "password_hash" not in json.dumps(detail)
            assert "preferences" not in json.dumps(detail)
            status, alpha_groups = request(base, "GET", "/api/v1/groups", token=alpha["token"])
            assert status == 200 and [item["id"] for item in alpha_groups["items"]] == [first["id"]]
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
