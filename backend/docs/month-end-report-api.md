# End-of-Month Report API

One month in review for the signed-in student: income and spending, spending by category, how each
budget did, and what happened in each group. Requires a bearer token.

## GET /api/v1/reports/month-end?month=YYYY-MM

`month` is optional and defaults to the current month (UTC). An invalid value returns
`400 invalid_month`.

**How the numbers are calculated**

- `spent_cents`: every expense entry dated in the month, including the entries created when the
  student settles a group debt. This is the same total as the dashboard's `total_spent_cents`.
- `income_cents`: income entries dated in the month. `net_cents = income_cents - spent_cents`.
- `previous_month_spent_cents`: `spent_cents` for the month before, for comparison.
- `spending_by_category`: `spent_cents` split by category, largest first.
- `budgets`: one entry per budget, exactly the response of `GET /api/v1/reports/{year}/{month}`
  (see `reports-api.md`). Only monthly budgets appear, and only expenses linked to each budget
  count toward it. Weekly budgets have a separate weekly report.
- `groups`: every group the student is in, newest first. `expense_count`, `group_spent_cents`,
  `your_share_cents`, `settlements_paid_cents` and `settlements_received_cents` cover the month;
  `net_cents` is the current balance, calculated as in `GET /api/v1/groups/{group_id}/balances`.

**200 OK**

```json
{
  "month": "2026-11",
  "income_cents": 50000,
  "spent_cents": 5700,
  "net_cents": 44300,
  "previous_month_spent_cents": 90000,
  "spending_by_category": [
    { "category": "groceries", "amount_cents": 3000 },
    { "category": "dining", "amount_cents": 2700 }
  ],
  "budgets": [
    {
      "period": "2026-11",
      "budget_id": 1,
      "budget_name": "Monthly plan",
      "categories": [
        { "category": "groceries", "planned_amount_cents": 25000, "actual_amount_cents": 3000, "difference_cents": 22000 },
        { "category": "other", "planned_amount_cents": 5000, "actual_amount_cents": 0, "difference_cents": 5000 }
      ],
      "totals": { "planned_amount_cents": 30000, "actual_amount_cents": 3000, "difference_cents": 27000 }
    }
  ],
  "groups": [
    {
      "group_id": 1,
      "name": "Apartment",
      "expense_count": 1,
      "group_spent_cents": 6000,
      "your_share_cents": 3000,
      "settlements_paid_cents": 1500,
      "settlements_received_cents": 0,
      "net_cents": 500
    }
  ]
}
```

**Errors**

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_month` | `month` is not a valid `YYYY-MM` value |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
