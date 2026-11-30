# Categories API (Manage categories)

A user's own spending categories, next to the built-in `housing`, `groceries`, `dining`,
`transportation`, `entertainment`, `shopping`, `utilities`, `travel` and `other`. Every route needs a
bearer token, and users only ever see or change their own categories; someone else's is reported as
`category_not_found`.

Each category has a **key**, `custom_<id>`, which is what entries, recurring bills and budget lines
store in their `category` field. Renaming a category changes only its name, so nothing that uses it
has to change. Ids are never reused, so a deleted category's key never comes back.

Custom categories can be used for personal expenses (not income), recurring expenses, budget lines,
the budget-link route and the `category` list filter. Group expenses keep the built-in list, since the
other members don't have the payer's categories. Using a key that isn't one of the user's own is
`400 invalid_category`.

Budget alerts and the weekly summary name a custom category by its name.

**Category body** (used by both `POST` and `PUT`; unknown fields are rejected)

| Field | Rule |
|---|---|
| `name` | String, 1 to 30 characters after trimming, no control characters. Must not match a built-in category or another of the user's categories, ignoring case |
| `icon` | Optional, default `tag.fill`. One of `tag.fill`, `cart.fill`, `cup.and.saucer.fill`, `gift.fill`, `heart.fill`, `pawprint.fill`, `book.fill`, `graduationcap.fill`, `dumbbell.fill`, `cross.case.fill`, `tshirt.fill`, `gamecontroller.fill`, `music.note`, `wrench.and.screwdriver.fill`, `creditcard.fill`, `phone.fill`, `wifi`, `bus.fill`, `fuelpump.fill`, `film.fill` (SF Symbols) |
| `color` | Optional, default `purple`. One of `red`, `orange`, `yellow`, `green`, `teal`, `blue`, `purple`, `pink`, `gray` |

A `PUT` replaces every field, so send the icon and colour again to keep them.

**Category response**

```json
{
  "id": 12,
  "key": "custom_12",
  "name": "Coffee",
  "icon": "cup.and.saucer.fill",
  "color": "teal",
  "created_at": "2026-11-30T05:43:55Z"
}
```

## GET /api/v1/categories

The user's categories, sorted by name. **200 OK** with `{ "items": [ ... ] }`.

## POST /api/v1/categories

Adds a category. **201 Created** with the category. A user can have up to 50.

## PUT /api/v1/categories/{category_id}

Renames or restyles a category. **200 OK** with the category; its `key` doesn't change.

## DELETE /api/v1/categories/{category_id}

Deletes a category. **204 No Content**. Everything that used it moves to `other` in the same
transaction:

- the user's entries in it (including group shares they recategorised) become `other`;
- recurring expenses in it become `other`, so future posts are `other` too;
- each budget line for it is removed and its planned amount is added to that budget's `other` line,
  and entries linked to the line follow it, so the budget's total limit is unchanged.

## Errors

| Status | Code | When |
|---:|---|---|
| 400 | `invalid_json` | Body is not a JSON object |
| 400 | `unknown_field` | Body has a field not listed above |
| 400 | `invalid_name` / `invalid_icon` / `invalid_color` | A field breaks its rule |
| 401 | `missing_token` / `invalid_token` | No or bad bearer token |
| 404 | `category_not_found` | No such category **for this user** (`PUT` and `DELETE`) |
| 409 | `category_exists` | The name is a built-in category or another of the user's categories |
| 422 | `too_many_categories` | The user already has 50 categories |
