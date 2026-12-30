// Voltix — конвертер файлів (працює повністю в браузері, тобто на ресурсах телефона/ПК)
// Зображення → .vxi, відео → .vxv (кадри + звук в одному файлі), аудіо → .wav, текст → .txt.
// Швидкість: кадри йдуть через requestVideoFrameCallback (швидке відтворення) або перемотку,
// важка математика (дизеринг, пошук висоти тону) — у Web Workers, по одному на ядро.
// Звук усередині .vxv: блок "VXAU" після кадрів: 'W' = повний WAV (AUX), 'T' = тони для буззера.
const VX = (() => {
// ── код, що виконується і в воркерах, і (запасний варіант) в головному потоці ──
function workerBody() {
  const BAYER4 = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5];
  const BAYER8 = [0,32,8,40,2,34,10,42,48,16,56,24,50,18,58,26,12,44,4,36,14,46,6,38,60,28,52,20,62,30,54,22,3,35,11,43,1,33,9,41,51,19,59,27,49,17,57,25,15,47,7,39,13,45,5,37,63,31,55,23,61,29,53,21];
  function dither(g, w, h, method, th) {
    const out = new Uint8Array(w * h);
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
      const i = y * w + x, o = g[i];
      if (method === 'bayer') { out[i] = o > (BAYER4[(y & 3) * 4 + (x & 3)] + 0.5) * 16 ? 1 : 0; continue; }
      if (method === 'bayer8') { out[i] = o > (BAYER8[(y & 7) * 8 + (x & 7)] + 0.5) * 4 ? 1 : 0; continue; }
      if (method === 'threshold') { out[i] = o >= th ? 1 : 0; continue; }
      const n = o >= th ? 255 : 0, e = o - n; out[i] = n ? 1 : 0;
      const add = (dx, dy, k) => { const X = x + dx, Y = y + dy; if (X >= 0 && X < w && Y < h) g[Y * w + X] += e * k; };
      if (method === 'atkinson') { add(1, 0, .125); add(2, 0, .125); add(-1, 1, .125); add(0, 1, .125); add(1, 1, .125); add(0, 2, .125); }
      else if (method === 'sierra') { add(1, 0, .5); add(-1, 1, .25); add(0, 1, .25); }
      else { add(1, 0, 7 / 16); add(-1, 1, 3 / 16); add(0, 1, 5 / 16); add(1, 1, 1 / 16); }
    }
    return out;
  }
  // Висота тону для буззера: нормована автокореляція у вікні, кожні stepMs
  function pitch(d, rate, stepMs, minF, maxF, gate) {
    const step = Math.max(1, Math.round(rate * stepMs / 1000)), win = Math.min(1024, step * 3 | 0 || 512), n = Math.floor(d.length / step);
    const out = new Uint16Array(n), lmin = Math.max(2, Math.floor(rate / maxF)), lmax = Math.min(win >> 1, Math.floor(rate / minF));
    for (let s = 0; s < n; s++) {
      const a = Math.max(0, s * step - (win >> 2)), b = Math.min(d.length, a + win);
      let e0 = 0; for (let i = a; i < b; i++) e0 += d[i] * d[i];
      if (Math.sqrt(e0 / Math.max(1, b - a)) < gate) { out[s] = 0; continue; }
      let best = 0, bl = 0;
      for (let l = lmin; l <= lmax; l++) {
        let c = 0, e1 = 0; for (let i = a; i + l < b; i++) { c += d[i] * d[i + l]; e1 += d[i + l] * d[i + l]; }
        const r = c / Math.sqrt(e0 * e1 + 1e-9);
        if (r > best) { best = r; bl = l; }
      }
      out[s] = best > 0.45 && bl ? Math.round(rate / bl) : 0;
    }
    // прибрати поодинокі «стрибки» (медіана з трьох)
    for (let s = 1; s < n - 1; s++) { const x = [out[s - 1], out[s], out[s + 1]].sort((p, q) => p - q); if (out[s] && Math.abs(out[s] - x[1]) > x[1] * 0.25) out[s] = x[1]; }
    return out;
  }
  function handle(m) {
    if (m.t === 'dither') return { r: dither(m.g, m.w, m.h, m.method, m.th) };
    if (m.t === 'pitch') { const r = pitch(m.d, m.rate, m.step, m.minF, m.maxF, m.gate); return { r, tr: [r.buffer] }; }
  }
  if (typeof document === 'undefined') self.onmessage = e => { const o = handle(e.data); self.postMessage({ id: e.data.id, r: o.r }, o.tr || []); };
  return { handle, dither };
}
const inline = workerBody();
let pool = null, pid = 0;
function getPool() {
  if (pool) return pool;
  pool = { ws: [], pend: new Map(), rr: 0 };
  try {
    const url = URL.createObjectURL(new Blob(['(' + workerBody.toString() + ')()'], { type: 'text/javascript' }));
    const n = Math.max(1, Math.min(4, (navigator.hardwareConcurrency || 2) - 1));
    for (let i = 0; i < n; i++) {
      const w = new Worker(url);
      w.onmessage = e => { const p = pool.pend.get(e.data.id); if (p) { pool.pend.delete(e.data.id); p(e.data.r); } };
      w.onerror = () => { pool.ws = []; };
      pool.ws.push(w);
    }
  } catch { pool.ws = []; }
  return pool;
}
function run(msg, transfer) {
  const p = getPool();
  if (!p.ws.length) return Promise.resolve(inline.handle(msg).r);
  return new Promise(res => { msg.id = ++pid; p.pend.set(msg.id, res); p.ws[p.rr++ % p.ws.length].postMessage(msg, transfer || []); });
}

