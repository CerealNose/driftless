#include "net_sender.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netinet/ip.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace driftless {

namespace {

bool set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

} // namespace

NetSender::~NetSender() {
    close_sockets();
}

bool NetSender::is_tailscale_ipv4(const std::string& ip) {
    in_addr addr{};
    if (inet_pton(AF_INET, ip.c_str(), &addr) != 1) return false;
    uint32_t host = ntohl(addr.s_addr);
    // Tailscale CGNAT range: 100.64.0.0/10 (0x64400000 .. 0x647FFFFF)
    return (host & 0xFFC00000u) == 0x64400000u;
}

void NetSender::refresh_interfaces() {
    std::vector<NetworkInterfaceInfo> scanned;
    ifaddrs* ifap = nullptr;
    if (getifaddrs(&ifap) != 0 || !ifap) return;

    for (ifaddrs* it = ifap; it != nullptr; it = it->ifa_next) {
        if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET) continue;
        std::string name = it->ifa_name ? it->ifa_name : "";
        if (name == "lo") continue;

        char ip_buf[INET_ADDRSTRLEN]{};
        auto* sin = reinterpret_cast<sockaddr_in*>(it->ifa_addr);
        if (!inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof(ip_buf))) continue;

        NetworkInterfaceInfo info;
        info.name = name;
        info.ipv4 = ip_buf;
        info.is_tailscale = (name.rfind("tailscale", 0) == 0) || is_tailscale_ipv4(info.ipv4);

        if (it->ifa_broadaddr && it->ifa_broadaddr->sa_family == AF_INET) {
            char b_buf[INET_ADDRSTRLEN]{};
            auto* bsin = reinterpret_cast<sockaddr_in*>(it->ifa_broadaddr);
            if (inet_ntop(AF_INET, &bsin->sin_addr, b_buf, sizeof(b_buf))) {
                info.broadcast_ipv4 = b_buf;
            }
        }
        scanned.push_back(std::move(info));
    }
    freeifaddrs(ifap);

    std::lock_guard<std::mutex> lock(state_mutex_);
    interfaces_ = std::move(scanned);
}

std::string NetSender::primary_lan_ip() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    for (const auto& iface : interfaces_) {
        if (!iface.is_tailscale) return iface.ipv4;
    }
    return interfaces_.empty() ? "127.0.0.1" : interfaces_.front().ipv4;
}

std::string NetSender::tailscale_ip() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    for (const auto& iface : interfaces_) {
        if (iface.is_tailscale) return iface.ipv4;
    }
    return {};
}

ClientTelemetryState NetSender::telemetry() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return telemetry_;
}

bool NetSender::init(uint16_t listen_port, uint64_t session_token,
                     const std::string& fixed_target_ip, bool private_discovery,
                     std::string& error_out) {
    close_sockets();
    if (session_token == 0) {
        error_out = "Session token must be non-zero";
        return false;
    }

    listen_port_ = listen_port;
    session_token_ = session_token;
    private_discovery_ = private_discovery;

    char host_buf[64]{};
    if (gethostname(host_buf, sizeof(host_buf) - 1) == 0) {
        hostname_ = host_buf;
    } else {
        hostname_ = "ubuntu-pc";
    }

    refresh_interfaces();

    sock_fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_fd_ < 0) {
        error_out = "Failed to create UDP socket: " + std::string(strerror(errno));
        return false;
    }

    int reuse = 1;
    setsockopt(sock_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    // Request low-delay DSCP Expedited Forwarding (0xB8) for Wi-Fi WMM priority
    int tos = 0xB8;
    setsockopt(sock_fd_, IPPROTO_IP, IP_TOS, &tos, sizeof(tos));

    // Keep OS send buffer small so packets never sit queued in kernel memory
    int sndbuf = 32 * 1024;
    setsockopt(sock_fd_, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));

    set_nonblocking(sock_fd_);

    sockaddr_in bind_addr{};
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    bind_addr.sin_port = htons(listen_port_);

    if (bind(sock_fd_, reinterpret_cast<sockaddr*>(&bind_addr), sizeof(bind_addr)) < 0) {
        error_out = "Failed to bind UDP port " + std::to_string(listen_port_) + ": " +
                    strerror(errno);
        close_sockets();
        return false;
    }

    disc_fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (disc_fd_ >= 0) {
        int bcast = 1;
        setsockopt(disc_fd_, SOL_SOCKET, SO_BROADCAST, &bcast, sizeof(bcast));
        set_nonblocking(disc_fd_);
    }

    if (!fixed_target_ip.empty()) {
        sockaddr_in target{};
        target.sin_family = AF_INET;
        target.sin_port = htons(listen_port_);
        if (inet_pton(AF_INET, fixed_target_ip.c_str(), &target.sin_addr) != 1) {
            error_out = "Invalid target IP address: " + fixed_target_ip;
            close_sockets();
            return false;
        }
        std::lock_guard<std::mutex> lock(state_mutex_);
        peer_addr_ = target;
        has_peer_ = true;
        telemetry_.connected = true;
        telemetry_.client_ip = fixed_target_ip;
        telemetry_.client_port = listen_port_;
        telemetry_.via_tailscale = is_tailscale_ipv4(fixed_target_ip);
        telemetry_.last_heard_us = monotonic_now_us();
    }

    running_.store(true, std::memory_order_release);
    ctrl_thread_ = std::thread(&NetSender::ctrl_loop, this);
    return true;
}

