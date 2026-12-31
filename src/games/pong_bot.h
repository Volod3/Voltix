// GameOS — суперник у Pong
// ──────────────────────────────────────────────────────────────────────────────
// Грає «очима», як людина: бачить м'яч із запізненням, місце прильоту вгадує приблизно і уточнює, поки м'яч наближається,
// інколи не враховує відскок від стінки, а потім кидається навздогін. Що довший розіграш, то більше втомлюється.
// Тому програє так, як програють люди: не встиг на піввідстані ракетки, а не «став не там і дивиться».
// Не залежить від заліза: tools/pong_sim.cpp ганяє цей самий код у тисячах партій і добирає рівні.
#pragma once
#include <math.h>
#include <stdint.h>

struct PongBot {
  struct Level { float speed, accel, see, blur, trick, tired; };      // px/с, px/с², запізнення (с), похибка (px), шанс не дочитати відскок, втома за кожен удар розіграшу
  static const Level& level(int i) {
    static const Level L[4] = {{42, 440, 0.17f, 13.8f, 0.17f, 0.026f}, {61, 900, 0.165f, 14.4f, 0.13f, 0.017f}, {79, 1000, 0.13f, 13.6f, 0.13f, 0.016f}, {95, 950, 0.105f, 12.3f, 0.08f, 0.018f}};      // середній гравець виграє 99, 73, 39 і 10 партій зі ста
    return L[i & 3];
  }
  struct Ball { float x, y, vx, vy; };
  static const int N = 64; Ball past[N]; int at = 0;          // що було на полі останні пів секунди
  float v = 0, guess = 32, bias = 0, grip = 0, wander = 0, think = 0, stun = 0; int rally = 0; bool misread = false, coming = false; float cheer = 0;

  static float rnd() { extern long random(long); return random(2001) / 1000.0f - 1; }      // -1..1
  void reset(float h) { for (Ball& b : past) b = {64, h / 2, 0, 0}; v = 0; guess = h / 2; rally = 0; stun = cheer = 0; coming = misread = false; bias = wander = 0; think = 0; }
  void scored(bool byBot) { rally = 0; if (byBot) cheer = 0.45f; else stun = 0.35f; }      // пропустив — на мить завмер, забив — підстрибнув
  void hit() { rally++; }

  // Де м'яч перетне лінію за t секунд: з відбиттями чи (не дочитав) без них
  static float flight(float y, float vy, float t, float r, float h, bool straight) {
    y += vy * t; const float lo = r, hi = h - r; if (straight) return y < lo ? lo : y > hi ? hi : y;
    const float s = hi - lo; y = fmodf(y - lo, 2 * s); if (y < 0) y += 2 * s; return lo + (y > s ? 2 * s - y : y);
  }

  // dt — крок фізики; p — верх ракетки бота, ph — її висота, lx — її лінія, h — висота поля; lead — на скільки очок бот попереду
  float step(float dt, const Ball& now, float p, float ph, float lx, float h, float r, const Level& L, int lead) {
    past[at = (at + 1) % N] = now;
    const float weary = 1 + L.tired * rally + (lead > 0 ? 0.05f * lead : 0);      // попереду — грає розслабленіше
    int back = (int)(L.see * weary / dt); if (back > N - 1) back = N - 1; const Ball& b = past[(at - back + N) % N];
    if (stun > 0) { stun -= dt; v *= 0.9f; return p + v * dt; }
    if (b.vx > 0 && !coming) { misread = fabsf(rnd()) < L.trick * weary && fabsf(b.vy) > 12; bias = (rnd() + rnd()) * 0.5f; grip = rnd() * ph * 0.24f; think = 0; }      // новий удар суперника: нове перше враження
    coming = b.vx > 0;
    if ((think -= dt) <= 0) {
      think = 0.085f + 0.03f * rnd();
      if (!coming) { wander += rnd() * 2.5f - wander * 0.35f; guess = h / 2 + (b.y - h / 2) * 0.22f + wander; }      // м'яч летить геть — трохи стежить за ним поглядом
      else {
        const float t = fmaxf(0, (lx - b.x) / fmaxf(b.vx, 1)); float y = flight(b.y, b.vy, t, r, h, misread);
        if (misread && ((b.vy > 0 && b.y > h - r - 9) || (b.vy < 0 && b.y < r + 9))) misread = false;      // побачив, що м'яч таки відбивається
        bias += rnd() * 0.18f; const float far = t > 0.95f ? 1 : t / 0.95f < 0.32f ? 0.32f : t / 0.95f;      // що далі м'яч, то грубіша здогадка
        guess = y + bias * L.blur * weary * far + grip;
      }
    }
    const float d = guess - ph / 2 - p; float want = fabsf(d) < 1.1f ? 0 : d * (coming ? 9 : 4); const float top = coming ? L.speed : L.speed * 0.6f;
    if (cheer > 0) { cheer -= dt; want = sinf(cheer * 28) * 40; }
    want = want > top ? top : want < -top ? -top : want; const float dv = want - v, lim = L.accel * dt; v += dv > lim ? lim : dv < -lim ? -lim : dv;
    p += v * dt; if (p < 0) { p = 0; v = 0; } if (p > h - ph) { p = h - ph; v = 0; } return p;
  }
};
