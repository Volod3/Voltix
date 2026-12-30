// Voltix — переглядачі файлів: зображення, відео, текст, музика
// ──────────────────────────────────────────────────────────────────────────────
// Зображення: .vxi (свій формат, 1 біт), .bmp (1/4/8/24/32 біт, без стиснення —
//             зменшується і дизериться прямо на пристрої), .pbm (P4).
//             ←/→ — попереднє/наступне в теці, A — інверсія, ↑/↓ — прокрутка великих.
// Відео:      .vxv — A пауза, ←/→ перемотка 5 с, B вихід. Звук: поруч «те саме ім'я».wav (AUX)
//             або .vxa (доріжка для буззера); пауза і перемотка синхронізують звук.
// Текст:      .txt .md .log .csv .json — ↑/↓ рядок, ←/→ сторінка, A — розмір шрифту.
// Музика:     .wav (AUX) і .rtttl/.rtx (буззер або AUX). A — пауза/повтор.
// Формати описані в docs/FORMATS.md, конвертер — у веб-меню і tools/converter.html.
#include "../voltix.h"

enum VKind : uint8_t { V_NONE, V_IMAGE, V_VIDEO, V_TEXT, V_MUSIC };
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
static char imgErr[32];

static void freeImg() { free(img); img = nullptr; imgW = imgH = 0; }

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
  File f = LittleFS.open(p, "r");
  if (!f) { strlcpy(imgErr, "Can't open", sizeof imgErr); return false; }
  bool ok = hasExt(p, ".vxi") ? loadVxi(f) : hasExt(p, ".pbm") ? loadPbm(f) : loadBmp(f);
  f.close();
  if (!ok) { freeImg(); if (!imgErr[0]) strlcpy(imgErr, "Bad image file", sizeof imgErr); }
  return ok;
}

static bool isImage(const char* p) { return hasExt(p, ".vxi") || hasExt(p, ".bmp") || hasExt(p, ".pbm"); }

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
  if (keyPressed(BTN_A)) { imgInv = !imgInv; audioEvent(SND_KEY); }
  if (keyPressed(BTN_RIGHT) && imgW <= 128) { if (neighbourImage(1)) { u8g2.startTransition(1); audioEvent(SND_NAV); } }
  if (keyPressed(BTN_LEFT) && imgW <= 128) { if (neighbourImage(-1)) { u8g2.startTransition(-1); audioEvent(SND_NAV); } }
  if (imgW > 128) { if (keyDown(BTN_RIGHT)) panX += 90 * uiDt(); if (keyDown(BTN_LEFT)) panX -= 90 * uiDt(); }
  if (keyDown(BTN_DOWN)) panY += 60 * uiDt();
  if (keyDown(BTN_UP)) panY -= 60 * uiDt();
  panX = constrain(panX, 0.0f, (float)max(0, imgW - 128));
  panY = constrain(panY, 0.0f, (float)max(0, imgH - 64));
  u8g2.clearBuffer();
  if (!img) {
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
      if (ox >= 0) u8g2.drawXBM(ox, y + oy, imgW, 1, img + y * rb);
      else {
        // прокрутка кроками по 8 px: починаємо рядок з цілого байта, x завжди ≥ 0
        int sb = (-ox) / 8;
        u8g2.drawXBM(0, y + oy, min(imgW - sb * 8, 128), 1, img + y * rb + sb);
      }
    }
    u8g2.setDrawColor(1);
    // назва на мить після відкриття
    // (малюється поверх із підкладкою, щоб читалась на будь-якому фоні)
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
static char vWavPath[100]; static uint32_t vWavOff = 0;
static uint32_t vToneLast = 0xFFFFFFFF;

