/* esp-pedal simulator front end. Audio is processed block by block by the C11
 * library on the local server and streamed here as float32 PCM. */
"use strict";

const BLOCK = 2048;             // samples per request (42.7 ms at 48 kHz)
const TARGET_QUEUE = 48000 * 0.16; // keep ~160 ms buffered
let ctx = null, node = null, gain = null, queued = 0, pumping = false;
let info = null, st = null;
let lastState = null;

const $ = (id) => document.getElementById(id);

function toast(msg) {
  const t = $("toast"); t.textContent = msg; t.classList.add("show");
  clearTimeout(toast._t); toast._t = setTimeout(() => t.classList.remove("show"), 2200);
}

async function api(path, opts) {
  const r = await fetch(path, opts);
  if (!r.ok) { let e = {}; try { e = await r.json(); } catch (_) {} throw new Error(e.error || r.statusText); }
  return r;
}
async function control(obj) {
  const r = await api("/api/control", { method: "POST", body: JSON.stringify(obj) });
  st = await r.json();
  render();
  return st;
}

/* ---------------- audio ---------------- */
async function ensureAudio() {
  if (ctx) { if (ctx.state === "suspended") await ctx.resume(); return; }
  ctx = new (window.AudioContext || window.webkitAudioContext)({ sampleRate: 48000 });
  gain = ctx.createGain();
  gain.gain.value = parseFloat($("vol").value);
  gain.connect(ctx.destination);
  try {
    await ctx.audioWorklet.addModule("/web/pcm-player.js");
    node = new AudioWorkletNode(ctx, "pcm-player", { outputChannelCount: [2] });
    node.port.onmessage = (e) => { queued = e.data.queued; };
  } catch (err) {
    // Fallback for browsers without AudioWorklet
    node = ctx.createScriptProcessor(1024, 0, 2);
    node._q = []; node._off = 0;
    node.port = { postMessage: (m) => { if (m.pcm) node._q.push(m.pcm); if (m.flush) { node._q = []; node._off = 0; } } };
    node.onaudioprocess = (ev) => {
      const L = ev.outputBuffer.getChannelData(0), R = ev.outputBuffer.getChannelData(1);
      let q = 0;
      for (let i = 0; i < L.length; i++) {
        let v = 0;
        if (node._q.length) { const c = node._q[0]; v = c[node._off++]; if (node._off >= c.length) { node._q.shift(); node._off = 0; } }
        L[i] = v; R[i] = v;
      }
      for (const c of node._q) q += c.length;
      queued = q;
    };
  }
  node.connect(gain);
  try {
    analyser = ctx.createAnalyser();
    analyser.fftSize = 2048;
    analyser.smoothingTimeConstant = 0.6;
    node.connect(analyser);          // tap only; analyser is not routed to the speakers
    EPLcd.setAnalyser(analyser);
  } catch (e) { analyser = null; }
}

async function pump() {
  if (pumping || !node) return;
  pumping = true;
  try {
    while (ctx && queued < TARGET_QUEUE) {
      const r = await api("/api/audio?n=" + BLOCK);
      const pcm = new Float32Array(await r.arrayBuffer());
      node.port.postMessage({ pcm }, [pcm.buffer]);
      queued += pcm.length;
    }
  } catch (e) { console.error(e); }
  pumping = false;
}

/* ---------------- rendering ---------------- */
const lcd = $("lcd");
let analyser = null;

function drawLCD(s) {
  EPLcd.draw(lcd, s, performance.now() / 1000);
}

function setLed(el, rgb, square) {
  const [r, gg, b] = rgb;
  const lum = (r + gg + b) / 3;
  if (square) {
    if (lum > 12) {
      el.style.background = "linear-gradient(160deg, rgb(" + Math.min(255, r + 70) + "," + Math.min(255, gg + 70) + "," + Math.min(255, b + 70) + "), rgb(" + r + "," + gg + "," + b + ") 75%)";
      el.style.boxShadow = "0 0 " + (8 + lum / 8) + "px rgba(" + r + "," + gg + "," + b + ",.95), 0 0 0 1px rgba(255,255,255,.25), inset 0 1px 2px rgba(255,255,255,.35)";
    } else {
      el.style.background = "linear-gradient(160deg, #e9e7df, #bdbbb2)";
      el.style.boxShadow = "inset 0 1px 2px rgba(0,0,0,.35), 0 0 0 1px #2a2a2d";
    }
    return;
  }
  el.style.background = "radial-gradient(circle at 35% 30%, rgb(" + Math.min(255, r + 60) + "," + Math.min(255, gg + 60) + "," + Math.min(255, b + 60) + "), rgb(" + r + "," + gg + "," + b + ") 70%)";
  el.style.boxShadow = lum > 30 ? "0 0 " + (6 + lum / 12) + "px rgba(" + r + "," + gg + "," + b + ",.9), inset 0 1px 2px rgba(0,0,0,.4)" : "inset 0 1px 2px rgba(0,0,0,.8), 0 1px 0 rgba(255,255,255,.6)";
}

