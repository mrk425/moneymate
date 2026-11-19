# Dashboard API

All routes require `Authorization: Bearer <token>`. Money is always integer cents.
Errors use the standard envelope `{ "error": { "code": "...", "message": "..." } }`.

## GET /api/v1/dashboard

Everything the student's dashboard shows at a glance, in one call: total spending and income
for a month, remaining budget, and their net balance in every group they belong to.

**Query parameters**

- `month` (optional): `YYYY-MM`. Defaults to the server's current month in UTC.

**How the numbers are calculated**

```
total_spent_cents      = personal_spent_cents + group_share_cents
remaining_budget_cents = budget_cents - total_spent_cents
```

- `personal_spent_cents`: the student's personal expenses (`/api/v1/personal-expenses` with
  `type: "expense"`) dated in `month`.
- `total_income_cents`: the student's personal income entries (`type: "income"`) dated in
  `month`. Income does not reduce spending or add to the budget.
- `group_share_cents`: group settlements the student paid in `month`. Group expenses do not
  count as personal spending until the student settles; the recipient does not record income.
- `budget_cents`: the sum of `planned_amount_cents` over all of the student's budget
  categories. Budgets apply to every month. `null` when no budget is set.
- `remaining_budget_cents`: `null` when no budget is set. Negative means over budget.
- `groups`: every group the student is in, newest first, with their own `net_cents`
  calculated exactly as in `GET /api/v1/groups/{group_id}/balances` (positive: they are
  owed; negative: they owe). A settlement changes the balance and records spending for its sender.
  Not paginated, because a student belongs to a handful of groups.

**200 OK**

```json
{
  "month": "2026-11",
  "total_spent_cents": 14500,
  "personal_spent_cents": 7500,
  "group_share_cents": 7000,
  "total_income_cents": 120000,
  "budget_cents": 75000,
  "remaining_budget_cents": 60500,
  "groups": [
    { "group_id": 2, "name": "Trip", "net_cents": -3000 },
    { "group_id": 1, "name": "Apartment", "net_cents": 6000 }
  ]
}
```

**Errors**

| Status | Code            | When                                   |
|--------|-----------------|----------------------------------------|
| 400    | `invalid_month` | `month` is not a valid `YYYY-MM` value |
| 401    | `missing_token` | No bearer token                        |
| 401    | `invalid_token` | Token is invalid or expired            |
