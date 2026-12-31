// Synca online configs: ONE Cloudflare Worker + ONE D1 database (both free). Setup: see README.md in this folder.
//
// API (JSON in and out, CORS open):
//   GET    /health                        {ok:true}
//   GET    /configs?sort=top|new&q=&page=0&voter=<id>     {configs:[{id,name,desc,author,likes,downloads,size,mod,created,liked}], page, pages, total}
//   GET    /configs/<id>[?dl=1]           {id,name,desc,author,code,likes,downloads,mod,created}   (dl=1 counts a download)
//   POST   /configs                       {name,desc,code,author,mod}  ->  {id, token}   the token is shown ONCE, the game keeps it
//   PUT    /configs/<id>   (X-Token)      {name?,desc?,code?}
//   DELETE /configs/<id>   (X-Token, or X-Admin = the ADMIN_KEY variable: moderators can remove anything)
//   POST   /configs/<id>/like             {voter}  ->  {likes, liked}   (toggles; one like per voter id)
//
// Variables (Worker > Settings > Variables, all optional): ADMIN_KEY (a long secret for removing configs), MAX_POSTS_PER_HOUR (default 8 per address),
// MAX_CONFIGS (default 5000 stored in total), SALT (any text, used to hash addresses).
//
// v2 (Synca 1.78.0, SYNCa ONLINE): one library for three kinds of content. The /configs API above stays for older Synca builds.
//   GET    /items?kind=cfg|macro|profile&q=&author=&sort=new|popular&page=0&mod=1.78   {items:[summary...], page, pages, total}
//   GET    /items/<id>[?dl=1]             summary + content    (dl=1 counts a real download: the only number "popular" sorts by)
//   POST   /items                         {kind,name,desc,author,mod,modes,content} -> {id, token}  (409 + {id} when the same content exists)
//   DELETE /items/<id>   (X-Token, or X-Admin)   unpublish
//   POST   /items/<id>/report             {reporter, reason}  -> {reports, hidden}   (REPORTS_TO_HIDE reports hide it, default 5)
//   POST   /items/<id>/restore  (X-Admin) shows a hidden item again
// Variables: MAX_ITEMS (default 20000), REPORTS_TO_HIDE (default 5), MAX_REPORTS_PER_HOUR (default 30).
// Nothing uploaded is ever run: every kind is checked here (format, size, characters) and again in the game before it is saved or used.

const PAGE_SIZE = 6;
const MAX_NAME = 40;
const MAX_DESC = 200;
const MAX_CODE = 24000;

const CORS = {
  'access-control-allow-origin': '*',
  'access-control-allow-headers': 'content-type,x-token,x-admin',
  'access-control-allow-methods': 'GET,POST,PUT,DELETE,OPTIONS',
};

function reply(data, status = 200) {
  return new Response(JSON.stringify(data), { status, headers: { 'content-type': 'application/json; charset=utf-8', ...CORS } });
}

function fail(message, status = 400) {
  return reply({ error: message }, status);
}

// text from the outside: no control characters, no angle brackets, one line, cut to length
function clean(value, max) {
  return String(value ?? '').replace(/[\u0000-\u001f\u007f<>]/g, ' ').replace(/\s+/g, ' ').trim().slice(0, max);
}

async function sha256(text) {
  const bytes = new TextEncoder().encode(text);
  const hash = await crypto.subtle.digest('SHA-256', bytes);
  return [...new Uint8Array(hash)].map((b) => b.toString(16).padStart(2, '0')).join('');
}

function randomHex(bytes) {
  const data = new Uint8Array(bytes);
  crypto.getRandomValues(data);
  return [...data].map((b) => b.toString(16).padStart(2, '0')).join('');
}

// a setup code is "synca1;" then key=value pairs; only the characters those can contain are accepted
function validCode(code) {
  return typeof code === 'string' && code.length > 20 && code.length <= MAX_CODE && code.startsWith('synca1;') && /^[A-Za-z0-9_.:=;,+\- ]+$/.test(code);
}

