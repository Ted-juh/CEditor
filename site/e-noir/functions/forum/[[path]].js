// The forum. Every page is made here, on Cloudflare Pages Functions, from the D1 database `DB`.
// It works without JavaScript in the browser: plain links and forms.
//
//   /forum                 the categories and the newest threads
//   /forum/c/<slug>        one category        /forum/c/<slug>/new   start a thread
//   /forum/t/<id>          one thread, and the form to reply
//   /forum/p/<id>/edit     edit a post         /forum/p/<id>/delete  delete it
//   /forum/u/<name>        a member's page     /forum/messages       your private messages
//   /forum/messages/<name> the messages between you and one member
//   /forum/preview        a text as the forum would show it, for the Preview button
//   /forum/search         search the posts    /forum/img/<file>     a picture in a post
//   /forum/report/post/<id>, /forum/report/message/<id>   tell the moderators
//   /forum/reset           ask for a mail with a link; /forum/reset/<token> sets the new password
//   /forum/join, /login, /logout, /account     /forum/mod            for moderators
//
// Posts are text with a little markup. Nothing a visitor writes is ever put in a page as HTML: it
// is escaped first, and only then are **bold**, *italic*, `code`, ``` blocks ```, > quotes, lists
// and links turned into the few tags this file writes itself.

const PER_PAGE = 25;
const SESSION_DAYS = 30;
const POST_GAP_SECONDS = 20;        // between two posts of one user
const LINKS_AFTER_POSTS = 3;        // a new user's first posts may not hold links: spam is links
const HELD_AT_ONCE = 3;               // posts of one person that may wait for a moderator
const LOGIN_TRIES = 5;                // wrong passwords in a row before a name is locked
const LOCK_MINUTES = 15;
const WRONG_AN_HOUR = 30;             // wrong passwords from one network address
const REPORTS_A_DAY = 20;
const PICTURES_A_POST = 4;
const PICTURE_BYTES = 1000000;        // D1 holds at most 2 MB in one value
const PICTURES_A_DAY = 20;            // by one person
const RESET_MINUTES = 60;             // how long a link in a mail works
const RESET_GAP_MINUTES = 10;         // between two mails to one member
const RESETS_AN_HOUR = 5;             // asked from one network address
const SEARCHES = 20;                  // by one network address in five minutes
const NEW_PEOPLE_A_DAY = 10;        // how many people one person may write to for the first time in a day
const HASH_ROUNDS = 100000;         // PBKDF2; the most Workers allows

const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const now = () => new Date().toISOString();
const day = (iso) => iso ? new Date(iso).toLocaleDateString('en-GB', { day: 'numeric', month: 'short', year: 'numeric', timeZone: 'UTC' }) : '';
const when = (iso) => iso ? `${day(iso)}, ${iso.slice(11, 16)} UTC` : '';
const hex = (buf) => [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, '0')).join('');
const sha = async (text) => hex(await crypto.subtle.digest('SHA-256', new TextEncoder().encode(text)));
const member = (name) => `/forum/u/${encodeURIComponent(name)}`;
const modNames = (env) => String(env.FORUM_MODS || '').toLowerCase().split(',').map((s) => s.trim()).filter(Boolean);
const isMod = (env, name) => modNames(env).includes(String(name).toLowerCase());
// A new member's first post waits for a moderator, unless FORUM_APPROVE_FIRST is "0".
const approveFirst = (env) => String(env.FORUM_APPROVE_FIRST ?? '1') !== '0';
const joinsAnHour = (env) => parseInt(env.FORUM_JOINS_PER_HOUR || '3', 10) || 3;
const hasLink = (t) => /https?:\/\/|www\./i.test(t);
const ago = (ms) => new Date(Date.now() - ms).toISOString();
// The visitor's network address, hashed: enough to count by, not the address itself.
const ipHash = (request, env) => sha(`${request.headers.get('cf-connecting-ip') || 'local'}|${env.FORUM_SECRET || ''}`);
const tries = async (db, ip, kind, ms) => (await db.prepare('SELECT COUNT(*) AS n FROM attempts WHERE ip_hash = ? AND kind = ? AND at > ?').bind(ip, kind, ago(ms)).first()).n;
const mark = (db, ip, kind) => db.prepare('INSERT INTO attempts (ip_hash, kind, at) VALUES (?, ?, ?)').bind(ip, kind, now()).run();
const random = (bytes = 32) => hex(crypto.getRandomValues(new Uint8Array(bytes)));

async function hashPassword(password, salt) {
  const key = await crypto.subtle.importKey('raw', new TextEncoder().encode(password), 'PBKDF2', false, ['deriveBits']);
  return hex(await crypto.subtle.deriveBits({ name: 'PBKDF2', hash: 'SHA-256', salt: new TextEncoder().encode(salt), iterations: HASH_ROUNDS }, key, 256));
}

/** One paragraph's text, already escaped, with its inline markup turned into tags. */
function inline(escaped) {
  const kept = [];
  const keep = (html) => `\u0001${kept.push(html) - 1}\u0001`;
  const link = (u, text) => `<a href="${u}" rel="nofollow ugc noopener">${text}</a>`;
  let h = escaped.replace(/`([^`\n]+)`/g, (m, code) => keep(`<code>${code}</code>`));
  h = h.replace(/\[([^\]\n]{1,200})\]\((https?:\/\/[^\s<)]+)\)/g, (m, text, u) => keep(link(u, text)));
  h = h.replace(/\bhttps?:\/\/[^\s<\u0001]+[^\s<\u0001.,;:!?)\]]/g, (u) => keep(link(u, u)));
  h = h.replace(/\*\*([^*\n]+)\*\*/g, '<strong>$1</strong>').replace(/(^|[\s(])\*([^*\s][^*\n]*)\*(?=$|[\s.,;:!?)])/g, '$1<em>$2</em>');
  return h.replace(/\u0001(\d+)\u0001/g, (m, i) => kept[i]);
}
/** A post's text as safe HTML. */
function format(body) {
  const blocks = String(body).replace(/\r\n?/g, '\n').replace(/[\u0000-\u0008\u000b-\u001f]/g, '').split(/```/);
  return blocks.map((part, i) => {
    if (i % 2) return `<pre><code>${esc(part.replace(/^\n|\n$/g, ''))}</code></pre>`;
    return part.split(/\n{2,}/).map((p) => p.trim()).filter(Boolean).map((p) => {
      const lines = esc(p).split('\n');
      const all = (re) => lines.every((l) => re.test(l));
      if (all(/^&gt; ?/)) return `<blockquote><p>${lines.map((l) => inline(l.replace(/^&gt; ?/, ''))).join('<br>')}</p></blockquote>`;
      if (all(/^[-*] +\S/)) return `<ul>${lines.map((l) => `<li>${inline(l.replace(/^[-*] +/, ''))}</li>`).join('')}</ul>`;
      if (all(/^\d{1,3}[.)] +\S/)) return `<ol>${lines.map((l) => `<li>${inline(l.replace(/^\d{1,3}[.)] +/, ''))}</li>`).join('')}</ol>`;
      return `<p>${lines.map(inline).join('<br>')}</p>`;
    }).join('');
  }).join('');
}

// ------------------------------------------------------------------------------------------ pictures
const joinBytes = (parts) => { const out = new Uint8Array(parts.reduce((n, x) => n + x.length, 0)); let at = 0; for (const x of parts) { out.set(x, at); at += x.length; } return out; };
const ascii = (b, at, n) => String.fromCharCode(...b.subarray(at, at + n));
/**
 * What kind of picture these bytes are, and the bytes without what a camera adds: the place, the
 * time, the phone. Only JPEG, PNG, WebP and GIF are pictures here; null for anything else, or for a
 * file that does not read as what it starts as.
 */
