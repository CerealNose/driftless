#pragma once

#include <chrono>
#include <cstdint>
#include <cstring>

namespace driftless {

inline constexpr uint16_t kProtocolMagic = 0x4C44; // "DL" little-endian
inline constexpr uint8_t kProtocolVersion = 1;
inline constexpr uint16_t kDefaultStreamPort = 48500;
inline constexpr uint16_t kDefaultDiscoveryPort = 48501;

inline constexpr uint32_t kSampleRate = 48000;
inline constexpr uint8_t kChannels = 2;
inline constexpr uint8_t kMicChannels = 1;
inline constexpr uint8_t kFrameMs = 10;
inline constexpr uint32_t kFrameSamples = (kSampleRate * kFrameMs) / 1000; // 480 samples/ch
inline constexpr uint32_t kPcmFrameBytes = kFrameSamples * kChannels * sizeof(int16_t); // 1920 bytes
inline constexpr uint32_t kMicPcmFrameBytes = kFrameSamples * kMicChannels * sizeof(int16_t); // 960 bytes
inline constexpr uint16_t kMaxPayloadBytes = 1200;

inline constexpr uint8_t kAudioProfileStereo10ms = 0x01;
inline constexpr uint8_t kAudioProfileMono10ms = 0x02;

enum AudioFlags : uint8_t {
    kFlagOpus = 0x10,
    kFlagFec = 0x20,
    kFlagDiscontinuity = 0x40,
    kFlagMicUplink = 0x80,
};

enum ControlMsgType : uint8_t {
    kMsgHello = 0x01,
    kMsgTelemetry = 0x02,
    kMsgGoodbye = 0x03,
    kMsgServerAck = 0x04,
};

// Packed inside TelemetryPacket::target_buffer_ms (lower 6 bits = 10..30 ms, bit 7 = poor signal)
inline constexpr uint8_t kTelBufferMask = 0x3F;
inline constexpr uint8_t kTelFlagPoorSignal = 0x80;

#pragma pack(push, 1)
struct AudioPacketHeader {
    uint16_t magic;
    uint8_t version_flags;
    uint8_t audio_profile; // 0x01 = 48kHz stereo 10ms, 0x02 = 48kHz mono 10ms (mic)
    uint32_t seq_num;
    uint64_t tx_timestamp_us;
    uint16_t payload_len;
    uint64_t session_token;
};

struct TelemetryPacket {
    uint16_t magic;
    uint8_t msg_type;
    uint8_t target_buffer_ms; // low 6 bits: buffer ms; bit 7 (0x80): poor_signal
    uint32_t last_seq_num;
    uint64_t echo_tx_timestamp_us;
    uint64_t client_timestamp_us;
    uint64_t session_token;
    uint16_t loss_permille;    // 0..1000
    uint16_t jitter_us_div10;  // units of 10 microseconds
    uint16_t buffer_fill_ms;
    uint16_t late_drops;
};

struct DiscoveryBeacon {
    uint16_t magic;
    uint8_t msg_type; // 0x10
    uint8_t reserved;
    uint16_t stream_port;
    uint64_t session_token;
    char hostname[32];
    char tailscale_ip[32];
};
#pragma pack(pop)

static_assert(sizeof(AudioPacketHeader) == 26, "AudioPacketHeader must be 26 bytes");
static_assert(sizeof(TelemetryPacket) == 40, "TelemetryPacket must be 40 bytes");
static_assert(sizeof(DiscoveryBeacon) == 78, "DiscoveryBeacon must be 78 bytes");

inline uint64_t monotonic_now_us() {
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
}

} // namespace driftless
