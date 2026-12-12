#include "hmbtn_asset_installer.hpp"

#include <android/log.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#define LOG_TAG "HMBTN_ASSETS"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace hmbtn {

namespace {

constexpr const char* kIsoAsset = "HMBTN-Indonesia.iso";
constexpr const char* kIsoName = "HMBTN-Indonesia.iso";

bool make_dirs(const std::string& path) {
    if (path.empty()) return false;
    std::string current;
    current.reserve(path.size());
    for (size_t i = 0; i < path.size(); ++i) {
        current.push_back(path[i]);
        if (path[i] == '/' || i + 1 == path.size()) {
            if (current == "/") continue;
            if (current.back() == '/') current.pop_back();
            if (current.empty()) continue;
            if (mkdir(current.c_str(), 0770) != 0 && errno != EEXIST) {
                LOGE("mkdir(%s) failed: %s", current.c_str(), std::strerror(errno));
                return false;
            }
        }
    }
    return true;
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

} // namespace

AssetInstaller::Result AssetInstaller::ensure_iso(AAssetManager* mgr,
                                                   const std::string& internal_dir,
                                                   std::atomic<float>* progress) {
    Result result;
    if (progress) progress->store(0.0f, std::memory_order_relaxed);
    if (!mgr) {
        result.error = "AssetManager tidak tersedia";
        return result;
    }

    const std::string rom_dir = internal_dir + "/roms";
    const std::string target = rom_dir + "/" + kIsoName;
    const std::string partial = target + ".part";

    AAsset* asset = AAssetManager_open(mgr, kIsoAsset, AASSET_MODE_STREAMING);
    if (!asset) {
        result.error = std::string("Asset ") + kIsoAsset + " tidak ditemukan di APK";
        LOGE("%s", result.error.c_str());
        return result;
    }

    const off64_t asset_size = AAsset_getLength64(asset);
    struct stat st {};
    if (stat(target.c_str(), &st) == 0 && st.st_size == static_cast<off64_t>(asset_size)) {
        AAsset_close(asset);
        result.ok = true;
        result.path = target;
        if (progress) progress->store(1.0f, std::memory_order_relaxed);
        LOGI("ISO already installed: %s (%lld bytes)", target.c_str(),
             static_cast<long long>(st.st_size));
        return result;
    }

    if (!make_dirs(rom_dir)) {
        AAsset_close(asset);
        result.error = "Tidak dapat membuat folder ROM internal";
        return result;
    }

    unlink(partial.c_str());
    const int fd = open(partial.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0660);
    if (fd < 0) {
        AAsset_close(asset);
        result.error = std::string("Tidak dapat menulis ISO: ") + std::strerror(errno);
        LOGE("%s", result.error.c_str());
        return result;
    }

    std::vector<uint8_t> buffer(1024 * 1024);
    off64_t copied = 0;
    bool ok = true;
    while (true) {
        const int n = AAsset_read(asset, buffer.data(), buffer.size());
        if (n < 0) {
            ok = false;
            break;
        }
        if (n == 0) break;
        if (!write_all(fd, buffer.data(), static_cast<size_t>(n))) {
            ok = false;
            break;
        }
        copied += n;
        if (progress && asset_size > 0) {
            progress->store(static_cast<float>(copied) / static_cast<float>(asset_size),
                            std::memory_order_relaxed);
        }
    }
    fsync(fd);
    close(fd);
    AAsset_close(asset);

    if (!ok || (asset_size > 0 && copied != asset_size)) {
        unlink(partial.c_str());
        result.error = "Penyalinan ISO dari assets gagal";
        LOGE("%s (copied=%lld expected=%lld)", result.error.c_str(),
             static_cast<long long>(copied), static_cast<long long>(asset_size));
        return result;
    }

    if (rename(partial.c_str(), target.c_str()) != 0) {
        unlink(partial.c_str());
        result.error = std::string("Gagal memindahkan ISO: ") + std::strerror(errno);
        LOGE("%s", result.error.c_str());
        return result;
    }

    if (progress) progress->store(1.0f, std::memory_order_relaxed);
    result.ok = true;
    result.path = target;
    LOGI("ISO installed from assets: %s (%lld bytes)", target.c_str(),
         static_cast<long long>(copied));
    return result;
}

} // namespace hmbtn