function cleanPicture(b) {
  if (b.length > 12 && b[0] === 0xff && b[1] === 0xd8 && b[2] === 0xff) {
    const parts = [b.subarray(0, 2)];
    for (let at = 2; at < b.length;) {
      if (b[at] !== 0xff) return null;
      const marker = b[at + 1];
      if (marker === 0xff) { at += 1; continue; }
      if (marker === 0xda) { parts.push(b.subarray(at)); return { type: 'jpeg', bytes: joinBytes(parts) }; }   // the picture itself, to the end
      if (marker === 0x01 || (marker >= 0xd0 && marker <= 0xd9)) { parts.push(b.subarray(at, at + 2)); at += 2; continue; }
      const end = at + 2 + ((b[at + 2] << 8) | b[at + 3]);
      if (end > b.length) return null;
      // Left out: Exif and XMP (APP1), IPTC (APP13), comments.
      if (marker !== 0xe1 && marker !== 0xed && marker !== 0xfe) parts.push(b.subarray(at, end));
      at = end;
    }
    return null;
  }
  if (b.length > 24 && ascii(b, 1, 3) === 'PNG' && b[0] === 0x89) {
    const parts = [b.subarray(0, 8)];
    for (let at = 8; at < b.length;) {
      const end = at + 12 + ((b[at] << 24 >>> 0) + (b[at + 1] << 16) + (b[at + 2] << 8) + b[at + 3]);
      if (end > b.length) return null;
      if (!['eXIf', 'tEXt', 'iTXt', 'zTXt', 'tIME'].includes(ascii(b, at + 4, 4))) parts.push(b.subarray(at, end));
      at = end;
    }
    return { type: 'png', bytes: joinBytes(parts) };
  }
  if (b.length > 20 && ascii(b, 0, 4) === 'RIFF' && ascii(b, 8, 4) === 'WEBP') {
    const parts = [];
    for (let at = 12; at + 8 <= b.length;) {
      const size = b[at + 4] + (b[at + 5] << 8) + (b[at + 6] << 16) + (b[at + 7] << 24 >>> 0);
      const end = Math.min(b.length, at + 8 + size + (size & 1));
      const name = ascii(b, at, 4);
      if (name === 'VP8X') { const chunk = b.slice(at, end); chunk[8] &= ~0x0c; parts.push(chunk); }   // the "has Exif" and "has XMP" flags, cleared
      else if (name !== 'EXIF' && name !== 'XMP ') parts.push(b.subarray(at, end));
      at = end;
    }
    const body = joinBytes(parts), head = new Uint8Array(12);
    head.set(b.subarray(0, 12));
    new DataView(head.buffer).setUint32(4, body.length + 4, true);
    return { type: 'webp', bytes: joinBytes([head, body]) };
  }
  if (b.length > 12 && /^GIF8[79]a$/.test(ascii(b, 0, 6))) return { type: 'gif', bytes: b };
  return null;
}
/** The pictures sent with a form, cleaned, or why they cannot be taken. */
async function readPictures(db, env, user, form, already = 0) {
  const files = form.getAll('pictures').filter((f) => typeof f === 'object' && f.size > 0);
  if (!files.length) return { pics: [], error: '' };
  if (files.length + already > PICTURES_A_POST) return { pics: [], error: `A post can hold ${PICTURES_A_POST} pictures.` };
  const pics = [];
  for (const file of files) {
    if (file.size > PICTURE_BYTES * 1.2) return { pics: [], error: `"${file.name}" is too large. A picture can be 1 MB.` };
    const pic = cleanPicture(new Uint8Array(await file.arrayBuffer()));
    if (!pic) return { pics: [], error: `"${file.name}" is not a JPEG, PNG, WebP or GIF picture.` };
    if (pic.bytes.length > PICTURE_BYTES) return { pics: [], error: `"${file.name}" is too large. A picture can be 1 MB.` };
    pics.push(pic);
  }
  if (!user.mod && (await db.prepare('SELECT COUNT(*) AS n FROM images WHERE user_id = ? AND created > ?').bind(user.id, ago(864e5)).first()).n + pics.length > PICTURES_A_DAY) return { pics: [], error: `You can post ${PICTURES_A_DAY} pictures a day.` };
  const room = (parseInt(env.FORUM_PICTURES_MB || '300', 10) || 300) * 1e6;
  if ((await db.prepare('SELECT COALESCE(SUM(size), 0) AS n FROM images').first()).n + pics.reduce((n, x) => n + x.bytes.length, 0) > room) return { pics: [], error: 'The forum has no room for more pictures. Please tell a moderator.' };
  return { pics, error: '' };
}
const storePictures = (db, postId, user, pics) => pics.flatMap((pic) => [
  db.prepare('INSERT INTO images (key, post_id, user_id, type, size, created) VALUES (?, ?, ?, ?, ?, ?)').bind(random(8), postId, user.id, pic.type, pic.bytes.length, now()),
  db.prepare('INSERT INTO image_data (id, data) VALUES (last_insert_rowid(), ?)').bind(pic.bytes.buffer.slice(pic.bytes.byteOffset, pic.bytes.byteOffset + pic.bytes.length))]);
/** The two statements that take away the pictures of the posts a condition picks. */
const dropPictures = (db, where, ...values) => [
  db.prepare(`DELETE FROM image_data WHERE id IN (SELECT id FROM images WHERE ${where})`).bind(...values),
  db.prepare(`DELETE FROM images WHERE ${where}`).bind(...values)];
/** The pictures of these posts, by post. */
async function picturesOf(db, ids) {
  const by = new Map();
  for (let i = 0; i < ids.length; i += 80) {
    const some = ids.slice(i, i + 80);
    for (const row of (await db.prepare(`SELECT id, key, type, post_id FROM images WHERE post_id IN (${some.map(() => '?').join(',')}) ORDER BY id`).bind(...some).all()).results) by.set(row.post_id, [...(by.get(row.post_id) || []), row]);
  }
  return by;
}
const src = (i) => `/forum/img/${i.id}-${i.key}.${i.type === 'jpeg' ? 'jpg' : i.type}`;
const showPictures = (list, name) => list?.length ? `<div class="pics">${list.map((i) => `<a href="${src(i)}"><img src="${src(i)}" alt="Picture posted by ${esc(name)}" loading="lazy"></a>`).join('')}</div>` : '';

// ---------------------------------------------------------------------------------------------- page
function page({ title, user, body, crumbs = [], status = 200, headers = {} }) {
  const trail = [['/forum', 'Forum'], ...crumbs].map(([href, text]) => href ? `<a href="${href}">${esc(text)}</a>` : `<span>${esc(text)}</span>`).join('<i>/</i>');
  const who = user
    ? `<a class="me" href="${member(user.name)}">${esc(user.name)}${user.mod ? ' (moderator)' : ''}</a><a href="/forum/messages"${user.unread ? ' class="new"' : ''}>Messages${user.unread ? ` (${user.unread})` : ''}</a><a href="/forum/account">Account</a>${user.mod ? `<a href="/forum/mod"${user.queue ? ' class="new"' : ''}>Moderate${user.queue ? ` (${user.queue})` : ''}</a>` : ''}<form method="post" action="/forum/logout"><button class="linkish">Log out</button></form>`
    : `<a href="/forum/login">Log in</a><a href="/forum/join">Join</a>`;
  const find = '<a href="/forum/search">Search</a>';
  const html = `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${esc(title)}: Modus Operandi forum</title>
<link rel="stylesheet" href="/fonts/fonts.css">
<link rel="stylesheet" href="/site.css">
</head>
<body class="forum">
<div class="grain" aria-hidden="true"></div>
<header class="top">
  <a class="brand" href="/">Modus Operandi</a>
  <nav><a href="/#programs">Programs</a><a href="/downloads.html">Downloads</a><a href="/forum">Forum</a></nav>
</header>
<main class="prog fmain">
  <div class="fbar"><nav class="crumbs" aria-label="Where you are">${trail}</nav><div class="who">${find}${who}</div></div>
  ${body}
  <footer class="ffoot"><a href="/privacy.html">Privacy</a></footer>
</main>
<script type="module" src="/js/forum-pictures.js"></script>
<script type="module" src="/js/forum-format.js"></script>
</body>
</html>`;
  return new Response(html, { status, headers: { 'content-type': 'text/html; charset=utf-8', 'cache-control': 'no-store', 'x-content-type-options': 'nosniff', 'referrer-policy': 'same-origin', 'content-security-policy': "default-src 'self'; style-src 'self'; font-src 'self'; script-src 'self' https://challenges.cloudflare.com; frame-src https://challenges.cloudflare.com; img-src 'self' data: blob:; base-uri 'none'; form-action 'self'", ...headers } });
}
const redirect = (to, headers = {}) => new Response(null, { status: 303, headers: { location: to, ...headers } });
const note = (text) => text ? `<p class="fnote" role="alert">${esc(text)}</p>` : '';
const pager = (base, pageNo, total) => {
  const pages = Math.max(1, Math.ceil(total / PER_PAGE));
  if (pages < 2) return '';
  const link = (n, text) => n === pageNo ? `<span>${text}</span>` : `<a href="${base}?page=${n}">${text}</a>`;
  return `<nav class="pager" aria-label="Pages">${pageNo > 1 ? link(pageNo - 1, 'Newer') : ''}<span>Page ${pageNo} of ${pages}</span>${pageNo < pages ? link(pageNo + 1, 'Older') : ''}</nav>`;
};
const problem = (user, status, title, text) => page({ title, user, status, body: `<h1>${esc(title)}</h1><p class="plead">${esc(text)}</p><p><a class="btn" href="/forum">Back to the forum</a></p>` });

// ------------------------------------------------------------------------------------------- session
async function currentUser(request, env) {
  const token = /(?:^|;\s*)mo_s=([0-9a-f]{64})/.exec(request.headers.get('cookie') || '')?.[1];
  if (!token) return null;
  const row = await env.DB.prepare('SELECT u.* FROM sessions s JOIN users u ON u.id = s.user_id WHERE s.token_hash = ? AND s.expires > ?').bind(await sha(token), now()).first();
  if (!row || row.banned) return null;
  const mod = isMod(env, row.name);
  const unread = (await env.DB.prepare('SELECT COUNT(*) AS n FROM messages WHERE to_id = ? AND seen = 0').bind(row.id).first()).n;
  const queue = !mod ? 0 : (await env.DB.prepare('SELECT (SELECT COUNT(*) FROM posts WHERE held = 1 AND deleted = 0) + (SELECT COUNT(*) FROM reports WHERE done = 0) AS n').first()).n;
  return { ...row, unread, queue, mod, trusted: !!row.trusted || mod };
}
async function startSession(env, userId) {
  const token = random();
  const expires = new Date(Date.now() + SESSION_DAYS * 864e5).toISOString();
  await env.DB.prepare('INSERT INTO sessions (token_hash, user_id, expires) VALUES (?, ?, ?)').bind(await sha(token), userId, expires).run();
  return { 'set-cookie': `mo_s=${token}; Path=/forum; Max-Age=${SESSION_DAYS * 86400}; HttpOnly; Secure; SameSite=Lax` };
}
// ---------------------------------------------------------------------------------------------- mail
// The forum sends one kind of mail: the link to set a new password. It goes out through a mail
// service's web API, Resend by default, Brevo with MAIL_PROVIDER = "brevo". Without MAIL_API_KEY
// and MAIL_FROM there is no mail, and a moderator hands out new passwords as before.
const mailReady = (env) => !!(env.MAIL_API_KEY && env.MAIL_FROM);
async function sendMail(env, to, subject, body) {
  const brevo = env.MAIL_PROVIDER === 'brevo';
  const from = String(env.MAIL_FROM);
  const named = /^(.*)<([^>]+)>\s*$/.exec(from);
  const message = brevo
    ? { sender: { name: named?.[1].trim() || undefined, email: (named?.[2] || from).trim() }, to: [{ email: to }], subject, textContent: body }
    : { from, to: [to], subject, text: body };
  try {
    const sent = await fetch(env.MAIL_API_URL || (brevo ? 'https://api.brevo.com/v3/smtp/email' : 'https://api.resend.com/emails'), {
      method: 'POST', body: JSON.stringify(message),
      headers: { 'content-type': 'application/json', ...(brevo ? { 'api-key': env.MAIL_API_KEY } : { authorization: `Bearer ${env.MAIL_API_KEY}` }) } });
    if (!sent.ok) console.error('forum: the mail was not sent', sent.status, (await sent.text()).slice(0, 300));
    return sent.ok;
  } catch (e) { console.error('forum: the mail was not sent', String(e)); return false; }
}

