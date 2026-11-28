"""Story #21: settlement history and proof files, end to end.

Also checks the recurring-expense id fix (migration 012): deleting a schedule must not make the
next new schedule's first occurrence disappear.
"""

import json
import socket
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from receipts_integration import (  # noqa: E402
    JPEG, PDF, PNG, STORED_NAME, add_member, create_expense, create_group, expect_error,
    register, request, send, start, upload, upload_file,
)


def settle(base, token, group_id, from_id, to_id, cents):
    status, body = request(base, "POST", f"/api/v1/groups/{group_id}/settlements", {
        "from_user_id": from_id, "to_user_id": to_id, "amount_cents": cents,
    }, token)
    assert status == 201, (status, body)
    assert body["has_proof"] is False, body
    return body


def history(base, token, group_id):
    status, body = request(base, "GET", f"/api/v1/groups/{group_id}/settlements", token=token)
    assert status == 200, (status, body)
    assert body["group_id"] == group_id, body
    return body["items"]


def check_settlement_history_and_proof(base, uploads):
    payer = register(base, "Payer Person", "payer@example.com", "payer")
    friend = register(base, "Friend Person", "friend@example.com", "friend")
    outsider = register(base, "Outsider", "outsider@example.com", "outsider")
    payer_id, friend_id = payer["user"]["id"], friend["user"]["id"]
    group = create_group(base, payer["token"], "Flat")
    add_member(base, payer["token"], group["id"], "friend")
    other_group = create_group(base, outsider["token"], "Elsewhere")
    create_expense(base, payer["token"], group["id"], payer_id)

    # Empty history, then outsiders and missing tokens are refused.
    assert history(base, friend["token"], group["id"]) == []
    status, _, raw = send(base, "GET", f"/api/v1/groups/{group['id']}/settlements")
    assert status == 401 and json.loads(raw)["error"]["code"] == "missing_token"
    status, body = request(base, "GET", f"/api/v1/groups/{group['id']}/settlements",
                           token=outsider["token"])
    assert status == 403 and body["error"]["code"] == "not_group_member", body

    first = settle(base, friend["token"], group["id"], friend_id, payer_id, 1500)
    second = settle(base, payer["token"], group["id"], payer_id, friend_id, 200)

    # Newest first, with both people's names and no proof yet.
    items = history(base, payer["token"], group["id"])
    assert [item["id"] for item in items] == [second["id"], first["id"]], items
    assert set(items[1]) == {
        "id", "group_id", "from_user_id", "to_user_id", "amount_cents", "created_at", "has_proof",
        "from_name", "from_username", "to_name", "to_username",
    }, items[1]
    assert items[1]["from_name"] == "Friend Person" and items[1]["to_username"] == "payer"
    assert items[1]["amount_cents"] == 1500 and items[1]["has_proof"] is False
    assert history(base, outsider["token"], other_group["id"]) == []

    proof_route = f"/api/v1/groups/{group['id']}/settlements/{first['id']}/proof"

    # No proof yet; only members can look, and only within the right group.
    status, _, raw = send(base, "GET", proof_route, token=payer["token"])
    assert status == 404 and json.loads(raw)["error"]["code"] == "proof_not_found"
    expect_error(upload_file(base, proof_route, outsider["token"], "p.png", "image/png", PNG),
                 403, "not_group_member")
    expect_error(upload_file(base,
                             f"/api/v1/groups/{other_group['id']}/settlements/{first['id']}/proof",
                             outsider["token"], "p.png", "image/png", PNG),
                 404, "settlement_not_found")
    expect_error(upload_file(base, f"/api/v1/groups/{group['id']}/settlements/999999/proof",
                             friend["token"], "p.png", "image/png", PNG),
                 404, "settlement_not_found")

    # Only the person who paid may attach it, and the same file rules as receipts apply.
    expect_error(upload_file(base, proof_route, payer["token"], "p.png", "image/png", PNG),
                 422, "sender_mismatch")
    expect_error(upload_file(base, proof_route, friend["token"], "p.gif", "image/gif", b"GIF89a"),
                 415, "unsupported_receipt_type")
    expect_error(upload_file(base, proof_route, friend["token"], "p.png", "image/png", b"not a png"),
                 400, "receipt_content_mismatch")
    expect_error(upload_file(base, proof_route, friend["token"], "p.png", "image/png", b""),
                 400, "empty_file")
    expect_error(upload(base, proof_route, friend["token"], [("proof", "p.png", "image/png", PNG)]),
                 400, "invalid_file_field")

    status, body = upload_file(base, proof_route, friend["token"], "transfer.png", "image/png", PNG)
    assert status == 201, (status, body)
    assert body == {"group_id": group["id"], "settlement_id": first["id"],
                    "content_type": "image/png", "size_bytes": len(PNG)}, body
    stored = [path.name for path in uploads.iterdir() if not path.name.startswith(".")]
    assert len(stored) == 1 and STORED_NAME.match(stored[0]), stored

    # Both members can see it; the history says it has proof.
    for token in (payer["token"], friend["token"]):
        status, headers, raw = send(base, "GET", proof_route, token=token)
        assert status == 200 and raw == PNG
        assert headers["Content-Type"].startswith("image/png")
        assert f'settlement-{first["id"]}-proof.png' in headers["Content-Disposition"]
        assert headers["X-Content-Type-Options"] == "nosniff"
    items = history(base, payer["token"], group["id"])
    assert [item["has_proof"] for item in items] == [False, True], items

    # Replacing the proof removes the old file; JPEG and PDF are accepted too.
    status, body = upload_file(base, proof_route, friend["token"], "transfer.jpg", "image/jpeg", JPEG)
    assert status == 201 and body["content_type"] == "image/jpeg", body
    stored = [path.name for path in uploads.iterdir() if not path.name.startswith(".")]
    assert len(stored) == 1 and stored[0].endswith(".jpg"), stored
    status, _, raw = send(base, "GET", proof_route, token=payer["token"])
    assert status == 200 and raw == JPEG
    second_route = f"/api/v1/groups/{group['id']}/settlements/{second['id']}/proof"
    status, body = upload_file(base, second_route, payer["token"], "r.pdf", "application/pdf", PDF)
    assert status == 201, (status, body)

    # Balances are untouched by proof uploads.
    status, balances = request(base, "GET", f"/api/v1/groups/{group['id']}/balances",
                               token=payer["token"])
    assert status == 200, balances
    nets = {item["user_id"]: item["net_cents"] for item in balances["items"]}
    assert nets == {payer_id: 100 - 100 - 1500 + 200, friend_id: 1500 - 200}, nets


