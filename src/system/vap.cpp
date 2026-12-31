// Voltix — файл своєї гри чи програми (.vap): шапка, обкладинка. Опис формату — у vap.h
#include "../voltix.h"
#include "board.h"
#include "vap.h"
#include "vgm.h"
const char* const VAP_PERM[VAP_PERMS] = {"pins", "sensors", "files", "net", "background", "system"};
static const char MARK[] = "--[[ cover";

static char* trim(char* s) { while (*s == ' ' || *s == '\t') s++; char* e = s + strlen(s); while (e > s && isspace((uint8_t)e[-1])) *--e = 0; return s; }
static void put(char* o, const char* s, size_t cap) { strlcpy(o, s, cap); size_t n = strlen(o); if (n < strlen(s)) { while (n && ((uint8_t)o[n - 1] & 0xC0) == 0x80) n--; if (n && (uint8_t)o[n - 1] >= 0xC0) n--; o[n] = 0; } }      // не посеред літери

void vapHead(File& f, const char* file, VapHead& h) {
  memset(&h, 0, sizeof h); memcpy(h.icon, ICON_APPS, 32); put(h.name, file, sizeof h.name); if (char* d = strrchr(h.name, '.')) *d = 0;
  if (vgmIs(file)) { VgmHead* g = (VgmHead*)bigAlloc(sizeof(VgmHead)); if (g && vgmHead(f, *g)) { put(h.name, g->name, sizeof h.name); put(h.hint, g->hint, sizeof h.hint); put(h.ver, g->ver, sizeof h.ver); put(h.about, g->about, sizeof h.about); strcpy(h.by, "Voltix"); memcpy(h.icon, g->icon, 32); h.hasIcon = true; } free(g); return; }
  char* all = (char*)bigAlloc(1501); if (!all) return; all[f.read((uint8_t*)all, 1500)] = 0; int row = -1;      // одним читанням: побайтово це десятки мс
  for (char *q = all, *s; *q;) {
    char* e = q + strcspn(q, "\n"); const bool last = !*e; *e = 0; s = trim(q);
    if (q == all && strncmp(s, "--[[", 4)) break;               // шапки немає — програма без дозволів, назва з файлу
    q = last ? e : e + 1; if (strstr(s, "]]")) break;
    if (row >= 0 && row < 16) { if (*s != '#' && *s != '.') row = 16; else { uint16_t v = 0; for (int x = 0; x < 16 && s[x]; x++) if (s[x] == '#') v |= 1 << x; h.icon[row * 2] = v; h.icon[row * 2 + 1] = v >> 8; row++; continue; } }
    char* v = strchr(s, '='); if (!v) continue; *v = 0; const char* k = trim(s); v = trim(v + 1);
    if (!strcasecmp(k, "name")) { if (*v) put(h.name, v, sizeof h.name); }
    else if (!strcasecmp(k, "about")) put(h.about, v, sizeof h.about);
    else if (!strcasecmp(k, "hint")) put(h.hint, v, sizeof h.hint);
    else if (!strcasecmp(k, "author")) put(h.by, v, sizeof h.by);
    else if (!strcasecmp(k, "version")) put(h.ver, v, sizeof h.ver);
    else if (!strcasecmp(k, "needs")) { for (int i = 0; i < VAP_PERMS; i++) if (strstr(v, VAP_PERM[i])) h.want |= 1 << i; }
    else if (!strcasecmp(k, "icon")) { memset(h.icon, 0, 32); h.hasIcon = true; row = 0; }
  }
  free(all);
}

bool vapIs(const char* p) { const size_t l = strlen(p); const int n = !strncmp(p, "/apps/", 6) ? 6 : !strncmp(p, "/games/", 7) ? 7 : 0; return n && l < FS_PATH && l > (size_t)n + 4 && (!strcasecmp(p + l - 4, ".vap") || (n == 7 && vgmIs(p))) && !strchr(p + n, '/') && p[n] != '.'; }
void vapPicPath(const char* path, char* o, size_t n) { const char* b = strrchr(path, '/'); snprintf(o, n, "%.*s/data%s.pic", (int)(b - path), path, b); }

// Обкладинка лежить у хвості файлу: 1368 знаків base64, можливо, розбитих на рядки
static const size_t TAIL = 1536;
static char* tail(const char* path, char*& at) {              // останні півтора кілобайта; at — де починається блок
  at = nullptr; File f = LittleFS.open(path, "r"); const size_t n = f ? f.size() : 0; if (n < 1380 || f.isDirectory()) return nullptr; char* b = (char*)bigAlloc(TAIL + 1); if (!b) return nullptr;
  f.seek(n > TAIL ? n - TAIL : 0); b[f.read((uint8_t*)b, TAIL)] = 0; for (char* p = b; (p = strstr(p, MARK)); p++) at = p; return b;
}
uint32_t vapCover(const char* path, uint8_t* out) {
  uint32_t h = 2166136261u; if (vgmIs(path)) { uint8_t t[128]; File f = LittleFS.open(path, "r"); if (!f || !f.seek(sizeof(VgmHead))) return 0; for (int k = 0; k < 8; k++) { if (f.read(t, 128) != 128) return 0; if (out) memcpy(out + k * 128, t, 128); for (uint8_t c : t) h = (h ^ c) * 16777619u; } return h | 1; }
  char *at, *b = tail(path, at); size_t n = 0;
  if (at) { uint32_t v = 0; int bits = 0; for (const char* p = at + sizeof MARK - 1; *p && *p != ']' && n < 1024; p++) {
      const char c = *p; const int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1; if (d < 0) continue;
      h = (h ^ (uint8_t)c) * 16777619u; v = v << 6 | d; if ((bits += 6) >= 8) { bits -= 8; if (out) out[n] = v >> bits; n++; } } }
  free(b); if (n == 1024) return h | 1;
  char p[FS_PATH + 12]; vapPicPath(path, p, sizeof p); if (!LittleFS.exists(p)) return 0; File f = LittleFS.open(p, "r"); uint8_t t[128]; h = 2166136261u; if (!f || f.size() != 1024) return 0;
  for (int k = 0; k < 8; k++) { if (f.read(t, 128) != 128) return 0; if (out) memcpy(out + k * 128, t, 128); for (uint8_t c : t) h = (h ^ c) * 16777619u; } return h | 1;
}
size_t vapCut(char* s) {
  char* m = nullptr; for (char* p = s; (p = strstr(p, MARK)); p++) if (p > s && p[-1] == '\n') m = p; if (!m) return strlen(s); const char* z = strstr(m, "]]"); if (!z) return strlen(s); z += 2; while (isspace((uint8_t)*z)) z++;
  while (m > s + 1 && isspace((uint8_t)m[-1]) && isspace((uint8_t)m[-2])) m--;
  memmove(m, z, strlen(z) + 1); return strlen(s);
}
size_t vapCodeLen(const char* path) { char *at, *b = tail(path, at); File f = LittleFS.open(path, "r"); size_t n = f ? f.size() : 0; if (at) { n -= strlen(at); while (at > b + 1 && isspace((uint8_t)at[-1]) && isspace((uint8_t)at[-2])) at--, n--; } free(b); return n; }      // останній перенос рядка лишається коду
void vapCoverFrom(const char* from, const char* to) {
  char *at, *b = tail(from, at); if (at) { File f = LittleFS.open(to, "a"); if (f) { f.print('\n'); f.print(at); f.close(); } } free(b);
}
