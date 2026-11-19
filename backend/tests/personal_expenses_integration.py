"""End-to-end checks for authenticated personal expense routes, including a server restart."""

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
ROUTE = "/api/v1/personal-expenses"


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
            data = response.read()
            return response.status, json.loads(data) if data else None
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


def expense(title, category, amount, date):
    return {"title": title, "category": category, "amount_cents": amount, "date": date}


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


def stop(process):
    process.terminate()
    process.wait(timeout=5)


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-personal-integration-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            alice = register(base, "Alice", "alice@example.com", "alice")["token"]
            bob = register(base, "Bob", "bob@example.com", "bob")["token"]
            lunch_body = expense("Lunch", "dining", 1200, "2026-11-05")

            # Every route needs a valid login.
            expect_error(request(base, "GET", ROUTE), 401, "missing_token")
            expect_error(request(base, "POST", ROUTE, lunch_body), 401, "missing_token")
            expect_error(request(base, "PUT", f"{ROUTE}/1", lunch_body), 401, "missing_token")
            expect_error(request(base, "DELETE", f"{ROUTE}/1"), 401, "missing_token")
            expect_error(request(base, "GET", ROUTE, token="not-a-token"), 401, "invalid_token")

            # Bad input is rejected with a specific error.
            expect_error(request(base, "POST", ROUTE, raw_body=b"not json", token=alice),
                         400, "invalid_json")
            expect_error(request(base, "POST", ROUTE, expense("", "dining", 1200, "2026-11-05"), alice),
                         400, "invalid_title")
            expect_error(request(base, "POST", ROUTE, expense("Lunch", "snacks", 1200, "2026-11-05"), alice),
                         400, "invalid_category")
            expect_error(request(base, "POST", ROUTE, expense("Lunch", "dining", 0, "2026-11-05"), alice),
                         400, "invalid_money")
            expect_error(request(base, "POST", ROUTE, expense("Lunch", "dining", 1200, "2026-02-30"), alice),
                         400, "invalid_date")
            with_extra = dict(lunch_body, unexpected=1)
            expect_error(request(base, "POST", ROUTE, with_extra, alice), 400, "unknown_field")

            # Add.
            status, lunch = request(base, "POST", ROUTE, lunch_body, alice)
            assert status == 201, (status, lunch)
            assert set(lunch) == {"id", "type", "title", "category", "amount_cents", "date",
                                  "created_at", "budget_id", "source_type"}, lunch
            assert lunch["budget_id"] is None and lunch["source_type"] == "personal", lunch
            assert lunch["type"] == "expense", lunch
            assert (lunch["title"], lunch["category"], lunch["amount_cents"], lunch["date"]) == \
                ("Lunch", "dining", 1200, "2026-11-05"), lunch
            status, rent = request(base, "POST", ROUTE, expense("Rent", "housing", 90000, "2026-11-01"), alice)
            assert status == 201, (status, rent)
            status, bob_coffee = request(base, "POST", ROUTE,
                                         expense("Coffee", "dining", 450, "2026-11-05"), bob)
            assert status == 201, (status, bob_coffee)

            status, budget = request(base, "POST", "/api/v1/budgets", {
                "name": "Monthly", "categories": [
                    {"category": "dining", "planned_amount_cents": 20000},
                    {"category": "other", "planned_amount_cents": 5000},
                ],
            }, alice)
            assert status == 201, (status, budget)
            status, lunch = request(base, "PUT", f"{ROUTE}/{lunch['id']}/budget", {
                "category": "dining", "budget_id": budget["id"],
            }, alice)
            assert status == 200 and lunch["budget_id"] == budget["id"], (status, lunch)
            expect_error(request(base, "PUT", f"{ROUTE}/{bob_coffee['id']}/budget", {
                "category": "dining", "budget_id": budget["id"],
            }, bob), 404, "budget_not_found")

            # List: newest first, only your own, paginated.
            status, listed = request(base, "GET", ROUTE, token=alice)
            assert status == 200, (status, listed)
            assert listed == {"items": [lunch, rent], "page": 1, "page_size": 50}, listed
            status, bob_listed = request(base, "GET", ROUTE, token=bob)
            assert status == 200 and bob_listed["items"] == [bob_coffee], bob_listed
            status, page_two = request(base, "GET", ROUTE + "?page=2&page_size=1", token=alice)
            assert status == 200 and page_two["items"] == [rent], page_two
            status, filtered = request(
                base, "GET", f"{ROUTE}?budget_id={budget['id']}&month=2026-11&category=dining",
                token=alice)
            assert status == 200 and filtered["items"] == [lunch], filtered
            expect_error(request(base, "GET", ROUTE + "?page=0", token=alice), 400, "invalid_pagination")

            # Edit: only the owner; anyone else gets "not found".
            fixed_body = expense("Team lunch", "dining", 2500, "2026-11-04")
            expect_error(request(base, "PUT", f"{ROUTE}/{lunch['id']}", fixed_body, bob),
                         404, "expense_not_found")
            expect_error(request(base, "PUT", f"{ROUTE}/999999", fixed_body, alice),
                         404, "expense_not_found")
            expect_error(request(base, "PUT", f"{ROUTE}/{lunch['id']}",
                                 expense("Team lunch", "dining", -5, "2026-11-04"), alice),
                         400, "invalid_money")
            status, fixed = request(base, "PUT", f"{ROUTE}/{lunch['id']}", fixed_body, alice)
            assert status == 200, (status, fixed)
            assert fixed["id"] == lunch["id"] and fixed["created_at"] == lunch["created_at"], fixed
            assert (fixed["title"], fixed["amount_cents"], fixed["date"]) == ("Team lunch", 2500, "2026-11-04")

            # Delete: only the owner; it is gone afterwards.
            expect_error(request(base, "DELETE", f"{ROUTE}/{rent['id']}", token=bob),
                         404, "expense_not_found")
            status, body = request(base, "DELETE", f"{ROUTE}/{rent['id']}", token=alice)
            assert status == 204 and body is None, (status, body)
            expect_error(request(base, "DELETE", f"{ROUTE}/{rent['id']}", token=alice),
                         404, "expense_not_found")

            # Income uses the same routes with "type": "income" and its own categories.
            carol = register(base, "Carol", "carol@example.com", "carol")["token"]
            pay_body = dict(expense("Part-time job", "income", 50000, "2026-11-01"), type="income")
            expect_error(request(base, "POST", ROUTE, dict(pay_body, type="gift"), carol), 400, "invalid_type")
            expect_error(request(base, "POST", ROUTE, dict(pay_body, category="dining"), carol),
                         400, "invalid_category")
            expect_error(request(base, "POST", ROUTE, dict(pay_body, type="expense"), carol),
                         400, "invalid_category")
            status, pay = request(base, "POST", ROUTE, pay_body, carol)
            assert status == 201 and pay["type"] == "income" and pay["category"] == "income", (status, pay)
            status, carol_listed = request(base, "GET", ROUTE, token=carol)
            assert status == 200 and carol_listed["items"] == [pay], carol_listed
            expect_error(request(base, "PUT", f"{ROUTE}/{pay['id']}/budget", {
                "category": "other", "budget_id": None,
            }, carol), 422, "income_cannot_be_budgeted")
        finally:
            stop(process)

        # Restart the server on the same database: saved changes must still be there.
        process, base = start(server, directory, port)
        try:
            status, listed = request(base, "GET", ROUTE, token=alice)
            assert status == 200 and listed["items"] == [fixed], listed
            status, bob_listed = request(base, "GET", ROUTE, token=bob)
            assert status == 200 and bob_listed["items"] == [bob_coffee], bob_listed
        finally:
            stop(process)


if __name__ == "__main__":
    run(sys.argv[1])
