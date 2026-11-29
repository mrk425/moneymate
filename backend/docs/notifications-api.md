# Notifications API

All routes require a bearer token and expose only the current user's notifications.

- `GET /api/v1/notifications?page=1&page_size=50` returns newest first.
- `PUT /api/v1/notifications/{notification_id}/read` marks one notification read and returns it.

Marking an already-read notification is successful and idempotent. Missing notifications and another
user's notifications return `404 notification_not_found`. Internal deduplication keys are never returned.
`NotificationService::createForUser` is available to other backend services, including future group invites.

## Types

| `type` | Written by | Setting (profile preference) |
|---|---|---|
| `budget_80_percent`, `budget_100_percent` | BudgetAlertService, when spending changes | `budget_alerts`, default on |
| `goal_80_percent`, `goal_100_percent` | GoalAlertService, when a goal's savings change | `goal_alerts`, default on |
| `weekly_summary` | ScheduledNotificationService | `weekly_summary`, default off |
| `bill_reminder` | ScheduledNotificationService | `bill_reminders`, default on |

ScheduledNotificationService runs when the server starts and then every minute, right after
recurring expenses are posted. Every notification it writes has a deduplication key, so it never
repeats one.

- **Weekly summary**: from Monday (UTC), one recap of the previous Monday-to-Sunday week, e.g.
  "Your week of Nov 16 – Nov 22: you spent $65.50 across 3 expenses and earned $500.00. Most went to
  Groceries ($35.50). That's $55.50 more than the week before." It counts every ledger entry (own,
  recurring, group shares and settlement entries). A week with no entries gets no summary. Turning
  the setting on mid-week sends the most recent finished week's recap within a minute.
- **Bill reminder**: one per upcoming occurrence of a recurring expense, once it is due within the
  next three days (not today, since today's occurrence has already posted), e.g. "Your Phone
  payment of $55.00 is due tomorrow (Nov 26)."

Amounts in these messages use the profile's `currency` (USD, CAD, EUR, GBP and INR get their
symbols; other codes are written as "CHF 12.00"). Nothing is converted.
