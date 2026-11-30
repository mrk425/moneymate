"""End-to-end checks for Manage categories, Import transactions (CSV) and the Transactions filters."""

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


CATEGORIES = "/api/v1/categories"
IMPORT = "/api/v1/personal-expenses/import"


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-categories-integration-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            alice = register(base, "Alice", "alice@example.com", "alice")["token"]
            bob = register(base, "Bob", "bob@example.com", "bob")["token"]

            for method, route in (("GET", CATEGORIES), ("POST", CATEGORIES), ("PUT", f"{CATEGORIES}/1"),
                                  ("DELETE", f"{CATEGORIES}/1"), ("POST", IMPORT)):
                expect_error(request(base, method, route, {}), 401, "missing_token")

            # Manage categories.
            status, coffee = request(base, "POST", CATEGORIES,
                                     {"name": "Coffee", "icon": "cup.and.saucer.fill", "color": "teal"}, alice)
            assert status == 201, (status, coffee)
            assert set(coffee) == {"id", "key", "name", "icon", "color", "created_at"}, coffee
            assert coffee["key"] == f"custom_{coffee['id']}", coffee
            expect_error(request(base, "POST", CATEGORIES, {"name": "coffee"}, alice), 409, "category_exists")
            expect_error(request(base, "POST", CATEGORIES, {"name": "Other"}, alice), 409, "category_exists")
            expect_error(request(base, "POST", CATEGORIES, {"name": "x", "color": "black"}, alice), 400, "invalid_color")
            status, listed = request(base, "GET", CATEGORIES, token=alice)
            assert status == 200 and [item["name"] for item in listed["items"]] == ["Coffee"], listed
            status, listed = request(base, "GET", CATEGORIES, token=bob)
            assert status == 200 and listed["items"] == [], listed
            status, renamed = request(base, "PUT", f"{CATEGORIES}/{coffee['id']}",
                                      {"name": "Cafés", "icon": "cup.and.saucer.fill", "color": "teal"}, alice)
            assert status == 200 and renamed["name"] == "Cafés" and renamed["key"] == coffee["key"], renamed
            expect_error(request(base, "PUT", f"{CATEGORIES}/{coffee['id']}", {"name": "Mine"}, bob),
                         404, "category_not_found")
            expect_error(request(base, "DELETE", f"{CATEGORIES}/{coffee['id']}", token=bob), 404, "category_not_found")

            entry = {"title": "Latte", "category": coffee["key"], "amount_cents": 550, "date": "2026-11-10"}
            status, latte = request(base, "POST", ROUTE, entry, alice)
            assert status == 201 and latte["category"] == coffee["key"], (status, latte)
            expect_error(request(base, "POST", ROUTE, entry, bob), 400, "invalid_category")

            # Import: preview, then save.
            csv = ("\ufeffDate,Title,Category,Type,Amount,Source\r\n"
                   "2026-11-20,Groceries run,Groceries,Expense,45.10,Personal\r\n"
                   "2026-11-21,Pay day,Income,Income,\"1,500.00\",Personal\r\n"
                   "2026-11-22,Flat white,cafés,Expense,$4.75,Personal\r\n"
                   "2026-11-22,Broken,Dining,Expense,lots,Personal\r\n"
                   "2026-11-10,Latte,Cafés,Expense,5.50,Personal\r\n")
            status, preview = request(base, "POST", IMPORT, {"csv": csv, "dry_run": True}, alice)
            assert status == 200, (status, preview)
            assert (preview["ready_count"], preview["duplicate_count"], preview["error_count"]) == (3, 1, 1), preview
            assert preview["rows"][2]["category"] == coffee["key"], preview
            assert preview["rows"][3]["status"] == "error" and preview["rows"][3]["line"] == 5, preview
            status, page = request(base, "GET", ROUTE, token=alice)
            assert len(page["items"]) == 1, page
            status, saved = request(base, "POST", IMPORT, {"csv": csv}, alice)
            assert status == 200 and saved["imported_count"] == 3, (status, saved)
            status, page = request(base, "GET", ROUTE, token=alice)
            assert len(page["items"]) == 4, page
            expect_error(request(base, "POST", IMPORT, {"csv": "Title,Amount\nA,1"}, alice), 400, "invalid_csv")
            expect_error(request(base, "POST", IMPORT, {"csv": csv, "dry_run": "yes"}, alice), 400, "invalid_dry_run")
            expect_error(request(base, "POST", IMPORT, {"csv": csv, "extra": 1}, alice), 400, "unknown_field")
            expect_error(request(base, "POST", IMPORT, {"file": csv}, alice), 400, "unknown_field")

            # Filters on the list.
            def titles(query):
                status, body = request(base, "GET", ROUTE + query, token=alice)
                assert status == 200, (status, body)
                return sorted(item["title"] for item in body["items"])
            assert titles("?type=income") == ["Pay day"]
            assert titles("?type=expense&from=2026-11-20&to=2026-11-22") == ["Flat white", "Groceries run"]
            assert titles(f"?category={coffee['key']}") == ["Flat white", "Latte"]
            assert titles("?source=personal") == ["Flat white", "Groceries run", "Latte", "Pay day"]
            assert titles("?source=group_share") == []
            expect_error(request(base, "GET", ROUTE + "?type=refund", token=alice), 400, "invalid_type")
            expect_error(request(base, "GET", ROUTE + "?source=bank", token=alice), 400, "invalid_source")
            expect_error(request(base, "GET", ROUTE + "?from=2026-13-01", token=alice), 400, "invalid_date")
            expect_error(request(base, "GET", ROUTE + "?from=2026-11-22&to=2026-11-01", token=alice),
                         400, "invalid_date_range")

            # Deleting the category moves its entries to Other.
            status, _ = request(base, "DELETE", f"{CATEGORIES}/{coffee['id']}", token=alice)
            assert status == 204, status
            assert titles(f"?category={coffee['key']}") == []
            assert titles("?category=other") == ["Flat white", "Latte"]
            expect_error(request(base, "POST", ROUTE, entry, alice), 400, "invalid_category")
        finally:
            stop(process)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: categories_import_integration.py <moneymate_server>")
    run(sys.argv[1])
    print("category, import and filter integration tests passed")
