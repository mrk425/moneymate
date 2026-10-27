# Shared Expenses API — Balances and Settlements

All routes require `Authorization: Bearer <token>`. Money is always integer cents.
Errors use the standard envelope `{ "error": { "code": "...", "message": "..." } }`.

## GET /api/v1/groups/{group_id}/balances

Returns one net balance per group member, ordered by `user_id`.

```
net_cents = paid_cents - share_cents + settlements_sent_cents - settlements_received_cents
```

Paying off a debt raises the sender's balance toward zero. Receiving a payment lowers the
recipient's balance, because less is still owed to them.

- `net_cents > 0`: the member should **receive** money.
- `net_cents < 0`: the member **owes** money.
- The `net_cents` values across a group always sum to zero.

The component totals are returned so clients can audit how each balance was calculated.
This list is not paginated, because a group's member list is small.

**200 OK**

```json
{
  "group_id": 7,
  "items": [
    {
      "user_id": 1,
      "username": "payer",
      "name": "Payer",
      "paid_cents": 100,
      "share_cents": 34,
      "settlements_received_cents": 33,
      "settlements_sent_cents": 0,
      "net_cents": 33
    }
  ]
}
```

| Status | Code | When |
|---:|---|---|
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 403 | `not_group_member` | Requester is not in the group |
| 404 | `group_not_found` | Group does not exist |

## POST /api/v1/groups/{group_id}/settlements

Records that `from_user_id` paid `to_user_id`. The requester must be the sender.
A settlement raises the sender's balance and lowers the recipient's balance by `amount_cents`.
Overpaying is allowed and simply flips the balance direction.

Settlements are **immutable**. There are no edit or delete routes, and a settlement
never modifies expense or split rows.

**Request**

```json
{ "from_user_id": 2, "to_user_id": 1, "amount_cents": 33 }
```

All three fields are required. Any other field is rejected.

**201 Created**

```json
{
  "id": 1,
  "group_id": 7,
  "from_user_id": 2,
  "to_user_id": 1,
  "amount_cents": 33,
  "created_at": "2026-10-27T12:00:00Z"
}
```

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` | Body is not a JSON object |
| 400 | `unknown_field` | Body contains an unsupported field |
| 400 | `invalid_user_id` | A user ID is missing or not a positive integer |
| 400 | `invalid_money` | `amount_cents` is missing, non-positive, fractional, or not a number |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 403 | `not_group_member` | Requester is not in the group |
| 404 | `group_not_found` | Group does not exist |
| 422 | `self_settlement` | `from_user_id` equals `to_user_id` |
| 422 | `from_user_not_group_member` | Sender is not in the group |
| 422 | `to_user_not_group_member` | Recipient is not in the group |
| 422 | `sender_mismatch` | Requester is not `from_user_id` |
