/* esp-pedal simulator - LCD renderer (v2).
 *
 * Mirrors the OS/SDK LCD split defined in firmware/sdk/esp_pedal_sdk.h
 * (logical 320x240, drawn here at 3x = 960x720):
 *
 *   y   0.. 48   OS status strip        (EP_LCD_STATUS_H = 16)
 *   y  48..588   APP VIEWPORT           (100 % owned by the active effect app)
 *   y 588..720   OS/SDK bottom pot bar  (EP_LCD_POTBAR_H = 44), 3 equal columns
 *                whose centres sit directly above the 3 physical knobs.
 *
 * Every effect app draws a completely different screen in the viewport.
 * Audio data: dry/wet scope + 48-band spectrum from the C11 engine state,
 * optionally refined by a Web Audio AnalyserNode tapped on the output.
 */
"use strict";

const EPLcd = (() => {
  const W = 960, H = 720;
  const STATUS_H = 16 * 3;          // EP_LCD_STATUS_H
  const POTBAR_H = 44 * 3;          // EP_LCD_POTBAR_H
  const VP = { x: 0, y: STATUS_H, w: W, h: H - STATUS_H - POTBAR_H }; // ep_ui_viewport()
  const MONO = "Menlo, Consolas, 'DejaVu Sans Mono', monospace";
  const SANS = "-apple-system, 'Helvetica Neue', Helvetica, Arial, sans-serif";

  // App accent colours used to tint the OS pot bar subtly.
  const ACCENT = ["#ffb454", "#ff3b4e", "#d36bff", "#5fe0c0", "#62f08a", "#f2c14e"];

  const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
  const lerp = (a, b, t) => a + (b - a) * t;

  /* ------------------------------------------------------------ audio feed */
  let analyser = null, aTime = null, aFreq = null;
  function setAnalyser(an) {
    analyser = an;
    aTime = new Float32Array(an.fftSize);
    aFreq = new Float32Array(an.frequencyBinCount);
  }

  const A = {                       // per-frame audio features
    in: [], out: [], spec: [], level: 0, peak: 0, playing: false, t: 0,
  };

  function updateAudio(s, t) {
    A.in = s.scope_in; A.out = s.scope_out;
    A.t = t;
    A.playing = !!s.playing;
    // spectrum: engine bands (dB) -> 0..1
    const sp = s.spectrum.map((db) => clamp((db + 84) / 78, 0, 1));
    if (analyser && s.playing) {
      analyser.getFloatFrequencyData(aFreq);
      const sr = analyser.context.sampleRate, n = analyser.fftSize;
      for (let b = 0; b < sp.length; b++) {
        const f0 = 40 * Math.pow(400, b / sp.length), f1 = 40 * Math.pow(400, (b + 1) / sp.length);
        const k0 = Math.max(1, Math.floor(f0 * n / sr)), k1 = Math.max(k0 + 1, Math.ceil(f1 * n / sr));
        let mx = -200;
        for (let k = k0; k < k1 && k < aFreq.length; k++) mx = Math.max(mx, aFreq[k]);
        if (mx > -190) sp[b] = Math.max(sp[b] * 0.35, clamp((mx + 84) / 78, 0, 1));
      }
    }
    A.spec = sp;
    let pk = 0, sq = 0;
    for (let i = 0; i < A.out.length; i++) { const v = Math.abs(A.out[i]); pk = Math.max(pk, v); sq += v * v; }
    const rms = Math.sqrt(sq / Math.max(1, A.out.length));
    A.peak = pk;
    // smoothed level from the engine's post-FX RMS meter
    const target = clamp((s.level.rms_db + 54) / 54, 0, 1);
    A.level = lerp(A.level, Math.max(target, rms * 1.6), 0.35);
  }

  /* ------------------------------------------------------ drawing helpers */
  function rr(g, x, y, w, h, r) { g.beginPath(); g.roundRect(x, y, w, h, r); }
  function text(g, str, x, y, font, color, align = "left", base = "alphabetic") {
    g.font = font; g.fillStyle = color; g.textAlign = align; g.textBaseline = base; g.fillText(str, x, y);
    g.textAlign = "left"; g.textBaseline = "alphabetic";
  }
  function trace(g, arr, x, y, w, h, gain, map) {
    g.beginPath();
    const n = arr.length;
    for (let i = 0; i < n; i++) {
      let v = arr[i] * gain; if (map) v = map(v);
      v = clamp(v, -1.15, 1.15);
      const px = x + w * i / (n - 1), py = y + h / 2 - v * h * 0.46;
      if (i === 0) g.moveTo(px, py); else g.lineTo(px, py);
    }
  }
  function glowLine(g, color, width, blur) {
    g.save(); g.strokeStyle = color; g.lineWidth = width; g.lineJoin = "round"; g.lineCap = "round";
    if (blur) { g.shadowColor = color; g.shadowBlur = blur; }
    g.stroke(); g.restore();
  }

  /* ============================================================ 1 OVERDRIVE
   * Warm vintage tube amp: cream/amber oscilloscope, transfer curve,
   * glowing vacuum tubes, analog VU meter. */
  const od = { vu: 0 };
  function drawOverdrive(g, s, V) {
    const p = s.pot, drive = p[0], tone = p[1];
    // cream panel with warm vignette
    const bg = g.createLinearGradient(0, V.y, 0, V.y + V.h);
    bg.addColorStop(0, "#f6e7c8"); bg.addColorStop(1, "#e3c79a");
    g.fillStyle = bg; g.fillRect(V.x, V.y, V.w, V.h);
    g.save();
    g.strokeStyle = "rgba(120,70,20,.10)"; g.lineWidth = 1;
    for (let y = V.y + 6; y < V.y + V.h; y += 4) { g.beginPath(); g.moveTo(V.x, y); g.lineTo(V.x + V.w, y); g.stroke(); }
    g.restore();

    // header
    text(g, "Overdrive", V.x + 28, V.y + 56, "italic 700 46px Georgia, 'Times New Roman', serif", "#5a2e0c");
    text(g, "VINTAGE TUBE AMP  ·  12AX7", V.x + 30, V.y + 82, "600 15px " + SANS, "#9a5a22");
    text(g, s.bypass ? "BYPASSED" : "● ON", V.x + V.w - 28, V.y + 52, "700 18px " + SANS, s.bypass ? "#a33" : "#3d7a2a", "right");

    // --- oscilloscope (left) ---
    const sx = V.x + 28, sy = V.y + 100, sw = 560, sh = 300;
    rr(g, sx, sy, sw, sh, 14); g.fillStyle = "#2a1a0c"; g.fill();
    g.strokeStyle = "#8a5a2a"; g.lineWidth = 4; g.stroke();
    g.save(); rr(g, sx + 6, sy + 6, sw - 12, sh - 12, 10); g.clip();
    const scr = g.createRadialGradient(sx + sw / 2, sy + sh / 2, 20, sx + sw / 2, sy + sh / 2, sw * 0.6);
    scr.addColorStop(0, "#3b2612"); scr.addColorStop(1, "#1c1006");
    g.fillStyle = scr; g.fillRect(sx, sy, sw, sh);
    g.strokeStyle = "rgba(255,190,90,.16)"; g.lineWidth = 1;
    for (let i = 1; i < 10; i++) { g.beginPath(); g.moveTo(sx + sw * i / 10, sy); g.lineTo(sx + sw * i / 10, sy + sh); g.stroke(); }
    for (let i = 1; i < 8; i++) { g.beginPath(); g.moveTo(sx, sy + sh * i / 8); g.lineTo(sx + sw, sy + sh * i / 8); g.stroke(); }
    g.strokeStyle = "rgba(255,190,90,.35)";
    g.beginPath(); g.moveTo(sx, sy + sh / 2); g.lineTo(sx + sw, sy + sh / 2); g.stroke();
    // dry input faint
    trace(g, A.in, sx + 8, sy + 8, sw - 16, sh - 16, 1.4);
    g.save(); g.setLineDash([6, 6]); glowLine(g, "rgba(255,220,170,.45)", 2, 0); g.restore();
    // soft-clipped wet output
    trace(g, A.out, sx + 8, sy + 8, sw - 16, sh - 16, 1.4);
    glowLine(g, "#ffb347", 4, 18);
    trace(g, A.out, sx + 8, sy + 8, sw - 16, sh - 16, 1.4);
    glowLine(g, "#ffe2a8", 1.6, 0);
    g.restore();
    text(g, "SCOPE · OUT", sx + 16, sy + 26, "700 13px " + MONO, "rgba(255,200,120,.8)");
    text(g, "- - - IN", sx + 120, sy + 26, "700 13px " + MONO, "rgba(255,220,170,.5)");

    // --- right column: tubes + transfer curve ---
    const rx = V.x + 612, rw = V.w - 612 - 28;
    // vacuum tubes
    const tubeTop = V.y + 104, tubeH = 176;
    const glow = clamp(0.18 + 0.55 * drive + 0.45 * A.level, 0, 1);
    for (let k = 0; k < 2; k++) {
      const cx = rx + rw * (0.28 + 0.44 * k), bw = 78;
      // glass envelope
      g.save();
      g.beginPath();
      g.moveTo(cx - bw / 2, tubeTop + tubeH);
      g.lineTo(cx - bw / 2, tubeTop + 34);
      g.quadraticCurveTo(cx - bw / 2, tubeTop, cx, tubeTop);
      g.quadraticCurveTo(cx + bw / 2, tubeTop, cx + bw / 2, tubeTop + 34);
      g.lineTo(cx + bw / 2, tubeTop + tubeH);
      g.closePath();
      const glass = g.createLinearGradient(cx - bw / 2, 0, cx + bw / 2, 0);
      glass.addColorStop(0, "rgba(255,255,255,.55)"); glass.addColorStop(0.5, "rgba(255,240,210,.18)"); glass.addColorStop(1, "rgba(120,70,20,.25)");
      g.fillStyle = glass; g.fill();
      g.strokeStyle = "rgba(90,50,15,.55)"; g.lineWidth = 2; g.stroke();
      g.clip();
      // halo
      const halo = g.createRadialGradient(cx, tubeTop + tubeH * 0.55, 4, cx, tubeTop + tubeH * 0.55, 80);
      halo.addColorStop(0, "rgba(255,150,40," + (0.85 * glow).toFixed(3) + ")");
      halo.addColorStop(1, "rgba(255,90,10,0)");
      g.fillStyle = halo; g.fillRect(cx - bw, tubeTop, bw * 2, tubeH);
      // plates
      g.fillStyle = "rgba(60,40,25,.55)"; g.fillRect(cx - 24, tubeTop + 40, 8, tubeH - 64); g.fillRect(cx + 16, tubeTop + 40, 8, tubeH - 64);
      // filaments
      for (let f = -1; f <= 1; f += 2) {
        g.beginPath();
        for (let i = 0; i <= 30; i++) {
          const yy = tubeTop + 44 + (tubeH - 74) * i / 30;
          const xx = cx + f * 7 + Math.sin(i * 1.3) * 2.5;
          if (i === 0) g.moveTo(xx, yy); else g.lineTo(xx, yy);
        }
        g.strokeStyle = "rgb(255," + Math.round(120 + 110 * glow) + "," + Math.round(40 + 120 * glow) + ")";
        g.lineWidth = 2.4; g.shadowColor = "#ff8a1a"; g.shadowBlur = 6 + 22 * glow; g.stroke();
      }
      g.restore();
      // base
      g.fillStyle = "#3a2414"; rr(g, cx - bw / 2 - 4, tubeTop + tubeH - 2, bw + 8, 16, 3); g.fill();
      for (let q = -2; q <= 2; q++) { g.fillStyle = "#c9b58a"; g.fillRect(cx + q * 12 - 2, tubeTop + tubeH + 14, 4, 8); }
      text(g, "V" + (k + 1), cx, tubeTop + tubeH + 40, "700 13px " + SANS, "#6b3a12", "center");
    }

    // transfer curve
    const tx = rx, ty = tubeTop + tubeH + 56, tw = rw, th = V.y + V.h - ty - 22;
    rr(g, tx, ty, tw, th, 10); g.fillStyle = "rgba(255,248,232,.75)"; g.fill();
    g.strokeStyle = "rgba(110,60,20,.5)"; g.lineWidth = 2; g.stroke();
    g.strokeStyle = "rgba(110,60,20,.25)"; g.lineWidth = 1;
    g.beginPath(); g.moveTo(tx + 10, ty + th / 2); g.lineTo(tx + tw - 10, ty + th / 2); g.stroke();
    g.beginPath(); g.moveTo(tx + tw / 2, ty + 22); g.lineTo(tx + tw / 2, ty + th - 8); g.stroke();
    g.beginPath(); g.moveTo(tx + 10, ty + th - 8); g.lineTo(tx + tw - 10, ty + 22); g.stroke();
    const k = 1 + drive * 14;
    const norm = Math.tanh(k);
    g.beginPath();
    for (let i = 0; i <= 80; i++) {
      const x = -1 + 2 * i / 80;
      const y = Math.tanh(k * x) / norm;
      const px = tx + 10 + (tw - 20) * (x + 1) / 2, py = ty + th / 2 + 7 - y * (th / 2 - 18);
      if (i === 0) g.moveTo(px, py); else g.lineTo(px, py);
    }
    glowLine(g, "#b8460a", 3.5, 0);
    // operating point from live peak
    const ox = clamp(A.out[Math.floor(A.out.length / 2)] || 0, -1, 1);
    const opx = tx + 10 + (tw - 20) * (ox + 1) / 2, opy = ty + th / 2 + 7 - (Math.tanh(k * ox) / norm) * (th / 2 - 18);
    g.fillStyle = "#ff7a1a"; g.beginPath(); g.arc(opx, opy, 6, 0, Math.PI * 2); g.fill();
    text(g, "TRANSFER", tx + 12, ty + 17, "700 13px " + SANS, "#6b3a12");
    text(g, "DRIVE " + Math.round(drive * 100) + "%", tx + tw - 12, ty + 17, "700 13px " + MONO, "#b8460a", "right");

    // --- analog VU meter (bottom left under scope) ---
    const vx = sx, vy = sy + sh + 18, vw = sw, vh = V.y + V.h - vy - 20;
    rr(g, vx, vy, vw, vh, 12); g.fillStyle = "#fbf1da"; g.fill();
    g.strokeStyle = "#8a5a2a"; g.lineWidth = 3; g.stroke();
    const pcx = vx + vw / 2, pcy = vy + vh - 8, rad = vh - 44;
    const a0 = -Math.PI / 2 - 0.95, a1 = -Math.PI / 2 + 0.95;
    // scale arc
    g.strokeStyle = "#3a2414"; g.lineWidth = 2;
    g.beginPath(); g.arc(pcx, pcy, rad, a0, a1); g.stroke();
    g.strokeStyle = "#c0201a"; g.lineWidth = 5;
    g.beginPath(); g.arc(pcx, pcy, rad, lerp(a0, a1, 0.78), a1); g.stroke();
    const marks = [["-20", 0], ["-10", 0.3], ["-7", 0.42], ["-5", 0.52], ["-3", 0.62], ["0", 0.78], ["+3", 1]];
    for (const [lab, f] of marks) {
      const a = lerp(a0, a1, f);
      g.strokeStyle = f >= 0.78 ? "#c0201a" : "#3a2414"; g.lineWidth = 2;
      g.beginPath(); g.moveTo(pcx + Math.cos(a) * rad, pcy + Math.sin(a) * rad); g.lineTo(pcx + Math.cos(a) * (rad - 9), pcy + Math.sin(a) * (rad - 9)); g.stroke();
      text(g, lab, pcx + Math.cos(a) * (rad + 14), pcy + Math.sin(a) * (rad + 14) + 4, "700 12px " + SANS, f >= 0.78 ? "#c0201a" : "#3a2414", "center");
    }
    // VU ballistics
    const vuT = clamp((s.level.rms_db + 26) / 30, 0, 1.02);
    od.vu = lerp(od.vu, vuT, vuT > od.vu ? 0.25 : 0.08);
    const na = lerp(a0, a1, clamp(od.vu, 0, 1.02));
    g.strokeStyle = "#1c1006"; g.lineWidth = 3;
    g.beginPath(); g.moveTo(pcx, pcy); g.lineTo(pcx + Math.cos(na) * (rad - 2), pcy + Math.sin(na) * (rad - 2)); g.stroke();
    g.beginPath(); g.arc(pcx, pcy, 6, 0, Math.PI * 2); g.fillStyle = "#3a2414"; g.fill();
    text(g, "VU", vx + vw - 18, vy + vh - 12, "italic 700 22px Georgia, serif", "#6b3a12", "right");
    text(g, "TONE " + Math.round(tone * 100) + "%", vx + 16, vy + 22, "700 13px " + MONO, "#6b3a12");
    text(g, "OUTPUT " + s.level.rms_db.toFixed(1) + " dB", vx + vw - 16, vy + 22, "700 13px " + MONO, "#6b3a12", "right");
  }

  /* ================================================================= 2 FUZZ
   * Brutalist retro industrial: crimson / black / white pixel grid, jagged
   * hard-clipped waveform, clipping rails, aggressive spectrum spikes. */
  function drawFuzz(g, s, V) {
    const fz = s.pot[0];
    g.fillStyle = "#070707"; g.fillRect(V.x, V.y, V.w, V.h);
    const PX = 12;
    g.strokeStyle = "rgba(255,255,255,.06)"; g.lineWidth = 1;
    for (let x = V.x; x <= V.x + V.w; x += PX) { g.beginPath(); g.moveTo(x + .5, V.y); g.lineTo(x + .5, V.y + V.h); g.stroke(); }
    for (let y = V.y; y <= V.y + V.h; y += PX) { g.beginPath(); g.moveTo(V.x, y + .5); g.lineTo(V.x + V.w, y + .5); g.stroke(); }
    // hazard stripes
    g.save(); g.beginPath(); g.rect(V.x, V.y, V.w, 14); g.clip();
    for (let x = V.x - 20; x < V.x + V.w + 20; x += 28) {
      g.fillStyle = "#d8102a"; g.beginPath(); g.moveTo(x, V.y + 14); g.lineTo(x + 14, V.y); g.lineTo(x + 28, V.y); g.lineTo(x + 14, V.y + 14); g.fill();
    }
    g.restore();

    // pixel title
    text(g, "FUZZ", V.x + 28, V.y + 92, "900 72px " + MONO, "#d8102a");
    text(g, "FUZZ", V.x + 34, V.y + 96, "900 72px " + MONO, "rgba(255,255,255,.0)");
    g.fillStyle = "#fff"; g.fillRect(V.x + 226, V.y + 42, 250, 52);
    text(g, "HARD CLIP", V.x + 238, V.y + 80, "900 34px " + MONO, "#070707");
    text(g, "// BRUTALIST DISTORTION UNIT", V.x + 30, V.y + 118, "700 15px " + MONO, "#ffffff");
    text(g, s.bypass ? "[ BYPASS ]" : "[ ENGAGED ]", V.x + V.w - 28, V.y + 80, "900 22px " + MONO, s.bypass ? "#fff" : "#d8102a", "right");

    // waveform box
    const sx = V.x + 24, sy = V.y + 136, sw = V.w - 48 - 300, sh = 250;
    g.fillStyle = "#000"; g.fillRect(sx, sy, sw, sh);
    g.strokeStyle = "#fff"; g.lineWidth = 3; g.strokeRect(sx, sy, sw, sh);
    // clipping rails that tighten with Fuzz
    const rail = 0.92 - 0.66 * fz;
    for (const sgn of [-1, 1]) {
      const ry = sy + sh / 2 - sgn * rail * sh * 0.46;
      g.save(); g.setLineDash([14, 8]); g.strokeStyle = "#d8102a"; g.lineWidth = 3;
      g.beginPath(); g.moveTo(sx, ry); g.lineTo(sx + sw, ry); g.stroke(); g.restore();
      g.fillStyle = "#d8102a";
      if (sgn > 0) g.fillRect(sx, sy, sw, ry - sy); else g.fillRect(sx, ry, sw, sy + sh - ry);
      g.globalAlpha = 1;
    }
    // redraw dark clip zones translucent
    g.fillStyle = "rgba(0,0,0,.55)";
    const rTop = sy + sh / 2 - rail * sh * 0.46, rBot = sy + sh / 2 + rail * sh * 0.46;
    g.fillRect(sx, sy, sw, rTop - sy); g.fillRect(sx, rBot, sw, sy + sh - rBot);
    // stepped (pixel) jagged trace
    const n = A.out.length, step = sw / n;
    g.beginPath();
    for (let i = 0; i < n; i++) {
      const v = clamp(A.out[i] * 1.5, -1.08, 1.08);
      const px = sx + i * step, py = Math.round((sy + sh / 2 - v * sh * 0.46) / 4) * 4;
      if (i === 0) g.moveTo(px, py); else { g.lineTo(px, py); g.lineTo(px + step, py); }
    }
    glowLine(g, "#ffffff", 4, 0);
    text(g, "CLIP ±" + rail.toFixed(2), sx + 10, rTop + 20, "700 14px " + MONO, "#ff5a6e");
    text(g, "TONE " + s.pot_text[1], sx + sw - 10, rTop + 20, "700 14px " + MONO, "#bbbbbb", "right");

    // spectrum spikes (right)
    const bx = sx + sw + 20, bw = 280, by = sy, bh = sh;
    g.fillStyle = "#000"; g.fillRect(bx, by, bw, bh);
    g.strokeStyle = "#fff"; g.lineWidth = 3; g.strokeRect(bx, by, bw, bh);
    const nb = 16, colw = (bw - 16) / nb;
    for (let b = 0; b < nb; b++) {
      let v = 0;
      for (let q = 0; q < 3; q++) v = Math.max(v, A.spec[b * 3 + q] || 0);
      v = Math.pow(v, 0.8);
      const hgt = Math.round(v * (bh - 30) / 6) * 6;
      const x = bx + 8 + b * colw;
      for (let yy = 0; yy < hgt; yy += 6) {
        g.fillStyle = yy > (bh - 30) * 0.72 ? "#ffffff" : "#d8102a";
        g.fillRect(x + 2, by + bh - 8 - yy - 5, colw - 4, 5);
      }
    }
    text(g, "SPECTRUM", bx + 10, by + 22, "700 14px " + MONO, "#fff");

    // bottom readout row: big segmented numbers
    const ry = sy + sh + 18, rh = V.y + V.h - ry - 18;
    const cells = [["FUZZ", s.pot_text[0]], ["TONE", s.pot_text[1]], ["LEVEL", s.pot_text[2]], ["OUT", s.level.rms_db.toFixed(1) + "dB"]];
    const cw = (V.w - 48 - 3 * 12) / 4;
    cells.forEach(([k, v], i) => {
      const x = V.x + 24 + i * (cw + 12);
      g.fillStyle = i === 3 ? "#d8102a" : "#111"; g.fillRect(x, ry, cw, rh);
      g.strokeStyle = "#fff"; g.lineWidth = 2; g.strokeRect(x, ry, cw, rh);
      text(g, k, x + 10, ry + 20, "700 13px " + MONO, i === 3 ? "#fff" : "#d8102a");
      text(g, String(v).toUpperCase(), x + cw / 2, ry + rh - 14, "900 34px " + MONO, "#fff", "center");
    });
  }

  /* =========================================================== 3 OCTAVE FUZZ
   * Dual-octave harmonic mirror: indigo space, dual traces, mirrored
   * harmonic energy bars FUND vs +1 OCT. */
  const ofz = { fund: 0, oct: 0 };
  function drawOctaveFuzz(g, s, V) {
    const oct = s.pot[1];
    const bg = g.createLinearGradient(0, V.y, V.w, V.y + V.h);
    bg.addColorStop(0, "#120a33"); bg.addColorStop(0.55, "#22104a"); bg.addColorStop(1, "#0a1a3a");
    g.fillStyle = bg; g.fillRect(V.x, V.y, V.w, V.h);
    // stars
    g.fillStyle = "rgba(255,255,255,.25)";
    for (let i = 0; i < 40; i++) { const x = (i * 197) % V.w, y = V.y + ((i * 83) % V.h); g.fillRect(x, y, 2, 2); }

    text(g, "OCTAVE", V.x + 28, V.y + 52, "300 40px " + SANS, "#e8dcff");
    text(g, "FUZZ", V.x + 196, V.y + 52, "800 40px " + SANS, "#ff4fd8");
    text(g, "DUAL-OCTAVE HARMONIC MIRROR", V.x + 30, V.y + 76, "600 14px " + MONO, "#5fe6ff");
    text(g, s.bypass ? "BYPASS" : "◉ ACTIVE", V.x + V.w - 28, V.y + 50, "700 18px " + MONO, s.bypass ? "#ff4fd8" : "#5fe6ff", "right");

    // mirror scope
    const sx = V.x + 28, sy = V.y + 92, sw = V.w - 56, sh = 270, mid = sy + sh / 2;
    rr(g, sx, sy, sw, sh, 16); g.fillStyle = "rgba(6,4,24,.75)"; g.fill();
    g.strokeStyle = "rgba(150,110,255,.45)"; g.lineWidth = 2; g.stroke();
    g.save(); rr(g, sx, sy, sw, sh, 16); g.clip();
    // upper half tint / lower half tint
    g.fillStyle = "rgba(255,79,216,.06)"; g.fillRect(sx, sy, sw, sh / 2);
    g.fillStyle = "rgba(95,230,255,.06)"; g.fillRect(sx, mid, sw, sh / 2);
    g.strokeStyle = "rgba(255,255,255,.35)"; g.setLineDash([4, 8]); g.lineWidth = 1.5;
    g.beginPath(); g.moveTo(sx, mid); g.lineTo(sx + sw, mid); g.stroke(); g.setLineDash([]);
    // upper octave: full-wave rectified ( |x| with DC removed, doubled frequency), upper half
    const n = A.out.length;
    let mean = 0; for (let i = 0; i < n; i++) mean += Math.abs(A.in[i]); mean /= n;
    g.beginPath();
    for (let i = 0; i < n; i++) {
      const v = clamp((Math.abs(A.in[i]) - mean) * 3.0 * (0.35 + 0.9 * oct), -0.95, 0.95);
      const px = sx + sw * i / (n - 1), py = sy + sh * 0.26 - v * sh * 0.22;
      if (i === 0) g.moveTo(px, py); else g.lineTo(px, py);
    }
    glowLine(g, "#ff4fd8", 3.5, 16);
    // fundamental: mirrored into the lower half
    g.beginPath();
    for (let i = 0; i < n; i++) {
      const v = clamp(-A.in[i] * 1.6, -0.95, 0.95);
      const px = sx + sw * i / (n - 1), py = sy + sh * 0.75 - v * sh * 0.22;
      if (i === 0) g.moveTo(px, py); else g.lineTo(px, py);
    }
    glowLine(g, "#5fe6ff", 3.5, 16);
    // fuzzed output thin white overlay on mirror axis
    trace(g, A.out, sx, sy, sw, sh, 0.9);
    glowLine(g, "rgba(255,255,255,.55)", 1.4, 0);
    g.restore();
    text(g, "+1 OCTAVE · FULL-WAVE RECTIFIED", sx + 16, sy + 24, "700 14px " + MONO, "#ff4fd8");
    text(g, "FUNDAMENTAL · MIRRORED", sx + 16, sy + sh - 12, "700 14px " + MONO, "#5fe6ff");
    text(g, "OUT", sx + sw - 16, mid - 8, "700 13px " + MONO, "rgba(255,255,255,.6)", "right");

    // split harmonic energy bars
    const hy = sy + sh + 20, hh = V.y + V.h - hy - 18;
    // estimate energies: fundamental from dry low-band, octave from rectified signal + high bands
    let lo = 0; for (let b = 0; b < 12; b++) lo += A.spec[b] || 0; lo /= 12;
    let hi = 0; for (let b = 12; b < 30; b++) hi += A.spec[b] || 0; hi /= 18;
    const fundT = clamp(lo * (1.15 - 0.5 * oct), 0, 1);
    const octT = clamp(hi * (0.35 + 1.1 * oct), 0, 1);
    ofz.fund = lerp(ofz.fund, fundT, 0.3); ofz.oct = lerp(ofz.oct, octT, 0.3);
    const half = (sw - 150) / 2, cxm = sx + sw / 2;
    const rows = 2, rh = (hh - 12) / rows;
    const drawHalf = (row, labelL, labelR, valL, valR, colL, colR) => {
      const y = hy + row * (rh + 12);
      const hgt = rh;
      // left grows leftwards from centre gap
      rr(g, cxm - 75 - half, y, half, hgt, 8); g.fillStyle = "rgba(255,255,255,.06)"; g.fill();
      rr(g, cxm + 75, y, half, hgt, 8); g.fillStyle = "rgba(255,255,255,.06)"; g.fill();
      const wl = half * valL, wr = half * valR;
      g.save(); g.shadowBlur = 18;
      g.shadowColor = colL; g.fillStyle = colL; rr(g, cxm - 75 - wl, y, wl, hgt, 8); g.fill();
      g.shadowColor = colR; g.fillStyle = colR; rr(g, cxm + 75, y, wr, hgt, 8); g.fill();
      g.restore();
      text(g, labelL, cxm - 75 - half + 12, y + hgt / 2 + 6, "800 16px " + MONO, "#0a0620");
      text(g, labelR, cxm + 75 + 12, y + hgt / 2 + 6, "800 16px " + MONO, "#0a0620");
    };
    drawHalf(0, "FUND", "+1 OCT", ofz.fund, ofz.oct, "#5fe6ff", "#ff4fd8");
    // second row: spectrum split low/high bands as small segments
    const y2 = hy + rh + 12;
    rr(g, sx, y2, sw, rh, 8); g.fillStyle = "rgba(255,255,255,.05)"; g.fill();
    const segs = 48, segw = (sw - 16) / segs;
    for (let b = 0; b < segs; b++) {
      const v = A.spec[b] || 0;
      const hgt = v * (rh - 22);
      g.fillStyle = b < segs / 2 ? "rgba(95,230,255," + (0.35 + 0.65 * v).toFixed(2) + ")" : "rgba(255,79,216," + (0.35 + 0.65 * v).toFixed(2) + ")";
      g.fillRect(sx + 8 + b * segw + 1, y2 + rh - 6 - hgt, segw - 2, hgt);
    }
    text(g, "OCTAVE BLEND " + Math.round(oct * 100) + "%", cxm, y2 + 16, "700 13px " + MONO, "#e8dcff", "center");
  }

  /* ================================================================= 4 ECHO
   * Analog tape delay machine: teal studio deck, spinning reels, tape path,
   * decaying echo-tap timeline. */
  const ec = { angle: 0, last: 0, taps: [] };
  function reel(g, cx, cy, R, ang, fill) {
    g.save();
    // tape pack
    g.beginPath(); g.arc(cx, cy, R, 0, Math.PI * 2); g.fillStyle = "#3a2418"; g.fill();
    g.strokeStyle = "rgba(0,0,0,.5)"; g.lineWidth = 2; g.stroke();
    g.beginPath(); g.arc(cx, cy, R * fill, 0, Math.PI * 2); g.fillStyle = "#5a3a24"; g.fill();
    for (let r = R * fill + 3; r < R - 2; r += 4) { g.beginPath(); g.arc(cx, cy, r, 0, Math.PI * 2); g.strokeStyle = "rgba(20,10,5,.35)"; g.lineWidth = 1; g.stroke(); }
    // flange
    g.beginPath(); g.arc(cx, cy, R * fill, 0, Math.PI * 2); g.fillStyle = "#d9efe9"; g.fill();
    g.strokeStyle = "#6fa89a"; g.lineWidth = 3; g.stroke();
    g.translate(cx, cy); g.rotate(ang);
    for (let k = 0; k < 3; k++) {
      g.rotate(Math.PI * 2 / 3);
      g.beginPath(); g.moveTo(0, -R * 0.16);
      g.lineTo(R * fill * 0.86, -R * 0.30); g.lineTo(R * fill * 0.86, R * 0.30); g.lineTo(0, R * 0.16);
      g.closePath(); g.fillStyle = "#0f3b36"; g.fill();
    }
    g.beginPath(); g.arc(0, 0, R * 0.15, 0, Math.PI * 2); g.fillStyle = "#c9d8d3"; g.fill();
    g.beginPath(); g.arc(0, 0, R * 0.06, 0, Math.PI * 2); g.fillStyle = "#0f3b36"; g.fill();
    g.restore();
  }
  function drawEcho(g, s, V) {
    const time = s.pot[0], fb = s.pot[1], mix = s.pot[2];
    const bg = g.createLinearGradient(0, V.y, 0, V.y + V.h);
    bg.addColorStop(0, "#0d2f31"); bg.addColorStop(1, "#07201f");
    g.fillStyle = bg; g.fillRect(V.x, V.y, V.w, V.h);
    // brushed metal lines
    g.strokeStyle = "rgba(255,255,255,.025)";
    for (let y = V.y; y < V.y + V.h; y += 3) { g.beginPath(); g.moveTo(V.x, y); g.lineTo(V.x + V.w, y); g.stroke(); }

    text(g, "ECHO", V.x + 28, V.y + 50, "700 38px " + SANS, "#d7fff4");
    text(g, "ANALOG TAPE DELAY  ·  MODEL EP-3", V.x + 150, V.y + 46, "600 15px " + MONO, "#5fe0c0");
    text(g, s.bypass ? "■ STOP" : "▶ PLAY", V.x + V.w - 28, V.y + 46, "700 18px " + MONO, s.bypass ? "#ff8a6a" : "#5fe0c0", "right");

    // deck plate
    const dx = V.x + 24, dy = V.y + 66, dw = 560, dh = 300;
    rr(g, dx, dy, dw, dh, 14);
    const plate = g.createLinearGradient(0, dy, 0, dy + dh);
    plate.addColorStop(0, "#1d4a48"); plate.addColorStop(1, "#123331");
    g.fillStyle = plate; g.fill(); g.strokeStyle = "#5fe0c0"; g.lineWidth = 2; g.stroke();
    // reel rotation: shorter delay time -> faster tape
    const dt = ec.last ? Math.min(0.1, A.t - ec.last) : 0; ec.last = A.t;
    const speed = (s.bypass ? 0.15 : 1) * (0.6 + 3.2 * (1 - time));
    ec.angle += dt * speed * (A.playing || true ? 1 : 0);
    const R = 112, cy = dy + 134, c1 = dx + 150, c2 = dx + dw - 150;
    // tape path
    g.strokeStyle = "#6b4428"; g.lineWidth = 7; g.lineJoin = "round";
    g.beginPath();
    g.moveTo(c1, cy - R - 2); g.lineTo(c1 - 40, dy + dh - 34);
    g.lineTo(c2 + 40, dy + dh - 34); g.lineTo(c2, cy - R - 2);
    g.stroke();
    // heads
    const heads = [0.3, 0.5, 0.7];
    heads.forEach((f, i) => {
      const hx = lerp(c1 - 40, c2 + 40, f);
      g.fillStyle = i === 0 ? "#c9d8d3" : "#9fb8b0"; rr(g, hx - 14, dy + dh - 58, 28, 22, 3); g.fill();
      g.fillStyle = "#07201f"; g.fillRect(hx - 2, dy + dh - 58, 4, 22);
    });
    reel(g, c1, cy, R, ec.angle, 0.62 + 0.2 * Math.sin(A.t * 0.05));
    reel(g, c2, cy, R, ec.angle * 0.8, 0.82 - 0.2 * Math.sin(A.t * 0.05));
    // pinch roller / capstan
    g.beginPath(); g.arc(lerp(c1, c2, 0.5), dy + dh - 34, 12, 0, Math.PI * 2); g.fillStyle = "#0b0b0b"; g.fill();
    g.strokeStyle = "#5fe0c0"; g.lineWidth = 2; g.stroke();
    text(g, "SUPPLY", c1, dy + 24, "700 13px " + MONO, "#a9e8d8", "center");
    text(g, "TAKE-UP", c2, dy + 24, "700 13px " + MONO, "#a9e8d8", "center");
    text(g, "IPS " + (3.75 + 11.25 * (1 - time)).toFixed(2), dx + dw / 2, dy + dh - 8, "700 13px " + MONO, "#a9e8d8", "center");

    // right: tape echo controls as studio panel
    const px = dx + dw + 18, pw = V.x + V.w - 24 - px;
    rr(g, px, dy, pw, dh, 14); g.fillStyle = "rgba(5,24,23,.8)"; g.fill();
    g.strokeStyle = "#2f6f66"; g.lineWidth = 2; g.stroke();
    text(g, "TAPE MONITOR", px + 16, dy + 28, "700 14px " + MONO, "#5fe0c0");
    // mini waveform on the right panel
    const wy = dy + 44, wh = 110;
    g.fillStyle = "rgba(0,0,0,.35)"; g.fillRect(px + 14, wy, pw - 28, wh);
    trace(g, A.in, px + 14, wy, pw - 28, wh, 1.5); glowLine(g, "rgba(215,255,244,.35)", 1.5, 0);
    trace(g, A.out, px + 14, wy, pw - 28, wh, 1.5); glowLine(g, "#5fe0c0", 2.5, 10);
    // three small rotary indicators
    const kn = [["TIME", time, s.pot_text[0]], ["F.BACK", fb, s.pot_text[1]], ["MIX", mix, s.pot_text[2]]];
    kn.forEach(([lab, v, txt], i) => {
      const kx = px + pw * (i + 0.5) / 3, ky = dy + 214, kr = 30;
      g.beginPath(); g.arc(kx, ky, kr, 0, Math.PI * 2); g.fillStyle = "#0a2624"; g.fill();
      g.strokeStyle = "#2f6f66"; g.lineWidth = 2; g.stroke();
      g.beginPath(); g.arc(kx, ky, kr - 5, Math.PI * 0.75, Math.PI * 0.75 + Math.PI * 1.5 * v); g.strokeStyle = "#5fe0c0"; g.lineWidth = 4; g.stroke();
      const a = Math.PI * 0.75 + Math.PI * 1.5 * v;
      g.beginPath(); g.moveTo(kx, ky); g.lineTo(kx + Math.cos(a) * (kr - 8), ky + Math.sin(a) * (kr - 8)); g.strokeStyle = "#d7fff4"; g.lineWidth = 3; g.stroke();
      text(g, lab, kx, ky + kr + 18, "700 12px " + MONO, "#a9e8d8", "center");
      text(g, String(txt), kx, ky + kr + 34, "700 12px " + MONO, "#d7fff4", "center");
    });

    // echo tap timeline
    const tx = V.x + 24, ty = dy + dh + 18, tw = V.w - 48, th = V.y + V.h - ty - 18;
    rr(g, tx, ty, tw, th, 12); g.fillStyle = "rgba(3,18,17,.85)"; g.fill();
    g.strokeStyle = "#2f6f66"; g.lineWidth = 2; g.stroke();
    text(g, "ECHO TAPS", tx + 14, ty + 22, "700 13px " + MONO, "#5fe0c0");
    text(g, "delay " + s.pot_text[0] + "  ·  feedback " + s.pot_text[1] + "  ·  mix " + s.pot_text[2], tx + tw - 14, ty + 22, "600 13px " + MONO, "#a9e8d8", "right");
    const base = ty + th - 22, top = ty + 34, maxH = base - top;
    g.strokeStyle = "rgba(95,224,192,.4)"; g.lineWidth = 2;
    g.beginPath(); g.moveTo(tx + 14, base); g.lineTo(tx + tw - 14, base); g.stroke();
    // dry hit
    const x0 = tx + 40, span = tw - 80;
    const dryH = maxH * 0.92;
    g.fillStyle = "#d7fff4"; rr(g, x0 - 7, base - dryH, 14, dryH, 4); g.fill();
    text(g, "DRY", x0, base + 16, "700 11px " + MONO, "#d7fff4", "center");
    const nTaps = 7;
    // spacing compresses visually with short time; show delay labels proportionally
    for (let k = 1; k <= nTaps; k++) {
      const amp = Math.pow(clamp(fb, 0, 0.97), k - 1) * (0.15 + 0.85 * mix);
      const xx = x0 + (span - 20) * k / (nTaps + 0.5);
      const pulse = 0.85 + 0.15 * Math.sin(A.t * 6 - k * 0.9);
      const hgt = maxH * clamp(Math.pow(amp, 0.6) * 0.92 * pulse * (A.playing ? 1 : 0.6), 0, 1);
      const grd = g.createLinearGradient(0, base - hgt, 0, base);
      grd.addColorStop(0, "#7dffdf"); grd.addColorStop(1, "rgba(95,224,192,.25)");
      g.fillStyle = grd; rr(g, xx - 7, base - hgt, 14, hgt, 4); g.fill();
      text(g, String(k), xx, base + 16, "700 11px " + MONO, "#a9e8d8", "center");
    }
  }

  /* ============================================================== 5 FLANGER
   * Jet-sweep comb filter: aviation radar green/cyan frequency response with
   * sweeping notches + live spectrum overlay. */
  const fl = { phase: 0, last: 0 };
  function drawFlanger(g, s, V) {
    const rate = s.pot[0], depth = s.pot[1], fbk = s.pot[2];
    g.fillStyle = "#02100c"; g.fillRect(V.x, V.y, V.w, V.h);
    // radar grid
    g.strokeStyle = "rgba(60,220,150,.10)"; g.lineWidth = 1;
    for (let x = V.x; x < V.x + V.w; x += 40) { g.beginPath(); g.moveTo(x, V.y); g.lineTo(x, V.y + V.h); g.stroke(); }
    for (let y = V.y; y < V.y + V.h; y += 40) { g.beginPath(); g.moveTo(V.x, y); g.lineTo(V.x + V.w, y); g.stroke(); }

    text(g, "FLANGER", V.x + 28, V.y + 48, "800 36px " + SANS, "#7dffb0");
    text(g, "JET-SWEEP COMB FILTER ANALYZER", V.x + 200, V.y + 44, "600 15px " + MONO, "#3fd6e0");
    text(g, s.bypass ? "HOLD" : "SWEEP", V.x + V.w - 28, V.y + 44, "700 18px " + MONO, s.bypass ? "#ffcc55" : "#7dffb0", "right");

    // LFO phase: rate pot -> ~0.05..8 Hz (visual approximation)
    const dt = fl.last ? Math.min(0.1, A.t - fl.last) : 0; fl.last = A.t;
    const hz = 0.05 * Math.pow(160, rate);
    if (!s.bypass) fl.phase += dt * hz * Math.PI * 2;
    const lfo = 0.5 + 0.5 * Math.sin(fl.phase);

    const px = V.x + 64, py = V.y + 70, pw = V.w - 64 - 150, ph = 350;
    // plot background
    g.fillStyle = "rgba(0,20,14,.8)"; g.fillRect(px, py, pw, ph);
    // log frequency grid 50 Hz .. 10 kHz
    const fmin = 50, fmax = 10000;
    const fx = (f) => px + pw * Math.log(f / fmin) / Math.log(fmax / fmin);
    g.font = "600 12px " + MONO;
    for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
      const x = fx(f); g.strokeStyle = "rgba(60,220,150,.22)"; g.beginPath(); g.moveTo(x, py); g.lineTo(x, py + ph); g.stroke();
      text(g, f >= 1000 ? (f / 1000) + "k" : String(f), x, py + ph + 18, "600 12px " + MONO, "#4fae86", "center");
    }
    for (let db = 12; db >= -36; db -= 12) {
      const y = py + ph * (12 - db) / 48;
      g.strokeStyle = db === 0 ? "rgba(125,255,176,.45)" : "rgba(60,220,150,.18)";
      g.beginPath(); g.moveTo(px, y); g.lineTo(px + pw, y); g.stroke();
      text(g, (db > 0 ? "+" : "") + db, px - 8, y + 4, "600 12px " + MONO, "#4fae86", "right");
    }
    text(g, "Hz", px + pw + 4, py + ph + 18, "600 12px " + MONO, "#4fae86");
    text(g, "dB", px - 8, py - 8, "600 12px " + MONO, "#4fae86", "right");

    // live audio spectrum overlay (filled)
    g.beginPath(); g.moveTo(px, py + ph);
    const nb = A.spec.length;
    for (let b = 0; b < nb; b++) {
      const f = 40 * Math.pow(400, (b + 0.5) / nb);
      if (f < fmin || f > fmax) continue;
      const y = py + ph - A.spec[b] * ph * 0.92;
      g.lineTo(fx(f), y);
    }
    g.lineTo(px + pw, py + ph); g.closePath();
    g.fillStyle = "rgba(63,214,224,.22)"; g.fill();
    g.strokeStyle = "rgba(63,214,224,.7)"; g.lineWidth = 1.5; g.stroke();

    // comb filter magnitude: H(f) = 1 + g e^{-j 2 pi f tau}; notches at (k+1/2)/tau
    const tauMin = 0.0006, tauMax = 0.0006 + 0.009 * depth;
    const tau = lerp(tauMin, tauMax, lfo);
    const gg = 0.35 + 0.63 * fbk;
    g.save(); g.beginPath(); g.rect(px, py, pw, ph); g.clip();
    g.beginPath();
    for (let i = 0; i <= 600; i++) {
      const f = fmin * Math.pow(fmax / fmin, i / 600);
      const phs = 2 * Math.PI * f * tau;
      const mag = Math.sqrt(1 + gg * gg + 2 * gg * Math.cos(phs));
      const db = 20 * Math.log10(mag / (1 + gg) * 2 * (1 + gg) / 2 + 1e-6);
      const d = clamp(db + 6 * fbk, -48, 12);
      const x = px + pw * i / 600, y = py + ph * (12 - d) / 48;
      if (i === 0) g.moveTo(x, y); else g.lineTo(x, y);
    }
    glowLine(g, "#7dffb0", 3, 14);
    // notch markers
    for (let k = 0; k < 40; k++) {
      const f = (k + 0.5) / tau;
      if (f < fmin || f > fmax) continue;
      const x = fx(f);
      g.fillStyle = "#ff5fd0"; g.beginPath(); g.moveTo(x, py + 6); g.lineTo(x - 6, py - 4); g.lineTo(x + 6, py - 4); g.closePath(); g.fill();
    }
    g.restore();
    g.strokeStyle = "rgba(125,255,176,.6)"; g.lineWidth = 2; g.strokeRect(px, py, pw, ph);

    // radar sweep dial on the right
    const rcx = px + pw + 76, rcy = py + 80, RR = 58;
    g.beginPath(); g.arc(rcx, rcy, RR, 0, Math.PI * 2); g.fillStyle = "rgba(0,30,20,.9)"; g.fill();
    g.strokeStyle = "#3f9e74"; g.lineWidth = 2; g.stroke();
    for (let r = RR / 3; r < RR; r += RR / 3) { g.beginPath(); g.arc(rcx, rcy, r, 0, Math.PI * 2); g.strokeStyle = "rgba(125,255,176,.25)"; g.stroke(); }
    const sa = fl.phase % (Math.PI * 2);
    const wedge = g.createConicGradient ? g.createConicGradient(sa - 0.8, rcx, rcy) : null;
    if (wedge) { wedge.addColorStop(0, "rgba(125,255,176,0)"); wedge.addColorStop(0.12, "rgba(125,255,176,.45)"); wedge.addColorStop(0.13, "rgba(125,255,176,0)"); wedge.addColorStop(1, "rgba(125,255,176,0)");
      g.fillStyle = wedge; g.beginPath(); g.arc(rcx, rcy, RR - 2, 0, Math.PI * 2); g.fill(); }
    g.beginPath(); g.moveTo(rcx, rcy); g.lineTo(rcx + Math.cos(sa) * RR, rcy + Math.sin(sa) * RR); g.strokeStyle = "#7dffb0"; g.lineWidth = 2; g.stroke();
    text(g, "LFO", rcx, rcy + RR + 20, "700 13px " + MONO, "#7dffb0", "center");
    text(g, hz.toFixed(2) + " Hz", rcx, rcy + RR + 38, "700 14px " + MONO, "#3fd6e0", "center");

    // LFO waveform preview
    const lx = rcx - 64, ly = rcy + RR + 54, lw = 128, lh = 90;
    g.strokeStyle = "rgba(125,255,176,.3)"; g.strokeRect(lx, ly, lw, lh);
    g.beginPath();
    for (let i = 0; i <= 80; i++) {
      const x = lx + lw * i / 80, y = ly + lh / 2 - Math.sin(fl.phase - 4 + i / 80 * Math.PI * 4) * depth * lh * 0.42;
      if (i === 0) g.moveTo(x, y); else g.lineTo(x, y);
    }
    glowLine(g, "#3fd6e0", 2, 6);

    // bottom info line
    const iy = py + ph + 34;
    text(g, "NOTCH SPACING " + (1 / tau).toFixed(0) + " Hz    DEPTH " + Math.round(depth * 100) + "%    RESONANCE " + Math.round(fbk * 100) + "%    SWEEP " + (lfo * 100).toFixed(0) + "%",
      px, iy + 18, "700 15px " + MONO, "#7dffb0");
  }

  /* ============================================================= 6 OPTICAL VIBE
   * 60s psychedelic photocell bulb: violet/gold, pulsing lamp, 4 orbiting
   * CdS photocell nodes, chorus/vibrato morph. */
  const uv = { phase: 0, last: 0 };
  function drawOpticalVibe(g, s, V) {
    const speed = s.pot[0], inten = s.pot[1], mix = s.pot[2];
    const vibrato = mix > 0.66;   // high mix ~ vibrato character (no dry)
    const bg = g.createRadialGradient(V.w / 2, V.y + V.h / 2, 40, V.w / 2, V.y + V.h / 2, V.w * 0.6);
    bg.addColorStop(0, "#4a2370"); bg.addColorStop(0.6, "#2a1248"); bg.addColorStop(1, "#150826");
    g.fillStyle = bg; g.fillRect(V.x, V.y, V.w, V.h);

    const dt = uv.last ? Math.min(0.1, A.t - uv.last) : 0; uv.last = A.t;
    const hz = 0.1 * Math.pow(80, speed);
    if (!s.bypass) uv.phase += dt * hz * Math.PI * 2;
    // lamp asymmetry like a photocell LFO
    const lfo = 0.5 + 0.5 * Math.sin(uv.phase + 0.6 * Math.sin(uv.phase));

    // psychedelic rings
    const cx = V.x + V.w / 2, cy = V.y + V.h / 2 + 6;
    g.save();
    for (let k = 0; k < 9; k++) {
      const r = 60 + k * 34 + Math.sin(A.t * 0.7 + k) * 6;
      g.beginPath();
      for (let a = 0; a <= 120; a++) {
        const th = a / 120 * Math.PI * 2;
        const wob = 1 + 0.05 * Math.sin(th * (5 + k % 3) + A.t * (0.6 + k * 0.1));
        const x = cx + Math.cos(th) * r * wob * 1.25, y = cy + Math.sin(th) * r * wob * 0.8;
        if (a === 0) g.moveTo(x, y); else g.lineTo(x, y);
      }
      g.closePath();
      g.strokeStyle = k % 2 ? "rgba(242,193,78," + (0.10 + 0.10 * lfo).toFixed(3) + ")" : "rgba(214,140,255," + (0.12 + 0.1 * (1 - lfo)).toFixed(3) + ")";
      g.lineWidth = 3; g.stroke();
    }
    g.restore();

    text(g, "Optical Vibe", V.x + 28, V.y + 56, "italic 700 46px Georgia, 'Times New Roman', serif", "#f2c14e");
    text(g, "PHOTOCELL OPTICAL PHASER · 1968", V.x + 30, V.y + 80, "600 14px " + MONO, "#d9a6ff");
    // mode badge
    const badge = vibrato ? "VIBRATO" : "CHORUS";
    rr(g, V.x + V.w - 190, V.y + 24, 162, 40, 20);
    g.fillStyle = vibrato ? "rgba(242,193,78,.9)" : "rgba(160,90,230,.85)"; g.fill();
    text(g, badge, V.x + V.w - 109, V.y + 51, "800 20px " + SANS, vibrato ? "#2a1248" : "#fff", "center");
    if (s.bypass) text(g, "BYPASS", V.x + V.w - 109, V.y + 84, "700 14px " + MONO, "#f2c14e", "center");

    // orbit of photocells
    const orbR = 170 * (1.0 - 0.0);
    const nodes = [];
    for (let k = 0; k < 4; k++) {
      const a = uv.phase * 0.5 + k * Math.PI / 2 - Math.PI / 4;
      const ox = cx + Math.cos(a) * orbR * 1.25, oy = cy + Math.sin(a) * orbR * 0.78;
      nodes.push([ox, oy, k]);
    }
    // light beams from lamp to cells
    for (const [ox, oy, k] of nodes) {
      const lit = 0.25 + 0.75 * (0.5 + 0.5 * Math.sin(uv.phase + k * 1.3)) * (0.3 + 0.7 * inten);
      const grd = g.createLinearGradient(cx, cy, ox, oy);
      grd.addColorStop(0, "rgba(255,220,130," + (0.55 * lit + 0.1).toFixed(3) + ")");
      grd.addColorStop(1, "rgba(255,200,90," + (0.15 * lit).toFixed(3) + ")");
      g.strokeStyle = grd; g.lineWidth = 10 + 10 * lit; g.lineCap = "round";
      g.beginPath(); g.moveTo(cx, cy); g.lineTo(ox, oy); g.stroke();
    }
    // photocell nodes
    for (const [ox, oy, k] of nodes) {
      const lit = 0.25 + 0.75 * (0.5 + 0.5 * Math.sin(uv.phase + k * 1.3)) * (0.3 + 0.7 * inten);
      const r = 30 + 6 * lit;
      g.save(); g.shadowColor = "#f2c14e"; g.shadowBlur = 8 + 30 * lit;
      g.beginPath(); g.arc(ox, oy, r, 0, Math.PI * 2);
      g.fillStyle = "rgb(" + Math.round(90 + 150 * lit) + "," + Math.round(60 + 120 * lit) + "," + Math.round(40 + 40 * lit) + ")"; g.fill();
      g.restore();
      g.strokeStyle = "#f2c14e"; g.lineWidth = 2; g.stroke();
      // CdS serpentine pattern
      g.strokeStyle = "rgba(40,20,10,.8)"; g.lineWidth = 2; g.beginPath();
      for (let i = 0; i < 5; i++) { const yy = oy - 14 + i * 7; g.moveTo(ox - 16, yy); g.lineTo(ox + 16, yy); if (i < 4) { const xx = i % 2 ? ox - 16 : ox + 16; g.lineTo(xx, yy + 7); } }
      g.stroke();
      text(g, "LDR" + (k + 1), ox, oy + r + 18, "700 12px " + MONO, "#f2c14e", "center");
    }

    // central incandescent lamp
    const lampI = clamp((s.bypass ? 0.15 : 0.25) + 0.75 * lfo * (0.35 + 0.65 * inten) + 0.15 * A.level, 0, 1);
    const LR = 62;
    const halo = g.createRadialGradient(cx, cy, LR * 0.4, cx, cy, LR * 3.2);
    halo.addColorStop(0, "rgba(255,210,110," + (0.75 * lampI).toFixed(3) + ")");
    halo.addColorStop(1, "rgba(255,160,60,0)");
    g.fillStyle = halo; g.beginPath(); g.arc(cx, cy, LR * 3.2, 0, Math.PI * 2); g.fill();
    // bulb glass
    g.beginPath(); g.arc(cx, cy - 6, LR, 0, Math.PI * 2);
    const glassG = g.createRadialGradient(cx - 18, cy - 26, 6, cx, cy, LR);
    glassG.addColorStop(0, "rgba(255,255,240," + (0.55 + 0.4 * lampI).toFixed(3) + ")");
    glassG.addColorStop(0.6, "rgba(255,200,100," + (0.35 + 0.55 * lampI).toFixed(3) + ")");
    glassG.addColorStop(1, "rgba(180,110,40,.55)");
    g.fillStyle = glassG; g.fill();
    g.strokeStyle = "rgba(255,230,170,.8)"; g.lineWidth = 2; g.stroke();
    // filament
    g.beginPath();
    g.moveTo(cx - 20, cy + 22); g.lineTo(cx - 14, cy - 10);
    for (let i = 0; i <= 24; i++) { const x = cx - 14 + 28 * i / 24; const y = cy - 10 - (i % 2 ? 12 : 0); g.lineTo(x, y); }
    g.lineTo(cx + 20, cy + 22);
    g.strokeStyle = "rgb(255," + Math.round(170 + 80 * lampI) + "," + Math.round(80 + 150 * lampI) + ")";
    g.lineWidth = 3; g.shadowColor = "#ffd070"; g.shadowBlur = 10 + 20 * lampI; g.stroke(); g.shadowBlur = 0;
    // base
    g.fillStyle = "#8d8a80"; rr(g, cx - 22, cy + LR - 14, 44, 30, 4); g.fill();
    g.strokeStyle = "#4a4840"; for (let i = 0; i < 3; i++) { g.beginPath(); g.moveTo(cx - 22, cy + LR - 8 + i * 8); g.lineTo(cx + 22, cy + LR - 8 + i * 8); g.stroke(); }

    // left: LFO lamp brightness trace
    const lx = V.x + 24, ly = V.y + V.h - 118, lw = 230, lh = 94;
    rr(g, lx, ly, lw, lh, 10); g.fillStyle = "rgba(10,4,24,.6)"; g.fill();
    g.strokeStyle = "rgba(242,193,78,.5)"; g.lineWidth = 1.5; g.stroke();
    g.beginPath();
    for (let i = 0; i <= 90; i++) {
      const ph = uv.phase - 6 + i / 90 * 6;
      const v = 0.5 + 0.5 * Math.sin(ph + 0.6 * Math.sin(ph));
      const x = lx + lw * i / 90, y = ly + lh - 10 - v * (lh - 26) * (0.3 + 0.7 * inten);
      if (i === 0) g.moveTo(x, y); else g.lineTo(x, y);
    }
    glowLine(g, "#f2c14e", 2.5, 8);
    text(g, "LAMP LFO " + hz.toFixed(2) + " Hz", lx + 10, ly + 16, "700 12px " + MONO, "#f2c14e");

    // right: output waveform, colour morphs chorus -> vibrato
    const wx = V.x + V.w - 24 - 230, wy = ly;
    rr(g, wx, wy, lw, lh, 10); g.fillStyle = "rgba(10,4,24,.6)"; g.fill();
    g.strokeStyle = "rgba(217,166,255,.5)"; g.lineWidth = 1.5; g.stroke();
    if (!vibrato) { trace(g, A.in, wx, wy, lw, lh, 1.4); glowLine(g, "rgba(255,255,255,.35)", 1.5, 0); }
    trace(g, A.out, wx, wy, lw, lh, 1.4); glowLine(g, vibrato ? "#f2c14e" : "#d9a6ff", 2.5, 10);
    text(g, vibrato ? "PITCH (WET ONLY)" : "DRY + WET", wx + 10, wy + 16, "700 12px " + MONO, "#d9a6ff");
  }

  const APPS = [drawOverdrive, drawFuzz, drawOctaveFuzz, drawEcho, drawFlanger, drawOpticalVibe];

  /* ================================================= OS: top status strip */
  function drawStatus(g, s) {
    g.fillStyle = "#0b0d12"; g.fillRect(0, 0, W, STATUS_H);
    g.fillStyle = "#232833"; g.fillRect(0, STATUS_H - 2, W, 2);
    const acc = ACCENT[s.effect] || "#fff";
    // app index pill
    rr(g, 14, 9, 70, 30, 6); g.fillStyle = "#1a1e28"; g.fill();
    text(g, (s.effect + 1) + " / 6", 49, 30, "700 17px " + MONO, "#aab2c2", "center");
    text(g, s.effect_name.toUpperCase(), 98, 31, "800 22px " + SANS, acc);
    // right: bypass, mini tuner, LED mode
    let rx = W - 16;
    const ledTxt = s.led_mode ? "LED:TUN" : "LED:LVL";
    g.font = "800 17px " + MONO; const lw = g.measureText(ledTxt).width + 20;
    rr(g, rx - lw, 9, lw, 30, 6); g.fillStyle = s.led_mode ? "#3a2a12" : "#10301c"; g.fill();
    text(g, ledTxt, rx - lw / 2, 30, "800 17px " + MONO, s.led_mode ? "#ffb347" : "#5dff8f", "center");
    rx -= lw + 18;
    const t = s.tuner;
    const tTxt = t.valid ? "TUN " + t.note + " " + (t.cents >= 0 ? "+" : "") + t.cents.toFixed(0) + "c" : "TUN --";
    text(g, tTxt, rx, 30, "700 17px " + MONO, t.valid ? (Math.abs(t.cents) <= 3 ? "#7dff9a" : "#d8dce6") : "#6b7384", "right");
    rx -= 190;
    const bp = s.bypass ? "TRUE BYPASS" : "FX ON";
    text(g, bp, rx, 30, "800 17px " + MONO, s.bypass ? "#ffcc33" : "#33ff77", "right");
    g.font = "800 17px " + MONO; const bpw = g.measureText(bp).width;
    // centre: effect status text, fitted between the app title and the right-hand indicators
    g.font = "800 22px " + SANS; const titleEnd = 98 + g.measureText(s.effect_name.toUpperCase()).width + 24;
    const rightStart = rx - bpw - 24;
    let stx = s.status || "";
    g.font = "600 16px " + MONO;
    while (stx.length > 2 && g.measureText(stx).width > rightStart - titleEnd) stx = stx.slice(0, -2) + "…";
    text(g, stx, (titleEnd + rightStart) / 2, 30, "600 16px " + MONO, "#7f889a", "center");
  }

  /* ======================================== OS/SDK: bottom pot bar widget */
  function drawPotBar(g, s) {
    const y0 = H - POTBAR_H;
    const acc = ACCENT[s.effect] || "#ffb454";
    const bg = g.createLinearGradient(0, y0, 0, H);
    bg.addColorStop(0, "#151821"); bg.addColorStop(1, "#0b0d12");
    g.fillStyle = bg; g.fillRect(0, y0, W, POTBAR_H);
    g.fillStyle = "#2c3140"; g.fillRect(0, y0, W, 3);
    // OS tag
    text(g, "SDK", 10, y0 + POTBAR_H - 10, "700 11px " + MONO, "#3d4454");
    const cw = W / 3;
    for (let p = 0; p < 3; p++) {
      const x = p * cw;
      if (p > 0) { g.fillStyle = "#2c3140"; g.fillRect(x, y0 + 18, 2, POTBAR_H - 36); }
      // column header: static pot index + programmable label
      text(g, "POT " + (p + 1), x + 26, y0 + 36, "700 15px " + MONO, "#7f889a");
      text(g, String(s.pot_names[p]).toUpperCase(), x + 92, y0 + 38, "800 27px " + SANS, "#f2f3f6");
      text(g, String(s.pot_text[p]), x + cw - 26, y0 + 38, "700 26px " + MONO, acc, "right");
      // progress bar with knob indicator
      const bx = x + 26, bw = cw - 52, by = y0 + 66, bh = 22;
      rr(g, bx, by, bw, bh, 11); g.fillStyle = "#232836"; g.fill();
      const v = clamp(s.pot[p], 0, 1);
      if (v > 0.005) {
        rr(g, bx, by, Math.max(bh, bw * v), bh, 11);
        const grd = g.createLinearGradient(bx, 0, bx + bw, 0);
        grd.addColorStop(0, acc + "99"); grd.addColorStop(1, acc);
        g.fillStyle = grd; g.fill();
      }
      // tick marks 0 / 50 / 100
      g.fillStyle = "rgba(255,255,255,.18)";
      for (const f of [0.25, 0.5, 0.75]) g.fillRect(bx + bw * f, by + bh + 6, 2, 8);
      const kx = bx + bw * v;
      g.beginPath(); g.arc(kx, by + bh / 2, 14, 0, Math.PI * 2); g.fillStyle = "#f4f4f2"; g.fill();
      g.lineWidth = 3; g.strokeStyle = "#0b0d12"; g.stroke();
      // knob pointer showing the physical knob angle
      const ang = (-135 + 270 * v) * Math.PI / 180 - Math.PI / 2;
      g.beginPath(); g.moveTo(kx, by + bh / 2); g.lineTo(kx + Math.cos(ang) * 10, by + bh / 2 + Math.sin(ang) * 10);
      g.strokeStyle = "#111"; g.lineWidth = 3; g.stroke();
    }
  }

  /** Draw the whole LCD for state s at time t (seconds). */
  function draw(canvas, s, t) {
    const g = canvas.getContext("2d");
    updateAudio(s, t);
    g.save();
    g.clearRect(0, 0, W, H);
    // app viewport (clipped so apps can never paint over OS strips)
    g.save();
    g.beginPath(); g.rect(VP.x, VP.y, VP.w, VP.h); g.clip();
    const app = APPS[s.effect] || APPS[0];
    app(g, s, VP);
    if (s.bypass) {
      // subtle bypass veil is NOT applied: apps decide how to show bypass.
    }
    g.restore();
    drawStatus(g, s);
    drawPotBar(g, s);
    g.restore();
  }

  return { draw, setAnalyser, W, H, VP, STATUS_H, POTBAR_H };
})();
