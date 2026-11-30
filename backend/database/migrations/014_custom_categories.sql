-- Manage categories: a user's own spending categories, next to the built-in ones.
-- Entries, recurring bills and budget lines store a custom category as "custom_<id>", so renaming
-- one never touches those rows. AUTOINCREMENT keeps a deleted category's id from being reused,
-- which would otherwise hand its old key to a new category.
CREATE TABLE user_categories (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id INTEGER NOT NULL REFERENCES users(id),
    name TEXT NOT NULL CHECK (length(trim(name)) BETWEEN 1 AND 30),
    icon TEXT NOT NULL,
    color TEXT NOT NULL,
    created_at TEXT NOT NULL
);
CREATE UNIQUE INDEX user_categories_user_name ON user_categories(user_id, lower(name));
