-- Personal entries can now be income as well as expenses. Existing rows stay expenses.
ALTER TABLE user_expenses
ADD COLUMN type TEXT NOT NULL DEFAULT 'expense' CHECK (type IN ('expense', 'income'));
