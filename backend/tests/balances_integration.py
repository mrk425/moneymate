"""End-to-end checks for authenticated group balance and settlement routes."""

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


def create_group(base, token, name):
    status, body = request(base, "POST", "/api/v1/groups", {"name": name}, token)
    assert status == 201, (status, body)
    return body


def add_member(base, token, group_id, username):
    status, body = request(
        base, "POST", f"/api/v1/groups/{group_id}/members", {"username": username}, token
    )
    assert status == 201, (status, body)
    return body


def create_expense(base, token, group_id, amount, payer_id, splits):
    status, body = request(base, "POST", f"/api/v1/groups/{group_id}/expenses", {
        "title": "Shared cost",
        "amount_cents": amount,
        "paid_by_user_id": payer_id,
        "splits": [
            {"user_id": user_id, "share_amount_cents": share}
            for user_id, share in splits
        ],
    }, token)
    assert status == 201, (status, body)
    return body


def settlement(from_id, to_id, amount):
    return {"from_user_id": from_id, "to_user_id": to_id, "amount_cents": amount}


def net_balances(base, token, group_id):
    status, body = request(base, "GET", f"/api/v1/groups/{group_id}/balances", token=token)
    assert status == 200, (status, body)
    assert set(body) == {"group_id", "items"}, body
    assert body["group_id"] == group_id, body
    result = {}
    for item in body["items"]:
        assert set(item) == {
            "user_id", "username", "name", "paid_cents", "share_cents",
            "settlements_received_cents", "settlements_sent_cents", "net_cents",
        }, item
        assert item["net_cents"] == (
            item["paid_cents"] - item["share_cents"]
            + item["settlements_sent_cents"] - item["settlements_received_cents"]
        ), item
        result[item["user_id"]] = item["net_cents"]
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
    with tempfile.TemporaryDirectory(prefix="moneymate-balances-integration-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            payer = register(base, "Payer", "payer@example.com", "payer")
            alpha = register(base, "Alpha", "alpha@example.com", "alpha")
            beta = register(base, "Beta", "beta@example.com", "beta")
            outsider = register(base, "Outsider", "outsider@example.com", "outsider")
            payer_id = payer["user"]["id"]
            alpha_id = alpha["user"]["id"]
            beta_id = beta["user"]["id"]
            outsider_id = outsider["user"]["id"]
            payer_token = payer["token"]
            alpha_token = alpha["token"]
            beta_token = beta["token"]
            outsider_token = outsider["token"]

            group = create_group(base, payer_token, "Shared Trip")
            add_member(base, payer_token, group["id"], "alpha")
            add_member(base, payer_token, group["id"], "beta")
            private_group = create_group(base, outsider_token, "Private")

            balances_route = f"/api/v1/groups/{group['id']}/balances"
            settle_route = f"/api/v1/groups/{group['id']}/settlements"

            # Authentication and membership.
            expect_error(request(base, "GET", balances_route), 401, "missing_token")
            expect_error(request(base, "POST", settle_route, settlement(alpha_id, payer_id, 1)),
                         401, "missing_token")
            expect_error(request(base, "GET", balances_route, token="not-a-token"),
                         401, "invalid_token")
            expect_error(request(base, "GET", "/api/v1/groups/999999/balances", token=payer_token),
                         404, "group_not_found")
            expect_error(request(base, "GET", balances_route, token=outsider_token),
                         403, "not_group_member")
            expect_error(request(base, "POST", settle_route,
                                 settlement(outsider_id, payer_id, 10), outsider_token),
                         403, "not_group_member")

            # Balances start at zero for every member.
            assert net_balances(base, alpha_token, group["id"]) == {
                payer_id: 0, alpha_id: 0, beta_id: 0
            }

            expense = create_expense(base, payer_token, group["id"], 100, payer_id,
                                     [(payer_id, 34), (alpha_id, 33), (beta_id, 33)])
            create_expense(base, outsider_token, private_group["id"], 500, outsider_id,
                           [(outsider_id, 500)])
            assert net_balances(base, payer_token, group["id"]) == {
                payer_id: 66, alpha_id: -33, beta_id: -33
            }

            status, before = request(base, "GET", f"/api/v1/groups/{group['id']}/expenses",
                                     token=payer_token)
            assert status == 200 and before["items"] == [expense], (status, before)

            # Settlement validation.
            expect_error(request(base, "POST", settle_route, raw_body=b"not json",
                                 token=alpha_token), 400, "invalid_json")
            invalid = settlement(alpha_id, payer_id, 10)
            invalid["note"] = "extra"
            expect_error(request(base, "POST", settle_route, invalid, alpha_token),
                         400, "unknown_field")
            for amount in (0, -5, 1.5, "10"):
                expect_error(request(base, "POST", settle_route,
                                     settlement(alpha_id, payer_id, amount), alpha_token),
                             400, "invalid_money")
            expect_error(request(base, "POST", settle_route,
                                 settlement(alpha_id, alpha_id, 10), alpha_token),
                         422, "self_settlement")
            expect_error(request(base, "POST", settle_route,
                                 settlement(outsider_id, payer_id, 10), alpha_token),
                         422, "from_user_not_group_member")
            expect_error(request(base, "POST", settle_route,
                                 settlement(alpha_id, outsider_id, 10), alpha_token),
                         422, "to_user_not_group_member")
            expect_error(request(base, "POST", settle_route,
                                 settlement(beta_id, payer_id, 10), alpha_token),
                         422, "sender_mismatch")

            # A valid settlement moves balances toward zero.
            status, created = request(base, "POST", settle_route,
                                      settlement(alpha_id, payer_id, 33), alpha_token)
            assert status == 201, (status, created)
            assert set(created) == {
                "id", "group_id", "from_user_id", "to_user_id", "amount_cents", "created_at",
            }, created
            assert created["group_id"] == group["id"]
            assert created["from_user_id"] == alpha_id and created["to_user_id"] == payer_id
            assert created["amount_cents"] == 33
            assert net_balances(base, beta_token, group["id"]) == {
                payer_id: 33, alpha_id: 0, beta_id: -33
            }
            status, personal = request(base, "GET", "/api/v1/personal-expenses", token=alpha_token)
            assert status == 200 and len(personal["items"]) == 1, (status, personal)
            settlement_expense = personal["items"][0]
            assert settlement_expense["source_type"] == "group_settlement", settlement_expense
            assert settlement_expense["title"] == "Settlement: Shared Trip", settlement_expense
            assert settlement_expense["category"] == "other" and settlement_expense["budget_id"] is None
            assert settlement_expense["amount_cents"] == 33, settlement_expense
            status, payer_personal = request(base, "GET", "/api/v1/personal-expenses", token=payer_token)
            assert status == 200 and payer_personal["items"] == [], payer_personal
            immutable_body = {
                "title": "Changed", "category": "other", "amount_cents": 1,
                "date": settlement_expense["date"],
            }
            expect_error(request(base, "PUT",
                                 f"/api/v1/personal-expenses/{settlement_expense['id']}",
                                 immutable_body, alpha_token),
                         422, "settlement_expense_immutable")
            expect_error(request(base, "DELETE",
                                 f"/api/v1/personal-expenses/{settlement_expense['id']}",
                                 token=alpha_token),
                         422, "settlement_expense_immutable")

            status, created = request(base, "POST", settle_route,
                                      settlement(beta_id, payer_id, 33), beta_token)
            assert status == 201, (status, created)
            assert net_balances(base, payer_token, group["id"]) == {
                payer_id: 0, alpha_id: 0, beta_id: 0
            }

            # Settlements never rewrite historical expenses or splits.
            status, after = request(base, "GET", f"/api/v1/groups/{group['id']}/expenses",
                                    token=payer_token)
            assert status == 200 and after == before, (before, after)

            # Settlements are immutable: there are no edit or delete routes.
            for method in ("PUT", "PATCH", "DELETE"):
                call = urllib.request.Request(
                    f"{base}{settle_route}/{created['id']}",
                    json.dumps(settlement(beta_id, payer_id, 1)).encode(),
                    {"Content-Type": "application/json", "Authorization": f"Bearer {beta_token}"},
                    method=method,
                )
                try:
                    with urllib.request.urlopen(call, timeout=5) as response:
                        status = response.status
                except urllib.error.HTTPError as error:
                    status = error.code
                assert status in (404, 405), (method, status)

            # The private group is unaffected by this group's settlements.
            assert net_balances(base, outsider_token, private_group["id"]) == {outsider_id: 0}
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
