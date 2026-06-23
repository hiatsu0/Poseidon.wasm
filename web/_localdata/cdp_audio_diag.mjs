// Measure the cause of audio CLICKING in the WASM game's streamed menu music.
// Emscripten's OpenAL plays streamed audio as back-to-back AudioBufferSourceNodes.
// We hook the Web Audio API (createBufferSource + node.start) BEFORE app JS runs
// via Page.addScriptToEvaluateOnNewDocument, then collect:
//   - AudioContext.sampleRate
//   - per-buffer: buffer.sampleRate / duration / numberOfChannels, when, currentTime
//   - GAP between consecutive started buffers = when_n - (when_{n-1}+dur_{n-1})
//   - count of sample-rate mismatches and late/clamped schedules
// Node 22 (built-in WebSocket + fetch). No npm deps.
import { spawn } from 'node:child_process';

const CHROME = process.env.CHROME || 'C:/Program Files/Google/Chrome/Application/chrome.exe';
const URL = process.argv[2] || 'http://127.0.0.1:8741/game.html';
const PORT = parseInt(process.argv[3] || '9344', 10);

const child = spawn(CHROME, [
  '--headless=new', `--remote-debugging-port=${PORT}`,
  '--no-first-run', '--no-default-browser-check', '--disable-extensions',
  '--user-data-dir=' + process.env.TEMP + '/cdp_audio_diag_' + PORT,
  '--window-size=900,760', '--enable-gpu', '--ignore-gpu-blocklist',
  '--autoplay-policy=no-user-gesture-required', // harmless; we still inject a gesture
  'about:blank',
], { stdio: 'ignore' });

const sleep = ms => new Promise(r => setTimeout(r, ms));

// We connect to the BROWSER target first so we can use Target/Page lifecycle cleanly,
// but the simplest robust path (matching the existing helpers) is to open a fresh page
// target and drive it. However addScriptToEvaluateOnNewDocument must be installed BEFORE
// the document loads. To guarantee that, we open the page at about:blank, enable Page,
// install the script, THEN navigate to the real URL.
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
    if (/__AUDIO_DIAG__/.test(txt)) console.log('[page]', txt);
  }
});
await new Promise(r => ws.addEventListener('open', r));

// ---- Instrumentation installed before any app script executes ----
const HOOK = `(${function () {
  const W = window;
  if (W.__AUDIO_DIAG) return;
  const D = W.__AUDIO_DIAG = {
    ctxSampleRate: null,
    sampleRatesSeen: {},          // sampleRate -> count (all buffers)
    streamedSampleRates: {},      // sampleRate -> count (short buffers < 0.5s)
    totalStarted: 0,
    streamedStarted: 0,
    mismatchCount: 0,             // streamed buffers whose sampleRate != ctx.sampleRate
    lateCount: 0,                 // when < currentTime at start() (clamped)
    gaps: [],                     // gap samples (seconds) between consecutive streamed buffers
    // per source-node chain we track the previous (when+duration) by destination identity.
    // Emscripten routes each streamed AL source through one gain node; we key the "previous
    // buffer end" by the gain/destination node the source connects to. To keep it simple and
    // robust we track a single global "lastStreamedEnd" plus per-connect-target ends.
    perTargetLastEnd: new Map(),
    started: [],                  // raw records (capped)
  };
  const AC = W.AudioContext || W.webkitAudioContext;
  if (!AC) { console.log('__AUDIO_DIAG__ no AudioContext constructor'); return; }

  // Track which destination each source connects to, so gaps are computed per-chain.
  const origConnect = AudioNode.prototype.connect;
  const nodeTarget = new WeakMap(); // sourceNode -> first node it connected to (identity)
  AudioNode.prototype.connect = function (dest) {
    try {
      if (this.__isStreamSrc && !nodeTarget.has(this)) nodeTarget.set(this, dest);
    } catch {}
    return origConnect.apply(this, arguments);
  };

  const origCBS = AC.prototype.createBufferSource;
  AC.prototype.createBufferSource = function () {
    const ctx = this;
    if (D.ctxSampleRate == null) {
      D.ctxSampleRate = ctx.sampleRate;
      console.log('__AUDIO_DIAG__ ctx.sampleRate=' + ctx.sampleRate);
    }
    const node = origCBS.apply(this, arguments);
    node.__isStreamSrc = true;
    const origStart = node.start.bind(node);
    node.start = function (when, offset, dur) {
      try {
        const buf = node.buffer;
        const now = ctx.currentTime;
        const w = (when == null) ? now : when;
        if (buf) {
          const sr = buf.sampleRate, d = buf.duration, ch = buf.numberOfChannels;
          D.totalStarted++;
          D.sampleRatesSeen[sr] = (D.sampleRatesSeen[sr] || 0) + 1;
          const isShort = d < 0.5;
          if (isShort) {
            D.streamedStarted++;
            D.streamedSampleRates[sr] = (D.streamedSampleRates[sr] || 0) + 1;
            if (sr !== D.ctxSampleRate) D.mismatchCount++;
            if (w < now - 1e-9) D.lateCount++;
            // gap vs previous buffer on the SAME chain target
            const tgt = nodeTarget.get(node) || ctx.destination;
            const prevEnd = D.perTargetLastEnd.get(tgt);
            if (prevEnd != null) {
              const gap = w - prevEnd; // >0 silence gap, <0 overlap
              D.gaps.push(gap);
            }
            D.perTargetLastEnd.set(tgt, w + d);
            if (D.started.length < 4000) {
              D.started.push({ sr: sr, dur: d, ch: ch, when: w, now: now });
            }
          }
        }
      } catch (e) { /* swallow */ }
      return origStart(when, offset, dur);
    };
    return node;
  };
  console.log('__AUDIO_DIAG__ hooks installed');
}})();`;