let schemaReady = false;
async function ensureSchema(env) {
  if (schemaReady) return;
  await env.DB.batch([
    env.DB.prepare(
      'CREATE TABLE IF NOT EXISTS configs (id TEXT PRIMARY KEY, name TEXT NOT NULL, description TEXT NOT NULL, author TEXT NOT NULL, code TEXT NOT NULL, ' +
        'owner TEXT NOT NULL, likes INTEGER NOT NULL DEFAULT 0, downloads INTEGER NOT NULL DEFAULT 0, created INTEGER NOT NULL, updated INTEGER NOT NULL, ' +
        "mod_ver TEXT NOT NULL DEFAULT '', size INTEGER NOT NULL DEFAULT 0)"
    ),
    env.DB.prepare('CREATE TABLE IF NOT EXISTS likes (config_id TEXT NOT NULL, voter TEXT NOT NULL, PRIMARY KEY (config_id, voter))'),
    env.DB.prepare('CREATE TABLE IF NOT EXISTS rate (ip TEXT NOT NULL, bucket INTEGER NOT NULL, n INTEGER NOT NULL, PRIMARY KEY (ip, bucket))'),
    env.DB.prepare('CREATE INDEX IF NOT EXISTS configs_top ON configs (likes DESC, downloads DESC)'),
    env.DB.prepare('CREATE INDEX IF NOT EXISTS configs_new ON configs (created DESC)'),
    env.DB.prepare(
      'CREATE TABLE IF NOT EXISTS items (id TEXT PRIMARY KEY, kind TEXT NOT NULL, name TEXT NOT NULL, description TEXT NOT NULL, author TEXT NOT NULL, ' +
        'content TEXT NOT NULL, sha TEXT NOT NULL, owner TEXT NOT NULL, downloads INTEGER NOT NULL DEFAULT 0, reports INTEGER NOT NULL DEFAULT 0, ' +
        "hidden INTEGER NOT NULL DEFAULT 0, created INTEGER NOT NULL, updated INTEGER NOT NULL, mod_ver TEXT NOT NULL DEFAULT '', " +
        "format INTEGER NOT NULL DEFAULT 1, modes TEXT NOT NULL DEFAULT '', level TEXT NOT NULL DEFAULT '', size INTEGER NOT NULL DEFAULT 0)"
    ),
    env.DB.prepare('CREATE TABLE IF NOT EXISTS reports (item_id TEXT NOT NULL, reporter TEXT NOT NULL, reason TEXT NOT NULL, created INTEGER NOT NULL, PRIMARY KEY (item_id, reporter))'),
    env.DB.prepare('CREATE INDEX IF NOT EXISTS items_new ON items (kind, hidden, created DESC)'),
    env.DB.prepare('CREATE INDEX IF NOT EXISTS items_popular ON items (kind, hidden, downloads DESC)'),
    env.DB.prepare('CREATE UNIQUE INDEX IF NOT EXISTS items_sha ON items (kind, sha)'),
  ]);
  schemaReady = true;
}

// ---------------------------------------------------------------- v2: the library (cfg, macro, profile)

const ITEM_PAGE = 6;   // the game's list shows 6 rows a page
const MAX_MACRO = 1900000;   // a D1 value holds at most 2 000 000 bytes
const MAX_PROFILE = 400000;
const MODE_WORDS = ['cube', 'ship', 'ball', 'ufo', 'wave', 'robot', 'spider', 'swing', 'dual', '2player', 'platformer'];

// only printable ASCII, tabs and line breaks (both Synca text formats are plain ASCII)
function plainText(text) {
  return /^[\x20-\x7e\t\r\n]*$/.test(text);
}

function firstLines(text, n) {
  return text.split('\n', n).map((l) => l.replace(/\r$/, ''));
}

