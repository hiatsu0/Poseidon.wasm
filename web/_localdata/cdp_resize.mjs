// Verify a window/canvas resize does NOT trigger a full shader recompile on web.
// Counts "compiling all programs" log lines before vs after a CDP-driven resize.
import { spawn } from 'node:child_process';

const CHROME = process.env.CHROME || 'C:/Program Files/Google/Chrome/Application/chrome.exe';
const URL = process.argv[2] || 'http://127.0.0.1:8741/game.html';
const PORT = parseInt(process.argv[3] || '9292', 10);

const child = spawn(CHROME, [
  '--headless=new', `--remote-debugging-port=${PORT}`, '--no-first-run', '--no-default-browser-check',
  '--user-data-dir=' + process.env.TEMP + '/cdp_resize_' + PORT,
  '--window-size=900,760', '--enable-gpu', '--ignore-gpu-blocklist', 'about:blank',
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
const cmd = (m, p = {}) => new Promise(res => { const i = ++id; pending.set(i, res); ws.send(JSON.stringify({ id: i, method: m, params: p })); });
let compiles = 0;
ws.addEventListener('message', ev => {
  let m; try { m = JSON.parse(ev.data); } catch { return; }
  if (m.id && pending.has(m.id)) { pending.get(m.id)(m.result); pending.delete(m.id); }
  if (m.method === 'Runtime.consoleAPICalled') {
    const t = (m.params.args || []).map(a => a.value ?? '').join(' ');
    if (/compiling all programs/.test(t)) compiles++;
  }
});
await new Promise(r => ws.addEventListener('open', r));
await cmd('Runtime.enable');

console.log('booting + waiting 11s for initial shader compile...');
await sleep(11000);
const before = compiles;
console.log(`shader "compiling all programs" events at boot: ${before}`);

// Resize the viewport a few times (each would previously force a full recompile).
for (const [w, h] of [[1280, 720], [640, 480], [1024, 768]]) {
  await cmd('Emulation.setDeviceMetricsOverride', { width: w, height: h, deviceScaleFactor: 1, mobile: false });
  console.log(`resized viewport to ${w}x${h}`);
  await sleep(2500);
}
const after = compiles - before;
console.log(`shader recompiles caused by 3 resizes: ${after}`);
console.log(after === 0 ? 'RESULT: PASS — resizes no longer recompile shaders' :
                          'RESULT: still recompiling on resize (' + after + ' times)');
try { child.kill('SIGKILL'); } catch {}
process.exit(0);