// Звук відео: AUX → «відео.wav», буззер → «відео.vxa» (послідовність частот, крок vToneStep мс)
static void videoSoundSync(bool pausedNow) {
  if (pausedNow) { if (vSound) { audioWavStop(); vSound = false; } audioHold(0); vToneLast = 0xFFFFFFFF; return; }
  if (vTone) {
    uint32_t i = (uint64_t)vCur * 1000 / vFps / vToneStep;
    if (i != vToneLast) { vToneLast = i; audioHold(i < vToneN ? vTone[i] : 0); }
  }
}
static void videoSoundStart(uint32_t fromFrame) {
  uint32_t ms = (uint64_t)fromFrame * 1000 / vFps;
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
  bool aux = audioOutput() != AUDIO_OUT_BUZZER, buz = audioOutput() != AUDIO_OUT_AUX;
  char w[100]; strlcpy(w, p, sizeof w);
  if (aux) {
    if (wavAt) { strlcpy(vWavPath, p, sizeof vWavPath); vWavOff = wavAt; videoSoundStart(0); }
    else { strcpy(w + strlen(w) - 4, ".wav"); if (LittleFS.exists(w)) { strlcpy(vWavPath, w, sizeof vWavPath); videoSoundStart(0); } }
  }
  if (!vWavPath[0] && buz) {                                       // немає WAV або вибрано буззер — тональна доріжка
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
    if (++vCur >= vFrames) { vCur = 0; vPaused = true; vOsdT = now; videoSoundSync(true); }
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
static bool musicWav = false, musicPaused = false;
static char rtttl[512];
static uint8_t bars[16];

static bool openMusic(const char* p) {
  musicWav = hasExt(p, ".wav");
  musicPaused = false;
  if (musicWav) {
    if (audioOutput() == AUDIO_OUT_BUZZER) {
      if (!uiConfirm("WAV needs AUX", "Switch sound output", "to Buzzer + AUX?")) return false;
      vs.audioOut = AUDIO_OUT_BOTH; audioSetOutput(AUDIO_OUT_BOTH); settingsSave();
    }
    return audioPlayWav(p);
  }
  File f = LittleFS.open(p, "r");
  if (!f) return false;
  size_t n = f.read((uint8_t*)rtttl, sizeof rtttl - 1); rtttl[n] = 0; f.close();
  audioStop();
  return audioPlayRtttl(rtttl);
}

static void runMusic() {
  bool playing = musicWav ? audioWavPlaying() : audioBusy();
  if (keyPressed(BTN_A)) {
    if (playing) { audioStop(); musicPaused = true; }
    else { musicPaused = false; if (musicWav) audioPlayWav(path); else audioPlayRtttl(rtttl); }
  }
  // «еквалайзер»: на AUX — від рівня сигналу, на буззері — від висоти ноти
  uint8_t lv = musicWav ? audioLevel() : (audioCurrentFreq() ? 60 + audioCurrentFreq() / 20 : 0);
  for (int i = 0; i < 16; i++) {
    int target = playing ? (int)(lv * (0.35f + 0.65f * fabsf(sinf(millis() / (90.0f + i * 23) + i)))) : 0;
    bars[i] = target > bars[i] ? target : max(0, bars[i] - 12);
  }
  u8g2.clearBuffer();
  uiHeader(title, ICON_MUSIC);
  for (int i = 0; i < 16; i++) {
    int h = bars[i] * 30 / 255;
    u8g2.drawBox(4 + i * 7, 46 - h, 5, h + 1);
    u8g2.drawHLine(4 + i * 7, 45 - h - 2, 5);
  }
  if (musicWav) {
    uint32_t pos = audioWavPosMs(), len = audioWavLenMs();
    uiBar(2, 49, 124, 6, len ? (float)pos / len : 0);
    char b[24]; snprintf(b, sizeof b, "%u:%02u / %u:%02u", pos / 60000, (pos / 1000) % 60, len / 60000, (len / 1000) % 60);
    u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(2, 63, b);
  } else {
    u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(2, 56, "RTTTL melody");
  }
  u8g2.setFont(u8g2_font_4x6_tf);
  { const char* h = playing ? "A pause B back" : "A play  B back"; u8g2.drawStr(127 - u8g2.getStrWidth(h), 63, h); }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Загальне ════════════════════════════════════════
bool viewerCanOpen(const char* p) {
  return isImage(p) || hasExt(p, ".vxv") || hasExt(p, ".wav") || hasExt(p, ".rtttl") || hasExt(p, ".rtx") ||
         hasExt(p, ".txt") || hasExt(p, ".md") || hasExt(p, ".log") || hasExt(p, ".csv") || hasExt(p, ".json") ||
         hasExt(p, ".thm") || hasExt(p, ".ir");
}

bool viewerOpen(const char* p) {
  strlcpy(path, p, sizeof path);
  strlcpy(title, baseName(p), sizeof title);
  bool ok = false;
  if (isImage(p)) { kind = V_IMAGE; ok = openImage(p) || true; }        // помилку покажемо на екрані
  else if (hasExt(p, ".vxv")) { kind = V_VIDEO; ok = openVideo(p); }
  else if (hasExt(p, ".wav") || hasExt(p, ".rtttl") || hasExt(p, ".rtx")) { kind = V_MUSIC; ok = openMusic(p); }
  else { kind = V_TEXT; ok = openText(p); }
  if (!ok) { kind = V_NONE; uiToast("Can't open file"); }
  keyConsumeAll();
  return ok;
}

// false — переглядач закрився
bool viewerRun() {
  if (kind == V_NONE) return false;
  if (keyPressed(BTN_B)) {
    if (kind == V_VIDEO) closeVideo();
    if (kind == V_MUSIC) audioStop();
    if (kind == V_IMAGE) freeImg();
    if (kind == V_TEXT) { free(txt); txt = nullptr; free(lines); lines = nullptr; }
    kind = V_NONE; audioEvent(SND_BACK); keyConsumeAll();
    return false;
  }
  switch (kind) {
    case V_IMAGE: runImage(); break;
    case V_VIDEO: runVideo(); break;
    case V_TEXT: runText(); break;
    case V_MUSIC: runMusic(); break;
    default: break;
  }
  return true;
}
