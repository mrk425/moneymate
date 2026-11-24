-- Something a student is saving toward, with a target amount and a date to reach it by.
CREATE TABLE savings_goals (
    id INTEGER PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id),
    name TEXT NOT NULL CHECK (length(trim(name)) BETWEEN 1 AND 100),
    target_amount_cents INTEGER NOT NULL CHECK (target_amount_cents > 0),
    target_date TEXT NOT NULL CHECK (target_date GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]'),
    created_at TEXT NOT NULL
);
CREATE INDEX savings_goals_user ON savings_goals(user_id, target_date, id);
