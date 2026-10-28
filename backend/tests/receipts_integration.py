"""End-to-end checks for authenticated receipt upload and download routes."""

import json
import os
import re
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
import uuid
from pathlib import Path


SECRET = "test-only-secret-0123456789abcdef0123456789abcdef"
MAX_BYTES = 5 * 1024 * 1024
PNG = b"\x89PNG\r\n\x1a\n" + b"png-body"
JPEG = b"\xff\xd8\xff\xe0" + b"jpeg-body"
PDF = b"%PDF-1.7\nbody"
STORED_NAME = re.compile(r"^[0-9a-f]{32}\.(jpg|png|pdf)$")


def send(base, method, route, body=None, headers=None, token=None):
    """Returns (status, headers, raw bytes) for any response."""
    headers = dict(headers or {})
    if token:
        headers["Authorization"] = f"Bearer {token}"
    call = urllib.request.Request(base + route, body, headers, method=method)
    try:
        with urllib.request.urlopen(call, timeout=10) as response:
            return response.status, response.headers, response.read()
    except urllib.error.HTTPError as error:
        return error.code, error.headers, error.read()


def request(base, method, route, body=None, token=None):
    headers = {}
    payload = None
    if body is not None:
        headers["Content-Type"] = "application/json"
        payload = json.dumps(body).encode()
    status, _, raw = send(base, method, route, payload, headers, token)
    return status, json.loads(raw)


def multipart(parts):
    """parts: list of (field, filename or None, content_type or None, bytes)."""
    boundary = uuid.uuid4().hex
    body = b""
    for field, filename, content_type, content in parts:
        body += f"--{boundary}\r\n".encode()
        disposition = f'Content-Disposition: form-data; name="{field}"'
        if filename is not None:
            disposition += f'; filename="{filename}"'
        body += disposition.encode() + b"\r\n"
        if content_type:
            body += f"Content-Type: {content_type}\r\n".encode()
        body += b"\r\n" + content + b"\r\n"
    body += f"--{boundary}--\r\n".encode()
    return body, {"Content-Type": f"multipart/form-data; boundary={boundary}"}


def upload(base, route, token, parts):
    body, headers = multipart(parts)
    status, _, raw = send(base, "POST", route, body, headers, token)
    return status, json.loads(raw)


def upload_file(base, route, token, filename, content_type, content):
    return upload(base, route, token, [("file", filename, content_type, content)])


def expect_error(result, wanted_status, code):
    status, body = result
    assert status == wanted_status, (status, body)
    assert body["error"]["code"] == code, body


def register(base, name, email, username):
    status, body = request(base, "POST", "/api/v1/auth/register", {
        "name": name,
        "email": email,
        "username": username,
        "password": "strong test password",
    })
    assert status == 201, (status, body)
    return body


def create_group(base, token, name):
    status, body = request(base, "POST", "/api/v1/groups", {"name": name}, token)
    assert status == 201, (status, body)
    return body


def add_member(base, token, group_id, username):
    status, body = request(
        base, "POST", f"/api/v1/groups/{group_id}/members", {"username": username}, token
    )
    assert status == 201, (status, body)


def create_expense(base, token, group_id, payer_id):
    status, body = request(base, "POST", f"/api/v1/groups/{group_id}/expenses", {
        "title": "Receipt test",
        "amount_cents": 100,
        "paid_by_user_id": payer_id,
        "splits": [{"user_id": payer_id, "share_amount_cents": 100}],
    }, token)
    assert status == 201, (status, body)
    return body


