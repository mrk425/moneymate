-- Money a student has put toward one of their savings goals. Deleting a goal deletes its contributions.
CREATE TABLE goal_contributions (
    id INTEGER PRIMARY KEY,
    goal_id INTEGER NOT NULL REFERENCES savings_goals(id) ON DELETE CASCADE,
    amount_cents INTEGER NOT NULL CHECK (amount_cents > 0),
    date TEXT NOT NULL CHECK (date GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]'),
    note TEXT CHECK (note IS NULL OR length(note) BETWEEN 1 AND 200),
    created_at TEXT NOT NULL
);
CREATE INDEX goal_contributions_goal_date ON goal_contributions(goal_id, date DESC, id DESC);
