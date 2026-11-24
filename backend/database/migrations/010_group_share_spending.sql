-- Existing group expenses remain legacy: only newly created expenses project shares.
ALTER TABLE expenses ADD COLUMN category TEXT NOT NULL DEFAULT 'other'
    CHECK (category = lower(trim(category)) AND length(category) > 0);
ALTER TABLE expenses ADD COLUMN tracks_personal_shares INTEGER NOT NULL DEFAULT 0
    CHECK (tracks_personal_shares IN (0, 1));

ALTER TABLE user_expenses ADD COLUMN source_group_expense_id INTEGER REFERENCES expenses(id);
ALTER TABLE user_expenses ADD COLUMN group_category_override INTEGER NOT NULL DEFAULT 0
    CHECK (group_category_override IN (0, 1));
CREATE UNIQUE INDEX user_expenses_group_share
    ON user_expenses(source_group_expense_id, user_id)
    WHERE source_group_expense_id IS NOT NULL;
