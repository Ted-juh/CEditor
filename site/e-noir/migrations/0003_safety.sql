-- Limits, approval of first posts, reports, and leaving.
ALTER TABLE users ADD COLUMN trusted INTEGER NOT NULL DEFAULT 0;      -- a moderator approved a post of theirs
ALTER TABLE users ADD COLUMN fails INTEGER NOT NULL DEFAULT 0;        -- wrong passwords in a row
ALTER TABLE users ADD COLUMN locked_until TEXT NOT NULL DEFAULT '';
ALTER TABLE users ADD COLUMN gone INTEGER NOT NULL DEFAULT 0;         -- the member deleted the account
ALTER TABLE posts ADD COLUMN held INTEGER NOT NULL DEFAULT 0;         -- waits for a moderator
ALTER TABLE threads ADD COLUMN held INTEGER NOT NULL DEFAULT 0;
CREATE INDEX posts_held ON posts (held, deleted, id);

CREATE TABLE reports (
  id INTEGER PRIMARY KEY,
  reporter_id INTEGER NOT NULL REFERENCES users(id),
  kind TEXT NOT NULL,                -- 'post' or 'message'
  target_id INTEGER NOT NULL,
  reason TEXT NOT NULL DEFAULT '',
  created TEXT NOT NULL,
  done INTEGER NOT NULL DEFAULT 0,
  UNIQUE (reporter_id, kind, target_id)
);
CREATE INDEX reports_open ON reports (done, id);

-- New accounts and wrong passwords by network address, kept for a day. The address itself is not
-- stored, only a hash of it.
CREATE TABLE attempts (
  ip_hash TEXT NOT NULL,
  kind TEXT NOT NULL,                -- 'join' or 'login'
  at TEXT NOT NULL
);
CREATE INDEX attempts_by ON attempts (ip_hash, kind, at);
