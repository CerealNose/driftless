#pragma once

#include <cstdint>
#include <string>

namespace driftless {

class PulseCapture {
public:
    PulseCapture() = default;
    ~PulseCapture();

    PulseCapture(const PulseCapture&) = delete;
    PulseCapture& operator=(const PulseCapture&) = delete;

    // Initializes capture. If use_virtual_sink is true, creates a silent virtual sink
    // and routes active desktop playback to it while remembering the original sink.
    bool start(bool use_virtual_sink, std::string& error_out);
    void stop();

    // Reads exactly one 10ms stereo S16LE frame (1920 bytes = 480 samples * 2 ch * 2 bytes).
    bool read_frame(int16_t* out_pcm, std::string& error_out);

    uint64_t capture_latency_us() const;
    std::string active_source_name() const { return source_name_; }
    bool is_virtual_sink_active() const { return !module_id_.empty(); }

    // Static cleanup helper for recovering from any stale Driftless virtual sink.
    static void cleanup_stale_virtual_sinks();

private:
    bool setup_virtual_sink(std::string& error_out);
    void teardown_virtual_sink();

    void* dl_handle_ = nullptr;
    void* pa_simple_ = nullptr;
    std::string source_name_;
    std::string original_default_sink_;
    std::string module_id_;
};

} // namespace driftless
