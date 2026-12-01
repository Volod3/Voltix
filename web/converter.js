// Voltix — конвертер файлів (спільний для веб-меню і tools/converter.html)
// Зображення → .vxi, відео → .vxv, аудіо → .wav (16 кГц, 8 біт), текст → .txt.
// Формати: docs/FORMATS.md
const VX = (() => {
  const BAYER = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5];

  // Малює джерело (img/video/canvas) у сірий масив w×h з корекціями
  function toGray(src, sw, sh, o) {
    let w = o.w, h = o.h;
    if (o.fit === 'fit') { const s = Math.min(o.w / sw, o.h / sh); w = Math.max(1, Math.round(sw * s)); h = Math.max(1, Math.round(sh * s)); }
    const c = document.createElement('canvas'); c.width = w; c.height = h;
    const x = c.getContext('2d', { willReadFrequently: true });
    x.imageSmoothingQuality = 'high';
    x.fillStyle = o.bg || '#000'; x.fillRect(0, 0, w, h);
    if (o.fit === 'fill') {
      const s = Math.max(w / sw, h / sh), dw = sw * s, dh = sh * s;
      x.drawImage(src, (w - dw) / 2, (h - dh) / 2, dw, dh);
    } else x.drawImage(src, 0, 0, w, h);
    const d = x.getImageData(0, 0, w, h).data, g = new Float32Array(w * h);
    const b = o.brightness || 0, ct = (o.contrast || 0) / 100 + 1, gm = o.gamma || 1;
    for (let i = 0; i < w * h; i++) {
      let v = (d[i * 4] * 0.299 + d[i * 4 + 1] * 0.587 + d[i * 4 + 2] * 0.114) / 255;
      v = Math.pow(Math.max(0, v), 1 / gm);
      v = (v - 0.5) * ct + 0.5 + b / 100;
      v = Math.min(1, Math.max(0, v)) * 255;
      g[i] = o.invert ? 255 - v : v;
    }
    return { g, w, h };
  }

  // Дизеринг → біти (1 = світиться)
  function dither({ g, w, h }, method, th = 128) {
    const out = new Uint8Array(w * h);
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
      const i = y * w + x, o = g[i];
      if (method === 'bayer') { out[i] = o > (BAYER[(y & 3) * 4 + (x & 3)] + 0.5) * 16 ? 1 : 0; continue; }
      if (method === 'threshold') { out[i] = o >= th ? 1 : 0; continue; }
      const n = o >= th ? 255 : 0, e = o - n; out[i] = n ? 1 : 0;
      const add = (dx, dy, k) => { const X = x + dx, Y = y + dy; if (X >= 0 && X < w && Y < h) g[Y * w + X] += e * k; };
      if (method === 'atkinson') { add(1, 0, .125); add(2, 0, .125); add(-1, 1, .125); add(0, 1, .125); add(1, 1, .125); add(0, 2, .125); }
      else { add(1, 0, 7 / 16); add(-1, 1, 3 / 16); add(0, 1, 5 / 16); add(1, 1, 1 / 16); }
    }
    return out;
  }

  function packRows(bits, w, h) {
    const rb = (w + 7) >> 3, d = new Uint8Array(rb * h);
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (bits[y * w + x]) d[y * rb + (x >> 3)] |= 1 << (x & 7);
    return d;
  }

  function vxi(bits, w, h) {
    const p = packRows(bits, w, h), o = new Uint8Array(8 + p.length);
    o.set([86, 88, 73, 49, w & 255, w >> 8, h & 255, h >> 8]); o.set(p, 8); return o;
  }

  // Кадри → .vxv: 0 — повний, 1 — XOR+RLE, 2 — без змін; повний кожні 30 кадрів
  function vxv(frames, w, h, fps) {
    const parts = []; let prev = null, total = 14;
    frames.forEach((bits, i) => {
      const cur = packRows(bits, w, h);
      let t = 0, d = cur;
      if (prev && i % 30) {
        const x = cur.map((v, k) => v ^ prev[k]);
        if (!x.some(v => v)) { t = 2; d = new Uint8Array(0); }
        else {
          const r = []; for (let k = 0; k < x.length;) { let n = 1; while (k + n < x.length && x[k + n] === x[k] && n < 255) n++; r.push(n, x[k]); k += n; }
          if (r.length < cur.length) { t = 1; d = Uint8Array.from(r); }
        }
      }
      const f = new Uint8Array(3 + d.length); f[0] = t; f[1] = d.length & 255; f[2] = d.length >> 8; f.set(d, 3);
      parts.push(f); total += f.length; prev = cur;
    });
    const o = new Uint8Array(total), n = frames.length;
    o.set([86, 88, 86, 49, w & 255, w >> 8, h & 255, h >> 8, fps, 0, n & 255, (n >> 8) & 255, (n >> 16) & 255, n >>> 24]);
    let p = 14; parts.forEach(f => { o.set(f, p); p += f.length; }); return o;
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
    const img = new Image(); img.src = url; await img.decode(); return img;
  }

  // Відео: крокуємо по кадрах через seek (працює з mp4/webm, які вміє браузер)
  async function videoFrames(file, o, fps, maxSec, onProg) {
    const v = document.createElement('video');
    v.src = URL.createObjectURL(file); v.muted = true; v.playsInline = true;
    await new Promise((r, e) => { v.onloadeddata = r; v.onerror = () => e(new Error('Браузер не може відкрити це відео')); });
    const dur = Math.min(v.duration, maxSec), n = Math.max(1, Math.floor(dur * fps)), out = [];
    let w = 0, h = 0;
    for (let i = 0; i < n; i++) {
      v.currentTime = i / fps;
      await new Promise(r => v.onseeked = r);
      const g = toGray(v, v.videoWidth, v.videoHeight, o); w = g.w; h = g.h;
      out.push(dither(g, o.dither, o.th));
      onProg && onProg((i + 1) / n);
    }
    return { frames: out, w, h };
  }

  // Аудіо → WAV 8 біт моно (за замовчуванням 16 кГц) — для AUX-виходу
  async function wav(file, rate = 16000, bits = 8) {
    const buf = await file.arrayBuffer();
    const ctx = new (window.AudioContext || window.webkitAudioContext)();
    const src = await ctx.decodeAudioData(buf);
    const off = new OfflineAudioContext(1, Math.ceil(src.duration * rate), rate);
    const s = off.createBufferSource(); s.buffer = src; s.connect(off.destination); s.start();
    const r = await off.startRendering(), d = r.getChannelData(0);
    let peak = 0; for (const v of d) peak = Math.max(peak, Math.abs(v));
    const k = peak > 0 ? 0.95 / peak : 1;            // нормалізація гучності
    const bps = bits / 8, n = d.length, o = new DataView(new ArrayBuffer(44 + n * bps));
    const str = (p, t) => [...t].forEach((c, i) => o.setUint8(p + i, c.charCodeAt(0)));
    str(0, 'RIFF'); o.setUint32(4, 36 + n * bps, true); str(8, 'WAVE'); str(12, 'fmt ');
    o.setUint32(16, 16, true); o.setUint16(20, 1, true); o.setUint16(22, 1, true); o.setUint32(24, rate, true);
    o.setUint32(28, rate * bps, true); o.setUint16(32, bps, true); o.setUint16(34, bits, true); str(36, 'data'); o.setUint32(40, n * bps, true);
    for (let i = 0; i < n; i++) {
      const v = Math.max(-1, Math.min(1, d[i] * k));
      if (bits === 8) o.setUint8(44 + i, Math.round(v * 127 + 128)); else o.setInt16(44 + i * 2, Math.round(v * 32767), true);
    }
    return { data: new Uint8Array(o.buffer), seconds: src.duration };
  }

  return { toGray, dither, vxi, vxv, preview, loadImage, videoFrames, wav };
})();

