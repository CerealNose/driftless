#pragma once

#include "protocol.hpp"
#include <opus.h>

#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>

namespace driftless {

class Stream {
    std::unique_ptr<OpusEncoder, decltype(&opus_encoder_destroy)> encoder_{nullptr, opus_encoder_destroy};
    std::array<int16_t, kFrameSamples * kChannels> pcm_{};
    size_t filled_ = 0;
    uint32_t sequence_ = 0;
    bool discontinuity_ = true;
    int rate_ = 0;
    int clean_reports_ = 0;

    static void check(int result) {
        if (result < 0) throw std::runtime_error(opus_strerror(result));
    }

    void configure(int rate, int loss) {
        check(opus_encoder_ctl(encoder_.get(), OPUS_SET_BITRATE(rate)));
        check(opus_encoder_ctl(encoder_.get(), OPUS_SET_INBAND_FEC(rate < 192000)));
        check(opus_encoder_ctl(encoder_.get(), OPUS_SET_PACKET_LOSS_PERC(loss)));
        rate_ = rate;
    }

public:
    Stream() {
        int error;
        encoder_.reset(opus_encoder_create(kSampleRate, kChannels, OPUS_APPLICATION_AUDIO, &error));
        check(error);
        configure(192000, 0);
    }

    int bitrate() const { return rate_; }

    void adapt(const TelemetryPacket& report) {
        const auto loss = report.loss_permille;
        const auto jitter = report.jitter_us_div10;
        int rate = 192000;
        if ((report.target_buffer_ms & kTelFlagPoorSignal) || loss >= 25 || jitter >= 1500)
            rate = 64000;
        else if (loss >= 15 || jitter >= 1000)
            rate = 96000;
        else if (loss >= 5 || jitter >= 500)
            rate = 128000;

        // Android reports every 250 ms. Require two clean seconds before returning to full rate.
        if (rate == 192000 && rate_ != rate && ++clean_reports_ < 8) return;
        clean_reports_ = 0;
        configure(rate, rate == 192000 ? 0 : std::clamp((loss + 9) / 10, 5, 100));
    }

    void interrupt() {
        filled_ = 0;
        discontinuity_ = true;
        check(opus_encoder_ctl(encoder_.get(), OPUS_RESET_STATE));
    }

    // WASAPI packet boundaries need not coincide with 10 ms Opus frames.
    template<class Send>
    void push(const int16_t* samples, size_t frames, uint64_t token, Send send) {
        while (frames) {
            const size_t count = std::min(frames, kFrameSamples - filled_);
            auto out = pcm_.data() + filled_ * kChannels;
            if (samples) {
                std::copy_n(samples, count * kChannels, out);
                samples += count * kChannels;
            } else {
                std::fill_n(out, count * kChannels, 0);
            }
            frames -= count;
            filled_ += count;
            if (filled_ != kFrameSamples) continue;

            std::array<uint8_t, sizeof(AudioPacketHeader) + kMaxPayloadBytes> packet;
            int length = opus_encode(encoder_.get(), pcm_.data(), kFrameSamples,
                                     packet.data() + sizeof(AudioPacketHeader), kMaxPayloadBytes);
            check(length);
            // Android dispatches 40-byte datagrams as control packets before reading flags.
            if (sizeof(AudioPacketHeader) + length == sizeof(TelemetryPacket)) {
                check(opus_packet_pad(packet.data() + sizeof(AudioPacketHeader), length, length + 1));
                ++length;
            }
            uint8_t flags = kProtocolVersion | kFlagOpus;
            if (rate_ < 192000) flags |= kFlagFec;
            if (discontinuity_) flags |= kFlagDiscontinuity;
            AudioPacketHeader header{kProtocolMagic, flags, kAudioProfileStereo10ms,
                                     sequence_++, monotonic_now_us(), static_cast<uint16_t>(length), token};
            std::memcpy(packet.data(), &header, sizeof(header));
            send(packet.data(), sizeof(header) + length);
            discontinuity_ = false;
            filled_ = 0;
        }
    }
};

} // namespace driftless
