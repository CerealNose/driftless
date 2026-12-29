#include "pulse_mic.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <opus.h>
#include <sstream>

#if DRIFTLESS_USE_PULSE_HEADERS
#include <pulse/error.h>
#include <pulse/simple.h>
#else
namespace {
enum pa_sample_format_t { PA_SAMPLE_S16LE = 3 };
enum pa_stream_direction_t { PA_STREAM_PLAYBACK = 1 };

struct pa_sample_spec {
    pa_sample_format_t format;
    uint32_t rate;
    uint8_t channels;
};

struct pa_buffer_attr {
    uint32_t maxlength;
    uint32_t tlength;
    uint32_t prebuf;
    uint32_t minreq;
    uint32_t fragsize;
};

struct pa_simple;
using fn_pa_simple_new = pa_simple* (*)(const char* server, const char* name,
                                        pa_stream_direction_t dir, const char* dev,
                                        const char* stream_name, const pa_sample_spec* ss,
                                        const void* map, const pa_buffer_attr* attr, int* error);
using fn_pa_simple_write = int (*)(pa_simple* s, const void* data, size_t bytes, int* error);
using fn_pa_simple_free = void (*)(pa_simple* s);
using fn_pa_strerror = const char* (*)(int error);

struct PulseMicFuncs {
    fn_pa_simple_new simple_new = nullptr;
    fn_pa_simple_write simple_write = nullptr;
    fn_pa_simple_free simple_free = nullptr;
    fn_pa_strerror strerror_fn = nullptr;
};

PulseMicFuncs g_pmf{};
} // namespace
#endif

namespace driftless {
namespace {

std::string run_cmd_capture(const std::string& cmd, int* exit_code = nullptr) {
    std::array<char, 512> buf{};
    std::string result;
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) {
        if (exit_code) *exit_code = -1;
        return {};
    }
    while (fgets(buf.data(), static_cast<int>(buf.size()), pipe) != nullptr) {
        result += buf.data();
    }
    int rc = pclose(pipe);
    if (exit_code) *exit_code = rc;
    while (!result.empty() && (result.back() == '\n' || result.back() == '\r')) {
        result.pop_back();
    }
    return result;
}

std::string shell_quote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') {
            out += "'\\''";
        } else {
            out += c;
        }
    }
    out += "'";
    return out;
}

} // namespace

PulseMic::~PulseMic() {
    stop();
}

void PulseMic::cleanup_stale_virtual_mics() {
    std::string modules = run_cmd_capture("pactl list short modules 2>/dev/null");
    if (modules.empty()) return;
    std::istringstream iss(modules);
    std::string line;
    // Unload remap-source first, then null-sink
    std::string sink_mod;
    while (std::getline(iss, line)) {
        if (line.find("Driftless_Mic_Sink") != std::string::npos &&
            line.find("module-null-sink") != std::string::npos) {
            std::istringstream ls(line);
            ls >> sink_mod;
        } else if (line.find("Driftless_Mic") != std::string::npos) {
            std::istringstream ls(line);
            std::string mod_id;
            ls >> mod_id;
            if (!mod_id.empty()) {
                std::string cmd = "pactl unload-module " + shell_quote(mod_id) + " >/dev/null 2>&1";
                if (std::system(cmd.c_str()) != 0) {}
            }
        }
    }
    if (!sink_mod.empty()) {
        std::string cmd = "pactl unload-module " + shell_quote(sink_mod) + " >/dev/null 2>&1";
        if (std::system(cmd.c_str()) != 0) {}
    }
}

