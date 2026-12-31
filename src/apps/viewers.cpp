// Voltix — переглядачі файлів: зображення, відео, текст, музика
// ──────────────────────────────────────────────────────────────────────────────
// Ultra також відкриває .png, .jpg, анімовані .gif (A — пауза, ↑/↓ — інверсія), .mid, .html, а невідоме показує байтами.
// Зображення: .vxi (свій формат, 1 біт), .bmp (1/4/8/24/32 біт, без стиснення —
//             зменшується і дизериться прямо на пристрої), .pbm (P4).
//             ←/→ — попереднє/наступне в теці, A — інверсія, ↑/↓ — прокрутка великих.
// Відео:      .vxv — A пауза, ←/→ перемотка 5 с, B вихід. Звук: поруч «те саме ім'я».wav (AUX)
//             або .vxa (доріжка для буззера); пауза і перемотка синхронізують звук.
// Текст:      .txt .md .log .csv .json — ↑/↓ рядок, ←/→ сторінка, A — розмір шрифту.
// Музика:     .wav (AUX) і .rtttl/.rtx (буззер або AUX). A — пауза/повтор.
// Формати описані в docs/FORMATS.md, конвертер — у веб-меню і tools/converter.html.
#include "../voltix.h"
#include "../system/board.h"
#include "../system/media.h"
#include <memory>

enum VKind : uint8_t { V_NONE, V_IMAGE, V_VIDEO, V_TEXT, V_MUSIC, V_HEX };
static VKind kind = V_NONE;
static char path[FS_PATH];
static char title[FS_NAME];

static const char* baseName(const char* p) { const char* s = strrchr(p, '/'); return s ? s + 1 : p; }
static bool hasExt(const char* p, const char* ext) {
  size_t a = strlen(p), b = strlen(ext);
  return a > b && !strcasecmp(p + a - b, ext);
}

// ═══════════════════════════ Зображення ══════════════════════════════════════
static uint8_t* img = nullptr;          // 1 біт, рядки XBM (молодший біт — лівіший піксель)
static int imgW = 0, imgH = 0;
static float panY = 0, panX = 0;
static bool imgInv = false;
static char imgErr[32]; static bool imgGif = false, gifPaused = false; static uint32_t imgT = 0;

static void freeImg() {
#if HAS_PSRAM
  if (imgGif) gifClose(); imgGif = false;
#endif
  free(img); img = nullptr; imgW = imgH = 0; }

static bool loadVxi(File& f) {
  uint8_t h[8];
  if (f.read(h, 8) != 8 || memcmp(h, "VXI1", 4)) return false;
  imgW = h[4] | (h[5] << 8); imgH = h[6] | (h[7] << 8);
  if (!imgW || !imgH || imgW > 512 || imgH > 512) return false;
  size_t n = (size_t)((imgW + 7) / 8) * imgH;
  img = (uint8_t*)malloc(n);
  return img && f.read(img, n) == n;
}

static bool loadPbm(File& f) {
  // P4: "P4\n<w> <h>\n" + рядки, старший біт — лівіший піксель
  String m = f.readStringUntil('\n'); m.trim();
  if (m != "P4") return false;
  String l;
  do { l = f.readStringUntil('\n'); l.trim(); } while (l.length() && l[0] == '#');
  int sp = l.indexOf(' ');
  imgW = l.substring(0, sp).toInt(); imgH = l.substring(sp + 1).toInt();
  if (imgW <= 0 || imgH <= 0 || imgW > 512 || imgH > 512) return false;
  size_t rb = (imgW + 7) / 8, n = rb * imgH;
  img = (uint8_t*)malloc(n);
  if (!img || f.read(img, n) != n) return false;
  for (size_t i = 0; i < n; i++) {        // MSB-first → XBM (LSB-first), «1» = чорне → світиться 0
    uint8_t v = img[i], r = 0;
    for (int b = 0; b < 8; b++) if (v & (0x80 >> b)) r |= 1 << b;
    img[i] = ~r;
  }
  return true;
}

// BMP: читаємо рядок за рядком, масштабуємо у 128×64 (зберігаючи пропорції) і
// дизеримо Флойдом–Стейнбергом — фото виглядають як гравюра, а не плями.
static bool loadBmp(File& f) {
  uint8_t h[54];
  if (f.read(h, 54) != 54 || h[0] != 'B' || h[1] != 'M') return false;
  auto u32 = [&](int o) { return (uint32_t)h[o] | (h[o + 1] << 8) | (h[o + 2] << 16) | ((uint32_t)h[o + 3] << 24); };
  uint32_t dataOff = u32(10), hdrSize = u32(14);
  int32_t w = (int32_t)u32(18), hgt = (int32_t)u32(22);
  int bpp = h[28] | (h[29] << 8);
  uint32_t comp = u32(30);
  if (comp != 0 || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32) || w <= 0 || w > 4096) { strlcpy(imgErr, "Unsupported BMP", sizeof imgErr); return false; }
  bool topDown = hgt < 0; int H = topDown ? -hgt : hgt;
  // палітра для 1/4/8 біт
  uint8_t pal[256];
  if (bpp <= 8) {
    int nc = u32(46) ? u32(46) : (1 << bpp);
    f.seek(14 + hdrSize);
    for (int i = 0; i < nc && i < 256; i++) { uint8_t c[4]; f.read(c, 4); pal[i] = (c[2] * 77 + c[1] * 150 + c[0] * 29) >> 8; }
  }
  // розмір у межах екрана
  float sc = min(128.0f / w, 64.0f / H); if (sc > 1) sc = (w <= 64 && H <= 32) ? 2 : 1;
  imgW = max(1, (int)(w * sc)); imgH = max(1, (int)(H * sc));
  uint32_t rowBytes = ((w * bpp + 31) / 32) * 4;
  uint8_t* row = (uint8_t*)malloc(rowBytes);
  int16_t* gray = (int16_t*)malloc(sizeof(int16_t) * imgW * imgH);
  if (!row || !gray) { free(row); free(gray); strlcpy(imgErr, "Not enough memory", sizeof imgErr); return false; }
  for (int y = 0; y < imgH; y++) {
    int sy = min(H - 1, (int)(y / sc));
    int fileRow = topDown ? sy : H - 1 - sy;
    f.seek(dataOff + (uint32_t)fileRow * rowBytes);
    f.read(row, rowBytes);
    for (int x = 0; x < imgW; x++) {
      int sx = min(w - 1, (int)(x / sc));
      int g;
      switch (bpp) {
        case 1: g = pal[(row[sx >> 3] >> (7 - (sx & 7))) & 1]; break;
        case 4: g = pal[(row[sx >> 1] >> ((sx & 1) ? 0 : 4)) & 15]; break;
        case 8: g = pal[row[sx]]; break;
        case 24: { uint8_t* p = row + sx * 3; g = (p[2] * 77 + p[1] * 150 + p[0] * 29) >> 8; break; }
        default: { uint8_t* p = row + sx * 4; g = (p[2] * 77 + p[1] * 150 + p[0] * 29) >> 8; break; }
      }
      gray[y * imgW + x] = g;
    }
    if ((y & 7) == 0) esp_task_wdt_reset();
  }
  free(row);
  size_t rb = (imgW + 7) / 8;
  img = (uint8_t*)calloc(rb * imgH, 1);
  if (!img) { free(gray); return false; }
  for (int y = 0; y < imgH; y++)
    for (int x = 0; x < imgW; x++) {
      int16_t o = gray[y * imgW + x];
      int16_t n = o > 127 ? 255 : 0;
      int16_t e = o - n;
      if (n) img[y * rb + x / 8] |= 1 << (x & 7);
      if (x + 1 < imgW) gray[y * imgW + x + 1] += e * 7 / 16;
      if (y + 1 < imgH) {
        if (x > 0) gray[(y + 1) * imgW + x - 1] += e * 3 / 16;
        gray[(y + 1) * imgW + x] += e * 5 / 16;
        if (x + 1 < imgW) gray[(y + 1) * imgW + x + 1] += e / 16;
      }
    }
  free(gray);
  return true;
}