// ─── UI конвертера (однаковий у веб-меню і в окремому файлі) ──────────────────
function initConverter(root, sendToDevice) {
  const $ = s => root.querySelector(s);
  let file = null, kind = null, img = null, result = null, resultName = '', busy = false;
  const opts = () => ({
    w: +$('#cvW').value, h: +$('#cvH').value, fit: $('#cvFit').value, dither: $('#cvDither').value,
    brightness: +$('#cvBr').value, contrast: +$('#cvCt').value, gamma: +$('#cvGm').value / 10, invert: $('#cvInv').checked, th: +$('#cvTh').value
  });
  const info = t => $('#cvInfo').textContent = t;
  const size = n => n < 1024 ? n + ' Б' : n < 1048576 ? (n / 1024).toFixed(1) + ' КБ' : (n / 1048576).toFixed(2) + ' МБ';
  const base = () => file.name.replace(/\.[^.]+$/, '').replace(/[^\wа-яіїєґА-ЯІЇЄҐ.-]+/g, '_').slice(0, 28);

  function show(sel, on) { root.querySelectorAll(sel).forEach(e => e.hidden = !on); }

  async function pick(f) {
    file = f; result = null;
    kind = f.type.startsWith('image/') ? 'image' : f.type.startsWith('video/') ? 'video' : f.type.startsWith('audio/') ? 'audio' : 'text';
    $('#cvName').textContent = f.name + ' · ' + size(f.size);
    show('.cv-img', kind === 'image' || kind === 'video'); show('.cv-vid', kind === 'video'); show('.cv-aud', kind === 'audio');
    $('#cvOut').hidden = false;
    if (kind === 'image') { img = await VX.loadImage(f); render(); }
    else if (kind === 'video') { info('Налаштуй і натисни «Конвертувати»'); $('#cvGo').hidden = false; }
    else if (kind === 'audio') { info('Аудіо стане WAV 16 кГц моно — грає на AUX'); $('#cvGo').hidden = false; }
    else { result = new Uint8Array(await f.arrayBuffer()); resultName = base() + '.txt'; info('Текст передається як є: ' + size(result.length)); }
    $('#cvGo').hidden = kind === 'image' || kind === 'text';
    updateButtons();
  }

  function render() {
    if (kind !== 'image' || !img) return;
    const g = VX.toGray(img, img.naturalWidth, img.naturalHeight, opts());
    const bits = VX.dither(g, $('#cvDither').value, +$('#cvTh').value);
    VX.preview($('#cvPrev'), bits, g.w, g.h);
    result = VX.vxi(bits, g.w, g.h); resultName = base() + '.vxi';
    info(`${g.w}×${g.h} → ${resultName}, ${size(result.length)}`);
    updateButtons();
  }

  async function convert() {
    if (busy) return; busy = true; $('#cvGo').disabled = true;
    try {
      if (kind === 'video') {
        const o = opts(), fps = +$('#cvFps').value, max = +$('#cvMax').value;
        const r = await VX.videoFrames(file, o, fps, max, p => { info(`Кадри: ${Math.round(p * 100)}%`); $('#cvBar').style.width = p * 100 + '%'; });
        // попередній перегляд — програємо результат
        let i = 0; clearInterval(window._cvPlay);
        window._cvPlay = setInterval(() => { VX.preview($('#cvPrev'), r.frames[i], r.w, r.h); i = (i + 1) % r.frames.length; }, 1000 / fps);
        result = VX.vxv(r.frames, r.w, r.h, fps); resultName = base() + '.vxv';
        info(`${r.frames.length} кадрів, ${r.w}×${r.h} @ ${fps} к/с → ${size(result.length)}`);
      } else if (kind === 'audio') {
        info('Декодую...');
        const r = await VX.wav(file, +$('#cvRate').value, 8);
        result = r.data; resultName = base() + '.wav';
        info(`${r.seconds.toFixed(1)} с → ${size(result.length)}`);
      }
    } catch (e) { info('Помилка: ' + e.message); }
    busy = false; $('#cvGo').disabled = false; $('#cvBar').style.width = '0';
    updateButtons();
  }

  function updateButtons() {
    $('#cvDl').disabled = !result;
    if ($('#cvSend')) $('#cvSend').disabled = !result;
  }

  root.querySelectorAll('.cv-opt').forEach(e => e.addEventListener('input', () => { if (kind === 'image') render(); }));
  $('#cvTh').addEventListener('input', () => $('#cvThV').textContent = $('#cvTh').value);
  $('#cvFile').addEventListener('change', e => e.target.files[0] && pick(e.target.files[0]));
  const dz = $('#cvDrop');
  dz.addEventListener('click', () => $('#cvFile').click());
  dz.addEventListener('dragover', e => { e.preventDefault(); dz.classList.add('over'); });
  dz.addEventListener('dragleave', () => dz.classList.remove('over'));
  dz.addEventListener('drop', e => { e.preventDefault(); dz.classList.remove('over'); e.dataTransfer.files[0] && pick(e.dataTransfer.files[0]); });
  $('#cvGo').addEventListener('click', convert);
  $('#cvDl').addEventListener('click', () => {
    const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([result])); a.download = resultName; a.click();
  });
  if (sendToDevice && $('#cvSend')) $('#cvSend').addEventListener('click', async () => {
    const dir = { vxi: '/images', vxv: '/video', wav: '/music', txt: '/docs' }[resultName.split('.').pop()] || '/';
    $('#cvSend').disabled = true;
    try { await sendToDevice(new File([result], resultName), dir); info('Надіслано в ' + dir + '/' + resultName); }
    catch (e) { info('Не вдалося надіслати: ' + e.message); }
    $('#cvSend').disabled = false;
  });
}
