// Load a page in headless Chrome (real GPU), wait, capture a PNG screenshot.
import { spawn } from 'node:child_process';
import { writeFileSync } from 'node:fs';

const CHROME = process.env.CHROME || 'C:/Program Files/Google/Chrome/Application/chrome.exe';
const URL = process.argv[2];
const OUT = process.argv[3] || 'shot.png';
const PORT = parseInt(process.argv[4] || '9250', 10);
const WAIT_MS = parseInt(process.argv[5] || '6000', 10);

const child = spawn(CHROME, [
  '--headless=new', `--remote-debugging-port=${PORT}`,
  '--no-first-run', '--no-default-browser-check',
  '--user-data-dir=' + process.env.TEMP + '/cdp_shot_' + PORT,
  '--window-size=900,760', '--enable-gpu', '--ignore-gpu-blocklist',
  '--hide-scrollbars', 'about:blank',
], { stdio: 'ignore' });

const sleep = ms => new Promise(r => setTimeout(r, ms));
async function pageWs() {
  for (let i = 0; i < 50; i++) {
    try {
      const r = await fetch(`http://127.0.0.1:${PORT}/json/new?${encodeURIComponent(URL)}`, { method: 'PUT' });
      if (r.ok) { const j = await r.json(); if (j.webSocketDebuggerUrl) return j.webSocketDebuggerUrl; }
    } catch {}
    await sleep(250);
  }
  throw new Error('no page ws');
}

const ws = new WebSocket(await pageWs());
let id = 0; const pending = new Map();
const cmd = (method, params = {}) => new Promise(res => { const i = ++id; pending.set(i, res); ws.send(JSON.stringify({ id: i, method, params })); });
ws.addEventListener('message', ev => { const m = JSON.parse(ev.data); if (m.id && pending.has(m.id)) { pending.get(m.id)(m.result); pending.delete(m.id); } });
await new Promise(r => ws.addEventListener('open', r));

await cmd('Page.enable');
await sleep(WAIT_MS);
const { data } = await cmd('Page.captureScreenshot', { format: 'png' });
writeFileSync(OUT, Buffer.from(data, 'base64'));
console.log('wrote ' + OUT + ' (' + Math.round(Buffer.from(data, 'base64').length / 1024) + ' KB)');
try { child.kill('SIGKILL'); } catch {}
process.exit(0);
