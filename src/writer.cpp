// 로그와 작은 파일 쓰기를 맡는 스레드. SD카드 쓰기는 수~수백 ms가 걸릴 수 있어 그림·소리·게임 스레드에서 하지 않는다.
#include "writer.h"
void plat_commit(const std::string&);
#include <atomic>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>
#ifdef __SWITCH__
#include <fcntl.h>
#include <unistd.h>
#include <sys/iosupport.h>
#include <switch.h>
#endif
static void put(const std::string& p, const std::string& d, const char* mode) { if (FILE* f = fopen(p.c_str(), mode)) { fwrite(d.data(), 1, d.size(), f); fclose(f); } }
#ifndef __SWITCH__
void ob_append_later(const std::string& p, std::string d) { put(p, d, "ab"); }
void ob_write_later(const std::string& p, std::string d) { put(p, d, "wb"); }
void ob_writer_start(const std::string&) {}
void ob_writer_flush() { fflush(stdout); }
#else
static constexpr uint32_t N = 1u << 18; static char g_buf[N]; static std::atomic<uint32_t> g_in, g_out; static Mutex g_pm, g_dm; static int g_fd = -1; static uint32_t g_lost;
static std::mutex g_jm; struct Job { std::string path, data; const char* mode; }; static std::deque<Job> g_jobs; static Thread g_th;
static ssize_t log_write(struct _reent*, void*, const char* p, size_t n) {
    mutexLock(&g_pm); uint32_t in = g_in.load(std::memory_order_relaxed), room = N - (in - g_out.load(std::memory_order_acquire));
    if (n > room) g_lost += n; else { for (size_t i = 0; i < n;) { size_t o = (in + i) & (N - 1), k = std::min<size_t>(n - i, N - o); memcpy(g_buf + o, p + i, k); i += k; } g_in.store(in + n, std::memory_order_release); }
    mutexUnlock(&g_pm); return n;
}
static bool drain() {   // g_dm을 쥔 쪽만 부른다
    bool any = false; for (;;) { uint32_t out = g_out.load(std::memory_order_relaxed), n = g_in.load(std::memory_order_acquire) - out; if (!n) return any; if (g_fd < 0) { g_out.store(out + n, std::memory_order_release); return any; } uint32_t o = out & (N - 1), k = std::min(n, N - o); write(g_fd, g_buf + o, k); g_out.store(out + k, std::memory_order_release); any = true; }
}
static void run_jobs() { for (;;) { Job j; { std::lock_guard l(g_jm); if (g_jobs.empty()) return; j = std::move(g_jobs.front()); g_jobs.pop_front(); } put(j.path, j.data, j.mode); plat_commit(j.path); } }
static void thread_main(void*) {
    int dirty = 0; for (;;) { svcSleepThread(200000000ull); mutexLock(&g_dm); if (drain() && !dirty) dirty = 1; if (dirty && ++dirty > 10) { fsync(g_fd); dirty = 0; } mutexUnlock(&g_dm); run_jobs(); }
}
static void queue(const std::string& p, std::string d, const char* m) { std::lock_guard l(g_jm); g_jobs.push_back({p, std::move(d), m}); }
void ob_append_later(const std::string& p, std::string d) { queue(p, std::move(d), "ab"); }
void ob_write_later(const std::string& p, std::string d) { queue(p, std::move(d), "wb"); }
void ob_writer_start(const std::string& path) {
    if (!path.empty()) g_fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666); static devoptab_t dev{}; dev.name = "oblog"; dev.write_r = log_write; fflush(stdout); fflush(stderr); devoptab_list[STD_OUT] = &dev; devoptab_list[STD_ERR] = &dev;
    static char lb[4096]; setvbuf(stdout, lb, _IOLBF, sizeof lb); setvbuf(stderr, nullptr, _IONBF, 0);
    if (R_SUCCEEDED(threadCreate(&g_th, thread_main, nullptr, nullptr, 0x10000, 0x3B, 0))) threadStart(&g_th);
}
void ob_writer_flush() { fflush(stdout); mutexLock(&g_dm); drain(); if (g_fd >= 0) fsync(g_fd); mutexUnlock(&g_dm); run_jobs(); }
// 비정상 종료 처리용: 다른 스레드가 쥔 잠금을 기다리지 않는다
extern "C" void ob_writer_crash(void) { bool l = false; for (int i = 0; i < 50 && !(l = mutexTryLock(&g_dm)); i++) svcSleepThread(10000000ull); drain(); if (g_fd >= 0) fsync(g_fd); if (l) mutexUnlock(&g_dm); }
#endif
