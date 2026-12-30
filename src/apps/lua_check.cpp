// GameOS — перевірка тексту програми ще до запуску (для ШІ): дрібні помилки виправляє сама, невідомі імена знаходить усі одразу.
// Запуск ловить лише те, до чого дійшло діло; тут переглядається весь код, навіть гілки, що спрацюють через годину гри.
#include "../voltix.h"
#include "../system/board.h"
#if HAS_PSRAM
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lobject.h>
#include <lstate.h>
#include <lopcodes.h>
#include <ldebug.h>
}

// ── Звички інших мов ─────────────────────────────────────────────────────────
// x += 1 → x = x + (1); != → ~=; && || ! → and or not; null → nil; // на початку рядка → --. Рядки й коментарі не чіпаємо.
static bool idc(char c) { return isalnum((uint8_t)c) || c == '_'; }
static bool wordAt(const char* s, const char* p, const char* w) { size_t n = strlen(w); return !strncmp(p, w, n) && !idc(p[n]) && (p == s || !idc(p[-1])); }
static const char* skipStr(const char* p) { char q = *p++; while (*p && *p != q && *p != '\n') { if (*p == '\\' && p[1]) p++; p++; } return *p ? p + 1 : p; }
static const char* skipLong(const char* p) { const char* e = strstr(p, "]]"); return e ? e + 2 : p + strlen(p); }
char* luaFixSyntax(const char* s) {                          // новий текст (free) або nullptr, якщо міняти нічого
  const size_t cap = strlen(s) * 2 + 64; char* o = (char*)bigAlloc(cap); if (!o) return nullptr; size_t n = 0, ln = 0; int fixes = 0;      // ln — початок рядка у виході
  auto put = [&](const char* a, size_t k) { if (n + k < cap - 1) { memcpy(o + n, a, k); n += k; } };
  for (const char* p = s; *p && n < cap - 200;) {
    const char* e = nullptr;
    if (p[0] == '-' && p[1] == '-' && strchr("\r\n; ", p[2] ? p[2] : '\n') && !p[2 + strspn(p + 2, " ;\r")] + (p[2 + strspn(p + 2, " ;\r")] == '\n')) {      // «i--» окремим рядком: у Lua це було б ім'я з порожнім коментарем
      size_t b = ln; while (b < n && o[b] == ' ') b++; bool name = b < n && !isdigit((uint8_t)o[b]); for (size_t i = b; i < n; i++) name &= idc(o[i]) || o[i] == '.'; char v[40]; const size_t k = n - b;
      static const char* const KW[] = {"do", "then", "else", "end", "repeat", "return", "break"}; if (name && k < sizeof v) { memcpy(v, o + b, k); v[k] = 0; for (const char* w : KW) name &= strcmp(w, v) != 0; if (name) { put(" = ", 3); put(v, k); put(" - 1", 4); p += 2; fixes++; continue; } }
    }
    if (p[0] == '-' && p[1] == '-') { e = !strncmp(p + 2, "[[", 2) ? skipLong(p) : p + strcspn(p, "\n"); }
    else if (*p == '"' || *p == '\'') e = skipStr(p);
    else if (p[0] == '[' && p[1] == '[') e = skipLong(p);
    if (e) { put(p, e - p); p = e; if (!*p) break; continue; }
    if (*p == '\n') { put(p++, 1); ln = n; continue; }
    if (p[0] == '/' && p[1] == '/') { bool first = true; for (size_t i = ln; i < n; i++) first &= o[i] == ' ' || o[i] == '\t'; if (first) { put("--", 2); p += 2; fixes++; e = p + strcspn(p, "\n"); put(p, e - p); p = e; continue; } }
    if (p[0] == '!' && p[1] == '=') { put("~=", 2); p += 2; fixes++; continue; }
    if (p[0] == '!') { put(" not ", 5); p++; fixes++; continue; }
    if (p[0] == '&' && p[1] == '&') { put(" and ", 5); p += 2; fixes++; continue; }
    if (p[0] == '|' && p[1] == '|') { put(" or ", 4); p += 2; fixes++; continue; }
    if (*p == 'n' && wordAt(s, p, "null")) { put("nil", 3); p += 4; fixes++; continue; }
    const int k = strchr("+-*/%", *p) && p[1] == '=' && p[2] != '=' ? 2 : !strncmp(p, "..=", 3) ? 3 : p[0] == '+' && p[1] == '+' ? 1 : 0;
    if (k) {
      size_t b = n; while (b > ln && o[b - 1] == ' ') b--; size_t end = b; int d = 0;      // ліва частина: ім'я з крапками та індексами
      while (b > ln) { char c = o[b - 1]; if (c == ']') d++; else if (c == '[') d--; else if (!d && !idc(c) && c != '.') break; b--; }
      if (end > b && end - b < 80) {
        char lhs[81]; memcpy(lhs, o + b, end - b); lhs[end - b] = 0; n = end; put(" = ", 3); put(lhs, end - b); fixes++;
        if (k == 1) { put(" + 1", 4); p += 2; continue; }
        put(" ", 1); put(p, k - 1); put(" (", 2); p += k; while (*p == ' ') p++; const char* a = p; d = 0;
        while (*p && *p != '\n' && *p != ';' && !(p[0] == '-' && p[1] == '-')) {
          if (*p == '"' || *p == '\'') { p = skipStr(p); continue; }
          if (strchr("([{", *p)) d++; else if (strchr(")]}", *p)) d--;
          if (!d && p > a && !idc(p[-1])) { bool stop = false; for (const char* w : {"end", "else", "elseif", "return", "if", "local"}) stop |= wordAt(s, p, w); if (stop) break; }
          p++;
        }
        const char* z = p; while (z > a && z[-1] == ' ') z--; put(a, z - a); put(")", 1); if (*p && *p != '\n' && *p != ';') put(" ", 1); continue;
      }
    }
    put(p++, 1);
  }
  o[n] = 0; if (!fixes) { free(o); return nullptr; } return o;
}