// a Synca macro file (macro_core.hpp): "SYNCA-MACRO 2", key lines, "events N", then N event lines ... "end"
function checkMacro(text) {
  if (typeof text !== 'string' || text.length < 40 || text.length > MAX_MACRO) return { error: 'a macro must be between 40 bytes and 1.9 MB' };
  if (!plainText(text)) return { error: 'a macro is plain text' };
  const head = firstLines(text, 40);
  if (head[0] !== 'SYNCA-MACRO 2') return { error: 'that is not a Synca macro of format 2' };
  if (!/\nevents \d+\r?\n/.test(text)) return { error: 'the macro has no events section' };
  if (!/\nend\r?\n?$/.test(text)) return { error: 'the macro file is cut off (no end line)' };
  const meta = { level: '', tps: 0 };
  for (const line of head) {
    if (line.startsWith('level ')) meta.level = clean(line.slice(6), 60);
    if (line.startsWith('tps ')) meta.tps = parseInt(line.slice(4), 10) || 0;
  }
  return { meta };
}

// a Synca buffer profile (online_core.hpp): "SYNCA-PROFILE 1", "level <id> <name>", "memory N", N lines of 7 numbers, "adaptive ...", "end"
function checkProfile(text) {
  if (typeof text !== 'string' || text.length < 20 || text.length > MAX_PROFILE) return { error: 'a buffer profile must be between 20 bytes and 400 KB' };
  if (!plainText(text)) return { error: 'a buffer profile is plain text' };
  const lines = text.replace(/\r/g, '').split('\n');
  if (lines[0] !== 'SYNCA-PROFILE 1') return { error: 'that is not a Synca buffer profile of format 1' };
  const level = lines.find((l) => l.startsWith('level '));
  if (!level) return { error: 'the profile names no level' };
  const memory = lines.find((l) => l.startsWith('memory '));
  const n = memory ? parseInt(memory.slice(7), 10) : -1;
  if (!(n >= 0 && n <= 200000)) return { error: 'the profile has no valid memory section' };
  const start = lines.indexOf(memory) + 1;
  for (let i = start; i < start + n; ++i) {
    if (!/^-?\d+( \d+){6}$/.test(lines[i] || '')) return { error: 'line ' + (i + 1) + ' of the profile is not a memory row' };
  }
  if (!lines.includes('end')) return { error: 'the profile file is cut off (no end line)' };
  return { meta: { level: clean(level.slice(6), 60), tps: 0 } };
}

function checkContent(kind, content) {
  if (kind === 'cfg') return validCode(content) ? { meta: { level: '', tps: 0 } } : { error: 'that is not a Synca setup code' };
  if (kind === 'macro') return checkMacro(content);
  if (kind === 'profile') return checkProfile(content);
  return { error: 'unknown kind (cfg, macro or profile)' };
}

function itemSummary(row) {
  return {
    id: row.id,
    kind: row.kind,
    name: row.name,
    desc: row.description,
    author: row.author,
    downloads: row.downloads,
    size: row.size,
    mod: row.mod_ver,
    format: row.format,
    modes: row.modes ? row.modes.split(',') : [],
    level: row.level,
    created: row.created,
  };
}

async function limited(request, env, suffix, max) {
  const address = request.headers.get('cf-connecting-ip') || 'unknown';
  const key = (await sha256(address + (env.SALT || 'synca'))).slice(0, 18) + suffix;
  const bucket = Math.floor(Date.now() / 3600000);
  const used = (await env.DB.prepare('SELECT n FROM rate WHERE ip = ? AND bucket = ?').bind(key, bucket).first('n')) || 0;
  if (used >= max) return true;
  await env.DB.prepare('INSERT INTO rate (ip, bucket, n) VALUES (?, ?, 1) ON CONFLICT (ip, bucket) DO UPDATE SET n = n + 1').bind(key, bucket).run();
  await env.DB.prepare('DELETE FROM rate WHERE bucket < ?').bind(bucket - 24).run();
  return false;
}

