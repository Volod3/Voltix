// Voltix Ultra — власна шина I2C (див. i2cbus.h). Мовою C, бо заголовок виробника (i2c_ll.h) не збирається як C++.
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include "i2cbus.h"
#include <string.h>
#include <driver/gpio.h>
#include <driver/periph_ctrl.h>
#include <esp_attr.h>
#include <esp_intr_alloc.h>
#include <esp_rom_gpio.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <hal/i2c_ll.h>
#include <soc/gpio_sig_map.h>
#include <soc/i2c_reg.h>
typedef struct {
  i2c_dev_t* hw; int sda, scl; uint32_t hz; bool on; SemaphoreHandle_t lock, done; intr_handle_t ih;
  volatile int res; volatile uint16_t at, n; uint8_t rd, b[BUS_MAX + 4];      // b — у внутрішній пам'яті: переривання працює й тоді, коли PSRAM недоступна (запис у флеш)
} Port;
static DRAM_ATTR Port ports[2];
volatile BusStat busStat[2];
#define BAD  (I2C_NACK_INT_ENA_M | I2C_TIME_OUT_INT_ENA_M | I2C_ARBITRATION_LOST_INT_ENA_M)
#define WANT (BAD | I2C_TRANS_COMPLETE_INT_ENA_M | I2C_END_DETECT_INT_ENA_M)

static inline __attribute__((always_inline)) void order(i2c_dev_t* hw, int i, uint32_t op, uint32_t bytes, bool check, bool last) {
  i2c_hw_cmd_t c; c.val = 0; c.op_code = op; c.byte_num = bytes; c.ack_en = check; c.ack_val = last; i2c_ll_write_cmd_reg(hw, c, i);
}
// Черга чипа — 32 байти. Довше йде частинами: після кожної чип тримає лінію і кличе по наступну, тож запізнитись не страшно
static void IRAM_ATTR part(Port* p, int i) {
  i2c_dev_t* hw = p->hw; const int left = p->n - p->at, k = left < 32 ? left : 32; i2c_ll_write_txfifo(hw, p->b + p->at, k); p->at += k;
  order(hw, i++, I2C_LL_CMD_WRITE, k, true, false); order(hw, i, p->at < p->n ? I2C_LL_CMD_END : I2C_LL_CMD_STOP, 0, false, false);
  i2c_ll_update(hw); i2c_ll_trans_start(hw);
}
static void IRAM_ATTR isr(void* a) {
  Port* p = (Port*)a; i2c_dev_t* hw = p->hw; const uint32_t st = hw->int_status.val; hw->int_clr.val = st; BaseType_t woke = pdFALSE;
  if (st & BAD) p->res = st & I2C_NACK_INT_ENA_M ? BUS_NACK : BUS_LATE; else if (st & I2C_END_DETECT_INT_ENA_M) { part(p, 0); return; } else if (st & I2C_TRANS_COMPLETE_INT_ENA_M) p->res = BUS_OK;
  hw->int_ena.val = 0; xSemaphoreGiveFromISR(p->done, &woke); if (woke) portYIELD_FROM_ISR();      // будь-який інший сигнал теж закінчує передачу: гасимо, а не крутимось у ньому
}
static void setup(Port* p) {
  i2c_dev_t* hw = p->hw; const int k = p - ports; periph_module_reset(k ? PERIPH_I2C1_MODULE : PERIPH_I2C0_MODULE);
  i2c_ll_master_init(hw); i2c_ll_set_fifo_mode(hw, true); i2c_ll_set_data_mode(hw, I2C_DATA_MODE_MSB_FIRST, I2C_DATA_MODE_MSB_FIRST); i2c_ll_set_filter(hw, 7);
  i2c_clk_cal_t c; i2c_ll_set_source_clk(hw, I2C_SCLK_XTAL); i2c_ll_cal_bus_clk(40000000, p->hz, &c); i2c_ll_set_bus_timing(hw, &c); i2c_ll_set_tout(hw, 20);      // 26 мс: свій відлік закінчиться раніше
  hw->int_ena.val = 0; hw->int_clr.val = ~0u; i2c_ll_update(hw);
  esp_rom_gpio_connect_out_signal(p->scl, k ? I2CEXT1_SCL_OUT_IDX : I2CEXT0_SCL_OUT_IDX, false, false); esp_rom_gpio_connect_in_signal(p->scl, k ? I2CEXT1_SCL_IN_IDX : I2CEXT0_SCL_IN_IDX, false);
  esp_rom_gpio_connect_out_signal(p->sda, k ? I2CEXT1_SDA_OUT_IDX : I2CEXT0_SDA_OUT_IDX, false, false); esp_rom_gpio_connect_in_signal(p->sda, k ? I2CEXT1_SDA_IN_IDX : I2CEXT0_SDA_IN_IDX, false);
}
// Після збою інший бік міг лишитись посеред байта: дев'ять тактів і знак «кінець» руками, далі — чип з чистого аркуша. Усе разом — близько 0.15 мс
static void tidy(Port* p) {
  p->hw->int_ena.val = 0; gpio_set_level(p->sda, 1); gpio_set_level(p->scl, 1); esp_rom_gpio_connect_out_signal(p->sda, SIG_GPIO_OUT_IDX, false, false); esp_rom_gpio_connect_out_signal(p->scl, SIG_GPIO_OUT_IDX, false, false); esp_rom_delay_us(5);
  for (int i = 0; i < 9; i++) { gpio_set_level(p->scl, 0); esp_rom_delay_us(5); gpio_set_level(p->scl, 1); esp_rom_delay_us(5); }
  gpio_set_level(p->scl, 0); esp_rom_delay_us(5); gpio_set_level(p->sda, 0); esp_rom_delay_us(5); gpio_set_level(p->scl, 1); esp_rom_delay_us(5); gpio_set_level(p->sda, 1); esp_rom_delay_us(5); setup(p);
}
void busBegin(int port, int sda, int scl, uint32_t hz) {
  Port* p = ports + port; p->sda = sda; p->scl = scl; p->hz = hz; if (!p->lock) { p->lock = xSemaphoreCreateMutex(); p->done = xSemaphoreCreateBinary(); if (!p->lock || !p->done) return; }
  xSemaphoreTake(p->lock, portMAX_DELAY); p->hw = port ? &I2C1 : &I2C0; periph_module_enable(port ? PERIPH_I2C1_MODULE : PERIPH_I2C0_MODULE);
  for (int k = 0; k < 2; k++) { const gpio_num_t g = (gpio_num_t)(k ? scl : sda); gpio_set_level(g, 1); esp_rom_gpio_pad_select_gpio(g); gpio_set_direction(g, GPIO_MODE_INPUT_OUTPUT_OD); gpio_set_pull_mode(g, GPIO_PULLUP_ONLY); }
  tidy(p); if (!p->ih) p->on = esp_intr_alloc(port ? ETS_I2C_EXT1_INTR_SOURCE : ETS_I2C_EXT0_INTR_SOURCE, ESP_INTR_FLAG_IRAM | ESP_INTR_FLAG_LOWMED, isr, p, &p->ih) == ESP_OK; xSemaphoreGive(p->lock);
}
void busSpeed(int port, uint32_t hz) { Port* p = ports + port; if (!p->on || p->hz == hz) return; xSemaphoreTake(p->lock, portMAX_DELAY); p->hz = hz; setup(p); xSemaphoreGive(p->lock); }