static bool openImage(const char* p) {
  freeImg(); imgErr[0] = 0; panX = panY = 0;
  imgT = uiStamp();
#if HAS_PSRAM
  if (hasExt(p, ".gif")) { gifPaused = false; return imgGif = gifOpen(p, imgErr, sizeof imgErr); }
  if (hasExt(p, ".png") || hasExt(p, ".jpg") || hasExt(p, ".jpeg")) {
    if (fsSize(p) > 8000) { u8g2.clearBuffer(); uiCenterFit(64, 28, "Opening...", 120); u8g2.drawFrame(34, 36, 60, 4); u8g2.drawBox(34, 36, 24, 4); u8g2.sendBuffer(); }
    MediaPic m; if (!mediaLoadImage(p, m, imgErr, sizeof imgErr)) return false; img = m.bits; imgW = m.w; imgH = m.h; return true;
  }
#endif
  File f = LittleFS.open(p, "r");
  if (!f) { strlcpy(imgErr, "Can't open", sizeof imgErr); return false; }
  bool ok = hasExt(p, ".vxi") ? loadVxi(f) : hasExt(p, ".pbm") ? loadPbm(f) : loadBmp(f);
  f.close();
  if (!ok) { freeImg(); if (!imgErr[0]) strlcpy(imgErr, "Bad image file", sizeof imgErr); }
  return ok;
}

static bool isImage(const char* p) {
#if HAS_PSRAM
  if (hasExt(p, ".gif") || hasExt(p, ".png") || hasExt(p, ".jpg") || hasExt(p, ".jpeg")) return true;
#endif
  return hasExt(p, ".vxi") || hasExt(p, ".bmp") || hasExt(p, ".pbm");
}
bool viewerIsImage(const char* p) { return isImage(p); }

// сусіднє зображення в тій самій теці (dir: +1/-1)
static bool neighbourImage(int dir) {
  char d[96]; strlcpy(d, path, sizeof d);
  char* sl = strrchr(d, '/'); if (!sl) return false;
  *sl = 0; const char* me = sl + 1;
  File root = LittleFS.open(d[0] ? d : "/");
  if (!root) return false;
  char best[64] = ""; char wrap[64] = "";
  for (File f = root.openNextFile(); f; f = root.openNextFile()) {
    const char* n = baseName(f.name());
    if (f.isDirectory() || !isImage(n)) continue;
    int c = strcasecmp(n, me);
    if (dir > 0) {
      if (c > 0 && (!best[0] || strcasecmp(n, best) < 0)) strlcpy(best, n, sizeof best);
      if (!wrap[0] || strcasecmp(n, wrap) < 0) strlcpy(wrap, n, sizeof wrap);
    } else {
      if (c < 0 && (!best[0] || strcasecmp(n, best) > 0)) strlcpy(best, n, sizeof best);
      if (!wrap[0] || strcasecmp(n, wrap) > 0) strlcpy(wrap, n, sizeof wrap);
    }
  }
  const char* pick = best[0] ? best : wrap;
  if (!pick[0] || !strcmp(pick, me)) return false;
  snprintf(path, sizeof path, "%s/%s", d, pick);
  strlcpy(title, pick, sizeof title);
  return openImage(path);
}

