"""End-to-end checks for the authenticated dashboard summary route."""

import re
import socket
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path

from balances_integration import (
    add_member,
    create_expense,
    create_group,
    expect_error,
    net_balances,
    register,
    request,
    settlement,
    start,
)

SUMMARY_KEYS = {
    "month", "total_spent_cents", "personal_spent_cents", "group_share_cents",
    "total_income_cents", "budget_cents", "remaining_budget_cents", "groups",
    "week_start", "week_end", "weekly_spent_cents", "weekly_budget_cents",
    "weekly_remaining_budget_cents", "budget_period_start", "budget_period_end",
    "budget_spent_cents",
}


def dashboard(base, token, month=None):
    route = "/api/v1/dashboard" + (f"?month={month}" if month else "")
    status, body = request(base, "GET", route, token=token)
    assert status == 200, (status, body)
    assert set(body) == SUMMARY_KEYS, body
    assert re.fullmatch(r"\d{4}-\d{2}", body["month"]), body
    assert body["total_spent_cents"] == body["personal_spent_cents"] + body["group_share_cents"], body
    for group in body["groups"]:
        assert set(group) == {"group_id", "name", "net_cents"}, group
    return body


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-dashboard-integration-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            ana = register(base, "Ana", "ana@example.com", "ana")
            ben = register(base, "Ben", "ben@example.com", "ben")
            ana_id, ana_token = ana["user"]["id"], ana["token"]
            ben_id, ben_token = ben["user"]["id"], ben["token"]

            expect_error(request(base, "GET", "/api/v1/dashboard"), 401, "missing_token")
            expect_error(request(base, "GET", "/api/v1/dashboard", token="not-a-token"),
                         401, "invalid_token")
            for month in ("2026-13", "2026-1", "november", "2026-11-01"):
                expect_error(request(base, "GET", f"/api/v1/dashboard?month={month}", token=ana_token),
                             400, "invalid_month")

            empty = dashboard(base, ana_token)
            current = datetime.now(timezone.utc).strftime("%Y-%m")
            assert empty["month"] == current, empty
            assert empty["total_spent_cents"] == 0, empty
            assert empty["budget_cents"] is None and empty["remaining_budget_cents"] is None, empty
            assert empty["weekly_spent_cents"] == 0 and empty["weekly_budget_cents"] is None, empty
            assert empty["groups"] == [], empty

            group = create_group(base, ana_token, "Apartment")
            add_member(base, ana_token, group["id"], "ben")
            create_expense(base, ana_token, group["id"], 9000, ana_id, [(ana_id, 4500), (ben_id, 4500)])
            create_expense(base, ben_token, group["id"], 2000, ben_id, [(ana_id, 500), (ben_id, 1500)])

            summary = dashboard(base, ana_token)
            assert summary["group_share_cents"] == 5000, summary
            assert summary["total_spent_cents"] == 5000, summary
            assert summary["groups"] == [{"group_id": group["id"], "name": "Apartment", "net_cents": 4000}], summary
            assert summary["groups"][0]["net_cents"] == net_balances(base, ana_token, group["id"])[ana_id]

            today = datetime.now(timezone.utc).strftime("%Y-%m-%d")
            status, body = request(base, "POST", "/api/v1/personal-expenses", {
                "title": "Lunch", "category": "dining", "amount_cents": 1250, "date": today,
            }, ana_token)
            assert status == 201, (status, body)
            summary = dashboard(base, ana_token)
            assert summary["personal_spent_cents"] == 1250, summary
            assert summary["total_spent_cents"] == 6250, summary
            assert summary["weekly_spent_cents"] == 6250, summary

            status, body = request(base, "POST", "/api/v1/personal-expenses", {
                "type": "income", "title": "Part-time job", "category": "income",
                "amount_cents": 50000, "date": today,
            }, ana_token)
            assert status == 201, (status, body)
            summary = dashboard(base, ana_token)
            assert summary["total_income_cents"] == 50000, summary
            assert summary["total_spent_cents"] == 6250, summary

            other = dashboard(base, ben_token)
            assert other["total_spent_cents"] == 6000, other
            assert other["groups"][0]["net_cents"] == -4000, other

            status, body = request(base, "POST", f"/api/v1/groups/{group['id']}/settlements",
                                   settlement(ben_id, ana_id, 4000), ben_token)
            assert status == 201, (status, body)
            after = dashboard(base, ben_token)
            assert after["groups"][0]["net_cents"] == 0, after
            assert after["group_share_cents"] == 6000, after
            assert after["total_spent_cents"] == 6000, after
            assert after["weekly_spent_cents"] == 6000, after

            past = dashboard(base, ana_token, "2000-01")
            assert past["month"] == "2000-01" and past["total_spent_cents"] == 0, past
            assert past["weekly_spent_cents"] == 6250, past
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
