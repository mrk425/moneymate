"""Authenticated end-to-end checks for personal budget management."""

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
from datetime import datetime, timedelta, timezone
from pathlib import Path

SECRET = "test-only-secret-0123456789abcdef0123456789abcdef"
ROUTE = "/api/v1/budgets"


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
            data = response.read()
            return response.status, json.loads(data) if data else None
    except urllib.error.HTTPError as error:
        return error.code, json.loads(error.read())


def register(base, name, email, username):
    status, body = request(base, "POST", "/api/v1/auth/register", {
        "name": name, "email": email, "username": username,
        "password": "strong test password",
    })
    assert status == 201, (status, body)
    return body["token"]


def expect_error(result, status, code):
    assert result[0] == status and result[1]["error"]["code"] == code, result


def start(server, directory, port):
    env = os.environ.copy()
    env.update({
        "MONEYMATE_DB_PATH": str(directory / "data.sqlite3"),
        "MONEYMATE_UPLOAD_DIR": str(directory / "uploads"),
        "MONEYMATE_JWT_SECRET": SECRET,
        "MONEYMATE_PORT": str(port),
    })
    process = subprocess.Popen([server], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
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
    with tempfile.TemporaryDirectory(prefix="moneymate-budgets-integration-") as raw:
        directory = Path(raw)
        migrations = Path(__file__).resolve().parents[1] / "database" / "migrations"
        with sqlite3.connect(directory / "data.sqlite3") as db:
            db.execute("CREATE TABLE schema_migrations(version INTEGER PRIMARY KEY, applied_at TEXT NOT NULL)")
            for path in sorted(migrations.glob("*.sql")):
                version = int(path.name.split("_", 1)[0])
                if version >= 9:
                    continue
                db.executescript(path.read_text())
                db.execute("INSERT INTO schema_migrations VALUES (?, '2026-01-01T00:00:00Z')", (version,))
            db.execute("INSERT INTO users(id,name,email,username,password_hash,preferences,created_at) "
                       "VALUES (99,'Legacy','legacy@example.com','legacy','unused','{}','2026-01-01T00:00:00Z')")
            db.execute("INSERT INTO users(id,name,email,username,password_hash,preferences,created_at) "
                       "VALUES (98,'Legacy peer','peer@example.com','peer','unused','{}','2026-01-01T00:00:00Z')")
            db.execute("INSERT INTO budgets(id,user_id,name) VALUES (999,99,'Legacy monthly')")
            prior_due = (datetime.now(timezone.utc).date() - timedelta(days=14)).isoformat()
            db.execute("INSERT INTO recurring_expenses(id,user_id,title,category,amount_cents,"
                       "frequency,start_date,created_at) VALUES (994,99,'Old weekly','other',500,"
                       "'weekly',?,'2026-01-01T00:00:00Z')", (prior_due,))
            db.execute("INSERT INTO groups(id,name,created_by,created_at) "
                       "VALUES (998,'Legacy group',99,'2026-01-01T00:00:00Z')")
            db.execute("INSERT INTO group_members(group_id,user_id) VALUES (998,99)")
            db.execute("INSERT INTO group_members(group_id,user_id) VALUES (998,98)")
            db.execute("INSERT INTO expenses(id,group_id,paid_by,title,amount_cents,created_at) "
                       "VALUES (997,998,99,'Old dinner',1000,'2026-01-01T00:00:00Z')")
            db.execute("INSERT INTO expense_splits(expense_id,user_id,share_amount_cents) "
                       "VALUES (997,99,1000)")
            db.execute("INSERT INTO settlements(id,group_id,from_user,to_user,amount_cents,created_at) "
                       "VALUES (995,998,99,98,1000,'2026-01-01T00:00:00Z')")
            db.execute("INSERT INTO user_expenses(id,user_id,title,category,amount_cents,date,created_at,source_settlement_id) "
                       "VALUES (996,99,'Old settlement','other',1000,'2026-01-01',"
                       "'2026-01-01T00:00:00Z',995)")
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            with sqlite3.connect(directory / "data.sqlite3") as db:
                assert db.execute("SELECT frequency FROM budgets WHERE id = 999").fetchone() == ("monthly",)
                assert db.execute("SELECT category,tracks_personal_shares FROM expenses WHERE id = 997").fetchone() == ("other", 0)
                assert db.execute("SELECT COUNT(*) FROM user_expenses WHERE source_group_expense_id = 997").fetchone() == (0,)
                assert db.execute("SELECT title,amount_cents,source_settlement_id FROM user_expenses WHERE id = 996").fetchone() == ("Old settlement", 1000, 995)
                assert db.execute("SELECT date FROM user_expenses WHERE source_recurring_expense_id = 994").fetchall() == [(datetime.now(timezone.utc).date().isoformat(),)]
                assert db.execute("SELECT processed_through FROM recurring_expenses WHERE id = 994").fetchone() == (datetime.now(timezone.utc).date().isoformat(),)
            alice = register(base, "Alice", "alice@example.com", "alice")
            bob = register(base, "Bob", "bob@example.com", "bob")
            payload = {"name": "Monthly plan", "categories": [
                {"category": " Dining ", "planned_amount_cents": 20000},
                {"category": "OTHER", "planned_amount_cents": 10000},
            ]}
            expect_error(request(base, "GET", ROUTE), 401, "missing_token")
            missing_other = dict(payload, categories=payload["categories"][:1])
            expect_error(request(base, "POST", ROUTE, missing_other, alice),
                         422, "missing_other_category")
            expect_error(request(base, "POST", ROUTE, dict(payload, frequency="daily"), alice),
                         400, "invalid_frequency")

            status, created = request(base, "POST", ROUTE, payload, alice)
            assert status == 201, (status, created)
            assert created["name"] == "Monthly plan"
            assert created["frequency"] == "monthly"
            assert [item["category"] for item in created["categories"]] == ["dining", "other"]

            status, listed = request(base, "GET", ROUTE, token=alice)
            assert status == 200 and listed == {
                "items": [created], "page": 1, "page_size": 50,
            }, listed
            expect_error(request(base, "GET", f"{ROUTE}/{created['id']}", token=bob),
                         404, "budget_not_found")

            replacement = {"name": "Updated", "categories": [
                {"category": "groceries", "planned_amount_cents": 25000},
                {"category": "other", "planned_amount_cents": 5000},
            ]}
            status, updated = request(base, "PUT", f"{ROUTE}/{created['id']}", replacement, alice)
            assert status == 200 and updated["name"] == "Updated", (status, updated)
            assert [item["category"] for item in updated["categories"]] == ["groceries", "other"]

            status, body = request(base, "DELETE", f"{ROUTE}/{created['id']}", token=alice)
            assert status == 204 and body is None, (status, body)
            expect_error(request(base, "GET", f"{ROUTE}/{created['id']}", token=alice),
                         404, "budget_not_found")

            status, weekly = request(base, "POST", ROUTE, dict(payload, frequency="weekly"), alice)
            assert status == 201 and weekly["frequency"] == "weekly", (status, weekly)
            status, updated = request(base, "PUT", f"{ROUTE}/{weekly['id']}", replacement, alice)
            assert status == 200 and updated["frequency"] == "weekly", (status, updated)
            status, listed = request(base, "GET", ROUTE, token=alice)
            assert status == 200 and listed["items"] == [updated], listed
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