static void runImage() {
  if (imgGif) { if (keyPressed(BTN_A)) { gifPaused = !gifPaused; imgT = uiStamp(); audioEvent(SND_KEY); } if (keyPressed(BTN_UP) || keyPressed(BTN_DOWN)) { imgInv = !imgInv; audioEvent(SND_KEY); } }
  else if (keyPressed(BTN_A)) { imgInv = !imgInv; audioEvent(SND_KEY); }
  if (keyPressed(BTN_RIGHT) && imgW <= 128) { if (neighbourImage(1)) { u8g2.startTransition(1); audioEvent(SND_NAV); } }
  if (keyPressed(BTN_LEFT) && imgW <= 128) { if (neighbourImage(-1)) { u8g2.startTransition(-1); audioEvent(SND_NAV); } }
  if (imgW > 128) { if (keyDown(BTN_RIGHT)) panX += 90 * uiDt(); if (keyDown(BTN_LEFT)) panX -= 90 * uiDt(); }
  if (keyDown(BTN_DOWN)) panY += 60 * uiDt();
  if (keyDown(BTN_UP)) panY -= 60 * uiDt();
  panX = constrain(panX, 0.0f, (float)max(0, imgW - 128));
  panY = constrain(panY, 0.0f, (float)max(0, imgH - 64));
  const uint8_t* bits = img; bool wait = false;
#if HAS_PSRAM
  if (imgGif) { bits = gifFrame(imgW, imgH, gifPaused); wait = !bits; }
#endif
  u8g2.clearBuffer();
  if (wait) { uiCenterFit(64, 34, "Opening...", 120); }
  else if (!bits) {
    u8g2.setFont(u8g2_font_6x10_tf); uiCenterStr(30, imgErr);
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(44, "B: back");
  } else {
    int ox = imgW < 128 ? (128 - imgW) / 2 : -(int)panX;
    int oy = imgH < 64 ? (64 - imgH) / 2 : -(int)panY;
    if (imgInv) { u8g2.drawBox(0, 0, 128, 64); u8g2.setDrawColor(0); }
    u8g2.setBitmapMode(1);
    // рядки за межами екрана не малюємо (U8g2 не любить від'ємних координат)
    int rb = (imgW + 7) / 8;
    for (int y = max(0, -oy); y < imgH && y + oy < 64; y++) {
      if (ox >= 0) u8g2.drawXBM(ox, y + oy, imgW, 1, bits + y * rb);
      else {
        // прокрутка кроками по 8 px: починаємо рядок з цілого байта, x завжди ≥ 0
        int sb = (-ox) / 8;
        u8g2.drawXBM(0, y + oy, min(imgW - sb * 8, 128), 1, bits + y * rb + sb);
      }
    }
    u8g2.setDrawColor(1);
    uint32_t el = millis() - imgT;                         // назва на мить після відкриття: виїжджає знизу і ховається; на паузі GIF лишається
    if (imgT && (el < 1700 || (imgGif && gifPaused))) {
      float k = min(1.0f, el / 180.0f); if (!(imgGif && gifPaused)) k = min(k, (1700 - el) / 220.0f); int y = 64 - (int)(10 * k + 0.5f);
      u8g2.setDrawColor(0); u8g2.drawBox(0, y, 128, 10); u8g2.setDrawColor(1); u8g2.drawHLine(0, y, 128); u8g2.setFont(u8g2_font_4x6_t_cyrillic); uiTextFit(2, y + 8, title, 96);
      if (imgGif) { if (gifPaused) { u8g2.drawBox(120, y + 3, 2, 5); u8g2.drawBox(124, y + 3, 2, 5); } else { u8g2.drawStr(114, y + 8, "GIF"); } }
    }
  }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Відео ═══════════════════════════════════════════
static File vf;
static int vW, vH, vFps; static uint32_t vFrames, vCur;
static uint32_t* vIndex = nullptr;      // зсув кожного кадру у файлі
static uint8_t* vBuf = nullptr;
static uint32_t vNextT; static bool vPaused; static uint32_t vOsdT;
static bool vSound;                     // WAV (AUX) грає
static uint16_t* vTone = nullptr; static uint32_t vToneN = 0; static uint8_t vToneStep = 50;   // доріжка для буззера (.vxa)
static char vWavPath[100]; static uint32_t vWavOff = 0; static bool vWavOk = false;      // vWavOk — WAV є куди грати: AUX або слухач у браузері
static uint32_t vToneLast = 0xFFFFFFFF;

// Звук відео: AUX → «відео.wav», буззер → «відео.vxa» (послідовність частот, крок vToneStep мс)
static void videoSoundStart(uint32_t fromFrame);
static void videoSoundSync(bool pausedNow) {
  if (pausedNow) { if (vSound) { audioWavStop(); vSound = false; } audioHold(0); vToneLast = 0xFFFFFFFF; return; }
  if (audioWavOk() != vWavOk) { vWavOk = !vWavOk; vToneLast = 0xFFFFFFFF; if (vWavPath[0]) { audioHold(0); if (vWavOk) videoSoundStart(vCur); else { audioWavStop(); vSound = false; } } }      // навушники приєднались або пішли посеред відео
  if (vTone && !vSound) {
    uint32_t i = (uint64_t)vCur * 1000 / vFps / vToneStep;
    if (i != vToneLast) { vToneLast = i; audioHold(i < vToneN ? vTone[i] : 0); }
  }
}
static void videoSoundStart(uint32_t fromFrame) {
  uint32_t ms = (uint64_t)fromFrame * 1000 / vFps; if (!vWavOk) return;
  if (vWavPath[0]) { audioWavStop(); vSound = audioPlayWavAt(vWavPath, ms, vWavOff); }
}

static void closeVideo() {
  if (vf) vf.close();
  free(vIndex); vIndex = nullptr; free(vBuf); vBuf = nullptr;
  if (vSound) audioWavStop();
  vSound = false; audioHold(0);
  free(vTone); vTone = nullptr; vToneN = 0; vWavPath[0] = 0; vWavOff = 0;
}

static bool openVideo(const char* p) {
  closeVideo();
  vf = LittleFS.open(p, "r");
  if (!vf) return false;
  uint8_t h[14];
  if (vf.read(h, 14) != 14 || memcmp(h, "VXV1", 4)) { vf.close(); return false; }
  vW = h[4] | (h[5] << 8); vH = h[6] | (h[7] << 8); vFps = max(1, (int)h[8]);
  vFrames = h[10] | (h[11] << 8) | (h[12] << 16) | ((uint32_t)h[13] << 24);
  if (vW > 128 || vH > 64 || !vFrames) { vf.close(); return false; }
  size_t fb = ((vW + 7) / 8) * vH;
  vBuf = (uint8_t*)calloc(fb, 1);
  vIndex = (uint32_t*)malloc(4 * vFrames);
  if (!vBuf || !vIndex) { closeVideo(); return false; }
  uint32_t pos = 14;                    // індекс кадрів: тип(1) довжина(2) дані
  for (uint32_t i = 0; i < vFrames; i++) {
    vIndex[i] = pos;
    vf.seek(pos + 1);
    uint8_t l[2]; if (vf.read(l, 2) != 2) { vFrames = i; break; }
    pos += 3 + (l[0] | (l[1] << 8));
    if ((i & 63) == 0) esp_task_wdt_reset();
  }
  vCur = 0; vNextT = millis(); vPaused = false; vOsdT = millis();
  // звук: «відео.wav» поруч
  vSound = false; vTone = nullptr; vToneN = 0; vWavPath[0] = 0; vWavOff = 0; vToneLast = 0xFFFFFFFF;
  // Звук усередині самого .vxv: після кадрів іде блок "VXAU", далі шматки [тег u8][довжина u32][дані]:
  //   'W' — повний WAV-файл (AUX), 'T' — тони для буззера: [крок мс u8][u16 частоти…]
  uint32_t wavAt = 0, toneAt = 0, toneLen = 0;
  vf.seek(pos);
  uint8_t tr[4];
  if (vf.read(tr, 4) == 4 && !memcmp(tr, "VXAU", 4)) {
    uint8_t ch[5];
    while (vf.read(ch, 5) == 5) {
      uint32_t len = ch[1] | (ch[2] << 8) | (ch[3] << 16) | ((uint32_t)ch[4] << 24), at = vf.position();
      if (ch[0] == 'W') wavAt = at; else if (ch[0] == 'T') { toneAt = at; toneLen = len; }
      if (!vf.seek(at + len)) break;
    }
  }
  bool buz = audioOutput() != AUDIO_OUT_AUX; vWavOk = audioWavOk();
  char w[100]; strlcpy(w, p, sizeof w);
  {
    if (wavAt) { strlcpy(vWavPath, p, sizeof vWavPath); vWavOff = wavAt; videoSoundStart(0); }
    else { strcpy(w + strlen(w) - 4, ".wav"); if (LittleFS.exists(w)) { strlcpy(vWavPath, w, sizeof vWavPath); videoSoundStart(0); } }
  }
  if (buz) {                                                       // тональна доріжка для буззера
    if (toneAt && toneLen > 3) {
      uint32_t n = (toneLen - 1) / 2;
      if (n < 60000) {
        vTone = (uint16_t*)malloc(n * 2);
        if (vTone) { vf.seek(toneAt); uint8_t st = vf.read(); vToneStep = st ? st : 50; vToneN = vf.read((uint8_t*)vTone, n * 2) / 2; }
      }
    } else {                                                       // старий варіант: «відео.vxa» поруч
      strcpy(w + strlen(w) - 4, ".vxa");
      File af = LittleFS.open(w, "r"); uint8_t ah[8];
      if (af && af.read(ah, 8) == 8 && !memcmp(ah, "VXA1", 4) && ah[4]) {
        uint32_t n = ah[5] | (ah[6] << 8) | (ah[7] << 16);
        if (n && n < 60000) { vTone = (uint16_t*)malloc(n * 2); if (vTone) { vToneN = af.read((uint8_t*)vTone, n * 2) / 2; vToneStep = ah[4]; } }
      }
      if (af) af.close();
    }
  }
  return vFrames > 0;
}

// Декодує кадр vCur у vBuf. Щоб перемотка працювала з дельта-кадрами, після
// стрибка декодуємо від найближчого повного кадру (тип 0).
static void decodeFrame(uint32_t n) {
  size_t fb = ((vW + 7) / 8) * vH;
  uint32_t k = n;
  while (k > 0) { vf.seek(vIndex[k]); if (vf.read() == 0) break; k--; }
  for (; k <= n; k++) {
    vf.seek(vIndex[k]);
    uint8_t t = vf.read(); uint8_t l[2]; vf.read(l, 2);
    uint16_t len = l[0] | (l[1] << 8);
    if (t == 0) vf.read(vBuf, min((size_t)len, fb));
    else if (t == 1) {                  // RLE пар (довжина, байт), XOR з попереднім кадром
      size_t o = 0;
      for (uint16_t i = 0; i + 1 < len && o < fb; i += 2) {
        uint8_t run = vf.read(), v = vf.read();
        for (uint8_t r = 0; r < run && o < fb; r++) vBuf[o++] ^= v;
      }
    }
    // t == 2 — кадр без змін
  }
}

static void runVideo() {
  if (keyPressed(BTN_A)) {
    vPaused = !vPaused; vOsdT = millis(); vNextT = millis();
    if (vPaused) videoSoundSync(true); else videoSoundStart(vCur);       // пауза глушить звук, продовження — з того ж місця
  }
  int seek = keyRepeat(BTN_RIGHT) ? 5 : keyRepeat(BTN_LEFT) ? -5 : 0;
  if (seek) {
    int32_t nf = (int32_t)vCur + seek * vFps;
    vCur = constrain(nf, 0, (int32_t)vFrames - 1);
    decodeFrame(vCur); vOsdT = millis(); vNextT = millis();
    if (!vPaused) { vToneLast = 0xFFFFFFFF; videoSoundStart(vCur); }   // звук підхоплює з нової позиції
  }
  uint32_t now = millis();
  bool step = !vPaused && (int32_t)(now - vNextT) >= 0;
  if (step) {
    decodeFrame(vCur);
    vNextT += 1000 / vFps;
    if ((int32_t)(now - vNextT) > 200) vNextT = now;   // відстали — не наздоганяємо
    if (++vCur >= vFrames && vFrames <= 60u * vFps && !vTone && !vWavPath[0] && vFrames < 200) { vCur = 0; }      // коротка німа анімація (її малює ШІ) крутиться по колу
    else if (vCur >= vFrames) { vCur = 0; vPaused = true; vOsdT = now; videoSoundSync(true); }
    else videoSoundSync(false);
  }
  u8g2.clearBuffer();
  u8g2.setBitmapMode(1);
  u8g2.drawXBM((128 - vW) / 2, (64 - vH) / 2, vW, vH, vBuf);
  if (now - vOsdT < 1500 || vPaused) {
    // панель керування знизу
    u8g2.setDrawColor(0); u8g2.drawBox(0, 54, 128, 10); u8g2.setDrawColor(1);
    u8g2.drawFrame(0, 54, 128, 10);
    if (vPaused) u8g2.drawTriangle(4, 56, 4, 62, 9, 59); else { u8g2.drawBox(4, 56, 2, 6); u8g2.drawBox(8, 56, 2, 6); }
    uiBar(14, 56, 84, 6, (float)vCur / max(1u, vFrames - 1));
    char b[12]; uint32_t s = vCur / vFps; snprintf(b, sizeof b, "%u:%02u", s / 60, s % 60);
    u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(101, 62, b);
  }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Текст ═══════════════════════════════════════════
static char* txt = nullptr; static size_t txtLen = 0; static bool txtTrunc = false;
static uint16_t* lines = nullptr; static int nLines = 0;
static float txtScroll = 0; static int txtTop = 0; static int fontSz = 1;

static const uint8_t* txtFont() { return fontSz == 0 ? u8g2_font_4x6_t_cyrillic : fontSz == 1 ? u8g2_font_5x8_t_cyrillic : u8g2_font_6x12_t_cyrillic; }
static int txtLineH() { return fontSz == 0 ? 7 : fontSz == 1 ? 9 : 12; }

static void wrapText() {
  free(lines); lines = (uint16_t*)malloc(sizeof(uint16_t) * 4000); nLines = 0;
  if (!lines) return;
  u8g2.setFont(txtFont());
  size_t i = 0;
  while (i < txtLen && nLines < 4000) {
    lines[nLines++] = i;
    // беремо слова, поки рядок влазить у 122 px
    size_t lineStart = i, lastSpace = 0; int w = 0;
    while (i < txtLen && txt[i] != '\n') {
      size_t cl = 1; unsigned char c = txt[i];
      if (c >= 0xC0) cl = c >= 0xE0 ? (c >= 0xF0 ? 4 : 3) : 2;
      char ch[5] = {0}; memcpy(ch, txt + i, min(cl, (size_t)4));
      int cw = uiUTF8Width(ch);
      if (w + cw > 116 && i > lineStart) { if (lastSpace > lineStart) i = lastSpace + 1; break; }
      if (c == ' ') lastSpace = i;
      w += cw; i += cl;
    }
    if (i < txtLen && txt[i] == '\n') i++;
    if ((nLines & 63) == 0) esp_task_wdt_reset();
  }
}

static bool openText(const char* p) {
  free(txt); txt = nullptr;
  File f = LittleFS.open(p, "r");
  if (!f) return false;
  size_t sz = f.size();
  txtTrunc = sz > 48000;
  txtLen = min(sz, (size_t)48000);
  txt = (char*)malloc(txtLen + 1);
  if (!txt) { f.close(); return false; }
  f.read((uint8_t*)txt, txtLen); txt[txtLen] = 0; f.close();
  for (size_t i = 0; i < txtLen; i++) if (txt[i] == '\r' || txt[i] == '\t') txt[i] = ' ';
  txtScroll = 0; txtTop = 0;
  wrapText();
  return true;
}

static void runText() {
  int vis = (64 - 10) / txtLineH();
  if (keyRepeat(BTN_DOWN)) txtTop++;
  if (keyRepeat(BTN_UP)) txtTop--;
  if (keyRepeat(BTN_RIGHT)) txtTop += vis - 1;
  if (keyRepeat(BTN_LEFT)) txtTop -= vis - 1;
  if (keyPressed(BTN_A)) {
    size_t anchor = nLines ? lines[constrain(txtTop, 0, nLines - 1)] : 0;
    fontSz = (fontSz + 1) % 3; wrapText();
    for (txtTop = 0; txtTop < nLines - 1 && lines[txtTop + 1] <= anchor; txtTop++) {}
    txtScroll = txtTop; audioEvent(SND_KEY);
  }
  txtTop = constrain(txtTop, 0, max(0, nLines - vis));
  animTo(txtScroll, (float)txtTop, 0.45f);
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_4x6_tf);
  uiTextFit(1, 6, title, 90);
  char b[16]; snprintf(b, sizeof b, "%d%%", nLines > vis ? txtTop * 100 / (nLines - vis) : 100);
  u8g2.drawStr(127 - u8g2.getStrWidth(b), 6, b);
  u8g2.drawHLine(0, 8, 128);
  u8g2.setFont(txtFont());
  int lh = txtLineH();
  u8g2.setClipWindow(0, 9, 123, 63);
  int first = (int)floorf(txtScroll);
  float frac = txtScroll - first;
  for (int k = -1; k <= vis + 1; k++) {
    int li = first + k;
    if (li < 0 || li >= nLines) continue;
    size_t a = lines[li], e = li + 1 < nLines ? lines[li + 1] : txtLen;
    while (e > a && (txt[e - 1] == '\n' || txt[e - 1] == ' ')) e--;
    char ln[160]; size_t n = min(e - a, sizeof ln - 1); memcpy(ln, txt + a, n); ln[n] = 0;
    uiDrawUTF8(2, 9 + lh - 1 + (int)roundf((k - frac) * lh), ln);
  }
  u8g2.setMaxClipWindow();
  uiScrollbar(125, 10, 53, txtTop, vis, nLines);
  if (txtTrunc && txtTop >= nLines - vis) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.setDrawColor(0); u8g2.drawBox(0, 57, 120, 7); u8g2.setDrawColor(1); u8g2.drawStr(2, 63, "(file shown up to 48 KB)"); }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Музика ══════════════════════════════════════════
// ←/→ — попередній і наступний файл теки, ↑/↓ — гучність, A — пауза (мелодія продовжується з того самого місця).
// На Ultra музика не прив'язана до екрана: вийшов із програвача — грає далі, поступається іграм, відео й сигналам і сама повертається.
struct TNote { uint16_t f, ms; };
static char mPath[FS_PATH] = "", mTitle[FS_NAME] = "";
#if HAS_PSRAM
static bool held = false; static uint32_t wavAt = 0;       // held — зараз звучить хтось інший, стоїмо на tnPos
struct Mine { Mine() { audioMine = true; } ~Mine() { audioMine = false; } };
#define MINE Mine mine_;
#else
static const bool held = false;
#define MINE
#endif
static bool musicWav = false, musicPaused = false; static TNote* tn = nullptr; static int nTn = 0, tnPush = 0, tnCap = 0;
static float tnLo = 0, tnHi = 0;                          // найнижча і найвища ноти: мелодія займає всю висоту екрана
static uint32_t tnLen = 0, tnPos = 0, tnT = 0, tnSent = 0, volT = 0; static uint8_t bars[16]; static float nameIn = 0;

static uint32_t tunePos() { return musicPaused || held ? tnPos : min(tnLen, (uint32_t)(millis() - tnT)); }
static void tuneFeed() {                                    // тримаємо в черзі ~0.4 с наперед: пам'ять не залежить від довжини мелодії
  MINE while (!musicPaused && tnPush < nTn && tnSent < tunePos() + 400) { const TNote& n = tn[tnPush++]; if (n.f) audioTone(n.f, n.ms); else audioRest(n.ms); tnSent += n.ms; }
}
static void tuneResume() { uint32_t t = 0; tnPush = 0; while (tnPush < nTn && t + tn[tnPush].ms <= tnPos) t += tn[tnPush++].ms; tnSent = t; tnPos = t; tnT = millis() - t; musicPaused = false; }
static void hush() { const bool w = audioWavPlaying(); audioStop(); if (w) delay(30); }      // WAV закриває звукова задача — даємо їй мить
static bool openMusic(const char* p) {
  MINE
  musicWav = hasExt(p, ".wav"); musicPaused = false; free(tn); tn = nullptr; nTn = 0;
  if (musicWav) {
    if (!audioWavOk()) {
      if (!uiConfirm("WAV needs AUX", "Switch sound output", "to Buzzer + AUX?")) return false;
      vs.audioOut = AUDIO_OUT_BOTH; audioSetOutput(AUDIO_OUT_BOTH); settingsSave();
    }
    return audioPlayWav(p);
  }
#if HAS_PSRAM
  if (hasExt(p, ".mid") || hasExt(p, ".midi")) {
    MidiNote* mn; nTn = midiLoad(p, mn); if (!nTn) return false; static_assert(sizeof(MidiNote) == sizeof(TNote), "layout"); tn = (TNote*)mn; tnLen = 0; tnLo = 1e6f; tnHi = 0;
    for (int i = 0; i < nTn; i++) { tnLen += tn[i].ms; if (tn[i].f) { float o = log2f(tn[i].f); tnLo = min(tnLo, o); tnHi = max(tnHi, o); } }
    hush(); tnPos = 0; tuneResume(); return true;
  }
#endif
  File f = LittleFS.open(p, "r"); if (!f) return false;
  size_t n = min<size_t>(f.size(), 8192); char* t = (char*)bigAlloc(n + 1); if (!t) { f.close(); return false; }
  n = f.read((uint8_t*)t, n); t[n] = 0; f.close();
  tnCap = 0; audioParseRtttl(t, [](uint16_t, uint16_t, void*) { tnCap++; }, nullptr);
  tn = tnCap ? (TNote*)bigAlloc(tnCap * sizeof(TNote)) : nullptr; tnLen = 0; tnLo = 1e6f; tnHi = 0;
  if (tn) audioParseRtttl(t, [](uint16_t f, uint16_t ms, void*) { if (nTn < tnCap) { tn[nTn++] = {f, ms}; tnLen += ms; if (f) { float o = log2f(f); tnLo = min(tnLo, o); tnHi = max(tnHi, o); } } }, nullptr);
  free(t); if (!nTn) return false;
  hush(); tnPos = 0; tuneResume(); return true;
}
static bool isMusic(const char* n) {
#if HAS_PSRAM
  if (hasExt(n, ".mid") || hasExt(n, ".midi")) return true;
#endif
  return hasExt(n, ".wav") || hasExt(n, ".rtttl") || hasExt(n, ".rtx");
}
bool viewerIsMusic(const char* n) { return isMusic(n); }
// Наступний за абеткою файл музики в тій самій теці; список у пам'яті не тримаємо
static bool musicStep(int d) {
  const char* sl = strrchr(mPath, '/'); if (!sl) return false; char dir[FS_PATH]; size_t dl = max<size_t>(1, sl - mPath); memcpy(dir, mPath, dl); dir[dl] = 0;
  char cur[FS_NAME], best[FS_NAME] = "", edge[FS_NAME] = ""; strlcpy(cur, sl + 1, sizeof cur);
  File h = LittleFS.open(dir); if (!h || !h.isDirectory()) return false;
  for (;;) {
    File f = h.openNextFile(); if (!f) break; const char* b = strrchr(f.name(), '/'); b = b ? b + 1 : f.name();
    if (f.isDirectory() || *b == '.' || !isMusic(b) || strlen(b) >= FS_NAME || (!audioWavOk() && hasExt(b, ".wav"))) continue; int c = strcmp(b, cur) * d;
    if (c > 0 && (!*best || strcmp(b, best) * d < 0)) strlcpy(best, b, sizeof best);
    if (!*edge || strcmp(b, edge) * d < 0) strlcpy(edge, b, sizeof edge);              // кінець теки — по колу
  }
  h.close(); const char* to = *best ? best : edge; if (!*to || !strcmp(to, cur)) return false;
  char p[FS_PATH]; snprintf(p, sizeof p, "%s%s%s", dir, dl > 1 ? "/" : "", to); strlcpy(mPath, p, sizeof mPath); strlcpy(mTitle, to, sizeof mTitle); if (char* e = strrchr(mTitle, '.')) *e = 0;
  hush(); nameIn = d * 60; if (!openMusic(mPath)) uiToast("Can't play this file", ICON_MUSIC); return true;
}
static bool wasEnd = false, musicOn = false;
static void musicClose() {
  musicOn = false; audioStop(); free(tn); tn = nullptr; nTn = 0;
#if HAS_PSRAM
  audioMusic(false); held = false;
#endif
}

static bool musicEnded() { return !musicPaused && !held && (musicWav ? !audioWavPlaying() : tunePos() >= tnLen); }
static void musicPause(bool on) {                          // пауза з місця: і кнопкою, і коли звук потрібен комусь іншому
  MINE if (on) { tnPos = musicWav ? audioWavPosMs() : tunePos(); musicPaused = true; audioStop(); return; }
  if (!musicWav) tuneResume(); else if (musicPaused) { musicPaused = false; audioPlayWavAt(mPath, tnPos); } else audioPlayWav(mPath);
}
bool musicStart(const char* p) {
#if HAS_PSRAM
  if (musicOn && !strcmp(p, mPath) && !musicEnded()) return true;      // ця пісня вже грає: лише показати
  held = false; audioMusic(true);
#endif
  strlcpy(mPath, p, sizeof mPath); strlcpy(mTitle, baseName(p), sizeof mTitle); if (char* e = strrchr(mTitle, '.')) *e = 0; nameIn = 0; wasEnd = false; musicOn = openMusic(p);
#if HAS_PSRAM
  if (!musicOn) audioMusic(false);
#endif
  return musicOn;
}
#if HAS_PSRAM
bool recorderBusy(), arduboyRunning();
static bool soundTaken() { return kind == V_VIDEO || recorderBusy() || (vs.gameSound && (currentMode == MODE_ARDUBOY ? arduboyRunning() : isGameMode())); }      // тут музика мовчить увесь час, а не лише між чужими звуками
const char* musicNow(uint32_t* pos, uint32_t* len, bool* playing) {      // nullptr — нічого не грає
  if (!musicOn) return nullptr; if (pos) *pos = musicWav && !musicPaused && !held ? audioWavPosMs() : tunePos(); if (len) *len = musicWav ? audioWavLenMs() : tnLen; if (playing) *playing = !musicPaused && !musicEnded(); return mTitle;
}
bool musicBack() { return musicOn && kind != V_MUSIC && !musicPaused; }      // грає у фоні
const char* musicPath() { return mPath; }
void musicStop() { if (musicOn) musicClose(); if (kind == V_MUSIC) kind = V_NONE; }
void musicCmd(char c) { if (!musicOn) return; if (c == 'n' || c == 'b') { if (!musicStep(c == 'n' ? 1 : -1)) { hush(); openMusic(mPath); } wasEnd = false; } else if (c == 's') musicStop(); else if (musicEnded()) { tnPos = 0; musicPause(false); } else musicPause(!musicPaused); }
#endif
// Щокадру з loop(), і під заставкою теж: музика не зупиняється, коли екран відпочиває
void musicService() {
  if (!musicOn) return;
#if HAS_PSRAM
  if (!musicPaused) {
    if (musicWav && !held) { if (audioWavPlaying()) wavAt = audioWavPosMs(); else if (wavAt + 500 < audioWavLenMs()) { audioOther(); tnPos = wavAt; held = true; } }      // WAV обірвали посередині — це не кінець пісні
    const bool h = audioForeign() || soundTaken();
    if (h && !held) { tnPos = musicWav ? wavAt : min(tnLen, (uint32_t)(millis() - tnT)); held = true; if (!audioForeign()) audioStop(); }
    else if (!h && held) { MINE held = false; if (musicWav) audioPlayWavAt(mPath, tnPos); else tuneResume(); }
    if (held) return;
  }
#endif
  if (!musicWav) tuneFeed();
  bool e = musicEnded(); if (e && !wasEnd) { wasEnd = true; if (musicStep(1)) wasEnd = false; } else if (!e) wasEnd = false;   // дограло — наступний файл теки
}
static void runMusic() {
  bool ended = musicEnded(), playing = !ended && !musicPaused;
  if (keyPressed(BTN_A)) {
    if (ended) tnPos = 0; musicPause(playing);
    ended = false;
  }
  int v = keyRepeat(BTN_UP) - keyRepeat(BTN_DOWN);
  if (v) { extern void saveSettings(); bool was = buzVol; buzVol = constrain((int)buzVol + v, 0, 5); audioSetVolume(buzVol); saveSettings(); volT = uiStamp(); if (!was && buzVol && playing && !musicWav) { tnPos = tunePos(); tuneResume(); } }
  int d = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT);
  if (d) { if (!musicStep(d)) { hush(); openMusic(mPath); } wasEnd = false; return; }

  uint32_t pos = musicWav ? (musicPaused || held ? tnPos : audioWavPosMs()) : tunePos(), len = musicWav ? audioWavLenMs() : tnLen; static uint32_t wavLen = 0; if (musicWav) { if (len) wavLen = len; len = wavLen; }
  animTo(nameIn, 0, 0.25f);
  u8g2.clearBuffer(); uiHeader("Player", ICON_MUSIC);
  u8g2.setFont(UI_FONT); int tw = min(124, uiUTF8Width(mTitle)); uiTextFit((int)(64 - tw / 2 + nameIn), 23, mTitle, 124);
  if (musicWav) {                                                                                       // стовпчики від рівня сигналу
    uint8_t lv = audioLevel();
    for (int i = 0; i < 16; i++) { int t = playing ? (int)(lv * (0.35f + 0.65f * fabsf(sinf(millis() / (90.0f + i * 23) + i)))) : 0; bars[i] = t > bars[i] ? t : max(0, bars[i] - 12); int h = bars[i] * 19 / 255; u8g2.drawBox(4 + i * 7 + 4, 47 - h, 5, h + 1); }
  } else {                                                                                               // ноти пливуть повз лінію, та, що звучить, товща
    const int HEAD = 34; float x = HEAD - (float)pos / 14; uint32_t t = 0;
    for (int i = 0; i < nTn && x < 128; i++) {
      float w = tn[i].ms / 14.0f; int x1 = max(0, (int)floorf(x)), x2 = min(127, (int)floorf(x + w) - 1);
      if (tn[i].f && x2 >= x1) { int y = 46 - (int)((log2f(tn[i].f) - tnLo) * 17 / max(1.0f, tnHi - tnLo)); bool on = pos >= t && pos < t + tn[i].ms; if (on) u8g2.drawBox(x1, y - 1, x2 - x1 + 1, 4); else if (t + tn[i].ms <= pos) { for (int q = x1 + (x1 & 1); q <= x2; q += 2) u8g2.drawPixel(q, y); } else u8g2.drawBox(x1, y, x2 - x1 + 1, 2); }
      x += w; t += tn[i].ms;
    }
    for (int y = 27; y < 49; y += 2) u8g2.drawPixel(HEAD, y);
  }
  u8g2.drawHLine(2, 52, 124); int k = len ? (int)((uint64_t)min(pos, len) * 121 / len) : 0; u8g2.drawBox(2, 51, k + 1, 3); u8g2.drawDisc(3 + k, 52, 2);
  char b[24]; snprintf(b, sizeof b, "%u:%02u / %u:%02u", (unsigned)(pos / 60000), (unsigned)(pos / 1000 % 60), (unsigned)(len / 60000), (unsigned)(len / 1000 % 60));
  if (volT && millis() - volT < 1200) snprintf(b, sizeof b, buzVol ? "volume %d/5" : "muted", buzVol);
  uiFooter(b, playing ? "A: pause  </>: next" : "A: play  </>: next"); u8g2.sendBuffer();
}

