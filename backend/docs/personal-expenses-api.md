# Personal Expenses API

A user's income and spending, including their share of new group expenses. Every route needs a bearer token, and
users only ever see, edit, or delete their own expenses. Someone else's expense is reported as
`expense_not_found`, so its existence is never revealed.

A personal expense does not need a budget. When `budget_id` is provided, the budget must belong
to the user and contain the expense category. Group shares have `source_type: "group_share"` and
count automatically in every owned budget with their category. The member can change that
category using the budget-link route with a null `budget_id`, but cannot change the share's amount,
date, title, type, or set a single budget link. Older settlement-derived entries remain in history
with `source_type: "group_settlement"`; new settlements are transfers and do not appear here.
Automatically posted recurring expenses have `source_type: "recurring"`; each occurrence can be
edited or deleted like an ordinary personal expense without changing its schedule or future posts.

**Expense body** (used by both `POST` and `PUT`; unknown fields are rejected)

| Field | Rule |
|---|---|
| `type` | Optional. `"expense"` (default) or `"income"` |
| `title` | String, 1 to 100 characters after trimming |
| `category` | For expenses: one of `housing`, `groceries`, `dining`, `transportation`, `entertainment`, `shopping`, `utilities`, `travel`, `other`, or the key of one of the user's own categories (`custom_12`, see [categories-api.md](categories-api.md)). For income: `income` or `other`. Case-insensitive, stored lowercase |
| `amount_cents` | Positive integer cents |
| `date` | A real calendar date written as `YYYY-MM-DD` |
| `budget_id` | Optional positive budget ID. The budget must belong to the user and contain the category. Income cannot be budgeted |

**Expense response**

```json
{
  "id": 4,
  "type": "expense",
  "title": "Lunch",
  "category": "dining",
  "amount_cents": 1200,
  "date": "2026-11-05",
  "budget_id": 7,
  "source_type": "personal",
  "created_at": "2026-11-05T17:02:11Z"
}
```

## POST /api/v1/personal-expenses

Adds an expense. **201 Created** with the expense.

## GET /api/v1/personal-expenses?page=1&page_size=50&budget_id=7&month=2026-11&category=dining

Lists the requester's expenses, newest `date` first. `page_size` defaults to 50 and is capped at 100.
Every filter is optional and they may be combined. A budget filter also includes group shares and
recurring occurrences in that budget's categories, even though their `budget_id` is null. The
Transactions screen's filter button uses `category`, `source`, `from` and `to`.

| Filter | Rule |
|---|---|
| `budget_id` | Positive budget ID owned by the user |
| `month` | `YYYY-MM` |
| `category` | A category as in the expense body, including a custom key |
| `type` | `expense` or `income` |
| `source` | `personal` (entered by the user), `recurring`, `group_share` or `group_settlement` |
| `from`, `to` | `YYYY-MM-DD`, both inclusive; `from` may not be after `to` |

**200 OK**

```json
{ "items": [ { "id": 4, "title": "Lunch", "...": "..." } ], "page": 1, "page_size": 50 }
```

## POST /api/v1/personal-expenses/import

Imports a CSV file of transactions; see [import-api.md](import-api.md).

## PUT /api/v1/personal-expenses/{expense_id}

Replaces every field of one of the requester's expenses. `created_at` does not change.
**200 OK** with the updated expense.

## DELETE /api/v1/personal-expenses/{expense_id}

Deletes one of the requester's expenses. **204 No Content**, with an empty body.

## PUT /api/v1/personal-expenses/{expense_id}/budget

Accepts `{ "category": "dining", "budget_id": 7 }`. Use a null budget ID to leave an expense
unbudgeted while changing its category. This is the only allowed edit for historical
settlement-derived entries. For group shares, `budget_id` must be null; the member's category
choice persists if the payer later edits the group expense.

## Errors

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` | Body is not a JSON object |
| 400 | `unknown_field` | Body has a field not listed above |
| 400 | `invalid_type` / `invalid_title` / `invalid_category` / `invalid_money` / `invalid_date` | A field breaks its rule |
| 400 | `invalid_pagination` | `page` or `page_size` is not a positive integer |
| 400 | `invalid_source` / `invalid_date_range` | A list filter breaks its rule |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 404 | `expense_not_found` | No such expense **for this user** (`PUT` and `DELETE`) |
| 404 | `budget_not_found` | The selected budget does not belong to this user |
| 422 | `category_not_in_budget` | The selected budget does not contain the category |
| 422 | `settlement_expense_immutable` | An attempt changes or deletes settlement-derived financial facts |
| 422 | `group_share_immutable` | An attempt changes or deletes a group share outside its category |
| 422 | `group_share_auto_budgeted` | An attempt assigns one budget ID to a group share |
