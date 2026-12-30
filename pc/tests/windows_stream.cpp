#include "stream.hpp"

#include <cstdio>
#include <cstdlib>

using namespace driftless;

static void require(bool ok, const char* description) {
    if (!ok) {
        std::fprintf(stderr, "Failed: %s\n", description);
        std::exit(1);
    }
}

int main() {
    Stream stream;
    constexpr uint64_t token = 0xfedcba9876543210ULL;
    int error;
    std::unique_ptr<OpusDecoder, decltype(&opus_decoder_destroy)> decoder(
        opus_decoder_create(kSampleRate, kChannels, &error), opus_decoder_destroy);
    require(error == OPUS_OK, "decoder creation");

    uint32_t sequence = 0;
    bool discontinuity = true;
    auto receive = [&](const uint8_t* packet, size_t size) {
        AudioPacketHeader h{};
        require(size > sizeof(h) && size != sizeof(TelemetryPacket), "audio datagram size");
        std::memcpy(&h, packet, sizeof(h));
        require(h.magic == kProtocolMagic && h.session_token == token, "pairing");
        require(h.seq_num == sequence++ && h.audio_profile == kAudioProfileStereo10ms, "sequence/profile");
        require(h.payload_len == size - sizeof(h) && h.payload_len <= kMaxPayloadBytes, "payload");
        require(bool(h.version_flags & kFlagDiscontinuity) == discontinuity, "discontinuity");
        require(bool(h.version_flags & kFlagFec) == (stream.bitrate() < 192000), "FEC");
        discontinuity = false;
        int16_t pcm[kFrameSamples * kChannels];
        require(opus_decode(decoder.get(), packet + sizeof(h), h.payload_len, pcm,
                            kFrameSamples, 0) == kFrameSamples, "10 ms decode");
    };

    int16_t input[kFrameSamples * kChannels];
    for (size_t i = 0; i < kFrameSamples; ++i) {
        input[2 * i] = static_cast<int16_t>((i % 80) * 200);
        input[2 * i + 1] = -input[2 * i];
    }
    require(stream.bitrate() == 192000, "initial rate");
    stream.push(input, 100, token, receive);
    require(sequence == 0, "hold partial frame");
    stream.push(input + 200, 380, token, receive);
    require(sequence == 1, "join fragments");

    TelemetryPacket report{};
    auto test_rate = [&](int rate) {
        stream.adapt(report);
        require(stream.bitrate() == rate, "adaptive rate");
        stream.push(input, kFrameSamples, token, receive);
    };
    report.loss_permille = 5;
    test_rate(128000);
    report.loss_permille = 15;
    test_rate(96000);
    report.loss_permille = 25;
    test_rate(64000);
    report.loss_permille = 0;
    for (int i = 0; i < 7; ++i) test_rate(64000);
    test_rate(192000);
    report.jitter_us_div10 = 500;
    test_rate(128000);
    report.jitter_us_div10 = 1000;
    test_rate(96000);
    report.jitter_us_div10 = 1500;
    test_rate(64000);
    report.jitter_us_div10 = 0;
    report.target_buffer_ms = kTelFlagPoorSignal;
    test_rate(64000);

    stream.push(input, 300, token, receive);
    stream.interrupt();
    discontinuity = true;
    const auto before = sequence;
    stream.push(nullptr, 2 * kFrameSamples + 200, token, receive);
    require(sequence == before + 2, "discard stale partial frame and split silence");
}
