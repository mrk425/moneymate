ALTER TABLE users ADD COLUMN username TEXT COLLATE NOCASE;

UPDATE users
SET username = 'user_' || id;

CREATE UNIQUE INDEX users_username_unique
ON users(username COLLATE NOCASE);

CREATE TRIGGER users_username_valid_insert
BEFORE INSERT ON users
WHEN NEW.username IS NULL
  OR length(NEW.username) NOT BETWEEN 3 AND 30
  OR NEW.username <> lower(NEW.username)
  OR substr(NEW.username, 1, 1) NOT GLOB '[a-z0-9]'
  OR NEW.username GLOB '*[^a-z0-9_]*'
BEGIN
    SELECT RAISE(ABORT, 'invalid username');
END;

CREATE TRIGGER users_username_valid_update
BEFORE UPDATE OF username ON users
WHEN NEW.username IS NULL
  OR length(NEW.username) NOT BETWEEN 3 AND 30
  OR NEW.username <> lower(NEW.username)
  OR substr(NEW.username, 1, 1) NOT GLOB '[a-z0-9]'
  OR NEW.username GLOB '*[^a-z0-9_]*'
BEGIN
    SELECT RAISE(ABORT, 'invalid username');
END;
