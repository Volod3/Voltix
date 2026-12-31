// uisim: I2S — рівно те, чим користується src/system/audio.cpp. Запис триває стільки, скільки тривав би звук
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <chrono>
#include <thread>
#ifndef ESP_OK
typedef int esp_err_t;
#define ESP_OK 0
#endif
typedef int i2s_port_t; typedef int i2s_mode_t;
enum { I2S_NUM_0 = 0, I2S_MODE_MASTER = 1, I2S_MODE_TX = 4, I2S_MODE_RX = 8, I2S_MODE_PDM = 64, I2S_BITS_PER_SAMPLE_16BIT = 16, I2S_CHANNEL_FMT_RIGHT_LEFT = 0, I2S_CHANNEL_FMT_ONLY_LEFT = 4, I2S_COMM_FORMAT_STAND_I2S = 1, I2S_PIN_NO_CHANGE = -1 };
typedef struct { i2s_mode_t mode; uint32_t sample_rate; int bits_per_sample, channel_format, communication_format, intr_alloc_flags, dma_buf_count, dma_buf_len; bool use_apll, tx_desc_auto_clear; } i2s_config_t;
typedef struct { int mck_io_num, bck_io_num, ws_io_num, data_out_num, data_in_num; } i2s_pin_config_t;
inline uint32_t& simI2sRate() { static uint32_t r = 32000; return r; }
inline esp_err_t i2s_driver_install(i2s_port_t, const i2s_config_t* c, int, void*) { simI2sRate() = c->sample_rate; return ESP_OK; }
inline esp_err_t i2s_driver_uninstall(i2s_port_t) { return ESP_OK; }
inline esp_err_t i2s_set_pin(i2s_port_t, const i2s_pin_config_t*) { return ESP_OK; }
inline esp_err_t i2s_set_sample_rates(i2s_port_t, uint32_t r) { simI2sRate() = r; return ESP_OK; }
inline esp_err_t i2s_zero_dma_buffer(i2s_port_t) { return ESP_OK; }
inline esp_err_t i2s_write(i2s_port_t, const void*, size_t n, size_t* w, uint32_t) { std::this_thread::sleep_for(std::chrono::microseconds((uint64_t)n * 250000 / simI2sRate())); *w = n; return ESP_OK; }