// ── зображення ──
let cv = null;
function toGray(src, sw, sh, o) {
  if (o.rot === 90 || o.rot === 270) [sw, sh] = [sh, sw];
  let w = o.w, h = o.h;
  if (o.fit === 'fit') { const s = Math.min(o.w / sw, o.h / sh); w = Math.max(1, Math.round(sw * s)); h = Math.max(1, Math.round(sh * s)); }
  if (!cv) cv = document.createElement('canvas');
  if (cv.width !== w || cv.height !== h) { cv.width = w; cv.height = h; }
  const x = cv.getContext('2d', { willReadFrequently: true });
  x.imageSmoothingEnabled = true; x.imageSmoothingQuality = 'high';
  x.setTransform(1, 0, 0, 1, 0, 0);
  x.fillStyle = o.bg || '#000'; x.fillRect(0, 0, w, h);
  let dw = w, dh = h, ox = 0, oy = 0;
  if (o.fill) { const s = Math.max(w / sw, h / sh); dw = sw * s; dh = sh * s; ox = (w - dw) / 2; oy = (h - dh) / 2; }
  x.save(); x.translate(w / 2, h / 2); if (o.rot) x.rotate(o.rot * Math.PI / 180);
  const rw = (o.rot === 90 || o.rot === 270) ? dh : dw, rh = (o.rot === 90 || o.rot === 270) ? dw : dh;
  x.drawImage(src, -rw / 2 + (o.rot ? 0 : ox), -rh / 2 + (o.rot ? 0 : oy), rw, rh);
  x.restore();
  const d = x.getImageData(0, 0, w, h).data, N = w * h, g = new Float32Array(N);
  const b = o.brightness || 0, ct = (o.contrast || 0) / 100 + 1, gm = o.gamma || 1, ig = 1 / gm;
  for (let i = 0; i < N; i++) g[i] = (d[i * 4] * 0.299 + d[i * 4 + 1] * 0.587 + d[i * 4 + 2] * 0.114) / 255;
  if (o.auto) {                                                 // автоконтраст: розтягуємо 2%…98%
    const hist = new Uint32Array(256); for (let i = 0; i < N; i++) hist[g[i] * 255 | 0]++;
    let lo = 0, hi = 255, a = 0; while (lo < 255 && (a += hist[lo]) < N * .02) lo++; a = 0; while (hi > 0 && (a += hist[hi]) < N * .02) hi--;
    if (hi - lo > 10) for (let i = 0; i < N; i++) g[i] = Math.min(1, Math.max(0, (g[i] * 255 - lo) / (hi - lo)));
  }
  if (o.sharp) {                                                // різкість: 3×3
    const k = o.sharp / 100 * 1.2, c = new Float32Array(g);
    for (let y = 1; y < h - 1; y++) for (let X = 1; X < w - 1; X++) { const i = y * w + X; g[i] = Math.min(1, Math.max(0, c[i] + k * (4 * c[i] - c[i - 1] - c[i + 1] - c[i - w] - c[i + w]))); }
  }
  for (let i = 0; i < N; i++) {
    let v = gm === 1 ? g[i] : Math.pow(Math.max(0, g[i]), ig);
    v = Math.min(1, Math.max(0, (v - 0.5) * ct + 0.5 + b / 100)) * 255;
    g[i] = o.invert ? 255 - v : v;
  }
  return { g, w, h };
}
const dither = ({ g, w, h }, method, th = 128) => inline.dither(g, w, h, method, th);
function packRows(bits, w, h) {
  const rb = (w + 7) >> 3, d = new Uint8Array(rb * h);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (bits[y * w + x]) d[y * rb + (x >> 3)] |= 1 << (x & 7);
  return d;
}
function vxi(bits, w, h) {
  const p = packRows(bits, w, h), o = new Uint8Array(8 + p.length);
  o.set([86, 88, 73, 49, w & 255, w >> 8, h & 255, h >> 8]); o.set(p, 8); return o;
}
// Кадри (+ необов'язкові аудіо-блоки) → .vxv. key — повний кадр кожні key кадрів.
function vxv(frames, w, h, fps, key = 30, audio = []) {
  const parts = []; let prev = null, total = 14;
  frames.forEach((bits, i) => {
    const cur = packRows(bits, w, h);
    let t = 0, d = cur;
    if (prev && i % key) {
      const x = new Uint8Array(cur.length); let any = false;
      for (let k = 0; k < x.length; k++) { x[k] = cur[k] ^ prev[k]; if (x[k]) any = true; }
      if (!any) { t = 2; d = new Uint8Array(0); }
      else {
        const r = []; for (let k = 0; k < x.length;) { let n = 1; while (k + n < x.length && x[k + n] === x[k] && n < 255) n++; r.push(n, x[k]); k += n; }
        if (r.length < cur.length) { t = 1; d = Uint8Array.from(r); }
      }
    }
    const f = new Uint8Array(3 + d.length); f[0] = t; f[1] = d.length & 255; f[2] = d.length >> 8; f.set(d, 3);
    parts.push(f); total += f.length; prev = cur;
  });
  const au = audio.filter(Boolean), auLen = au.length ? 4 + au.reduce((s, a) => s + 5 + a.data.length, 0) : 0;
  const o = new Uint8Array(total + auLen), n = frames.length;
  o.set([86, 88, 86, 49, w & 255, w >> 8, h & 255, h >> 8, fps, 0, n & 255, (n >> 8) & 255, (n >> 16) & 255, n >>> 24]);
  let p = 14; parts.forEach(f => { o.set(f, p); p += f.length; });
  if (au.length) {
    o.set([86, 88, 65, 85], p); p += 4;
    au.forEach(a => { const L = a.data.length; o.set([a.tag.charCodeAt(0), L & 255, (L >> 8) & 255, (L >> 16) & 255, L >>> 24], p); p += 5; o.set(a.data, p); p += L; });
  }
  return o;
}
function preview(canvas, bits, w, h, scale = 4) {
  canvas.width = 128 * scale; canvas.height = 64 * scale;
  const x = canvas.getContext('2d');
  x.fillStyle = '#05070d'; x.fillRect(0, 0, canvas.width, canvas.height);
  const ox = Math.max(0, (128 - w) >> 1), oy = Math.max(0, (64 - h) >> 1);
  x.fillStyle = '#8ee6ff';
  for (let y = 0; y < Math.min(h, 64); y++) for (let X = 0; X < Math.min(w, 128); X++)
    if (bits[y * w + X]) x.fillRect((X + ox) * scale, (y + oy) * scale, scale - (scale > 2 ? 1 : 0), scale - (scale > 2 ? 1 : 0));
}
async function loadImage(file) {
  const url = URL.createObjectURL(file);
  const img = new Image(); img.src = url;
  try { await img.decode(); } catch { await new Promise((r, e) => { img.onload = r; img.onerror = () => e(new Error('Не вдалося відкрити зображення')); }); }
  return img;
}

