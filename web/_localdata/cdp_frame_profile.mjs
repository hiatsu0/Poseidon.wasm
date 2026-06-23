// Empirically profile FRAME TIMING of the WASM game to find where frame time
// goes and what causes choppiness. The game is single-threaded, driven by
// emscripten_set_main_loop -> window.requestAnimationFrame.
//
// Strategy:
//  - Install a hook BEFORE app JS via Page.addScriptToEvaluateOnNewDocument that
//    WRAPS requestAnimationFrame. For each frame we record:
//      * the rAF callback timestamp (performance.now at entry)
//      * inter-frame delta (entry_n - entry_{n-1})
//      * the cost of the callback itself (now after - now before) = WASM/JS work
//  - We also sample CDP Performance.getMetrics() periodically to attribute time
//    to ScriptDuration (WASM) vs LayoutDuration/RecalcStyle/TaskDuration etc.
//  - Inject a TRUSTED click ~9s in to get past the menu, then run ~25s more.
//  - Read back the delta series and compute mean/median/p95/p99/max, FPS,
//    jank counts (>33/>50/>100ms), worst-N frames w/ timestamps, and a per-second
//    histogram of jank to reveal periodic hitches vs startup clusters.
//
// Node 22 (built-in WebSocket + fetch). No npm deps.
import { spawn } from 'node:child_process';

const CHROME = process.env.CHROME || 'C:/Program Files/Google/Chrome/Application/chrome.exe';
const URL = process.argv[2] || 'http://127.0.0.1:8741/game.html';
const PORT = parseInt(process.argv[3] || '9455', 10);
const CLICK_AT_MS = parseInt(process.env.CLICK_AT || '9000', 10);
const RUN_AFTER_CLICK_MS = parseInt(process.env.RUN_AFTER || '26000', 10);

const child = spawn(CHROME, [
  '--headless=new', `--remote-debugging-port=${PORT}`,
  '--no-first-run', '--no-default-browser-check', '--disable-extensions',
  '--user-data-dir=' + process.env.TEMP + '/cdp_frame_profile_' + PORT,
  '--window-size=900,760', '--enable-gpu', '--ignore-gpu-blocklist',
  '--autoplay-policy=no-user-gesture-required',
  // Make rAF run at full speed even though headless/occluded.
  '--disable-backgrounding-occluded-windows',
  '--disable-renderer-backgrounding',
  '--disable-background-timer-throttling',
  'about:blank',
], { stdio: 'ignore' });

const sleep = ms => new Promise(r => setTimeout(r, ms));

async function pageWsAtBlank() {
  for (let i = 0; i < 60; i++) {
    try {
      const r = await fetch(`http://127.0.0.1:${PORT}/json/new?about:blank`, { method: 'PUT' });
      if (r.ok) { const j = await r.json(); if (j.webSocketDebuggerUrl) return j.webSocketDebuggerUrl; }
    } catch {}
    await sleep(250);
  }
  throw new Error('no page ws');
}

const ws = new WebSocket(await pageWsAtBlank());
let id = 0; const pending = new Map();
const cmd = (method, params = {}) => new Promise((res, rej) => {
  const i = ++id; pending.set(i, { res, rej });
  ws.send(JSON.stringify({ id: i, method, params }));
});

ws.addEventListener('message', ev => {
  let m; try { m = JSON.parse(ev.data); } catch { return; }
  if (m.id && pending.has(m.id)) {
    const { res, rej } = pending.get(m.id); pending.delete(m.id);
    if (m.error) rej(new Error(m.error.message)); else res(m.result);
  }
  if (m.method === 'Runtime.consoleAPICalled') {
    const p = m.params || {};
    const txt = (p.args || []).map(a => a.value ?? a.description ?? a.unserializableValue ?? '').join(' ');
    if (/__FRAME__/.test(txt)) console.log('[page]', txt);
  }
  if (m.method === 'Runtime.exceptionThrown') {
    const d = m.params.exceptionDetails || {};
    console.log('[page EXCEPTION]', d.text || '', d.exception?.description || '');
  }
});
await new Promise(r => ws.addEventListener('open', r));