#if HAS_PSRAM
// ═══════════════════════════ Байти ═══════════════════════════════════════════
// Файл невідомого типу: 8 байтів у рядку і вони ж текстом. З пам'яті читаємо лише видиме.
static File hx; static uint32_t hxN = 0; static int hxTop = 0; static float hxS = 0;
static bool openHex(const char* p) { hx = LittleFS.open(p, "r"); if (!hx) return false; hxN = hx.size(); hxTop = 0; hxS = 0; return true; }
static void runHex() {
  const int vis = 7, rows = (hxN + 7) / 8, page = max(vis - 1, rows / 100);
  hxTop += keyRepeat(BTN_DOWN) - keyRepeat(BTN_UP) + (keyRepeat(BTN_RIGHT) - keyRepeat(BTN_LEFT)) * page; hxTop = constrain(hxTop, 0, max(0, rows - vis)); if (fabsf(hxS - hxTop) > 20) hxS = hxTop; animTo(hxS, (float)hxTop, 0.45f);
  u8g2.clearBuffer(); u8g2.setFont(u8g2_font_4x6_t_cyrillic); uiTextFit(1, 6, title, 84); char b[24]; snprintf(b, sizeof b, "%u B", (unsigned)hxN); u8g2.drawStr(127 - u8g2.getStrWidth(b), 6, b); u8g2.drawHLine(0, 8, 128); u8g2.setClipWindow(0, 9, 124, 64);
  static uint8_t d[72]; static uint32_t at = 0xFFFFFFFF, of = 0; static int got = 0; const int f = (int)hxS; if (at != (uint32_t)f * 8 || of != imgT) { at = f * 8; of = imgT; hx.seek(at); got = max(0, (int)hx.read(d, sizeof d)); }
  for (int r = 0; r < 9 && r * 8 < got; r++) {
    const int y = 16 + (int)roundf((r - (hxS - f)) * 8); if (y > 71) break; snprintf(b, sizeof b, "%04X", (unsigned)((at + r * 8) & 0xFFFF)); u8g2.drawStr(0, y, b); u8g2.drawPixel(17, y - 3);
    for (int k = 0; k < 8 && r * 8 + k < got; k++) { uint8_t c = d[r * 8 + k]; snprintf(b, sizeof b, "%02X", c); u8g2.drawStr(20 + k * 9 - (k > 3 ? 0 : 0), y, b); char s[2] = {(char)(c > 32 && c < 127 ? c : 0), 0}; if (s[0]) u8g2.drawStr(92 + k * 4, y, s); else u8g2.drawPixel(93 + k * 4, y - 1); }
  }
  u8g2.setMaxClipWindow(); uiScrollbar(125, 10, 53, hxTop, vis, max(1, rows)); u8g2.sendBuffer();
}
static bool looksText(const char* p) {
  static const char* const E[] = {".txt", ".md", ".log", ".csv", ".json", ".thm", ".ir", ".ini", ".cfg", ".conf", ".xml", ".html", ".htm", ".css", ".js", ".c", ".h", ".cpp", ".py", ".lua", ".vap", ".sh", ".yml", ".yaml", ".srt", ".svg", ".rtttl"}; for (const char* e : E) if (hasExt(p, e)) return true;
  File f = LittleFS.open(p, "r"); uint8_t b[256]; int n = f ? f.read(b, sizeof b) : 0, bad = 0; for (int i = 0; i < n; i++) bad += b[i] < 32 && b[i] != 9 && b[i] != 10 && b[i] != 13; return n <= 0 || bad * 40 < n;
}
// Веб-сторінка як текст: без тегів, стилів і скриптів
static void htmlToText(char* t, size_t& n) {
  size_t o = 0, i = 0; bool sp = true; auto put = [&](char c) { if (c == ' ' && sp) return; if (c == '\n') { while (o && t[o - 1] == ' ') o--; if (o > 1 && t[o - 1] == '\n' && t[o - 2] == '\n') return; if (!o) return; } t[o++] = c; sp = c == ' ' || c == '\n'; };
  auto is = [&](size_t at, const char* s) { return !strncasecmp(t + at, s, strlen(s)); };
  while (i < n) {
    if (t[i] == '<') {
      const char* skip = is(i, "<script") ? "</script" : is(i, "<style") ? "</style" : is(i, "<svg") ? "</svg" : is(i, "<!--") ? "-->" : nullptr; if (skip) { size_t k = i + 4; while (k < n && !is(k, skip)) k++; i = k; if (i < n && t[i] == '-') { i += 3; continue; } }
      bool br = is(i, "<br") || is(i, "<p") || is(i, "</p") || is(i, "<div") || is(i, "</div") || is(i, "<li") || is(i, "<h") || is(i, "</h") || is(i, "<tr") || is(i, "</title"), li = is(i, "<li"); while (i < n && t[i] != '>') i++; i++; if (br) put('\n'); if (li) { put('-'); put(' '); } continue;
    }
    if (t[i] == '&') { static const char* const N[] = {"&nbsp;", "&amp;", "&lt;", "&gt;", "&quot;", "&#39;", "&mdash;", "&laquo;", "&raquo;"}; static const char C[] = " &<>\"'-\"\""; int k = 0; for (; k < 9 && !is(i, N[k]); k++) {} if (k < 9) { put(C[k]); i += strlen(N[k]); continue; } }
    put(t[i] == '\n' || t[i] == '\r' || t[i] == '\t' ? ' ' : t[i]); i++;
  }
  t[o] = 0; n = o;
}
#endif

