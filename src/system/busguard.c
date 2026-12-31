// Voltix — сторож шини екрана
// Обробник переривання I2C від виробника чипа (ESP-IDF 4.4, i2c.c) не скидає сигнал, якщо той прийшов, коли передачі вже немає: контакт
// дротика здригнувся, екран на мить просів. Тоді обробник викликається без кінця, ядро більше нічого не робить, і через 15 секунд приставка
// перезапускається — без жодного слова про помилку. Тут рахуємо виклики поспіль, що нічого не зробили, і гасимо такий сигнал самі.
// Підключається через -Wl,--wrap (platformio.ini).
// Файл мовою C: заголовок виробника (i2c_ll.h) не збирається як C++.
#if defined(ESP_PLATFORM)
#include <esp_attr.h>
#include <freertos/FreeRTOS.h>
#include <hal/i2c_hal.h>
#include <hal/i2c_ll.h>
#include <soc/i2c_reg.h>
void __real_i2c_hal_get_intsts_mask(i2c_hal_context_t* h, uint32_t* m);
void __real_i2c_hal_master_handle_tx_event(i2c_hal_context_t* h, i2c_intr_event_t* e);
void __real_i2c_hal_master_handle_rx_event(i2c_hal_context_t* h, i2c_intr_event_t* e);
static DRAM_ATTR volatile uint8_t vain[2]; DRAM_ATTR volatile uint16_t busStuck = 0, busNack = 0, busLost = 0, busSlow = 0; DRAM_ATTR volatile uint8_t busCore = 9;      // лічильники показує команда mem
static inline __attribute__((always_inline)) int port(const i2c_hal_context_t* h) { return h->dev == &I2C0 ? 0 : 1; }
void IRAM_ATTR __wrap_i2c_hal_get_intsts_mask(i2c_hal_context_t* h, uint32_t* m) {
  __real_i2c_hal_get_intsts_mask(h, m); const int k = port(h); busCore = xPortGetCoreID(); if (!*m) return;
  if (++vain[k] < 4) return;
  i2c_ll_disable_intr_mask(h->dev, 0xFFFFFFFF); i2c_ll_clr_intsts_mask(h->dev, 0xFFFFFFFF); vain[k] = 0; busStuck++; *m = 0;      // передача закінчиться помилкою, драйвер почне її з початку
}
static inline __attribute__((always_inline)) void seen(int k, i2c_intr_event_t e) {
  if (e < I2C_INTR_EVENT_ARBIT_LOST || e > I2C_INTR_EVENT_TRANS_DONE) return; vain[k] = 0;
  if (e == I2C_INTR_EVENT_NACK) busNack++; else if (e == I2C_INTR_EVENT_ARBIT_LOST) busLost++; else if (e == I2C_INTR_EVENT_TOUT) busSlow++;
}
void IRAM_ATTR __wrap_i2c_hal_master_handle_tx_event(i2c_hal_context_t* h, i2c_intr_event_t* e) { __real_i2c_hal_master_handle_tx_event(h, e); seen(port(h), *e); }
void IRAM_ATTR __wrap_i2c_hal_master_handle_rx_event(i2c_hal_context_t* h, i2c_intr_event_t* e) { __real_i2c_hal_master_handle_rx_event(h, e); seen(port(h), *e); }
#if defined(BOARD_ULTRA)
void busJam(void) { i2c_ll_enable_intr_mask(&I2C0, I2C_TXFIFO_WM_INT_ENA_M); }      // навмисно влаштувати таке застрягання (команда busjam): перевірка, що сторож працює
#endif
#endif
