// GameOS — чужі формати файлів: PNG, JPEG, GIF → 1 біт на екран; MIDI → мелодія для бузера (лише плати з PSRAM)
// Усе читається потоком: фото на 12 Мп показується, хоча пам'яті на нього не вистачило б і близько.
#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include "../config.h"
#if HAS_PSRAM
struct MediaPic { int w = 0, h = 0; uint8_t* bits = nullptr; };       // рядки XBM, пам'ять звільняє free()
bool mediaLoadImage(const char* path, MediaPic& out, char* err, size_t en);   // .png .jpg .jpeg

struct GifInfo { int w, h; uint32_t frames; bool loop; };
bool gifOpen(const char* path, char* err, size_t en);
void gifClose();
const uint8_t* gifFrame(int& w, int& h, bool paused);                 // поточний кадр (XBM); наступний розкодовується потроху, щоб інтерфейс не смикався
uint32_t gifIndex();                                                  // номер кадру

struct MidiNote { uint16_t f, ms; };
int midiLoad(const char* path, MidiNote*& notes);                     // скільки нот і пауз; 0 — не вийшло. free(notes)
#endif
