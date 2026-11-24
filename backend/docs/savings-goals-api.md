# Savings Goals API

Something a student is saving toward (a laptop, a trip, an emergency fund), with a target amount and a
date to reach it by. Every route needs a bearer token, and users only ever see, edit, or delete
their own goals. Someone else's goal is reported as `goal_not_found`, so its existence is never
revealed.

Creating a goal does not move any money: goals are not spending and do not affect budgets, the
dashboard or reports.

**Body** (used by both `POST` and `PUT`; unknown fields are rejected)

| Field | Rule |
|---|---|
| `name` | String, 1 to 100 characters after trimming |
| `target_amount_cents` | Positive integer cents |
| `target_date` | A real calendar date written as `YYYY-MM-DD`. When creating a goal it must be today or later (UTC); an edit may keep or set any date, so an old goal can still be changed |

**Response**

```json
{
  "id": 3,
  "name": "New laptop",
  "target_amount_cents": 150000,
  "target_date": "2027-04-30",
  "created_at": "2026-11-24T18:05:00Z"
}
```

## POST /api/v1/savings-goals

Creates a goal. **201 Created** with it.

## GET /api/v1/savings-goals

The requester's goals, soonest `target_date` first (then oldest first). Not paginated.

**200 OK**: `{ "items": [ ... ] }`

## GET /api/v1/savings-goals/{goal_id}

One of the requester's goals. **200 OK** with it.

## PUT /api/v1/savings-goals/{goal_id}

Replaces every field. `created_at` does not change. **200 OK** with the updated goal.

## DELETE /api/v1/savings-goals/{goal_id}

**204 No Content**, with an empty body.

## Errors

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` | Body is not a JSON object |
| 400 | `unknown_field` | Body has a field not listed above |
| 400 | `invalid_name` / `invalid_money` / `invalid_date` | A field breaks its rule |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 404 | `goal_not_found` | No such goal **for this user** (`GET`, `PUT` and `DELETE` by id) |
| 422 | `target_date_in_past` | `POST` with a `target_date` before today |
