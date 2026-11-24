-- Story #21: a settlement can carry an optional proof photo.
--
-- The file itself lives on disk under the uploads root; only the server-generated
-- filename is stored here, never a client-supplied path. Keeping this in its own table
-- leaves the settlements table append-only and the generated Settlements ORM model
-- untouched, so existing balance queries are unaffected.

CREATE TABLE settlement_proofs (
    settlement_id INTEGER PRIMARY KEY REFERENCES settlements(id) ON DELETE CASCADE,
    stored_name TEXT NOT NULL CHECK (length(trim(stored_name)) > 0),
    content_type TEXT NOT NULL CHECK (content_type IN ('image/jpeg', 'image/png', 'application/pdf')),
    size_bytes INTEGER NOT NULL CHECK (size_bytes > 0),
    uploaded_by INTEGER NOT NULL REFERENCES users(id),
    uploaded_at TEXT NOT NULL
);

-- Settlement history is always read newest-first for one group.
CREATE INDEX settlements_group_created_at ON settlements(group_id, created_at DESC, id DESC);
