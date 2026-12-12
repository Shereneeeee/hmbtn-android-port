#pragma once

#include <aaudio/AAudio.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace retro {

/// Low-latency AAudio sink for the libretro core's int16 stereo batches.
///
/// The core produces 44100 Hz frames while Android often runs its mixer at
/// 48000 Hz, so `push()` performs a small linear resample before writing into
/// a single-producer/single-consumer ring buffer.
class Audio {
public:
    using StatusCallback = void (*)(void* user, bool active, unsigned occupancy,
                                    bool underrun_likely);

    Audio() = default;
    ~Audio();

    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    bool init(int input_sample_rate);
    void shutdown();

    /// Pushes interleaved stereo int16 frames. Called from the emulation thread.
    void push(const int16_t* frames, size_t frame_count);

    void set_status_callback(StatusCallback fn, void* user) {
        status_callback_ = fn;
        status_user_ = user;
    }

    [[nodiscard]] bool running() const { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] int output_sample_rate() const { return output_rate_; }

private:
    static aaudio_data_callback_result_t data_callback(AAudioStream* stream, void* user,
                                                       void* audio_data, int32_t num_frames);
    void fill(int16_t* out, int32_t num_frames);
    void write_frame(int16_t left, int16_t right);
    void notify_status(bool underrun);

    static constexpr size_t kRingFrames = 32768; // power of two
    static constexpr size_t kRingMask = kRingFrames - 1;

    AAudioStream* stream_ = nullptr;
    std::atomic<bool> running_{false};
    int input_rate_ = 44100;
    int output_rate_ = 48000;

    std::vector<int16_t> ring_;
    std::atomic<uint64_t> read_frame_{0};
    std::atomic<uint64_t> write_frame_{0};

    // Producer-only resampler state.
    double phase_ = 0.0;
    bool have_prev_ = false;
    int16_t prev_l_ = 0;
    int16_t prev_r_ = 0;

    StatusCallback status_callback_ = nullptr;
    void* status_user_ = nullptr;
};

} // namespace retro
