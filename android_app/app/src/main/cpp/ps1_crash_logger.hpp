#pragma once

namespace diag {

/// Initialize file logging (external app dir + /sdcard/Download/hmbtn_crash.txt).
void init_logger(const char* external_dir_path);

/// Install sigaction handlers for SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL
/// using an alternate signal stack so stack overflows can also be caught.
void install_signal_handlers();

/// Thread-safe checkpoint log with immediate fflush + fsync.
void log(const char* fmt, ...);

/// Returns path of the primary external log file if open.
const char* external_log_path();

} // namespace diag
