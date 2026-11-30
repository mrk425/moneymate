# Receipt scanning API

`POST /api/v1/receipts/scan` reads a receipt photo with PaddleOCR and returns suggested
items. It is a **preview**: nothing is written to the database, and the uploaded image
is deleted before the response is sent.

The app uses it in a group's **Add Expense** sheet: the user scans a receipt with the camera
or uploads a photo, edits the suggested items (lines that look like payments, discounts or
weights start unticked), and can give items to one person. The amount, the split and the
expense description follow the items, and the photo is attached as the expense's receipt
when it is saved.

Requires `Authorization: Bearer <token>`.

## Request

`multipart/form-data` with one file in the field **`image`**: any `image/*` type, or a
`.jpg`/`.jpeg`/`.png`/`.webp` name, up to 5 MB.

## Responses

`200 OK`

```json
{
  "items": [
    {"name": "ZUCHINNI GREEN", "price": 4.66, "unit_note": null},
    {"name": "TOMATOES", "price": 1.27, "unit_note": "0.290 kg @ $4.39/kg"}
  ],
  "raw_text": "ZUCHINNI GREEN $4.66\n..."
}
```

`price` is in dollars (a JSON number, unlike the cents used elsewhere). `raw_text` is
the OCR text rebuilt into lines.

Errors use the usual `{"error":{"code","message"}}` envelope:

| Status | `code` | When |
|---|---|---|
| 400 | `invalid_multipart` | Body isn't multipart/form-data |
| 400 | `missing_image` | No file in the `image` field ("A receipt image is required") |
| 400 | `too_many_files` | More than one `image` file |
| 400 | `invalid_image_type` | Not an image |
| 413 | `image_too_large` | Over 5 MB |
| 503 | `scanner_unavailable` | OCR failed twice (one retry after 1 s) |

## How it works

`ReceiptScanController` saves the upload to `MONEYMATE_SCAN_DIR`
(default `data/uploads/scans`), and `OcrWorker` sends its path to a persistent
`python ocr_server.py` process (`paddle_ocr/`) that keeps the models loaded: about 5 s
per receipt once warm. `ReceiptParser` rebuilds lines from the box coordinates and
extracts items. `ReceiptParser.cc` is an exact port of the original Node
implementation; change its heuristics only together with that reference.

The worker starts when the server starts. If it crashes, the next scan starts a new one.

| Variable | Default | Purpose |
|---|---|---|
| `MONEYMATE_PADDLE_OCR_DIR` | `paddle_ocr` (relative to the working directory) | Holds `ocr_server.py` and `.venv_paddleocr/` |
| `PADDLE_OCR_PYTHON` | `<dir>/.venv_paddleocr/bin/python` | Python to run the worker with |
| `MONEYMATE_SCAN_DIR` | `data/uploads/scans` | Scratch folder for uploads |

## Setup

**Docker** (Linux, also used on Windows): the image already has the venv and the
models (downloaded during `docker build`), so nothing else is needed.

**Native macOS** (`scripts/run_local.sh`), once:

```sh
cd backend/paddle_ocr
python3.12 -m venv .venv_paddleocr   # python3.11 works too
.venv_paddleocr/bin/pip install -r requirements.txt
.venv_paddleocr/bin/python ocr_receipt.py samples/groceryrec1.jpeg   # downloads models, prints {"boxes":[...]}
```

Without the venv the rest of the API still works; scans return 503.

Native Windows isn't supported (the backend uses POSIX APIs); use Docker.

## Tests

- `receipt_parser_unit`: parser cases with outputs from the Node implementation.
- `receipt_scan_integration`: validation errors, the 503 retry path and scratch-file
  cleanup; with a venv present, also a real scan of `paddle_ocr/samples/groceryrec1.jpeg`
  and a worker crash/respawn.
- `ocr_worker_manual <paddle_ocr_dir> <image>`: manual timing check (not in ctest).