function render() {
  const s = st; if (!s) return;
  drawLCD(s);
  // knobs
  for (let p = 0; p < 3; p++) {
    const ang = -135 + 270 * s.pot[p];
    $("knob" + p).querySelector(".ptr").style.transform = "rotate(" + ang + "deg)";
    $("mp" + p).textContent = (p + 1) + ": " + s.pot_names[p] + " " + s.pot_text[p];
  }
  s.leds.forEach((c, i) => { setLed(ledEls[i], c, true); setLed(miniEls[i], c, true); });
  $("ledShows").textContent = s.led_mode ? "TUNER (pre-FX)" : "LEVEL (post-FX)";
  $("bypassLed").classList.toggle("on", !s.bypass);
  // monitor
  const t = s.tuner;
  $("mNote").textContent = t.valid ? t.note : "--";
  $("mHz").textContent = t.valid ? t.hz.toFixed(2) + " Hz" : "-- Hz";
  $("mCents").textContent = t.valid ? (t.cents >= 0 ? "+" : "") + t.cents.toFixed(1) + " cents" : "-- cents";
  const needle = $("mNeedle");
  needle.style.left = (t.valid ? 50 + t.cents : 50) + "%";
  const ac = Math.abs(t.cents);
  needle.style.background = !t.valid ? "#444" : ac <= 3 ? "#7dff9a" : ac <= 12 ? "#ffb347" : "#ff3b1f";
  $("mNote").style.color = needle.style.background;
  const pct = (db) => Math.max(0, Math.min(100, (db + 48) / 48 * 100));
  $("mRms").style.width = pct(s.level.rms_db) + "%";
  $("mPeak").style.left = pct(s.level.peak_hold_db) + "%";
  $("mRmsTxt").textContent = s.level.rms_db <= -119 ? "-∞" : s.level.rms_db.toFixed(1);
  $("mPeakTxt").textContent = s.level.peak_db <= -119 ? "-∞" : s.level.peak_db.toFixed(1);
  $("mClip").classList.toggle("on", s.level.clip);
  $("srcName").textContent = s.source || "-";
  $("posTxt").textContent = (s.position * s.length_sec).toFixed(2) + " / " + s.length_sec.toFixed(2) + " s";
  $("cpuTxt").textContent = (s.cpu_load * 100).toFixed(1) + " % of real time";
  $("nanTxt").textContent = s.nan_count;
  $("btnPlay").textContent = s.playing ? "❚❚ Pause" : "▶ Play";
  $("loopChk").checked = s.loop;
}

function animate() {
  if (st) drawLCD(st);
  requestAnimationFrame(animate);
}
requestAnimationFrame(animate);

let syncedSel = false;
async function poll() {
  try { const r = await api("/api/state"); st = await r.json(); render();
    if (!syncedSel && info && info.samples.includes(st.source)) { $("sampleSel").value = st.source; syncedSel = true; }
  } catch (e) {}
  setTimeout(poll, 50);
}

/* ---------------- controls ---------------- */
const ledEls = [], miniEls = [];
function buildLeds() {
  for (let i = 0; i < 8; i++) {
    const d = document.createElement("div"); d.className = "led"; $("ledbar").appendChild(d); ledEls.push(d);
    const m = document.createElement("div"); m.className = "led"; $("miniLeds").appendChild(m); miniEls.push(m);
  }
}