async function listItems(url, env) {
  const kind = url.searchParams.get('kind');
  if (!['cfg', 'macro', 'profile'].includes(kind)) return fail('kind must be cfg, macro or profile');
  const sort = url.searchParams.get('sort') === 'popular' ? 'popular' : 'new';
  const query = clean(url.searchParams.get('q'), 40).replace(/[%_\\]/g, ' ');
  const author = clean(url.searchParams.get('author'), 24).replace(/[%_\\]/g, ' ');
  const mod = clean(url.searchParams.get('mod'), 16);
  const page = Math.max(0, Math.min(5000, parseInt(url.searchParams.get('page') || '0', 10) || 0));
  const where = ['kind = ?', 'hidden = 0'];
  const binds = [kind];
  if (query) {
    where.push('(name LIKE ? OR level LIKE ?)');
    binds.push(`%${query}%`, `%${query}%`);
  }
  if (author) {
    where.push('author LIKE ?');
    binds.push(`%${author}%`);
  }
  // compatibility filter: the same major.minor Synca line ("1.78" matches v1.78.x)
  if (/^\d+\.\d+$/.test(mod)) {
    where.push("(mod_ver LIKE ? OR mod_ver LIKE ?)");
    binds.push(`v${mod}.%`, `${mod}.%`);
  }
  const clause = 'WHERE ' + where.join(' AND ');
  const order = sort === 'popular' ? 'downloads DESC, created DESC' : 'created DESC';
  const total = (await env.DB.prepare(`SELECT COUNT(*) AS n FROM items ${clause}`).bind(...binds).first('n')) || 0;
  const rows = await env.DB.prepare(
    `SELECT id, kind, name, description, author, downloads, size, mod_ver, format, modes, level, created FROM items ${clause} ORDER BY ${order} ` +
      `LIMIT ${ITEM_PAGE} OFFSET ${page * ITEM_PAGE}`
  )
    .bind(...binds)
    .all();
  return reply({ items: (rows.results || []).map(itemSummary), page, pages: Math.max(1, Math.ceil(total / ITEM_PAGE)), total });
}

async function createItem(request, env) {
  const body = await request.json().catch(() => null);
  if (!body || typeof body !== 'object') return fail('the request was not JSON');
  const kind = String(body.kind || '');
  const name = clean(body.name, MAX_NAME);
  const description = clean(body.desc, MAX_DESC);
  const author = clean(body.author, 24) || 'player';
  const mod = clean(body.mod, 16);
  const modes = (Array.isArray(body.modes) ? body.modes : []).map((m) => String(m).toLowerCase()).filter((m) => MODE_WORDS.includes(m));
  const content = typeof body.content === 'string' ? body.content : '';
  if (name.length < 2) return fail('the name needs at least 2 letters');
  const checked = checkContent(kind, kind === 'cfg' ? content.trim() : content);
  if (checked.error) return fail(checked.error);

  const count = (await env.DB.prepare('SELECT COUNT(*) AS n FROM items').first('n')) || 0;
  if (count >= parseInt(env.MAX_ITEMS || '20000', 10)) return fail('the server is full, ask the owner to clean it up', 507);
  const sha = await sha256(content);
  const same = await env.DB.prepare('SELECT id FROM items WHERE kind = ? AND sha = ?').bind(kind, sha).first('id');
  if (same) return reply({ error: 'the same content is already published', id: same }, 409);
  if (await limited(request, env, 'P', parseInt(env.MAX_POSTS_PER_HOUR || '8', 10))) return fail('too many uploads from this address, try again in an hour', 429);

  const id = randomHex(8);
  const token = randomHex(20);
  const owner = await sha256(token);
  const now = Math.floor(Date.now() / 1000);
  const format = kind === 'macro' ? 2 : 1;   // macro format 2 (macro_core.hpp), setup code 1, profile 1
  await env.DB.prepare(
    'INSERT INTO items (id, kind, name, description, author, content, sha, owner, downloads, reports, hidden, created, updated, mod_ver, format, modes, level, size) ' +
      'VALUES (?, ?, ?, ?, ?, ?, ?, ?, 0, 0, 0, ?, ?, ?, ?, ?, ?, ?)'
  )
    .bind(id, kind, name, description, author, content, sha, owner, now, now, mod, format, modes.join(','), checked.meta.level, content.length)
    .run();
  return reply({ id, token });
}

