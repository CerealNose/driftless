#include "net_sender.hpp"
#include "opus_codec.hpp"
#include "protocol.hpp"
#include "pulse_capture.hpp"
#include "pulse_mic.hpp"

#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace {
std::atomic<bool> g_running{true};

void handle_signal(int) {
    g_running.store(false, std::memory_order_relaxed);
}

uint64_t generate_random_token() {
    std::random_device rd;
    uint64_t hi = static_cast<uint64_t>(rd());
    uint64_t lo = static_cast<uint64_t>(rd());
    uint64_t tok = (hi << 32) ^ lo;
    return tok == 0 ? 0x44524946544C4553ULL : tok;
}

std::string to_hex_token(uint64_t token) {
    std::ostringstream oss;
    oss << std::hex << std::setw(16) << std::setfill('0') << token;
    return oss.str();
}

std::string get_token_file_path() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    std::string base;
    if (xdg && *xdg) {
        base = xdg;
    } else if (const char* home = std::getenv("HOME"); home && *home) {
        base = std::string(home) + "/.config";
    } else {
        return {};
    }
    std::string dir = base + "/driftless";
    mkdir(base.c_str(), 0700);
    mkdir(dir.c_str(), 0700);
    return dir + "/token";
}

uint64_t load_or_create_persistent_token(bool rotate) {
    std::string path = get_token_file_path();
    if (!rotate && !path.empty()) {
        std::ifstream in(path);
        std::string hex;
        if (in >> hex && !hex.empty()) {
            try {
                uint64_t parsed = std::stoull(hex, nullptr, 16);
                if (parsed != 0) return parsed;
            } catch (...) {
            }
        }
    }

    uint64_t tok = generate_random_token();
    if (!path.empty()) {
        std::ofstream out(path, std::ios::trunc);
        if (out) {
            out << to_hex_token(tok) << "\n";
            out.close();
            chmod(path.c_str(), 0600);
        }
    }
    return tok;
}

void print_usage() {
    std::cout << "Usage: driftless-pc [options]\n"
              << "  --port <port>         UDP port to listen/stream (default: 48500)\n"
              << "  --target <ip>         Optional direct phone IP (LAN or Tailscale 100.x.y.z)\n"
              << "  --token <hex>         Explicit non-zero 64-bit hex session token\n"
              << "  --rotate-token        Generate and persist a new pairing token\n"
              << "  --private             Omit pairing token from LAN discovery beacons\n"
              << "  --bitrate <bps>       Initial Opus bitrate 48000..320000 (default: 192000)\n"
              << "  --no-virtual-sink     Tap current speaker monitor instead of muting PC speakers\n"
              << "  --no-mic              Disable virtual PC microphone (Driftless_Phone_Mic)\n"
              << "  --mic-default         Set Driftless_Phone_Mic as system default input source\n"
              << "  --mic-gain <pct>      Virtual mic source volume 50..250% (default: 100)\n"
              << "  --no-fec              Disable Opus In-Band FEC on poor connections\n"
              << "  --json-status         Emit machine-readable JSON telemetry every 500 ms\n"
              << "  --help                Show this help\n";
}

} // namespace

