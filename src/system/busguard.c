// Voltix — сторож шини екрана (перша приставка, ESP32; в Ultra шина своя — i2cbus.c)
// Обробник переривання I2C від виробника чипа (ESP-IDF 4.4, i2c.c) не скидає сигнал, якщо той прийшов, коли передачі вже немає: контакт
// дротика здригнувся, екран на мить просів. Тоді обробник викликається без кінця, ядро більше нічого не робить, і через 15 секунд приставка
// перезапускається — без жодного слова про помилку. Тут рахуємо виклики поспіль, що нічого не зробили, і гасимо такий сигнал самі.
// Підключається через -Wl,--wrap (platformio.ini).
// Файл мовою C: заголовок виробника (i2c_ll.h) не збирається як C++.
#if defined(ESP_PLATFORM) && !defined(BOARD_ULTRA)
#include <esp_attr.h>
#include <driver/i2c.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <hal/i2c_hal.h>
#include <hal/i2c_ll.h>
#include <soc/i2c_reg.h>
void __real_i2c_hal_get_intsts_mask(i2c_hal_context_t* h, uint32_t* m);
void __real_i2c_hal_master_handle_tx_event(i2c_hal_context_t* h, i2c_intr_event_t* e);
void __real_i2c_hal_master_handle_rx_event(i2c_hal_context_t* h, i2c_intr_event_t* e);
static DRAM_ATTR volatile uint8_t vain[2]; DRAM_ATTR volatile uint16_t busStuck = 0, busNack = 0, busLost = 0, busSlow = 0;      // лічильники показує команда mem
static inline __attribute__((always_inline)) int port(const i2c_hal_context_t* h) { return h->dev == &I2C0 ? 0 : 1; }
void IRAM_ATTR __wrap_i2c_hal_get_intsts_mask(i2c_hal_context_t* h, uint32_t* m) {
  __real_i2c_hal_get_intsts_mask(h, m); const int k = port(h); if (!*m) return;
  if (++vain[k] < 4) return;
  i2c_ll_disable_intr_mask(h->dev, 0xFFFFFFFF); i2c_ll_clr_intsts_mask(h->dev, 0xFFFFFFFF); vain[k] = 0; busStuck++; *m = 0;      // передача закінчиться помилкою, драйвер почне її з початку
}
static inline __attribute__((always_inline)) void seen(int k, i2c_intr_event_t e) {
  if (e < I2C_INTR_EVENT_ARBIT_LOST || e > I2C_INTR_EVENT_TRANS_DONE) return; vain[k] = 0;
  if (e == I2C_INTR_EVENT_NACK) busNack++; else if (e == I2C_INTR_EVENT_ARBIT_LOST) busLost++; else if (e == I2C_INTR_EVENT_TOUT) busSlow++;
}
void IRAM_ATTR __wrap_i2c_hal_master_handle_tx_event(i2c_hal_context_t* h, i2c_intr_event_t* e) { __real_i2c_hal_master_handle_tx_event(h, e); seen(port(h), *e); }
void IRAM_ATTR __wrap_i2c_hal_master_handle_rx_event(i2c_hal_context_t* h, i2c_intr_event_t* e) { __real_i2c_hal_master_handle_rx_event(h, e); seen(port(h), *e); }
// Той самий драйвер на кожну невдалу передачу чекає рівно секунду, хоч би який час йому задали. Чекати так довго нема чого: кадр іде 12–25 мс
esp_err_t __real_i2c_master_cmd_begin(i2c_port_t p, i2c_cmd_handle_t c, TickType_t t); BaseType_t __real_xQueueReceive(QueueHandle_t q, void* b, TickType_t t);
static DRAM_ATTR TaskHandle_t volatile sends = NULL;
esp_err_t __wrap_i2c_master_cmd_begin(i2c_port_t p, i2c_cmd_handle_t c, TickType_t t) { sends = xTaskGetCurrentTaskHandle(); const esp_err_t r = __real_i2c_master_cmd_begin(p, c, t); sends = NULL; return r; }
BaseType_t IRAM_ATTR __wrap_xQueueReceive(QueueHandle_t q, void* b, TickType_t t) { return __real_xQueueReceive(q, b, t == pdMS_TO_TICKS(1000) && sends && sends == xTaskGetCurrentTaskHandle() ? pdMS_TO_TICKS(40) : t); }
#endif
