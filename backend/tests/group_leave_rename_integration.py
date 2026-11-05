"""End-to-end checks for renaming a group (PATCH) and leaving a group (DELETE members/me)."""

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


def request(base, method, route, body=None, token=None, raw_body=None):
    headers = {}
    payload = raw_body
    if body is not None:
        headers["Content-Type"] = "application/json"
        payload = json.dumps(body).encode()
    elif raw_body is not None:
        headers["Content-Type"] = "application/json"
    if token:
        headers["Authorization"] = f"Bearer {token}"
    call = urllib.request.Request(base + route, payload, headers, method=method)
    try:
        with urllib.request.urlopen(call, timeout=5) as response:
            return response.status, json.loads(response.read())
    except urllib.error.HTTPError as error:
        return error.code, json.loads(error.read())


def ok(result, wanted_status=200):
    status, body = result
    assert status == wanted_status, (status, body)
    return body


def expect_error(result, wanted_status, code):
    status, body = result
    assert status == wanted_status, (status, body)
    assert body["error"]["code"] == code, body


def register(base, username):
    return ok(request(base, "POST", "/api/v1/auth/register", {
        "name": username.title(),
        "email": f"{username}@example.com",
        "username": username,
        "password": "strong test password",
    }), 201)


def member_ids(base, token, group_id):
    group = ok(request(base, "GET", f"/api/v1/groups/{group_id}", token=token))
    return [member["id"] for member in group["members"]]


