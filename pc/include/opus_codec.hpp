#pragma once

#include <cstdint>
#include <string>

struct OpusEncoder;

namespace driftless {

class AdaptiveOpusEncoder {
public:
    AdaptiveOpusEncoder() = default;
    ~AdaptiveOpusEncoder();

    AdaptiveOpusEncoder(const AdaptiveOpusEncoder&) = delete;
    AdaptiveOpusEncoder& operator=(const AdaptiveOpusEncoder&) = delete;

    bool init(int initial_bitrate_bps, bool allow_fec, std::string& error_out);
    void destroy();

    // Encodes 480 stereo S16LE samples (10 ms) into out_bytes (max_bytes >= 1200).
    // Returns encoded byte count (> 0) or < 0 on error.
    int encode_frame(const int16_t* pcm_480_stereo, uint8_t* out_bytes, int max_bytes);

    // Adjusts bitrate & In-Band FEC immediately without changing frame size (zero lag added).
    void adapt_to_network(uint16_t loss_permille, uint16_t jitter_us);

    int current_bitrate_bps() const { return current_bitrate_bps_; }
    bool fec_enabled() const { return fec_enabled_; }

private:
    OpusEncoder* encoder_ = nullptr;
    int base_bitrate_bps_ = 192000;
    int current_bitrate_bps_ = 192000;
    bool allow_fec_ = true;
    bool fec_enabled_ = false;
    int good_streak_ = 0;
};

} // namespace driftless
