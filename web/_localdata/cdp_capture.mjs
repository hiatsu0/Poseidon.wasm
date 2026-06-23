// Minimal CDP capture: launch headless Chrome, load a URL, collect console
// output + uncaught exceptions (with stack frames), print, exit.
// Node 22 (built-in WebSocket, fetch). No npm deps.
import { spawn } from 'node:child_process';

const CHROME = process.env.CHROME || 'C:/Program Files/Google/Chrome/Application/chrome.exe';
const URL = process.argv[2] || 'http://127.0.0.1:8741/engine_render.html';
const PORT = parseInt(process.argv[3] || '9242', 10);
const WAIT_MS = parseInt(process.argv[4] || '90000', 10);
const FORCE_SWIFT = process.env.SWIFT === '1';

const args = [
  '--headless=new', `--remote-debugging-port=${PORT}`,
  '--no-first-run', '--no-default-browser-check', '--disable-extensions',
  '--user-data-dir=' + process.env.TEMP + '/cdp_profile_' + PORT,
  '--window-size=900,700',
];
if (FORCE_SWIFT) args.push('--use-angle=swiftshader', '--use-gl=angle');
else args.push('--enable-gpu', '--ignore-gpu-blocklist');
args.push('about:blank');

const child = spawn(CHROME, args, { stdio: 'ignore' });

const sleep = ms => new Promise(r => setTimeout(r, ms));
// Connect to a PAGE target (not the browser target) so we receive that page's
// console + exception events. Create a fresh tab pointed straight at URL.
async function getPageWsUrl() {
  for (let i = 0; i < 50; i++) {
    try {
      // PUT /json/new?<url> opens a new tab and returns its target (incl. ws url)
      const r = await fetch(`http://127.0.0.1:${PORT}/json/new?${encodeURIComponent(URL)}`, { method: 'PUT' });
      if (r.ok) { const j = await r.json(); if (j.webSocketDebuggerUrl) return j.webSocketDebuggerUrl; }
    } catch {}
    await sleep(250);
  }
  throw new Error('no page devtools ws');
}

const ws = new WebSocket(await getPageWsUrl());
let id = 0;
const send = (method, params = {}) => ws.send(JSON.stringify({ id: ++id, method, params }));
const lines = [];
const log = s => { lines.push(s); console.log(s); };

ws.addEventListener('open', () => {
  // Tab already navigating to URL; enabling Runtime replays console buffer.
  send('Runtime.enable');
  send('Log.enable');
  send('Page.enable');
});

ws.addEventListener('message', ev => {
  let m; try { m = JSON.parse(ev.data); } catch { return; }
  const p = m.params || {};
  if (m.method === 'Runtime.consoleAPICalled') {
    const txt = (p.args || []).map(a => a.value ?? a.description ?? a.unserializableValue ?? '').join(' ');
    log(`[console.${p.type}] ${txt}`);
  } else if (m.method === 'Runtime.exceptionThrown') {
    const d = p.exceptionDetails || {};
    log(`\n[EXCEPTION] ${d.text || ''} ${d.exception?.description || ''}`);
    const frames = d.stackTrace?.callFrames || [];
    for (const f of frames) {
      log(`    at ${f.functionName || '(anon)'} (${f.url.split('/').pop()}:${f.lineNumber}:${f.columnNumber})`);
    }
  } else if (m.method === 'Log.entryAdded') {
    const e = p.entry || {};
    log(`[log.${e.level}] ${e.text}`);
  }
});

await sleep(WAIT_MS);
log('\n=== capture window elapsed ===');
try { child.kill('SIGKILL'); } catch {}
process.exit(0);
