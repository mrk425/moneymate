-- Recurring expense ids must never be reused. Posted occurrences keep their schedule's id
-- (source_recurring_expense_id) after the schedule is deleted, and each schedule/date pair is
-- unique. Without AUTOINCREMENT, SQLite handed a deleted schedule's id to the next new one,
-- whose first occurrence then collided with the old entry and was silently skipped.

CREATE TABLE recurring_expenses_new (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id INTEGER NOT NULL REFERENCES users(id),
    title TEXT NOT NULL CHECK (length(trim(title)) BETWEEN 1 AND 100),
    category TEXT NOT NULL CHECK (category = lower(trim(category)) AND length(category) > 0),
    amount_cents INTEGER NOT NULL CHECK (amount_cents > 0),
    frequency TEXT NOT NULL CHECK (frequency IN ('weekly', 'biweekly', 'monthly', 'yearly')),
    start_date TEXT NOT NULL CHECK (start_date GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]'),
    created_at TEXT NOT NULL,
    processed_through TEXT
);

INSERT INTO recurring_expenses_new(id, user_id, title, category, amount_cents, frequency,
                                   start_date, created_at, processed_through)
SELECT id, user_id, title, category, amount_cents, frequency, start_date, created_at, processed_through
FROM recurring_expenses;

DROP TABLE recurring_expenses;
ALTER TABLE recurring_expenses_new RENAME TO recurring_expenses;
CREATE INDEX recurring_expenses_user ON recurring_expenses(user_id, id);

-- Start new ids above every id already used, including deleted schedules that still have
-- posted occurrences.
INSERT INTO sqlite_sequence(name, seq)
SELECT 'recurring_expenses', 0
WHERE NOT EXISTS (SELECT 1 FROM sqlite_sequence WHERE name = 'recurring_expenses');
UPDATE sqlite_sequence
SET seq = MAX(seq,
              COALESCE((SELECT MAX(id) FROM recurring_expenses), 0),
              COALESCE((SELECT MAX(source_recurring_expense_id) FROM user_expenses), 0))
WHERE name = 'recurring_expenses';
