// Voltix — файл своєї гри чи програми (.vap): шапка, код мовою Lua і — в самому кінці — обкладинка
// ──────────────────────────────────────────────────────────────────────────────
//   --[[ GameOS app                      --[[ cover
//   name = Cave                          <1024 байти екрана 128×64, base64>
//   hint = hold A to fly                 ]]
//   about = Fly a drone through a cave
//   author = …   version = 1.0
//   type = game   needs = net
//   icon =  (16 рядків по 16 знаків: # — точка)
//   ]]
// Усе в одному файлі, тож грою можна поділитись як є. Для Lua обидва блоки — звичайні коментарі. Опис — docs/APPS.md.
#pragma once
#include <Arduino.h>
#include <FS.h>
struct VapHead { char name[25], hint[33], by[25], ver[10], about[200]; uint8_t icon[32], want; bool hasIcon; };      // want — потрібні дозволи, біти в порядку VAP_PERM
static const int VAP_PERMS = 6; extern const char* const VAP_PERM[VAP_PERMS];
void vapHead(File& f, const char* file, VapHead& h);        // читає перші 1500 байтів; без назви — назва файлу
uint32_t vapCover(const char* path, uint8_t* out);          // 128×64 у форматі екрана; своя з файлу або кадр, який приставка зняла сама. 0 — немає, інакше відбиток (міняється разом із картинкою). out можна не давати
void vapPicPath(const char* path, char* out, size_t n);     // …/data/<файл>.pic — той самий знятий кадр
size_t vapCut(char* code);                                  // викинути обкладинку з тексту: ні людині, ні ШІ читати там нічого. Повертає нову довжину
size_t vapCodeLen(const char* path);                        // скільки байтів у файлі до обкладинки
void vapCoverFrom(const char* from, const char* to);        // дописати до нового файлу обкладинку зі старого
bool vapIs(const char* path);                               // /apps/… або /games/… .vap, без жодних викрутасів у назві
