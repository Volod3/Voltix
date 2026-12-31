// GameOS — буфер обміну: файли, текст і готові фрази
#pragma once
#include <Arduino.h>

void clipSetText(const char* s);                               // пам'ятає останні кілька текстів, і після перезапуску теж
const char* clipText();                                        // "" — порожньо
int  clipCount();                                              // скільки текстів у пам'яті буфера; 0 — найновіший
bool clipPeek(int i, char* out, size_t n);                     // початок тексту для списку
void clipPick(int i);                                          // зробити його найновішим
void clipForget();
void clipSetFile(const char* path, bool move);
const char* clipFile();                                        // повний шлях або ""
bool clipFileMoves();
bool clipPasteFile(const char* folder);                        // вставити в теку: смужка поступу, B — скасувати; зайняте ім'я → «name 2.txt»
bool fileCopy(const char* from, const char* to);               // файл або тека з усім вмістом

// Заготовки — рядки файлу /templates.txt (його можна правити в Files → Edit)
int clipTemplates(const char*** out);
void clipTemplatesFree();
bool fileDelete(const char* p);           // файл або тека з усім умістом
uint32_t fileTreeSize(const char* p);
