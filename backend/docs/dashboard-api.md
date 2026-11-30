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

- `personal_spent_cents`: the student's personal expenses, including posted recurring
  occurrences (`/api/v1/personal-expenses` with `type: "expense"`), dated in `month`.
- `total_income_cents`: the student's personal income entries (`type: "income"`) dated in
  `month`. Income does not reduce spending or add to the budget.
- `group_share_cents`: the student's shares of group expenses created after share tracking began,
  dated when each expense was recorded, plus historical settlement-derived spending entries.
  New settlements only change group balances and do not add spending.
- `budget_cents`: the sum of `planned_amount_cents` over all monthly budget categories.
  Monthly budgets apply to every month. `null` when no monthly budget is set.
- `remaining_budget_cents`: `null` when no budget is set. Negative means over budget.
- `budget_period_start`, `budget_period_end` and `budget_spent_cents`: the budget month the monthly
  budget is measured over, and all spending in it. With the default `month_start_day` of 1 this is
  `month` itself and `budget_spent_cents` equals `total_spent_cents`. With another start day it is
  the current budget month (e.g. Nov 15 – Dec 14) whatever `month` is, and
  `remaining_budget_cents = budget_cents - budget_spent_cents`.
- `week_start` and `week_end`: Monday and Sunday of the current UTC week, even when `month`
  selects a historical month.
- `weekly_spent_cents`: all expense entries dated in that week, including recurring occurrences, group shares,
  historical settlement entries, and unlinked expenses. `weekly_budget_cents` sums all weekly budget categories and is `null` when
  there is no weekly budget. `weekly_remaining_budget_cents` is the difference, or `null`.
- `groups`: every group the student is in, newest first, with their own `net_cents`
  calculated exactly as in `GET /api/v1/groups/{group_id}/balances` (positive: they are
  owed; negative: they owe). A settlement changes the balance.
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
  "week_start": "2026-11-23",
  "week_end": "2026-11-29",
  "weekly_spent_cents": 5000,
  "weekly_budget_cents": 20000,
  "weekly_remaining_budget_cents": 15000,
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