await cmd('Page.enable');
await cmd('Runtime.enable');
await cmd('Page.addScriptToEvaluateOnNewDocument', { source: HOOK });

// Now navigate to the real URL; the hook runs on the new document before app JS.
console.log('navigating to', URL);
await cmd('Page.navigate', { url: URL });

// Boot + wait for the menu music streaming to begin. Audio stays suspended until gesture.
console.log('waiting 10s for boot...');
await sleep(10000);

// Inject TRUSTED click to resume the AudioContext (CDP Input events are trusted).
const x = 450, y = 300;
await cmd('Input.dispatchMouseEvent', { type: 'mousePressed', x, y, button: 'left', clickCount: 1, buttons: 1 });
await cmd('Input.dispatchMouseEvent', { type: 'mouseReleased', x, y, button: 'left', clickCount: 1, buttons: 0 });
console.log(`injected trusted click at (${x},${y}); collecting ~12s of audio activity...`);

await sleep(12000);

// Read back the diagnostics, computing gap stats in the page for precision.
const evalRes = await cmd('Runtime.evaluate', {
  returnByValue: true,
  expression: `(() => {
    const D = window.__AUDIO_DIAG;
    if (!D) return { error: 'no __AUDIO_DIAG' };
    const gaps = D.gaps;
    let min = Infinity, max = -Infinity, sum = 0, absSum = 0;
    for (const g of gaps) { if (g < min) min = g; if (g > max) max = g; sum += g; absSum += Math.abs(g); }
    const n = gaps.length;
    const mean = n ? sum / n : 0;
    const absMean = n ? absSum / n : 0;
    // also: how many gaps are "significant" (>1 sample worth at ctx rate)
    const sr = D.ctxSampleRate || 48000;
    const oneSample = 1 / sr;
    let nonZero = 0; for (const g of gaps) if (Math.abs(g) > oneSample) nonZero++;
    return {
      ctxSampleRate: D.ctxSampleRate,
      sampleRatesSeen: D.sampleRatesSeen,
      streamedSampleRates: D.streamedSampleRates,
      totalStarted: D.totalStarted,
      streamedStarted: D.streamedStarted,
      mismatchCount: D.mismatchCount,
      lateCount: D.lateCount,
      gapCount: n,
      gapMin: n ? min : null,
      gapMax: n ? max : null,
      gapMean: mean,
      gapAbsMean: absMean,
      gapNonZeroCount: nonZero,
      sampleStreamedBuffers: D.started.slice(0, 6),
      lastStreamedBuffers: D.started.slice(-4),
    };
  })()`,
});

const r = evalRes.result && evalRes.result.value;
console.log('\n================ AUDIO DIAG RESULTS ================');
if (!r || r.error) {
  console.log('ERROR reading diag:', r && r.error ? r.error : '(no value)');
} else {
  const sr = r.ctxSampleRate || 48000;
  const msToSamp = s => (s * sr);
  console.log('AudioContext.sampleRate        :', r.ctxSampleRate, 'Hz');
  console.log('All buffer sampleRates seen    :', JSON.stringify(r.sampleRatesSeen));
  console.log('Streamed (<0.5s) sampleRates   :', JSON.stringify(r.streamedSampleRates));
  console.log('Total buffers started          :', r.totalStarted);
  console.log('Streamed buffers started       :', r.streamedStarted);
  console.log('Sample-rate MISMATCH count     :', r.mismatchCount, '(streamed buffers whose SR != ctx SR)');
  console.log('Late/clamped schedules         :', r.lateCount, '(when < currentTime)');
  console.log('--- GAP stats (when_n - (when_{n-1}+dur_{n-1})) ---');
  console.log('Gap samples counted            :', r.gapCount);
  if (r.gapCount) {
    console.log(`Gap min   : ${(r.gapMin*1000).toFixed(4)} ms  (${msToSamp(r.gapMin).toFixed(2)} samples)`);
    console.log(`Gap max   : ${(r.gapMax*1000).toFixed(4)} ms  (${msToSamp(r.gapMax).toFixed(2)} samples)`);
    console.log(`Gap mean  : ${(r.gapMean*1000).toFixed(4)} ms  (${msToSamp(r.gapMean).toFixed(2)} samples)`);
    console.log(`Gap |mean|: ${(r.gapAbsMean*1000).toFixed(4)} ms  (${msToSamp(r.gapAbsMean).toFixed(2)} samples)`);
    console.log(`Gaps > 1 sample (abs)          : ${r.gapNonZeroCount} of ${r.gapCount}`);
  }
  console.log('--- first streamed buffers ---');
  for (const b of (r.sampleStreamedBuffers||[])) {
    console.log(`  sr=${b.sr} dur=${(b.dur*1000).toFixed(2)}ms ch=${b.ch} when=${b.when.toFixed(5)} now=${b.now.toFixed(5)}`);
  }
  console.log('--- last streamed buffers ---');
  for (const b of (r.lastStreamedBuffers||[])) {
    console.log(`  sr=${b.sr} dur=${(b.dur*1000).toFixed(2)}ms ch=${b.ch} when=${b.when.toFixed(5)} now=${b.now.toFixed(5)}`);
  }
}
console.log('===================================================');

try { child.kill('SIGKILL'); } catch {}
process.exit(0);