// ── відео: кадри ──
function openVideo(file) {
  const v = document.createElement('video');
  v.muted = true; v.defaultMuted = true; v.playsInline = true; v.preload = 'auto';
  v.setAttribute('playsinline', ''); v.setAttribute('webkit-playsinline', ''); v.setAttribute('muted', '');
  v.src = URL.createObjectURL(file);
  return new Promise((res, rej) => {
    const t = setTimeout(() => rej(new Error('Браузер не відкриває це відео (спробуй mp4 H.264)')), 20000);
    v.onloadedmetadata = () => { clearTimeout(t); res(v); };
    v.onerror = () => { clearTimeout(t); rej(new Error('Браузер не може відкрити це відео')); };
    v.load();
  });
}
// Відео ділиться на кілька шматків, кожен грає у своєму <video>: браузер віддає не більше ~60 кадрів/с на елемент,
// тож шматки разом ідуть у стільки ж разів швидше, а кадри не губляться (раніше пропущені просто дублювались).
async function videoFrames(file, o, ov, onProg) {
  const first = await openVideo(file);
  const start = Math.min(ov.start || 0, Math.max(0, first.duration - 0.1)), dur = Math.min(first.duration - start, ov.maxSec), n = Math.max(1, Math.floor(dur * ov.fps));
  const canFast = ov.fast && 'requestVideoFrameCallback' in first, jobs = new Array(n); let w = 0, h = 0, done = 0, active = 0;
  const want = canFast ? Math.max(1, Math.min(4, Math.floor((navigator.hardwareConcurrency || 2) / 2), Math.floor(n / 40))) : 1, vids = [first];
  for (let i = 1; i < want; i++) { try { vids.push(await openVideo(file)); } catch { break; } }
  const seg = async (v, i0, i1) => {
    let at = i0, was = null; const missed = [];
    const push = (idx = at++) => {
      const g = toGray(v, v.videoWidth, v.videoHeight, o); w = g.w; h = g.h;
      // спокійні ділянки беремо з минулого кадру: шум камери не мерехтить крапками, а файл менший
      if (was && was.length === g.g.length) for (let i = 0; i < was.length; i++) { const d = g.g[i] - was[i]; if (d < 9 && d > -9) g.g[i] = was[i]; else if (d < 18 && d > -18) g.g[i] = was[i] + d * 0.5; }
      was = g.g.slice(); active++;
      if (jobs[idx]) done--;
      jobs[idx] = run({ t: 'dither', g: g.g, w: g.w, h: g.h, method: o.dither, th: o.th }, [g.g.buffer]).then(r => { active--; return r; });
      done++; onProg && onProg(Math.min(1, done / n) * 0.9);
    };
    const seek = t => new Promise(r => { let ok = false; const f = () => { if (ok) return; ok = true; v.removeEventListener('seeked', f); r(); }; v.addEventListener('seeked', f); v.currentTime = t; setTimeout(f, 3000); });
    if (canFast) {
      try {
        await seek(start + i0 / ov.fps); push();
        v.playbackRate = Math.min(8, Math.max(0.5, 40 / ov.fps));       // швидше — почали б губитись кадри
        await v.play();
        await new Promise((resolve, reject) => {
          let last = performance.now();
          const wd = setInterval(() => { if (performance.now() - last > 3000) { clearInterval(wd); reject(new Error('stall')); } }, 500);
          const cb = (now, m) => {
            last = performance.now(); const t = m.mediaTime + 0.002;
            while (at < i1 && start + at / ov.fps <= t) { if (t - start - at / ov.fps > 0.8 / ov.fps) missed.push(at); push(); }
            if (at >= i1 || v.ended) { clearInterval(wd); resolve(); } else v.requestVideoFrameCallback(cb);
          };
          v.requestVideoFrameCallback(cb);
        });
        v.pause();
      } catch { try { v.pause(); } catch { } }
    }
    was = null; for (const i of missed) { await seek(start + i / ov.fps); push(i); was = null; }      // браузер не встиг показати — дістаємо окремо
    while (at < i1) { await seek(start + at / ov.fps); push(); while (active > 24) await new Promise(r => setTimeout(r, 2)); }      // запасний шлях (iOS, старі браузери) або решта кадрів
  };
  await Promise.all(vids.map((v, k) => seg(v, Math.floor(n * k / vids.length), Math.floor(n * (k + 1) / vids.length))));
  const frames = await Promise.all(jobs);
  vids.forEach(v => { URL.revokeObjectURL(v.src); v.removeAttribute('src'); v.load(); });
  return { frames, w, h };
}