async function humanCheck(env, form, request) {
  if (!env.TURNSTILE_SITE_KEY || !env.TURNSTILE_SECRET) return true;
  const body = new FormData();
  body.set('secret', env.TURNSTILE_SECRET);
  body.set('response', String(form.get('cf-turnstile-response') || ''));
  body.set('remoteip', request.headers.get('cf-connecting-ip') || '');
  const res = await fetch('https://challenges.cloudflare.com/turnstile/v0/siteverify', { method: 'POST', body });
  return (await res.json()).success === true;
}
const turnstile = (env) => env.TURNSTILE_SITE_KEY && env.TURNSTILE_SECRET
  ? `<div class="cf-turnstile" data-sitekey="${esc(env.TURNSTILE_SITE_KEY)}" data-theme="dark"></div><script src="https://challenges.cloudflare.com/turnstile/v0/api.js" async defer></script>` : '';

const tooSoon = (user) => user.last_post_at && Date.now() - Date.parse(user.last_post_at) < POST_GAP_SECONDS * 1000 ? `Wait ${POST_GAP_SECONDS} seconds between two posts.` : '';
/** Why this user may not send this private message now, or ''. */
function refusePost(user, text) {
  if (tooSoon(user)) return tooSoon(user);
  if (user.post_count < LINKS_AFTER_POSTS && !user.mod && hasLink(text)) return `Your first ${LINKS_AFTER_POSTS} posts cannot hold links. This keeps spam out.`;
  return '';
}
/** Why this user may not post in the forum now, or ''. */
async function refuse(db, user) {
  if (user.mod) return '';
  if (tooSoon(user)) return tooSoon(user);
  const waiting = (await db.prepare('SELECT COUNT(*) AS n FROM posts WHERE user_id = ? AND held = 1 AND deleted = 0').bind(user.id).first()).n;
  return waiting >= HELD_AT_ONCE ? 'Your earlier posts are still waiting for a moderator. Post again once they are approved.' : '';
}
/** A post waits for a moderator when its writer is new, or has few posts and put a link or a picture in it. */
const mustHold = (env, user, text, pictures = 0) => !user.mod && ((approveFirst(env) && !user.trusted) || (user.post_count < LINKS_AFTER_POSTS && (pictures || hasLink(text)))) ? 1 : 0;
const stamp = (env, user, at, held = 0) => env.DB.prepare(held ? 'UPDATE users SET last_post_at = ? WHERE id = ?' : 'UPDATE users SET post_count = post_count + 1, last_post_at = ? WHERE id = ?').bind(at, user.id);
const waitNote = '<p class="fnote">Waiting for a moderator. Until it is approved, only you and the moderators see this.</p>';

// --------------------------------------------------------------------------------------------- forms
const field = (label, name, { type = 'text', value = '', hint = '', max = 80, auto = 'off', required = true } = {}) =>
  `<label class="ff"><span>${label}</span><input type="${type}" name="${name}" value="${esc(value)}" maxlength="${max}" autocomplete="${auto}"${required ? ' required' : ''}>${hint ? `<small>${hint}</small>` : ''}</label>`;
const HELP = '**bold**, *italic*, `code`, &gt; quote, - list, [words](https://link). A blank line starts a new paragraph. Put code between ``` lines.';
const picker = (left = PICTURES_A_POST) => left < 1 ? '' : `<label class="ff"><span>Pictures (optional)</span><input type="file" name="pictures" accept="image/jpeg,image/png,image/webp,image/gif" multiple><small>Up to ${left}: JPEG, PNG, WebP or GIF, 1 MB each. Large photos are made smaller first.</small></label>`;
const area = (label, name, value = '', hint = HELP) =>
  `<label class="ff"><span>${label}</span><textarea name="${name}" rows="9" maxlength="20000" required data-markup>${esc(value)}</textarea><small>${hint}</small></label>`;

