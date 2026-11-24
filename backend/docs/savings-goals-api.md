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
  "created_at": "2026-11-24T18:05:00Z",
  "saved_cents": 120000,
  "remaining_cents": 30000,
  "percent_complete": 80,
  "is_complete": false,
  "contribution_count": 4,
  "days_left": 157,
  "weekly_needed_cents": 1305
}
```

The progress fields come from the goal's contributions (see `goal-contributions-api.md`) and are
calculated on every response, as of today (UTC):

| Field | Meaning |
|---|---|
| `saved_cents` | Sum of the goal's contributions |
| `remaining_cents` | `target_amount_cents - saved_cents`, never below 0 |
| `percent_complete` | Whole percent saved, rounded down (so it shows 100 only once the goal is complete). Can go above 100 if the student saves more than the target |
| `is_complete` | `saved_cents >= target_amount_cents` |
| `contribution_count` | Number of contributions |
| `days_left` | Days from today to `target_date`; 0 on or after the target date |
| `weekly_needed_cents` | What to save each week to finish on time: `remaining_cents` spread over the weeks left, rounded up. 0 when complete; all of `remaining_cents` when no days are left |

## POST /api/v1/savings-goals

Creates a goal. **201 Created** with it.

## GET /api/v1/savings-goals

The requester's goals, soonest `target_date` first (then oldest first). Not paginated.

**200 OK**: `{ "items": [ ... ] }`

## GET /api/v1/savings-goals/{goal_id}

One of the requester's goals. **200 OK** with it.

## PUT /api/v1/savings-goals/{goal_id}

Replaces every field. `created_at` does not change. **200 OK** with the updated goal.

Changing the target can complete the goal (or bring it to 80%); the goal alerts in
`goal-contributions-api.md` are checked after every edit.

## DELETE /api/v1/savings-goals/{goal_id}

**204 No Content**, with an empty body. The goal's contributions are deleted with it; notifications
already sent are kept.

## Errors

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` | Body is not a JSON object |
| 400 | `unknown_field` | Body has a field not listed above |
| 400 | `invalid_name` / `invalid_money` / `invalid_date` | A field breaks its rule |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 404 | `goal_not_found` | No such goal **for this user** (`GET`, `PUT` and `DELETE` by id) |
| 422 | `target_date_in_past` | `POST` with a `target_date` before today |