// ---- Frame-timing instrumentation installed before any app script ----
const HOOK = `(${function () {
  const W = window;
  if (W.__FRAME) return;
  const F = W.__FRAME = {
    t0: performance.now(),       // hook install time
    clickT: null,                // performance.now at the trusted click (set later)
    entries: [],                 // { t, dt, cb }  t=entry ts, dt=inter-frame, cb=callback cost
    lastEntry: null,             // performance.now of previous rAF callback entry
    rafCount: 0,
  };
  const origRAF = W.requestAnimationFrame.bind(W);
  W.requestAnimationFrame = function (cb) {
    return origRAF(function (ts) {
      const entry = performance.now();
      const dt = (F.lastEntry == null) ? 0 : (entry - F.lastEntry);
      F.lastEntry = entry;
      F.rafCount++;
      let cbCost = 0;
      try {
        cb(ts);
      } finally {
        cbCost = performance.now() - entry;
        // cap array to avoid unbounded growth over a long run
        if (F.entries.length < 200000) {
          F.entries.push({ t: entry, dt: dt, cb: cbCost });
        }
      }
    });
  };
  console.log('__FRAME__ rAF hook installed at t0=' + F.t0.toFixed(1));
}})();`;

await cmd('Page.enable');
await cmd('Runtime.enable');
await cmd('Performance.enable', { timeDomain: 'timeTicks' }).catch(() => cmd('Performance.enable'));
await cmd('Page.addScriptToEvaluateOnNewDocument', { source: HOOK });

console.log('navigating to', URL);
await cmd('Page.navigate', { url: URL });

// Periodically sample CDP Performance.getMetrics so we can attribute cumulative
// time to Script (WASM) vs Layout/Style/Task across the run.
const metricSamples = [];
async function sampleMetrics(tag) {
  try {
    const r = await cmd('Performance.getMetrics');
    const map = {};
    for (const x of r.metrics) map[x.name] = x.value;
    metricSamples.push({ tag, t: Date.now(), map });
  } catch (e) { /* ignore */ }
}

console.log(`booting; waiting ${CLICK_AT_MS}ms before trusted click...`);
await sampleMetrics('boot');
await sleep(CLICK_AT_MS);
await sampleMetrics('pre-click');

// Inject TRUSTED click (CDP Input events are trusted) to resume audio / dismiss menu.
const x = 450, y = 380;
await cmd('Input.dispatchMouseEvent', { type: 'mousePressed', x, y, button: 'left', clickCount: 1, buttons: 1 });
await cmd('Input.dispatchMouseEvent', { type: 'mouseReleased', x, y, button: 'left', clickCount: 1, buttons: 0 });
// Mark the click time inside the page clock so we can split before/after.
await cmd('Runtime.evaluate', { expression: 'window.__FRAME && (window.__FRAME.clickT = performance.now())' });
console.log(`injected trusted click at (${x},${y}); collecting ${RUN_AFTER_CLICK_MS}ms of frames...`);

// Sample metrics every ~3s during the run to reveal trends.
const startRun = Date.now();
let nextMetricTag = 0;
while (Date.now() - startRun < RUN_AFTER_CLICK_MS) {
  await sleep(3000);
  await sampleMetrics('run+' + (++nextMetricTag * 3) + 's');
}
await sampleMetrics('end');

// Read back the raw entries and compute everything in Node for full control.
const evalRes = await cmd('Runtime.evaluate', {
  returnByValue: true,
  expression: `(() => {
    const F = window.__FRAME;
    if (!F) return { error: 'no __FRAME (hook never ran)' };
    return {
      t0: F.t0,
      clickT: F.clickT,
      rafCount: F.rafCount,
      stored: F.entries.length,
      // ship raw arrays; they are numbers, returnByValue handles it
      entries: F.entries,
    };
  })()`,
});

const data = evalRes.result && evalRes.result.value;
console.log('\n================ FRAME TIMING RESULTS ================');
if (!data || data.error) {
  console.log('ERROR:', data ? data.error : '(no value returned)');
  try { child.kill('SIGKILL'); } catch {}
  process.exit(1);
}