def net_balances(base, token, group_id):
    body = ok(request(base, "GET", f"/api/v1/groups/{group_id}/balances", token=token))
    result = {item["user_id"]: item["net_cents"] for item in body["items"]}
    assert sum(result.values()) == 0, result
    return result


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
    with tempfile.TemporaryDirectory(prefix="moneymate-group-leave-rename-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            users = {name: register(base, name) for name in ("owner", "bob", "carol", "outsider")}
            ids = {name: user["user"]["id"] for name, user in users.items()}
            tokens = {name: user["token"] for name, user in users.items()}

            group = ok(request(base, "POST", "/api/v1/groups", {"name": "Cabin Trip"},
                               tokens["owner"]), 201)
            group_id = group["id"]
            for member in ("bob", "carol"):
                ok(request(base, "POST", f"/api/v1/groups/{group_id}/members",
                           {"username": member}, tokens["owner"]), 201)
            group_route = f"/api/v1/groups/{group_id}"
            leave_route = f"/api/v1/groups/{group_id}/members/me"

            # ---- Rename ----
            expect_error(request(base, "PATCH", group_route, {"name": "X"}), 401, "missing_token")
            expect_error(request(base, "PATCH", group_route, {"name": "X"}, "not-a-token"),
                         401, "invalid_token")
            expect_error(request(base, "PATCH", group_route, {"name": "X"}, tokens["outsider"]),
                         403, "not_group_member")
            expect_error(request(base, "PATCH", "/api/v1/groups/999999", {"name": "X"},
                                 tokens["owner"]), 404, "group_not_found")
            expect_error(request(base, "PATCH", group_route, raw_body=b"not json",
                                 token=tokens["bob"]), 400, "invalid_json")
            expect_error(request(base, "PATCH", group_route, {"name": "   "}, tokens["bob"]),
                         400, "invalid_name")
            expect_error(request(base, "PATCH", group_route, {}, tokens["bob"]),
                         400, "invalid_request")
            expect_error(request(base, "PATCH", group_route, {"name": "X", "owner": 1},
                                 tokens["bob"]), 400, "unknown_field")

            # A member who is not the owner can rename; the response is the updated group.
            renamed = ok(request(base, "PATCH", group_route, {"name": "  Ski Trip  "}, tokens["bob"]))
            assert renamed == {**group, "name": "Ski Trip"}, renamed
            listed = ok(request(base, "GET", "/api/v1/groups", token=tokens["carol"]))
            assert [g["name"] for g in listed["items"]] == ["Ski Trip"], listed

            # ---- Leave ----
            expect_error(request(base, "DELETE", leave_route), 401, "missing_token")
            expect_error(request(base, "DELETE", leave_route, token=tokens["outsider"]),
                         403, "not_group_member")
            expect_error(request(base, "DELETE", "/api/v1/groups/999999/members/me",
                                 token=tokens["bob"]), 404, "group_not_found")

            # Owner pays 3.00 split three ways: owner +2.00, Bob -1.00, Carol -1.00.
            ok(request(base, "POST", f"{group_route}/expenses", {
                "title": "Groceries",
                "amount_cents": 300,
                "paid_by_user_id": ids["owner"],
                "splits": [{"user_id": ids[name], "share_amount_cents": 100}
                           for name in ("owner", "bob", "carol")],
            }, tokens["owner"]), 201)

            # Nobody with a non-zero balance can leave.
            for name in ("bob", "owner"):
                expect_error(request(base, "DELETE", leave_route, token=tokens[name]),
                             409, "balance_not_settled")

            # Bob settles up and leaves; the owner does not change.
            ok(request(base, "POST", f"{group_route}/settlements", {
                "from_user_id": ids["bob"], "to_user_id": ids["owner"], "amount_cents": 100,
            }, tokens["bob"]), 201)
            left = ok(request(base, "DELETE", leave_route, token=tokens["bob"]))
            assert left == {"group_id": group_id, "user_id": ids["bob"],
                            "new_owner_user_id": None}, left
            assert member_ids(base, tokens["owner"], group_id) == [ids["owner"], ids["carol"]]
            assert net_balances(base, tokens["carol"], group_id) == {
                ids["owner"]: 100, ids["carol"]: -100,
            }

            # Bob no longer sees or can open the group.
            assert ok(request(base, "GET", "/api/v1/groups", token=tokens["bob"]))["items"] == []
            expect_error(request(base, "GET", group_route, token=tokens["bob"]),
                         403, "not_group_member")
            expect_error(request(base, "DELETE", leave_route, token=tokens["bob"]),
                         403, "not_group_member")

            # The old expense includes Bob, so it can no longer be edited.
            expenses = ok(request(base, "GET", f"{group_route}/expenses", token=tokens["owner"]))
            expense_id = expenses["items"][0]["id"]
            expect_error(request(base, "PUT", f"{group_route}/expenses/{expense_id}", {
                "title": "Groceries",
                "amount_cents": 300,
                "paid_by_user_id": ids["owner"],
                "splits": [{"user_id": ids["owner"], "share_amount_cents": 200},
                           {"user_id": ids["carol"], "share_amount_cents": 100}],
            }, tokens["owner"]), 409, "expense_has_former_member")

            # Carol settles; the owner leaves and Carol, the earliest-joined member, takes over.
            ok(request(base, "POST", f"{group_route}/settlements", {
                "from_user_id": ids["carol"], "to_user_id": ids["owner"], "amount_cents": 100,
            }, tokens["carol"]), 201)
            left = ok(request(base, "DELETE", leave_route, token=tokens["owner"]))
            assert left["new_owner_user_id"] == ids["carol"], left
            group_now = ok(request(base, "GET", group_route, token=tokens["carol"]))
            assert group_now["created_by_user_id"] == ids["carol"], group_now
            assert [m["id"] for m in group_now["members"]] == [ids["carol"]], group_now

            # Carol can now add members, and the old owner has no access.
            ok(request(base, "POST", f"{group_route}/members", {"username": "bob"},
                       tokens["carol"]), 201)
            expect_error(request(base, "PATCH", group_route, {"name": "Mine"}, tokens["owner"]),
                         403, "not_group_member")

            # Bob leaves again (balance is still zero), so Carol is the last member and can't leave.
            ok(request(base, "DELETE", leave_route, token=tokens["bob"]))
            expect_error(request(base, "DELETE", leave_route, token=tokens["carol"]),
                         409, "last_member_cannot_leave")
            assert member_ids(base, tokens["carol"], group_id) == [ids["carol"]]
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
