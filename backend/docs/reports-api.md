# Monthly budget reports

Reports require authentication and an owned `budget_id` query parameter.

- `GET /api/v1/reports/{year}/{month}?budget_id={id}` returns JSON.
- `GET /api/v1/reports/{year}/{month}.csv?budget_id={id}` downloads CSV.

Each category returns `planned_amount_cents`, `actual_amount_cents`, and `difference_cents`, where
`difference_cents = planned_amount_cents - actual_amount_cents`. Totals use the same fields.
Actuals include only expense entries explicitly linked to the selected budget and reporting month,
including settlement-derived entries. Income, unlinked expenses, other budgets, other months, and
unsettled group shares are excluded. Missing or another user's budget returns `404 budget_not_found`.