// ── аудіо ──
async function decodeMono(file, rate, start, maxSec) {
  const Ctx = window.AudioContext || window.webkitAudioContext, Off = window.OfflineAudioContext || window.webkitOfflineAudioContext;
  const buf = await file.arrayBuffer();
  const ctx = new Ctx();
  const src = await new Promise((res, rej) => { const p = ctx.decodeAudioData(buf, res, rej); p && p.then && p.then(res, rej); });
  try { ctx.close(); } catch { }
  const from = Math.min(start || 0, Math.max(0, src.duration - 0.05)), dur = Math.max(0.05, Math.min(src.duration - from, maxSec || 1e9));
  const off = new Off(1, Math.ceil(dur * rate), rate);
  const s = off.createBufferSource(); s.buffer = src; s.connect(off.destination); s.start(0, from, dur);
  const r = await new Promise((res, rej) => { const p = off.startRendering(); if (p && p.then) p.then(res, rej); else off.oncomplete = e => res(e.renderedBuffer); });
  return { d: r.getChannelData(0), seconds: dur };
}
function wavFrom(d, rate, bits, norm, gain) {
  let peak = 0; if (norm) for (let i = 0; i < d.length; i++) peak = Math.max(peak, Math.abs(d[i]));
  const k = (norm && peak > 0 ? 0.95 / peak : 1) * (gain || 1);
  const bps = bits / 8, n = d.length, o = new DataView(new ArrayBuffer(44 + n * bps));
  const str = (p, t) => [...t].forEach((c, i) => o.setUint8(p + i, c.charCodeAt(0)));
  str(0, 'RIFF'); o.setUint32(4, 36 + n * bps, true); str(8, 'WAVE'); str(12, 'fmt ');
  o.setUint32(16, 16, true); o.setUint16(20, 1, true); o.setUint16(22, 1, true); o.setUint32(24, rate, true);
  o.setUint32(28, rate * bps, true); o.setUint16(32, bps, true); o.setUint16(34, bits, true); str(36, 'data'); o.setUint32(40, n * bps, true);
  for (let i = 0; i < n; i++) {
    const v = Math.max(-1, Math.min(1, d[i] * k));
    if (bits === 8) o.setUint8(44 + i, Math.round(v * 127 + 128)); else o.setInt16(44 + i * 2, Math.round(v * 32767), true);
  }
  return new Uint8Array(o.buffer);
}
async function wav(file, rate = 16000, bits = 8, ov = {}) {
  const r = await decodeMono(file, rate, ov.start, ov.maxSec);
  return { data: wavFrom(r.d, rate, bits, ov.norm !== false, ov.gain), seconds: r.seconds };
}
// Тональна доріжка для буззера: [крок мс][u16 LE частоти…]
async function tones(file, ov) {
  const rate = 8000, r = await decodeMono(file, rate, ov.start, ov.maxSec);
  let peak = 0; for (let i = 0; i < r.d.length; i++) peak = Math.max(peak, Math.abs(r.d[i]));
  const d = r.d; if (peak > 0) for (let i = 0; i < d.length; i++) d[i] /= peak;
  const f = await run({ t: 'pitch', d, rate, step: ov.step, minF: 90, maxF: 1800, gate: ov.gate }, [d.buffer]);
  const out = new Uint8Array(1 + f.length * 2); out[0] = ov.step; out.set(new Uint8Array(f.buffer, f.byteOffset, f.length * 2), 1);
  return out;
}
return { toGray, dither, vxi, vxv, preview, loadImage, videoFrames, wav, tones };
})();

