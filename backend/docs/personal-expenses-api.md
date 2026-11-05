# Personal Expenses API

A user's own income and spending, separate from group expenses. Every route needs a bearer token, and
users only ever see, edit, or delete their own expenses. Someone else's expense is reported as
`expense_not_found`, so its existence is never revealed.

A personal expense does not need a budget. (`user_expenses.budget_id` is optional and is kept for
linking expenses to budgets later.)

**Expense body** (used by both `POST` and `PUT`; unknown fields are rejected)

| Field | Rule |
|---|---|
| `type` | Optional. `"expense"` (default) or `"income"` |
| `title` | String, 1 to 100 characters after trimming |
| `category` | For expenses: one of `housing`, `groceries`, `dining`, `transportation`, `entertainment`, `shopping`, `utilities`, `travel`, `other`. For income: `income` or `other`. Case-insensitive, stored lowercase |
| `amount_cents` | Positive integer cents |
| `date` | A real calendar date written as `YYYY-MM-DD` |

**Expense response**

```json
{
  "id": 4,
  "type": "expense",
  "title": "Lunch",
  "category": "dining",
  "amount_cents": 1200,
  "date": "2026-11-05",
  "created_at": "2026-11-05T17:02:11Z"
}
```

## POST /api/v1/personal-expenses

Adds an expense. **201 Created** with the expense.

## GET /api/v1/personal-expenses?page=1&page_size=50

Lists the requester's expenses, newest `date` first. `page_size` defaults to 50 and is capped at 100.

**200 OK**

```json
{ "items": [ { "id": 4, "title": "Lunch", "...": "..." } ], "page": 1, "page_size": 50 }
```

## PUT /api/v1/personal-expenses/{expense_id}

Replaces every field of one of the requester's expenses. `created_at` does not change.
**200 OK** with the updated expense.

## DELETE /api/v1/personal-expenses/{expense_id}

Deletes one of the requester's expenses. **204 No Content**, with an empty body.

## Errors

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` | Body is not a JSON object |
| 400 | `unknown_field` | Body has a field not listed above |
| 400 | `invalid_type` / `invalid_title` / `invalid_category` / `invalid_money` / `invalid_date` | A field breaks its rule |
| 400 | `invalid_pagination` | `page` or `page_size` is not a positive integer |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 404 | `expense_not_found` | No such expense **for this user** (`PUT` and `DELETE`) |
