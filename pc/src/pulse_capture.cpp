#include "pulse_capture.hpp"
#include "protocol.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <sstream>
#include <vector>

#if DRIFTLESS_USE_PULSE_HEADERS
#include <pulse/error.h>
#include <pulse/simple.h>
#else
namespace {
enum pa_sample_format_t { PA_SAMPLE_S16LE = 3 };
enum pa_stream_direction_t { PA_STREAM_RECORD = 2 };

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
using fn_pa_simple_read = int (*)(pa_simple* s, void* data, size_t bytes, int* error);
using fn_pa_simple_get_latency = uint64_t (*)(pa_simple* s, int* error);
using fn_pa_simple_free = void (*)(pa_simple* s);
using fn_pa_strerror = const char* (*)(int error);

struct PulseFuncs {
    fn_pa_simple_new simple_new = nullptr;
    fn_pa_simple_read simple_read = nullptr;
    fn_pa_simple_get_latency simple_get_latency = nullptr;
    fn_pa_simple_free simple_free = nullptr;
    fn_pa_strerror strerror_fn = nullptr;
};

PulseFuncs g_pf{};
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

void move_all_sink_inputs_to(const std::string& sink_name) {
    std::string list = run_cmd_capture("pactl list short sink-inputs 2>/dev/null");
    if (list.empty()) return;
    std::istringstream iss(list);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string input_id;
        ls >> input_id;
        if (!input_id.empty()) {
            std::string cmd = "pactl move-sink-input " + shell_quote(input_id) + " " +
                              shell_quote(sink_name) + " >/dev/null 2>&1";
            if (std::system(cmd.c_str()) != 0) {}
        }
    }
}

} // namespace

PulseCapture::~PulseCapture() {
    stop();
}

void PulseCapture::cleanup_stale_virtual_sinks() {
    std::string modules = run_cmd_capture("pactl list short modules 2>/dev/null");
    if (modules.empty()) return;
    std::istringstream iss(modules);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.find("Driftless_Sink") != std::string::npos) {
            std::istringstream ls(line);
            std::string mod_id;
            ls >> mod_id;
            if (!mod_id.empty()) {
                std::string cmd = "pactl unload-module " + shell_quote(mod_id) + " >/dev/null 2>&1";
                if (std::system(cmd.c_str()) != 0) {}
            }
        }
    }
}

bool PulseCapture::setup_virtual_sink(std::string& error_out) {
    cleanup_stale_virtual_sinks();

    original_default_sink_ = run_cmd_capture("pactl get-default-sink 2>/dev/null");
    if (original_default_sink_.empty() || original_default_sink_ == "Driftless_Sink") {
        // Fallback: grab first non-Driftless sink if default was stuck
        std::string sinks = run_cmd_capture("pactl list short sinks 2>/dev/null");
        std::istringstream iss(sinks);
        std::string line;
        while (std::getline(iss, line)) {
            std::istringstream ls(line);
            std::string idx, name;
            ls >> idx >> name;
            if (!name.empty() && name != "Driftless_Sink") {
                original_default_sink_ = name;
                break;
            }
        }
    }

    int rc = 0;
    module_id_ = run_cmd_capture(
        "pactl load-module module-null-sink sink_name=Driftless_Sink "
        "sink_properties=device.description=Driftless_Virtual_Headset 2>/dev/null",
        &rc);
    if (rc != 0 || module_id_.empty()) {
        error_out = "Failed to create PipeWire/PulseAudio virtual sink (is pactl available?)";
        return false;
    }

    if (std::system("pactl set-default-sink Driftless_Sink >/dev/null 2>&1") != 0) {}
    move_all_sink_inputs_to("Driftless_Sink");
    source_name_ = "Driftless_Sink.monitor";
    return true;
}

void PulseCapture::teardown_virtual_sink() {
    if (!original_default_sink_.empty() && original_default_sink_ != "Driftless_Sink") {
        std::string cmd = "pactl set-default-sink " + shell_quote(original_default_sink_) +
                          " >/dev/null 2>&1";
        if (std::system(cmd.c_str()) != 0) {}
        move_all_sink_inputs_to(original_default_sink_);
    }
    if (!module_id_.empty()) {
        std::string cmd = "pactl unload-module " + shell_quote(module_id_) + " >/dev/null 2>&1";
        if (std::system(cmd.c_str()) != 0) {}
        module_id_.clear();
    }
}

