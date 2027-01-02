-- Pictures in posts. What a picture is sits apart from its bytes, so that counting and listing
-- never read the bytes.
CREATE TABLE images (
  id INTEGER PRIMARY KEY,
  key TEXT NOT NULL,                 -- random, part of the address, so an address cannot be guessed
  post_id INTEGER NOT NULL REFERENCES posts(id),
  user_id INTEGER NOT NULL REFERENCES users(id),
  type TEXT NOT NULL,                -- jpeg, png, webp or gif
  size INTEGER NOT NULL,
  created TEXT NOT NULL
);
CREATE INDEX images_by_post ON images (post_id);
CREATE INDEX images_by_user ON images (user_id, created);
CREATE TABLE image_data (
  id INTEGER PRIMARY KEY REFERENCES images(id),
  data BLOB NOT NULL
);