static int run(Port* p) {                                          // байти вже в p->b, перша команда — «старт»
  i2c_dev_t* hw = p->hw; volatile BusStat* s = busStat + (p - ports); p->res = BUS_LATE; p->at = 0; xSemaphoreTake(p->done, 0); i2c_ll_txfifo_rst(hw); i2c_ll_rxfifo_rst(hw); hw->int_clr.val = ~0u; hw->int_ena.val = WANT;
  const uint32_t us = (uint32_t)((p->n + p->rd + 2) * 9000ull / (p->hz / 1000)); const int64_t t0 = esp_timer_get_time(); order(hw, 0, I2C_LL_CMD_RESTART, 0, false, false);
  if (!p->rd) part(p, 1);
  else {                                                           // останній байт у черзі — адреса для читання
    i2c_ll_write_txfifo(hw, p->b, p->n); int i = 1; order(hw, i++, I2C_LL_CMD_WRITE, p->n - 1, true, false); order(hw, i++, I2C_LL_CMD_RESTART, 0, false, false); order(hw, i++, I2C_LL_CMD_WRITE, 1, true, false);
    if (p->rd > 1) order(hw, i++, I2C_LL_CMD_READ, p->rd - 1, false, false); order(hw, i++, I2C_LL_CMD_READ, 1, false, true); order(hw, i, I2C_LL_CMD_STOP, 0, false, false); i2c_ll_update(hw); i2c_ll_trans_start(hw);
  }
  const int r = xSemaphoreTake(p->done, pdMS_TO_TICKS(us * 2 / 1000 + 6)) == pdTRUE ? p->res : BUS_LATE; const uint32_t took = (uint32_t)(esp_timer_get_time() - t0); if (took > s->worstUs) s->worstUs = took;
  if (r == BUS_OK) s->sent++; else { if (r == BUS_NACK) s->nack++; else s->late++; tidy(p); } return r;
}
int busWrite(int port, uint8_t addr, const uint8_t* head, size_t hn, const uint8_t* data, size_t n) {
  Port* p = ports + port; if (!p->on || hn + n > BUS_MAX) return BUS_LATE; xSemaphoreTake(p->lock, portMAX_DELAY);
  p->b[0] = addr << 1; if (hn) memcpy(p->b + 1, head, hn); if (n) memcpy(p->b + 1 + hn, data, n); p->n = 1 + hn + n; p->rd = 0; const int r = run(p); xSemaphoreGive(p->lock); return r;
}
int busRead(int port, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  Port* p = ports + port; if (!p->on || wn > 16 || !rn || rn > 32) return BUS_LATE; xSemaphoreTake(p->lock, portMAX_DELAY);
  p->b[0] = addr << 1; if (wn) memcpy(p->b + 1, w, wn); p->b[1 + wn] = addr << 1 | 1; p->n = 2 + wn; p->rd = rn; const int e = run(p); if (e == BUS_OK) i2c_ll_read_rxfifo(p->hw, r, rn); xSemaphoreGive(p->lock); return e;
}
void busJam(int ms) {                                              // лінію притиснуто посеред передачі, шина про це не знає
  Port* p = ports; if (!p->on) return; gpio_set_level(p->sda, 0); esp_rom_gpio_connect_out_signal(p->sda, SIG_GPIO_OUT_IDX, false, false); vTaskDelay(pdMS_TO_TICKS(ms)); gpio_set_level(p->sda, 1);
}
#endif