async function oneItem(request, env, id, action) {
  const row = await env.DB.prepare('SELECT * FROM items WHERE id = ?').bind(id).first();
  if (!row) return fail('that item does not exist (any more)', 404);
  const url = new URL(request.url);
  const admin = !!(request.headers.get('x-admin') && env.ADMIN_KEY && request.headers.get('x-admin') === env.ADMIN_KEY);

  if (action === 'report') {
    if (request.method !== 'POST') return fail('use POST', 405);
    const body = await request.json().catch(() => ({}));
    const reporter = clean(body && body.reporter, 40);
    const reason = clean(body && body.reason, 120) || 'no reason given';
    if (reporter.length < 8) return fail('no reporter id');
    if (await limited(request, env, 'R', parseInt(env.MAX_REPORTS_PER_HOUR || '30', 10))) return fail('too many reports from this address, try again in an hour', 429);
    await env.DB.prepare('INSERT OR IGNORE INTO reports (item_id, reporter, reason, created) VALUES (?, ?, ?, ?)')
      .bind(id, reporter, reason, Math.floor(Date.now() / 1000))
      .run();
    const reports = (await env.DB.prepare('SELECT COUNT(*) AS n FROM reports WHERE item_id = ?').bind(id).first('n')) || 0;
    const hidden = reports >= parseInt(env.REPORTS_TO_HIDE || '5', 10) ? 1 : row.hidden;
    await env.DB.prepare('UPDATE items SET reports = ?, hidden = ? WHERE id = ?').bind(reports, hidden, id).run();
    return reply({ reports, hidden: !!hidden });
  }
  if (action === 'restore') {
    if (!admin) return fail('only a moderator can restore an item', 403);
    await env.DB.batch([env.DB.prepare('UPDATE items SET hidden = 0, reports = 0 WHERE id = ?').bind(id), env.DB.prepare('DELETE FROM reports WHERE item_id = ?').bind(id)]);
    return reply({ ok: true });
  }
  if (request.method === 'GET') {
    if (row.hidden && !admin) return fail('that item was hidden after reports', 410);
    if (url.searchParams.get('dl') === '1') {
      await env.DB.prepare('UPDATE items SET downloads = downloads + 1 WHERE id = ?').bind(id).run();
      row.downloads += 1;
    }
    return reply({ ...itemSummary(row), content: row.content, sha: row.sha });
  }
  if (request.method === 'DELETE') {
    const token = request.headers.get('x-token');
    const mine = !!token && (await sha256(token)) === row.owner;
    if (!mine && !admin) return fail('only the one who published it can remove it', 403);
    await env.DB.batch([env.DB.prepare('DELETE FROM reports WHERE item_id = ?').bind(id), env.DB.prepare('DELETE FROM items WHERE id = ?').bind(id)]);
    return reply({ ok: true });
  }
  return fail('method not allowed', 405);
}

function summary(row) {
  return {
    id: row.id,
    name: row.name,
    desc: row.description,
    author: row.author,
    likes: row.likes,
    downloads: row.downloads,
    size: row.size,
    mod: row.mod_ver,
    created: row.created,
    liked: !!row.liked,
  };
}

async function list(url, env) {
  const sort = url.searchParams.get('sort') === 'new' ? 'new' : 'top';
  const query = clean(url.searchParams.get('q'), 40).replace(/[%_\\]/g, ' ');
  const page = Math.max(0, Math.min(5000, parseInt(url.searchParams.get('page') || '0', 10) || 0));
  const voter = clean(url.searchParams.get('voter'), 40);
  const where = query ? 'WHERE c.name LIKE ? OR c.author LIKE ?' : '';
  const like = `%${query}%`;
  const order = sort === 'new' ? 'c.created DESC' : 'c.likes DESC, c.downloads DESC, c.created DESC';

  const countBinds = query ? [like, like] : [];
  const total = (await env.DB.prepare(`SELECT COUNT(*) AS n FROM configs c ${where}`).bind(...countBinds).first('n')) || 0;
  const binds = [voter, ...countBinds];
  const rows = await env.DB.prepare(
    `SELECT c.id, c.name, c.description, c.author, c.likes, c.downloads, c.size, c.mod_ver, c.created, ` +
      `(SELECT 1 FROM likes l WHERE l.config_id = c.id AND l.voter = ?) AS liked ` +
      `FROM configs c ${where} ORDER BY ${order} LIMIT ${PAGE_SIZE} OFFSET ${page * PAGE_SIZE}`
  )
    .bind(...binds)
    .all();
  return reply({ configs: (rows.results || []).map(summary), page, pages: Math.max(1, Math.ceil(total / PAGE_SIZE)), total });
}

