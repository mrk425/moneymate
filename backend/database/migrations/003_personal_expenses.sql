-- Personal expenses no longer require a budget, and gain a title and created_at.
-- SQLite cannot drop NOT NULL in place, so the table is rebuilt. Nothing referenced
-- user_expenses before this migration, so existing rows (if any) are copied across.

CREATE TABLE user_expenses_new (
    id INTEGER PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id),
    title TEXT NOT NULL CHECK (length(trim(title)) BETWEEN 1 AND 100),
    category TEXT NOT NULL CHECK (category = lower(trim(category)) AND length(category) > 0),
    amount_cents INTEGER NOT NULL CHECK (amount_cents > 0),
    date TEXT NOT NULL CHECK (date GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]'),
    -- Optional link for when budgets exist. SQLite skips this foreign key while budget_id is NULL.
    budget_id INTEGER REFERENCES budgets(id),
    created_at TEXT NOT NULL,
    FOREIGN KEY (budget_id, category) REFERENCES budget_categories(budget_id, category)
);

INSERT INTO user_expenses_new(id, user_id, title, category, amount_cents, date, budget_id, created_at)
SELECT id, user_id, category, category, amount_cents, date, budget_id,
       strftime('%Y-%m-%dT%H:%M:%SZ', 'now')
FROM user_expenses;

DROP TABLE user_expenses;
ALTER TABLE user_expenses_new RENAME TO user_expenses;

CREATE INDEX user_expenses_user_date ON user_expenses(user_id, date DESC, id DESC);
