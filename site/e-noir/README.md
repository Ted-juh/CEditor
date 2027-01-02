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
3. Join the forum under the name you want. Then set `FORUM_MODS` in `wrangler.toml` to that name,
   for example `FORUM_MODS = "Michael"`. Do it in this order: whoever holds a name on that list is
   a moderator, so the name must be yours before it is listed. If a moderator ever deletes their
   account, take the name off the list.
4. Against robots, free: make a Turnstile widget in the dashboard, put its site key in
   `wrangler.toml` (`TURNSTILE_SITE_KEY`), and store its secret with
   `npx wrangler pages secret put TURNSTILE_SECRET`. Joining then asks for the check. Do this
   before the forum is announced.
5. `npx wrangler pages secret put FORUM_SECRET`, and type any long random text.

## Mail for lost passwords (optional)

The forum sends one kind of mail: a link to set a new password, to the address a member gave.
Without this, a moderator hands out new passwords on the Moderate page.

1. Make a free account at a mail service: Resend (resend.com) or Brevo (brevo.com).
2. Add your domain there and put the DNS records it shows into Cloudflare's DNS. Without a
   verified domain the service refuses to send, or the mail lands in spam.
3. Make an API key there and store it: `npx wrangler pages secret put MAIL_API_KEY`.
4. In `wrangler.toml`, set `MAIL_FROM`, for example `"Modus Operandi <forum@your-domain>"`, and
   `MAIL_PROVIDER` to `"brevo"` if you chose Brevo.
5. Try it once: give your account an address on the Account page, log out, and use "Get a link
   by mail" on the log in page.

A link works once, for an hour. One member gets a mail at most every ten minutes, one network
address can ask five times an hour, and the answer on the page is the same whether the address is
known or not.

## Moderating

The **Moderate** link in the forum's menu shows a number when something waits. Its page has:

- **Waiting for approval.** A new member's first post, and a post with a link by someone with
  fewer than three posts, show to nobody else until you approve them. Approving one post makes the
  member trusted: their next posts show at once.
- **Reported.** Every post and every received private message has a Report link. A reported
  message is the only private message a moderator ever sees.
- **Newest posts**, to read along.
- **People**: block, give a new password, or **remove everything by** a person, which blocks
  them and removes all their posts, threads and sent messages after one confirmation.

## Try it on your own computer

```
npx wrangler d1 migrations apply modus-operandi-forum --local
npx wrangler pages dev --binding FORUM_MODS=Michael
```

`test/` holds the browser tests; its first lines say how to run them.

Then open http://localhost:8788.

## How the forum keeps things safe

- A password is stored only as a salted PBKDF2 hash. A login is a random token in a cookie that
  scripts cannot read; the database holds only the token's hash.
- Posts are text with a little markup: bold, italic, code, quotes, lists, links. What a visitor
  writes is never put in a page as HTML: it is escaped first, and the forum writes the tags.
- A form is accepted only from the site's own pages.
- Two posts by one person are at least 20 seconds apart. A new member's first post waits for a
  moderator, and so does a post with a link by someone with fewer than three posts. A new member
  cannot start a private conversation before that first approval.
- Five wrong passwords lock a name for 15 minutes, and one network address gets 30 wrong tries an
  hour. One address can make three accounts an hour. The address is stored only as a hash, for a
  day.
- A member can delete their own account on the Account page. `public/privacy.html` says what is
  stored.
- A post can hold four pictures: JPEG, PNG, WebP or GIF, 1 MB each, kept in the database. The
  page makes a large photo smaller before it is sent. What a camera writes into a photo (the
  place, the time, the phone) is taken out, by the page and again by the server. A file is a
  picture only if its bytes say so, and it is served as a picture and nothing else. A picture by
  someone with fewer than three posts waits for a moderator, like a link.
- Search looks through posts and thread titles, 20 searches in five minutes for one address.
- Private messages are between two members. No page shows them to anyone else, moderators
  included. A member can ignore another, who can then no longer write to them. One person can
  write to ten new people a day.
- There is no "forgot my password" mail, because the site sends no mail. A moderator gives a new
  password on the Moderate page.

## Downloads

`public/js/releases.js` reads the releases of `Ted-juh/modus-operandi-downloads`: one release per
program version, tagged `<program>-v<version>`, for example `conspire-v1.0.0`.
