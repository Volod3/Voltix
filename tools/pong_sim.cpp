// Тисячі партій у Pong без приставки: чи чесні рівні бота і чи правдоподібно він програє.
//   g++ -O2 -std=gnu++17 -o /tmp/pong_sim tools/pong_sim.cpp && /tmp/pong_sim [партій=3000]
// Гравець-людина тут — та сама «зорова» модель із людськими числами: реакція 0.22 с, кнопки дають лише повну швидкість 95 px/с.
#include <stdio.h>
#include <stdlib.h>
long random(long n) { return n > 0 ? rand() % n : 0; }
#include "../src/games/pong_bot.h"
static const float W = 128, H = 64, PH = 14, PW = 3, LX = 3, RX = 122, R = 2, DT = 1.0f / 120; static const int WIN = 7;
static float U() { return PongBot::rnd(); }
// Попередній бот — щоб порівняти
struct Old { float maxv; int react; float err, lapse, ease; }; static const Old OLD[4] = {{30, 420, 12, 0.22f, 0.12f}, {46, 280, 8, 0.10f, 0.06f}, {68, 170, 5, 0.04f, 0}, {92, 110, 2.5f, 0, 0}};
struct Stat { int games = 0, won = 0, lost = 0, chase = 0, still = 0, wrong = 0; double miss = 0, rally = 0; long pts = 0; };
static void play(int diff, bool oldBot, Stat& st, float skill) {
  int s1 = 0, s2 = 0; PongBot bot, man; const PongBot::Level HUMAN = {95, 2600, 0.22f / skill, 6.5f / skill, 0.13f / skill, 0.03f}; const float lph = diff ? PH : 18;
  while (s1 < WIN && s2 < WIN) {
    PongBot::Ball b = {W / 2, H / 2, 0, 0}; float spd = 70, p1 = (H - lph) / 2, p2 = (H - PH) / 2, p2v = 0, a = U() * 0.61f, err = 0, wake = 0, t = 0; int hits = 0; const int dir = (s1 + s2) & 1 ? 1 : -1;
    b.vx = cosf(a) * spd * dir; b.vy = sinf(a) * spd; bot.reset(H); man.reset(H); bot.rally = man.rally = 0;
    for (;; t += DT) {
      const float before = p2;
      if (oldBot) {
        const Old& l = OLD[diff]; const float sl = 1 + l.ease * (s2 > s1 ? s2 - s1 : 0), mv = l.maxv / sl; const float target = b.vx > 0 && t > wake ? PongBot::flight(b.y, b.vy, (RX - b.x) / b.vx, R, H, false) + err - PH / 2 : (H - PH) / 2;
        float w = (target - p2) * 8; w = w > mv ? mv : w < -mv ? -mv : w; p2v += (w - p2v) * 0.1f; p2 += p2v * DT; p2 = p2 < 0 ? 0 : p2 > H - PH ? H - PH : p2;
      } else p2 = bot.step(DT, b, p2, PH, RX, H, R, PongBot::level(diff), s2 - s1);
      PongBot::Ball m = {W - b.x, b.y, -b.vx, b.vy}; p1 = man.step(DT, m, p1, lph, W - LX - PW, H, R, HUMAN, 0);
      b.x += b.vx * DT; b.y += b.vy * DT; if (b.y < R) { b.y = R; b.vy = fabsf(b.vy); } if (b.y > H - 1 - R) { b.y = H - 1 - R; b.vy = -fabsf(b.vy); }
      auto hit = [&](float py, float ph, bool left) { float rel = (b.y - py - ph / 2) / (ph / 2); rel = rel < -1 ? -1 : rel > 1 ? 1 : rel; spd = fminf(spd * 1.06f, 165); const float q = rel * 0.95f; b.vx = cosf(q) * spd * (left ? 1 : -1); b.vy = sinf(q) * spd; b.x = left ? LX + PW + R : RX - R; hits++; bot.hit(); man.hit();
        if (left) { const Old& l = OLD[diff]; const float sl = 1 + l.ease * (s2 > s1 ? s2 - s1 : 0); wake = t + l.react * sl / 1000; err = U() * l.err * (spd / 90) * sl; if (random(1000) < l.lapse * sl * 1000) err += random(2) ? 14 : -14; } };
      if (b.vx < 0 && b.x - R <= LX + PW && b.x > LX - 2 && b.y >= p1 - R && b.y <= p1 + lph + R) hit(p1, lph, true);
      if (b.vx > 0 && b.x + R >= RX) {
        if (b.x < RX + PW + 2 && b.y >= p2 - R && b.y <= p2 + PH + R) hit(p2, PH, false);
        else { const float gap = b.y < p2 ? p2 - b.y - R : b.y - p2 - PH - R, vy = (p2 - before) / DT; const bool toward = b.y < p2 ? vy < -6 : vy > 6; st.lost++; st.miss += gap; st.rally += hits; if (toward) st.chase++; else if (fabsf(vy) < 6) st.still++; else st.wrong++; s1++; bot.scored(false); break; }
      }
      if (b.x < -4) { s2++; bot.scored(true); break; } if (t > 90) break;
    }
    st.pts++;
  }
  st.games++; st.won += s1 > s2;
}
int main(int c, char** v) {
  const int N = c > 1 ? atoi(v[1]) : 3000; static const char* const NM[4] = {"Easy", "Normal", "Hard", "Insane"};
  for (int o = 1; o >= 0; o--) { printf(o ? "── старий бот ──\n" : "── новий бот ──\n");
    for (int d = 0; d < 4; d++) { Stat s[3]; const float SK[3] = {0.75f, 1, 1.4f}; for (int k = 0; k < 3; k++) { srand(7); for (int i = 0; i < N; i++) play(d, o, s[k], SK[k]); } Stat m = s[1]; if (!m.lost) m.lost = 1;
      printf("%-7s гравець виграє: слабкий %2d%%  звичайний %2d%%  вправний %2d%% | бот пропускає: біг до м'яча %2d%%, стояв %2d%%, біг геть %2d%%, не дістав %.1f px, ударів у розіграші %.1f\n", NM[d], s[0].won * 100 / N, m.won * 100 / N, s[2].won * 100 / N, m.chase * 100 / m.lost, m.still * 100 / m.lost, m.wrong * 100 / m.lost, m.miss / m.lost, m.rally / m.lost); } }
}
