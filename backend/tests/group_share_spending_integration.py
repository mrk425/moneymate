"""Group shares appear once in personal spending and matching budget reports."""

import socket
import sqlite3
import sys
import tempfile
from datetime import datetime, timedelta, timezone
from pathlib import Path

from reports_integration import register, request, start


def created(base, route, payload, token):
    status, body = request(base, "POST", route, payload, token)
    assert status == 201, (route, status, body)
    return body


def get(base, route, token):
    status, body = request(base, "GET", route, token=token)
    assert status == 200, (route, status, body)
    return body


def expect_error(base, method, route, token, code, payload=None, status=422):
    result = request(base, method, route, payload, token)
    assert result[0] == status and result[1]["error"]["code"] == code, result


def report(base, token, budget_id, month, week_start, weekly=False):
    route = (f"/api/v1/reports/weekly?budget_id={budget_id}&week_start={week_start}"
             if weekly else
             f"/api/v1/reports/{month[:4]}/{int(month[5:])}?budget_id={budget_id}")
    return get(base, route, token)


def category_actual(result, category):
    return next(item["actual_amount_cents"] for item in result["categories"]
                if item["category"] == category)


def entries(base, token):
    return get(base, "/api/v1/personal-expenses", token)["items"]


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-group-share-") as raw:
        directory = Path(raw)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            users = [register(base, name, f"{name.lower()}@example.com", name.lower())
                     for name in ("Alice", "Bob", "Carol")]
            alice, bob, carol = (user["token"] for user in users)
            alice_id, bob_id, carol_id = (user["user"]["id"] for user in users)
            group = created(base, "/api/v1/groups", {"name": "Apartment"}, alice)
            group_route = f"/api/v1/groups/{group['id']}/expenses"
            for name in ("bob", "carol"):
                created(base, f"/api/v1/groups/{group['id']}/members", {"username": name}, alice)

            categories = [{"category": category, "planned_amount_cents": 5000}
                          for category in ("dining", "groceries", "entertainment", "other")]
            budgets = {}
            for user_name, token in (("alice", alice), ("bob", bob)):
                for frequency in ("monthly", "weekly"):
                    budgets[user_name, frequency] = created(base, "/api/v1/budgets", {
                        "name": f"{user_name} {frequency}", "frequency": frequency,
                        "categories": categories,
                    }, token)["id"]

            today = datetime.now(timezone.utc).date()
            month = today.strftime("%Y-%m")
            week_start = (today - timedelta(days=today.weekday())).isoformat()
            expense = created(base, group_route, {
                "title": "Dinner", "category": "dining", "amount_cents": 9000,
                "paid_by_user_id": alice_id,
                "splits": [{"user_id": user_id, "share_amount_cents": 3000}
                           for user_id in (alice_id, bob_id, carol_id)],
            }, alice)
            assert expense["category"] == "dining", expense
            for token in (alice, bob, carol):
                share = entries(base, token)
                assert len(share) == 1 and share[0]["source_type"] == "group_share", share
                assert share[0]["amount_cents"] == 3000 and share[0]["date"] == today.isoformat(), share
                assert get(base, "/api/v1/dashboard", token)["total_spent_cents"] == 3000
            for user_name, token in (("alice", alice), ("bob", bob)):
                for frequency in ("monthly", "weekly"):
                    budget_id = budgets[user_name, frequency]
                    result = report(base, token, budget_id, month, week_start,
                                    weekly=frequency == "weekly")
                    assert category_actual(result, "dining") == 3000, result
                    filtered = get(base, f"/api/v1/personal-expenses?budget_id={budget_id}", token)
                    assert len(filtered["items"]) == 1 and filtered["items"][0]["budget_id"] is None

            bob_share = entries(base, bob)[0]
            share_route = f"/api/v1/personal-expenses/{bob_share['id']}"
            expect_error(base, "PUT", share_route + "/budget", alice,
                         "expense_not_found", {"category": "groceries", "budget_id": None}, 404)
            expect_error(base, "PUT", share_route + "/budget", bob,
                         "group_share_auto_budgeted",
                         {"category": "groceries", "budget_id": budgets["bob", "monthly"]})
            expect_error(base, "DELETE", share_route, bob, "group_share_immutable")
            status, changed = request(base, "PUT", share_route + "/budget",
                                      {"category": "groceries", "budget_id": None}, bob)
            assert status == 200 and changed["category"] == "groceries", (status, changed)

            edited = {
                "title": "Dinner updated", "category": "entertainment", "amount_cents": 9000,
                "paid_by_user_id": alice_id,
                "splits": [{"user_id": alice_id, "share_amount_cents": 4000},
                           {"user_id": bob_id, "share_amount_cents": 5000}],
            }
            status, updated = request(base, "PUT", f"{group_route}/{expense['id']}", edited, alice)
            assert status == 200 and updated["category"] == "entertainment", (status, updated)
            assert entries(base, alice)[0]["category"] == "entertainment"
            assert entries(base, bob)[0]["category"] == "groceries"
            assert entries(base, alice)[0]["amount_cents"] == 4000
            assert entries(base, bob)[0]["amount_cents"] == 5000
            assert entries(base, bob)[0]["title"] == "Dinner updated"
            assert entries(base, carol) == []
            expect_error(base, "PUT", share_route, bob, "group_share_immutable", {
                "title": "Changed", "category": "groceries", "amount_cents": 1,
                "date": today.isoformat(), "type": "expense"})
            for user_name, token, category, amount in (("alice", alice, "entertainment", 4000),
                                                       ("bob", bob, "groceries", 5000)):
                for frequency in ("monthly", "weekly"):
                    result = report(base, token, budgets[user_name, frequency], month, week_start,
                                    weekly=frequency == "weekly")
                    assert category_actual(result, category) == amount, result
            edited.pop("category")
            status, preserved = request(base, "PUT", f"{group_route}/{expense['id']}", edited, alice)
            assert status == 200 and preserved["category"] == "entertainment", (status, preserved)

            before = (entries(base, alice), entries(base, bob),
                      get(base, "/api/v1/dashboard", bob)["total_spent_cents"])
            created(base, f"/api/v1/groups/{group['id']}/settlements", {
                "from_user_id": bob_id, "to_user_id": alice_id, "amount_cents": 5000,
            }, bob)
            after = (entries(base, alice), entries(base, bob),
                     get(base, "/api/v1/dashboard", bob)["total_spent_cents"])
            assert after == before, (before, after)
            prior_week = (today - timedelta(days=today.weekday() + 7)).isoformat()
            assert report(base, bob, budgets["bob", "weekly"], month, prior_week, True)["totals"]["actual_amount_cents"] == 0

            # A migrated expense has tracks_personal_shares=0; edits do not backfill it.
            with sqlite3.connect(directory / "data.sqlite3") as db:
                db.execute("INSERT INTO expenses(group_id,paid_by,title,amount_cents,created_at) "
                           "VALUES (?,?,?,?,'2026-01-01T00:00:00Z')",
                           (group["id"], alice_id, "Legacy dinner", 2000))
                legacy_id = db.execute("SELECT last_insert_rowid()").fetchone()[0]
                for user_id in (alice_id, bob_id):
                    db.execute("INSERT INTO expense_splits(expense_id,user_id,share_amount_cents) "
                               "VALUES (?,?,1000)", (legacy_id, user_id))
            legacy_edit = dict(edited, title="Legacy edited", amount_cents=2000,
                               splits=[{"user_id": alice_id, "share_amount_cents": 1000},
                                       {"user_id": bob_id, "share_amount_cents": 1000}])
            status, legacy_result = request(base, "PUT", f"{group_route}/{legacy_id}",
                                            legacy_edit, alice)
            assert status == 200 and legacy_result["category"] == "other", (status, legacy_result)
            with sqlite3.connect(directory / "data.sqlite3") as db:
                assert db.execute("SELECT tracks_personal_shares FROM expenses WHERE id=?",
                                  (legacy_id,)).fetchone() == (0,)
                assert db.execute("SELECT count(*) FROM user_expenses WHERE source_group_expense_id=?",
                                  (legacy_id,)).fetchone() == (0,)
            created(base, f"/api/v1/groups/{group['id']}/settlements", {
                "from_user_id": bob_id, "to_user_id": alice_id, "amount_cents": 1000,
            }, bob)
            assert entries(base, bob) == before[1]
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
