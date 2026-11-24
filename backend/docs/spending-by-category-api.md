# Spending by Category API

Where the signed-in student's money went over any date range: the total spent, split by category,
with each category's share and number of entries. Requires a bearer token. Money is always integer
cents.

## GET /api/v1/spending/by-category?from=YYYY-MM-DD&to=YYYY-MM-DD

`from` and `to` are inclusive. Give both or neither; without them the range is the current month
(UTC), from its first day to its last.

**What counts as spending**

Every spending entry with `type: "expense"` dated in the range, including posted recurring
occurrences, the student's shares of new group expenses, and historical settlement-derived entries. New settlements do not add
spending. Income is left out. This is the same rule as the month-end
report, so for a whole month the totals match `spending_by_category` in
`GET /api/v1/reports/month-end`.

Group expenses created before share tracking began are not backfilled.

**200 OK**

```json
{
  "from": "2026-11-01",
  "to": "2026-11-30",
  "total_cents": 5700,
  "entry_count": 4,
  "categories": [
    { "category": "groceries", "amount_cents": 3000, "percent": 52.6, "entry_count": 3 },
    { "category": "dining", "amount_cents": 2700, "percent": 47.4, "entry_count": 1 }
  ]
}
```

- `categories`: only categories with spending in the range, largest amount first (ties by name).
  An empty range returns `total_cents: 0`, `entry_count: 0` and `categories: []`.
- `percent`: the category's share of `total_cents`, rounded to one decimal place. Because of
  rounding, the values may not add up to exactly 100.

**Errors**

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_date` | `from` or `to` is not a real date written as `YYYY-MM-DD` |
| 400 | `invalid_date_range` | Only one of `from` and `to` is given, or `from` is after `to` |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