async function create(request, env) {
  const body = await request.json().catch(() => null);
  if (!body || typeof body !== 'object') return fail('the request was not JSON');
  const name = clean(body.name, MAX_NAME);
  const description = clean(body.desc, MAX_DESC);
  const author = clean(body.author, 24) || 'player';
  const mod = clean(body.mod, 16);
  const code = String(body.code || '').trim();
  if (name.length < 2) return fail('the name needs at least 2 letters');
  if (!validCode(code)) return fail('that is not a Synca setup code');

  const count = (await env.DB.prepare('SELECT COUNT(*) AS n FROM configs').first('n')) || 0;
  if (count >= parseInt(env.MAX_CONFIGS || '5000', 10)) return fail('the server is full, ask the owner to clean it up', 507);

  const address = request.headers.get('cf-connecting-ip') || 'unknown';
  const ip = (await sha256(address + (env.SALT || 'synca'))).slice(0, 20);
  const bucket = Math.floor(Date.now() / 3600000);
  const used = (await env.DB.prepare('SELECT n FROM rate WHERE ip = ? AND bucket = ?').bind(ip, bucket).first('n')) || 0;
  if (used >= parseInt(env.MAX_POSTS_PER_HOUR || '8', 10)) return fail('too many uploads from this address, try again in an hour', 429);
  await env.DB.prepare('INSERT INTO rate (ip, bucket, n) VALUES (?, ?, 1) ON CONFLICT (ip, bucket) DO UPDATE SET n = n + 1').bind(ip, bucket).run();
  await env.DB.prepare('DELETE FROM rate WHERE bucket < ?').bind(bucket - 24).run();

  const id = randomHex(8);
  const token = randomHex(20);
  const owner = await sha256(token);
  const now = Math.floor(Date.now() / 1000);
  await env.DB.prepare(
    'INSERT INTO configs (id, name, description, author, code, owner, likes, downloads, created, updated, mod_ver, size) VALUES (?, ?, ?, ?, ?, ?, 0, 0, ?, ?, ?, ?)'
  )
    .bind(id, name, description, author, code, owner, now, now, mod, code.length)
    .run();
  return reply({ id, token });
}

async function mayEdit(request, env, row) {
  const admin = request.headers.get('x-admin');
  if (admin && env.ADMIN_KEY && admin === env.ADMIN_KEY) return true;
  const token = request.headers.get('x-token');
  return !!token && (await sha256(token)) === row.owner;
}

