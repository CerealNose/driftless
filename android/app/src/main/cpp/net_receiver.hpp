#pragma once

#include "audio_engine.hpp"
#include "mic_capture.hpp"
#include "protocol.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

struct OpusDecoder;

namespace driftless {

struct LiveTelemetrySnapshot {
    bool connected = false;
    bool poor_signal = false;
    uint32_t rtt_ms_x10 = 0;
    uint32_t jitter_ms_x10 = 0;
    uint32_t loss_permille = 0;
    uint32_t buffer_fill_ms = 0;
    uint32_t late_drops = 0;
    uint32_t underruns = 0;
    uint32_t packets_rx = 0;
    uint32_t output_latency_ms_x10 = 0;
    uint32_t target_buffer_ms = 15;
    bool mic_active = false;
    bool mic_muted = false;
    uint32_t mic_level_pct = 0;
};

class NetReceiver {
public:
    NetReceiver() = default;
    ~NetReceiver();

    bool start(const std::string& host_or_ip, uint16_t port, uint64_t session_token,
               int target_buffer_ms, std::string& error_out);
    void stop();
    void set_target_buffer_ms(int ms);

    bool set_mic_enabled(bool enabled, int builtin_mic_device_id, std::string& error_out);
    void set_mic_muted(bool muted);
    void set_mic_boost_mode(int mode);

    LiveTelemetrySnapshot snapshot() const;
    std::string last_error() const { return last_error_; }

private:
    void rx_loop();
    void send_control(uint8_t msg_type, uint32_t last_seq, uint64_t echo_tx_ts,
                      uint16_t loss_permille, uint16_t jitter_us_div10, uint16_t late_drops);

    AudioEngine audio_engine_;
    MicCapture mic_capture_;
    OpusDecoder* decoder_ = nullptr;

    std::atomic<bool> running_{false};
    std::thread rx_thread_;

    int sock_fd_ = -1;
    std::string host_or_ip_;
    uint16_t port_ = kDefaultStreamPort;
    uint64_t session_token_ = 0;
    std::string last_error_;

    // Telemetry atomics read by Kotlin UI without locking
    std::atomic<bool> connected_{false};
    std::atomic<bool> poor_signal_{false};
    std::atomic<uint32_t> rtt_ms_x10_{0};
    std::atomic<uint32_t> jitter_ms_x10_{0};
    std::atomic<uint32_t> loss_permille_{0};
    std::atomic<uint32_t> late_drops_total_{0};
    std::atomic<uint32_t> packets_rx_total_{0};
    std::atomic<uint32_t> effective_target_ms_{15};
};

} // namespace driftless
