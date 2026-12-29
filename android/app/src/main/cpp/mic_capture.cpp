#include "mic_capture.hpp"

#include <algorithm>
#include <android/log.h>
#include <cmath>
#include <cstring>
#include <opus.h>
#include <sys/socket.h>

#define LOG_TAG "DriftlessMic"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace driftless {

MicCapture::~MicCapture() {
    stop();
}

void MicCapture::set_muted(bool muted) {
    bool prev = muted_.exchange(muted, std::memory_order_relaxed);
    if (prev && !muted) {
        discontinuity_.store(true, std::memory_order_relaxed);
    }
    if (muted) {
        level_pct_.store(0, std::memory_order_relaxed);
    }
}

void MicCapture::set_boost_mode(int mode) {
    boost_mode_.store(std::clamp(mode, 0, 2), std::memory_order_relaxed);
}

bool MicCapture::start(int sock_fd, uint64_t session_token, int builtin_mic_device_id,
                       std::string& error_out) {
    stop();
    if (sock_fd < 0 || session_token == 0) {
        error_out = "Network socket not connected";
        return false;
    }

    int opus_err = OPUS_OK;
    encoder_ = opus_encoder_create(static_cast<opus_int32>(kSampleRate), kMicChannels,
                                   OPUS_APPLICATION_VOIP, &opus_err);
    if (opus_err != OPUS_OK || !encoder_) {
        error_out = std::string("Opus VOIP encoder init failed: ") + opus_strerror(opus_err);
        encoder_ = nullptr;
        return false;
    }

    opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(40000));
    opus_encoder_ctl(encoder_, OPUS_SET_COMPLEXITY(5));
    opus_encoder_ctl(encoder_, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    opus_encoder_ctl(encoder_, OPUS_SET_INBAND_FEC(1));
    opus_encoder_ctl(encoder_, OPUS_SET_PACKET_LOSS_PERC(5));

    sock_fd_ = sock_fd;
    session_token_ = session_token;
    builtin_mic_device_id_ = builtin_mic_device_id;
    accum_len_ = 0;
    seq_num_ = 1;
    dsp_.init(boost_mode_.load(std::memory_order_relaxed));
    discontinuity_.store(true, std::memory_order_relaxed);
    level_pct_.store(0, std::memory_order_relaxed);
    running_.store(true, std::memory_order_release);

    if (!open_and_start_stream(error_out)) {
        stop();
        return false;
    }
    return true;
}

void MicCapture::stop() {
    running_.store(false, std::memory_order_release);
    level_pct_.store(0, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(stream_mutex_);
        if (stream_) {
            stream_->stop();
            stream_->close();
            stream_.reset();
        }
    }
    if (encoder_) {
        opus_encoder_destroy(encoder_);
        encoder_ = nullptr;
    }
    sock_fd_ = -1;
}

bool MicCapture::open_and_start_stream(std::string& error_out) {
    std::lock_guard<std::mutex> lock(stream_mutex_);

    auto try_open = [&](oboe::InputPreset preset) -> oboe::Result {
        oboe::AudioStreamBuilder builder;
        builder.setDirection(oboe::Direction::Input)
            ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
            ->setSharingMode(oboe::SharingMode::Exclusive)
            ->setFormat(oboe::AudioFormat::I16)
            ->setChannelCount(oboe::ChannelCount::Mono)
            ->setSampleRate(kSampleRate)
            ->setInputPreset(preset)
            ->setDataCallback(this)
            ->setErrorCallback(this);
        if (builtin_mic_device_id_ > 0) {
            builder.setDeviceId(builtin_mic_device_id_);
        }
        return builder.openStream(stream_);
    };

    // Use VoiceRecognition for clean desk-distance preamp/AGC while keeping BT headphones in A2DP Stereo
    oboe::Result res = try_open(oboe::InputPreset::VoiceRecognition);
    if (res != oboe::Result::OK || !stream_) {
        res = try_open(oboe::InputPreset::Generic);
    }
    if (res != oboe::Result::OK || !stream_) {
        error_out = std::string("Oboe mic openStream failed: ") + oboe::convertToText(res);
        LOGE("%s", error_out.c_str());
        return false;
    }

    res = stream_->requestStart();
    if (res != oboe::Result::OK) {
        error_out = std::string("Oboe mic requestStart failed: ") + oboe::convertToText(res);
        stream_->close();
        stream_.reset();
        return false;
    }

    LOGI("Built-in mic started: api=%s deviceId=%d burst=%d",
         oboe::convertToText(stream_->getAudioApi()),
         stream_->getDeviceId(),
         stream_->getFramesPerBurst());
    return true;
}

