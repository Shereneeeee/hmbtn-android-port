#include "ps1_crash_logger.hpp"

#include <android/log.h>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <jni.h>
#include <mutex>
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>

#define DIAG_TAG "HMBTN_DIAG"

namespace diag {

namespace {

std::mutex g_log_mutex;
FILE* g_ext_file = nullptr;
FILE* g_dl_file = nullptr;
int g_ext_fd = -1;
int g_dl_fd = -1;
char g_ext_path[512] = {};
constexpr const char* kDownloadPath = "/sdcard/Download/hmbtn_crash.txt";

bool g_handlers_installed = false;
alignas(16) uint8_t g_alt_stack[65536];
const auto g_start_time = std::chrono::steady_clock::now();

void write_all_fd(int fd, const char* data, size_t len) {
    if (fd < 0 || !data || len == 0) return;
    size_t off = 0;
    while (off < len) {
        ssize_t w = ::write(fd, data + off, len - off);
        if (w <= 0) break;
        off += static_cast<size_t>(w);
    }
    ::fsync(fd);
}

void write_crash_line(const char* line) {
    if (!line) return;
    const size_t len = std::strlen(line);
    write_all_fd(g_ext_fd, line, len);
    write_all_fd(g_dl_fd, line, len);
    __android_log_print(ANDROID_LOG_FATAL, DIAG_TAG, "%s", line);
}

const char* signal_name(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV";
        case SIGABRT: return "SIGABRT";
        case SIGBUS:  return "SIGBUS";
        case SIGFPE:  return "SIGFPE";
        case SIGILL:  return "SIGILL";
        default:      return "UNKNOWN";
    }
}

void format_addr_info(char* out, size_t out_sz, const char* label, void* addr) {
    Dl_info info{};
    if (addr != nullptr && dladdr(addr, &info) != 0) {
        const uintptr_t base = reinterpret_cast<uintptr_t>(info.dli_fbase);
        const uintptr_t raw = reinterpret_cast<uintptr_t>(addr);
        const uintptr_t offset = (raw >= base) ? (raw - base) : 0;
        std::snprintf(out, out_sz,
                      "%s=%p (lib=%s +0x%lx sym=%s)\n",
                      label,
                      addr,
                      info.dli_fname ? info.dli_fname : "?",
                      static_cast<unsigned long>(offset),
                      info.dli_sname ? info.dli_sname : "?");
    } else {
        std::snprintf(out, out_sz, "%s=%p (dladdr: unknown)\n", label, addr);
    }
}

void crash_signal_handler(int sig, siginfo_t* info, void* uctx) {
    char buf[512];
    std::snprintf(buf, sizeof(buf),
                  "\n=== NATIVE CRASH DETECTED ===\nSignal: %d (%s), si_code=%d, fault_addr=%p\n",
                  sig, signal_name(sig),
                  info ? info->si_code : 0,
                  info ? info->si_addr : nullptr);
    write_crash_line(buf);

    if (uctx != nullptr) {
        auto* uc = static_cast<ucontext_t*>(uctx);
#if defined(__aarch64__)
        void* pc = reinterpret_cast<void*>(uc->uc_mcontext.pc);
        void* lr = reinterpret_cast<void*>(uc->uc_mcontext.regs[30]);
        void* sp = reinterpret_cast<void*>(uc->uc_mcontext.sp);
        format_addr_info(buf, sizeof(buf), "PC", pc);
        write_crash_line(buf);
        format_addr_info(buf, sizeof(buf), "LR", lr);
        write_crash_line(buf);
        std::snprintf(buf, sizeof(buf), "SP=%p\n", sp);
        write_crash_line(buf);
#elif defined(__arm__)
        void* pc = reinterpret_cast<void*>(uc->uc_mcontext.arm_pc);
        void* lr = reinterpret_cast<void*>(uc->uc_mcontext.arm_lr);
        void* sp = reinterpret_cast<void*>(uc->uc_mcontext.arm_sp);
        format_addr_info(buf, sizeof(buf), "PC", pc);
        write_crash_line(buf);
        format_addr_info(buf, sizeof(buf), "LR", lr);
        write_crash_line(buf);
        std::snprintf(buf, sizeof(buf), "SP=%p\n", sp);
        write_crash_line(buf);
#endif
    }

    write_crash_line("=== END NATIVE CRASH ===\n");
    ::raise(sig);
}

void open_log_targets_locked(const char* external_dir_path) {
    if (external_dir_path && external_dir_path[0] != '\0' && g_ext_file == nullptr) {
        std::snprintf(g_ext_path, sizeof(g_ext_path), "%s/hmbtn_crash.txt", external_dir_path);
        g_ext_file = std::fopen(g_ext_path, "w");
        if (g_ext_file) {
            g_ext_fd = fileno(g_ext_file);
            std::setvbuf(g_ext_file, nullptr, _IONBF, 0);
        }
    }
    if (g_dl_file == nullptr) {
        g_dl_file = std::fopen(kDownloadPath, "w");
        if (g_dl_file) {
            g_dl_fd = fileno(g_dl_file);
            std::setvbuf(g_dl_file, nullptr, _IONBF, 0);
        }
    }
}

} // namespace