void NetSender::set_mic_callback(MicPacketCallback cb) {
    std::lock_guard<std::mutex> lock(mic_cb_mutex_);
    mic_cb_ = std::move(cb);
}

void NetSender::close_sockets() {
    running_.store(false, std::memory_order_release);
    if (ctrl_thread_.joinable()) {
        ctrl_thread_.join();
    }
    if (sock_fd_ >= 0) {
        close(sock_fd_);
        sock_fd_ = -1;
    }
    if (disc_fd_ >= 0) {
        close(disc_fd_);
        disc_fd_ = -1;
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    has_peer_ = false;
    telemetry_ = ClientTelemetryState{};
}

void NetSender::ctrl_loop() {
    pollfd pfd{};
    pfd.fd = sock_fd_;
    pfd.events = POLLIN;

    while (running_.load(std::memory_order_acquire)) {
        poll(&pfd, 1, 50);
        if (!running_.load(std::memory_order_acquire)) break;

        uint64_t now_us = monotonic_now_us();
        poll_incoming(now_us);
        maybe_send_discovery(now_us);
        maybe_send_keepalive(now_us);
    }
}

void NetSender::send_server_ack(const sockaddr_in& to, uint64_t echo_client_ts) {
    TelemetryPacket ack{};
    ack.magic = kProtocolMagic;
    ack.msg_type = kMsgServerAck;
    ack.echo_tx_timestamp_us = echo_client_ts;
    ack.client_timestamp_us = monotonic_now_us();
    ack.session_token = session_token_;
    sendto(sock_fd_, &ack, sizeof(ack), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

void NetSender::handle_telemetry_packet(const TelemetryPacket& pkt, const sockaddr_in& from,
                                        uint64_t now_us) {
    if (pkt.magic != kProtocolMagic) return;
    if (pkt.session_token == 0 || pkt.session_token != session_token_) return;

    char ip_buf[INET_ADDRSTRLEN]{};
    inet_ntop(AF_INET, &from.sin_addr, ip_buf, sizeof(ip_buf));
    std::string from_ip(ip_buf);

    if (pkt.msg_type == kMsgGoodbye) {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (has_peer_ && from_ip == telemetry_.client_ip) {
            has_peer_ = false;
            telemetry_.connected = false;
        }
        return;
    }

    if (pkt.msg_type == kMsgHello || pkt.msg_type == kMsgTelemetry) {
        bool send_ack = (pkt.msg_type == kMsgHello);
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            peer_addr_ = from;
            has_peer_ = true;
            telemetry_.connected = true;
            telemetry_.client_ip = from_ip;
            telemetry_.client_port = ntohs(from.sin_port);
            telemetry_.via_tailscale = is_tailscale_ipv4(from_ip);
            telemetry_.last_heard_us = now_us;
            telemetry_.target_buffer_ms = static_cast<uint8_t>(pkt.target_buffer_ms & kTelBufferMask);

            if (!send_ack) {
                if (pkt.echo_tx_timestamp_us > 0 && now_us >= pkt.echo_tx_timestamp_us) {
                    uint64_t rtt = now_us - pkt.echo_tx_timestamp_us;
                    if (rtt < 5000000) {
                        telemetry_.rtt_us = static_cast<uint32_t>(rtt);
                    }
                }
                telemetry_.loss_permille = pkt.loss_permille;
                telemetry_.jitter_us = static_cast<uint16_t>(pkt.jitter_us_div10 * 10);
                telemetry_.buffer_fill_ms = pkt.buffer_fill_ms;
                telemetry_.late_drops_total += pkt.late_drops;
                telemetry_.poor_signal = (pkt.target_buffer_ms & kTelFlagPoorSignal) != 0;
            }
        }
        if (send_ack) {
            send_server_ack(from, pkt.client_timestamp_us);
        }
    }
}

void NetSender::poll_incoming(uint64_t now_us) {
    if (sock_fd_ < 0) return;
    uint8_t buf[sizeof(AudioPacketHeader) + kMaxPayloadBytes + 64];
    sockaddr_in from{};
    socklen_t from_len = sizeof(from);

    while (true) {
        ssize_t n = recvfrom(sock_fd_, buf, sizeof(buf), 0,
                             reinterpret_cast<sockaddr*>(&from), &from_len);
        if (n < 0) break;
        if (n == static_cast<ssize_t>(sizeof(TelemetryPacket))) {
            TelemetryPacket pkt{};
            std::memcpy(&pkt, buf, sizeof(pkt));
            if (pkt.magic == kProtocolMagic && pkt.msg_type >= kMsgHello &&
                pkt.msg_type <= kMsgServerAck) {
                handle_telemetry_packet(pkt, from, now_us);
                continue;
            }
        }
        if (n >= static_cast<ssize_t>(sizeof(AudioPacketHeader))) {
            AudioPacketHeader hdr{};
            std::memcpy(&hdr, buf, sizeof(hdr));
            if (hdr.magic == kProtocolMagic &&
                (hdr.version_flags & kFlagMicUplink) != 0 &&
                hdr.audio_profile == kAudioProfileMono10ms &&
                hdr.session_token != 0 && hdr.session_token == session_token_ &&
                hdr.payload_len <= kMaxPayloadBytes &&
                n >= static_cast<ssize_t>(sizeof(AudioPacketHeader) + hdr.payload_len)) {
                {
                    std::lock_guard<std::mutex> lock(state_mutex_);
                    if (has_peer_) telemetry_.last_heard_us = now_us;
                }
                MicPacketCallback cb;
                {
                    std::lock_guard<std::mutex> lock(mic_cb_mutex_);
                    cb = mic_cb_;
                }
                if (cb) {
                    cb(hdr.seq_num, hdr.version_flags, buf + sizeof(AudioPacketHeader),
                       hdr.payload_len);
                }
            }
        }
    }

    // Expire silent clients after 10 seconds without keepalive/telemetry
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (has_peer_ && (now_us - telemetry_.last_heard_us) > 10'000'000ULL) {
        has_peer_ = false;
        telemetry_.connected = false;
    }
}

void NetSender::maybe_send_discovery(uint64_t now_us) {
    if (disc_fd_ < 0) return;
    if (now_us - last_beacon_us_ < 2'000'000ULL) return;
    last_beacon_us_ = now_us;

    refresh_interfaces();

    DiscoveryBeacon beacon{};
    beacon.magic = kProtocolMagic;
    beacon.msg_type = 0x10;
    beacon.stream_port = listen_port_;
    beacon.session_token = private_discovery_ ? 0ULL : session_token_;
    std::strncpy(beacon.hostname, hostname_.c_str(), sizeof(beacon.hostname) - 1);
    std::string ts_ip = tailscale_ip();
    std::strncpy(beacon.tailscale_ip, ts_ip.c_str(), sizeof(beacon.tailscale_ip) - 1);

    std::vector<NetworkInterfaceInfo> snapshot;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        snapshot = interfaces_;
    }

    for (const auto& iface : snapshot) {
        if (iface.is_tailscale || iface.broadcast_ipv4.empty()) continue;
        sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_port = htons(kDefaultDiscoveryPort);
        if (inet_pton(AF_INET, iface.broadcast_ipv4.c_str(), &dst.sin_addr) == 1) {
            sendto(disc_fd_, &beacon, sizeof(beacon), 0,
                   reinterpret_cast<const sockaddr*>(&dst), sizeof(dst));
        }
    }
}

void NetSender::maybe_send_keepalive(uint64_t now_us) {
    if (sock_fd_ < 0) return;
    sockaddr_in target{};
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (!has_peer_) return;
        if (now_us - last_outbound_us_ < 1'000'000ULL) return;
        last_outbound_us_ = now_us;
        target = peer_addr_;
    }
    send_server_ack(target, 0);
}

bool NetSender::send_audio_packet(uint32_t seq_num, uint64_t tx_us, uint8_t flags,
                                  const uint8_t* payload, uint16_t payload_len) {
    if (sock_fd_ < 0 || payload_len > kMaxPayloadBytes) return false;

    sockaddr_in target{};
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (!has_peer_) return false;
        target = peer_addr_;
        last_outbound_us_ = tx_us;
    }

    uint8_t packet[sizeof(AudioPacketHeader) + kMaxPayloadBytes];
    AudioPacketHeader hdr{};
    hdr.magic = kProtocolMagic;
    hdr.version_flags = static_cast<uint8_t>((kProtocolVersion & 0x0F) | flags);
    hdr.audio_profile = 0x01;
    hdr.seq_num = seq_num;
    hdr.tx_timestamp_us = tx_us;
    hdr.payload_len = payload_len;
    hdr.session_token = session_token_;

    std::memcpy(packet, &hdr, sizeof(hdr));
    std::memcpy(packet + sizeof(hdr), payload, payload_len);

    ssize_t sent = sendto(sock_fd_, packet, sizeof(hdr) + payload_len, 0,
                          reinterpret_cast<const sockaddr*>(&target), sizeof(target));
    return sent > 0;
}

} // namespace driftless
