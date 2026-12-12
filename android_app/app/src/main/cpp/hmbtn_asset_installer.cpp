#include "hmbtn_asset_installer.hpp"

#include "ps1_crash_logger.hpp"

#include <android/log.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <vector>

#define LOG_TAG "HMBTN_ASSETS"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define ALOGI(...) do { LOGI(__VA_ARGS__); diag::log("assets: " __VA_ARGS__); } while (0)
#define ALOGE(...) do { LOGE(__VA_ARGS__); diag::log("assets ERROR: " __VA_ARGS__); } while (0)

namespace hmbtn {

namespace {

constexpr const char* kIsoAsset = "HMBTN-Indonesia.iso";
constexpr const char* kIsoName = "HMBTN-Indonesia.iso";
constexpr size_t kCopyChunk = 4u * 1024u * 1024u;
constexpr uint64_t kLogEveryBytes = 16u * 1024u * 1024u;

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

bool make_dirs(const std::string& path) {
    if (path.empty()) return false;
    struct stat st {};
    if (stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return true;
    std::string current;
    current.reserve(path.size());
    for (size_t i = 0; i < path.size(); ++i) {
        current.push_back(path[i]);
        if (path[i] == '/' || i + 1 == path.size()) {
            if (current == "/") continue;
            if (current.back() == '/') current.pop_back();
            if (current.empty()) continue;
            if (stat(current.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) continue;
            if (mkdir(current.c_str(), 0770) != 0 && errno != EEXIST) {
                if (errno == EACCES || errno == EPERM || errno == EROFS) continue;
                return false;
            }
        }
    }
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool write_all(int fd, const uint8_t* data, size_t size) {
    size_t written = 0;
    while (written < size) {
        const ssize_t n = write(fd, data + written, size - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        written += static_cast<size_t>(n);
    }
    return true;
}

uint64_t free_bytes(const std::string& path) {
    struct statvfs vfs {};
    if (statvfs(path.c_str(), &vfs) != 0) return 0;
    return static_cast<uint64_t>(vfs.f_bavail) * static_cast<uint64_t>(vfs.f_frsize);
}

void log_progress(uint64_t copied, uint64_t total, Clock::time_point start) {
    const double secs = seconds_since(start);
    const double mb = static_cast<double>(copied) / (1024.0 * 1024.0);
    const double rate = secs > 0.001 ? mb / secs : 0.0;
    const int percent = total > 0 ? static_cast<int>(copied * 100 / total) : 0;
    ALOGI("copying ISO: %d%% (%llu/%llu bytes, %.1f MB in %.1fs, %.1f MB/s)",
          percent, static_cast<unsigned long long>(copied),
          static_cast<unsigned long long>(total), mb, secs, rate);
}

// Fast path for uncompressed assets: the asset is a slice of the APK file, so
// read it with pread() instead of going through AAsset_read's locking layer.
bool copy_from_fd(int fd, off64_t start, off64_t size, int out_fd,
                  std::atomic<float>* progress, Clock::time_point started) {
    std::vector<uint8_t> buffer(kCopyChunk);
    off64_t copied = 0;
    uint64_t next_log = kLogEveryBytes;
    while (copied < size) {
        const size_t want = static_cast<size_t>(
            std::min<off64_t>(static_cast<off64_t>(buffer.size()), size - copied));
        ssize_t n = pread(fd, buffer.data(), want, start + copied);
        if (n < 0) {
            if (errno == EINTR) continue;
            ALOGE("pread asset failed at %lld: %s",
                  static_cast<long long>(copied), std::strerror(errno));
            return false;
        }
        if (n == 0) break;
        if (!write_all(out_fd, buffer.data(), static_cast<size_t>(n))) {
            ALOGE("write ISO failed at %lld: %s",
                  static_cast<long long>(copied), std::strerror(errno));
            return false;
        }
        copied += n;
        if (progress && size > 0) {
            progress->store(static_cast<float>(copied) / static_cast<float>(size),
                            std::memory_order_relaxed);
        }
        if (static_cast<uint64_t>(copied) >= next_log) {
            log_progress(copied, size, started);
            next_log += kLogEveryBytes;
        }
    }
    if (copied != size) {
        ALOGE("asset slice truncated: copied=%lld expected=%lld",
              static_cast<long long>(copied), static_cast<long long>(size));
        return false;
    }
    return true;
}

bool copy_from_asset(AAsset* asset, int out_fd, std::atomic<float>* progress,
                     off64_t size, Clock::time_point started) {
    std::vector<uint8_t> buffer(kCopyChunk);
    off64_t copied = 0;
    uint64_t next_log = kLogEveryBytes;
    while (true) {
        const int n = AAsset_read(asset, buffer.data(), buffer.size());
        if (n < 0) {
            ALOGE("AAsset_read failed at %lld: %s",
                  static_cast<long long>(copied), std::strerror(errno));
            return false;
        }
        if (n == 0) break;
        if (!write_all(out_fd, buffer.data(), static_cast<size_t>(n))) {
            ALOGE("write ISO failed at %lld: %s",
                  static_cast<long long>(copied), std::strerror(errno));
            return false;
        }
        copied += n;
        if (progress && size > 0) {
            progress->store(static_cast<float>(copied) / static_cast<float>(size),
                            std::memory_order_relaxed);
        }
        if (static_cast<uint64_t>(copied) >= next_log) {
            log_progress(copied, size, started);
            next_log += kLogEveryBytes;
        }
    }
    if (size > 0 && copied != size) {
        ALOGE("AAsset_read copied %lld of %lld bytes",
              static_cast<long long>(copied), static_cast<long long>(size));
        return false;
    }
    return true;
}

} // namespace

AssetInstaller::Result AssetInstaller::ensure_iso(AAssetManager* mgr,
                                                   const std::string& internal_dir,
                                                   std::atomic<float>* progress) {
    Result result;
    if (progress) progress->store(0.0f, std::memory_order_relaxed);
    if (!mgr) {
        result.error = "AssetManager tidak tersedia";
        ALOGE("%s", result.error.c_str());
        return result;
    }

    const std::string rom_dir = internal_dir + "/roms";
    const std::string target = rom_dir + "/" + kIsoName;
    const std::string partial = target + ".part";

    ALOGI("ensure_iso: internal=%s free=%llu MB", internal_dir.c_str(),
          static_cast<unsigned long long>(free_bytes(internal_dir) / (1024ull * 1024ull)));

    AAsset* asset = AAssetManager_open(mgr, kIsoAsset, AASSET_MODE_STREAMING);
    if (!asset) {
        result.error = std::string("Asset ") + kIsoAsset + " tidak ditemukan di APK";
        ALOGE("%s", result.error.c_str());
        return result;
    }

    const off64_t asset_size = AAsset_getLength64(asset);
    ALOGI("ensure_iso: asset '%s' opened, size=%lld bytes", kIsoAsset,
          static_cast<long long>(asset_size));
    if (asset_size <= 0) {
        AAsset_close(asset);
        result.error = "Ukuran asset ISO tidak valid";
        ALOGE("%s", result.error.c_str());
        return result;
    }

    struct stat st {};
    if (stat(target.c_str(), &st) == 0 && st.st_size == static_cast<off64_t>(asset_size)) {
        AAsset_close(asset);
        result.ok = true;
        result.path = target;
        if (progress) progress->store(1.0f, std::memory_order_relaxed);
        ALOGI("ISO already installed: %s (%lld bytes)", target.c_str(),
              static_cast<long long>(st.st_size));
        return result;
    }

    const uint64_t required = static_cast<uint64_t>(asset_size) + (32ull * 1024ull * 1024ull);
    const uint64_t available = free_bytes(internal_dir);
    if (available > 0 && available < required) {
        AAsset_close(asset);
        result.error = "Penyimpanan internal tidak cukup untuk ISO";
        ALOGE("%s (free=%llu MB need=%llu MB)", result.error.c_str(),
              static_cast<unsigned long long>(available / (1024ull * 1024ull)),
              static_cast<unsigned long long>(required / (1024ull * 1024ull)));
        return result;
    }

    if (!make_dirs(rom_dir)) {
        AAsset_close(asset);
        result.error = "Tidak dapat membuat folder ROM internal";
        ALOGE("%s", result.error.c_str());
        return result;
    }

    unlink(partial.c_str());
    const int fd = open(partial.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0660);
    if (fd < 0) {
        AAsset_close(asset);
        result.error = std::string("Tidak dapat menulis ISO: ") + std::strerror(errno);
        ALOGE("%s", result.error.c_str());
        return result;
    }

    const Clock::time_point started = Clock::now();
    bool ok = false;

    off64_t slice_start = 0;
    off64_t slice_length = 0;
    const int apk_fd = AAsset_openFileDescriptor64(asset, &slice_start, &slice_length);
    if (apk_fd >= 0 && slice_length > 0) {
        ALOGI("copying ISO via asset file descriptor (start=%lld length=%lld)",
              static_cast<long long>(slice_start), static_cast<long long>(slice_length));
        ok = copy_from_fd(apk_fd, slice_start, slice_length, fd, progress, started);
        close(apk_fd);
        if (!ok) {
            ALOGI("asset fd copy failed; falling back to AAsset_read");
            if (ftruncate(fd, 0) != 0) {
                ALOGE("ftruncate failed: %s", std::strerror(errno));
            }
            lseek(fd, 0, SEEK_SET);
            AAsset_seek64(asset, 0, SEEK_SET);
            if (progress) progress->store(0.0f, std::memory_order_relaxed);
            ok = copy_from_asset(asset, fd, progress, asset_size, started);
        }
    } else {
        ALOGI("asset fd unavailable (fd=%d length=%lld); copying via AAsset_read",
              apk_fd, static_cast<long long>(slice_length));
        ok = copy_from_asset(asset, fd, progress, asset_size, started);
    }

    ALOGI("ISO copy %s in %.1fs, fsync...", ok ? "finished" : "FAILED",
          seconds_since(started));
    fsync(fd);
    close(fd);
    AAsset_close(asset);

    if (!ok) {
        unlink(partial.c_str());
        result.error = "Penyalinan ISO dari assets gagal";
        ALOGE("%s", result.error.c_str());
        return result;
    }

    if (rename(partial.c_str(), target.c_str()) != 0) {
        unlink(partial.c_str());
        result.error = std::string("Gagal memindahkan ISO: ") + std::strerror(errno);
        ALOGE("%s", result.error.c_str());
        return result;
    }

    if (progress) progress->store(1.0f, std::memory_order_relaxed);
    result.ok = true;
    result.path = target;
    ALOGI("ISO installed from assets: %s (%lld bytes, %.1fs total)", target.c_str(),
          static_cast<long long>(asset_size), seconds_since(started));
    return result;
}

} // namespace hmbtn
