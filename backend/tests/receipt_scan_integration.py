"""End-to-end checks for POST /api/v1/receipts/scan.

usage: receipt_scan_integration.py <server> [paddle_ocr_dir]

Always checks validation, the 503 path (no OCR worker available) and that scratch files
are deleted. When paddle_ocr_dir has a .venv_paddleocr (as in the Docker image), it also
scans the sample receipt for real, kills the worker, and checks the retry respawns it.
"""

import json
import os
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
ROUTE = "/api/v1/receipts/scan"
MAX_BYTES = 5 * 1024 * 1024
UNAVAILABLE = ("Receipt scanning is temporarily unavailable (the scanner is under heavy load). "
               "Please try again in a moment, or add items manually below.")


def send(base, method, route, body=None, headers=None, token=None, timeout=10):
    headers = dict(headers or {})
    if token:
        headers["Authorization"] = f"Bearer {token}"
    call = urllib.request.Request(base + route, body, headers, method=method)
    try:
        with urllib.request.urlopen(call, timeout=timeout) as response:
            return response.status, response.read()
    except urllib.error.HTTPError as error:
        return error.code, error.read()


def request(base, method, route, body=None, token=None):
    headers = {}
    payload = None
    if body is not None:
        headers["Content-Type"] = "application/json"
        payload = json.dumps(body).encode()
    status, raw = send(base, method, route, payload, headers, token)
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


def scan(base, token, parts, timeout=10):
    body, headers = multipart(parts)
    status, raw = send(base, "POST", ROUTE, body, headers, token, timeout)
    return status, raw


def expect_error(result, wanted_status, code, message=None):
    status, raw = result
    body = json.loads(raw)
    assert status == wanted_status, (status, body)
    assert body["error"]["code"] == code, body
    if message is not None:
        assert body["error"]["message"] == message, body


def start(server, directory, port, paddle_ocr_dir):
    environment = os.environ.copy()
    environment.pop("PADDLE_OCR_PYTHON", None)
    environment.update({
        "MONEYMATE_DB_PATH": str(directory / "data.sqlite3"),
        "MONEYMATE_UPLOAD_DIR": str(directory / "uploads"),
        "MONEYMATE_SCAN_DIR": str(directory / "scans"),
        "MONEYMATE_PADDLE_OCR_DIR": str(paddle_ocr_dir),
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


def free_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def register(base):
    status, body = request(base, "POST", "/api/v1/auth/register", {
        "name": "Scanner", "email": "scanner@example.com", "username": "scanner",
        "password": "strong test password",
    })
    assert status == 201, (status, body)
    return body["token"]


def stop(process):
    process.terminate()
    try:
        process.wait(timeout=10)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()


def child_pids(pid):
    """Direct children of pid (Linux /proc only; empty elsewhere)."""
    children = []
    proc = Path("/proc")
    if not proc.is_dir():
        return children
    for entry in proc.iterdir():
        if not entry.name.isdigit():
            continue
        try:
            stat = (entry / "stat").read_text()
        except OSError:
            continue
        # Field 4 (ppid) comes after the ")" that closes the command name.
        fields = stat.rsplit(")", 1)[1].split()
        if int(fields[1]) == pid:
            children.append(int(entry.name))
    return children


def check_validation_and_unavailable(server):
    with tempfile.TemporaryDirectory(prefix="moneymate-scan-integration-") as raw_dir:
        directory = Path(raw_dir)
        empty_ocr_dir = directory / "no-ocr"
        empty_ocr_dir.mkdir()
        process, base = start(server, directory, free_port(), empty_ocr_dir)
        try:
            token = register(base)
            scans = directory / "scans"
            jpeg = b"\xff\xd8\xff\xe0" + b"not-really-a-jpeg"

            expect_error(scan(base, None, [("image", "r.jpg", "image/jpeg", jpeg)]), 401, "missing_token")
            status, raw = send(base, "POST", ROUTE, b"{}", {"Content-Type": "application/json"}, token)
            expect_error((status, raw), 400, "invalid_multipart")
            expect_error(scan(base, token, [("file", "r.jpg", "image/jpeg", jpeg)]), 400, "missing_image",
                         "A receipt image is required")
            expect_error(scan(base, token, [("image", "notes.txt", "text/plain", b"hello")]), 400,
                         "invalid_image_type")
            expect_error(scan(base, token, [("image", "a.jpg", "image/jpeg", jpeg),
                                            ("image", "b.jpg", "image/jpeg", jpeg)]), 400, "too_many_files")
            expect_error(scan(base, token, [("image", "big.png", "image/png", b"\0" * (MAX_BYTES + 1))]), 413,
                         "image_too_large")

            # No worker can start: first attempt fails, retry after ~1 s fails, then 503.
            started = time.monotonic()
            expect_error(scan(base, token, [("image", "r.jpg", "image/jpeg", jpeg)]), 503,
                         "scanner_unavailable", UNAVAILABLE)
            assert time.monotonic() - started >= 0.9, "retry should wait about 1 second"
            # An extension alone is enough to be accepted as an image.
            expect_error(scan(base, token, [("image", "r.webp", "application/octet-stream", jpeg)]), 503,
                         "scanner_unavailable")
            assert list(scans.iterdir()) == [], list(scans.iterdir())
        finally:
            stop(process)


def check_real_scan(server, paddle_ocr_dir):
    sample = paddle_ocr_dir / "samples" / "groceryrec1.jpeg"
    with tempfile.TemporaryDirectory(prefix="moneymate-scan-ocr-integration-") as raw_dir:
        directory = Path(raw_dir)
        process, base = start(server, directory, free_port(), paddle_ocr_dir)
        try:
            token = register(base)
            scans = directory / "scans"
            image = [("image", "groceryrec1.jpeg", "image/jpeg", sample.read_bytes())]

            status, raw = scan(base, token, image, timeout=240)
            assert status == 200, (status, raw)
            body = json.loads(raw)
            names = [item["name"] for item in body["items"]]
            assert "ZUCHINNI GREEN" in names, body
            zucchini = body["items"][names.index("ZUCHINNI GREEN")]
            assert zucchini["price"] == 4.66 and zucchini["unit_note"] is None, zucchini
            assert b"0000000" not in raw, "prices must be written with 15 significant digits"
            assert "TOTAL" in body["raw_text"], body["raw_text"]
            assert list(scans.iterdir()) == [], list(scans.iterdir())

            workers = child_pids(process.pid)
            if workers:
                for pid in workers:
                    os.kill(pid, 9)
                time.sleep(0.5)
                # First attempt sees the dead worker; the retry respawns it and succeeds.
                status, raw = scan(base, token, image, timeout=240)
                assert status == 200, (status, raw)
                assert json.loads(raw)["items"], raw
                assert list(scans.iterdir()) == [], list(scans.iterdir())
            print(f"real scan: {len(body['items'])} items; worker restart checked: {bool(workers)}")
        finally:
            stop(process)


def main():
    if len(sys.argv) not in (2, 3):
        print(__doc__, file=sys.stderr)
        return 2
    server = sys.argv[1]
    check_validation_and_unavailable(server)
    if len(sys.argv) == 3:
        paddle_ocr_dir = Path(sys.argv[2]).resolve()
        if (paddle_ocr_dir / ".venv_paddleocr").is_dir():
            check_real_scan(server, paddle_ocr_dir)
        else:
            print(f"skipping real OCR scan: no .venv_paddleocr in {paddle_ocr_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
