// GameOS — емулятор: справжній звуковий рушій (src/system/audio.cpp) замість заглушки з emu_hw.cpp.
// Він живе в окремій задачі й рахує справжній час, тож потрібен лише там, де прошивка йде наживо: SOUND=1 bash build.sh, далі SOUND=1 python3 webrun.py.
#if defined(REAL_AUDIO)
#include "../../src/voltix.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>
static thread_local bool mine = false;
static void sndDelay(uint32_t ms) { if (mine) std::this_thread::sleep_for(std::chrono::milliseconds(ms)); else simDelay(ms); }
#define vTaskDelay sndDelay
struct SimQueue { std::mutex m; std::condition_variable cv; std::deque<std::vector<char>> d; size_t cap, sz; };
typedef SimQueue* QueueHandle_t; typedef void* TaskHandle_t;
#define pdTRUE 1
static QueueHandle_t xQueueCreate(size_t n, size_t sz) { SimQueue* q = new SimQueue; q->cap = n; q->sz = sz; return q; }
static int xQueueSend(QueueHandle_t q, const void* p, uint32_t) { std::lock_guard<std::mutex> l(q->m); if (q->d.size() >= q->cap) return 0; q->d.emplace_back((const char*)p, (const char*)p + q->sz); q->cv.notify_one(); return 1; }
static int xQueueReceive(QueueHandle_t q, void* p, uint32_t ms) { std::unique_lock<std::mutex> l(q->m); if (!q->cv.wait_for(l, std::chrono::milliseconds(ms), [&] { return !q->d.empty(); })) return 0; memcpy(p, q->d.front().data(), q->sz); q->d.pop_front(); return 1; }
static size_t uxQueueMessagesWaiting(QueueHandle_t q) { std::lock_guard<std::mutex> l(q->m); return q->d.size(); }
static void xQueueReset(QueueHandle_t q) { std::lock_guard<std::mutex> l(q->m); q->d.clear(); }
static void xTaskCreatePinnedToCore(void (*f)(void*), const char*, int, void* a, int, TaskHandle_t* t, int) { *t = (void*)f; std::thread([=] { mine = true; f(a); }).detach(); }
#include "../../src/system/audio.cpp"
#endif
