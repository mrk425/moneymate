"""Recurring occurrences flow through personal spending, budgets, and alerts once."""

import socket
import sys
import tempfile
from datetime import datetime, timedelta, timezone
from pathlib import Path

from personal_expenses_integration import expect_error, register, request, start, stop


def get(base, route, token):
    status, body = request(base, "GET", route, token=token)
    assert status == 200, (route, status, body)
    return body


def create(base, route, body, token):
    status, result = request(base, "POST", route, body, token)
    assert status == 201, (route, status, result)
    return result


def actual(report, category):
    return next(row["actual_amount_cents"] for row in report["categories"]
                if row["category"] == category)


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-recurring-posting-") as raw:
        directory = Path(raw)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            alice = register(base, "Alice", "alice@example.com", "alice")["token"]
            bob = register(base, "Bob", "bob@example.com", "bob")["token"]
            today = datetime.now(timezone.utc).date()
            month = f"{today.year}/{today.month}"
            week_start = (today - timedelta(days=today.weekday())).isoformat()
            categories = [{"category": "utilities", "planned_amount_cents": 6000},
                          {"category": "other", "planned_amount_cents": 1000}]
            budgets = {}
            for frequency in ("monthly", "weekly"):
                budgets[frequency] = create(base, "/api/v1/budgets", {
                    "name": frequency, "frequency": frequency, "categories": categories,
                }, alice)["id"]

            phone = create(base, "/api/v1/recurring-expenses", {
                "title": "Phone", "category": "utilities", "amount_cents": 5500,
                "frequency": "monthly", "start_date": today.isoformat(),
            }, alice)
            assert phone["next_due_date"] != today.isoformat(), phone
            first = get(base, "/api/v1/personal-expenses", alice)["items"]
            assert len(first) == 1 and first[0]["source_type"] == "recurring", first
            assert first[0]["date"] == today.isoformat() and first[0]["amount_cents"] == 5500
            expect_error(request(base, "PUT", f"/api/v1/personal-expenses/{first[0]['id']}", {
                "title": "No", "category": "other", "amount_cents": 1,
                "date": today.isoformat()}, bob), 404, "expense_not_found")
            assert get(base, "/api/v1/personal-expenses", bob)["items"] == []

            create(base, "/api/v1/recurring-expenses", {
                "title": "Fee", "category": "utilities", "amount_cents": 1000,
                "frequency": "yearly", "start_date": today.isoformat(),
            }, alice)
            reports = {}
            for frequency, budget_id in budgets.items():
                route = (f"/api/v1/reports/{month}?budget_id={budget_id}"
                         if frequency == "monthly" else
                         f"/api/v1/reports/weekly?budget_id={budget_id}&week_start={week_start}")
                reports[frequency] = route
                assert actual(get(base, route, alice), "utilities") == 6500
                assert len(get(base, f"/api/v1/personal-expenses?budget_id={budget_id}", alice)["items"]) == 2
                expect_error(request(base, "GET", route, token=bob), 404, "budget_not_found")
            dashboard = get(base, "/api/v1/dashboard", alice)
            assert dashboard["personal_spent_cents"] == dashboard["total_spent_cents"] == 6500
            assert dashboard["weekly_spent_cents"] == 6500
            alerts = get(base, "/api/v1/notifications", alice)["items"]
            assert sum(item["type"] == "budget_80_percent" for item in alerts) >= 2, alerts
            assert sum(item["type"] == "budget_100_percent" for item in alerts) == 2, alerts

            changed = {"title": "Corrected phone", "category": "other",
                       "amount_cents": 4000, "date": today.isoformat()}
            status, edited = request(base, "PUT", f"/api/v1/personal-expenses/{first[0]['id']}",
                                     changed, alice)
            assert status == 200 and edited["source_type"] == "recurring", (status, edited)
            assert any(item["title"] == "Phone" for item in
                       get(base, "/api/v1/recurring-expenses", alice)["items"])
            for route in reports.values():
                result = get(base, route, alice)
                assert actual(result, "utilities") == 1000 and actual(result, "other") == 4000, result
            entries = get(base, "/api/v1/personal-expenses", alice)["items"]
            fee_entry = next(item for item in entries if item["title"] == "Fee")
            status, _ = request(base, "DELETE", f"/api/v1/personal-expenses/{fee_entry['id']}", token=alice)
            assert status == 204
            assert len(get(base, "/api/v1/personal-expenses", alice)["items"]) == 1
            final_alerts = get(base, "/api/v1/notifications", alice)["items"]
        finally:
            stop(process)

        process, base = start(server, directory, port)
        try:
            assert len(get(base, "/api/v1/personal-expenses", alice)["items"]) == 1
            assert get(base, "/api/v1/notifications", alice)["items"] == final_alerts
            assert len(get(base, "/api/v1/recurring-expenses", alice)["items"]) == 2
        finally:
            stop(process)


if __name__ == "__main__":
    run(sys.argv[1])
