# Synca Online: the server

SYNCa ONLINE (the ONLINE button in the bottom bar of the Synca menu, v1.78.0) shares configs, macros and buffer profiles; the older
CONFIGS window lists configs other people shared. The list lives on a small server that
**you** run: one Cloudflare Worker and one D1 database, both free, no credit card, no software to install. About 5 minutes.

Without a server everything on the LOCAL tab still works (save, load, copy, paste codes). Only EXPLORE needs it.

## Set it up (dashboard, nothing to install)

1. Make a free account at <https://dash.cloudflare.com/sign-up>.
2. **Storage & databases > D1 SQL database > Create database**. Name it `synca-configs`. (The tables are created by the
   Worker by itself the first time it runs.)
3. **Workers & Pages > Create > Create Worker**. Name it `synca-configs` and press Deploy.
4. Press **Edit code**, delete everything in the editor, paste the whole of [`worker.js`](worker.js), press **Deploy**.
5. Back on the Worker page: **Settings > Bindings > Add > D1 database**. Variable name must be exactly `DB`, pick
   `synca-configs`, save. Deploy again if it asks.
6. Open `https://synca-configs.<your-account>.workers.dev/health` in the browser. It must show `{"ok":true,...}`.
7. In Synca: press **ONLINE** in the bottom bar (or **CONFIGS > EXPLORE**), paste that address into the SERVER box and press SAVE.

**Updating from an older worker.js:** paste the new file and Deploy. The new tables (`items`, `reports`) are created by
the Worker itself; the old configs stay where they are.

To make the address the default for everybody who installs your build, put it in `mod.json` as the `default` of
`online-configs-url` (or tell me and I will).

## Optional settings (Worker > Settings > Variables and secrets)

| Name | What |
| --- | --- |
| `ADMIN_KEY` | a long secret. Send it as the `X-Admin` header on a `DELETE /configs/<id>` to remove anyone's config (moderation) |
| `MAX_POSTS_PER_HOUR` | uploads per address per hour, default 8 |
| `MAX_LIKES_PER_HOUR` | likes (and unlikes) per address per hour, default 120 |
| `MAX_CONFIGS` | how many configs the server keeps in total, default 5000 |
| `SALT` | any text, mixed into the hash of the uploader's address (addresses are never stored as they are) |
| `MAX_ITEMS` | how many SYNCa Online items (configs + macros + profiles) the server keeps in total, default 20000 |
| `REPORTS_TO_HIDE` | reports (one per install) after which an item is hidden until a moderator restores it, default 5 |
| `MAX_REPORTS_PER_HOUR` | reports per address per hour, default 30 |

Remove a config as moderator (PowerShell):

```powershell
Invoke-RestMethod -Method Delete -Uri "https://synca-configs.<account>.workers.dev/configs/<id>" -Headers @{ "X-Admin" = "<ADMIN_KEY>" }
```

Moderate SYNCa Online items (PowerShell):

```powershell
Invoke-RestMethod -Method Delete -Uri "https://synca-configs.<account>.workers.dev/items/<id>" -Headers @{ "X-Admin" = "<ADMIN_KEY>" }
Invoke-RestMethod -Method Post -Uri "https://synca-configs.<account>.workers.dev/items/<id>/restore" -Headers @{ "X-Admin" = "<ADMIN_KEY>" }
```

## SYNCa Online API (v2)

| Call | What |
| --- | --- |
| `GET /items?kind=cfg|macro|profile&q=&author=&sort=new|popular&page=0&mod=1.78` | a page of 6 summaries (id, name, desc, author, mod, format, modes, level, size, downloads, created) |
| `GET /items/<id>?dl=1` | one item with its content; `dl=1` counts the download (the only number "most downloaded" sorts by) |
| `POST /items` | `{kind,name,desc,author,mod,modes,content}` -> `{id, token}`; 409 with the id when the same content is already there |
| `DELETE /items/<id>` | unpublish, with `X-Token` (the game keeps it) or `X-Admin` |
| `POST /items/<id>/report` | `{reporter, reason}`; hidden after `REPORTS_TO_HIDE` different reporters |
| `POST /items/<id>/restore` | `X-Admin` only: shows a hidden item again |

Limits: config 24 000 characters, macro 1.9 MB (`SYNCA-MACRO 2` text), profile 400 KB (`SYNCA-PROFILE 1` text). Uploads share
`MAX_POSTS_PER_HOUR` with the old configs. Only plain text is accepted; nothing uploaded is ever run.

## With the command line instead (needs Node.js)

```
npm i -g wrangler
wrangler login
wrangler d1 create synca-configs      # copy the database_id it prints into wrangler.toml
wrangler deploy
```

## What is stored, what is checked

- A config is its name (40 letters), description (200), the uploader's game name, the setup text (the same `synca1;key=value;...`
  as Studio's SETUP CODE, at most 24 000 characters, only the characters such a code can contain) and counters.
- The game keeps a secret token for each config it shared; only the server's hash of it is stored. The token is what lets you
  delete your own config. A like is one per random id of the install.
- 8 uploads per address per hour by default. Text is stripped of control characters and angle brackets.
- Nothing is run from a config: the mod only reads `key=value` pairs and ignores any key it does not know. A config from the
  list (or pasted) never switches "Allow assists in normal runs" on: that key is dropped when it is applied.
- Likes have no accounts behind them: they are limited per address, but a determined person with many addresses can still inflate
  them. Remove abusive configs with the `ADMIN_KEY` call above.
- The game sends its random install id (for likes), the game name of the uploader and the setup text. Nothing else.