const all = data.entries;
console.log(`rAF callbacks total           : ${data.rafCount}`);
console.log(`frame entries stored          : ${data.stored}`);
console.log(`click marked at page-now       : ${data.clickT ? data.clickT.toFixed(1) + 'ms' : '(not set)'}`);

// Split: drop the very first entry (dt=0) and split at click time.
// "post" = frames after the trusted click = actual gameplay/streaming we care about.
const clickT = data.clickT || 0;
function analyze(label, arr) {
  // arr: [{t, dt, cb}]; ignore dt<=0 (first frame / discontinuities of 0)
  const dts = arr.map(e => e.dt).filter(d => d > 0);
  const cbs = arr.map(e => e.cb).filter(c => c >= 0);
  if (dts.length === 0) { console.log(`\n--- ${label}: no frames ---`); return null; }
  const sorted = [...dts].sort((a, b) => a - b);
  const n = sorted.length;
  const q = p => sorted[Math.min(n - 1, Math.floor(p * n))];
  const sum = dts.reduce((a, b) => a + b, 0);
  const mean = sum / n;
  const median = q(0.5);
  const p95 = q(0.95), p99 = q(0.99), max = sorted[n - 1], min = sorted[0];
  // span in seconds (wall) covered by these frames
  const span = (arr[arr.length - 1].t - arr[0].t) / 1000;
  const fpsWall = span > 0 ? (n / span) : 0;
  const fpsFromMean = 1000 / mean;
  const jank33 = dts.filter(d => d > 33).length;
  const jank50 = dts.filter(d => d > 50).length;
  const hitch100 = dts.filter(d => d > 100).length;
  // callback (WASM/JS) cost stats
  const cbSorted = [...cbs].sort((a, b) => a - b);
  const cbMean = cbs.reduce((a, b) => a + b, 0) / cbs.length;
  const cbMedian = cbSorted[Math.floor(cbSorted.length / 2)];
  const cbP95 = cbSorted[Math.floor(cbSorted.length * 0.95)];
  const cbMax = cbSorted[cbSorted.length - 1];
  // mean fraction of frame time spent inside the callback (WASM) vs idle/present
  const cbSum = cbs.reduce((a, b) => a + b, 0);
  const cbFracOfFrame = cbSum / sum;

  console.log(`\n--- ${label} ---`);
  console.log(`  frames (dt>0)               : ${n}  over ${span.toFixed(1)}s`);
  console.log(`  FPS (wall / from-mean)      : ${fpsWall.toFixed(1)} / ${fpsFromMean.toFixed(1)}`);
  console.log(`  frame dt  min               : ${min.toFixed(2)} ms`);
  console.log(`  frame dt  mean              : ${mean.toFixed(2)} ms`);
  console.log(`  frame dt  median            : ${median.toFixed(2)} ms`);
  console.log(`  frame dt  p95               : ${p95.toFixed(2)} ms`);
  console.log(`  frame dt  p99               : ${p99.toFixed(2)} ms`);
  console.log(`  frame dt  MAX               : ${max.toFixed(2)} ms`);
  console.log(`  jank  >33ms                 : ${jank33}  (${(100*jank33/n).toFixed(1)}%)`);
  console.log(`  jank  >50ms                 : ${jank50}  (${(100*jank50/n).toFixed(1)}%)`);
  console.log(`  hitch >100ms                : ${hitch100} (${(100*hitch100/n).toFixed(2)}%)`);
  console.log(`  rAF callback cost mean      : ${cbMean.toFixed(2)} ms`);
  console.log(`  rAF callback cost median    : ${cbMedian.toFixed(2)} ms`);
  console.log(`  rAF callback cost p95       : ${cbP95.toFixed(2)} ms`);
  console.log(`  rAF callback cost MAX       : ${cbMax.toFixed(2)} ms`);
  console.log(`  callback (WASM) % of frame  : ${(100*cbFracOfFrame).toFixed(1)}%  (rest = idle wait / vsync / present)`);
  return { dts, arr, mean, median, p95, p99, max, jank33, hitch100, n };
}

const pre = all.filter(e => clickT && e.t < clickT);
const post = all.filter(e => !clickT || e.t >= clickT);
analyze('ALL frames', all);
if (clickT) analyze('PRE-click (menu)', pre);
const postStats = analyze(clickT ? 'POST-click (gameplay)' : 'POST (no click split)', post);

