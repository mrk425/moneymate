# Budgets API

All routes require a bearer token. Budgets are reusable weekly or monthly plans and money is integer cents.
Users may own multiple budgets, but can read and change only their own.

## Request and response

`POST /api/v1/budgets` and `PUT /api/v1/budgets/{budget_id}` use:

```json
{
  "name": "Weekly plan",
  "frequency": "weekly",
  "categories": [
    { "category": "dining", "planned_amount_cents": 20000 },
    { "category": "other", "planned_amount_cents": 10000 }
  ]
}
```

Names are trimmed and 1–100 characters. Category keys are trimmed lowercase values from the
app's expense categories, or the user's own `custom_<id>` keys ([categories-api.md](categories-api.md)).
Every budget must contain `other`, categories cannot repeat, and every
planned amount must be positive integer cents. A `PUT` replaces the name and complete category
list in one transaction. `frequency` is `weekly` or `monthly`; invalid values return
`400 invalid_frequency`. New budgets default to monthly if it is omitted. An update without it
keeps the current frequency. Every response includes the stored frequency. Weeks run Monday
through Sunday in UTC. The overall limit is the sum of all category amounts, including `other`.

Monthly budgets run over the user's budget month. It starts on the profile preference
`month_start_day` (1 to 28; missing or out of range means 1) and ends the day before that day in the
next month, e.g. Nov 15 – Dec 14. A budget month is named after the month it starts in, so with
the default of 1 it is exactly the calendar month. Reports, budget alerts and the dashboard's
remaining budget all use it.

## Routes

- `GET /api/v1/budgets?page=1&page_size=50` returns the standard paginated list.
- `POST /api/v1/budgets` returns `201` and the created budget.
- `GET /api/v1/budgets/{budget_id}` returns one owned budget.
- `PUT /api/v1/budgets/{budget_id}` returns the replaced budget.
- `DELETE /api/v1/budgets/{budget_id}` returns `204`.

Another user's or absent budget returns `404 budget_not_found`. Removing a category linked to an
expense returns `409 budget_category_in_use`; deleting a budget linked to an expense returns
`409 budget_in_use`.
