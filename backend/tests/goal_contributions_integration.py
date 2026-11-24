"""End-to-end checks for savings goal contributions, progress and goal alerts."""

import socket
import sys
import tempfile
from datetime import datetime, timedelta, timezone
from pathlib import Path

from personal_expenses_integration import expect_error, register, request, start, stop

GOALS = "/api/v1/savings-goals"
CONTRIBUTION_KEYS = {"id", "goal_id", "amount_cents", "date", "note", "created_at"}


def created(result):
    status, body = result
    assert status == 201, (status, body)
    return body


def goal_alerts(base, token):
    status, body = request(base, "GET", "/api/v1/notifications", token=token)
    assert status == 200, (status, body)
    # Newest first from the API; return oldest first.
    return [item["type"] for item in reversed(body["items"]) if item["type"].startswith("goal_")]


def run(server):
    now = datetime.now(timezone.utc)
    today = now.strftime("%Y-%m-%d")
    tomorrow = (now + timedelta(days=1)).strftime("%Y-%m-%d")
    last_week = (now - timedelta(days=7)).strftime("%Y-%m-%d")
    target_date = (now + timedelta(days=28)).strftime("%Y-%m-%d")
    with tempfile.TemporaryDirectory(prefix="moneymate-goal-contributions-integration-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            alice = register(base, "Alice", "alice@example.com", "alice")["token"]
            bob = register(base, "Bob", "bob@example.com", "bob")["token"]
            laptop = created(request(base, "POST", GOALS, {
                "name": "Laptop", "target_amount_cents": 100000, "target_date": target_date}, alice))
            route = f"{GOALS}/{laptop['id']}/contributions"
            assert (laptop["saved_cents"], laptop["percent_complete"], laptop["days_left"],
                    laptop["weekly_needed_cents"]) == (0, 0, 28, 25000), laptop

            # Every route needs a valid login.
            expect_error(request(base, "GET", route), 401, "missing_token")
            expect_error(request(base, "POST", route, {"amount_cents": 100, "date": today}), 401, "missing_token")
            expect_error(request(base, "DELETE", f"{route}/1"), 401, "missing_token")

            # Bad input and other people's goals.
            expect_error(request(base, "POST", route, raw_body=b"nope", token=alice), 400, "invalid_json")
            for body, code in (({"amount_cents": 0, "date": today}, "invalid_money"),
                               ({"amount_cents": -100, "date": today}, "invalid_money"),
                               ({"amount_cents": 10.5, "date": today}, "invalid_money"),
                               ({"amount_cents": 100, "date": "2026-02-30"}, "invalid_date"),
                               ({"amount_cents": 100, "date": today, "note": "x" * 201}, "invalid_note"),
                               ({"amount_cents": 100, "date": today, "goal_id": 5}, "unknown_field")):
                expect_error(request(base, "POST", route, body, alice), 400, code)
            expect_error(request(base, "POST", route, {"amount_cents": 100, "date": tomorrow}, alice),
                         422, "contribution_date_in_future")
            expect_error(request(base, "POST", route, {"amount_cents": 100, "date": today}, bob), 404, "goal_not_found")
            expect_error(request(base, "GET", route, token=bob), 404, "goal_not_found")
            expect_error(request(base, "POST", f"{GOALS}/999999/contributions", {"amount_cents": 1, "date": today},
                                 alice), 404, "goal_not_found")

            # Add: the response has the contribution and the goal's new progress.
            first = created(request(base, "POST", route,
                                    {"amount_cents": 50000, "date": last_week, "note": " Summer job "}, alice))
            assert set(first) == {"contribution", "goal"}, first
            assert set(first["contribution"]) == CONTRIBUTION_KEYS, first
            assert (first["contribution"]["amount_cents"], first["contribution"]["date"],
                    first["contribution"]["note"]) == (50000, last_week, "Summer job"), first
            assert (first["goal"]["saved_cents"], first["goal"]["remaining_cents"], first["goal"]["percent_complete"],
                    first["goal"]["weekly_needed_cents"]) == (50000, 50000, 50, 12500), first["goal"]
            assert goal_alerts(base, alice) == [], "50% should not notify"

            # 80%, then 100%.
            second = created(request(base, "POST", route, {"amount_cents": 30000, "date": today}, alice))
            assert second["contribution"]["note"] is None and second["goal"]["percent_complete"] == 80, second
            assert goal_alerts(base, alice) == ["goal_80_percent"]
            third = created(request(base, "POST", route, {"amount_cents": 20000, "date": today, "note": ""}, alice))
            assert third["goal"]["is_complete"] is True and third["goal"]["remaining_cents"] == 0, third
            assert goal_alerts(base, alice) == ["goal_80_percent", "goal_100_percent"]
            status, notes = request(base, "GET", "/api/v1/notifications", token=alice)
            assert notes["items"][0]["message"] == 'You reached your savings goal "Laptop"!', notes

            # List: newest first; GET on the goal shows the same progress.
            status, listed = request(base, "GET", route, token=alice)
            assert status == 200 and listed == {"items": [third["contribution"], second["contribution"],
                                                          first["contribution"]]}, listed
            status, fetched = request(base, "GET", f"{GOALS}/{laptop['id']}", token=alice)
            assert status == 200 and fetched == third["goal"], fetched

            # Delete: only on your own goal; progress goes down and alerts are not repeated.
            expect_error(request(base, "DELETE", f"{route}/{third['contribution']['id']}", token=bob),
                         404, "goal_not_found")
            expect_error(request(base, "DELETE", f"{route}/999999", token=alice), 404, "contribution_not_found")
            status, body = request(base, "DELETE", f"{route}/{third['contribution']['id']}", token=alice)
            assert status == 204 and body is None, (status, body)
            status, fetched = request(base, "GET", f"{GOALS}/{laptop['id']}", token=alice)
            assert (fetched["saved_cents"], fetched["is_complete"], fetched["contribution_count"]) == \
                (80000, False, 2), fetched
            created(request(base, "POST", route, {"amount_cents": 20000, "date": today}, alice))
            assert goal_alerts(base, alice) == ["goal_80_percent", "goal_100_percent"], "should not repeat"

            # Bob turns goal alerts off in his profile and gets none.
            status, profile = request(base, "PUT", "/api/v1/profile", {"preferences": {"goal_alerts": False}}, bob)
            assert status == 200, profile
            bike = created(request(base, "POST", GOALS,
                                   {"name": "Bike", "target_amount_cents": 1000, "target_date": target_date}, bob))
            created(request(base, "POST", f"{GOALS}/{bike['id']}/contributions",
                            {"amount_cents": 1000, "date": today}, bob))
            assert goal_alerts(base, bob) == [], "goal_alerts false should stop notifications"

            # Contributions are not spending.
            status, spending = request(base, "GET", "/api/v1/spending/by-category", token=alice)
            assert status == 200 and spending["total_cents"] == 0, spending

            # Deleting the goal removes its contributions.
            status, _ = request(base, "DELETE", f"{GOALS}/{laptop['id']}", token=alice)
            assert status == 204
            expect_error(request(base, "GET", route, token=alice), 404, "goal_not_found")
        finally:
            stop(process)


if __name__ == "__main__":
    run(sys.argv[1])
