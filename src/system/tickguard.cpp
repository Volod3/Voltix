// GameOS — сторож системного годинника (Ultra)
// ──────────────────────────────────────────────────────────────────────────────
// Час у FreeRTOS рахують переривання таймера, по одному на ядро. Траплялося, що під заставкою ядро 0 переставало їх отримувати:
// за 300 мс спрацьовував апаратний сторож і приставка перезапускалась. Тут ядро 1 стежить за годинником ядра 0 і, якщо той
// замовк, оживляє його саме: будить ядро, далі заново заводить таймер. Пропущені такти система надолужує сама.
#include "../voltix.h"
#include "tickguard.h"
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include <esp_freertos_hooks.h>
#include <esp_private/crosscore_int.h>
#include <soc/systimer_struct.h>
#include <soc/systimer_reg.h>

static DRAM_ATTR volatile uint32_t beat = 0;
static DRAM_ATTR uint32_t last = 0, quiet = 0; static DRAM_ATTR uint8_t stage = 0;
DRAM_ATTR TickLoss tickLoss = {};

static uint32_t IRAM_ATTR unitNow() { SYSTIMER.unit_op[1].timer_unit_update = 1; for (int i = 0; i < 200 && !SYSTIMER.unit_op[1].timer_unit_value_valid; i++) {} return SYSTIMER.unit_val[1].lo.val; }

static void IRAM_ATTR tick0() { beat++; }
static void IRAM_ATTR tick1() {
  const uint32_t b = beat;
  if (b != last) {
    if (stage) { tickLoss.n++; tickLoss.by[stage]++; if (quiet > tickLoss.worst) tickLoss.worst = quiet; }
    last = b; quiet = 0; stage = 0; return;
  }
  quiet++;
  if (quiet == 30) {
    uint32_t* r = tickLoss.reg;
    r[0] = SYSTIMER.conf.val; r[1] = SYSTIMER.target_conf[0].val; r[2] = SYSTIMER.int_ena.val; r[3] = SYSTIMER.int_raw.val; r[4] = SYSTIMER.int_st.val;
    r[5] = unitNow(); r[6] = REG_READ(SYSTIMER_REAL_TARGET0_LO_REG); r[7] = REG_READ(SYSTIMER_REAL_TARGET1_LO_REG);
    stage = 1; esp_crosscore_int_send_yield(0);
  } else if (quiet == 60) { stage = 2; SYSTIMER.int_clr.val = 1; }
  else if (quiet == 90) {
    stage = 3; tickLoss.reg[8] = SYSTIMER.int_raw.val; tickLoss.reg[9] = REG_READ(SYSTIMER_REAL_TARGET0_LO_REG);
    SYSTIMER.conf.val &= ~(1u << 24); SYSTIMER.target_conf[0].target_period_mode = 0; SYSTIMER.comp_load[0].val = 1;
    SYSTIMER.target_conf[0].target_period_mode = 1; SYSTIMER.conf.val |= 1u << 24; SYSTIMER.int_ena.val |= 1;
  }
}
void tickGuardBegin() { esp_register_freertos_tick_hook_for_cpu(tick0, 0); esp_register_freertos_tick_hook_for_cpu(tick1, 1); }
void tickGuardTest(int how) { if (how == 1) SYSTIMER.conf.val &= ~(1u << 24); else if (how == 2) SYSTIMER.int_ena.val &= ~1u; }      // перевірка: загубити такт навмисно
void tickGuardShow() {
  Serial.printf("tick guard: core 0 went silent %u times, longest %u ms, revived by nudge %u, clear %u, re-arm %u\n", (unsigned)tickLoss.n, (unsigned)tickLoss.worst, (unsigned)tickLoss.by[1], (unsigned)tickLoss.by[2], (unsigned)tickLoss.by[3]);
  if (tickLoss.n) { Serial.print("  last state"); for (uint32_t x : tickLoss.reg) Serial.printf(" %08x", (unsigned)x); Serial.println(); }
}
#else
void tickGuardBegin() {}
void tickGuardTest(int) {}
void tickGuardShow() {}
#endif