// Worst N frames (by dt) with timestamps relative to click, plus callback cost.
const sourceForWorst = (clickT ? post : all);
const worst = [...sourceForWorst].filter(e => e.dt > 0).sort((a, b) => b.dt - a.dt).slice(0, 20);
console.log('\n--- WORST 20 frames (post-click) : dt / callbackCost / t-since-click ---');
for (const w of worst) {
  const rel = clickT ? ((w.t - clickT) / 1000).toFixed(2) + 's' : (w.t / 1000).toFixed(2) + 's';
  console.log(`  dt=${w.dt.toFixed(1).padStart(7)}ms  cb=${w.cb.toFixed(1).padStart(7)}ms  @ ${rel.padStart(8)}`);
}

// Per-second jank histogram (post-click) to reveal periodicity vs startup cluster.
if (postStats) {
  const buckets = new Map(); // secSinceClick -> {frames, jank33, sumJankMs, maxDt}
  for (const e of post) {
    if (e.dt <= 0) continue;
    const sec = Math.floor((clickT ? (e.t - clickT) : e.t) / 1000);
    let b = buckets.get(sec);
    if (!b) { b = { frames: 0, jank33: 0, sumJankMs: 0, maxDt: 0 }; buckets.set(sec, b); }
    b.frames++;
    if (e.dt > 33) { b.jank33++; b.sumJankMs += (e.dt - 16.7); }
    if (e.dt > b.maxDt) b.maxDt = e.dt;
  }
  const secs = [...buckets.keys()].sort((a, b) => a - b);
  console.log('\n--- per-second timeline (since click): frames | jank>33 | maxDt(ms) | bar ---');
  for (const s of secs) {
    const b = buckets.get(s);
    const bar = '#'.repeat(Math.min(40, b.jank33));
    console.log(`  +${String(s).padStart(2)}s  ${String(b.frames).padStart(3)}f  ${String(b.jank33).padStart(3)}j  max=${b.maxDt.toFixed(0).padStart(4)}  ${bar}`);
  }
}

// ---- CDP Performance.getMetrics attribution (cumulative deltas) ----
console.log('\n--- CDP Performance.getMetrics (cumulative seconds; delta over run) ---');
if (metricSamples.length >= 2) {
  const first = metricSamples.find(s => s.tag === 'pre-click') || metricSamples[0];
  const last = metricSamples[metricSamples.length - 1];
  const keys = ['TaskDuration', 'ScriptDuration', 'LayoutDuration', 'RecalcStyleDuration', 'V8CompileDuration', 'LayoutCount', 'RecalcStyleCount'];
  const wallSec = (last.t - first.t) / 1000;
  console.log(`  window (${first.tag} -> ${last.tag}) wall = ${wallSec.toFixed(1)}s`);
  for (const k of keys) {
    const a = first.map[k], b = last.map[k];
    if (a == null || b == null) continue;
    const d = b - a;
    const pct = (k.endsWith('Duration')) ? `  (${(100 * d / wallSec).toFixed(1)}% of wall)` : '';
    console.log(`  ${k.padEnd(22)}: +${d.toFixed(3)}${k.endsWith('Duration') ? 's' : ''}${pct}`);
  }
  // ScriptDuration / TaskDuration ratio = how much of busy CPU time is JS/WASM.
  const dTask = (last.map.TaskDuration - first.map.TaskDuration);
  const dScript = (last.map.ScriptDuration - first.map.ScriptDuration);
  const dLayout = (last.map.LayoutDuration || 0) - (first.map.LayoutDuration || 0);
  if (dTask > 0) {
    console.log(`  => Script/Task ratio        : ${(100 * dScript / dTask).toFixed(1)}%  (JS+WASM share of main-thread busy time)`);
    console.log(`  => Layout/Task ratio        : ${(100 * dLayout / dTask).toFixed(1)}%`);
  }
} else {
  console.log('  (insufficient metric samples)');
}

console.log('\n=====================================================');
try { child.kill('SIGKILL'); } catch {}
process.exit(0);
