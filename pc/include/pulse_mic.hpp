#pragma once

#include "protocol.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

struct OpusDecoder;

namespace driftless {

// Creates a PipeWire/PulseAudio virtual microphone ("Driftless_Phone_Mic")
// backed by a silent null sink + remap-source, and plays incoming phone mic
// Opus mono frames with a hard-capped Drop-Over-Delay SPSC ring buffer.
class PulseMic {
public:
    PulseMic() = default;
    ~PulseMic();

    PulseMic(const PulseMic&) = delete;
    PulseMic& operator=(const PulseMic&) = delete;

    bool start(bool set_as_default_source, int mic_gain_pct, std::string& error_out);
    void stop();

    // Called from NetSender control thread when kFlagMicUplink packets arrive.
    void push_opus_frame(uint32_t seq_num, uint8_t flags, const uint8_t* opus_data, uint16_t len);

    bool is_active() const { return running_.load(std::memory_order_acquire); }
    bool is_receiving_audio() const;
    std::string source_name() const { return source_name_; }

    static void cleanup_stale_virtual_mics();

private:
    bool setup_virtual_mic(bool set_as_default_source, int mic_gain_pct, std::string& error_out);
    void teardown_virtual_mic();
    void play_loop();

    void push_mono_samples(const int16_t* samples, uint32_t count);
    uint32_t pop_mono_samples(int16_t* out_samples, uint32_t count);

    void* dl_handle_ = nullptr;
    void* pa_simple_ = nullptr;
    OpusDecoder* decoder_ = nullptr;

    std::string sink_mod_id_;
    std::string source_mod_id_;
    std::string original_default_source_;
    std::string source_name_;

    std::atomic<bool> running_{false};
    std::thread play_thread_;
    std::atomic<uint64_t> last_rx_us_{0};

    // Decoder sequence tracking (network thread only)
    uint32_t expected_seq_ = 0;
    bool have_seq_ = false;

    // Lock-free SPSC mono ring buffer (4096 samples = ~85 ms physical, 30 ms hard cap)
    static constexpr uint32_t kCapacity = 4096;
    static constexpr uint32_t kMask = kCapacity - 1;
    static constexpr uint32_t kTargetSamples = (kSampleRate * 15) / 1000;   // 720 samples (15 ms)
    static constexpr uint32_t kHardCapSamples = (kSampleRate * 30) / 1000;  // 1440 samples (30 ms)
    int16_t ring_buf_[kCapacity]{};
    alignas(64) std::atomic<uint64_t> read_pos_{0};
    alignas(64) std::atomic<uint64_t> write_pos_{0};
    std::atomic<bool> prebuffering_{true};
};

} // namespace driftless