bool PulseMic::setup_virtual_mic(bool set_as_default_source, int mic_gain_pct,
                                 std::string& error_out) {
    cleanup_stale_virtual_mics();

    if (set_as_default_source) {
        original_default_source_ = run_cmd_capture("pactl get-default-source 2>/dev/null");
        if (original_default_source_ == "Driftless_Mic" ||
            original_default_source_ == "Driftless_Mic_Sink.monitor") {
            original_default_source_.clear();
        }
    }

    int rc = 0;
    sink_mod_id_ = run_cmd_capture(
        "pactl load-module module-null-sink sink_name=Driftless_Mic_Sink "
        "rate=48000 channels=1 "
        "sink_properties=device.description=Driftless_Phone_Mic_Sink 2>/dev/null",
        &rc);
    if (rc != 0 || sink_mod_id_.empty()) {
        error_out = "Failed to create virtual mic sink (pactl)";
        return false;
    }

    source_mod_id_ = run_cmd_capture(
        "pactl load-module module-remap-source master=Driftless_Mic_Sink.monitor "
        "source_name=Driftless_Mic "
        "source_properties=device.description=Driftless_Phone_Mic 2>/dev/null",
        &rc);
    if (rc != 0 || source_mod_id_.empty()) {
        error_out = "Failed to create virtual mic source (module-remap-source)";
        teardown_virtual_mic();
        return false;
    }

    source_name_ = "Driftless_Mic";
    if (mic_gain_pct != 100) {
        int clamped = std::clamp(mic_gain_pct, 50, 250);
        std::string vol_cmd = "pactl set-source-volume Driftless_Mic " +
                              std::to_string(clamped) + "% >/dev/null 2>&1";
        if (std::system(vol_cmd.c_str()) != 0) {}
    }
    if (set_as_default_source) {
        if (std::system("pactl set-default-source Driftless_Mic >/dev/null 2>&1") != 0) {}
    }
    return true;
}

void PulseMic::teardown_virtual_mic() {
    if (!original_default_source_.empty()) {
        std::string cmd = "pactl set-default-source " + shell_quote(original_default_source_) +
                          " >/dev/null 2>&1";
        if (std::system(cmd.c_str()) != 0) {}
        original_default_source_.clear();
    }
    if (!source_mod_id_.empty()) {
        std::string cmd = "pactl unload-module " + shell_quote(source_mod_id_) + " >/dev/null 2>&1";
        if (std::system(cmd.c_str()) != 0) {}
        source_mod_id_.clear();
    }
    if (!sink_mod_id_.empty()) {
        std::string cmd = "pactl unload-module " + shell_quote(sink_mod_id_) + " >/dev/null 2>&1";
        if (std::system(cmd.c_str()) != 0) {}
        sink_mod_id_.clear();
    }
}