// ─── мінімальний ZIP (без стиснення) — щоб віддати кілька файлів одним ───
function makeZip(files) {
  const crcT = (() => { const t = []; for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; t[n] = c >>> 0; } return t; })();
  const crc = d => { let c = 0xFFFFFFFF; for (let i = 0; i < d.length; i++) c = crcT[(c ^ d[i]) & 255] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; };
  const enc = new TextEncoder(), chunks = [], cd = []; let off = 0;
  files.forEach(f => {
    const nm = enc.encode(f.name), c = crc(f.data), h = new DataView(new ArrayBuffer(30));
    h.setUint32(0, 0x04034b50, true); h.setUint16(4, 20, true); h.setUint32(14, c, true); h.setUint32(18, f.data.length, true); h.setUint32(22, f.data.length, true); h.setUint16(26, nm.length, true);
    chunks.push(new Uint8Array(h.buffer), nm, f.data);
    const e = new DataView(new ArrayBuffer(46));
    e.setUint32(0, 0x02014b50, true); e.setUint16(4, 20, true); e.setUint16(6, 20, true); e.setUint32(16, c, true); e.setUint32(20, f.data.length, true); e.setUint32(24, f.data.length, true); e.setUint16(28, nm.length, true); e.setUint32(42, off, true);
    cd.push(new Uint8Array(e.buffer), nm); off += 30 + nm.length + f.data.length;
  });
  const cdLen = cd.reduce((s, a) => s + a.length, 0), end = new DataView(new ArrayBuffer(22));
  end.setUint32(0, 0x06054b50, true); end.setUint16(8, files.length, true); end.setUint16(10, files.length, true); end.setUint32(12, cdLen, true); end.setUint32(16, off, true);
  return new Blob([...chunks, ...cd, new Uint8Array(end.buffer)], { type: 'application/zip' });
}