bool PulseCapture::start(bool use_virtual_sink, std::string& error_out) {
    stop();

#if !DRIFTLESS_USE_PULSE_HEADERS
    dl_handle_ = dlopen("libpulse-simple.so.0", RTLD_NOW);
    if (!dl_handle_) {
        error_out = "Could not load libpulse-simple.so.0: ";
        if (const char* e = dlerror()) error_out += e;
        return false;
    }
    g_pf.simple_new = reinterpret_cast<fn_pa_simple_new>(dlsym(dl_handle_, "pa_simple_new"));
    g_pf.simple_read = reinterpret_cast<fn_pa_simple_read>(dlsym(dl_handle_, "pa_simple_read"));
    g_pf.simple_get_latency =
        reinterpret_cast<fn_pa_simple_get_latency>(dlsym(dl_handle_, "pa_simple_get_latency"));
    g_pf.simple_free = reinterpret_cast<fn_pa_simple_free>(dlsym(dl_handle_, "pa_simple_free"));
    g_pf.strerror_fn = reinterpret_cast<fn_pa_strerror>(dlsym(dl_handle_, "pa_strerror"));
    if (!g_pf.simple_new || !g_pf.simple_read || !g_pf.simple_get_latency || !g_pf.simple_free) {
        error_out = "Missing expected symbols in libpulse-simple.so.0";
        stop();
        return false;
    }
#endif

    if (use_virtual_sink) {
        if (!setup_virtual_sink(error_out)) {
            stop();
            return false;
        }
    } else {
        std::string def_sink = run_cmd_capture("pactl get-default-sink 2>/dev/null");
        if (def_sink.empty()) {
            error_out = "Could not determine default audio sink via pactl";
            stop();
            return false;
        }
        source_name_ = def_sink + ".monitor";
    }

    pa_sample_spec ss{};
    ss.format = PA_SAMPLE_S16LE;
    ss.rate = kSampleRate;
    ss.channels = kChannels;

    pa_buffer_attr attr{};
    attr.maxlength = kPcmFrameBytes * 4; // 40 ms hard cap in PulseAudio server
    attr.tlength = UINT32_MAX;
    attr.prebuf = UINT32_MAX;
    attr.minreq = UINT32_MAX;
    attr.fragsize = kPcmFrameBytes; // 10 ms capture chunks

    int pa_err = 0;
#if DRIFTLESS_USE_PULSE_HEADERS
    pa_simple_ = pa_simple_new(nullptr, "Driftless", PA_STREAM_RECORD, source_name_.c_str(),
                               "PC Audio Capture", &ss, nullptr, &attr, &pa_err);
#else
    pa_simple_ = g_pf.simple_new(nullptr, "Driftless", PA_STREAM_RECORD, source_name_.c_str(),
                                 "PC Audio Capture", &ss, nullptr, &attr, &pa_err);
#endif
    if (!pa_simple_) {
        error_out = "pa_simple_new failed for source '" + source_name_ + "': ";
#if DRIFTLESS_USE_PULSE_HEADERS
        error_out += pa_strerror(pa_err);
#else
        if (g_pf.strerror_fn) error_out += g_pf.strerror_fn(pa_err);
#endif
        stop();
        return false;
    }

    return true;
}

void PulseCapture::stop() {
    if (pa_simple_) {
#if DRIFTLESS_USE_PULSE_HEADERS
        pa_simple_free(static_cast<pa_simple*>(pa_simple_));
#else
        if (g_pf.simple_free) g_pf.simple_free(static_cast<pa_simple*>(pa_simple_));
#endif
        pa_simple_ = nullptr;
    }
    teardown_virtual_sink();
    if (dl_handle_) {
        dlclose(dl_handle_);
        dl_handle_ = nullptr;
    }
}

bool PulseCapture::read_frame(int16_t* out_pcm, std::string& error_out) {
    if (!pa_simple_) {
        error_out = "Capture stream not started";
        return false;
    }
    int pa_err = 0;
#if DRIFTLESS_USE_PULSE_HEADERS
    int rc = pa_simple_read(static_cast<pa_simple*>(pa_simple_), out_pcm, kPcmFrameBytes, &pa_err);
#else
    int rc = g_pf.simple_read(static_cast<pa_simple*>(pa_simple_), out_pcm, kPcmFrameBytes, &pa_err);
#endif
    if (rc < 0) {
        error_out = "Audio capture read failed: ";
#if DRIFTLESS_USE_PULSE_HEADERS
        error_out += pa_strerror(pa_err);
#else
        if (g_pf.strerror_fn) error_out += g_pf.strerror_fn(pa_err);
#endif
        return false;
    }
    return true;
}

uint64_t PulseCapture::capture_latency_us() const {
    if (!pa_simple_) return 0;
    int pa_err = 0;
#if DRIFTLESS_USE_PULSE_HEADERS
    return pa_simple_get_latency(static_cast<pa_simple*>(pa_simple_), &pa_err);
#else
    return g_pf.simple_get_latency ? g_pf.simple_get_latency(static_cast<pa_simple*>(pa_simple_), &pa_err) : 0;
#endif
}

} // namespace driftless
