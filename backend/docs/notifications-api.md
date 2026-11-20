# Notifications API

All routes require a bearer token and expose only the current user's notifications.

- `GET /api/v1/notifications?page=1&page_size=50` returns newest first.
- `PUT /api/v1/notifications/{notification_id}/read` marks one notification read and returns it.

Marking an already-read notification is successful and idempotent. Missing notifications and another
user's notifications return `404 notification_not_found`. Internal deduplication keys are never returned.
`NotificationService::createForUser` is available to other backend services, including future group invites.
