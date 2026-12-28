#include "audio_engine.hpp"
#include "protocol.hpp"

#include <algorithm>
#include <android/log.h>

#define LOG_TAG "DriftlessAudio"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace driftless {

AudioEngine::~AudioEngine() {
    stop();
}

void AudioEngine::set_target_buffer_ms(int ms) {
    base_target_buffer_ms_.store(std::clamp(ms, 10, 30), std::memory_order_relaxed);
    adaptive_bonus_ms_.store(0, std::memory_order_relaxed);
}

void AudioEngine::set_adaptive_bonus_ms(int bonus_ms) {
    adaptive_bonus_ms_.store(std::clamp(bonus_ms, 0, max_adaptive_bonus_ms()),
                             std::memory_order_relaxed);
}

int AudioEngine::target_buffer_ms() const {
    return std::clamp(base_target_buffer_ms_.load(std::memory_order_relaxed) +
                          adaptive_bonus_ms_.load(std::memory_order_relaxed),
                      10, 45);
}

uint32_t AudioEngine::buffer_fill_ms() const {
    return (ring_buffer_.available_frames() * 1000U) / kSampleRate;
}

uint32_t AudioEngine::effective_hard_cap_frames() const {
    int target_ms = target_buffer_ms();
    uint32_t from_ms = static_cast<uint32_t>(((target_ms + 15) * kSampleRate) / 1000);
    uint32_t burst = static_cast<uint32_t>(std::max(192, frames_per_burst_.load(std::memory_order_relaxed)));
    // Allow at least 3 hardware/BT callbacks of headroom while remaining tightly bounded
    return std::max(from_ms, burst * 3);
}

bool AudioEngine::start(int target_buffer_ms, std::string& error_out) {
    stop();
    set_target_buffer_ms(target_buffer_ms);
    ring_buffer_.reset();
    late_drops_frames_.store(0, std::memory_order_relaxed);
    underrun_count_.store(0, std::memory_order_relaxed);
    running_.store(true, std::memory_order_release);

    if (!open_and_start_stream(error_out)) {
        running_.store(false, std::memory_order_release);
        return false;
    }
    return true;
}

void AudioEngine::stop() {
    running_.store(false, std::memory_order_release);
    stream_started_.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(stream_mutex_);
    if (stream_) {
        stream_->stop();
        stream_->close();
        stream_.reset();
    }
}

bool AudioEngine::open_and_start_stream(std::string& error_out) {
    stream_started_.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(stream_mutex_);
    oboe::AudioStreamBuilder builder;
    builder.setDirection(oboe::Direction::Output)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSharingMode(oboe::SharingMode::Exclusive)
        ->setFormat(oboe::AudioFormat::I16)
        ->setChannelCount(oboe::ChannelCount::Stereo)
        ->setSampleRate(kSampleRate)
        ->setUsage(oboe::Usage::Media)
        ->setContentType(oboe::ContentType::Music)
        ->setDataCallback(this)
        ->setErrorCallback(this);

    oboe::Result res = builder.openStream(stream_);
    if (res != oboe::Result::OK || !stream_) {
        error_out = std::string("Oboe openStream failed: ") + oboe::convertToText(res);
        LOGE("%s", error_out.c_str());
        return false;
    }

    // Keep internal Oboe burst buffer small (2 bursts)
    int32_t burst = stream_->getFramesPerBurst();
    if (burst > 0) {
        frames_per_burst_.store(burst, std::memory_order_relaxed);
        stream_->setBufferSizeInFrames(burst * 2);
    }

    exclusive_mode_.store(stream_->getSharingMode() == oboe::SharingMode::Exclusive,
                          std::memory_order_relaxed);

    auto lat = stream_->calculateLatencyMillis();
    if (lat) {
        output_latency_ms_.store(lat.value(), std::memory_order_relaxed);
    }

    res = stream_->requestStart();
    if (res != oboe::Result::OK) {
        error_out = std::string("Oboe requestStart failed: ") + oboe::convertToText(res);
        stream_->close();
        stream_.reset();
        return false;
    }

    stream_started_.store(true, std::memory_order_release);
    LOGI("Oboe started: api=%s sharing=%s burst=%d latency=%.1fms",
         oboe::convertToText(stream_->getAudioApi()),
         oboe::convertToText(stream_->getSharingMode()),
         burst,
         output_latency_ms_.load());
    return true;
}

oboe::DataCallbackResult AudioEngine::onAudioReady(oboe::AudioStream* audioStream, void* audioData,
                                                   int32_t numFrames) {
    if (!running_.load(std::memory_order_acquire)) {
        std::memset(audioData, 0, static_cast<size_t>(numFrames) * 2 * sizeof(int16_t));
        return oboe::DataCallbackResult::Stop;
    }

    int target_ms = target_buffer_ms();
    uint32_t target_frames = static_cast<uint32_t>((target_ms * kSampleRate) / 1000);
    uint32_t hard_cap_frames = effective_hard_cap_frames();

    uint32_t dropped = 0;
    uint32_t underruns = 0;
    ring_buffer_.pop(static_cast<int16_t*>(audioData), static_cast<uint32_t>(numFrames),
                     target_frames, hard_cap_frames, dropped, underruns);

    if (dropped > 0) {
        late_drops_frames_.fetch_add(dropped, std::memory_order_relaxed);
    }
    if (underruns > 0) {
        underrun_count_.fetch_add(underruns, std::memory_order_relaxed);
    }

    auto lat = audioStream->calculateLatencyMillis();
    if (lat) {
        output_latency_ms_.store(lat.value(), std::memory_order_relaxed);
    }
    return oboe::DataCallbackResult::Continue;
}

void AudioEngine::onErrorAfterClose(oboe::AudioStream*, oboe::Result error) {
    LOGW("Oboe stream error after close (%s); reopening for new audio route...",
         oboe::convertToText(error));
    if (running_.load(std::memory_order_acquire)) {
        ring_buffer_.reset();
        std::string err;
        open_and_start_stream(err);
    }
}

} // namespace driftless
