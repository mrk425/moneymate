# Shared Expenses API

All group routes require `Authorization: Bearer <token>` and are protected by
`moneymate::AuthFilter`. Money is always integer cents. Every error uses the standard envelope:

```json
{ "error": { "code": "not_group_member", "message": "Group membership required" } }
```

| Method | Route | Who may call it | Success |
|---|---|---|---:|
| GET | `/api/v1/groups` | Any signed-in user (own groups only) | 200 |
| POST | `/api/v1/groups` | Any signed-in user | 201 |
| GET | `/api/v1/groups/{group_id}` | Group member | 200 |
| PATCH | `/api/v1/groups/{group_id}` | Group member | 200 |
| POST | `/api/v1/groups/{group_id}/members` | Group owner | 201 |
| DELETE | `/api/v1/groups/{group_id}/members/me` | Group member (leaves the group) | 200 |
| GET | `/api/v1/groups/{group_id}/expenses` | Group member | 200 |
| POST | `/api/v1/groups/{group_id}/expenses` | Any group member | 201 |
| PUT | `/api/v1/groups/{group_id}/expenses/{expense_id}` | Group member who paid the expense | 200 |
| GET | `/api/v1/groups/{group_id}/balances` | Group member | 200 |
| GET | `/api/v1/groups/{group_id}/balances/suggested-settlements` | Group member | 200 |
| POST | `/api/v1/groups/{group_id}/settlements` | Group member who is the sender | 201 |
| GET | `/api/v1/groups/{group_id}/settlements` | Group member | 200 |
| POST | `/api/v1/groups/{group_id}/settlements/{settlement_id}/proof` | Group member who sent the settlement | 201 |
| GET | `/api/v1/groups/{group_id}/settlements/{settlement_id}/proof` | Group member | 200 |
| POST | `/api/v1/groups/{group_id}/expenses/{expense_id}/receipt` | Group member | 201 |
| GET | `/api/v1/groups/{group_id}/expenses/{expense_id}/receipt` | Group member | 200 |

Every route above returns `401 missing_token` without a token and `401 invalid_token` with a
bad one. The group-scoped routes return `403 not_group_member` (or `not_group_owner` for adding
members) to non-members. `tests/shared_expenses_integration.py` checks all of this, including
after a server restart.

# Managing a Group

## PATCH /api/v1/groups/{group_id}

Renames the group. **Any member** may do this, not only the owner. The body has the same
rules as creating a group: exactly one field, `name`, trimmed, 1 to 100 characters.

```json
{ "name": "Ski Trip" }
```

**200 OK**: the updated group, in the same shape as `POST /api/v1/groups`.

