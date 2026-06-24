#!/usr/bin/env bash
# Assemble a hosting-ready folder (web/deploy/) from the current build: the public
# page, the engine wasm/js, the game-data package, and caching headers. Zip it for
# itch.io, or upload the folder to a static host (Netlify / Cloudflare Pages / …).
#
# Run from the repo root after a successful relink:
#   bash web/_localdata/build_deploy.sh
#   [optional] EXTERNAL_DATA=1 bash web/_localdata/build_deploy.sh   # omit the 150MB .data (host it on a CDN)
set -euo pipefail
cd "$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

OUT=web/deploy
DIST=web/dist
DATA=web/_localdata
rm -rf "$OUT"; mkdir -p "$OUT"

# 1) Public page -> index.html
#    Default is embed.html: a full-window page (canvas fills the whole browser
#    window/iframe, no header/footer) — ideal for itch.io, where the project page
#    already shows the title + description. Set PAGE=play.html for the standalone,
#    framed page (header/footer/controls) instead.
cp "web/${PAGE:-embed.html}" "$OUT/index.html"

# 2) Engine
cp "$DIST/game.js"   "$OUT/game.js"
cp "$DIST/game.wasm" "$OUT/game.wasm"

# 3) Data package loader (always) + the big data blob (unless hosting it externally)
cp "$DATA/gamedata.js" "$OUT/gamedata.js"
if [ "${EXTERNAL_DATA:-0}" = "1" ]; then
  echo "EXTERNAL_DATA=1 -> NOT copying gamedata.data (set window.CWR_DATA_BASE in index.html to its CDN URL)."
else
  cp "$DATA/gamedata.data" "$OUT/gamedata.data"
fi

# 4) Caching headers for Netlify / Cloudflare Pages (ignored by itch.io, which sets its own).
#    index.html is no-cache (it carries the ?v= code version); code is long-cached and
#    busted via ?v=; the 150MB data is immutable and never re-downloaded.
cat > "$OUT/_headers" <<'HEADERS'
/index.html
  Cache-Control: no-cache
/*.wasm
  Content-Type: application/wasm
  Cache-Control: public, max-age=31536000
/*.data
  Cache-Control: public, max-age=31536000, immutable
/*.js
  Cache-Control: public, max-age=31536000
HEADERS

echo "=== deploy folder ready: $OUT ==="
( cd "$OUT" && ls -la | awk '{print $5, $9}' )
echo "total: $(du -sh "$OUT" | cut -f1)"
echo
echo "NEXT:"
echo "  itch.io        : zip the folder ->  (cd $OUT && zip -r ../poseidon-wasm.zip .)  then upload as an HTML5 project (set index.html as the launch file)."
echo "  Netlify/CF Pages: drag-and-drop the $OUT folder (the _headers file is applied automatically)."
echo "  External data  : re-run with EXTERNAL_DATA=1, upload gamedata.data to a CDN, set window.CWR_DATA_BASE in index.html."