bool PulseMic::start(bool set_as_default_source, int mic_gain_pct, std::string& error_out) {
    stop();

#if !DRIFTLESS_USE_PULSE_HEADERS
    dl_handle_ = dlopen("libpulse-simple.so.0", RTLD_NOW);
    if (!dl_handle_) {
        error_out = "Could not load libpulse-simple.so.0 for mic";
        return false;
    }
    g_pmf.simple_new = reinterpret_cast<fn_pa_simple_new>(dlsym(dl_handle_, "pa_simple_new"));
    g_pmf.simple_write = reinterpret_cast<fn_pa_simple_write>(dlsym(dl_handle_, "pa_simple_write"));
    g_pmf.simple_free = reinterpret_cast<fn_pa_simple_free>(dlsym(dl_handle_, "pa_simple_free"));
    g_pmf.strerror_fn = reinterpret_cast<fn_pa_strerror>(dlsym(dl_handle_, "pa_strerror"));
    if (!g_pmf.simple_new || !g_pmf.simple_write || !g_pmf.simple_free) {
        error_out = "Missing symbols in libpulse-simple.so.0";
        stop();
        return false;
    }
#endif

    int opus_err = OPUS_OK;
    decoder_ = opus_decoder_create(static_cast<opus_int32>(kSampleRate), kMicChannels, &opus_err);
    if (opus_err != OPUS_OK || !decoder_) {
        error_out = std::string("Opus mono decoder init failed: ") + opus_strerror(opus_err);
        stop();
        return false;
    }

    if (!setup_virtual_mic(set_as_default_source, mic_gain_pct, error_out)) {
        stop();
        return false;
    }

    pa_sample_spec ss{};
    ss.format = PA_SAMPLE_S16LE;
    ss.rate = kSampleRate;
    ss.channels = kMicChannels;

    pa_buffer_attr attr{};
    attr.maxlength = kMicPcmFrameBytes * 4; // 40 ms max
    attr.tlength = kMicPcmFrameBytes * 2;   // 20 ms target playback buffer
    attr.prebuf = kMicPcmFrameBytes;        // 10 ms prebuf
    attr.minreq = kMicPcmFrameBytes;        // 10 ms chunks
    attr.fragsize = UINT32_MAX;

    int pa_err = 0;
#if DRIFTLESS_USE_PULSE_HEADERS
    pa_simple_ = pa_simple_new(nullptr, "Driftless-Mic", PA_STREAM_PLAYBACK, "Driftless_Mic_Sink",
                               "Phone Mic Bridge", &ss, nullptr, &attr, &pa_err);
#else
    pa_simple_ = g_pmf.simple_new(nullptr, "Driftless-Mic", PA_STREAM_PLAYBACK, "Driftless_Mic_Sink",
                                  "Phone Mic Bridge", &ss, nullptr, &attr, &pa_err);
#endif
    if (!pa_simple_) {
        error_out = "pa_simple_new failed for Driftless_Mic_Sink";
#if DRIFTLESS_USE_PULSE_HEADERS
        error_out += std::string(": ") + pa_strerror(pa_err);
#else
        if (g_pmf.strerror_fn) error_out += std::string(": ") + g_pmf.strerror_fn(pa_err);
#endif
        stop();
        return false;
    }

    read_pos_.store(0, std::memory_order_relaxed);
    write_pos_.store(0, std::memory_order_relaxed);
    prebuffering_.store(true, std::memory_order_release);
    have_seq_ = false;
    expected_seq_ = 0;
    last_rx_us_.store(0, std::memory_order_relaxed);

    running_.store(true, std::memory_order_release);
    play_thread_ = std::thread(&PulseMic::play_loop, this);
    return true;
}

void PulseMic::stop() {
    running_.store(false, std::memory_order_release);
    if (play_thread_.joinable()) {
        play_thread_.join();
    }
    if (pa_simple_) {
#if DRIFTLESS_USE_PULSE_HEADERS
        pa_simple_free(static_cast<pa_simple*>(pa_simple_));
#else
        if (g_pmf.simple_free) g_pmf.simple_free(static_cast<pa_simple*>(pa_simple_));
#endif
        pa_simple_ = nullptr;
    }
    if (decoder_) {
        opus_decoder_destroy(decoder_);
        decoder_ = nullptr;
    }
    teardown_virtual_mic();
    if (dl_handle_) {
        dlclose(dl_handle_);
        dl_handle_ = nullptr;
    }
}

bool PulseMic::is_receiving_audio() const {
    uint64_t last = last_rx_us_.load(std::memory_order_relaxed);
    if (last == 0) return false;
    return (monotonic_now_us() - last) < 1'500'000ULL;
}

void PulseMic::push_mono_samples(const int16_t* samples, uint32_t count) {
    uint64_t w = write_pos_.load(std::memory_order_relaxed);
    uint64_t r = read_pos_.load(std::memory_order_acquire);
    uint32_t used = (w >= r) ? static_cast<uint32_t>(w - r) : 0;

    if (used + count > kHardCapSamples) {
        uint32_t overflow = (used + count) - kHardCapSamples;
        if (overflow > used) overflow = used;
        read_pos_.store(r + overflow, std::memory_order_release);
    }

    for (uint32_t i = 0; i < count; ++i) {
        ring_buf_[(w + i) & kMask] = samples[i];
    }
    write_pos_.store(w + count, std::memory_order_release);
}

