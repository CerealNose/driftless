#pragma once

#include "protocol.hpp"
#include "voice_dsp.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <oboe/Oboe.h>
#include <string>

struct OpusEncoder;

namespace driftless {

// Captures 48 kHz mono audio explicitly from the phone's built-in microphone
// (preserving Bluetooth A2DP stereo output) and streams 10ms Opus VOIP frames
// over the connected UDP socket.
class MicCapture : public oboe::AudioStreamDataCallback, public oboe::AudioStreamErrorCallback {
public:
    MicCapture() = default;
    ~MicCapture() override;

    bool start(int sock_fd, uint64_t session_token, int builtin_mic_device_id,
               std::string& error_out);
    void stop();
    void set_muted(bool muted);
    void set_boost_mode(int mode);

    bool is_running() const { return running_.load(std::memory_order_acquire); }
    bool is_muted() const { return muted_.load(std::memory_order_relaxed); }
    uint32_t level_pct() const { return level_pct_.load(std::memory_order_relaxed); }

    oboe::DataCallbackResult onAudioReady(oboe::AudioStream* audioStream, void* audioData,
                                          int32_t numFrames) override;
    void onErrorAfterClose(oboe::AudioStream* audioStream, oboe::Result error) override;

private:
    bool open_and_start_stream(std::string& error_out);

    std::mutex stream_mutex_;
    std::shared_ptr<oboe::AudioStream> stream_;
    OpusEncoder* encoder_ = nullptr;

    int sock_fd_ = -1;
    uint64_t session_token_ = 0;
    int builtin_mic_device_id_ = 0;

    std::atomic<bool> running_{false};
    std::atomic<bool> muted_{false};
    std::atomic<bool> discontinuity_{true};
    std::atomic<uint32_t> level_pct_{0};
    std::atomic<int> boost_mode_{1};
    VoiceDsp dsp_;

    // Accumulation buffer for exact 480-sample (10 ms) Opus frames
    int16_t accum_buf_[kFrameSamples]{};
    uint32_t accum_len_ = 0;
    uint32_t seq_num_ = 1;
};

} // namespace driftless
