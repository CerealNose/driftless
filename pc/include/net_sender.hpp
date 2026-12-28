#pragma once

#include "protocol.hpp"

#include <cstdint>
#include <netinet/in.h>
#include <string>
#include <vector>

namespace driftless {

struct NetworkInterfaceInfo {
    std::string name;
    std::string ipv4;
    std::string broadcast_ipv4;
    bool is_tailscale = false;
};

struct ClientTelemetryState {
    bool connected = false;
    std::string client_ip;
    uint16_t client_port = 0;
    bool via_tailscale = false;
    uint64_t last_heard_us = 0;
    uint32_t rtt_us = 0;
    uint16_t loss_permille = 0;
    uint16_t jitter_us = 0;
    uint16_t buffer_fill_ms = 0;
    uint16_t late_drops_total = 0;
    uint8_t target_buffer_ms = 15;
    bool poor_signal = false;
};

class NetSender {
public:
    NetSender() = default;
    ~NetSender();

    NetSender(const NetSender&) = delete;
    NetSender& operator=(const NetSender&) = delete;

    bool init(uint16_t listen_port, uint64_t session_token, const std::string& fixed_target_ip,
              std::string& error_out);
    void close_sockets();

    // Polls incoming HELLO / TELEMETRY / GOODBYE packets (non-blocking).
    void poll_incoming(uint64_t now_us);

    // Sends LAN discovery beacon every 2 seconds.
    void maybe_send_discovery(uint64_t now_us);

    // Sends an audio packet to the currently active client (if connected).
    bool send_audio_packet(uint32_t seq_num, uint64_t tx_us, uint8_t flags,
                           const uint8_t* payload, uint16_t payload_len);

    const ClientTelemetryState& telemetry() const { return telemetry_; }
    const std::vector<NetworkInterfaceInfo>& interfaces() const { return interfaces_; }
    std::string primary_lan_ip() const;
    std::string tailscale_ip() const;
    std::string hostname() const { return hostname_; }
    uint16_t port() const { return listen_port_; }
    uint64_t session_token() const { return session_token_; }

    static bool is_tailscale_ipv4(const std::string& ip);

private:
    void refresh_interfaces();
    void handle_telemetry_packet(const TelemetryPacket& pkt, const sockaddr_in& from, uint64_t now_us);
    void send_server_ack(const sockaddr_in& to, uint64_t echo_client_ts);

    int sock_fd_ = -1;
    int disc_fd_ = -1;
    uint16_t listen_port_ = kDefaultStreamPort;
    uint64_t session_token_ = 0;
    std::string hostname_;
    std::vector<NetworkInterfaceInfo> interfaces_;

    sockaddr_in peer_addr_{};
    bool has_peer_ = false;
    uint64_t last_beacon_us_ = 0;
    ClientTelemetryState telemetry_{};
};

} // namespace driftless
