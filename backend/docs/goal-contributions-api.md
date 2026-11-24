# Goal Contributions API

Money a student has put toward one of their savings goals (see `savings-goals-api.md`). Each
contribution adds to the goal's `saved_cents` and progress. Every route needs a bearer token and
works only on the requester's own goals; someone else's goal is reported as `goal_not_found`.

Contributions are savings, not spending: they do not affect budgets, the dashboard or reports.

**Body** (`POST`; unknown fields are rejected)

| Field | Rule |
|---|---|
| `amount_cents` | Positive integer cents. To undo a mistake, delete the contribution |
| `date` | A real calendar date written as `YYYY-MM-DD`, today or earlier (UTC) |
| `note` | Optional string, at most 200 characters after trimming. Empty or `null` means no note |

**Contribution**

```json
{
  "id": 12,
  "goal_id": 3,
  "amount_cents": 25000,
  "date": "2026-11-24",
  "note": "Birthday money",
  "created_at": "2026-11-24T18:30:00Z"
}
```

## POST /api/v1/savings-goals/{goal_id}/contributions

Adds a contribution. **201 Created** with the contribution and the goal's new progress, so the app
can update both at once:

```json
{
  "contribution": { "id": 12, "goal_id": 3, "amount_cents": 25000, "...": "..." },
  "goal": { "id": 3, "saved_cents": 120000, "percent_complete": 80, "...": "..." }
}
```

## GET /api/v1/savings-goals/{goal_id}/contributions

The goal's contributions, newest `date` first. Not paginated.

**200 OK**: `{ "items": [ ... ] }`

## DELETE /api/v1/savings-goals/{goal_id}/contributions/{contribution_id}

**204 No Content**, with an empty body. The goal's progress goes down; notifications already sent are
kept and are not sent again.

## Goal alerts

Sent through the existing notifications (`GET /api/v1/notifications`), the same way as budget
alerts. Checked after every new contribution and every goal edit.

| Progress | Notification `type` | Message |
|---|---|---|
| 80% up to 99.99% | `goal_80_percent` | You've saved 80% of your savings goal "New laptop". |
| 100% or more | `goal_100_percent` | You reached your savings goal "New laptop"! |

- Each alert is sent at most once per goal **and target amount**. Deleting and re-adding
  contributions never repeats it; raising the target lets both alerts fire again for the new amount.
- A jump from below 80% straight to 100% sends only `goal_100_percent`.
- If 80% was sent earlier, reaching 100% later sends `goal_100_percent` too.
- Turned off when the user's profile preferences contain `"goal_alerts": false` (missing means on).

## Errors

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` | Body is not a JSON object |
| 400 | `unknown_field` | Body has a field not listed above |
| 400 | `invalid_money` / `invalid_date` / `invalid_note` | A field breaks its rule |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 404 | `goal_not_found` | No such goal **for this user** |
| 404 | `contribution_not_found` | No such contribution on this goal (`DELETE`) |
| 422 | `contribution_date_in_future` | `date` is after today |
