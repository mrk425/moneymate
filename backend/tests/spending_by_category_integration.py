"""End-to-end check of GET /api/v1/spending/by-category against a real server."""

import socket
import sys
import tempfile
import urllib.request
from datetime import datetime, timezone
from pathlib import Path

from personal_expenses_integration import expect_error, register, request, start, stop

ROUTE = "/api/v1/spending/by-category"
KEYS = {"from", "to", "total_cents", "entry_count", "categories"}
CATEGORY_KEYS = {"category", "amount_cents", "percent", "entry_count"}


def created(result):
    status, body = result
    assert status == 201, (status, body)
    return body


def breakdown(base, token, query=""):
    status, body = request(base, "GET", ROUTE + query, token=token)
    assert status == 200, (status, body)
    assert set(body) == KEYS, body
    for item in body["categories"]:
        assert set(item) == CATEGORY_KEYS, item
    return body


def raw_body(base, token, query):
    req = urllib.request.Request(base + ROUTE + query, headers={"Authorization": f"Bearer {token}"})
    with urllib.request.urlopen(req, timeout=10) as response:
        assert response.headers["Content-Type"].startswith("application/json"), response.headers
        return response.read().decode()


def run(server):
    now = datetime.now(timezone.utc)
    month, today = now.strftime("%Y-%m"), now.strftime("%Y-%m-%d")
    with tempfile.TemporaryDirectory(prefix="moneymate-spending-integration-") as raw_dir:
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

            # Errors.
            expect_error(request(base, "GET", ROUTE), 401, "missing_token")
            for query in ("?from=2026-11-01", "?to=2026-11-30", "?from=2026-11-30&to=2026-11-01"):
                expect_error(request(base, "GET", ROUTE + query, token=ana_token), 400, "invalid_date_range")
            for query in ("?from=2026-02-30&to=2026-03-01", "?from=2026-11-01&to=nov", "?from=&to=2026-11-30"):
                expect_error(request(base, "GET", ROUTE + query, token=ana_token), 400, "invalid_date")

            # No dates: the current month, empty so far.
            empty = breakdown(base, ana_token)
            assert empty["from"] == f"{month}-01" and empty["to"].startswith(month), empty
            assert (empty["total_cents"], empty["entry_count"], empty["categories"]) == (0, 0, []), empty

            # A fixed past month with known entries, plus income and a neighbouring month that must not count.
            for entry in ({"title": "Costco", "category": "groceries", "amount_cents": 1000, "date": "2025-03-01"},
                          {"title": "Market", "category": "groceries", "amount_cents": 2000, "date": "2025-03-31"},
                          {"title": "Lunch", "category": "dining", "amount_cents": 2700, "date": "2025-03-15"},
                          {"type": "income", "title": "Job", "category": "income", "amount_cents": 50000,
                           "date": "2025-03-10"},
                          {"title": "Rent", "category": "housing", "amount_cents": 90000, "date": "2025-04-01"}):
                created(request(base, "POST", "/api/v1/personal-expenses", entry, ana_token))
            march = breakdown(base, ana_token, "?from=2025-03-01&to=2025-03-31")
            assert march == {
                "from": "2025-03-01", "to": "2025-03-31", "total_cents": 5700, "entry_count": 3,
                "categories": [
                    {"category": "groceries", "amount_cents": 3000, "percent": 52.6, "entry_count": 2},
                    {"category": "dining", "amount_cents": 2700, "percent": 47.4, "entry_count": 1},
                ],
            }, march
            # Percents are sent as written, not as 52.600000000000001.
            raw = raw_body(base, ana_token, "?from=2025-03-01&to=2025-03-31")
            assert '"percent":52.6' in raw and '"percent":47.4' in raw and "0000" not in raw, raw

            # This month: a personal entry and a settlement both count, and match the month-end report.
            group = created(request(base, "POST", "/api/v1/groups", {"name": "Apartment"}, ana_token))
            created(request(base, "POST", f"/api/v1/groups/{group['id']}/members", {"username": "ben"}, ana_token))
            created(request(base, "POST", f"/api/v1/groups/{group['id']}/expenses", {
                "title": "Groceries", "amount_cents": 6000, "paid_by_user_id": ben_id,
                "splits": [{"user_id": ana_id, "share_amount_cents": 3000},
                           {"user_id": ben_id, "share_amount_cents": 3000}],
            }, ben_token))
            created(request(base, "POST", "/api/v1/personal-expenses",
                            {"title": "Lunch", "category": "dining", "amount_cents": 1200, "date": today}, ana_token))
            created(request(base, "POST", f"/api/v1/groups/{group['id']}/settlements", {
                "from_user_id": ana_id, "to_user_id": ben_id, "amount_cents": 1500, "category": "utilities",
            }, ana_token))

            current = breakdown(base, ana_token)
            assert current["total_cents"] == 2700 and current["entry_count"] == 2, current
            assert [item["category"] for item in current["categories"]] == ["utilities", "dining"], current
            status, month_end = request(base, "GET", f"/api/v1/reports/month-end?month={month}", token=ana_token)
            assert status == 200, month_end
            assert month_end["spent_cents"] == current["total_cents"], (month_end, current)
            assert month_end["spending_by_category"] == [
                {"category": item["category"], "amount_cents": item["amount_cents"]} for item in current["categories"]
            ], (month_end, current)

            # Ben's own spending is separate; the group expense alone does not count for anyone.
            ben_view = breakdown(base, ben_token)
            assert (ben_view["total_cents"], ben_view["categories"]) == (0, []), ben_view
        finally:
            stop(process)


if __name__ == "__main__":
    run(sys.argv[1])
