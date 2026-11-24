# Budget reports

Reports require authentication and an owned `budget_id` query parameter.

- `GET /api/v1/reports/{year}/{month}?budget_id={id}` returns JSON.
- `GET /api/v1/reports/{year}/{month}.csv?budget_id={id}` downloads CSV.
- `GET /api/v1/reports/weekly?budget_id={id}&week_start=YYYY-MM-DD` returns JSON.
- `GET /api/v1/reports/weekly.csv?budget_id={id}&week_start=YYYY-MM-DD` downloads CSV.

The monthly routes accept monthly budgets and the weekly routes accept weekly budgets. Weekly
`week_start` must be a real Monday date; the JSON response includes `period` and `week_start`
set to that date and `week_end` set to Sunday. Invalid dates return `400 invalid_week_start`;
a budget with the wrong frequency returns `400 budget_period_mismatch`.

Each category returns `planned_amount_cents`, `actual_amount_cents`, and `difference_cents`, where
`difference_cents = planned_amount_cents - actual_amount_cents`. Totals use the same fields.
Actuals include explicitly linked expense entries, group shares, and recurring occurrences whose
category appears in the selected budget, dated in the reporting month or week. Group shares and
recurring occurrences count without an explicit budget link. Historical linked settlement entries also count. Income, other unlinked expenses,
and other periods are excluded. Missing or another user's budget returns `404 budget_not_found`.
The overall dashboard and overall alerts count all spending, so their totals can differ from a
budget report's linked-expense totals.