// ═══════════════════════════ Загальне ════════════════════════════════════════
bool viewerCanOpen(const char* p) {
#if HAS_PSRAM
  if (hasExt(p, ".mid") || hasExt(p, ".midi")) return true;
#endif
  return isImage(p) || hasExt(p, ".vxv") || hasExt(p, ".wav") || hasExt(p, ".rtttl") || hasExt(p, ".rtx") ||
         hasExt(p, ".txt") || hasExt(p, ".md") || hasExt(p, ".log") || hasExt(p, ".csv") || hasExt(p, ".json") ||
         hasExt(p, ".thm") || hasExt(p, ".ir");
}

void viewerStop();
bool viewerOpen(const char* p) {
  viewerStop();
  strlcpy(path, p, sizeof path);
  strlcpy(title, baseName(p), sizeof title);
  bool ok = false;
  if (isImage(p)) { kind = V_IMAGE; ok = openImage(p) || true; }        // помилку покажемо на екрані
  else if (hasExt(p, ".vxv")) { kind = V_VIDEO; ok = openVideo(p); }
  else if (isMusic(p)) { kind = V_MUSIC; ok = musicStart(p); }
#if HAS_PSRAM
  else if (!looksText(p)) { kind = V_HEX; imgT = uiStamp(); ok = openHex(p); }
  else { kind = V_TEXT; ok = openText(p); if (ok && (hasExt(p, ".html") || hasExt(p, ".htm"))) { htmlToText(txt, txtLen); wrapText(); } }
#else
  else { kind = V_TEXT; ok = openText(p); }
#endif
  if (!ok) { kind = V_NONE; uiToast("Can't open file"); }
  keyConsumeAll();
  return ok;
}

// Закрити все відкрите: файл не має лишатись зайнятим, а пам'ять — виділеною, хоч би як з екрана вийшли
void viewerStop() {
  if (kind == V_VIDEO) closeVideo();
#if HAS_PSRAM
  if (kind == V_MUSIC && (musicPaused || musicEnded())) musicClose();      // інакше грає далі у фоні
#else
  if (kind == V_MUSIC) musicClose();
#endif
  if (kind == V_IMAGE) freeImg();
#if HAS_PSRAM
  if (kind == V_HEX) hx.close();
#endif
  if (kind == V_TEXT) { free(txt); txt = nullptr; free(lines); lines = nullptr; }
  kind = V_NONE;
}
// false — переглядач закрився
bool viewerRun() {
  if (kind == V_NONE) return false;
  if (keyPressed(BTN_B)) {
    viewerStop(); audioEvent(SND_BACK); keyConsumeAll();
    return false;
  }
  switch (kind) {
    case V_IMAGE: runImage(); break;
    case V_VIDEO: runVideo(); break;
    case V_TEXT: runText(); break;
    case V_MUSIC: runMusic(); break;
#if HAS_PSRAM
    case V_HEX: runHex(); break;
#endif
    default: break;
  }
  return true;
}