```json
{ "id": 7, "name": "Ski Trip", "created_by_user_id": 1, "created_at": "2026-11-05T12:00:00Z" }
```

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` | Body is not a JSON object |
| 400 | `invalid_request` | `name` is missing or not a string |
| 400 | `invalid_name` | `name` is empty or longer than 100 characters after trimming |
| 400 | `unknown_field` | Body contains a field other than `name` |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 403 | `not_group_member` | Requester is not in the group |
| 404 | `group_not_found` | Group does not exist |

## DELETE /api/v1/groups/{group_id}/members/me

The requester leaves the group. No body.

- **Balance must be zero.** Balances only include current members, so someone leaving while
  they owe or are owed money would make the group's balances stop adding up to zero. Settle
  up first (`POST /settlements`). Clients can read the user's `net_cents` from
  `GET /balances` to explain why leaving is blocked.
- **The owner can leave.** Ownership passes to the remaining member who joined earliest, and
  is returned as `new_owner_user_id`. It is `null` when a non-owner leaves.
- **The last member cannot leave.** Deleting groups is not supported yet.
- After leaving, the group no longer appears in `GET /api/v1/groups` for that user and all its
  routes return `403 not_group_member`. Their past expenses and settlements stay in the group's
  history. The owner can add them back later. Their balance starts again from zero.
- Expenses that include someone who has left can no longer be edited
  (`409 expense_has_former_member` on `PUT /expenses/{expense_id}`), because changing their
  share would give them a balance nobody could settle.

**200 OK**

```json
{ "group_id": 7, "user_id": 1, "new_owner_user_id": 3 }
```

| Status | Code | When |
|---:|---|---|
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 403 | `not_group_member` | Requester is not in the group |
| 404 | `group_not_found` | Group does not exist |
| 409 | `balance_not_settled` | Requester's `net_cents` in the group is not zero |
| 409 | `last_member_cannot_leave` | Requester is the only member |

# Balances and Settlements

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

## GET /api/v1/groups/{group_id}/balances/suggested-settlements

"Who pays whom": a short list of payments that, once made, brings every member's
`net_cents` to zero. It is calculated from the same balances as the route above, so it
always reflects the latest expenses, edits and recorded settlements. Nothing is stored.

How the list is built: the member who owes the most pays the member who is owed the most,
then this repeats until everyone is even. A group with *n* members who are not even needs at
most *n − 1* payments. Ties go to the lower `user_id`, so every member sees the same list.

- Items are in the order they were chosen (largest debt first). An empty `items` array means
  the group is settled.
- `amount_cents` is always positive. Names and usernames are included so a client can show
  "Carol pays Alice $13.00" without another request.
- `from_user_id`, `to_user_id` and `amount_cents` form a valid body for
  `POST /api/v1/groups/{group_id}/settlements`, so a "Settle up" button can send them as-is.
  Only the payer (`from_user_id`) may record it, so to show a user only their own payments,
  filter by `from_user_id` (what they pay) or `to_user_id` (what they receive).

**200 OK**: Alice +17.00, Bob −4.00, Carol −13.00

```json
{
  "group_id": 7,
  "items": [
    {
      "from_user_id": 3,
      "from_username": "carol",
      "from_name": "Carol",
      "to_user_id": 1,
      "to_username": "alice",
      "to_name": "Alice",
      "amount_cents": 1300
    },
    {
      "from_user_id": 2,
      "from_username": "bob",
      "from_name": "Bob",
      "to_user_id": 1,
      "to_username": "alice",
      "to_name": "Alice",
      "amount_cents": 400
    }
  ]
}
```

| Status | Code | When |
|---:|---|---|
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 403 | `not_group_member` | Requester is not in the group |
| 404 | `group_not_found` | Group does not exist |

## Group expense spending

`POST /api/v1/groups/{group_id}/expenses` accepts an optional `category` from the personal
expense categories, defaulting to `other`. The response and group expense list include the
stored category. Each split participant's share, including the payer's own share, becomes one
personal spending entry dated on the expense's UTC creation date. It counts in overall spending
and in every matching weekly and monthly category budget. Group expense edits keep these entries
in sync. Existing group expenses are legacy and are not backfilled or converted by later edits.

## POST /api/v1/groups/{group_id}/settlements

Records that `from_user_id` paid `to_user_id`. The requester must be the sender.
A settlement raises the sender's balance and lowers the recipient's balance by `amount_cents`.
Overpaying is allowed and simply flips the balance direction.

Settlements are **immutable**. There are no edit or delete routes (only a proof file can be
attached later, see below), and a settlement never modifies expense or split rows. New settlements are transfers only: they do not add
personal spending or change budget progress. Older settlement-derived personal expenses remain
in history. The optional `category` and `budget_id` fields are accepted for older clients but
have no effect on new settlements.

**Request**

```json
{
  "from_user_id": 2,
  "to_user_id": 1,
  "amount_cents": 33,
  "category": "dining",
  "budget_id": 7
}
```

The first three fields are required. `category` and `budget_id` are legacy optional fields.

**201 Created**

```json
{
  "id": 1,
  "group_id": 7,
  "from_user_id": 2,
  "to_user_id": 1,
  "amount_cents": 33,
  "created_at": "2026-10-27T12:00:00Z",
  "has_proof": false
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

## GET /api/v1/groups/{group_id}/settlements

The group's settlement history (story #21), newest first. Not paginated. Settlements with members
who have since left the group are still listed.

**200 OK**

```json
{
  "group_id": 7,
  "items": [
    {
      "id": 1,
      "group_id": 7,
      "from_user_id": 2,
      "from_name": "Alice",
      "from_username": "alice",
      "to_user_id": 1,
      "to_name": "Owner",
      "to_username": "owner",
      "amount_cents": 33,
      "created_at": "2026-10-27T12:00:00Z",
      "has_proof": true
    }
  ]
}
```

## POST /api/v1/groups/{group_id}/settlements/{settlement_id}/proof

Attaches proof of payment (for example an e-transfer screenshot) to a settlement. Only the
person who paid (`from_user_id`) may upload it. Uploading again replaces the previous file.
The amount and people never change. The file rules, storage and error codes are the same as for
receipts below: one `file` part, JPEG, PNG or PDF, at most 5 MB, with a matching extension and
file signature.

**201 Created**

```json
{ "group_id": 7, "settlement_id": 1, "content_type": "image/png", "size_bytes": 48213 }
```

## GET /api/v1/groups/{group_id}/settlements/{settlement_id}/proof

Downloads the proof for any group member, with the same safe headers as receipts. The file is
named `settlement-{id}-proof.{jpg|png|pdf}`.

| Status | Code | When |
|---:|---|---|
| 404 | `settlement_not_found` | No such settlement in this group |
| 404 | `proof_not_found` | The settlement has no proof (`GET`) |
| 422 | `sender_mismatch` | Requester did not send the settlement (`POST`) |
| 409 | `proof_conflict` | Another upload replaced the proof at the same time (`POST`) |

`tests/settlement_proof_integration.py` covers these routes.

# Adding Expenses

## POST /api/v1/groups/{group_id}/expenses

Any current member may record an expense paid in full by any current group member using
`paid_by_user_id`. The payer need not be the requester or have a share in the split. The
requester may also be excluded. Saving takes effect immediately, without payer approval.
Equal/custom shares determine each participant's personal expense and how much they owe;
the selected payer receives credit for the full payment.

The existing request and response shapes are unchanged. Non-member requesters receive
`403 not_group_member`; a non-member payer receives `422 payer_not_group_member`, and a
non-member split participant receives `422 participant_not_group_member`.

# Editing Expenses

## PUT /api/v1/groups/{group_id}/expenses/{expense_id}

Replaces an expense's title, description, amount, and splits. The body is exactly the same as
`POST /api/v1/groups/{group_id}/expenses`, with an additional payer restriction: only the saved
payer can edit, even when another member entered the expense. `paid_by_user_id` must remain
the saved payer (and therefore the requester); it cannot be reassigned. The receipt and `created_at`
do not change. Omitted `category` keeps the previous category. Balances and tracked personal
shares reflect edits immediately. A member's personal category override is preserved.

**200 OK**: the updated expense, in the same shape the create route returns.

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` / `invalid_title` / `invalid_description` / `invalid_money` / `invalid_splits` / `invalid_user_id` | Body fails the create validation |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 403 | `not_group_member` | Requester is not in the group |
| 403 | `not_expense_payer` | Requester did not pay for this expense |
| 404 | `group_not_found` | Group does not exist |
| 404 | `expense_not_found` | Expense does not exist **in this group** |
| 409 | `expense_has_former_member` | Someone in the expense's current splits has left the group |
| 422 | `split_total_mismatch` / `duplicate_split_participant` | Splits are inconsistent |
| 422 | `payer_mismatch` | `paid_by_user_id` is not the requester |
| 422 | `participant_not_group_member` | A split participant is no longer in the group |

# Receipts

Any member of the group can upload or download the receipt for an expense in that group.
Each expense has at most one receipt, and uploading again replaces it.

**Agreed policy**

| Rule | Value |
|---|---|
| Form field | `file` (exactly one file part) |
| Allowed types | `image/jpeg` (`.jpg`, `.jpeg`), `image/png` (`.png`), `application/pdf` (`.pdf`) |
| Extension | Must match the part's `Content-Type` (case-insensitive) |
| Content | The file's first bytes must match the type (JPEG, PNG, or PDF signature) |
| Max size | 5 MB (5,242,880 bytes), checked on the bytes actually received |

The server stores the file under a random name. The client's filename and any path in it
are ignored, and API responses never include a storage path.

## POST /api/v1/groups/{group_id}/expenses/{expense_id}/receipt

`Content-Type: multipart/form-data`, with one part:

```
Content-Disposition: form-data; name="file"; filename="lunch.png"
Content-Type: image/png
```

**201 Created**

```json
{ "group_id": 7, "expense_id": 12, "content_type": "image/png", "size_bytes": 48213 }
```

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_multipart` | Body is not `multipart/form-data` |
| 400 | `missing_file` | No file part was sent |
| 400 | `too_many_files` | More than one file part was sent |
| 400 | `invalid_file_field` | The file part is not named `file` |
| 400 | `empty_file` | The file has no content |
| 400 | `receipt_extension_mismatch` | The extension does not match the `Content-Type` |
| 400 | `receipt_content_mismatch` | The file bytes do not match the `Content-Type` |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 403 | `not_group_member` | Requester is not in the group |
| 404 | `group_not_found` | Group does not exist |
| 404 | `expense_not_found` | Expense does not exist **in this group** |
| 409 | `receipt_conflict` | Another upload for this expense finished first; retry |
| 413 | `receipt_too_large` | File is larger than 5 MB |
| 415 | `unsupported_receipt_type` | `Content-Type` missing or not JPEG, PNG, or PDF |

## GET /api/v1/groups/{group_id}/expenses/{expense_id}/receipt

**200 OK**: the raw file bytes, with these headers:

```
Content-Type: image/png
Content-Disposition: attachment; filename="receipt-12.png"
X-Content-Type-Options: nosniff
Cache-Control: private, no-store
```

| Status | Code | When |
|---:|---|---|
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 403 | `not_group_member` | Requester is not in the group |
| 404 | `group_not_found` | Group does not exist |
| 404 | `expense_not_found` | Expense does not exist **in this group** |
| 404 | `receipt_not_found` | The expense has no receipt |

# Example: full flow with curl

Run these in a bash shell (Git Bash, macOS, or Linux) against a running server.
`jq` is used to pull IDs and tokens out of the JSON responses.

```bash
BASE=http://localhost:8080/api/v1

# Register two users and keep their tokens and IDs.
OWNER=$(curl -s -X POST $BASE/auth/register -H 'Content-Type: application/json' \
  -d '{"name":"Owner","email":"owner@example.com","username":"owner","password":"strong test password"}')
ALICE=$(curl -s -X POST $BASE/auth/register -H 'Content-Type: application/json' \
  -d '{"name":"Alice","email":"alice@example.com","username":"alice","password":"strong test password"}')
OWNER_TOKEN=$(echo "$OWNER" | jq -r .token);  OWNER_ID=$(echo "$OWNER" | jq -r .user.id)
ALICE_TOKEN=$(echo "$ALICE" | jq -r .token);  ALICE_ID=$(echo "$ALICE" | jq -r .user.id)

# Create a group and add Alice.
GROUP_ID=$(curl -s -X POST $BASE/groups -H "Authorization: Bearer $OWNER_TOKEN" \
  -H 'Content-Type: application/json' -d '{"name":"Cabin Trip"}' | jq -r .id)
curl -s -X POST $BASE/groups/$GROUP_ID/members -H "Authorization: Bearer $OWNER_TOKEN" \
  -H 'Content-Type: application/json' -d '{"username":"alice"}'

# Owner pays 100 cents, split 50/50.
EXPENSE_ID=$(curl -s -X POST $BASE/groups/$GROUP_ID/expenses \
  -H "Authorization: Bearer $OWNER_TOKEN" -H 'Content-Type: application/json' \
  -d "{\"title\":\"Dinner\",\"amount_cents\":100,\"paid_by_user_id\":$OWNER_ID,
       \"splits\":[{\"user_id\":$OWNER_ID,\"share_amount_cents\":50},
                   {\"user_id\":$ALICE_ID,\"share_amount_cents\":50}]}" | jq -r .id)

# Balances: owner +50, Alice -50.
curl -s $BASE/groups/$GROUP_ID/balances -H "Authorization: Bearer $ALICE_TOKEN"

# Alice pays the owner back; both balances return to 0.
curl -s -X POST $BASE/groups/$GROUP_ID/settlements \
  -H "Authorization: Bearer $ALICE_TOKEN" -H 'Content-Type: application/json' \
  -d "{\"from_user_id\":$ALICE_ID,\"to_user_id\":$OWNER_ID,\"amount_cents\":50}"

# Upload a receipt, then download it.
curl -s -X POST $BASE/groups/$GROUP_ID/expenses/$EXPENSE_ID/receipt \
  -H "Authorization: Bearer $ALICE_TOKEN" -F "file=@receipt.png;type=image/png"
curl -s -o downloaded.png $BASE/groups/$GROUP_ID/expenses/$EXPENSE_ID/receipt \
  -H "Authorization: Bearer $OWNER_TOKEN"

# Without a token, every group route returns 401 with the error envelope.
curl -s $BASE/groups/$GROUP_ID/balances
```
