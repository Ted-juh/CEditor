-- Links sent by mail to set a new password. Only the hash of a link's token is kept.
CREATE TABLE resets (
  token_hash TEXT PRIMARY KEY,
  user_id INTEGER NOT NULL REFERENCES users(id),
  created TEXT NOT NULL,
  expires TEXT NOT NULL
);
CREATE INDEX resets_by_user ON resets (user_id, created);
