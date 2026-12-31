// Voltix — тривимірний рушій з буфером глибини для великих ігор (рибалка, паркур, шахеди)
// ──────────────────────────────────────────────────────────────────────────────
// Кадр: r3::begin() → camera() → box/mesh/limb/tri… → floor() і sky() (лише незайняті точки) → show().
// Кожна точка пам'ятає глибину, сірий тон (32 рівні) і номер поверхні (0–7). show() перетворює тони на візерунок Баєра,
// а на межі різних поверхонь кладе контрастну лінію — форма читається навіть на однотонному екрані 128×64.
// Осі: x — праворуч, y — вгору, z — уперед; yaw 0 дивиться вздовж +z і росте праворуч. Поверхня 0 — без контурів (земля, вода).
#pragma once
#include "engine.h"
// Бібліотечні floorf, ceilf і fmodf на ESP32 — повільні функції, а тут вони в кожній точці екрана. У файлах 3D-ігор замість них — ці (|x| < 2·10⁹)
inline float r3Floor(float x) { const float i = (float)(int32_t)x; return i > x ? i - 1 : i; }
inline float r3Ceil(float x) { const float i = (float)(int32_t)x; return i < x ? i + 1 : i; }
inline float r3Mod(float a, float b) { return a - b * (float)(int32_t)(a / b); }
#define floorf r3Floor
#define ceilf r3Ceil
#define fmodf r3Mod
struct V3 { float x, y, z; };
inline V3 operator+(const V3& a, const V3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(const V3& a, const V3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(const V3& a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float len(const V3& a) { return sqrtf(dot(a, a)); }
inline V3 mix(const V3& a, const V3& b, float k) { return a + (b - a) * k; }
struct M3 { float m[9]; V3 operator*(const V3& v) const { return {m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z, m[6] * v.x + m[7] * v.y + m[8] * v.z}; } };
struct Face3 { uint8_t a, b, c, tone, id; };

namespace r3 {
bool open();                                                  // пам'ять під буфери (24 КБ); false — бракує
void close();
void light(V3 dir, float ambient, float diffuse);             // dir — куди світить сонце; яскравість = тон × (ambient + diffuse · кут)
void fog(float from, float to, uint8_t tone);                 // далі за from предмети поступово стають кольору tone
void camera(V3 at, float yaw, float pitch, float roll = 0, float zoom = 75);
void begin();
void tri(const V3& a, const V3& b, const V3& c, int tone, uint8_t id, bool lit = true);      // видно з обох боків
void quad(const V3& a, const V3& b, const V3& c, const V3& d, int tone, uint8_t id, bool lit = true);
void box(const V3& c, const V3& half, float yaw, int tone, uint8_t id = 1);                  // ids: id, id+1, id+2 — верх, боки, перед
void mesh(const int8_t* v, int nv, const Face3* f, int nf, const V3& at, const M3& r, float scale, int addTone = 0);
void limb(const V3& a, const V3& b, float ra, float rb, int tone, uint8_t id);               // граненa «паличка»: рука, нога, стовбур
void ball(const V3& c, float r, int tone, uint8_t id);        // куля — завжди кругла
void line(const V3& a, const V3& b, int tone);                // тонка лінія з перевіркою глибини (tone 0…255)
void dot(const V3& p, int size, int tone);
bool project(const V3& p, float& x, float& y, float& z);      // false — за спиною
bool visible(const V3& p);                                    // чи не затуляє щось цю точку
void floor(float y, uint8_t (*tone)(float x, float z, float dist), uint8_t id = 0);
void sky(uint8_t (*tone)(const V3& dir));
// Те саме рядками — у кілька разів швидше: спільне для рядка рахується раз. Лише для камери без нахилу набік (roll = 0).
// Рядок підлоги: n точок від (x, z) з кроком (dx, dz), усі на відстані dist; рядок неба: напрямки d, d + step, …
void floorRows(float y, void (*row)(float x, float z, float dx, float dz, float dist, int n, uint8_t* tone), uint8_t id = 0);
void skyRows(void (*row)(V3 d, const V3& step, int n, uint8_t* tone));
void show(bool edges = true);                                 // → буфер екрана; далі можна писати текст
M3 rot(float yaw, float pitch, float roll);
float hash(int x, int y);                                     // 0…1, однаково для тих самих чисел
float noise(float x, float y);                                // плавний шум 0…1
}
