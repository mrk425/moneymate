"""End-to-end checks for settlement history and the optional proof photo (story #21)."""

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


def create_settlement(base, token, group_id, from_id, to_id, cents):
    status, body = request(base, "POST", f"/api/v1/groups/{group_id}/settlements", {
        "from_user_id": from_id,
        "to_user_id": to_id,
        "amount_cents": cents,
    }, token)
    assert status == 201, (status, body)
    return body


def run(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-settlement-proof-") as raw_dir:
        directory = Path(raw_dir)
        proofs_dir = directory / "uploads" / "settlement-proofs"
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        process, base = start(server, directory, port)
        try:
            owner = register(base, "Owner", "owner@example.com", "owner")
            member = register(base, "Member", "member@example.com", "member")
            outsider = register(base, "Outsider", "outsider@example.com", "outsider")
            owner_token, member_token = owner["token"], member["token"]
            outsider_token = outsider["token"]
            owner_id, member_id = owner["user"]["id"], member["user"]["id"]

            group = create_group(base, owner_token, "Trip")
            add_member(base, owner_token, group["id"], "member")
            other_group = create_group(base, outsider_token, "Other")

            paid = create_settlement(base, owner_token, group["id"], owner_id, member_id, 500)
            unpaid = create_settlement(base, member_token, group["id"], member_id, owner_id, 250)
            elsewhere = create_settlement(base, outsider_token, other_group["id"],
                                          outsider["user"]["id"], outsider["user"]["id"], 100)

            history = f"/api/v1/groups/{group['id']}/settlements"
            route = f"{history}/{paid['id']}/proof"
            unpaid_route = f"{history}/{unpaid['id']}/proof"
            mismatch_route = f"{history}/{elsewhere['id']}/proof"

            # ---- history -------------------------------------------------------------
            status, listed = request(base, "GET", history, token=member_token)
            assert status == 200, (status, listed)
            assert [item["id"] for item in listed["items"]] == [unpaid["id"], paid["id"]], listed
            assert all(item["has_proof"] is False for item in listed["items"]), listed

            status, paged = request(base, "GET", history + "?page=2&page_size=1", token=owner_token)
            assert status == 200 and len(paged["items"]) == 1, (status, paged)
            expect_error(request(base, "GET", history, token=outsider_token), 403, "not_group_member")
            expect_error(request(base, "GET", history + "?page=0", token=owner_token),
                         400, "invalid_pagination")

            # Unauthenticated requests never reach the handler.
            status, _, _ = send(base, "GET", history)
            assert status == 401, status

            # ---- proof upload --------------------------------------------------------
            body_bytes, headers = multipart([("file", "a.png", "image/png", PNG)])
            status, _, _ = send(base, "POST", route, body_bytes, headers)
            assert status == 401, status

            # Only the member who paid may attach a proof.
            expect_error(upload_file(base, route, member_token, "a.png", "image/png", PNG),
                         403, "not_settlement_sender")
            expect_error(upload_file(base, route, outsider_token, "a.png", "image/png", PNG),
                         403, "not_group_member")
            expect_error(upload_file(base, mismatch_route, owner_token, "a.png", "image/png", PNG),
                         404, "settlement_not_found")

            status, uploaded = upload_file(base, route, owner_token, "paid.png", "image/png", PNG)
            assert status == 201, (status, uploaded)
            assert uploaded["content_type"] == "image/png", uploaded
            assert uploaded["size_bytes"] == len(PNG), uploaded
            assert all(STORED_NAME.match(path.name) for path in proofs_dir.iterdir()), \
                sorted(path.name for path in proofs_dir.iterdir())

            # ---- proof download ------------------------------------------------------
            status, download_headers, raw = send(base, "GET", route, token=member_token)
            assert status == 200 and raw == PNG, status
            assert download_headers["Content-Type"].startswith("image/png"), download_headers
            assert "attachment" in download_headers["Content-Disposition"], download_headers
            assert download_headers["X-Content-Type-Options"] == "nosniff", download_headers

            status, _, _ = send(base, "GET", route, token=outsider_token)
            assert status == 403, status
            expect_error(request(base, "GET", unpaid_route, token=owner_token),
                         404, "proof_not_found")

            # The history now reports the proof without exposing the stored filename.
            status, listed = request(base, "GET", history, token=member_token)
            assert status == 200, (status, listed)
            by_id = {item["id"]: item for item in listed["items"]}
            assert by_id[paid["id"]]["has_proof"] is True, listed
            assert by_id[unpaid["id"]]["has_proof"] is False, listed
            assert not STORED_NAME.search(json.dumps(listed)), listed

            # ---- validation ----------------------------------------------------------
            expect_error(upload_file(base, route, owner_token, "a.png", "image/png", b""),
                         400, "empty_file")
            expect_error(upload_file(base, route, owner_token, "a.gif", "image/gif", b"GIF89a"),
                         415, "unsupported_proof_type")
            expect_error(upload_file(base, route, owner_token, "a.jpg", "image/png", PNG),
                         400, "proof_extension_mismatch")
            expect_error(upload_file(base, route, owner_token, "a.png", "image/png", JPEG),
                         400, "proof_content_mismatch")
            expect_error(upload(base, route, owner_token, [("wrong", "a.png", "image/png", PNG)]),
                         400, "invalid_file_field")

            # ---- replacement ---------------------------------------------------------
            status, _ = upload_file(base, route, owner_token, "scan.pdf", "application/pdf", PDF)
            assert status == 201, status
            status, _, raw = send(base, "GET", route, token=owner_token)
            assert status == 200 and raw == PDF, status
            # The replaced file is gone: one settlement keeps exactly one proof on disk.
            assert len(list(proofs_dir.iterdir())) == 1, \
                sorted(path.name for path in proofs_dir.iterdir())

            # Encoded traversal in the URL never reaches another settlement's proof.
            status, _, _ = send(base, "GET",
                                f"{history}/%2e%2e%2f{elsewhere['id']}/proof", token=owner_token)
            assert status in (400, 404), status
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    run(sys.argv[1])
