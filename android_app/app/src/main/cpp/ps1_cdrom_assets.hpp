#pragma once

#include <android/asset_manager.h>
#include <cstdint>
#include <string>
#include <vector>

namespace ps1 {

struct DiscFileEntry {
    uint32_t lba = 0;
    uint32_t size = 0;
    uint32_t sectors = 0;
    bool is_raw_xa = false;
    std::string asset_path;
};

/// HLE CD-ROM filesystem backed by Android AAssetManager and disc/lba_map.tsv.
class CdromAssets {
public:
    bool init(AAssetManager* mgr);

    [[nodiscard]] bool cd_search_file(const char* iso_path, DiscFileEntry& out) const;
    bool cd_read(uint32_t lba, uint32_t sector_count, void* dst);

    bool read_asset_all(const char* asset_path, std::vector<uint8_t>& out);
    bool read_afile_chunk(uint32_t chunk_index, std::vector<uint8_t>& out);
    [[nodiscard]] size_t afile_chunk_count() const { return afile_offsets_.size() > 0 ? afile_offsets_.size() - 1 : 0; }

private:
    AAssetManager* mgr_ = nullptr;
    std::vector<DiscFileEntry> lba_table_;
    std::vector<uint32_t> afile_offsets_;
};

} // namespace ps1
