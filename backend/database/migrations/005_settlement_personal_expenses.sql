-- New settlements appear in the sender's personal transaction history. Existing
-- settlements are intentionally not backfilled.
ALTER TABLE user_expenses
ADD COLUMN source_settlement_id INTEGER REFERENCES settlements(id);

CREATE UNIQUE INDEX user_expenses_source_settlement
ON user_expenses(source_settlement_id)
WHERE source_settlement_id IS NOT NULL;
