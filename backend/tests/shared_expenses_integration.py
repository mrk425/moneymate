"""End-to-end shared-expenses flow: groups, expenses, balances, settlements, receipts,
access control on every group route, and persistence across a server restart."""

import json
import os
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
import uuid
from pathlib import Path


SECRET = "test-only-secret-0123456789abcdef0123456789abcdef"
PNG = b"\x89PNG\r\n\x1a\n" + b"end-to-end receipt"


def send(base, method, route, body=None, headers=None, token=None):
    """Returns (status, headers, raw bytes) for any response."""
    headers = dict(headers or {})
    if token:
        headers["Authorization"] = f"Bearer {token}"
    call = urllib.request.Request(base + route, body, headers, method=method)
    try:
        with urllib.request.urlopen(call, timeout=10) as response:
            return response.status, response.headers, response.read()
    except urllib.error.HTTPError as error:
        return error.code, error.headers, error.read()


def request(base, method, route, body=None, token=None):
    headers = {}
    payload = None
    if body is not None:
        headers["Content-Type"] = "application/json"
        payload = json.dumps(body).encode()
    status, _, raw = send(base, method, route, payload, headers, token)
    return status, json.loads(raw)


def multipart(filename, content_type, content):
    boundary = uuid.uuid4().hex
    body = (
        f"--{boundary}\r\n"
        f'Content-Disposition: form-data; name="file"; filename="{filename}"\r\n'
        f"Content-Type: {content_type}\r\n\r\n"
    ).encode() + content + f"\r\n--{boundary}--\r\n".encode()
    return body, {"Content-Type": f"multipart/form-data; boundary={boundary}"}


def ok(result, wanted_status=200):
    status, body = result
    assert status == wanted_status, (status, body)
    return body


def expect_error(status, raw, wanted_status, code):
    """Checks the status and that the body is exactly the standard error envelope."""
    assert status == wanted_status, (status, raw)
    body = json.loads(raw)
    assert set(body) == {"error"}, body
    assert set(body["error"]) == {"code", "message"}, body
    assert body["error"]["code"] == code, body
    assert isinstance(body["error"]["message"], str) and body["error"]["message"], body


def register(base, name, username):
    return ok(request(base, "POST", "/api/v1/auth/register", {
        "name": name,
        "email": f"{username}@example.com",
        "username": username,
        "password": "strong test password",
    }), 201)


def expense(title, amount, payer_id, splits):
    return {
        "title": title,
        "amount_cents": amount,
        "paid_by_user_id": payer_id,
        "splits": [{"user_id": user_id, "share_amount_cents": share} for user_id, share in splits],
    }


def net_balances(base, token, group_id):
    body = ok(request(base, "GET", f"/api/v1/groups/{group_id}/balances", token=token))
    result = {item["user_id"]: item["net_cents"] for item in body["items"]}
    assert sum(result.values()) == 0, result
    return result


def free_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def start(server, directory):
    environment = os.environ.copy()
    port = free_port()
    environment.update({
        "MONEYMATE_DB_PATH": str(directory / "data.sqlite3"),
        "MONEYMATE_UPLOAD_DIR": str(directory / "uploads"),
        "MONEYMATE_JWT_SECRET": SECRET,
        "MONEYMATE_PORT": str(port),
    })
    work_dir = directory / "work"
    work_dir.mkdir(exist_ok=True)
    process = subprocess.Popen(
        [server], env=environment, cwd=work_dir,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )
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
    process.terminate()
    raise AssertionError("server never became healthy")


def stop(process):
    process.terminate()
    process.wait(timeout=5)


def group_routes(group_id, expense_id):
    """Every route that touches group data, with a body that would otherwise be valid."""
    receipt_body, receipt_headers = multipart("r.png", "image/png", PNG)
    json_headers = {"Content-Type": "application/json"}
    return [
        ("GET", f"/api/v1/groups/{group_id}", None, {}),
        ("POST", f"/api/v1/groups/{group_id}/members",
         json.dumps({"username": "nobody"}).encode(), json_headers),
        ("GET", f"/api/v1/groups/{group_id}/expenses", None, {}),
        ("POST", f"/api/v1/groups/{group_id}/expenses",
         json.dumps(expense("x", 1, 1, [(1, 1)])).encode(), json_headers),
        ("GET", f"/api/v1/groups/{group_id}/balances", None, {}),
        ("POST", f"/api/v1/groups/{group_id}/settlements",
         json.dumps({"from_user_id": 1, "to_user_id": 2, "amount_cents": 1}).encode(), json_headers),
        ("POST", f"/api/v1/groups/{group_id}/expenses/{expense_id}/receipt",
         receipt_body, receipt_headers),
        ("GET", f"/api/v1/groups/{group_id}/expenses/{expense_id}/receipt", None, {}),
    ]


def check_access_control(base, group_id, expense_id, outsider_token):
    for method, route, body, headers in group_routes(group_id, expense_id):
        status, _, raw = send(base, method, route, body, headers)
        expect_error(status, raw, 401, "missing_token")
        status, _, raw = send(base, method, route, body, headers, "not-a-token")
        expect_error(status, raw, 401, "invalid_token")
        status, _, raw = send(base, method, route, body, headers, outsider_token)
        wanted = "not_group_owner" if route.endswith("/members") else "not_group_member"
        expect_error(status, raw, 403, wanted)


