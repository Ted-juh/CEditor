-- The forum's tables. Times are ISO text in UTC.
CREATE TABLE users (
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL UNIQUE COLLATE NOCASE,
  pass_hash TEXT NOT NULL,
  pass_salt TEXT NOT NULL,
  email TEXT NOT NULL DEFAULT '',
  banned INTEGER NOT NULL DEFAULT 0,
  post_count INTEGER NOT NULL DEFAULT 0,
  last_post_at TEXT NOT NULL DEFAULT '',
  created TEXT NOT NULL
);
CREATE TABLE sessions (
  token_hash TEXT PRIMARY KEY,
  user_id INTEGER NOT NULL REFERENCES users(id),
  expires TEXT NOT NULL
);
CREATE TABLE categories (
  id INTEGER PRIMARY KEY,
  slug TEXT NOT NULL UNIQUE,
  title TEXT NOT NULL,
  about TEXT NOT NULL,
  position INTEGER NOT NULL
);
CREATE TABLE threads (
  id INTEGER PRIMARY KEY,
  category_id INTEGER NOT NULL REFERENCES categories(id),
  user_id INTEGER NOT NULL REFERENCES users(id),
  title TEXT NOT NULL,
  created TEXT NOT NULL,
  last_post_at TEXT NOT NULL,
  last_user_id INTEGER NOT NULL,
  reply_count INTEGER NOT NULL DEFAULT 0,
  pinned INTEGER NOT NULL DEFAULT 0,
  locked INTEGER NOT NULL DEFAULT 0,
  deleted INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX threads_by_category ON threads (category_id, deleted, pinned DESC, last_post_at DESC);
CREATE TABLE posts (
  id INTEGER PRIMARY KEY,
  thread_id INTEGER NOT NULL REFERENCES threads(id),
  user_id INTEGER NOT NULL REFERENCES users(id),
  body TEXT NOT NULL,
  created TEXT NOT NULL,
  edited TEXT NOT NULL DEFAULT '',
  deleted INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX posts_by_thread ON posts (thread_id, id);

INSERT INTO categories (slug, title, about, position) VALUES
  ('general', 'General', 'Anything about the programs that fits nowhere else.', 1),
  ('conspire', 'CONspire', 'Building panels, scripting, exporting.', 2),
  ('forger', 'Forger', 'Designing controls and control sets.', 3),
  ('informant', 'INFOrmant', 'Monitoring MIDI and SysEx.', 4),
  ('interrogator', 'Interrogator', 'Making device profiles.', 5),
  ('hostage', 'HoSTage', 'Playing live: racks, splits, the mixer.', 6),
  ('share', 'Panels and profiles', 'Share what you made, or ask for one.', 7),
  ('bugs', 'Bugs', 'Something does not work. Say which program, which version, and what you did.', 8);