function bindKnob(p) {
  const el = $("knob" + p);
  let startY = 0, startV = 0, dragging = false;
  el.addEventListener("pointerdown", (e) => { dragging = true; startY = e.clientY; startV = st ? st.pot[p] : 0; el.setPointerCapture(e.pointerId); });
  el.addEventListener("pointermove", (e) => {
    if (!dragging) return;
    const v = Math.max(0, Math.min(1, startV + (startY - e.clientY) / 200));
    control({ pot: [p, v] });
  });
  el.addEventListener("pointerup", () => { dragging = false; });
  el.addEventListener("wheel", (e) => { e.preventDefault(); if (!st) return; control({ pot: [p, Math.max(0, Math.min(1, st.pot[p] - Math.sign(e.deltaY) * 0.03))] }); }, { passive: false });
  el.addEventListener("dblclick", () => control({ pot: [p, 0.5] }));
}

async function loadSample(name) {
  const r = await api("/api/load_sample?name=" + encodeURIComponent(name), { method: "POST" });
  const j = await r.json(); st = j.state; render();
  if (node) node.port.postMessage({ flush: true });
  toast("Loaded " + name);
}
async function uploadFile(file) {
  const buf = await file.arrayBuffer();
  try {
    const r = await api("/api/upload?name=" + encodeURIComponent(file.name), { method: "POST", body: buf });
    const j = await r.json(); st = j.state; render();
    if (node) node.port.postMessage({ flush: true });
    toast("Loaded " + file.name + " (" + st.length_sec.toFixed(2) + " s)");
  } catch (e) { toast("Could not load: " + e.message); }
}

async function init() {
  buildLeds();
  info = await (await api("/api/info")).json();
  $("verTxt").textContent = info.version;
  const sel = $("sampleSel");
  const LABELS = {
    "real_single_coil_riff.wav": "Riff - single-coil electric guitar DI (real)",
    "real_humbucker_chords.wav": "Chords & Arpeggio - humbucker/P90 electric guitar DI (real)",
    "real_clean_lead.wav": "Lead Melody - single-coil electric guitar DI (real)",
    "real_open_strings.wav": "Open Strings E-A-D-G-B-E - electric guitar DI (real, for tuner)",
  };
  for (const n of info.samples) { const o = document.createElement("option"); o.value = n; o.textContent = LABELS[n] || n; sel.appendChild(o); }
  if (info.default_sample && info.samples.includes(info.default_sample)) sel.value = info.default_sample;
  sel.onchange = () => loadSample(sel.value);

  $("btnPlay").onclick = async () => { await ensureAudio(); await control({ toggle_playing: true }); pump(); };
  $("btnStop").onclick = async () => { await control({ playing: false, seek: 0 }); if (node) node.port.postMessage({ flush: true }); queued = 0; };
  $("loopChk").onchange = (e) => control({ loop: e.target.checked });
  $("fileInput").onchange = (e) => { if (e.target.files[0]) uploadFile(e.target.files[0]); };
  $("vol").oninput = (e) => { if (gain) gain.gain.value = parseFloat(e.target.value); };
  $("btnExport").onclick = () => { const a = document.createElement("a"); a.href = "/api/export"; a.download = ""; document.body.appendChild(a); a.click(); a.remove(); };
  $("btnLedMode").onclick = () => control({ toggle_led_mode: true });
  $("fsPrev").onclick = () => control({ next: -1 });
  $("fsNext").onclick = () => control({ next: 1 });
  $("fsBypass").onclick = () => control({ toggle_bypass: true });
  for (let p = 0; p < 3; p++) bindKnob(p);

  window.addEventListener("keydown", async (e) => {
    if (e.target.tagName === "SELECT" || e.target.tagName === "INPUT") return;
    if (e.code === "Space") { e.preventDefault(); await ensureAudio(); await control({ toggle_playing: true }); pump(); }
    else if (e.key === "b" || e.key === "B") control({ toggle_bypass: true });
    else if (e.key === "ArrowLeft") control({ next: -1 });
    else if (e.key === "ArrowRight") control({ next: 1 });
    else if (e.key === "l" || e.key === "L") control({ toggle_led_mode: true });
  });

  window.addEventListener("dragover", (e) => { e.preventDefault(); document.body.classList.add("dragging"); });
  window.addEventListener("dragleave", () => document.body.classList.remove("dragging"));
  window.addEventListener("drop", (e) => {
    e.preventDefault(); document.body.classList.remove("dragging");
    const f = e.dataTransfer.files[0]; if (f) uploadFile(f);
  });

  setInterval(pump, 30);
  poll();
}
init().catch((e) => toast("Init error: " + e.message));