uint32_t PulseMic::pop_mono_samples(int16_t* out_samples, uint32_t count) {
    uint64_t w = write_pos_.load(std::memory_order_acquire);
    uint64_t r = read_pos_.load(std::memory_order_relaxed);
    uint32_t avail = (w >= r) ? static_cast<uint32_t>(w - r) : 0;

    if (avail > kHardCapSamples && avail > kTargetSamples) {
        uint32_t skip = avail - kTargetSamples;
        r += skip;
        read_pos_.store(r, std::memory_order_release);
        avail = kTargetSamples;
    }

    if (prebuffering_.load(std::memory_order_acquire)) {
        if (avail < kTargetSamples) {
            std::memset(out_samples, 0, count * sizeof(int16_t));
            return 0;
        }
        prebuffering_.store(false, std::memory_order_release);
    }

    if (avail < count) {
        for (uint32_t i = 0; i < avail; ++i) {
            out_samples[i] = ring_buf_[(r + i) & kMask];
        }
        std::memset(out_samples + avail, 0, (count - avail) * sizeof(int16_t));
        read_pos_.store(r + avail, std::memory_order_release);
        prebuffering_.store(true, std::memory_order_release);
        return avail;
    }

    for (uint32_t i = 0; i < count; ++i) {
        out_samples[i] = ring_buf_[(r + i) & kMask];
    }
    read_pos_.store(r + count, std::memory_order_release);
    return count;
}

void PulseMic::push_opus_frame(uint32_t seq_num, uint8_t flags, const uint8_t* opus_data,
                               uint16_t len) {
    if (!running_.load(std::memory_order_acquire) || !decoder_) return;

    last_rx_us_.store(monotonic_now_us(), std::memory_order_relaxed);

    if (!have_seq_ || (flags & kFlagDiscontinuity)) {
        have_seq_ = true;
        expected_seq_ = seq_num;
    }

    if (seq_num < expected_seq_) {
        return; // Late frame dropped (Drop-Over-Delay)
    }

    int16_t pcm[kFrameSamples];
    if (seq_num > expected_seq_) {
        uint32_t gap = seq_num - expected_seq_;
        if (gap <= 2) {
            for (uint32_t g = 0; g < gap; ++g) {
                int dec = (g == gap - 1 && (flags & kFlagFec))
                              ? opus_decode(decoder_, opus_data, len, pcm, kFrameSamples, 1)
                              : opus_decode(decoder_, nullptr, 0, pcm, kFrameSamples, 0);
                if (dec == static_cast<int>(kFrameSamples)) {
                    push_mono_samples(pcm, kFrameSamples);
                }
            }
        } else {
            opus_decoder_ctl(decoder_, OPUS_RESET_STATE);
            read_pos_.store(write_pos_.load(std::memory_order_relaxed), std::memory_order_release);
            prebuffering_.store(true, std::memory_order_release);
        }
    }

    int dec = opus_decode(decoder_, opus_data, len, pcm, kFrameSamples, 0);
    if (dec == static_cast<int>(kFrameSamples)) {
        push_mono_samples(pcm, kFrameSamples);
    }
    expected_seq_ = seq_num + 1;
}

void PulseMic::play_loop() {
    int16_t frame[kFrameSamples];
    int pa_err = 0;

    while (running_.load(std::memory_order_acquire)) {
        pop_mono_samples(frame, kFrameSamples);
#if DRIFTLESS_USE_PULSE_HEADERS
        int rc = pa_simple_write(static_cast<pa_simple*>(pa_simple_), frame, kMicPcmFrameBytes,
                                 &pa_err);
#else
        int rc = g_pmf.simple_write(static_cast<pa_simple*>(pa_simple_), frame, kMicPcmFrameBytes,
                                    &pa_err);
#endif
        if (rc < 0) {
            break;
        }
    }
}

} // namespace driftless