// ─── UI конвертера ────────────────────────────────────────────────────────────
function initConverter(root, sendToDevice, freeSpace) {
const $ = s => root.querySelector(s);
let file = null, kind = null, img = null, results = [], busy = false, playT = null;
const num = (id, d) => { const e = $(id); const v = e ? +e.value : d; return isFinite(v) ? v : d; };
const opts = () => ({
  w: num('#cvW', 128), h: num('#cvH', 64), fit: $('#cvFit').value === 'stretch' ? 'stretch' : 'fit', fill: $('#cvFit').value === 'fill',
  dither: $('#cvDither').value, brightness: num('#cvBr', 0), contrast: num('#cvCt', 0), gamma: num('#cvGm', 10) / 10,
  invert: $('#cvInv').checked, th: num('#cvTh', 128), rot: num('#cvRot', 0), auto: $('#cvAuto').checked, sharp: num('#cvSharp', 0)
});
const info = t => $('#cvInfo').textContent = t;
const size = n => n < 1024 ? n + ' Б' : n < 1048576 ? (n / 1024).toFixed(1) + ' КБ' : (n / 1048576).toFixed(2) + ' МБ';
const base = () => file.name.replace(/\.[^.]+$/, '').replace(/[^\wа-яіїєґА-ЯІЇЄҐ.-]+/g, '_').slice(0, 28) || 'file';
const prog = p => $('#cvBar').style.width = p * 100 + '%';
function show(sel, on) { root.querySelectorAll(sel).forEach(e => e.hidden = !on); }
function stopPlay() { if (playT) { clearInterval(playT); playT = null; } }
async function pick(f) {
  stopPlay(); file = f; results = [];
  kind = f.type.startsWith('image/') ? 'image' : f.type.startsWith('video/') ? 'video' : f.type.startsWith('audio/') ? 'audio' : 'text';
  $('#cvName').textContent = f.name + ' · ' + size(f.size);
  show('.cv-img', kind === 'image' || kind === 'video'); show('.cv-vid', kind === 'video'); show('.cv-aud', kind === 'audio' || kind === 'video');
  show('.cv-audonly', kind === 'audio'); show('.cv-still', kind === 'image');
  $('#cvOut').hidden = false; prog(0);
  try {
    if (kind === 'image') { img = await VX.loadImage(f); render(); }
    else if (kind === 'video') { info('Налаштуй і натисни «Конвертувати»'); }
    else if (kind === 'audio') { info('Аудіо стане WAV для AUX або тонами для буззера'); }
    else { results = [{ name: base() + '.txt', data: new Uint8Array(await f.arrayBuffer()), dir: '/docs' }]; info('Текст передається як є: ' + size(results[0].data.length)); }
  } catch (e) { info('Помилка: ' + e.message); }
  $('#cvGo').hidden = kind === 'image' || kind === 'text';
  updateButtons();
}
function render() {
  if (kind !== 'image' || !img) return;
  const g = VX.toGray(img, img.naturalWidth, img.naturalHeight, opts());
  const bits = VX.dither(g, $('#cvDither').value, num('#cvTh', 128));
  VX.preview($('#cvPrev'), bits, g.w, g.h);
  results = [{ name: base() + '.vxi', data: VX.vxi(bits, g.w, g.h), dir: '/images' }];
  info(`${g.w}×${g.h} → ${results[0].name}, ${size(results[0].data.length)}`);
  updateButtons();
}
async function convert() {
  if (busy) return; busy = true; $('#cvGo').disabled = true; stopPlay(); results = []; updateButtons();
  const t0 = performance.now();
  try {
    const mode = $('#cvAudMode') ? $('#cvAudMode').value : 'none';         // none | aux | buzzer | both
    const start = num('#cvStart', 0), maxSec = num('#cvMax', 20), step = num('#cvStep', 50);
    const rate = num('#cvRate', 16000), bits = num('#cvBits', 8), norm = $('#cvNorm').checked, gain = num('#cvGain', 100) / 100, gate = num('#cvGate', 4) / 100;
    if (kind === 'video') {
      const fps = num('#cvFps', 15), key = num('#cvKey', 30);
      // кадри і звук рахуються одночасно
      const audP = (async () => {
        if (mode === 'none') return [];
        const a = [];
        try {
          const ov = { start, maxSec };
          if (mode === 'aux' || mode === 'both') { const r = await VX.wav(file, rate, bits, { ...ov, norm, gain }); a.push({ tag: 'W', data: r.data }); }
          if (mode === 'buzzer' || mode === 'both') a.push({ tag: 'T', data: await VX.tones(file, { ...ov, step, gate }) });
        } catch (e) { info('Звук не вдалося прочитати: ' + e.message + ' — відео без звуку'); }
        return a;
      })();
      const r = await VX.videoFrames(file, opts(), { fps, start, maxSec, fast: $('#cvFast').checked }, p => { info(`Кадри: ${Math.round(p * 100)}%`); prog(p); });
      info('Пакую…'); prog(0.95);
      const audio = await audP;
      let i = 0; playT = setInterval(() => { VX.preview($('#cvPrev'), r.frames[i], r.w, r.h); i = (i + 1) % r.frames.length; }, 1000 / fps);
      const data = VX.vxv(r.frames, r.w, r.h, fps, key, audio);
      results = [{ name: base() + '.vxv', data, dir: '/video' }];
      info(`${r.frames.length} кадрів ${r.w}×${r.h} @ ${fps} к/с${audio.length ? ' + звук' : ''} → ${size(data.length)} за ${((performance.now() - t0) / 1000).toFixed(1)} с`);
    } else if (kind === 'audio') {
      info('Декодую…');
      const ov = { start, maxSec: num('#cvMax2', 600), norm, gain };
      if (mode === 'buzzer') {
        const t = await VX.tones(file, { ...ov, step, gate });
        const rtttl = toRtttl(t); results = [{ name: base() + '.rtttl', data: new TextEncoder().encode(rtttl), dir: '/music' }];
        info(`Мелодія для буззера: ${(t.length - 1) / 2} нот-кроків → ${size(results[0].data.length)}`);
      } else {
        const r = await VX.wav(file, rate, bits, ov);
        results = [{ name: base() + '.wav', data: r.data, dir: '/music' }];
        info(`${r.seconds.toFixed(1)} с → ${size(r.data.length)}`);
      }
    }
  } catch (e) { info('Помилка: ' + e.message); }
  busy = false; $('#cvGo').disabled = false; prog(0);
  updateButtons();
}
// тони → RTTTL (для окремого аудіо на буззер)
function toRtttl(t) {
  const step = t[0], f = new Uint16Array(t.buffer, t.byteOffset + 1, (t.length - 1) >> 1), N = ['c', 'c#', 'd', 'd#', 'e', 'f', 'f#', 'g', 'g#', 'a', 'a#', 'b'];
  const note = hz => { if (!hz) return 'p'; const m = Math.round(69 + 12 * Math.log2(hz / 440)), o = Math.floor(m / 12) - 1; return N[((m % 12) + 12) % 12] + Math.min(7, Math.max(4, o)); };
  const out = []; let i = 0; const unit = 250 / 4;      // d=16, b=240 → 16-та = 62.5 мс
  while (i < f.length && out.length < 3000) {
    let j = i; const n = note(f[i]); while (j < f.length && note(f[j]) === n) j++;
    const q = Math.max(1, Math.round((j - i) * step / unit));
    for (let k = 0; k < q && out.length < 3000; k++) out.push('16' + n);
    i = j;
  }
  return `song:d=16,o=5,b=240:${out.join(',')}`;
}
function updateButtons() {
  const has = results.length > 0;
  $('#cvDl').disabled = !has;
  if ($('#cvSend')) $('#cvSend').disabled = !has;
}
root.querySelectorAll('.cv-opt').forEach(e => e.addEventListener('input', () => { if (kind === 'image') render(); }));
$('#cvTh').addEventListener('input', () => $('#cvThV').textContent = $('#cvTh').value);
if ($('#cvPreset')) $('#cvPreset').addEventListener('change', e => { const [w, h] = e.target.value.split('x'); if (w) { $('#cvW').value = w; $('#cvH').value = h; if (kind === 'image') render(); } });
if ($('#cvAudMode')) $('#cvAudMode').addEventListener('change', () => { const m = $('#cvAudMode').value; show('.cv-wavopt', m === 'aux' || m === 'both' || (kind === 'audio' && m !== 'buzzer')); show('.cv-buzopt', m === 'buzzer' || m === 'both'); });
$('#cvFile').addEventListener('change', e => e.target.files[0] && pick(e.target.files[0]));
const dz = $('#cvDrop');
dz.addEventListener('click', () => $('#cvFile').click());
dz.addEventListener('dragover', e => { e.preventDefault(); dz.classList.add('over'); });
dz.addEventListener('dragleave', () => dz.classList.remove('over'));
dz.addEventListener('drop', e => { e.preventDefault(); dz.classList.remove('over'); e.dataTransfer.files[0] && pick(e.dataTransfer.files[0]); });
$('#cvGo').addEventListener('click', convert);
$('#cvDl').addEventListener('click', () => {
  const blob = results.length === 1 ? new Blob([results[0].data]) : makeZip(results), nm = results.length === 1 ? results[0].name : base() + '.zip';
  const a = document.createElement('a'); a.href = URL.createObjectURL(blob); a.download = nm; document.body.append(a); a.click();
  setTimeout(() => { a.remove(); URL.revokeObjectURL(a.href); }, 4000);
});
if (sendToDevice && $('#cvSend')) $('#cvSend').addEventListener('click', async () => {
  $('#cvSend').disabled = true;
  try {
    const need = results.reduce((s, r) => s + r.data.length, 0);
    if (freeSpace) { const free = await freeSpace(); if (free && need + 32768 > free) throw new Error(`не вистачає місця: треба ${size(need)}, вільно ${size(free)}`); }
    for (const r of results) { prog(0); await sendToDevice(new File([r.data], r.name), r.dir, p => prog(p)); }
    info('Надіслано в ' + results.map(r => r.dir + '/' + r.name).join(', '));
  } catch (e) { info('Не вдалося надіслати: ' + e.message); }
  prog(0); $('#cvSend').disabled = false;
});
}
