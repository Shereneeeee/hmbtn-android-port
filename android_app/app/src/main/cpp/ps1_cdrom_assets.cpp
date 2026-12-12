#include "ps1_cdrom_assets.hpp"

#include <algorithm>
#include <cstring>
#include <sstream>

namespace ps1 {

bool CdromAssets::init(AAssetManager* mgr) {
    mgr_ = mgr;
    if (!mgr_) return false;

    std::vector<uint8_t> map_bytes;
    if (read_asset_all("disc/lba_map.tsv", map_bytes)) {
        std::istringstream iss(std::string(map_bytes.begin(), map_bytes.end()));
        std::string line;
        std::getline(iss, line); // header
        while (std::getline(iss, line)) {
            if (line.empty()) continue;
            std::istringstream ls(line);
            std::string lba_s, sz_s, sec_s, mode_s, path_s;
            if (std::getline(ls, lba_s, '\t') &&
                std::getline(ls, sz_s, '\t') &&
                std::getline(ls, sec_s, '\t') &&
                std::getline(ls, mode_s, '\t') &&
                std::getline(ls, path_s)) {
                DiscFileEntry e;
                e.lba = static_cast<uint32_t>(std::stoul(lba_s));
                e.size = static_cast<uint32_t>(std::stoul(sz_s));
                e.sectors = static_cast<uint32_t>(std::stoul(sec_s));
                e.is_raw_xa = (mode_s.find("XA") != std::string::npos);
                e.asset_path = path_s;
                lba_table_.push_back(std::move(e));
            }
        }
    }

    std::vector<uint8_t> hdt;
    if (read_asset_all("disc/A_FILE.HDT", hdt) && hdt.size() >= 8) {
        const size_t count = hdt.size() / 4;
        afile_offsets_.resize(count);
        std::memcpy(afile_offsets_.data(), hdt.data(), count * 4);
    }
    return !lba_table_.empty();
}

bool CdromAssets::read_asset_all(const char* asset_path, std::vector<uint8_t>& out) {
    if (!mgr_) return false;
    AAsset* asset = AAssetManager_open(mgr_, asset_path, AASSET_MODE_STREAMING);
    if (!asset) return false;
    const off_t len = AAsset_getLength(asset);
    out.resize(static_cast<size_t>(len));
    size_t read_total = 0;
    while (read_total < out.size()) {
        const int r = AAsset_read(asset, out.data() + read_total, out.size() - read_total);
        if (r <= 0) break;
        read_total += static_cast<size_t>(r);
    }
    AAsset_close(asset);
    return read_total == out.size();
}

bool CdromAssets::cd_search_file(const char* iso_path, DiscFileEntry& out) const {
    if (!iso_path) return false;
    std::string norm = iso_path;
    for (char& c : norm) {
        if (c == '\\') c = '/';
    }
    if (auto semi = norm.find(';'); semi != std::string::npos) {
        norm.resize(semi);
    }
    if (!norm.empty() && norm[0] == '/') norm.erase(0, 1);

    for (const auto& e : lba_table_) {
        std::string rel = e.asset_path;
        if (rel.rfind("disc/", 0) == 0) rel.erase(0, 5);
        if (rel == norm) {
            out = e;
            return true;
        }
    }
    return false;
}

bool CdromAssets::cd_read(uint32_t lba, uint32_t sector_count, void* dst) {
    if (!mgr_ || !dst || sector_count == 0) return false;
    for (const auto& e : lba_table_) {
        if (lba >= e.lba && lba < e.lba + e.sectors) {
            const uint32_t rel_sec = lba - e.lba;
            const uint32_t stride = e.is_raw_xa ? 2352u : 2048u;
            const off_t offset = static_cast<off_t>(rel_sec) * stride;
            const size_t bytes = static_cast<size_t>(sector_count) * stride;

            AAsset* asset = AAssetManager_open(mgr_, e.asset_path.c_str(), AASSET_MODE_RANDOM);
            if (!asset) return false;
            AAsset_seek(asset, offset, SEEK_SET);
            const int r = AAsset_read(asset, dst, bytes);
            AAsset_close(asset);
            return r > 0;
        }
    }
    return false;
}

bool CdromAssets::read_afile_chunk(uint32_t chunk_index, std::vector<uint8_t>& out) {
    if (!mgr_ || chunk_index + 1 >= afile_offsets_.size()) return false;
    const uint32_t start = afile_offsets_[chunk_index];
    const uint32_t end = afile_offsets_[chunk_index + 1];
    if (end <= start) return false;

    AAsset* asset = AAssetManager_open(mgr_, "disc/A_FILE.BIN", AASSET_MODE_RANDOM);
    if (!asset) return false;
    const size_t size = end - start;
    out.resize(size);
    AAsset_seek(asset, static_cast<off_t>(start), SEEK_SET);
    size_t got = 0;
    while (got < size) {
        const int r = AAsset_read(asset, out.data() + got, size - got);
        if (r <= 0) break;
        got += static_cast<size_t>(r);
    }
    AAsset_close(asset);
    return got == size;
}

} // namespace ps1
