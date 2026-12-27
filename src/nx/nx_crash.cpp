// PS4NX: records why the Switch runtime died, in the game log and in sdmc:/switch/ps4nx/crash.log.
// Without this an uncaught C++ exception or a CPU fault ends the game with no trace at all.
#include <switch.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <time.h>
#include <typeinfo>
#include <unistd.h>

extern "C" void runtime_log_flush(void);
extern "C" int nx_platform_logging_enabled(void);
// Box64 (dynarec): which x86-64 instruction a native pc inside a translated block came from.
extern "C" void* FindDynablockFromNativeAddress(void* addr);
extern "C" uintptr_t getX64Address(void* db, uintptr_t native_addr);

namespace {

uint64_t g_text_base;

// Written even with log recording off: it is one small file, only on a crash, and the only clue left after one.
void WriteCrashFile(const char* text) {
    const int fd = open("sdmc:/switch/ps4nx/crash.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;
    char stamp[64];
    const time_t now = time(nullptr);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    const size_t n = strftime(stamp, sizeof(stamp), "[%Y-%m-%d %H:%M:%S] ", &tm_now);
    (void)!write(fd, stamp, n);
    (void)!write(fd, text, strlen(text));
    close(fd);
}

void Say(const char* text) {
    std::fputs(text, stdout);
    std::fflush(stdout);
    runtime_log_flush();
    WriteCrashFile(text);
}

[[noreturn]] void OnTerminate() {
    static bool once = false;
    if (!once) {
        once = true;
        char line[640];
        if (const std::exception_ptr e = std::current_exception()) {
            try {
                std::rethrow_exception(e);
            } catch (const std::exception& x) {
                std::snprintf(line, sizeof(line), "CRASH: uncaught C++ exception %s: %s\n", typeid(x).name(), x.what());
            } catch (...) {
                std::snprintf(line, sizeof(line), "CRASH: uncaught C++ exception of an unknown type\n");
            }
        } else {
            std::snprintf(line, sizeof(line),
                          "CRASH: std::terminate without an exception (a running std::thread was destroyed?)\n");
        }
        Say(line);
    }
    std::abort();
}

void OnAbort(int) {
    Say("CRASH: abort()\n");
}

} // namespace

// A start that ended on purpose (loader.c), with its reason: one line in the same file.
extern "C" void nx_crash_note(const char* text) {
    WriteCrashFile(text);
}

extern "C" void nx_crash_logging_install(void) {
    MemoryInfo info;
    u32 page = 0;
    if (R_SUCCEEDED(svcQueryMemory(&info, &page, uint64_t(uintptr_t(&WriteCrashFile))))) g_text_base = info.addr;
    std::set_terminate(OnTerminate);
    std::signal(SIGABRT, OnAbort);
}

extern "C" {
alignas(16) u8 __nx_exception_stack[0x8000];
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);

// CPU faults (bad memory access, stack overflow...): where it happened, relative to the runtime's code
// (main+0x...), then the frame chain. The fault then goes on to Horizon as before.
void __libnx_exception_handler(ThreadExceptionDump* ctx) {
    static int faults = 0;
    if (__atomic_fetch_add(&faults, 1, __ATOMIC_RELAXED) > 0) return; // the first fault is the one worth reading
    char text[2048];
    size_t o = 0;
    const uint64_t base = g_text_base;
    auto rel = [base](uint64_t a) { return a >= base && base ? a - base : 0; };
    o += size_t(std::snprintf(text + o, sizeof(text) - o,
                              "CRASH: CPU exception 0x%x esr=0x%x at pc=0x%llx (main+0x%llx) lr=0x%llx (main+0x%llx) "
                              "far=0x%llx sp=0x%llx\n",
                              ctx->error_desc, ctx->esr, (unsigned long long)ctx->pc.x, (unsigned long long)rel(ctx->pc.x),
                              (unsigned long long)ctx->lr.x, (unsigned long long)rel(ctx->lr.x),
                              (unsigned long long)ctx->far.x, (unsigned long long)ctx->sp.x));
    // A fault inside translated game code: the guest instruction and the guest registers (Box64 keeps RAX..R15 in
    // x10..x25 and RIP in x27 while a block runs). Subtract the log's "image=0x..." to get the eboot offset.
    if (!rel(ctx->pc.x)) {
        uintptr_t guest = 0;
        if (void* db = FindDynablockFromNativeAddress(reinterpret_cast<void*>(uintptr_t(ctx->pc.x))))
            guest = getX64Address(db, uintptr_t(ctx->pc.x));
        static const char* const names[16] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                                              "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};
        o += size_t(std::snprintf(text + o, sizeof(text) - o, "  guest rip=0x%llx (block rip x27=0x%llx)\n ",
                                  (unsigned long long)guest, (unsigned long long)ctx->cpu_gprs[27].x));
        for (int i = 0; i < 16 && o + 40 < sizeof(text); ++i)
            o += size_t(std::snprintf(text + o, sizeof(text) - o, " %s=0x%llx", names[i],
                                      (unsigned long long)ctx->cpu_gprs[10 + i].x));
        o += size_t(std::snprintf(text + o, sizeof(text) - o, "\n"));
    }
    uint64_t fp = ctx->fp.x;
    const uint64_t sp = ctx->sp.x;
    for (int i = 0; i < 16 && fp >= sp && fp < sp + 0x200000 && !(fp & 7) && o + 64 < sizeof(text); ++i) {
        const uint64_t* frame = reinterpret_cast<const uint64_t*>(uintptr_t(fp));
        const uint64_t ret = frame[1];
        o += size_t(std::snprintf(text + o, sizeof(text) - o, "  #%d 0x%llx (main+0x%llx)\n", i, (unsigned long long)ret,
                                  (unsigned long long)rel(ret)));
        if (frame[0] <= fp) break;
        fp = frame[0];
    }
    Say(text);
    // By now the kernel has already left exception handling (libnx called svcReturnFromException to get here), so
    // calling it again only raises a new "bad SVC" exception: that loop is what kept the old builds hanging on a
    // loading screen. Returning lets libnx svcBreak, and Atmosphère shows its crash screen.
}
}
