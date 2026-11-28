-- Story #21: a settlement can carry a proof file (e.g. an e-transfer screenshot), stored like
-- expense receipts: a bare generated filename inside the upload directory, or NULL for none.
ALTER TABLE settlements ADD COLUMN proof_path TEXT;
