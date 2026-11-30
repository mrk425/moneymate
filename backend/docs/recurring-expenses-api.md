# Recurring Expenses API

Bills a user pays on a schedule (rent, phone, subscriptions), registered once instead of being
re-entered every period. Every route needs a bearer token, and users only ever see, edit, or delete
their own. Someone else's recurring expense is reported as `recurring_expense_not_found`.

Each due date creates a personal expense with `source_type: "recurring"`, dated on that UTC
day. New schedules post today's occurrence immediately if due today. A first due date of
yesterday (UTC) also posts at creation, because that is still "today" for students behind UTC
(for example Toronto in the evening); older start dates are not backfilled. The server processes
due schedules at startup and every minute, catching up on dates missed while it was offline.
Dates before a schedule was created or before this feature was enabled are not backfilled.
Each occurrence counts in personal spending and every matching weekly or monthly category
budget, report, and alert.

**Body** (used by both `POST` and `PUT`; unknown fields are rejected)

| Field | Rule |
|---|---|
| `title` | String, 1 to 100 characters after trimming |
| `category` | Same spending categories as personal expenses (`housing`, `groceries`, `dining`, `transportation`, `entertainment`, `shopping`, `utilities`, `travel`, `other`, or one of the user's own `custom_<id>` keys; see [categories-api.md](categories-api.md)) |
| `amount_cents` | Positive integer cents, charged each period |
| `frequency` | `weekly`, `biweekly` (every 2 weeks), `monthly` or `yearly` |
| `start_date` | The first due date, a real calendar date written as `YYYY-MM-DD` |

**Response**

```json
{
  "id": 3,
  "title": "Rent",
  "category": "housing",
  "amount_cents": 90000,
  "frequency": "monthly",
  "start_date": "2026-09-01",
  "next_due_date": "2026-12-01",
  "created_at": "2026-11-23T23:10:00Z"
}
```

`next_due_date` is calculated by the server: the first unposted due date after today (UTC)
when today's occurrence has posted. Monthly
and yearly bills keep the start day where the month allows it and otherwise fall on the month's last
day, so a bill starting January 31 is due February 28, then March 31.

## POST /api/v1/recurring-expenses

Registers a recurring expense. **201 Created** with it.

## GET /api/v1/recurring-expenses

The requester's recurring expenses, soonest `next_due_date` first. Not paginated.

**200 OK**: `{ "items": [ ... ] }`

## PUT /api/v1/recurring-expenses/{recurring_id}

Replaces every field. `created_at` does not change. The new schedule applies from the next
UTC day; previously posted personal expenses remain as recorded. **200 OK** with the updated
recurring expense.

## DELETE /api/v1/recurring-expenses/{recurring_id}

**204 No Content**, with an empty body. Future postings stop; previously posted personal
expenses remain and may still be edited or deleted through the personal-expense routes.

Recurring expense ids are never reused, even after a delete (migration 012), so a new schedule
can never collide with the posted occurrences of a deleted one.

## Errors

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` | Body is not a JSON object |
| 400 | `unknown_field` | Body has a field not listed above |
| 400 | `invalid_title` / `invalid_category` / `invalid_money` / `invalid_frequency` / `invalid_date` | A field breaks its rule |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 404 | `recurring_expense_not_found` | No such recurring expense **for this user** (`PUT` and `DELETE`) |
