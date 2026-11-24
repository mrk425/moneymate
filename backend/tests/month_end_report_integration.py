import socket
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path

from personal_expenses_integration import expect_error, register, request, start, stop

ROUTE = "/api/v1/reports/month-end"
KEYS = {"month", "income_cents", "spent_cents", "net_cents", "previous_month_spent_cents",
        "spending_by_category", "budgets", "groups"}
GROUP_KEYS = {"group_id", "name", "expense_count", "group_spent_cents", "your_share_cents",
              "settlements_paid_cents", "settlements_received_cents", "net_cents"}

def created(result):
    status, body = result
    assert status == 201, (status, body)
    return body

def report(base, token, month=None):
    status, body = request(base, "GET", ROUTE + (f"?month={month}" if month else ""), token=token)
    assert status == 200, (status, body)
    assert set(body) == KEYS, body
    for group in body["groups"]:
        assert set(group) == GROUP_KEYS, group
    return body

def run(server):
    now = datetime.now(timezone.utc)
    month, today = now.strftime("%Y-%m"), now.strftime("%Y-%m-%d")
    with tempfile.TemporaryDirectory(prefix="moneymate-month-end-integration-") as raw_dir:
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

            expect_error(request(base, "GET", ROUTE), 401, "missing_token")
            for bad in ("2026-13", "2026-1", "november"):
                expect_error(request(base, "GET", f"{ROUTE}?month={bad}", token=ana_token), 400, "invalid_month")

            empty = report(base, ana_token)
            assert empty["month"] == month and empty["spent_cents"] == 0, empty
            assert empty["spending_by_category"] == [] and empty["budgets"] == [] and empty["groups"] == [], empty

            group = created(request(base, "POST", "/api/v1/groups", {"name": "Apartment"}, ana_token))
            created(request(base, "POST", f"/api/v1/groups/{group['id']}/members", {"username": "ben"}, ana_token))
            created(request(base, "POST", f"/api/v1/groups/{group['id']}/expenses", {
                "title": "Groceries", "amount_cents": 6000, "paid_by_user_id": ben_id,
                "splits": [{"user_id": ana_id, "share_amount_cents": 3000},
                           {"user_id": ben_id, "share_amount_cents": 3000}],
            }, ben_token))
            budget = created(request(base, "POST", "/api/v1/budgets", {"name": "Monthly plan", "categories": [
                {"category": "groceries", "planned_amount_cents": 25000},
                {"category": "other", "planned_amount_cents": 5000},
            ]}, ana_token))
            for entry in ({"title": "Lunch", "category": "dining", "amount_cents": 1200, "date": today},
                          {"title": "Costco", "category": "groceries", "amount_cents": 3000, "date": today,
                           "budget_id": budget["id"]},
                          {"type": "income", "title": "Part-time job", "category": "income",
                           "amount_cents": 50000, "date": today}):
                created(request(base, "POST", "/api/v1/personal-expenses", entry, ana_token))
            created(request(base, "POST", f"/api/v1/groups/{group['id']}/settlements", {
                "from_user_id": ana_id, "to_user_id": ben_id, "amount_cents": 1500, "category": "dining",
            }, ana_token))

            summary = report(base, ana_token, month)
            assert (summary["income_cents"], summary["spent_cents"], summary["net_cents"]) == (50000, 7200, 42800), summary
            assert summary["spending_by_category"] == [{"category": "groceries", "amount_cents": 3000},
                                                       {"category": "other", "amount_cents": 3000},
                                                       {"category": "dining", "amount_cents": 1200}], summary

            status, dashboard = request(base, "GET", f"/api/v1/dashboard?month={month}", token=ana_token)
            assert status == 200 and dashboard["total_spent_cents"] == summary["spent_cents"], dashboard

            status, budget_report = request(
                base, "GET", f"/api/v1/reports/{month[:4]}/{int(month[5:])}?budget_id={budget['id']}", token=ana_token)
            assert status == 200 and summary["budgets"] == [budget_report], (summary["budgets"], budget_report)

            status, balances = request(base, "GET", f"/api/v1/groups/{group['id']}/balances", token=ana_token)
            ana_net = next(item["net_cents"] for item in balances["items"] if item["user_id"] == ana_id)
            assert summary["groups"] == [{
                "group_id": group["id"], "name": "Apartment", "expense_count": 1, "group_spent_cents": 6000,
                "your_share_cents": 3000, "settlements_paid_cents": 1500, "settlements_received_cents": 0,
                "net_cents": ana_net,
            }], summary["groups"]

            ben_summary = report(base, ben_token, month)
            assert ben_summary["spent_cents"] == 3000 and ben_summary["budgets"] == [], ben_summary
            assert ben_summary["groups"][0]["settlements_received_cents"] == 1500, ben_summary

            past = report(base, ana_token, "2000-01")
            assert past["spent_cents"] == 0 and past["groups"][0]["expense_count"] == 0, past
        finally:
            stop(process)

if __name__ == "__main__":
    run(sys.argv[1])
