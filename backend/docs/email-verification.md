# Email verification (ZeroBounce)

`POST /api/v1/auth/register` checks the address with ZeroBounce before creating the account.
Login never calls ZeroBounce.

Set `MONEYMATE_ZEROBOUNCE_API_KEY` in `backend/.env` (never in the iOS app). Without a key the
check is off and the server logs a warning at startup. `MONEYMATE_ZEROBOUNCE_URL` selects another
region, for example `https://api-eu.zerobounce.net`.

| ZeroBounce status | Result |
| --- | --- |
| `invalid`, `spamtrap`, `do_not_mail` | `400 undeliverable_email` |
| `do_not_mail` with a `role_based*` sub-status (such as info@) | account created |
| `valid`, `catch-all`, `abuse` | account created |
| `unknown`, error, or no answer in 10 s | account created, warning logged |

Each check can use one ZeroBounce credit. Taken emails, taken usernames and invalid input are
refused first, so they use none.

This checks that a mailbox exists. It does not prove the user owns it.
