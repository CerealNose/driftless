#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <audioclient.h>
#include <bcrypt.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include "stream.hpp"

#include <atomic>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

namespace {
using namespace driftless;
using Microsoft::WRL::ComPtr;

std::atomic<bool> running{true};
BOOL WINAPI stop(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    running = false;
    return TRUE;
}

void check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) {
        std::fprintf(stderr, "%s: HRESULT 0x%08lx\n", operation, static_cast<unsigned long>(hr));
        throw std::runtime_error("Check the default audio output and restart the sender.");
    }
}

class Loopback {
    ComPtr<IAudioClient> client_;
    ComPtr<IAudioCaptureClient> capture_;

public:
    Loopback() {
        ComPtr<IMMDeviceEnumerator> devices;
        ComPtr<IMMDevice> output;
        check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                               IID_PPV_ARGS(devices.GetAddressOf())), "Create device enumerator");
        check(devices->GetDefaultAudioEndpoint(eRender, eConsole, &output), "Default output");
        check(output->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                               reinterpret_cast<void**>(client_.GetAddressOf())), "Activate output");

        // Let the shared Windows audio engine mix and resample to the wire format.
        WAVEFORMATEX format{WAVE_FORMAT_PCM, kChannels, kSampleRate, kSampleRate * 4, 4, 16, 0};
        const DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        check(client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 400000, 0, &format, nullptr),
              "Initialize WASAPI loopback");
        check(client_->GetService(IID_PPV_ARGS(capture_.GetAddressOf())), "Get capture service");
    }

    void start() { check(client_->Start(), "Start loopback"); }
    ~Loopback() { client_->Stop(); }

    template<class Send>
    void drain(Stream& stream, uint64_t token, Send send) {
        for (;;) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            HRESULT hr = capture_->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (hr == AUDCLNT_S_BUFFER_EMPTY) return;
            check(hr, "Read loopback");
            if (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) stream.interrupt();
            const auto* samples = (flags & AUDCLNT_BUFFERFLAGS_SILENT)
                ? nullptr : reinterpret_cast<const int16_t*>(data);
            stream.push(samples, frames, token, send);
            check(capture_->ReleaseBuffer(frames), "Release loopback");
        }
    }
};

struct Socket {
    SOCKET fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ~Socket() { if (fd != INVALID_SOCKET) closesocket(fd); }

    void send(const sockaddr_in& to, const void* data, int size) const {
        if (sendto(fd, static_cast<const char*>(data), size, 0,
                   reinterpret_cast<const sockaddr*>(&to), sizeof(to)) == SOCKET_ERROR) {
            int error = WSAGetLastError();
            if (error != WSAEWOULDBLOCK && error != WSAENETUNREACH)
                throw std::runtime_error("UDP send failed: " + std::to_string(error));
        }
    }
};

