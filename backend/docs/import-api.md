# Import API (Import transactions, CSV)

## POST /api/v1/personal-expenses/import

Reads a CSV file into the user's personal income and expenses. Needs a bearer token.

**Body** (unknown fields are rejected)

| Field | Rule |
|---|---|
| `csv` | The file's text. At most 1 MB and 1,000 rows after the header |
| `dry_run` | Optional, default `false`. `true` checks every row and saves nothing, for a preview |

**The file**

- The first row names the columns, ignoring case and column order. `Date`, `Title` and `Amount` are
  required; `Category` and `Type` are optional; any other column (such as the `Source` column Export
  data writes) is ignored. `Description`, `Name`, `Merchant` and `Payee` are accepted for `Title`.
- Fields follow RFC 4180: quoted fields can hold commas, doubled quotes (`""`) and line breaks.
  A UTF-8 byte order mark is dropped and blank lines are skipped.
- `Date` is `YYYY-MM-DD` (`YYYY/MM/DD` also works) and must be a real date.
- `Title` is 1 to 100 characters.
- `Amount` is a number above zero with at most two decimals. A currency symbol or code in front
  (`$`, `CA$`, `€`, `USD`) and grouping commas are fine. The sign is ignored, as is `(4.00)`.
- `Type` is `Expense` or `Income`; an empty or missing type means expense.
- `Category` is matched without case against the built-in categories and the user's own (by name or
  key). Expenses with an unknown or empty category go in `other`, with a note on the row. Income is
  `other` if the category says so, and `income` otherwise.

Rows are checked one at a time. A row with a problem is skipped with a message; the rest are still
imported. A row that matches an entry already in the user's ledger (same date, title ignoring case,
amount and type) is skipped as a duplicate, so importing the same file twice adds nothing. Each
existing entry matches one row, so two identical rows in a new file both import.

All saved rows are written in one transaction, as ordinary personal entries
(`source_type: "personal"`) with no budget link. They count toward the dashboard and the overall
budget alerts like any other entry.

**200 OK**

```json
{
  "dry_run": true,
  "total_rows": 3,
  "ready_count": 1,
  "imported_count": 0,
  "duplicate_count": 1,
  "error_count": 1,
  "rows": [
    { "line": 2, "status": "ready", "message": "", "title": "Groceries run", "category": "groceries",
      "date": "2026-11-20", "type": "expense", "amount_cents": 4510 },
    { "line": 3, "status": "duplicate", "message": "Already in your transactions", "title": "Latte",
      "category": "custom_12", "date": "2026-11-10", "type": "expense", "amount_cents": 550 },
    { "line": 4, "status": "error", "message": "Amount must be a number above zero, like 12.50" }
  ]
}
```

`line` counts the header as line 1. `status` is `ready` (would import, in a dry run), `imported`,
`duplicate` or `error`; an `error` row has no other fields. After a real import `ready_count` is 0 and
`imported_count` is how many were saved.

## Errors

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` / `unknown_field` | Body is not a JSON object, or has another field |
| 400 | `invalid_csv` | `csv` is missing, the file is empty, a quote is never closed, or the header lacks Date, Title or Amount |
| 400 | `invalid_dry_run` | `dry_run` is not `true` or `false` |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 413 | `file_too_large` / `too_many_rows` | Over 1 MB or 1,000 rows |
