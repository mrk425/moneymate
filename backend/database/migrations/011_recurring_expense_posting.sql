-- Existing schedules begin posting from the UTC activation day, without historical backfill.
ALTER TABLE recurring_expenses ADD COLUMN processed_through TEXT;
UPDATE recurring_expenses SET processed_through = date('now', '-1 day');

-- Keep provenance even if a schedule is deleted. The due date stays fixed when a posted
-- personal expense is edited, so each schedule/date can only be posted once.
ALTER TABLE user_expenses ADD COLUMN source_recurring_expense_id INTEGER;
ALTER TABLE user_expenses ADD COLUMN recurring_due_date TEXT;
CREATE UNIQUE INDEX user_expenses_recurring_occurrence
    ON user_expenses(source_recurring_expense_id, recurring_due_date)
    WHERE source_recurring_expense_id IS NOT NULL;
