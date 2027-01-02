# The Modus Operandi site

`public/` is the site: plain files, no build step. `functions/forum/` is the forum, which runs on
Cloudflare Pages Functions and keeps its data in a D1 database. `shots/` holds screenshots and is
not published.

## Put it on Cloudflare (free plan)

1. In the Cloudflare dashboard: Workers & Pages, Create, Pages, connect the repository.
   Root directory `site/e-noir`, no build command, output directory `public`.
2. Make the forum's database, once, from this folder:
   `npx wrangler d1 create modus-operandi-forum`
   Put the id it prints in `wrangler.toml` (`database_id`), then:
   `npx wrangler d1 migrations apply modus-operandi-forum --remote`
   Run that last command again after an update that adds a file to `migrations/`.
3. In `wrangler.toml`, set `FORUM_MODS` to your forum name, for example `FORUM_MODS = "Michael"`.
   Then join the forum under that name. A moderator can pin, lock and remove threads, delete any
   post, block a person, and give a person a new password.
4. Against spam robots, optional and free: make a Turnstile widget in the dashboard, put its site
   key in `wrangler.toml` (`TURNSTILE_SITE_KEY`), and store its secret with
   `npx wrangler pages secret put TURNSTILE_SECRET`. Joining then asks for the check.

## Try it on your own computer

```
npx wrangler d1 migrations apply modus-operandi-forum --local
npx wrangler pages dev --binding FORUM_MODS=Michael
```

Then open http://localhost:8788.

## How the forum keeps things safe

- A password is stored only as a salted PBKDF2 hash. A login is a random token in a cookie that
  scripts cannot read; the database holds only the token's hash.
- Posts are plain text. What a visitor writes is never put in a page as HTML.
- A form is accepted only from the site's own pages.
- Two posts by one person are at least 20 seconds apart, and a person's first three posts cannot
  hold links.
- Private messages are between two members. No page shows them to anyone else, moderators
  included. A member can ignore another, who can then no longer write to them. One person can
  write to ten new people a day.
- There is no "forgot my password" mail, because the site sends no mail. A moderator gives a new
  password on the Moderate page.

## Downloads

`public/js/releases.js` reads the releases of `Ted-juh/modus-operandi-downloads`: one release per
program version, tagged `<program>-v<version>`, for example `conspire-v1.0.0`.
