"""End-to-end checks for authenticated group expense routes."""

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


def expense(title, amount, payer_id, splits, description=None):
    body = {
        "title": title,
        "amount_cents": amount,
        "paid_by_user_id": payer_id,
        "splits": [
            {"user_id": user_id, "share_amount_cents": share}
            for user_id, share in splits
        ],
    }
    if description is not None:
        body["description"] = description
    return body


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
    with tempfile.TemporaryDirectory(prefix="moneymate-expenses-integration-") as raw_dir:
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
            outsider_token = outsider["token"]

            group = create_group(base, payer_token, "Shared Trip")
            add_member(base, payer_token, group["id"], "alpha")
            add_member(base, payer_token, group["id"], "beta")
            private_group = create_group(base, outsider_token, "Private")

            route = f"/api/v1/groups/{group['id']}/expenses"
            expect_error(request(base, "GET", route), 401, "missing_token")
            expect_error(request(base, "GET", route, token="not-a-token"), 401, "invalid_token")
            expect_error(request(base, "GET", "/api/v1/groups/999999/expenses", token=payer_token),
                         404, "group_not_found")
            expect_error(request(base, "GET", route, token=outsider_token), 403, "not_group_member")
            expect_error(request(base, "POST", route,
                                 expense("Blocked", 100, outsider_id, [(outsider_id, 100)]),
                                 outsider_token), 403, "not_group_member")

            expect_error(request(base, "POST", route, raw_body=b"not json", token=payer_token),
                         400, "invalid_json")
            invalid = expense("Dinner", 100, payer_id, [(payer_id, 100)])
            invalid["extra"] = True
            expect_error(request(base, "POST", route, invalid, payer_token), 400, "unknown_field")
            expect_error(request(base, "POST", route, {}, payer_token), 400, "invalid_title")
            expect_error(request(base, "POST", route,
                                 expense("Dinner", 1.5, payer_id, [(payer_id, 1)]), payer_token),
                         400, "invalid_money")
            expect_error(request(base, "POST", route,
                                 expense("Dinner", 100, payer_id, []), payer_token),
                         400, "invalid_splits")
            expect_error(request(base, "POST", route,
                                 expense("Dinner", 100, payer_id,
                                         [(alpha_id, 50), (alpha_id, 50)]), payer_token),
                         422, "duplicate_split_participant")
            expect_error(request(base, "POST", route,
                                 expense("Dinner", 100, payer_id, [(alpha_id, 99)]), payer_token),
                         422, "split_total_mismatch")
            expect_error(request(base, "POST", route,
                                 expense("Dinner", 100, outsider_id, [(alpha_id, 100)]), payer_token),
                         422, "payer_not_group_member")
            expect_error(request(base, "POST", route,
                                 expense("Dinner", 100, payer_id, [(outsider_id, 100)]), payer_token),
                         422, "participant_not_group_member")

            uneven_body = expense(
                " Dinner ", 100, payer_id,
                [(beta_id, 33), (payer_id, 34), (alpha_id, 33)],
                " cabin meal ",
            )
            status, uneven = request(base, "POST", route, uneven_body, payer_token)
            assert status == 201, (status, uneven)
            assert set(uneven) == {
                "id", "group_id", "title", "description", "amount_cents",
                "paid_by_user_id", "created_at", "splits", "category",
            }, uneven
            assert uneven["group_id"] == group["id"]
            assert uneven["title"] == "Dinner" and uneven["description"] == "cabin meal"
            assert uneven["category"] == "other"
            assert "receipt_path" not in uneven
            assert [item["user_id"] for item in uneven["splits"]] == sorted(
                [payer_id, alpha_id, beta_id]
            )

            # The payer may legitimately have no personal share.
            status, equal = request(
                base, "POST", route,
                expense("Tickets", 200, payer_id, [(beta_id, 100), (alpha_id, 100)]),
                payer_token,
            )
            assert status == 201 and equal["description"] == "", (status, equal)

            private_route = f"/api/v1/groups/{private_group['id']}/expenses"
            status, private_expense = request(
                base, "POST", private_route,
                expense("Secret", 50, outsider_id, [(outsider_id, 50)]), outsider_token,
            )
            assert status == 201, (status, private_expense)

            status, first_page = request(base, "GET", route + "?page=1&page_size=1", token=payer_token)
            assert status == 200, (status, first_page)
            assert first_page == {"items": [equal], "page": 1, "page_size": 1}, first_page
            status, second_page = request(base, "GET", route + "?page=2&page_size=1", token=payer_token)
            assert status == 200 and second_page["items"] == [uneven], second_page
            status, empty_page = request(base, "GET", route + "?page=3&page_size=1", token=payer_token)
            assert status == 200 and empty_page == {
                "items": [], "page": 3, "page_size": 1
            }, (status, empty_page)
            status, capped = request(base, "GET", route + "?page_size=1000", token=payer_token)
            assert status == 200 and capped["page_size"] == 100, capped
            assert private_expense["id"] not in [item["id"] for item in capped["items"]]
            expect_error(request(base, "GET", route + "?page=0", token=payer_token),
                         400, "invalid_pagination")

            # Editing: only the payer may replace an expense, and balances follow the new values.
            edit_route = f"{route}/{uneven['id']}"
            fixed_body = expense(
                "Dinner (fixed)", 160, payer_id,
                [(alpha_id, 60), (payer_id, 40), (beta_id, 60)], "corrected total",
            )
            expect_error(request(base, "PUT", edit_route, fixed_body), 401, "missing_token")
            expect_error(request(base, "PUT", edit_route, fixed_body, outsider_token),
                         403, "not_group_member")
            expect_error(request(base, "PUT", edit_route,
                                 expense("Mine", 160, alpha_id, [(alpha_id, 160)]), alpha["token"]),
                         403, "not_expense_payer")
            expect_error(request(base, "PUT", f"{route}/999999", fixed_body, payer_token),
                         404, "expense_not_found")
            expect_error(request(base, "PUT", f"{route}/{private_expense['id']}", fixed_body,
                                 payer_token), 404, "expense_not_found")
            expect_error(request(base, "PUT", edit_route, raw_body=b"not json", token=payer_token),
                         400, "invalid_json")
            expect_error(request(base, "PUT", edit_route,
                                 expense("Dinner", 160, payer_id, [(alpha_id, 100)]), payer_token),
                         422, "split_total_mismatch")

            status, fixed = request(base, "PUT", edit_route, fixed_body, payer_token)
            assert status == 200, (status, fixed)
            assert fixed["id"] == uneven["id"] and fixed["created_at"] == uneven["created_at"], fixed
            assert fixed["title"] == "Dinner (fixed)" and fixed["amount_cents"] == 160, fixed
            assert fixed["description"] == "corrected total", fixed
            assert [(s["user_id"], s["share_amount_cents"]) for s in fixed["splits"]] == sorted(
                [(payer_id, 40), (alpha_id, 60), (beta_id, 60)]
            ), fixed
            status, listed = request(base, "GET", route, token=payer_token)
            assert status == 200 and fixed in listed["items"], listed

            status, balances = request(base, "GET", f"/api/v1/groups/{group['id']}/balances",
                                       token=payer_token)
            assert status == 200, (status, balances)
            net = {item["user_id"]: item["net_cents"] for item in balances["items"]}
            # Payer paid 160 + 200 and owes 40; alpha and beta each owe 60 + 100.
            assert net == {payer_id: 320, alpha_id: -160, beta_id: -160}, net

            # Isolate delegated payments so the original pagination and balance checks stay exact.
            delegated_group = create_group(base, payer_token, "Recorded by Alpha")
            delegated_id = delegated_group["id"]
            for username in ("alpha", "beta", "outsider"):
                add_member(base, payer_token, delegated_id, username)
            status, left = request(base, "DELETE", f"/api/v1/groups/{delegated_id}/members/me",
                                   token=outsider_token)
            assert status == 200, (status, left)
            delegated_route = f"/api/v1/groups/{delegated_id}/expenses"
            delegated_body = expense("Beta paid dinner", 101, beta_id,
                                     [(payer_id, 34), (alpha_id, 34), (beta_id, 33)])
            status, recorded = request(base, "POST", delegated_route, delegated_body, alpha["token"])
            assert status == 201 and recorded["paid_by_user_id"] == beta_id, (status, recorded)
            status, covered = request(base, "POST", delegated_route,
                                      expense("Beta covered tickets", 60, beta_id, [(payer_id, 60)]),
                                      alpha["token"])
            assert status == 201, (status, covered)
            status, listed = request(base, "GET", delegated_route, token=beta["token"])
            assert status == 200 and listed["items"] == [covered, recorded], (status, listed)
            status, balances = request(base, "GET", f"/api/v1/groups/{delegated_id}/balances",
                                       token=alpha["token"])
            assert status == 200, (status, balances)
            assert {b["user_id"]: b["net_cents"] for b in balances["items"]} == {
                payer_id: -94, alpha_id: -34, beta_id: 128,
            }, balances
            status, plan = request(base, "GET",
                                   f"/api/v1/groups/{delegated_id}/balances/suggested-settlements",
                                   token=alpha["token"])
            assert status == 200, (status, plan)
            assert [(p["from_user_id"], p["to_user_id"], p["amount_cents"])
                    for p in plan["items"]] == [(payer_id, beta_id, 94), (alpha_id, beta_id, 34)], plan
            for account, share in ((payer, 34), (alpha, 34), (beta, 33)):
                status, personal = request(base, "GET", "/api/v1/personal-expenses", token=account["token"])
                assert status == 200, (status, personal)
                own_share = [p for p in personal["items"] if p["title"] == "Beta paid dinner"]
                assert len(own_share) == 1 and own_share[0]["amount_cents"] == share, own_share
                assert own_share[0]["source_type"] == "group_share", own_share
            edit_delegated = f"{delegated_route}/{recorded['id']}"
            for token in (payer_token, alpha["token"]):
                expect_error(request(base, "PUT", edit_delegated, delegated_body, token),
                             403, "not_expense_payer")
            expect_error(request(base, "PUT", edit_delegated,
                                 {**delegated_body, "paid_by_user_id": alpha_id}, beta["token"]),
                         422, "payer_mismatch")
            corrected_body = {**delegated_body, "title": "Corrected by Beta"}
            status, corrected = request(base, "PUT", edit_delegated, corrected_body, beta["token"])
            assert status == 200 and corrected["title"] == "Corrected by Beta", (status, corrected)
            assert corrected["paid_by_user_id"] == beta_id, corrected
            expect_error(request(base, "POST", delegated_route, delegated_body, outsider_token),
                         403, "not_group_member")
            expect_error(request(base, "POST", delegated_route,
                                 {**delegated_body, "paid_by_user_id": outsider_id}, alpha["token"]),
                         422, "payer_not_group_member")
            expect_error(request(base, "POST", delegated_route,
                                 expense("Invalid participant", 100, beta_id, [(outsider_id, 100)]),
                                 alpha["token"]), 422, "participant_not_group_member")
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
