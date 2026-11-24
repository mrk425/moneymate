"""End-to-end checks for authenticated recurring expense routes, including a server restart."""

import socket
import sys
import tempfile
import calendar
from datetime import datetime, timezone
from pathlib import Path

from personal_expenses_integration import expect_error, register, request, start, stop

ROUTE = "/api/v1/recurring-expenses"
KEYS = {"id", "title", "category", "amount_cents", "frequency", "start_date", "next_due_date", "created_at"}


def bill(title, category, amount, frequency, start_date):
    return {"title": title, "category": category, "amount_cents": amount,
            "frequency": frequency, "start_date": start_date}


def run(server):
    today = datetime.now(timezone.utc).strftime("%Y-%m-%d")
    future = f"{int(today[:4]) + 1}{today[4:7]}-01"
    with tempfile.TemporaryDirectory(prefix="moneymate-recurring-integration-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            alice = register(base, "Alice", "alice@example.com", "alice")["token"]
            bob = register(base, "Bob", "bob@example.com", "bob")["token"]
            rent_body = bill("Rent", "housing", 90000, "monthly", future)

            # Every route needs a valid login.
            expect_error(request(base, "GET", ROUTE), 401, "missing_token")
            expect_error(request(base, "POST", ROUTE, rent_body), 401, "missing_token")
            expect_error(request(base, "PUT", f"{ROUTE}/1", rent_body), 401, "missing_token")
            expect_error(request(base, "DELETE", f"{ROUTE}/1"), 401, "missing_token")
            expect_error(request(base, "GET", ROUTE, token="not-a-token"), 401, "invalid_token")

            # Bad input is rejected with a specific error.
            expect_error(request(base, "POST", ROUTE, raw_body=b"not json", token=alice), 400, "invalid_json")
            expect_error(request(base, "POST", ROUTE, dict(rent_body, title=""), alice), 400, "invalid_title")
            expect_error(request(base, "POST", ROUTE, dict(rent_body, category="income"), alice),
                         400, "invalid_category")
            expect_error(request(base, "POST", ROUTE, dict(rent_body, amount_cents=12.5), alice),
                         400, "invalid_money")
            expect_error(request(base, "POST", ROUTE, dict(rent_body, frequency="daily"), alice),
                         400, "invalid_frequency")
            expect_error(request(base, "POST", ROUTE, dict(rent_body, start_date="2026-02-30"), alice),
                         400, "invalid_date")
            expect_error(request(base, "POST", ROUTE, dict(rent_body, next_due_date=future), alice),
                         400, "unknown_field")

            # Add: a future start date is the next due date.
            status, rent = request(base, "POST", ROUTE, rent_body, alice)
            assert status == 201, (status, rent)
            assert set(rent) == KEYS, rent
            assert (rent["title"], rent["category"], rent["amount_cents"], rent["frequency"]) == \
                ("Rent", "housing", 90000, "monthly"), rent
            assert rent["start_date"] == rent["next_due_date"] == future, rent

            status, phone = request(base, "POST", ROUTE, bill("Phone", "utilities", 5500, "monthly", today), alice)
            next_year = int(today[:4]) + (int(today[5:7]) == 12)
            next_month = int(today[5:7]) % 12 + 1
            next_phone = f"{next_year:04d}-{next_month:02d}-{min(int(today[8:]), calendar.monthrange(next_year, next_month)[1]):02d}"
            assert status == 201 and phone["next_due_date"] == next_phone, (status, phone)
            status, bob_gym = request(base, "POST", ROUTE, bill("Gym", "other", 2999, "weekly", today), bob)
            assert status == 201, (status, bob_gym)

            # List: only your own, soonest first, and stays consistent with what was created.
            status, listed = request(base, "GET", ROUTE, token=alice)
            assert status == 200 and listed == {"items": [phone, rent]}, listed
            status, bob_listed = request(base, "GET", ROUTE, token=bob)
            assert status == 200 and bob_listed == {"items": [bob_gym]}, bob_listed

            # Edit: only the owner; anyone else gets "not found".
            yearly_body = bill("Phone plan", "utilities", 60000, "yearly", future)
            expect_error(request(base, "PUT", f"{ROUTE}/{phone['id']}", yearly_body, bob),
                         404, "recurring_expense_not_found")
            expect_error(request(base, "PUT", f"{ROUTE}/999999", yearly_body, alice),
                         404, "recurring_expense_not_found")
            status, edited = request(base, "PUT", f"{ROUTE}/{phone['id']}", yearly_body, alice)
            assert status == 200, (status, edited)
            assert edited["id"] == phone["id"] and edited["created_at"] == phone["created_at"], edited
            assert (edited["title"], edited["frequency"], edited["next_due_date"]) == \
                ("Phone plan", "yearly", future), edited

            # Delete: only the owner; it is gone afterwards.
            expect_error(request(base, "DELETE", f"{ROUTE}/{rent['id']}", token=bob),
                         404, "recurring_expense_not_found")
            status, body = request(base, "DELETE", f"{ROUTE}/{rent['id']}", token=alice)
            assert status == 204 and body is None, (status, body)
            expect_error(request(base, "DELETE", f"{ROUTE}/{rent['id']}", token=alice),
                         404, "recurring_expense_not_found")

            # Today's due bill was posted once; future schedules have no entry yet.
            status, entries = request(base, "GET", "/api/v1/personal-expenses", token=alice)
            assert status == 200 and len(entries["items"]) == 1, entries
            assert entries["items"][0]["source_type"] == "recurring", entries
            assert entries["items"][0]["date"] == today and entries["items"][0]["amount_cents"] == 5500
        finally:
            stop(process)

        # Restart the server on the same database: saved recurring expenses must still be there.
        process, base = start(server, directory, port)
        try:
            status, listed = request(base, "GET", ROUTE, token=alice)
            assert status == 200 and listed == {"items": [edited]}, listed
            status, entries = request(base, "GET", "/api/v1/personal-expenses", token=alice)
            assert status == 200 and len(entries["items"]) == 1, entries
        finally:
            stop(process)


if __name__ == "__main__":
    run(sys.argv[1])