int main(int argc, char** argv) {
    uint16_t port = driftless::kDefaultStreamPort;
    std::string fixed_target;
    bool has_explicit_token = false;
    uint64_t explicit_token = 0;
    bool rotate_token = false;
    bool private_discovery = false;
    int bitrate = 192000;
    bool use_virtual_sink = true;
    bool enable_mic = true;
    bool mic_default = false;
    int mic_gain_pct = 100;
    bool allow_fec = true;
    bool json_status = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--port" && i + 1 < argc) {
            port = static_cast<uint16_t>(std::stoi(argv[++i]));
        } else if (arg == "--target" && i + 1 < argc) {
            fixed_target = argv[++i];
        } else if (arg == "--token" && i + 1 < argc) {
            explicit_token = std::stoull(argv[++i], nullptr, 16);
            has_explicit_token = true;
        } else if (arg == "--rotate-token") {
            rotate_token = true;
        } else if (arg == "--private") {
            private_discovery = true;
        } else if (arg == "--bitrate" && i + 1 < argc) {
            bitrate = std::stoi(argv[++i]);
        } else if (arg == "--no-virtual-sink") {
            use_virtual_sink = false;
        } else if (arg == "--no-mic") {
            enable_mic = false;
        } else if (arg == "--mic-default") {
            mic_default = true;
        } else if (arg == "--mic-gain" && i + 1 < argc) {
            mic_gain_pct = std::stoi(argv[++i]);
        } else if (arg == "--no-fec") {
            allow_fec = false;
        } else if (arg == "--json-status") {
            json_status = true;
        } else if (arg == "--help" || arg == "-h") {
            print_usage();
            return 0;
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            print_usage();
            return 1;
        }
    }

    if (has_explicit_token && explicit_token == 0) {
        std::cerr << "Error: --token cannot be zero.\n";
        return 1;
    }

    uint64_t token = has_explicit_token
                         ? explicit_token
                         : load_or_create_persistent_token(rotate_token);

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    driftless::NetSender sender;
    std::string err;
    if (!sender.init(port, token, fixed_target, private_discovery, err)) {
        std::cerr << "Network init error: " << err << "\n";
        return 1;
    }

    driftless::AdaptiveOpusEncoder encoder;
    if (!encoder.init(bitrate, allow_fec, err)) {
        std::cerr << "Opus init error: " << err << "\n";
        return 1;
    }

    driftless::PulseCapture capture;
    if (!capture.start(use_virtual_sink, err)) {
        std::cerr << "Audio capture error: " << err << "\n";
        return 1;
    }

    driftless::PulseMic virtual_mic;
    if (enable_mic) {
        if (virtual_mic.start(mic_default, mic_gain_pct, err)) {
            sender.set_mic_callback([&virtual_mic](uint32_t seq, uint8_t flags,
                                                   const uint8_t* data, uint16_t len) {
                virtual_mic.push_opus_frame(seq, flags, data, len);
            });
        } else {
            std::cerr << "Warning: virtual mic unavailable: " << err << "\n";
        }
    }

    std::string lan_ip = sender.primary_lan_ip();
    std::string ts_ip = sender.tailscale_ip();
    std::string hex_tok = to_hex_token(token);

    std::ostringstream uri;
    uri << "driftless://" << lan_ip << ":" << port << "?token=" << hex_tok
        << "&name=" << sender.hostname();
    if (!ts_ip.empty()) uri << "&ts=" << ts_ip;

    if (json_status) {
        std::cout << "{\"event\":\"started\",\"lan_ip\":\"" << lan_ip << "\",\"tailscale_ip\":\""
                  << ts_ip << "\",\"port\":" << port << ",\"token\":\"" << hex_tok
                  << "\",\"hostname\":\"" << sender.hostname() << "\",\"uri\":\"" << uri.str()
                  << "\",\"virtual_sink\":" << (capture.is_virtual_sink_active() ? "true" : "false")
                  << ",\"virtual_mic\":" << (virtual_mic.is_active() ? "true" : "false")
                  << ",\"private\":" << (private_discovery ? "true" : "false") << "}" << std::endl;
    } else {
        std::cout << "=====================================================\n"
                  << " Driftless PC Audio Bridge (Zero-Lag Mode)\n"
                  << "=====================================================\n"
                  << " Audio Source : " << capture.active_source_name() << "\n"
                  << " Virtual Mic  : " << (virtual_mic.is_active() ? "Driftless_Phone_Mic" : "(disabled)") << "\n"
                  << " LAN IP       : " << lan_ip << ":" << port << "\n"
                  << " Tailscale IP : " << (ts_ip.empty() ? "(not detected)" : ts_ip + ":" + std::to_string(port)) << "\n"
                  << " Session Token: " << hex_tok
                  << (private_discovery ? " (private: hidden from LAN broadcast)" : "") << "\n"
                  << " Pairing URI  : " << uri.str() << "\n"
                  << "=====================================================\n"
                  << " Waiting for Android app connection (Ctrl+C to quit & restore audio)...\n";
    }

    std::vector<int16_t> pcm_buf(driftless::kFrameSamples * driftless::kChannels);
    uint8_t opus_buf[driftless::kMaxPayloadBytes];
    uint32_t seq_num = 1;
    uint64_t last_status_us = driftless::monotonic_now_us();
    bool was_connected = false;

    while (g_running.load(std::memory_order_relaxed)) {
        if (!capture.read_frame(pcm_buf.data(), err)) {
            if (g_running.load(std::memory_order_relaxed)) {
                std::cerr << "Capture stopped: " << err << "\n";
            }
            break;
        }

        uint64_t now_us = driftless::monotonic_now_us();
        auto tel = sender.telemetry();
        if (tel.connected) {
            encoder.adapt_to_network(tel.loss_permille, tel.jitter_us);
            int encoded_len = encoder.encode_frame(pcm_buf.data(), opus_buf, sizeof(opus_buf));
            if (encoded_len > 0) {
                uint8_t flags = driftless::kFlagOpus;
                if (encoder.fec_enabled()) flags |= driftless::kFlagFec;
                if (!was_connected) flags |= driftless::kFlagDiscontinuity;
                sender.send_audio_packet(seq_num++, now_us, flags, opus_buf,
                                         static_cast<uint16_t>(encoded_len));
            }
            was_connected = true;
        } else {
            was_connected = false;
        }

        if (now_us - last_status_us >= 500'000ULL) {
            last_status_us = now_us;
            double loss_pct = static_cast<double>(tel.loss_permille) / 10.0;
            double rtt_ms = static_cast<double>(tel.rtt_us) / 1000.0;
            double jit_ms = static_cast<double>(tel.jitter_us) / 1000.0;

            if (json_status) {
                std::cout << "{\"event\":\"telemetry\",\"connected\":"
                          << (tel.connected ? "true" : "false") << ",\"client_ip\":\""
                          << tel.client_ip << "\",\"tailscale\":"
                          << (tel.via_tailscale ? "true" : "false") << ",\"rtt_ms\":"
                          << std::fixed << std::setprecision(1) << rtt_ms << ",\"jitter_ms\":"
                          << jit_ms << ",\"loss_pct\":" << loss_pct << ",\"bitrate_kbps\":"
                          << (encoder.current_bitrate_bps() / 1000) << ",\"fec\":"
                          << (encoder.fec_enabled() ? "true" : "false") << ",\"poor_signal\":"
                          << (tel.poor_signal ? "true" : "false") << ",\"buffer_ms\":"
                          << tel.buffer_fill_ms << ",\"late_drops\":" << tel.late_drops_total
                          << ",\"mic_rx\":" << (virtual_mic.is_receiving_audio() ? "true" : "false")
                          << "}"
                          << std::endl;
            } else if (tel.connected) {
                std::cout << "\r[" << (tel.via_tailscale ? "Tailscale" : "LAN") << " "
                          << tel.client_ip << "] RTT: " << std::fixed << std::setprecision(1)
                          << rtt_ms << "ms | Jitter: " << jit_ms << "ms | Loss: " << loss_pct
                          << "% | Opus: " << (encoder.current_bitrate_bps() / 1000) << "kbps"
                          << (encoder.fec_enabled() ? "+FEC" : "")
                          << (virtual_mic.is_receiving_audio() ? " | Mic:RX" : "")
                          << (tel.poor_signal ? "  [POOR SIGNAL!]" : "                ")
                          << std::flush;
            }
        }
    }

    capture.stop();
    sender.set_mic_callback(nullptr);
    sender.close_sockets();
    virtual_mic.stop();
    if (!json_status) {
        std::cout << "\nRestored original PC audio output. Goodbye!\n";
    }
    return 0;
}
