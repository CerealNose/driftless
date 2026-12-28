#pragma once

#include "ring_buffer.hpp"
#include <atomic>
#include <memory>
#include <mutex>
#include <oboe/Oboe.h>
#include <string>

namespace driftless {

class AudioEngine : public oboe::AudioStreamDataCallback, public oboe::AudioStreamErrorCallback {
public:
    AudioEngine() = default;
    ~AudioEngine() override;

    bool start(int target_buffer_ms, std::string& error_out);
    void stop();
    void set_target_buffer_ms(int ms);
    void set_adaptive_bonus_ms(int bonus_ms);

    SpscPcmRingBuffer& ring_buffer() { return ring_buffer_; }

    uint32_t consume_late_drops_frames() { return late_drops_frames_.exchange(0, std::memory_order_relaxed); }
    uint32_t underrun_count() const { return underrun_count_.load(std::memory_order_relaxed); }
    uint32_t buffer_fill_ms() const;
    int base_target_buffer_ms() const { return base_target_buffer_ms_.load(std::memory_order_relaxed); }
    int adaptive_bonus_ms() const { return adaptive_bonus_ms_.load(std::memory_order_relaxed); }
    int max_adaptive_bonus_ms() const { return std::max(0, 45 - base_target_buffer_ms()); }
    int target_buffer_ms() const;
    uint32_t effective_hard_cap_frames() const;
    double output_latency_ms() const { return output_latency_ms_.load(std::memory_order_relaxed); }
    bool is_exclusive_mode() const { return exclusive_mode_.load(std::memory_order_relaxed); }
    bool is_stream_started() const { return stream_started_.load(std::memory_order_acquire); }

    oboe::DataCallbackResult onAudioReady(oboe::AudioStream* audioStream, void* audioData,
                                          int32_t numFrames) override;
    void onErrorAfterClose(oboe::AudioStream* audioStream, oboe::Result error) override;

private:
    bool open_and_start_stream(std::string& error_out);

    std::mutex stream_mutex_;
    std::shared_ptr<oboe::AudioStream> stream_;
    SpscPcmRingBuffer ring_buffer_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stream_started_{false};
    std::atomic<int> base_target_buffer_ms_{15};
    std::atomic<int> adaptive_bonus_ms_{0};
    std::atomic<int32_t> frames_per_burst_{192};
    std::atomic<uint32_t> late_drops_frames_{0};
    std::atomic<uint32_t> underrun_count_{0};
    std::atomic<double> output_latency_ms_{0.0};
    std::atomic<bool> exclusive_mode_{false};
};

} // namespace driftless
