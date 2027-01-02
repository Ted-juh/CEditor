-- Private messages between two people, and who ignores whom.
CREATE TABLE messages (
  id INTEGER PRIMARY KEY,
  from_id INTEGER NOT NULL REFERENCES users(id),
  to_id INTEGER NOT NULL REFERENCES users(id),
  body TEXT NOT NULL,
  created TEXT NOT NULL,
  seen INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX messages_to ON messages (to_id, seen, id);
CREATE INDEX messages_pair ON messages (from_id, to_id, id);

-- user_id does not want messages from ignored_id.
CREATE TABLE ignores (
  user_id INTEGER NOT NULL REFERENCES users(id),
  ignored_id INTEGER NOT NULL REFERENCES users(id),
  PRIMARY KEY (user_id, ignored_id)
);

-- A line about yourself, shown on your page.
ALTER TABLE users ADD COLUMN about TEXT NOT NULL DEFAULT '';