def start(server, directory, port):
    environment = os.environ.copy()
    environment.update({
        "MONEYMATE_DB_PATH": str(directory / "data.sqlite3"),
        "MONEYMATE_UPLOAD_DIR": str(directory / "uploads"),
        "MONEYMATE_JWT_SECRET": SECRET,
        "MONEYMATE_PORT": str(port),
    })
    # Drogon keeps its own request-body cache under ./uploads, so run it elsewhere.
    work_dir = directory / "work"
    work_dir.mkdir()
    process = subprocess.Popen(
        [server], env=environment, cwd=work_dir,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )
    base = f"http://127.0.0.1:{port}"
    for _ in range(100):
        if process.poll() is not None:
            raise AssertionError("server exited during startup")
        try:
            if request(base, "GET", "/health") == (200, {"status": "ok"}):
                return process, base
        except (urllib.error.URLError, TimeoutError):
            pass
        time.sleep(0.1)
    raise AssertionError("server never became healthy")


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-receipts-integration-") as raw_dir:
        directory = Path(raw_dir)
        uploads = directory / "uploads"
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            owner = register(base, "Owner", "owner@example.com", "owner")
            member = register(base, "Member", "member@example.com", "member")
            outsider = register(base, "Outsider", "outsider@example.com", "outsider")
            owner_token = owner["token"]
            member_token = member["token"]
            outsider_token = outsider["token"]

            group = create_group(base, owner_token, "Trip")
            add_member(base, owner_token, group["id"], "member")
            other_group = create_group(base, outsider_token, "Other")
            expense = create_expense(base, owner_token, group["id"], owner["user"]["id"])
            second = create_expense(base, owner_token, group["id"], owner["user"]["id"])
            other_expense = create_expense(base, outsider_token, other_group["id"],
                                           outsider["user"]["id"])

            route = f"/api/v1/groups/{group['id']}/expenses/{expense['id']}/receipt"
            second_route = f"/api/v1/groups/{group['id']}/expenses/{second['id']}/receipt"
            mismatch_route = (f"/api/v1/groups/{group['id']}/expenses/"
                              f"{other_expense['id']}/receipt")

            # Authentication, membership, and expense/group scoping.
            body, headers = multipart([("file", "a.png", "image/png", PNG)])
            status, _, raw = send(base, "POST", route, body, headers)
            assert status == 401 and json.loads(raw)["error"]["code"] == "missing_token"
            status, _, raw = send(base, "GET", route)
            assert status == 401 and json.loads(raw)["error"]["code"] == "missing_token"
            expect_error(upload_file(base, route, outsider_token, "a.png", "image/png", PNG),
                         403, "not_group_member")
            expect_error(upload_file(base, mismatch_route, owner_token, "a.png", "image/png", PNG),
                         404, "expense_not_found")
            expect_error(upload_file(base, f"/api/v1/groups/{group['id']}/expenses/999999/receipt",
                                     owner_token, "a.png", "image/png", PNG),
                         404, "expense_not_found")
            status, _, raw = send(base, "GET", route, token=member_token)
            assert status == 404 and json.loads(raw)["error"]["code"] == "receipt_not_found"

            # Upload validation.
            status, _, raw = send(base, "POST", route, b"{}",
                                  {"Content-Type": "application/json"}, owner_token)
            assert status == 400 and json.loads(raw)["error"]["code"] == "invalid_multipart"
            expect_error(upload(base, route, owner_token, [("note", None, None, b"hi")]),
                         400, "missing_file")
            expect_error(upload(base, route, owner_token, [
                ("file", "a.png", "image/png", PNG), ("file", "b.png", "image/png", PNG)
            ]), 400, "too_many_files")
            expect_error(upload(base, route, owner_token, [("receipt", "a.png", "image/png", PNG)]),
                         400, "invalid_file_field")
            expect_error(upload_file(base, route, owner_token, "a.png", "image/png", b""),
                         400, "empty_file")
            expect_error(upload_file(base, route, owner_token, "a.gif", "image/gif", b"GIF89a"),
                         415, "unsupported_receipt_type")
            expect_error(upload_file(base, route, owner_token, "a.png", None, PNG),
                         415, "unsupported_receipt_type")
            expect_error(upload_file(base, route, owner_token, "a.jpg", "image/png", PNG),
                         400, "receipt_extension_mismatch")
            expect_error(upload_file(base, route, owner_token, "a.png", "image/png", JPEG),
                         400, "receipt_content_mismatch")
            oversized = PNG + b"x" * MAX_BYTES
            expect_error(upload_file(base, route, owner_token, "big.png", "image/png", oversized),
                         413, "receipt_too_large")
            assert not uploads.exists() or not any(uploads.iterdir()), "rejected uploads left files"

            # Round trip. The response never exposes where the file is stored.
            status, created = upload_file(base, route, member_token, "lunch.png", "image/png", PNG)
            assert status == 201, (status, created)
            assert created == {
                "group_id": group["id"], "expense_id": expense["id"],
                "content_type": "image/png", "size_bytes": len(PNG),
            }, created
            stored = [path.name for path in uploads.iterdir()]
            assert len(stored) == 1 and STORED_NAME.match(stored[0]), stored
            assert stored[0] not in json.dumps(created) and str(uploads) not in json.dumps(created)

            status, headers, raw = send(base, "GET", route, token=owner_token)
            assert status == 200 and raw == PNG, status
            assert headers["Content-Type"].startswith("image/png"), headers["Content-Type"]
            assert headers["X-Content-Type-Options"] == "nosniff"
            assert f'filename="receipt-{expense["id"]}.png"' in headers["Content-Disposition"]
            assert str(uploads) not in str(headers) and stored[0] not in str(headers)
            status, _, raw = send(base, "GET", route, token=outsider_token)
            assert status == 403 and json.loads(raw)["error"]["code"] == "not_group_member"
            status, _, raw = send(base, "GET", mismatch_route, token=owner_token)
            assert status == 404 and json.loads(raw)["error"]["code"] == "expense_not_found"

            # Replacing a receipt removes the old file; JPEG and PDF also round trip.
            status, _ = upload_file(base, route, owner_token, "photo.JPEG", "image/jpeg", JPEG)
            assert status == 201
            stored = [path.name for path in uploads.iterdir()]
            assert len(stored) == 1 and stored[0].endswith(".jpg"), stored
            status, headers, raw = send(base, "GET", route, token=member_token)
            assert status == 200 and raw == JPEG and headers["Content-Type"].startswith("image/jpeg")
            status, _ = upload_file(base, second_route, owner_token, "bill.pdf",
                                    "application/pdf", PDF)
            assert status == 201
            status, headers, raw = send(base, "GET", second_route, token=member_token)
            assert status == 200 and raw == PDF
            assert headers["Content-Type"].startswith("application/pdf")

            # Hostile client filenames are ignored; nothing is written outside the root.
            for name in ("../../escape.png", "/tmp/escape.png", "..%2F..%2Fescape.png",
                         "..\\..\\escape.png"):
                status, body = upload_file(base, second_route, owner_token, name, "image/png", PNG)
                assert status == 201, (name, status, body)
            assert not (directory / "escape.png").exists()
            assert all(STORED_NAME.match(path.name) for path in uploads.iterdir())
            assert len(list(uploads.iterdir())) == 2

            # Encoded traversal in the URL itself never reaches another route's data.
            status, _, _ = send(base, "GET",
                                f"/api/v1/groups/{group['id']}/expenses/%2e%2e%2f{expense['id']}/receipt",
                                token=owner_token)
            assert status in (400, 404), status
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