def snapshot(base, token, group_id, receipt_route):
    group = ok(request(base, "GET", f"/api/v1/groups/{group_id}", token=token))
    expenses = ok(request(base, "GET", f"/api/v1/groups/{group_id}/expenses", token=token))
    balances = ok(request(base, "GET", f"/api/v1/groups/{group_id}/balances", token=token))
    status, headers, receipt = send(base, "GET", receipt_route, token=token)
    assert status == 200, status
    return group, expenses, balances, receipt, headers["Content-Type"]


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-shared-expenses-e2e-") as raw_dir:
        directory = Path(raw_dir)
        process, base = start(server, directory)
        try:
            # 1. Register users.
            owner = register(base, "Owner", "owner")
            alice = register(base, "Alice", "alice")
            bob = register(base, "Bob", "bob")
            outsider = register(base, "Outsider", "outsider")
            owner_id, alice_id, bob_id = owner["user"]["id"], alice["user"]["id"], bob["user"]["id"]
            owner_token, alice_token, bob_token = owner["token"], alice["token"], bob["token"]
            outsider_token = outsider["token"]

            # 2. Create a group and add two members (by username and by email).
            group = ok(request(base, "POST", "/api/v1/groups", {"name": "Cabin Trip"}, owner_token), 201)
            group_id = group["id"]
            ok(request(base, "POST", f"/api/v1/groups/{group_id}/members",
                       {"username": "alice"}, owner_token), 201)
            ok(request(base, "POST", f"/api/v1/groups/{group_id}/members",
                       {"email": "bob@example.com"}, owner_token), 201)
            detail = ok(request(base, "GET", f"/api/v1/groups/{group_id}", token=bob_token))
            assert {member["id"] for member in detail["members"]} == {owner_id, alice_id, bob_id}

            # 4. An uneven split: 100 cents as 34/33/33.
            dinner = ok(request(base, "POST", f"/api/v1/groups/{group_id}/expenses",
                                expense("Dinner", 100, owner_id,
                                        [(owner_id, 34), (alice_id, 33), (bob_id, 33)]),
                                owner_token), 201)
            receipt_route = f"/api/v1/groups/{group_id}/expenses/{dinner['id']}/receipt"

            # 3. The outsider cannot read or write anything in the group, and every group
            #    route requires a valid token and returns the standard error envelope.
            check_access_control(base, group_id, dinner["id"], outsider_token)
            outsider_groups = ok(request(base, "GET", "/api/v1/groups", token=outsider_token))
            assert outsider_groups["items"] == [], outsider_groups

            # 5. Balances after the expenses.
            assert net_balances(base, alice_token, group_id) == {
                owner_id: 66, alice_id: -33, bob_id: -33
            }
            ok(request(base, "POST", f"/api/v1/groups/{group_id}/expenses",
                       expense("Groceries", 50, alice_id, [(alice_id, 25), (owner_id, 25)]),
                       alice_token), 201)
            assert net_balances(base, owner_token, group_id) == {
                owner_id: 41, alice_id: -8, bob_id: -33
            }

            # 6. Settlements move balances toward zero.
            ok(request(base, "POST", f"/api/v1/groups/{group_id}/settlements",
                       {"from_user_id": bob_id, "to_user_id": owner_id, "amount_cents": 33},
                       bob_token), 201)
            assert net_balances(base, bob_token, group_id) == {
                owner_id: 8, alice_id: -8, bob_id: 0
            }

            # 7. Upload a receipt as one member, download it as another.
            body, headers = multipart("dinner.png", "image/png", PNG)
            status, _, raw = send(base, "POST", receipt_route, body, headers, bob_token)
            assert status == 201, (status, raw)
            status, _, raw = send(base, "GET", receipt_route, token=alice_token)
            assert status == 200 and raw == PNG, status

            before = snapshot(base, alice_token, group_id, receipt_route)
        finally:
            stop(process)

        # 8. Restart on the same database and upload directory.
        process, base = start(server, directory)
        try:
            after = snapshot(base, alice_token, group_id, receipt_route)
            assert after == before, (before, after)
            assert after[3] == PNG

            # Tokens issued before the restart still work, and so does a fresh login.
            login = ok(request(base, "POST", "/api/v1/auth/login",
                               {"email": "alice@example.com", "password": "strong test password"}))
            assert login["user"]["id"] == alice_id
            check_access_control(base, group_id, dinner["id"], outsider_token)

            # The ledger keeps accepting writes after the restart.
            ok(request(base, "POST", f"/api/v1/groups/{group_id}/settlements",
                       {"from_user_id": alice_id, "to_user_id": owner_id, "amount_cents": 8},
                       login["token"]), 201)
            assert net_balances(base, owner_token, group_id) == {
                owner_id: 0, alice_id: 0, bob_id: 0
            }
        finally:
            stop(process)


if __name__ == "__main__":
    run(sys.argv[1])