def check_recurring_ids_are_not_reused(base):
    today = datetime.now(timezone.utc).strftime("%Y-%m-%d")
    first = register(base, "Biller One", "biller1@example.com", "biller1")
    second = register(base, "Biller Two", "biller2@example.com", "biller2")
    bill = {"title": "Phone", "category": "utilities", "amount_cents": 5500,
            "frequency": "monthly", "start_date": today}

    def posted(token):
        status, body = request(base, "GET", "/api/v1/personal-expenses", token=token)
        assert status == 200, body
        return [item for item in body["items"] if item.get("source_type") == "recurring"]

    status, created = request(base, "POST", "/api/v1/recurring-expenses", bill, first["token"])
    assert status == 201, created
    assert len(posted(first["token"])) == 1
    status, _, _ = send(base, "DELETE", f"/api/v1/recurring-expenses/{created['id']}",
                        token=first["token"])
    assert status == 204

    # The next schedules, for another user and for the same one, still post today.
    for account in (second, first):
        status, again = request(base, "POST", "/api/v1/recurring-expenses", bill, account["token"])
        assert status == 201, again
        assert again["id"] > created["id"], (again, created)
    assert len(posted(second["token"])) == 1, posted(second["token"])
    assert len(posted(first["token"])) == 2, posted(first["token"])


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-settlement-proof-") as raw_dir:
        directory = Path(raw_dir)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            check_settlement_history_and_proof(base, directory / "uploads")
            check_recurring_ids_are_not_reused(base)
        finally:
            process.terminate()
            process.wait(timeout=10)
    print("settlement proof integration tests passed")


if __name__ == "__main__":
    run(sys.argv[1])