// -------------------------------------------------------------------------------------------- routes
export async function onRequest({ request, env, params, waitUntil }) {
  const url = new URL(request.url);
  const path = [].concat(params.path || []).filter(Boolean).map((part) => { try { return decodeURIComponent(part); } catch { return part; } });
  const post = request.method === 'POST';
  if (!['GET', 'HEAD', 'POST'].includes(request.method)) return new Response('Method not allowed', { status: 405 });
  if (!env.DB) return problem(null, 503, 'The forum is not set up yet', 'The database is not connected.');
  // A form may only be sent from this site's own pages.
  if (post && request.headers.get('origin') !== url.origin) return new Response('Forbidden', { status: 403 });

  // ---- a picture: its address holds a random key, so it cannot be guessed
  if (path[0] === 'img' && !post) {
    const m = /^(\d+)-([0-9a-f]{16})\.(jpg|png|webp|gif)$/.exec(path[1] || '');
    const row = m && await env.DB.prepare('SELECT i.type, d.data FROM images i JOIN image_data d ON d.id = i.id WHERE i.id = ? AND i.key = ?').bind(m[1], m[2]).first();
    if (!row) return new Response('Not found', { status: 404 });
    return new Response(new Uint8Array(row.data), { headers: { 'content-type': `image/${row.type}`, 'cache-control': 'public, max-age=86400', 'x-content-type-options': 'nosniff', 'content-security-policy': "default-src 'none'; sandbox", 'content-disposition': 'inline' } });
  }

  const user = await currentUser(request, env);
  // A post with no form in it is read as an empty form, not as a crash.
  const form = post ? await request.formData().catch(() => new FormData()) : null;
  const text = (name, max) => String(form?.get(name) ?? '').trim().slice(0, max);
  const pageNo = Math.max(1, parseInt(url.searchParams.get('page') || '1', 10) || 1);
  const db = env.DB;
  const [a, b, c] = path;
  const loginFirst = () => redirect(`/forum/login?next=${encodeURIComponent(url.pathname)}`);

  // ---- how a text will look: the Preview button sends it here, so the page and a post are made by the same code
  if (a === 'preview') {
    if (!post || !user) return new Response('Forbidden', { status: 403 });
    return new Response(format(text('body', 20000)), { headers: { 'content-type': 'text/html; charset=utf-8', 'cache-control': 'no-store', 'x-content-type-options': 'nosniff' } });
  }

  // ---- front page
  if (!a) {
    const cats = (await db.prepare(`SELECT c.*, (SELECT COUNT(*) FROM threads t WHERE t.category_id = c.id AND t.deleted = 0 AND t.held = 0) AS threads,
      (SELECT MAX(t.last_post_at) FROM threads t WHERE t.category_id = c.id AND t.deleted = 0 AND t.held = 0) AS last FROM categories c ORDER BY c.position`).all()).results;
    const recent = (await db.prepare(`SELECT t.id, t.title, t.last_post_at, t.reply_count, c.title AS cat, u.name FROM threads t
      JOIN categories c ON c.id = t.category_id JOIN users u ON u.id = t.last_user_id WHERE t.deleted = 0 AND t.held = 0 ORDER BY t.last_post_at DESC LIMIT 8`).all()).results;
    const body = `<h1>Forum</h1>
      <p class="plead">Questions, answers and things to share about the Modus Operandi programs. Reading is open to everyone. To write, make an account: a name and a password are enough.</p>
      <form class="fsearch" method="get" action="/forum/search">${field('Search the forum', 'q', { required: false })}<button class="btn">Search</button></form>
      <h2>Categories</h2>
      <ul class="flist">${cats.map((k) => `<li><a class="frow" href="/forum/c/${k.slug}"><span class="ft"><b>${esc(k.title)}</b><small>${esc(k.about)}</small></span><span class="fm">${k.threads} ${k.threads === 1 ? 'thread' : 'threads'}</span><span class="fm">${k.last ? day(k.last) : 'Nothing yet'}</span></a></li>`).join('')}</ul>
      <h2>Newest</h2>
      ${recent.length ? `<ul class="flist">${recent.map(threadRow).join('')}</ul>` : '<p class="fempty">No threads yet.</p>'}`;
    return page({ title: 'Forum', user, body });
  }

  // ---- a category, and a new thread in it
  if (a === 'c' && b) {
    const cat = await db.prepare('SELECT * FROM categories WHERE slug = ?').bind(b).first();
    if (!cat) return problem(user, 404, 'No such category', 'This category does not exist.');
    const crumbs = [[`/forum/c/${cat.slug}`, cat.title]];
    if (c === 'new') {
      if (!user) return loginFirst();
      let error = '';
      const title = text('title', 120), bodyText = text('body', 20000);
      if (post) {
        const sent = await readPictures(db, env, user, form);
        error = sent.error ? sent.error : title.length < 4 ? 'Give the thread a title of at least four letters.' : bodyText.length < 2 ? 'Write something first.' : await refuse(db, user);
        if (!error) {
          const at = now();
          const held = mustHold(env, user, `${title} ${bodyText}`, sent.pics.length);
          const made = await db.prepare('INSERT INTO threads (category_id, user_id, title, created, last_post_at, last_user_id, held) VALUES (?, ?, ?, ?, ?, ?, ?)').bind(cat.id, user.id, title, at, at, user.id, held).run();
          const id = made.meta.last_row_id;
          const first = await db.prepare('INSERT INTO posts (thread_id, user_id, body, created, held) VALUES (?, ?, ?, ?, ?)').bind(id, user.id, bodyText, at, held).run();
          await db.batch([stamp(env, user, at, held), ...storePictures(db, first.meta.last_row_id, user, sent.pics)]);
          return redirect(`/forum/t/${id}`);
        }
      }
      return page({ title: `New thread in ${cat.title}`, user, crumbs: [...crumbs, ['', 'New thread']], status: error ? 400 : 200,
        body: `<h1>New thread</h1>${note(error)}<form class="fform" method="post" enctype="multipart/form-data">${field('Title', 'title', { value: title, max: 120 })}${area('Your message', 'body', bodyText)}${picker()}<button class="btn solid">Post the thread</button></form>` });
    }
    const total = (await db.prepare('SELECT COUNT(*) AS n FROM threads WHERE category_id = ? AND deleted = 0 AND held = 0').bind(cat.id).first()).n;
    const rows = (await db.prepare(`SELECT t.id, t.title, t.last_post_at, t.reply_count, t.pinned, t.locked, u.name FROM threads t JOIN users u ON u.id = t.last_user_id
      WHERE t.category_id = ? AND t.deleted = 0 AND t.held = 0 ORDER BY t.pinned DESC, t.last_post_at DESC LIMIT ? OFFSET ?`).bind(cat.id, PER_PAGE, (pageNo - 1) * PER_PAGE).all()).results;
    return page({ title: cat.title, user, crumbs: [['', cat.title]],
      body: `<div class="fhead"><div><h1>${esc(cat.title)}</h1><p class="plead">${esc(cat.about)}</p></div><a class="btn solid" href="/forum/c/${cat.slug}/new">New thread</a></div>
        ${rows.length ? `<ul class="flist">${rows.map(threadRow).join('')}</ul>` : '<p class="fempty">No threads here yet. Start the first one.</p>'}${pager(`/forum/c/${cat.slug}`, pageNo, total)}` });
  }

  // ---- a thread: read it, reply, moderate
  if (a === 't' && /^\d+$/.test(b || '')) {
    const thread = await db.prepare('SELECT t.*, c.slug, c.title AS cat FROM threads t JOIN categories c ON c.id = t.category_id WHERE t.id = ?').bind(b).first();
    if (!thread || (thread.deleted && !user?.mod) || (thread.held && !user?.mod && user?.id !== thread.user_id)) return problem(user, 404, 'No such thread', 'This thread does not exist, or was removed.');
    if (post && c === 'mod') {
      if (!user?.mod) return problem(user, 403, 'Not allowed', 'Only a moderator can do this.');
      const act = text('act', 20);
      const set = { pin: 'pinned = 1', unpin: 'pinned = 0', lock: 'locked = 1', unlock: 'locked = 0', remove: 'deleted = 1', restore: 'deleted = 0' }[act];
      if (set) await db.prepare(`UPDATE threads SET ${set} WHERE id = ?`).bind(thread.id).run();
      return redirect(act === 'remove' ? `/forum/c/${thread.slug}` : `/forum/t/${thread.id}`);
    }
    let error = '';
    const reply = text('body', 20000);
    if (post) {
      if (!user) return loginFirst();
      const sent = await readPictures(db, env, user, form);
      error = sent.error ? sent.error : thread.locked && !user.mod ? 'This thread is locked.' : thread.held && !user.mod ? 'This thread is waiting for a moderator.' : reply.length < 2 ? 'Write something first.' : await refuse(db, user);
      if (!error) {
        const at = now();
        const held = mustHold(env, user, reply, sent.pics.length);
        const made = await db.prepare('INSERT INTO posts (thread_id, user_id, body, created, held) VALUES (?, ?, ?, ?, ?)').bind(thread.id, user.id, reply, at, held).run();
        await db.batch([...storePictures(db, made.meta.last_row_id, user, sent.pics), ...(held ? [stamp(env, user, at, 1)] : [db.prepare('UPDATE threads SET reply_count = reply_count + 1, last_post_at = ?, last_user_id = ? WHERE id = ?').bind(at, user.id, thread.id), stamp(env, user, at)])]);
        const last = Math.ceil((thread.reply_count + 2) / PER_PAGE);
        return redirect(`/forum/t/${thread.id}${last > 1 ? `?page=${last}` : ''}#p${made.meta.last_row_id}`);
      }
    }
    const total = thread.reply_count + 1;
    const posts = (await db.prepare('SELECT p.*, u.name, u.post_count FROM posts p JOIN users u ON u.id = p.user_id WHERE p.thread_id = ?1 AND (p.held = 0 OR p.user_id = ?2 OR ?3 = 1) ORDER BY p.id LIMIT ?4 OFFSET ?5').bind(thread.id, user?.id ?? 0, user?.mod ? 1 : 0, PER_PAGE, (pageNo - 1) * PER_PAGE).all()).results;
    const modBar = user?.mod ? `<form class="modbar" method="post" action="/forum/t/${thread.id}/mod">${[[thread.pinned ? 'unpin' : 'pin', thread.pinned ? 'Unpin' : 'Pin'], [thread.locked ? 'unlock' : 'lock', thread.locked ? 'Unlock' : 'Lock'], [thread.deleted ? 'restore' : 'remove', thread.deleted ? 'Restore' : 'Remove thread']].map(([v, t]) => `<button class="btn small" name="act" value="${v}">${t}</button>`).join('')}</form>` : '';
    const pictures = await picturesOf(db, posts.map((p) => p.id));
    const list = posts.map((p) => {
      const mine = user && (user.id === p.user_id || user.mod);
      const tools = p.deleted ? '' : `<span class="ptools">${p.held && user?.mod ? `<form method="post" action="/forum/p/${p.id}/approve"><button class="linkish ok">Approve</button></form>` : ''}${mine ? `<a href="/forum/p/${p.id}/edit">Edit</a><form method="post" action="/forum/p/${p.id}/delete"><button class="linkish">Delete</button></form>` : ''}${user && user.id !== p.user_id && !p.held ? `<a href="/forum/report/post/${p.id}">Report</a>` : ''}</span>`;
      return `<article class="fpost${p.held ? ' held' : ''}" id="p${p.id}"><header><a class="by" href="${member(p.name)}">${esc(p.name)}</a><span>${when(p.created)}${p.edited ? `, edited ${day(p.edited)}` : ''}</span>${tools}</header>
        ${p.held && !p.deleted ? waitNote : ''}<div class="pbody">${p.deleted ? '<p class="gone">This post was removed.</p>' : format(p.body) + showPictures(pictures.get(p.id), p.name)}</div></article>`;
    }).join('');
    const box = thread.locked && !user?.mod ? '<p class="fempty">This thread is locked. No new replies.</p>'
      : user ? `<form class="fform" method="post" id="reply" enctype="multipart/form-data">${note(error)}${area('Your reply', 'body', error ? reply : '')}${picker()}<button class="btn solid">Post the reply</button></form>`
      : `<p class="fempty"><a href="/forum/login?next=${encodeURIComponent(url.pathname)}">Log in</a> or <a href="/forum/join">join</a> to reply.</p>`;
    return page({ title: thread.title, user, crumbs: [[`/forum/c/${thread.slug}`, thread.cat], ['', thread.title]], status: error ? 400 : 200,
      body: `<h1 class="ttitle">${esc(thread.title)}</h1><p class="tmeta">${[thread.pinned && 'Pinned', thread.locked && 'Locked', thread.deleted && 'Removed', thread.held && 'Waiting for a moderator'].filter(Boolean).join(', ')}</p>${modBar}${list}${pager(`/forum/t/${thread.id}`, pageNo, total)}${box}` });
  }

  // ---- a post: edit, delete
  if (a === 'p' && /^\d+$/.test(b || '') && (c === 'edit' || c === 'delete' || c === 'approve')) {
    const p = await db.prepare('SELECT p.*, t.title, t.locked, t.held AS thread_held, (SELECT MIN(id) FROM posts WHERE thread_id = p.thread_id) AS first_id FROM posts p JOIN threads t ON t.id = p.thread_id WHERE p.id = ?').bind(b).first();
    if (!p || p.deleted) return problem(user, 404, 'No such post', 'This post does not exist, or was removed.');
    if (!user || (user.id !== p.user_id && !user.mod)) return problem(user, 403, 'Not allowed', 'You can only change your own posts.');
    const back = form?.get('back') === 'mod' ? '/forum/mod' : `/forum/t/${p.thread_id}#p${p.id}`;
    const first = p.id === p.first_id;
    if (c === 'approve') {
      if (!user.mod) return problem(user, 403, 'Not allowed', 'Only a moderator can do this.');
      if (post && p.held) await db.batch([
        db.prepare('UPDATE posts SET held = 0 WHERE id = ?').bind(p.id),
        first ? db.prepare('UPDATE threads SET held = 0 WHERE id = ?').bind(p.thread_id)
          : db.prepare('UPDATE threads SET reply_count = reply_count + 1, last_post_at = MAX(last_post_at, ?1), last_user_id = CASE WHEN ?1 > last_post_at THEN ?2 ELSE last_user_id END WHERE id = ?3').bind(p.created, p.user_id, p.thread_id),
        db.prepare('UPDATE users SET trusted = 1, post_count = post_count + 1 WHERE id = ?').bind(p.user_id)]);
      return redirect(back);
    }
    if (c === 'delete') {
      if (post) await db.batch([
        db.prepare('UPDATE posts SET deleted = 1 WHERE id = ?').bind(p.id),
        ...dropPictures(db, 'post_id = ?', p.id),
        db.prepare("UPDATE reports SET done = 1 WHERE kind = 'post' AND target_id = ?").bind(p.id),
        ...(first && p.thread_held ? [db.prepare('UPDATE threads SET deleted = 1 WHERE id = ?').bind(p.thread_id)] : [])]);
      return redirect(back);
    }
    let error = '';
    const bodyText = post ? text('body', 20000) : p.body;
    const has = (await picturesOf(db, [p.id])).get(p.id) || [];
    if (post) {
      const early = user.post_count < LINKS_AFTER_POSTS && !user.mod;
      const gone = has.filter((i) => form.get(`drop${i.id}`));
      const sent = await readPictures(db, env, user, form, has.length - gone.length);
      error = sent.error ? sent.error : bodyText.length < 2 ? 'Write something first.'
        : early && !p.held && hasLink(bodyText) ? `Your first ${LINKS_AFTER_POSTS} posts cannot hold links.`
        : early && !p.held && sent.pics.length ? `Your first ${LINKS_AFTER_POSTS} posts cannot get pictures afterwards.` : '';
      if (!error) {
        await db.batch([db.prepare('UPDATE posts SET body = ?, edited = ? WHERE id = ?').bind(bodyText, now(), p.id),
          ...gone.flatMap((i) => dropPictures(db, 'id = ?', i.id)), ...storePictures(db, p.id, user, sent.pics)]);
        return redirect(`/forum/t/${p.thread_id}#p${p.id}`);
      }
    }
    return page({ title: 'Edit a post', user, crumbs: [[`/forum/t/${p.thread_id}`, p.title], ['', 'Edit']], status: error ? 400 : 200,
      body: `<h1>Edit your post</h1>${note(error)}<form class="fform" method="post" enctype="multipart/form-data">${area('Your message', 'body', bodyText)}
        ${has.length ? `<div class="pics edit">${has.map((i) => `<label><img src="${src(i)}" alt=""><span><input type="checkbox" name="drop${i.id}" value="1"> Remove</span></label>`).join('')}</div>` : ''}${picker(PICTURES_A_POST - has.length)}
        <button class="btn solid">Save</button> <a class="btn" href="/forum/t/${p.thread_id}#p${p.id}">Cancel</a></form>` });
  }

  // ---- search
  if (a === 'search') {
    const q = (url.searchParams.get('q') || '').trim().slice(0, 100);
    const words = [...new Set(q.toLowerCase().split(/\s+/).filter((w) => w.length > 1))].slice(0, 6);
    let found = [], error = '';
    if (words.length) {
      const ip = await ipHash(request, env);
      if (await tries(db, ip, 'search', 3e5) >= SEARCHES) error = 'Too many searches from your connection. Try again in a few minutes.';
      else {
        await mark(db, ip, 'search');
        // A word counts when it is in the post, or in the thread's title for the thread's first post.
        const each = words.map((w, i) => `(instr(lower(p.body), ?${i + 1}) > 0 OR (instr(lower(t.title), ?${i + 1}) > 0 AND p.id = (SELECT MIN(id) FROM posts WHERE thread_id = t.id)))`).join(' AND ');
        found = (await db.prepare(`SELECT p.id, p.body, p.created, p.thread_id, t.title, u.name FROM posts p JOIN threads t ON t.id = p.thread_id JOIN users u ON u.id = p.user_id
          WHERE p.deleted = 0 AND p.held = 0 AND t.deleted = 0 AND t.held = 0 AND ${each} ORDER BY p.id DESC LIMIT ${PER_PAGE + 1} OFFSET ${(pageNo - 1) * PER_PAGE}`).bind(...words).all()).results;
      }
    }
    const more = found.length > PER_PAGE;
    const lit = (t) => { let h = esc(t); for (const w of words) h = h.replace(new RegExp(esc(w).replace(/[.*+?^${}()|[\]\\]/g, '\\$&'), 'gi'), (m) => `\u0001${m}\u0002`); return h.replace(/\u0001/g, '<mark>').replace(/\u0002/g, '</mark>'); };
    const piece = (body) => { const flat = body.replace(/\s+/g, ' '); const first = Math.min(...words.map((w) => { const i = flat.toLowerCase().indexOf(w); return i < 0 ? Infinity : i; })); const from = Number.isFinite(first) ? Math.max(0, first - 70) : 0; return `${from ? '…' : ''}${flat.slice(from, from + 220)}${flat.length > from + 220 ? '…' : ''}`; };
    const link = (n, t) => `<a href="/forum/search?q=${encodeURIComponent(q)}&amp;page=${n}">${t}</a>`;
    return page({ title: 'Search', user, crumbs: [['', 'Search']], status: error ? 429 : 200, headers: { 'x-robots-tag': 'noindex' },
      body: `<h1>Search</h1><form class="fsearch" method="get">${field('Words to find', 'q', { value: q, required: false, max: 100 })}<button class="btn solid">Search</button></form>${note(error)}
        ${!words.length ? (q ? '<p class="fempty">Use words of two letters or more.</p>' : '') : !found.length && !error ? '<p class="fempty">Nothing found. All the words must be in one post.</p>'
          : `<ul class="flist">${found.slice(0, PER_PAGE).map((x) => `<li><a class="frow hit" href="/forum/t/${x.thread_id}#p${x.id}"><span class="ft"><b>${lit(x.title)}</b><small>${lit(piece(x.body))}</small></span><span class="fm">${esc(x.name)}</span><span class="fm">${day(x.created)}</span></a></li>`).join('')}</ul>`}
        ${pageNo > 1 || more ? `<nav class="pager">${pageNo > 1 ? link(pageNo - 1, 'Newer') : ''}<span>Page ${pageNo}</span>${more ? link(pageNo + 1, 'Older') : ''}</nav>` : ''}` });
  }

  // ---- a member's page
  if (a === 'u' && b) {
    const who = await db.prepare('SELECT id, name, about, created, post_count, banned, gone FROM users WHERE name = ?').bind(b).first();
    if (!who) return problem(user, 404, 'No such member', 'Nobody has this name.');
    const started = (await db.prepare(`SELECT t.id, t.title, t.last_post_at, t.reply_count, t.held, c.title AS cat, u.name FROM threads t JOIN categories c ON c.id = t.category_id
      JOIN users u ON u.id = t.last_user_id WHERE t.user_id = ?1 AND t.deleted = 0 AND (t.held = 0 OR ?2 = 1) ORDER BY t.id DESC LIMIT 10`).bind(who.id, user && (user.mod || user.id === who.id) ? 1 : 0).all()).results;
    const act = !user || who.gone ? '' : user.id === who.id ? '<a class="btn" href="/forum/account">Change your page</a>' : `<a class="btn solid" href="/forum/messages/${encodeURIComponent(who.name)}">Send a message</a>`;
    return page({ title: who.name, user, crumbs: [['', who.name]],
      body: `<div class="fhead"><div><h1 class="ttitle">${esc(who.name)}</h1><p class="tmeta">Member since ${day(who.created)}. ${who.post_count} ${who.post_count === 1 ? 'post' : 'posts'}.${who.gone ? ' This member left.' : who.banned ? ' Blocked.' : ''}</p></div>${act}</div>
        ${who.about ? `<div class="pbody">${format(who.about)}</div>` : ''}
        <h2>Threads started</h2>${started.length ? `<ul class="flist">${started.map(threadRow).join('')}</ul>` : '<p class="fempty">None yet.</p>'}` });
  }

  // ---- private messages
  if (a === 'messages') {
    if (!user) return redirect(`/forum/login?next=${encodeURIComponent('/forum/messages')}`);
    if (!b) {
      const talks = (await db.prepare(`SELECT u.name, m.body, m.created, m.from_id, k.unseen FROM (
          SELECT other, MAX(id) AS last_id, SUM(unseen) AS unseen FROM (
            SELECT CASE WHEN from_id = ?1 THEN to_id ELSE from_id END AS other, id, CASE WHEN to_id = ?1 AND seen = 0 THEN 1 ELSE 0 END AS unseen
            FROM messages WHERE from_id = ?1 OR to_id = ?1) GROUP BY other) k
        JOIN messages m ON m.id = k.last_id JOIN users u ON u.id = k.other ORDER BY k.last_id DESC LIMIT 100`).bind(user.id).all()).results;
      const short = (t) => t.length > 90 ? `${t.slice(0, 90)}…` : t;
      return page({ title: 'Messages', user, crumbs: [['', 'Messages']],
        body: `<h1>Messages</h1><p class="plead">Private messages between you and one other member. No page shows them to anyone else. If you report a message, the moderators see that one message.</p>
          ${talks.length ? `<ul class="flist">${talks.map((t) => `<li><a class="frow${t.unseen ? ' unseen' : ''}" href="/forum/messages/${encodeURIComponent(t.name)}"><span class="ft"><b>${esc(t.name)}</b><small>${t.from_id === user.id ? 'You: ' : ''}${esc(short(t.body.replace(/\s+/g, ' ')))}</small></span><span class="fm">${t.unseen ? `${t.unseen} new` : ''}</span><span class="fm">${day(t.created)}</span></a></li>`).join('')}</ul>`
            : '<p class="fempty">No messages yet. To write to someone, open their page from one of their posts and choose "Send a message".</p>'}` });
    }
    const other = await db.prepare('SELECT id, name, banned FROM users WHERE name = ?').bind(b).first();
    if (!other || other.id === user.id) return problem(user, 404, 'No such member', other ? 'You cannot write to yourself.' : 'Nobody has this name.');
    const here = `/forum/messages/${encodeURIComponent(other.name)}`;
    const iIgnore = !!(await db.prepare('SELECT 1 FROM ignores WHERE user_id = ? AND ignored_id = ?').bind(user.id, other.id).first());
    let error = '';
    const bodyText = text('body', 5000);
    if (post && form.has('act')) {
      const act = text('act', 20);
      if (act === 'ignore') await db.prepare('INSERT OR IGNORE INTO ignores (user_id, ignored_id) VALUES (?, ?)').bind(user.id, other.id).run();
      if (act === 'hear') await db.prepare('DELETE FROM ignores WHERE user_id = ? AND ignored_id = ?').bind(user.id, other.id).run();
      return redirect(here);
    }
    if (post) {
      const theyIgnore = await db.prepare('SELECT 1 FROM ignores WHERE user_id = ? AND ignored_id = ?').bind(other.id, user.id).first();
      const known = await db.prepare('SELECT 1 FROM messages WHERE (from_id = ?1 AND to_id = ?2) OR (from_id = ?2 AND to_id = ?1) LIMIT 1').bind(user.id, other.id).first();
      const fresh = known || user.mod ? 0 : (await db.prepare(`SELECT COUNT(*) AS n FROM (SELECT to_id, MIN(created) AS first FROM messages WHERE from_id = ? GROUP BY to_id) WHERE first > ?`).bind(user.id, new Date(Date.now() - 864e5).toISOString()).first()).n;
      error = bodyText.length < 1 ? 'Write something first.'
        : other.banned ? 'This member cannot read messages.'
        : approveFirst(env) && !user.trusted && !known ? 'You can start a private conversation once a moderator has approved your first post.'
        : iIgnore ? 'You ignore this member. Stop ignoring them to write to them.'
        : theyIgnore ? 'This member does not take messages from you.'
        : fresh >= NEW_PEOPLE_A_DAY ? `You can write to ${NEW_PEOPLE_A_DAY} new people a day. Try again tomorrow.`
        : refusePost(user, bodyText);
      if (!error) {
        const at = now();
        await db.batch([db.prepare('INSERT INTO messages (from_id, to_id, body, created) VALUES (?, ?, ?, ?)').bind(user.id, other.id, bodyText, at),
          db.prepare('UPDATE users SET last_post_at = ? WHERE id = ?').bind(at, user.id)]);
        return redirect(`${here}#end`);
      }
    }
    const total = (await db.prepare('SELECT COUNT(*) AS n FROM messages WHERE (from_id = ?1 AND to_id = ?2) OR (from_id = ?2 AND to_id = ?1)').bind(user.id, other.id).first()).n;
    const rows = (await db.prepare(`SELECT * FROM messages WHERE (from_id = ?1 AND to_id = ?2) OR (from_id = ?2 AND to_id = ?1) ORDER BY id DESC LIMIT ?3 OFFSET ?4`).bind(user.id, other.id, PER_PAGE, (pageNo - 1) * PER_PAGE).all()).results.reverse();
    await db.prepare('UPDATE messages SET seen = 1 WHERE to_id = ? AND from_id = ? AND seen = 0').bind(user.id, other.id).run();
    const list = rows.map((m) => `<article class="fpost msg${m.from_id === user.id ? ' mine' : ''}"><header><b>${m.from_id === user.id ? 'You' : esc(other.name)}</b><span>${when(m.created)}</span>${m.from_id === user.id ? '' : `<span class="ptools"><a href="/forum/report/message/${m.id}">Report</a></span>`}</header><div class="pbody">${format(m.body)}</div></article>`).join('');
    return page({ title: `Messages with ${other.name}`, user, crumbs: [['/forum/messages', 'Messages'], ['', other.name]], status: error ? 400 : 200,
      body: `<div class="fhead"><div><h1 class="ttitle">Messages with <a href="${member(other.name)}">${esc(other.name)}</a></h1><p class="tmeta">Private. Only the two of you can read this.</p></div>
          <form method="post"><button class="btn small" name="act" value="${iIgnore ? 'hear' : 'ignore'}">${iIgnore ? 'Stop ignoring' : 'Ignore this member'}</button></form></div>
        ${pager(here, pageNo, total)}${list || '<p class="fempty">No messages between you yet.</p>'}<span id="end"></span>
        ${iIgnore ? '<p class="fempty">You ignore this member: they cannot write to you.</p>' : `<form class="fform" method="post">${note(error)}${area('Your message', 'body', error ? bodyText : '', 'Plain text. Only this member can read it.')}<button class="btn solid">Send</button></form>`}` });
  }

  // ---- report a post or a private message to the moderators
  if (a === 'report' && (b === 'post' || b === 'message') && /^\d+$/.test(c || '')) {
    if (!user) return loginFirst();
    const it = b === 'post'
      ? await db.prepare('SELECT p.id, p.body, p.thread_id, u.name FROM posts p JOIN users u ON u.id = p.user_id JOIN threads t ON t.id = p.thread_id WHERE p.id = ? AND p.deleted = 0 AND p.held = 0 AND t.deleted = 0 AND t.held = 0').bind(c).first()
      : await db.prepare('SELECT m.id, m.body, u.name FROM messages m JOIN users u ON u.id = m.from_id WHERE m.id = ? AND m.to_id = ?').bind(c, user.id).first();
    if (!it) return problem(user, 404, 'Nothing to report', 'This does not exist, or was removed.');
    const back = b === 'post' ? `/forum/t/${it.thread_id}#p${it.id}` : `/forum/messages/${encodeURIComponent(it.name)}`;
    let error = '';
    if (post) {
      const today = (await db.prepare('SELECT COUNT(*) AS n FROM reports WHERE reporter_id = ? AND created > ?').bind(user.id, ago(864e5)).first()).n;
      if (today >= REPORTS_A_DAY) error = `You can report ${REPORTS_A_DAY} things a day.`;
      else {
        await db.prepare('INSERT OR IGNORE INTO reports (reporter_id, kind, target_id, reason, created) VALUES (?, ?, ?, ?, ?)').bind(user.id, b, it.id, text('reason', 500), now()).run();
        return page({ title: 'Reported', user, crumbs: [['', 'Reported']], body: `<h1>Reported</h1><p class="plead">The moderators will look at it. Thank you.</p><p><a class="btn" href="${back}">Back</a></p>` });
      }
    }
    return page({ title: 'Report', user, crumbs: [['', 'Report']], status: error ? 400 : 200,
      body: `<h1>Report this ${b === 'post' ? 'post' : 'message'}</h1><p class="plead">${b === 'post' ? 'For spam, abuse, or anything that should not be here.' : 'The moderators will see this one message, and nothing else of your conversation.'}</p>${note(error)}
        <article class="fpost held"><header><b>${esc(it.name)}</b></header><div class="pbody">${format(it.body)}</div></article>
        <form class="fform" method="post"><label class="ff"><span>What is wrong with it (optional)</span><textarea name="reason" rows="3" maxlength="500"></textarea></label><button class="btn solid">Report to the moderators</button> <a class="btn" href="${back}">Cancel</a></form>` });
  }

  // ---- join, log in, log out, account
  const next = (() => { const n = url.searchParams.get('next') || text('next', 200) || '/forum'; return /^\/forum(\/[\w\-/%.]*)?$/.test(n) && !n.includes('//') ? n : '/forum'; })();
  if (a === 'join') {
    if (user) return redirect('/forum');
    let error = '';
    const name = text('name', 24), email = text('email', 120);
    if (post) {
      const password = String(form.get('password') || '');
      const ip = await ipHash(request, env);
      error = form.get('website') ? 'Could not make the account.'
        : !/^[A-Za-z0-9][A-Za-z0-9 _.-]{1,22}[A-Za-z0-9]$/.test(name) ? 'A name is 3 to 24 letters, digits, spaces, dots, dashes or underscores.'
        : password.length < 10 ? 'Use a password of at least 10 characters.'
        : password.length > 200 ? 'That password is too long.'
        : email && !/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(email) ? 'That email address does not look right. You can also leave it empty.'
        : await tries(db, ip, 'join', 36e5) >= joinsAnHour(env) ? 'Too many new accounts from your connection. Try again in an hour.'
        : !(await humanCheck(env, form, request)) ? 'The check that you are a person did not pass. Try again.' : '';
      if (!error && await db.prepare('SELECT 1 FROM users WHERE name = ?').bind(name).first()) error = 'That name is taken.';
      if (!error) {
        const salt = random(16);
        const made = await db.prepare('INSERT INTO users (name, pass_hash, pass_salt, email, created) VALUES (?, ?, ?, ?, ?)').bind(name, await hashPassword(password, salt), salt, email, now()).run();
        await mark(db, ip, 'join');
        return redirect(next, await startSession(env, made.meta.last_row_id));
      }
    }
    return page({ title: 'Join', user, crumbs: [['', 'Join']], status: error ? 400 : 200,
      body: `<h1>Join the forum</h1>${note(error)}<form class="fform narrow" method="post"><input type="hidden" name="next" value="${esc(next)}">
        ${field('Name', 'name', { value: name, max: 24, auto: 'username', hint: 'Shown beside your posts.' })}
        ${field('Password', 'password', { type: 'password', max: 200, auto: 'new-password', hint: 'At least 10 characters.' })}
        ${field('Email (optional)', 'email', { type: 'email', value: email, max: 120, auto: 'email', required: false, hint: mailReady(env) ? 'Never shown. Only used to mail you a link when you lose your password.' : 'Never shown. Only used if you lose your password and ask a moderator for a new one.' })}
        <label class="hp" aria-hidden="true">Leave this empty <input name="website" tabindex="-1" autocomplete="off"></label>
        ${turnstile(env)}<p class="fsmall">What the forum stores about you is on the <a href="/privacy.html">privacy page</a>.${approveFirst(env) ? ' A moderator reads your first post before it shows.' : ''}</p><button class="btn solid">Make the account</button></form><p class="fempty">Already have one? <a href="/forum/login">Log in</a>.</p>` });
  }
  if (a === 'login') {
    if (user) return redirect(next);
    let error = '';
    const name = text('name', 24);
    if (post) {
      const ip = await ipHash(request, env);
      await db.prepare('DELETE FROM attempts WHERE at < ?').bind(ago(864e5)).run();
      const row = await db.prepare('SELECT * FROM users WHERE name = ?').bind(name).first();
      if (await tries(db, ip, 'login', 36e5) >= WRONG_AN_HOUR) error = 'Too many wrong tries from your connection. Try again in an hour.';
      else if (row && row.locked_until > now()) error = `Too many wrong passwords. This name is locked until ${row.locked_until.slice(11, 16)} UTC.`;
      else {
        const good = row && row.pass_hash && await hashPassword(String(form.get('password') || '').slice(0, 200), row.pass_salt) === row.pass_hash;
        if (good && !row.banned) {
          await db.prepare('UPDATE users SET fails = 0 WHERE id = ?').bind(row.id).run();
          return redirect(next, await startSession(env, row.id));
        }
        if (good) error = 'This account is blocked.';
        else {
          await mark(db, ip, 'login');
          const locks = row && row.fails + 1 >= LOGIN_TRIES;
          if (row) await db.prepare('UPDATE users SET fails = ?, locked_until = ? WHERE id = ?').bind(locks ? 0 : row.fails + 1, locks ? new Date(Date.now() + LOCK_MINUTES * 6e4).toISOString() : '', row.id).run();
          error = locks ? `Too many wrong passwords. This name is locked for ${LOCK_MINUTES} minutes.` : 'The name or the password is not right.';
        }
      }
    }
    return page({ title: 'Log in', user, crumbs: [['', 'Log in']], status: error ? 400 : 200,
      body: `<h1>Log in</h1>${note(error)}<form class="fform narrow" method="post"><input type="hidden" name="next" value="${esc(next)}">
        ${field('Name', 'name', { value: name, max: 24, auto: 'username' })}${field('Password', 'password', { type: 'password', max: 200, auto: 'current-password' })}
        <button class="btn solid">Log in</button></form><p class="fempty">No account yet? <a href="/forum/join">Join</a>. Lost your password? ${mailReady(env) ? '<a href="/forum/reset">Get a link by mail</a>.' : 'Ask a moderator for a new one.'}</p>` });
  }
  if (a === 'logout' && post) {
    const token = /(?:^|;\s*)mo_s=([0-9a-f]{64})/.exec(request.headers.get('cookie') || '')?.[1];
    if (token) await db.prepare('DELETE FROM sessions WHERE token_hash = ?').bind(await sha(token)).run();
    return redirect('/forum', { 'set-cookie': 'mo_s=; Path=/forum; Max-Age=0; HttpOnly; Secure; SameSite=Lax' });
  }
  if (a === 'account') {
    if (!user) return redirect('/forum/login?next=/forum/account');
    let error = '', done = '', leaveError = '';
    if (post && form.has('leave')) {
      if (await hashPassword(String(form.get('leave')).slice(0, 200), user.pass_salt) !== user.pass_hash) leaveError = 'The password is not right. The account is not deleted.';
      else {
        await db.batch([
          ...(form.get('posts') ? [...dropPictures(db, 'user_id = ?', user.id), db.prepare('UPDATE posts SET deleted = 1 WHERE user_id = ?').bind(user.id), db.prepare('UPDATE threads SET deleted = 1 WHERE user_id = ?').bind(user.id)] : []),
          db.prepare('DELETE FROM messages WHERE from_id = ?1 OR to_id = ?1').bind(user.id),
          db.prepare('DELETE FROM ignores WHERE user_id = ?1 OR ignored_id = ?1').bind(user.id),
          db.prepare('DELETE FROM reports WHERE reporter_id = ?').bind(user.id),
          db.prepare('DELETE FROM resets WHERE user_id = ?').bind(user.id),
          db.prepare('DELETE FROM sessions WHERE user_id = ?').bind(user.id),
          // "#" cannot be in a name someone chooses, so nobody can take this one.
          db.prepare("UPDATE users SET name = ?, pass_hash = '', pass_salt = ?, email = '', about = '', gone = 1, banned = 1 WHERE id = ?").bind(`former member #${user.id}`, random(16), user.id)]);
        return redirect('/forum', { 'set-cookie': 'mo_s=; Path=/forum; Max-Age=0; HttpOnly; Secure; SameSite=Lax' });
      }
    }
    if (post && form.has('about')) {
      await db.prepare('UPDATE users SET about = ? WHERE id = ?').bind(text('about', 300), user.id).run();
      return redirect(member(user.name));
    }
    let mailError = '';
    if (post && form.has('email')) {
      const email = text('email', 120);
      mailError = await hashPassword(String(form.get('confirm') || '').slice(0, 200), user.pass_salt) !== user.pass_hash ? 'The password is not right. The address is not changed.'
        : email && !/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(email) ? 'That email address does not look right.' : '';
      if (!mailError) {
        // A link that was mailed to the old address stops working with it.
        await db.batch([db.prepare('UPDATE users SET email = ? WHERE id = ?').bind(email, user.id), db.prepare('DELETE FROM resets WHERE user_id = ?').bind(user.id)]);
        return redirect('/forum/account');
      }
    }
    if (post && form.has('old')) {
      const old = String(form.get('old') || ''), fresh = String(form.get('password') || '');
      error = await hashPassword(old.slice(0, 200), user.pass_salt) !== user.pass_hash ? 'The current password is not right.' : fresh.length < 10 || fresh.length > 200 ? 'Use a new password of 10 to 200 characters.' : '';
      if (!error) {
        const salt = random(16);
        await db.batch([db.prepare('UPDATE users SET pass_hash = ?, pass_salt = ? WHERE id = ?').bind(await hashPassword(fresh, salt), salt, user.id), db.prepare('DELETE FROM sessions WHERE user_id = ?').bind(user.id)]);
        return redirect('/forum/login');
      }
    }
    return page({ title: 'Account', user, crumbs: [['', 'Account']], status: error || leaveError || mailError ? 400 : 200,
      body: `<h1>${esc(user.name)}</h1><p class="plead">Member since ${day(user.created)}. ${user.post_count} ${user.post_count === 1 ? 'post' : 'posts'}.</p><h2>About you</h2><form class="fform" method="post"><label class="ff"><span>A line or two, shown on your page</span><textarea name="about" rows="3" maxlength="300">${esc(user.about)}</textarea><small>For example the synths you use. Plain text.</small></label><button class="btn">Save</button></form>
        <h2>Email address</h2>${note(mailError)}
        <form class="fform narrow" method="post">${field('Email (optional)', 'email', { type: 'email', value: post && form.has('email') ? text('email', 120) : user.email, max: 120, auto: 'email', required: false, hint: mailReady(env) ? 'Never shown. A link to set a new password is mailed here when you ask for one.' : 'Never shown. Only moderators see it.' })}${field('Your password, to confirm', 'confirm', { type: 'password', max: 200, auto: 'current-password' })}<button class="btn">Save the address</button></form>
        <h2>Change your password</h2>${note(error)}${done}
        <form class="fform narrow" method="post">${field('Current password', 'old', { type: 'password', max: 200, auto: 'current-password' })}${field('New password', 'password', { type: 'password', max: 200, auto: 'new-password', hint: 'At least 10 characters. You log in again afterwards.' })}<button class="btn solid">Change it</button></form>
        <h2>Delete your account</h2>${note(leaveError)}
        <p class="fempty">This removes your name, your password, your email address, the line about you and all your private messages, for both sides. Your posts stay, under "former member", unless you tick the box. It cannot be undone.</p>
        <form class="fform narrow" method="post"><label class="fcheck"><input type="checkbox" name="posts" value="1"> Also remove my posts and the threads I started</label>
        ${field('Your password, to confirm', 'leave', { type: 'password', max: 200, auto: 'current-password' })}<button class="btn">Delete my account</button></form>` });
  }

  // ---- a new password by mail
  if (a === 'reset') {
    if (!mailReady(env)) return problem(user, 404, 'Not available', 'This forum sends no mail. Ask a moderator for a new password.');
    const crumbs = [['/forum/login', 'Log in'], ['', 'New password']];
    if (b) {
      // The link from the mail. It works once, for an hour.
      const row = /^[0-9a-f]{64}$/.test(b) && await db.prepare('SELECT u.id, u.name FROM resets r JOIN users u ON u.id = r.user_id WHERE r.token_hash = ? AND r.expires > ? AND u.gone = 0 AND u.banned = 0').bind(await sha(b), now()).first();
      if (!row) return problem(user, 404, 'This link no longer works', 'A link works once, for an hour. Ask for a new one from the log in page.');
      let error = '';
      if (post) {
        const fresh = String(form.get('password') || '');
        error = fresh.length < 10 || fresh.length > 200 ? 'Use a password of 10 to 200 characters.' : '';
        if (!error) {
          const salt = random(16);
          await db.batch([
            db.prepare("UPDATE users SET pass_hash = ?, pass_salt = ?, fails = 0, locked_until = '' WHERE id = ?").bind(await hashPassword(fresh, salt), salt, row.id),
            db.prepare('DELETE FROM resets WHERE user_id = ?').bind(row.id),
            db.prepare('DELETE FROM sessions WHERE user_id = ?').bind(row.id)]);
          return redirect('/forum', await startSession(env, row.id));
        }
      }
      return page({ title: 'New password', user, crumbs, status: error ? 400 : 200,
        body: `<h1>New password</h1><p class="plead">For the account ${esc(row.name)}.</p>${note(error)}<form class="fform narrow" method="post">${field('New password', 'password', { type: 'password', max: 200, auto: 'new-password', hint: 'At least 10 characters.' })}<button class="btn solid">Set the password</button></form>` });
    }
    let error = '', done = false;
    if (post) {
      const email = text('email', 120);
      const ip = await ipHash(request, env);
      error = !/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(email) ? 'That email address does not look right.'
        : await tries(db, ip, 'reset', 36e5) >= RESETS_AN_HOUR ? 'Too many requests from your connection. Try again in an hour.'
        : !(await humanCheck(env, form, request)) ? 'The check that you are a person did not pass. Try again.' : '';
      if (!error) {
        await mark(db, ip, 'reset');
        // The answer is the same whether the address is known or not, and it does not wait for the mail.
        const work = (async () => {
          await db.prepare('DELETE FROM resets WHERE expires < ?').bind(now()).run();
          const people = (await db.prepare(`SELECT id, name FROM users u WHERE email = ? COLLATE NOCASE AND gone = 0 AND banned = 0
            AND NOT EXISTS (SELECT 1 FROM resets r WHERE r.user_id = u.id AND r.created > ?) ORDER BY id LIMIT 3`).bind(email, ago(RESET_GAP_MINUTES * 6e4)).all()).results;
          if (!people.length) return;
          const links = [];
          for (const who of people) {
            const token = random();
            await db.prepare('INSERT INTO resets (token_hash, user_id, created, expires) VALUES (?, ?, ?, ?)').bind(await sha(token), who.id, now(), new Date(Date.now() + RESET_MINUTES * 6e4).toISOString()).run();
            links.push(`${people.length > 1 ? `For the account ${who.name}:\n` : ''}${url.origin}/forum/reset/${token}`);
          }
          const sent = await sendMail(env, email, 'A new password for the Modus Operandi forum',
            `Someone asked for a new password for ${people.length > 1 ? 'your accounts' : `the account ${people[0].name}`} on the Modus Operandi forum.\n\nTo set one, open this link within ${RESET_MINUTES} minutes:\n\n${links.join('\n\n')}\n\nIf you did not ask for this, do nothing. Your password stays as it is.\n`);
          // A mail that did not go out must not keep the member waiting ten minutes for the next one.
          if (!sent) await db.prepare(`DELETE FROM resets WHERE user_id IN (${people.map(() => '?').join(',')})`).bind(...people.map((w) => w.id)).run();
        })();
        if (waitUntil) waitUntil(work); else await work;
        done = true;
      }
    }
    return page({ title: 'New password', user, crumbs, status: error ? 400 : 200,
      body: done ? `<h1>Look at your mail</h1><p class="plead">If an account has this address, a mail with a link is on its way. The link works for an hour.</p><p class="fempty">Nothing after a few minutes? Look in the spam folder. If you gave no address when you joined, ask a moderator for a new password.</p><p><a class="btn" href="/forum/login">Back to log in</a></p>`
        : `<h1>New password</h1><p class="plead">Give the email address of your account. You get a mail with a link to set a new password.</p>${note(error)}
          <form class="fform narrow" method="post">${field('Email address', 'email', { type: 'email', value: post ? text('email', 120) : '', max: 120, auto: 'email' })}${turnstile(env)}<button class="btn solid">Send the link</button></form>
          <p class="fempty">No address on your account? Ask a moderator for a new password.</p>` });
  }

  // ---- moderators: what waits, what was reported, the newest posts, and people
  if (a === 'mod') {
    if (!user?.mod) return problem(user, 403, 'Not allowed', 'This page is for moderators.');
    const crumbs = [['/forum/mod', 'Moderate']];
    // Everything by one person, gone in one step: asked for on a page of its own, since it cannot be undone by a click.
    if (b === 'wipe' && /^\d+$/.test(c || '')) {
      const target = await db.prepare('SELECT * FROM users WHERE id = ? AND gone = 0').bind(c).first();
      if (!target || isMod(env, target.name)) return problem(user, 404, 'Not possible', 'There is no such member, or they are a moderator.');
      if (post) {
        await db.batch([
          db.prepare('UPDATE users SET banned = 1 WHERE id = ?').bind(target.id),
          db.prepare('DELETE FROM sessions WHERE user_id = ?').bind(target.id),
          db.prepare("UPDATE reports SET done = 1 WHERE (kind = 'post' AND target_id IN (SELECT id FROM posts WHERE user_id = ?1)) OR (kind = 'message' AND target_id IN (SELECT id FROM messages WHERE from_id = ?1))").bind(target.id),
          db.prepare('UPDATE posts SET deleted = 1 WHERE user_id = ?').bind(target.id),
          ...dropPictures(db, 'user_id = ?', target.id),
          db.prepare('UPDATE threads SET deleted = 1 WHERE user_id = ?').bind(target.id),
          db.prepare('DELETE FROM messages WHERE from_id = ?').bind(target.id)]);
        return redirect('/forum/mod');
      }
      const n = await db.prepare('SELECT (SELECT COUNT(*) FROM posts WHERE user_id = ?1 AND deleted = 0) AS posts, (SELECT COUNT(*) FROM threads WHERE user_id = ?1 AND deleted = 0) AS threads, (SELECT COUNT(*) FROM messages WHERE from_id = ?1) AS messages').bind(target.id).first();
      return page({ title: 'Remove everything', user, crumbs: [...crumbs, ['', target.name]],
        body: `<h1 class="ttitle">Remove everything by ${esc(target.name)}?</h1><p class="plead">This blocks ${esc(target.name)} and removes ${n.posts} ${n.posts === 1 ? 'post' : 'posts'}, ${n.threads} ${n.threads === 1 ? 'thread' : 'threads'} with all their replies, and ${n.messages} private ${n.messages === 1 ? 'message' : 'messages'} they sent. The posts cannot be brought back from here.</p>
          <form class="modbar" method="post"><button class="btn solid">Block and remove everything</button><a class="btn" href="/forum/mod">Cancel</a></form>` });
    }
    let told = '';
    if (post) {
      const act = text('act', 20);
      const target = await db.prepare('SELECT * FROM users WHERE id = ? AND gone = 0').bind(text('user', 12)).first();
      const free = target && !isMod(env, target.name);
      if (act === 'done') await db.prepare('UPDATE reports SET done = 1 WHERE id = ?').bind(text('report', 12)).run();
      else if (act === 'delmsg') {
        // Only a message someone reported can be reached here.
        const r = await db.prepare("SELECT target_id FROM reports WHERE id = ? AND kind = 'message'").bind(text('report', 12)).first();
        if (r) await db.batch([db.prepare('DELETE FROM messages WHERE id = ?').bind(r.target_id), db.prepare("UPDATE reports SET done = 1 WHERE kind = 'message' AND target_id = ?").bind(r.target_id)]);
      } else if (free && (act === 'block' || act === 'unblock')) {
        await db.batch([db.prepare('UPDATE users SET banned = ? WHERE id = ?').bind(act === 'block' ? 1 : 0, target.id), db.prepare('DELETE FROM sessions WHERE user_id = ?').bind(target.id)]);
        told = `${target.name} is ${act === 'block' ? 'blocked' : 'no longer blocked'}.`;
      } else if (free && act === 'password') {
        const temp = random(6), salt = random(16);
        await db.batch([db.prepare("UPDATE users SET pass_hash = ?, pass_salt = ?, fails = 0, locked_until = '' WHERE id = ?").bind(await hashPassword(temp, salt), salt, target.id), db.prepare('DELETE FROM sessions WHERE user_id = ?').bind(target.id)]);
        told = `${target.name} has a new password: ${temp}. Give it to them; they should change it after logging in.`;
      } else if (target && !free) told = 'A moderator cannot be blocked or changed here.';
      if (!told) return redirect('/forum/mod');
    }
    const held = (await db.prepare(`SELECT p.id, p.body, p.created, p.thread_id, u.id AS uid, u.name, t.title FROM posts p JOIN users u ON u.id = p.user_id JOIN threads t ON t.id = p.thread_id
      WHERE p.held = 1 AND p.deleted = 0 ORDER BY p.id LIMIT 50`).all()).results;
    const reported = (await db.prepare(`SELECT r.id AS rid, r.kind, r.reason, ru.name AS reporter, p.id, p.body, p.created, p.thread_id, u.id AS uid, u.name, t.title FROM reports r JOIN users ru ON ru.id = r.reporter_id
      JOIN posts p ON p.id = r.target_id JOIN users u ON u.id = p.user_id JOIN threads t ON t.id = p.thread_id WHERE r.done = 0 AND r.kind = 'post'
      UNION ALL SELECT r.id, r.kind, r.reason, ru.name, m.id, m.body, m.created, 0, u.id, u.name, '' FROM reports r JOIN users ru ON ru.id = r.reporter_id
      JOIN messages m ON m.id = r.target_id JOIN users u ON u.id = m.from_id WHERE r.done = 0 AND r.kind = 'message' ORDER BY 1 LIMIT 50`).all()).results;
    const newest = (await db.prepare(`SELECT p.id, p.body, p.created, p.thread_id, u.id AS uid, u.name, t.title FROM posts p JOIN users u ON u.id = p.user_id JOIN threads t ON t.id = p.thread_id
      WHERE p.deleted = 0 AND p.held = 0 ORDER BY p.id DESC LIMIT 30`).all()).results;
    const pictures = await picturesOf(db, [...held, ...newest, ...reported.filter((x) => x.kind === 'post')].map((x) => x.id));
    const find = url.searchParams.get('q') || '';
    const people = (await db.prepare('SELECT id, name, email, banned, post_count, created FROM users WHERE gone = 0 AND name LIKE ? ORDER BY id DESC LIMIT 50').bind(`%${find}%`).all()).results;
    const wipe = (x) => isMod(env, x.name) ? '' : `<a class="btn small" href="/forum/mod/wipe/${x.uid ?? x.id}">Remove everything by ${esc(x.name)}</a>`;
    const where = (x) => x.thread_id ? `in <a href="/forum/t/${x.thread_id}#p${x.id}">${esc(x.title)}</a>` : 'in a private message';
    const item = (x, extra, buttons) => `<li class="mitem"><header><a class="by" href="${member(x.name)}">${esc(x.name)}</a><span>${when(x.created)}, ${where(x)}</span></header>${extra}
      <div class="pbody">${format(x.body)}${x.thread_id ? showPictures(pictures.get(x.id), x.name) : ''}</div><form class="modbar" method="post"><input type="hidden" name="back" value="mod">${buttons}${wipe(x)}</form></li>`;
    const del = (x) => `<button class="btn small" formaction="/forum/p/${x.id}/delete">Delete</button>`;
    return page({ title: 'Moderate', user, crumbs: [['', 'Moderate']],
      body: `<h1>Moderate</h1>${told ? `<p class="fnote">${esc(told)}</p>` : ''}
        <h2>Waiting for approval</h2>${held.length ? `<ul class="flist" id="held">${held.map((x) => item(x, '', `<button class="btn small solid" formaction="/forum/p/${x.id}/approve">Approve</button>${del(x)}`)).join('')}</ul>` : '<p class="fempty">Nothing waits.</p>'}
        <h2>Reported</h2>${reported.length ? `<ul class="flist" id="reported">${reported.map((x) => item(x, `<p class="why">Reported by ${esc(x.reporter)}${x.reason ? `: ${esc(x.reason)}` : ''}</p>`,
          `<input type="hidden" name="report" value="${x.rid}">${x.kind === 'post' ? del(x) : '<button class="btn small" name="act" value="delmsg" formaction="/forum/mod">Delete this message</button>'}<button class="btn small" name="act" value="done" formaction="/forum/mod">Nothing wrong</button>`)).join('')}</ul>` : '<p class="fempty">No reports.</p>'}
        <h2>Newest posts</h2>${newest.length ? `<ul class="flist" id="newest">${newest.map((x) => item(x, '', del(x))).join('')}</ul>` : '<p class="fempty">No posts yet.</p>'}
        <h2>People</h2><form class="fsearch" method="get">${field('Find a name', 'q', { value: find, required: false })}<button class="btn">Find</button></form>
        <ul class="flist" id="people">${people.map((p) => `<li><div class="frow"><span class="ft"><b>${esc(p.name)}</b><small>${esc(p.email || 'no email')}, joined ${day(p.created)}, ${p.post_count} posts${p.banned ? ', blocked' : ''}</small></span>
          <form method="post" class="modbar"><input type="hidden" name="user" value="${p.id}"><button class="btn small" name="act" value="${p.banned ? 'unblock' : 'block'}">${p.banned ? 'Unblock' : 'Block'}</button><button class="btn small" name="act" value="password">New password</button>${wipe(p)}</form></div></li>`).join('')}</ul>` });
  }

  return problem(user, 404, 'Page not found', 'There is nothing at this address.');
}

function threadRow(t) {
  const marks = [t.held && 'Waiting for a moderator', t.pinned && 'Pinned', t.locked && 'Locked'].filter(Boolean).join(', ');
  return `<li><a class="frow" href="/forum/t/${t.id}"><span class="ft"><b>${esc(t.title)}</b><small>${marks ? `${marks}. ` : ''}${t.cat ? `${esc(t.cat)}. ` : ''}Last post by ${esc(t.name)}</small></span><span class="fm">${t.reply_count} ${t.reply_count === 1 ? 'reply' : 'replies'}</span><span class="fm">${day(t.last_post_at)}</span></a></li>`;
}
