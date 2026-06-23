// Verify OpenAL audio resumes on a user gesture: load the game, count the
// "AudioContext was not allowed to start" warnings before vs after a TRUSTED
// CDP-injected click (CDP Input events are trusted gestures, unlike synthetic
// DOM events). If they stop after the click, the Web Audio context resumed.
import { spawn } from 'node:child_process';

const CHROME = process.env.CHROME || 'C:/Program Files/Google/Chrome/Application/chrome.exe';
const URL = process.argv[2] || 'http://127.0.0.1:8741/game.html';
const PORT = parseInt(process.argv[3] || '9280', 10);

const child = spawn(CHROME, [
  '--headless=new', `--remote-debugging-port=${PORT}`,
  '--no-first-run', '--no-default-browser-check',
  '--user-data-dir=' + process.env.TEMP + '/cdp_click_' + PORT,
  '--window-size=900,760', '--enable-gpu', '--ignore-gpu-blocklist',
  'about:blank',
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
let suspendedWarnings = 0;
ws.addEventListener('message', ev => {
  let m; try { m = JSON.parse(ev.data); } catch { return; }
  if (m.id && pending.has(m.id)) { pending.get(m.id)(m.result); pending.delete(m.id); }
  if (m.method === 'Log.entryAdded' && /AudioContext was not allowed/.test(m.params?.entry?.text || '')) suspendedWarnings++;
});
await new Promise(r => ws.addEventListener('open', r));
await cmd('Log.enable');
await cmd('Runtime.enable');

console.log('booting + waiting 14s for menu sound to start...');
await sleep(14000);
const before = suspendedWarnings;
console.log(`"AudioContext not allowed" warnings BEFORE click: ${before}`);

// Trusted click near the menu (right side of an 835x626-ish canvas at ~y=140 page offset).
const x = 620, y = 430;
await cmd('Input.dispatchMouseEvent', { type: 'mousePressed', x, y, button: 'left', clickCount: 1, buttons: 1 });
await cmd('Input.dispatchMouseEvent', { type: 'mouseReleased', x, y, button: 'left', clickCount: 1, buttons: 0 });
console.log(`injected trusted click at (${x},${y})`);

suspendedWarnings = 0; // reset to count only post-click
await sleep(6000);
const after = suspendedWarnings;
console.log(`"AudioContext not allowed" warnings AFTER click (6s window): ${after}`);
console.log(after === 0 ? 'RESULT: audio context RESUMED after gesture (warnings stopped) => sound will play' :
                          'RESULT: still suspended after click (count=' + after + ')');
try { child.kill('SIGKILL'); } catch {}
process.exit(0);
