"""End-to-end checks for GET /api/v1/groups/{group_id}/balances/suggested-settlements."""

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
ITEM_FIELDS = {
    "from_user_id", "from_username", "from_name",
    "to_user_id", "to_username", "to_name", "amount_cents",
}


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


def register(base, name, username):
    status, body = request(base, "POST", "/api/v1/auth/register", {
        "name": name,
        "email": f"{username}@example.com",
        "username": username,
        "password": "strong test password",
    })
    assert status == 201, (status, body)
    return body


def create_expense(base, token, group_id, amount, payer_id, splits):
    status, body = request(base, "POST", f"/api/v1/groups/{group_id}/expenses", {
        "title": "Shared cost",
        "amount_cents": amount,
        "paid_by_user_id": payer_id,
        "splits": [
            {"user_id": user_id, "share_amount_cents": share} for user_id, share in splits
        ],
    }, token)
    assert status == 201, (status, body)


def plan(base, token, group_id):
    """The suggested payments as (from, to, amount) tuples, after checking the response shape."""
    status, body = request(
        base, "GET", f"/api/v1/groups/{group_id}/balances/suggested-settlements", token=token
    )
    assert status == 200, (status, body)
    assert set(body) == {"group_id", "items"}, body
    assert body["group_id"] == group_id, body
    for item in body["items"]:
        assert set(item) == ITEM_FIELDS, item
        assert item["amount_cents"] > 0, item
    return body["items"]


def net_balances(base, token, group_id):
    status, body = request(base, "GET", f"/api/v1/groups/{group_id}/balances", token=token)
    assert status == 200, (status, body)
    return {item["user_id"]: item["net_cents"] for item in body["items"]}


def start(server, directory, port):
    environment = os.environ.copy()
    environment.update({
        "MONEYMATE_DB_PATH": str(directory / "data.sqlite3"),
        "MONEYMATE_UPLOAD_DIR": str(directory / "uploads"),
        "MONEYMATE_JWT_SECRET": SECRET,
        "MONEYMATE_PORT": str(port),
    })
    process = subprocess.Popen(
        [server], env=environment, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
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
    raise AssertionError("server never became healthy")


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-suggested-integration-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            users = {name: register(base, name.title(), name)
                     for name in ("alice", "bob", "carol", "outsider")}
            ids = {name: user["user"]["id"] for name, user in users.items()}
            tokens = {name: user["token"] for name, user in users.items()}

            status, group = request(base, "POST", "/api/v1/groups", {"name": "Trip"},
                                    tokens["alice"])
            assert status == 201, (status, group)
            for member in ("bob", "carol"):
                status, body = request(base, "POST", f"/api/v1/groups/{group['id']}/members",
                                       {"username": member}, tokens["alice"])
                assert status == 201, (status, body)
            route = f"/api/v1/groups/{group['id']}/balances/suggested-settlements"

            # Authentication and membership, same as the balances route.
            expect_error(request(base, "GET", route), 401, "missing_token")
            expect_error(request(base, "GET", route, token="not-a-token"), 401, "invalid_token")
            expect_error(request(base, "GET", route, token=tokens["outsider"]),
                         403, "not_group_member")
            expect_error(request(base, "GET",
                                 "/api/v1/groups/999999/balances/suggested-settlements",
                                 token=tokens["alice"]),
                         404, "group_not_found")

            # A new group has nothing to settle.
            assert plan(base, tokens["bob"], group["id"]) == []

            # Alice pays 30.00 split evenly; Bob pays 9.00 split evenly.
            # Balances: Alice +17.00, Bob -4.00, Carol -13.00.
            create_expense(base, tokens["alice"], group["id"], 3000, ids["alice"],
                           [(ids["alice"], 1000), (ids["bob"], 1000), (ids["carol"], 1000)])
            create_expense(base, tokens["bob"], group["id"], 900, ids["bob"],
                           [(ids["alice"], 300), (ids["bob"], 300), (ids["carol"], 300)])
            assert net_balances(base, tokens["alice"], group["id"]) == {
                ids["alice"]: 1700, ids["bob"]: -400, ids["carol"]: -1300,
            }

            items = plan(base, tokens["carol"], group["id"])
            assert items == [
                {"from_user_id": ids["carol"], "from_username": "carol", "from_name": "Carol",
                 "to_user_id": ids["alice"], "to_username": "alice", "to_name": "Alice",
                 "amount_cents": 1300},
                {"from_user_id": ids["bob"], "from_username": "bob", "from_name": "Bob",
                 "to_user_id": ids["alice"], "to_username": "alice", "to_name": "Alice",
                 "amount_cents": 400},
            ], items
            # Every member sees the same plan.
            assert plan(base, tokens["alice"], group["id"]) == items

            # Each suggestion is a valid body for the settlements route: record them all,
            # each one sent by the member who pays.
            id_to_name = {user_id: name for name, user_id in ids.items()}
            for item in items:
                payer = id_to_name[item["from_user_id"]]
                body = {key: item[key] for key in ("from_user_id", "to_user_id", "amount_cents")}
                status, created = request(base, "POST",
                                          f"/api/v1/groups/{group['id']}/settlements",
                                          body, tokens[payer])
                assert status == 201, (status, created)

            # Following the plan settles everyone, and nothing is left to suggest.
            assert set(net_balances(base, tokens["bob"], group["id"]).values()) == {0}
            assert plan(base, tokens["alice"], group["id"]) == []
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
