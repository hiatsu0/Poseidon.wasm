# Deploying the Poseidon.wasm demo

A hosting-ready build is just static files — no server code. This guide gets you from
a local build to a public "play it in your browser" link.

## 1. Build the deploy folder

After a successful relink (`bash web/_localdata/relink_game.sh`):

```bash
bash web/_localdata/build_deploy.sh
```

This produces `web/deploy/` containing:

| File | Size | What it is |
|------|------|------------|
| `index.html` | ~9 KB | the public page (loading bar, click-to-start, attribution) |
| `game.js` | ~0.3 MB | emscripten loader/glue |
| `game.wasm` | ~9.6 MB | the engine (all game logic) |
| `gamedata.js` | ~34 KB | data-package loader |
| `gamedata.data` | ~152 MB | the demo game data |
| `_headers` | — | caching rules for Netlify / Cloudflare Pages |

Everything is flat in one folder and uses relative paths, so it works from any subpath.

## 2. Pick a host

The only real constraint is the **152 MB `gamedata.data`** file.

### itch.io (easiest for a game demo)
```bash
cd web/deploy && zip -r ../poseidon-wasm.zip . && cd ../..
```
Upload `web/poseidon-wasm.zip` as an **HTML5** project, set **"This file will be played in the browser,"** and pick `index.html` as the launch file. itch.io serves the large data file and absorbs the bandwidth. (itch.io ignores `_headers` — it sets its own caching, which is fine.)

### Netlify / Cloudflare Pages
Drag-and-drop the `web/deploy/` folder into the dashboard (or connect the repo and set the publish dir to `web/deploy`). The `_headers` file is applied automatically: `index.html` is `no-cache`, code/data are long-cached.
- ⚠️ **GitHub Pages won't work** (100 MB per-file limit — the data won't even push). **Cloudflare Pages** has a 25 MB per-file build limit, so use the *external data* option below with it.

### Static host + external data (most scalable)
Host the small files anywhere and put the big `gamedata.data` on object storage (Cloudflare R2 / Backblaze B2 / S3+CloudFront):
```bash
EXTERNAL_DATA=1 bash web/_localdata/build_deploy.sh     # builds deploy/ WITHOUT gamedata.data
```
Upload `gamedata.data` to your bucket, then set the base URL near the top of `index.html`:
```js
window.CWR_DATA_BASE = 'https://your-cdn.example.com/poseidon/';   // trailing slash
```
Only the 152 MB blob lives on the CDN; everything else can be on any static host (incl. GitHub Pages, since the big file is no longer in the repo). Enable CORS on the bucket for your page's origin.

## 3. Updating after a code change

Rebuild, then bump the version so visitors get the new code **without** re-downloading the 152 MB data:
- bump `window.CWR_BUILD` in `web/play.html` (and re-run `build_deploy.sh`), **or** edit it directly in `deploy/index.html`.

It appends `?v=<build>` to `game.js`/`game.wasm`/`gamedata.js` (cache-busted) but **not** to `gamedata.data` (the data never changes, stays cached).

## 4. Nice-to-haves

- **Compression:** good hosts auto-brotli the `.wasm` (9.6 MB → ~3-4 MB). `gamedata.data` is already-compressed PBOs, so it won't shrink — don't bother.
- **Smaller first load:** the data can be trimmed (drop unused PBOs) to cut the 152 MB, but test thoroughly — removing the wrong PBO breaks textures/sound. Not done by default.

## 5. Please keep it legal

- **Non-commercial only** — no ads, paywalls, or "donate to play." (APL-SA on the game data; GPL-3.0 on the engine.)
- **Attribute** Bohemia Interactive + the CWR project (the footer already does), and **publish the engine source** (GPL-3.0 requires it for anything you distribute).
- **No Bohemia trademarks** in your branding ("Arma", "Operation Flashpoint", logos). The page is named *Poseidon.wasm* and states the lineage factually.
- This is *informed guidance, not legal advice* — skim the bundled `APL-SA_NOTICE.txt` (in the demo's `BIN/` and `DTA/`) and the GPL-3.0 text before publishing.