void init_logger(const char* external_dir_path) {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    open_log_targets_locked(external_dir_path);
    __android_log_print(ANDROID_LOG_INFO, DIAG_TAG,
                        "init_logger: ext=%s (ok=%d) dl=%s (ok=%d)",
                        g_ext_path[0] ? g_ext_path : "(none)", g_ext_file != nullptr ? 1 : 0,
                        kDownloadPath, g_dl_file != nullptr ? 1 : 0);
}

void install_signal_handlers() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_handlers_installed) return;

    stack_t ss{};
    ss.ss_sp = g_alt_stack;
    ss.ss_size = sizeof(g_alt_stack);
    ss.ss_flags = 0;
    sigaltstack(&ss, nullptr);

    struct sigaction sa{};
    sa.sa_sigaction = crash_signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_SIGINFO | SA_RESETHAND | SA_ONSTACK;

    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGABRT, &sa, nullptr);
    sigaction(SIGBUS,  &sa, nullptr);
    sigaction(SIGFPE,  &sa, nullptr);
    sigaction(SIGILL,  &sa, nullptr);

    g_handlers_installed = true;
}

void log(const char* fmt, ...) {
    char msg[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    const double secs = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - g_start_time).count();

    char line[1152];
    std::snprintf(line, sizeof(line), "[+%08.3fs] %s\n", secs, msg);

    __android_log_print(ANDROID_LOG_INFO, DIAG_TAG, "%s", msg);

    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_ext_file) {
        std::fputs(line, g_ext_file);
        std::fflush(g_ext_file);
        ::fsync(g_ext_fd);
    }
    if (g_dl_file) {
        std::fputs(line, g_dl_file);
        std::fflush(g_dl_file);
        ::fsync(g_dl_fd);
    }
}

const char* external_log_path() {
    return g_ext_path;
}

} // namespace diag

extern "C" JNIEXPORT void JNICALL
Java_id_ps1port_hmbtn_MainActivity_nativeInitLogger(JNIEnv* env, jobject /*thiz*/, jstring jpath) {
    const char* path = jpath ? env->GetStringUTFChars(jpath, nullptr) : nullptr;
    diag::init_logger(path);
    diag::install_signal_handlers();
    if (path && jpath) {
        env->ReleaseStringUTFChars(jpath, path);
    }
    diag::log("JNI nativeInitLogger + signal handlers installed");
}

extern "C" JNIEXPORT void JNICALL
Java_id_ps1port_hmbtn_MainActivity_nativeLogLine(JNIEnv* env, jobject /*thiz*/, jstring jmsg) {
    if (!jmsg) return;
    const char* msg = env->GetStringUTFChars(jmsg, nullptr);
    if (msg) {
        diag::log("%s", msg);
        env->ReleaseStringUTFChars(jmsg, msg);
    }
}
