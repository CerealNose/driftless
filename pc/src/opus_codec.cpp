#include "opus_codec.hpp"
#include "protocol.hpp"

#include <algorithm>
#include <opus.h>

namespace driftless {

AdaptiveOpusEncoder::~AdaptiveOpusEncoder() {
    destroy();
}

bool AdaptiveOpusEncoder::init(int initial_bitrate_bps, bool allow_fec, std::string& error_out) {
    destroy();
    int err = OPUS_OK;
    encoder_ = opus_encoder_create(static_cast<opus_int32>(kSampleRate), kChannels,
                                   OPUS_APPLICATION_AUDIO, &err);
    if (err != OPUS_OK || !encoder_) {
        error_out = "opus_encoder_create failed: ";
        error_out += opus_strerror(err);
        encoder_ = nullptr;
        return false;
    }

    base_bitrate_bps_ = std::clamp(initial_bitrate_bps, 48000, 320000);
    current_bitrate_bps_ = base_bitrate_bps_;
    allow_fec_ = allow_fec;
    fec_enabled_ = false;
    good_streak_ = 0;

    opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(current_bitrate_bps_));
    opus_encoder_ctl(encoder_, OPUS_SET_COMPLEXITY(5));
    opus_encoder_ctl(encoder_, OPUS_SET_SIGNAL(OPUS_SIGNAL_MUSIC));
    opus_encoder_ctl(encoder_, OPUS_SET_INBAND_FEC(0));
    opus_encoder_ctl(encoder_, OPUS_SET_PACKET_LOSS_PERC(0));
    return true;
}

void AdaptiveOpusEncoder::destroy() {
    if (encoder_) {
        opus_encoder_destroy(encoder_);
        encoder_ = nullptr;
    }
}

int AdaptiveOpusEncoder::encode_frame(const int16_t* pcm_480_stereo, uint8_t* out_bytes, int max_bytes) {
    if (!encoder_) return -1;
    return opus_encode(encoder_, pcm_480_stereo, static_cast<int>(kFrameSamples), out_bytes, max_bytes);
}

void AdaptiveOpusEncoder::adapt_to_network(uint16_t loss_permille, uint16_t jitter_us) {
    if (!encoder_) return;

    int target_bitrate = base_bitrate_bps_;
    bool want_fec = false;
    int loss_pct = static_cast<int>((loss_permille + 9) / 10);

    if (loss_permille >= 25 || jitter_us >= 12000) {
        // Poor signal: aggressively reduce payload size + maximize FEC without adding frame delay
        target_bitrate = std::min(base_bitrate_bps_, 64000);
        want_fec = allow_fec_;
        good_streak_ = 0;
    } else if (loss_permille >= 5 || jitter_us >= 5000) {
        // Mild congestion: preserve fullband music clarity while protecting against single drops
        target_bitrate = std::min(base_bitrate_bps_, 112000);
        want_fec = allow_fec_;
        good_streak_ = 0;
    } else {
        // Clean link: slowly recover back to full quality after 8 consecutive clean reports (~2s)
        good_streak_++;
        if (good_streak_ >= 8) {
            target_bitrate = base_bitrate_bps_;
            want_fec = false;
        } else {
            target_bitrate = current_bitrate_bps_;
            want_fec = fec_enabled_;
        }
    }

    if (target_bitrate != current_bitrate_bps_) {
        current_bitrate_bps_ = target_bitrate;
        opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(current_bitrate_bps_));
    }
    if (want_fec != fec_enabled_) {
        fec_enabled_ = want_fec;
        opus_encoder_ctl(encoder_, OPUS_SET_INBAND_FEC(fec_enabled_ ? 1 : 0));
    }
    opus_encoder_ctl(encoder_, OPUS_SET_PACKET_LOSS_PERC(std::clamp(loss_pct, 0, 25)));
}

} // namespace driftless
