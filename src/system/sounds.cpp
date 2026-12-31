// Voltix — звуки системи та ігор
// Усі функції лише ставлять ноти в чергу фонової аудіозадачі (system/audio.cpp),
// тож жодна з них не зупиняє інтерфейс чи гру.
#include "../voltix.h"

// ── Базові звуки ─────────────────────────────────────────────────────────────
void _menuBeep(uint16_t freq, uint8_t vol, uint8_t ms) { (void)vol; audioTone(freq, ms); }
void menuNavBeep()    { audioEvent(SND_NAV); }
void menuSelectBeep() { audioEvent(SND_SELECT); }
void menuBackBeep()   { audioEvent(SND_BACK); }
void buzTone(uint16_t freq, uint16_t ms) { audioTone(freq, ms); }
void buzOff() {
  audioHold(0);
#if HAS_PSRAM
  if (audioMusicOn()) return;                // пісня у фоні — не чужий звук: екран гасне, а вона грає
#endif
  audioStop();
}
void buzToneRaw(uint16_t freq) { audioHold(freq); }

// ── Snake ─────────────────────────────────────────────────────────────────────
void sndSnakeEat()   { buzTone(1047,7); buzTone(1319,10); }
void sndSnakeDie()   { buzTone(330,60); audioRest(40); buzTone(220,80); audioRest(40); buzTone(147,150); }
void sndSnakeWin()   { buzTone(784,30); audioRest(15); buzTone(988,30); audioRest(15); buzTone(1175,30); audioRest(15); buzTone(1568,80); }
void sndSnakeStart() { buzTone(523,20); audioRest(10); buzTone(784,30); }
void sndSnakeTurn()  { buzTone(1600,5); }
// ── Pong ──────────────────────────────────────────────────────────────────────
void sndPongWall()   { buzTone(440,8); }
void sndPongPaddle() { buzTone(880,6); }
void sndPongScore()  { buzTone(659,20); audioRest(15); buzTone(784,20); audioRest(15); buzTone(1047,40); }
void sndPongLose()   { buzTone(400,30); audioRest(20); buzTone(300,40); audioRest(20); buzTone(200,80); }
void sndPongStart()  { buzTone(523,15); audioRest(8); buzTone(659,15); audioRest(8); buzTone(784,25); }
// ── Space Invaders ────────────────────────────────────────────────────────────
void sndSpaceShoot() { buzTone(1800,5); buzTone(1200,4); }
void sndSpaceKill()  { buzTone(523,8); buzTone(392,10); buzTone(262,12); }
void sndSpaceHit()   { buzTone(200,30); audioRest(20); buzTone(150,50); }
void sndSpaceBreak() { buzTone(330,20); audioRest(15); buzTone(220,30); }
void sndSpaceLevel() { buzTone(784,25); audioRest(12); buzTone(988,25); audioRest(12); buzTone(1175,25); audioRest(12); buzTone(1568,50); }
void sndSpaceStart() { buzTone(440,15); audioRest(8); buzTone(554,15); audioRest(8); buzTone(659,25); }
void sndSpaceOver()  { buzTone(440,50); audioRest(30); buzTone(330,70); audioRest(30); buzTone(220,100); audioRest(30); buzTone(147,150); }
// ── Arkanoid ──────────────────────────────────────────────────────────────────
void sndArkBrick()   { buzTone(1200,5); }
void sndArkBreak()   { buzTone(1047,7); buzTone(1319,8); }
void sndArkPaddle()  { buzTone(660,6); }
void sndArkWall()    { buzTone(494,5); }
void sndArkLose()    { buzTone(350,40); audioRest(25); buzTone(250,60); audioRest(25); buzTone(175,100); }
void sndArkWin()     { buzTone(784,20); audioRest(10); buzTone(988,20); audioRest(10); buzTone(1175,20); audioRest(10); buzTone(1397,20); audioRest(10); buzTone(1568,60); }
void sndArkPowerup() { buzTone(1047,10); audioRest(5); buzTone(1319,10); audioRest(5); buzTone(1568,15); }
void sndArkPause()   { buzTone(660,12); audioRest(6); buzTone(523,15); }
void sndArkStart()   { buzTone(523,18); audioRest(8); buzTone(659,18); audioRest(8); buzTone(784,30); }
// ── Калькулятор ───────────────────────────────────────────────────────────────
void sndCalcKey()    { _menuBeep(1400,60,8); }
void sndCalcOp()     { _menuBeep(1000,90,12); }
void sndCalcEqual()  { buzTone(880,15); audioRest(8); buzTone(1047,20); }
void sndCalcError()  { buzTone(220,40); audioRest(20); buzTone(165,60); }
void sndCalcClear()  { _menuBeep(600,70,10); }
// ── Таймер ────────────────────────────────────────────────────────────────────
void sndTimerStart() { buzTone(659,15); audioRest(8); buzTone(880,20); }
void sndTimerAlarm() {
  for(int i=0;i<3;i++) { buzTone(1047,80); audioRest(40); buzTone(784,80); audioRest(40); }
  buzTone(1047,150);
}
void sndTimerTick()  { buzTone(880,5); }
// ── Секундомір ────────────────────────────────────────────────────────────────
void sndSwStart()    { buzTone(784,15); audioRest(8); buzTone(1047,20); }
void sndSwStop()     { buzTone(1047,12); audioRest(8); buzTone(784,12); }
void sndSwReset()    { _menuBeep(523,80,15); }
// ── Ліхтарик ─────────────────────────────────────────────────────────────────
void sndFlashOn()    { buzTone(1320,12); audioRest(6); buzTone(1568,15); }
void sndFlashOff()   { buzTone(1568,10); audioRest(6); buzTone(1047,12); }
// ── Акумулятор ────────────────────────────────────────────────────────────────
void sndBatLow()     { buzTone(330,50); audioRest(30); buzTone(262,80); }
void sndBatFull()    { buzTone(784,20); audioRest(10); buzTone(1047,30); }
