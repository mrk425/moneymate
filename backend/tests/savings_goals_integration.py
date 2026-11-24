"""End-to-end checks for the savings goal routes, including a server restart."""

import socket
import sys
import tempfile
from datetime import datetime, timedelta, timezone
from pathlib import Path

from personal_expenses_integration import expect_error, register, request, start, stop

ROUTE = "/api/v1/savings-goals"
KEYS = {"id", "name", "target_amount_cents", "target_date", "created_at", "saved_cents", "remaining_cents",
        "percent_complete", "is_complete", "contribution_count", "days_left", "weekly_needed_cents"}


def goal(name, target, date):
    return {"name": name, "target_amount_cents": target, "target_date": date}


def run(server):
    now = datetime.now(timezone.utc)
    today = now.strftime("%Y-%m-%d")
    yesterday = (now - timedelta(days=1)).strftime("%Y-%m-%d")
    next_year = f"{now.year + 1}-06-30"
    with tempfile.TemporaryDirectory(prefix="moneymate-savings-goals-integration-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            alice = register(base, "Alice", "alice@example.com", "alice")["token"]
            bob = register(base, "Bob", "bob@example.com", "bob")["token"]
            laptop_body = goal("New laptop", 150000, next_year)

            # Every route needs a valid login.
            expect_error(request(base, "GET", ROUTE), 401, "missing_token")
            expect_error(request(base, "POST", ROUTE, laptop_body), 401, "missing_token")
            expect_error(request(base, "GET", f"{ROUTE}/1"), 401, "missing_token")
            expect_error(request(base, "PUT", f"{ROUTE}/1", laptop_body), 401, "missing_token")
            expect_error(request(base, "DELETE", f"{ROUTE}/1"), 401, "missing_token")
            expect_error(request(base, "GET", ROUTE, token="not-a-token"), 401, "invalid_token")

            # Bad input is rejected with a specific error.
            expect_error(request(base, "POST", ROUTE, raw_body=b"not json", token=alice), 400, "invalid_json")
            expect_error(request(base, "POST", ROUTE, dict(laptop_body, name=""), alice), 400, "invalid_name")
            expect_error(request(base, "POST", ROUTE, dict(laptop_body, target_amount_cents=99.5), alice),
                         400, "invalid_money")
            expect_error(request(base, "POST", ROUTE, dict(laptop_body, target_amount_cents=0), alice),
                         400, "invalid_money")
            expect_error(request(base, "POST", ROUTE, dict(laptop_body, target_date="2026-02-30"), alice),
                         400, "invalid_date")
            expect_error(request(base, "POST", ROUTE, dict(laptop_body, saved_cents=10), alice),
                         400, "unknown_field")
            expect_error(request(base, "POST", ROUTE, goal("Too late", 5000, yesterday), alice),
                         422, "target_date_in_past")

            # Create.
            status, laptop = request(base, "POST", ROUTE, laptop_body, alice)
            assert status == 201, (status, laptop)
            assert set(laptop) == KEYS, laptop
            assert (laptop["name"], laptop["target_amount_cents"], laptop["target_date"]) == \
                ("New laptop", 150000, next_year), laptop
            status, concert = request(base, "POST", ROUTE, goal("  Concert  ", 8000, today), alice)
            assert status == 201 and concert["name"] == "Concert", (status, concert)
            status, bob_goal = request(base, "POST", ROUTE, goal("Bike", 40000, next_year), bob)
            assert status == 201, (status, bob_goal)

            # List and get: only your own, soonest first.
            status, listed = request(base, "GET", ROUTE, token=alice)
            assert status == 200 and listed == {"items": [concert, laptop]}, listed
            status, bob_listed = request(base, "GET", ROUTE, token=bob)
            assert status == 200 and bob_listed == {"items": [bob_goal]}, bob_listed
            status, fetched = request(base, "GET", f"{ROUTE}/{laptop['id']}", token=alice)
            assert status == 200 and fetched == laptop, fetched
            expect_error(request(base, "GET", f"{ROUTE}/{laptop['id']}", token=bob), 404, "goal_not_found")

            # Edit: only the owner; a past date is fine when editing.
            edited_body = goal("Gaming laptop", 180000, yesterday)
            expect_error(request(base, "PUT", f"{ROUTE}/{laptop['id']}", edited_body, bob), 404, "goal_not_found")
            expect_error(request(base, "PUT", f"{ROUTE}/999999", edited_body, alice), 404, "goal_not_found")
            status, edited = request(base, "PUT", f"{ROUTE}/{laptop['id']}", edited_body, alice)
            assert status == 200, (status, edited)
            # With the date passed, everything still needed is due now.
            assert edited == dict(laptop, name="Gaming laptop", target_amount_cents=180000, target_date=yesterday,
                                  remaining_cents=180000, days_left=0, weekly_needed_cents=180000), edited

            # Delete: only the owner; it is gone afterwards.
            expect_error(request(base, "DELETE", f"{ROUTE}/{concert['id']}", token=bob), 404, "goal_not_found")
            status, body = request(base, "DELETE", f"{ROUTE}/{concert['id']}", token=alice)
            assert status == 204 and body is None, (status, body)
            expect_error(request(base, "DELETE", f"{ROUTE}/{concert['id']}", token=alice), 404, "goal_not_found")
            expect_error(request(base, "GET", f"{ROUTE}/{concert['id']}", token=alice), 404, "goal_not_found")

            # Goals are not spending.
            status, spending = request(base, "GET", "/api/v1/spending/by-category", token=alice)
            assert status == 200 and spending["total_cents"] == 0, spending
        finally:
            stop(process)

        # Restart the server on the same database: saved goals must still be there.
        process, base = start(server, directory, port)
        try:
            status, listed = request(base, "GET", ROUTE, token=alice)
            assert status == 200 and listed == {"items": [edited]}, listed
        finally:
            stop(process)


if __name__ == "__main__":
    run(sys.argv[1])