// ── Невідомі імена ───────────────────────────────────────────────────────────
struct Lint { lua_State* L; const Proto* root; char* out; size_t cap; int found; };
static const char* upName(const Proto* p, int i) { return i < p->sizeupvalues && p->upvalues[i].name ? getstr(p->upvalues[i].name) : ""; }
static bool isEnv(const Proto* p, int i) { return !strcmp(upName(p, i), "_ENV"); }
static bool assigned(const Proto* p, const char* name) {
  for (int i = 0; i < p->sizecode; i++) { Instruction c = p->code[i]; if (GET_OPCODE(c) == OP_SETTABUP && isEnv(p, GETARG_A(c)) && !strcmp(getstr(tsvalue(&p->k[GETARG_B(c)])), name)) return true; }
  for (int i = 0; i < p->sizep; i++) if (assigned(p->p[i], name)) return true; return false;
}
static void lintProto(Lint& l, const Proto* p) {
  lua_State* L = l.L;
  for (int i = 0; i < p->sizecode && l.found < 6; i++) {
    Instruction c = p->code[i]; if (GET_OPCODE(c) != OP_GETTABUP || !isEnv(p, GETARG_B(c))) continue;
    const char* g = getstr(tsvalue(&p->k[GETARG_C(c)])); char what[60] = ""; int t = lua_getglobal(L, g);
    if (t == LUA_TNIL) { if (!assigned(l.root, g)) snprintf(what, sizeof what, "'%.40s' does not exist", g); }
    else if (t == LUA_TTABLE && i + 1 < p->sizecode) {            // math.щось: чи є таке в бібліотеці
      Instruction d = p->code[i + 1]; if (GET_OPCODE(d) == OP_GETFIELD && GETARG_B(d) == GETARG_A(c) && !assigned(l.root, g)) { const char* f = getstr(tsvalue(&p->k[GETARG_C(d)])); if (lua_getfield(L, -1, f) == LUA_TNIL) snprintf(what, sizeof what, "'%.20s.%.24s' does not exist", g, f); lua_pop(L, 1); }
    }
    lua_pop(L, 1); if (!what[0] || strstr(l.out, what)) continue;
    size_t n = strlen(l.out); snprintf(l.out + n, l.cap - n, "%sline %d: %s", n ? "; " : "", luaG_getfuncline(p, i), what); l.found++;
  }
  for (int i = 0; i < p->sizep; i++) lintProto(l, p->p[i]);
}
static int lintC(lua_State* L) { Lint* l = (Lint*)lua_touserdata(L, 2); const Proto* p = clLvalue(s2v(L->ci->func.p + 1))->p; l->root = p; lintProto(*l, p); return 0; }
// Функція програми — на вершині стека; глобальні функції приставки вже зареєстровані. true — усе відоме
bool luaLint(lua_State* L, char* out, size_t n) {
  out[0] = 0; if (!lua_isfunction(L, -1) || lua_iscfunction(L, -1)) return true; Lint l = {L, nullptr, out, n, 0};
  lua_pushcfunction(L, lintC); lua_pushvalue(L, -2); lua_pushlightuserdata(L, &l); if (lua_pcall(L, 2, 0, 0) != LUA_OK) { lua_pop(L, 1); return true; } return !l.found;
}
#endif