async function one(request, env, id, like) {
  const row = await env.DB.prepare('SELECT * FROM configs WHERE id = ?').bind(id).first();
  if (!row) return fail('that config does not exist (any more)', 404);
  const url = new URL(request.url);

  if (like) {
    if (request.method !== 'POST') return fail('use POST', 405);
    const body = await request.json().catch(() => ({}));
    const voter = clean(body && body.voter, 40);
    if (voter.length < 8) return fail('no voter id');
    // likes are not tied to an account, so they are limited per address too (a made-up voter id per like would otherwise inflate the count)
    const address = request.headers.get('cf-connecting-ip') || 'unknown';
    const key = (await sha256(address + (env.SALT || 'synca'))).slice(0, 18) + 'L';
    const bucket = Math.floor(Date.now() / 3600000);
    const used = (await env.DB.prepare('SELECT n FROM rate WHERE ip = ? AND bucket = ?').bind(key, bucket).first('n')) || 0;
    if (used >= parseInt(env.MAX_LIKES_PER_HOUR || '120', 10)) return fail('too many likes from this address, try again in an hour', 429);
    await env.DB.prepare('INSERT INTO rate (ip, bucket, n) VALUES (?, ?, 1) ON CONFLICT (ip, bucket) DO UPDATE SET n = n + 1').bind(key, bucket).run();
    const had = await env.DB.prepare('SELECT 1 AS x FROM likes WHERE config_id = ? AND voter = ?').bind(id, voter).first('x');
    if (had) await env.DB.prepare('DELETE FROM likes WHERE config_id = ? AND voter = ?').bind(id, voter).run();
    else await env.DB.prepare('INSERT OR IGNORE INTO likes (config_id, voter) VALUES (?, ?)').bind(id, voter).run();
    await env.DB.prepare('UPDATE configs SET likes = (SELECT COUNT(*) FROM likes WHERE config_id = ?) WHERE id = ?').bind(id, id).run();
    const likes = (await env.DB.prepare('SELECT likes FROM configs WHERE id = ?').bind(id).first('likes')) || 0;
    return reply({ likes, liked: !had });
  }

  if (request.method === 'GET') {
    if (url.searchParams.get('dl') === '1') {
      await env.DB.prepare('UPDATE configs SET downloads = downloads + 1 WHERE id = ?').bind(id).run();
      row.downloads += 1;
    }
    return reply({ ...summary(row), code: row.code });
  }

  if (request.method === 'DELETE') {
    if (!(await mayEdit(request, env, row))) return fail('only the one who shared it can delete it', 403);
    await env.DB.batch([
      env.DB.prepare('DELETE FROM likes WHERE config_id = ?').bind(id),
      env.DB.prepare('DELETE FROM configs WHERE id = ?').bind(id),
    ]);
    return reply({ ok: true });
  }

  if (request.method === 'PUT') {
    if (!(await mayEdit(request, env, row))) return fail('only the one who shared it can edit it', 403);
    const body = await request.json().catch(() => null);
    if (!body || typeof body !== 'object') return fail('the request was not JSON');
    const name = body.name !== undefined ? clean(body.name, MAX_NAME) : row.name;
    const description = body.desc !== undefined ? clean(body.desc, MAX_DESC) : row.description;
    const code = body.code !== undefined ? String(body.code).trim() : row.code;
    if (name.length < 2) return fail('the name needs at least 2 letters');
    if (!validCode(code)) return fail('that is not a Synca setup code');
    await env.DB.prepare('UPDATE configs SET name = ?, description = ?, code = ?, size = ?, updated = ? WHERE id = ?')
      .bind(name, description, code, code.length, Math.floor(Date.now() / 1000), id)
      .run();
    return reply({ ok: true });
  }
  return fail('method not allowed', 405);
}

export default {
  async fetch(request, env) {
    if (request.method === 'OPTIONS') return new Response(null, { status: 204, headers: CORS });
    if (!env.DB) return fail('the D1 database is not connected: Worker > Settings > Bindings > add D1, variable name DB', 500);
    const url = new URL(request.url);
    const path = url.pathname.replace(/\/+$/, '') || '/';
    try {
      await ensureSchema(env);
      if (path === '/' || path === '/health') return reply({ ok: true, service: 'synca-configs', version: 2, kinds: ['cfg', 'macro', 'profile'] });
      if (path === '/items' && request.method === 'GET') return await listItems(url, env);
      if (path === '/items' && request.method === 'POST') return await createItem(request, env);
      const item = path.match(/^\/items\/([a-f0-9]{16})(?:\/(report|restore))?$/);
      if (item) return await oneItem(request, env, item[1], item[2] || '');
      if (path === '/configs' && request.method === 'GET') return await list(url, env);
      if (path === '/configs' && request.method === 'POST') return await create(request, env);
      const match = path.match(/^\/configs\/([a-f0-9]{16})(\/like)?$/);
      if (match) return await one(request, env, match[1], !!match[2]);
      return fail('not found', 404);
    } catch (error) {
      return fail('server error: ' + (error && error.message ? error.message : error), 500);
    }
  },
};
