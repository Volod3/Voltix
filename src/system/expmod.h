// GameOS — модулі на роз'ємі EXP: гіроскоп і радіоприймач (лише Ultra)
// ──────────────────────────────────────────────────────────────────────────────
// Обидва апаратні SPI зайняті (диск і Pro Micro), обидва I2C теж (екран і вимірювач струму),
// тому тут маленькі програмні шини. Нічого не вмикається саме: модуль шукаємо, коли відкрили екран.
//
// Звичайні контакти (людина може пересунути дроти в Modules, а контакт звуку модулі обходять самі — modpins.h):
//   MPU6050   SDA → EXP4   SCL → EXP5        (або разом з екраном: GPIO 8 і 9)
//   nRF24L01  SCK → EXP1   CE → EXP2   MISO → EXP3   MOSI → EXP4   CSN → EXP5
//   CC1101    SCK → EXP1               MISO → EXP3   MOSI → EXP4   CSN → EXP5
// Живлення всім — 3.3 В. Радіо працює лише на прийом: показує, де в ефірі є сигнал.
#pragma once
#include <Arduino.h>
#include "../config.h"

struct ImuData { float ax, ay, az, gx, gy, gz; };   // g і градуси за секунду
bool imuBegin();                                    // шукає датчик; false — не під'єднаний
bool imuRead(ImuData& d);
void imuEnd();                                      // звільнити EXP4 і EXP5

// Нахил так, як його бачить людина, хоч би як припаяли датчик: x — праворуч, y — до себе (≈ −1…1). «Рівно» — те, як тримали під час tiltZero()
bool tiltStart();                                   // увімкнути; першого разу просить нахилити праворуч. false — датчика немає або передумали
bool tiltZero();
bool tiltRead(float& x, float& y, float* spin = nullptr);      // spin — як швидко крутять, °/с
bool imuHere(bool look = false);                      // чи під'єднано гіроскоп: look — перевірити зараз (≈1 мс), інакше — що бачили востаннє

enum RadioKind : uint8_t { RADIO_NONE, RADIO_NRF24, RADIO_CC1101 };
#if defined(BOARD_ULTRA)
RadioKind radioBegin();
void radioEnd();
bool radioCarrier(int ch);                          // nRF24: чи є сигнал на каналі 2400+ch МГц
int  radioRssi(uint32_t hz);                        // CC1101: рівень на частоті, дБм
#endif
