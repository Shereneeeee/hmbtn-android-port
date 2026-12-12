#pragma once

#include <android/asset_manager.h>
#include <atomic>
#include <string>

namespace hmbtn {

/// Copies the ISO bundled inside the APK into app-private storage once, then
/// returns the stable path that PCSX-ReARMed can open (the libretro core
/// requires a real filesystem path, not an AAsset).
class AssetInstaller {
public:
    struct Result {
        bool ok = false;
        std::string path;
        std::string error;
    };

    static Result ensure_iso(AAssetManager* mgr, const std::string& internal_dir,
                             std::atomic<float>* progress);
};

} // namespace hmbtn