oboe::DataCallbackResult MicCapture::onAudioReady(oboe::AudioStream*, void* audioData,
                                                  int32_t numFrames) {
    if (!running_.load(std::memory_order_acquire) || !encoder_ || sock_fd_ < 0) {
        return oboe::DataCallbackResult::Stop;
    }

    if (muted_.load(std::memory_order_relaxed)) {
        accum_len_ = 0;
        level_pct_.store(0, std::memory_order_relaxed);
        return oboe::DataCallbackResult::Continue;
    }

    const int16_t* samples = static_cast<const int16_t*>(audioData);
    int32_t offset = 0;

    int desired_mode = boost_mode_.load(std::memory_order_relaxed);
    if (desired_mode != dsp_.mode()) {
        dsp_.set_mode(desired_mode);
    }

    uint8_t packet[sizeof(AudioPacketHeader) + kMaxPayloadBytes];
    while (offset < numFrames) {
        uint32_t need = kFrameSamples - accum_len_;
        uint32_t take = std::min(need, static_cast<uint32_t>(numFrames - offset));
        std::memcpy(accum_buf_ + accum_len_, samples + offset, take * sizeof(int16_t));
        accum_len_ += take;
        offset += static_cast<int32_t>(take);

        if (accum_len_ == kFrameSamples) {
            dsp_.process_inplace(accum_buf_, kFrameSamples);

            int32_t peak = 0;
            for (uint32_t i = 0; i < kFrameSamples; ++i) {
                int32_t v = std::abs(static_cast<int32_t>(accum_buf_[i]));
                if (v > peak) peak = v;
            }
            uint32_t pct = static_cast<uint32_t>(std::min(100, (peak * 100) / 28000));
            level_pct_.store(pct, std::memory_order_relaxed);

            int encoded = opus_encode(encoder_, accum_buf_, static_cast<int>(kFrameSamples),
                                      packet + sizeof(AudioPacketHeader), kMaxPayloadBytes);
            if (encoded > 0) {
                uint8_t flags = kFlagOpus | kFlagFec | kFlagMicUplink;
                if (discontinuity_.exchange(false, std::memory_order_relaxed)) {
                    flags |= kFlagDiscontinuity;
                }
                AudioPacketHeader hdr{};
                hdr.magic = kProtocolMagic;
                hdr.version_flags = static_cast<uint8_t>((kProtocolVersion & 0x0F) | flags);
                hdr.audio_profile = kAudioProfileMono10ms;
                hdr.seq_num = seq_num_++;
                hdr.tx_timestamp_us = monotonic_now_us();
                hdr.payload_len = static_cast<uint16_t>(encoded);
                hdr.session_token = session_token_;

                std::memcpy(packet, &hdr, sizeof(hdr));
                send(sock_fd_, packet, sizeof(hdr) + encoded, MSG_DONTWAIT);
            }
            accum_len_ = 0;
        }
    }

    return oboe::DataCallbackResult::Continue;
}

void MicCapture::onErrorAfterClose(oboe::AudioStream*, oboe::Result error) {
    LOGW("Oboe mic stream closed (%s); reopening...", oboe::convertToText(error));
    if (running_.load(std::memory_order_acquire)) {
        accum_len_ = 0;
        discontinuity_.store(true, std::memory_order_relaxed);
        std::string err;
        open_and_start_stream(err);
    }
}

} // namespace driftless