void serve(bool discover) {
    Socket udp;
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(kDefaultStreamPort);
    u_long nonblocking = 1;
    BOOL yes = TRUE;
    if (bind(udp.fd, reinterpret_cast<sockaddr*>(&local), sizeof(local)) ||
        ioctlsocket(udp.fd, FIONBIO, &nonblocking) ||
        (discover && setsockopt(udp.fd, SOL_SOCKET, SO_BROADCAST,
                                reinterpret_cast<const char*>(&yes), sizeof(yes))))
        throw std::runtime_error("Cannot initialize UDP port 48500: " + std::to_string(WSAGetLastError()));

    uint64_t token;
    do {
        if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&token), sizeof(token),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
            throw std::runtime_error("Cannot generate pairing token");
    } while (!token);

    DiscoveryBeacon beacon{};
    beacon.magic = kProtocolMagic;
    beacon.msg_type = 0x10;
    beacon.stream_port = kDefaultStreamPort;
    gethostname(beacon.hostname, sizeof(beacon.hostname) - 1);
    sockaddr_in broadcast{};
    broadcast.sin_family = AF_INET;
    broadcast.sin_port = htons(kDefaultDiscoveryPort);
    broadcast.sin_addr.s_addr = INADDR_BROADCAST;

    std::printf("Pair using this PC's IPv4 address, port %u and token %016llx\n"
                "Default output audio will stream on pairing. Ctrl+C to stop.\n",
                unsigned(kDefaultStreamPort), static_cast<unsigned long long>(token));
    std::fflush(stdout);
    std::optional<Loopback> capture;
    std::optional<Stream> stream;
    sockaddr_in peer{};
    uint64_t last_seen = 0, next_beacon = 0;

    while (running) {
        const auto now = monotonic_now_us();
        if (capture && now - last_seen > 5000000) {
            capture.reset();
            stream.reset();
            std::puts("Receiver timed out. Capture stopped.");
        }
        if (discover && !capture && now >= next_beacon) {
            udp.send(broadcast, &beacon, sizeof(beacon));
            next_beacon = now + 2000000;
        }

        // Bound control work so incoming traffic cannot starve audio capture.
        for (int i = 0; i < 32; ++i) {
            sockaddr_in from{};
            int len = sizeof(from);
            TelemetryPacket pkt{};
            int n = recvfrom(udp.fd, reinterpret_cast<char*>(&pkt), sizeof(pkt), 0,
                             reinterpret_cast<sockaddr*>(&from), &len);
            if (n == SOCKET_ERROR) {
                int error = WSAGetLastError();
                if (error == WSAEWOULDBLOCK) break;
                if (error == WSAEMSGSIZE || error == WSAECONNRESET) continue;
                throw std::runtime_error("UDP receive failed: " + std::to_string(error));
            }
            if (n != sizeof(pkt) || pkt.magic != kProtocolMagic || pkt.session_token != token) continue;
            if (capture && (peer.sin_addr.s_addr != from.sin_addr.s_addr || peer.sin_port != from.sin_port))
                continue;
            if (pkt.msg_type == kMsgHello) {
                if (!capture) {
                    peer = from;
                    stream.emplace();
                    capture.emplace();
                    capture->start();
                    std::puts("Streaming default output.");
                }
            } else if (capture && pkt.msg_type == kMsgTelemetry) {
                stream->adapt(pkt);
            } else if (capture && pkt.msg_type == kMsgGoodbye) {
                capture.reset();
                stream.reset();
                std::puts("Disconnected. Capture stopped.");
                continue;
            } else {
                continue;
            }
            last_seen = now;
            TelemetryPacket ack{};
            ack.magic = kProtocolMagic;
            ack.msg_type = kMsgServerAck;
            ack.session_token = token;
            ack.echo_tx_timestamp_us = pkt.client_timestamp_us;
            ack.client_timestamp_us = monotonic_now_us();
            udp.send(peer, &ack, sizeof(ack));
        }

        if (capture) {
            capture->drain(*stream, token, [&](const uint8_t* bytes, size_t size) {
                udp.send(peer, bytes, static_cast<int>(size));
            });
        }
        Sleep(capture ? 2 : 20);
    }
}
} // namespace

int main(int argc, char** argv) {
    std::string_view arg = argc > 1 ? argv[1] : "";
    if (argc > 2 || (argc == 2 && arg != "--discover" && arg != "--check-device")) {
        std::puts("Usage: driftless-pc [--discover | --check-device]");
        return arg == "--help" ? 0 : 2;
    }
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa)) return 1;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        WSACleanup();
        return 1;
    }
    int result = 0;
    try {
        if (arg == "--check-device") {
            Loopback device;
            std::puts("WASAPI loopback ready: 48 kHz stereo PCM.");
        } else {
            SetConsoleCtrlHandler(stop, TRUE);
            serve(arg == "--discover");
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        result = 1;
    }
    CoUninitialize();
    WSACleanup();
    return result;
}
