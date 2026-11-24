"""Monthly and weekly JSON and CSV budget report checks."""

import json
import os
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from datetime import datetime, timedelta, timezone
from pathlib import Path

SECRET = "test-only-secret-0123456789abcdef0123456789abcdef"


def request(base, method, route, body=None, token=None, decode=True):
    headers = {}
    payload = None
    if body is not None:
        headers["Content-Type"] = "application/json"; payload = json.dumps(body).encode()
    if token: headers["Authorization"] = f"Bearer {token}"
    call = urllib.request.Request(base + route, payload, headers, method=method)
    try:
        with urllib.request.urlopen(call, timeout=5) as response:
            data = response.read()
            return response.status, (json.loads(data) if decode and data else data.decode())
    except urllib.error.HTTPError as error:
        return error.code, json.loads(error.read())


def register(base, name, email, username):
    status, body = request(base, "POST", "/api/v1/auth/register", {
        "name": name, "email": email, "username": username, "password": "strong test password"})
    assert status == 201, (status, body); return body


def start(server, directory, port):
    env = os.environ.copy(); env.update({"MONEYMATE_DB_PATH": str(directory / "data.sqlite3"),
        "MONEYMATE_UPLOAD_DIR": str(directory / "uploads"), "MONEYMATE_JWT_SECRET": SECRET,
        "MONEYMATE_PORT": str(port)})
    process = subprocess.Popen([server], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    base = f"http://127.0.0.1:{port}"
    for _ in range(100):
        if process.poll() is not None: raise AssertionError("server exited")
        try:
            if request(base, "GET", "/health") == (200, {"status": "ok"}): return process, base
        except (urllib.error.URLError, TimeoutError): pass
        time.sleep(0.1)
    raise AssertionError("server never became healthy")


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-reports-integration-") as raw:
        directory = Path(raw)
        with socket.socket() as sock: sock.bind(("127.0.0.1", 0)); port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            alice = register(base, "Alice", "alice@example.com", "alice")
            bob = register(base, "Bob", "bob@example.com", "bob")
            status, budget = request(base, "POST", "/api/v1/budgets", {"name": "Monthly", "categories": [
                {"category": "dining", "planned_amount_cents": 20000},
                {"category": "other", "planned_amount_cents": 5000}]}, alice["token"])
            assert status == 201, (status, budget)
            today = datetime.now(timezone.utc).strftime("%Y-%m-%d")
            status, expense = request(base, "POST", "/api/v1/personal-expenses", {
                "title": "Dinner", "category": "dining", "amount_cents": 12000,
                "date": today, "budget_id": budget["id"]}, alice["token"])
            assert status == 201, (status, expense)
            year, month = map(int, today[:7].split("-"))
            route = f"/api/v1/reports/{year}/{month}?budget_id={budget['id']}"
            assert request(base, "GET", route)[0] == 401
            status, report = request(base, "GET", route, token=alice["token"])
            assert status == 200 and report["totals"] == {
                "planned_amount_cents": 25000, "actual_amount_cents": 12000,
                "difference_cents": 13000}, (status, report)
            status, error = request(base, "GET", route, token=bob["token"])
            assert status == 404 and error["error"]["code"] == "budget_not_found", (status, error)
            status, error = request(base, "GET", f"/api/v1/reports/{year}/{month}", token=alice["token"])
            assert status == 400 and error["error"]["code"] == "missing_budget_id", (status, error)
            csv_route = f"/api/v1/reports/{year}/{month}.csv?budget_id={budget['id']}"
            status, csv = request(base, "GET", csv_route, token=alice["token"], decode=False)
            assert status == 200 and "dining,20000,12000,8000\r\n" in csv, (status, csv)

            status, weekly = request(base, "POST", "/api/v1/budgets", {
                "name": "Weekly", "frequency": "weekly", "categories": [
                    {"category": "dining", "planned_amount_cents": 15000},
                    {"category": "other", "planned_amount_cents": 5000}]}, alice["token"])
            assert status == 201 and weekly["frequency"] == "weekly", (status, weekly)
            status, _ = request(base, "POST", "/api/v1/personal-expenses", {
                "title": "Weekly dinner", "category": "dining", "amount_cents": 3000,
                "date": today, "budget_id": weekly["id"]}, alice["token"])
            assert status == 201
            week_start = (datetime.now(timezone.utc).date() - timedelta(days=datetime.now(timezone.utc).weekday())).isoformat()
            week_route = f"/api/v1/reports/weekly?budget_id={weekly['id']}&week_start={week_start}"
            status, weekly_report = request(base, "GET", week_route, token=alice["token"])
            assert status == 200 and weekly_report["week_start"] == week_start, (status, weekly_report)
            assert weekly_report["totals"]["actual_amount_cents"] == 3000, weekly_report
            status, week_csv = request(base, "GET", week_route.replace("weekly?", "weekly.csv?"),
                                       token=alice["token"], decode=False)
            assert status == 200 and "dining,15000,3000,12000\r\n" in week_csv, (status, week_csv)
            for bad_route, code in [
                (f"/api/v1/reports/weekly?budget_id={weekly['id']}&week_start={today}", "invalid_week_start")
                if today != week_start else
                (f"/api/v1/reports/weekly?budget_id={weekly['id']}&week_start=bad", "invalid_week_start"),
                (f"/api/v1/reports/weekly?budget_id={budget['id']}&week_start={week_start}", "budget_period_mismatch"),
                (f"/api/v1/reports/{year}/{month}?budget_id={weekly['id']}", "budget_period_mismatch"),
            ]:
                status, error = request(base, "GET", bad_route, token=alice["token"])
                assert status == 400 and error["error"]["code"] == code, (status, error)
            status, error = request(base, "GET", week_route, token=bob["token"])
            assert status == 404 and error["error"]["code"] == "budget_not_found", (status, error)
        finally:
            process.terminate(); process.wait(timeout=5)


if __name__ == "__main__": run(sys.argv[1])
