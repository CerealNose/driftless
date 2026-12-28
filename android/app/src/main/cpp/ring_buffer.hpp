#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace driftless {

// Lock-free Single-Producer Single-Consumer stereo S16LE sample ring buffer
// with a hard latency cap (Drop-Over-Delay) and active clock-drift tracking.
class SpscPcmRingBuffer {
public:
    // 8192 stereo frames (~170 ms physical capacity, power of 2 for fast masking)
    static constexpr uint32_t kCapacityFrames = 8192;
    static constexpr uint32_t kMask = kCapacityFrames - 1;

    void reset() {
        read_pos_.store(0, std::memory_order_relaxed);
        write_pos_.store(0, std::memory_order_relaxed);
        prebuffering_.store(true, std::memory_order_release);
        drift_counter_ = 0;
    }

    uint32_t available_frames() const {
        uint64_t w = write_pos_.load(std::memory_order_acquire);
        uint64_t r = read_pos_.load(std::memory_order_acquire);
        return (w >= r) ? static_cast<uint32_t>(w - r) : 0;
    }

    // Producer (Network Thread): pushes decoded stereo frames.
    // Enforces hard_cap_frames immediately so startup/bursts never build lag.
    uint32_t push(const int16_t* stereo_pcm, uint32_t frames, uint32_t hard_cap_frames) {
        uint64_t w = write_pos_.load(std::memory_order_relaxed);
        uint64_t r = read_pos_.load(std::memory_order_acquire);
        uint32_t used = static_cast<uint32_t>(w - r);

        uint32_t cap = std::min(kCapacityFrames, std::max(hard_cap_frames, frames * 2));
        uint32_t dropped = 0;
        if (used + frames > cap) {
            uint32_t overflow = (used + frames) - cap;
            if (overflow > used) overflow = used;
            read_pos_.store(r + overflow, std::memory_order_release);
            dropped = overflow;
        }

        for (uint32_t i = 0; i < frames; ++i) {
            uint32_t idx = static_cast<uint32_t>((w + i) & kMask) * 2;
            buf_[idx] = stereo_pcm[i * 2];
            buf_[idx + 1] = stereo_pcm[i * 2 + 1];
        }
        write_pos_.store(w + frames, std::memory_order_release);
        return dropped;
    }

    // Consumer (Oboe Real-Time Audio Thread): pops exact requested stereo frames.
    // Enforces hard_cap_frames so latency NEVER creeps upward.
    void pop(int16_t* out_stereo, uint32_t req_frames, uint32_t target_frames,
             uint32_t hard_cap_frames, uint32_t& out_late_dropped_frames,
             uint32_t& out_underrun_events) {
        uint64_t w = write_pos_.load(std::memory_order_acquire);
        uint64_t r = read_pos_.load(std::memory_order_relaxed);
        uint32_t avail = (w >= r) ? static_cast<uint32_t>(w - r) : 0;

        // Hard-cap Drop-Over-Delay: snap read cursor forward if queue exceeded ceiling
        if (avail > hard_cap_frames && avail > target_frames) {
            uint32_t skip = avail - target_frames;
            r += skip;
            read_pos_.store(r, std::memory_order_release);
            avail = target_frames;
            out_late_dropped_frames += skip;
            drift_counter_ = 0;
        }

        if (prebuffering_.load(std::memory_order_acquire)) {
            if (avail < target_frames) {
                std::memset(out_stereo, 0, req_frames * 2 * sizeof(int16_t));
                return;
            }
            prebuffering_.store(false, std::memory_order_release);
        }

        if (avail < req_frames) {
            // Underrun: copy what remains, zero-pad tail, and re-enter brief prebuffer
            for (uint32_t i = 0; i < avail; ++i) {
                uint32_t idx = static_cast<uint32_t>((r + i) & kMask) * 2;
                out_stereo[i * 2] = buf_[idx];
                out_stereo[i * 2 + 1] = buf_[idx + 1];
            }
            std::memset(out_stereo + avail * 2, 0, (req_frames - avail) * 2 * sizeof(int16_t));
            read_pos_.store(r + avail, std::memory_order_release);
            prebuffering_.store(true, std::memory_order_release);
            out_underrun_events++;
            drift_counter_ = 0;
            return;
        }

        // Active clock-drift compensation (+/- 1 stereo sample every ~30 callbacks when drifting)
        int32_t diff = static_cast<int32_t>(avail) - static_cast<int32_t>(target_frames);
        uint32_t consume = req_frames;
        bool dup_one = false;
        if (diff > 96 && avail >= req_frames + 1) {
            if (++drift_counter_ >= 16) {
                consume = req_frames + 1;
                drift_counter_ = 0;
            }
        } else if (diff < -96 && req_frames > 2) {
            if (--drift_counter_ <= -16) {
                consume = req_frames - 1;
                dup_one = true;
                drift_counter_ = 0;
            }
        } else {
            drift_counter_ = 0;
        }

        if (consume == req_frames) {
            for (uint32_t i = 0; i < req_frames; ++i) {
                uint32_t idx = static_cast<uint32_t>((r + i) & kMask) * 2;
                out_stereo[i * 2] = buf_[idx];
                out_stereo[i * 2 + 1] = buf_[idx + 1];
            }
        } else if (consume > req_frames) {
            // Skip 1 sample cleanly at the end of the burst
            for (uint32_t i = 0; i < req_frames; ++i) {
                uint32_t idx = static_cast<uint32_t>((r + i) & kMask) * 2;
                out_stereo[i * 2] = buf_[idx];
                out_stereo[i * 2 + 1] = buf_[idx + 1];
            }
        } else if (dup_one) {
            for (uint32_t i = 0; i < consume; ++i) {
                uint32_t idx = static_cast<uint32_t>((r + i) & kMask) * 2;
                out_stereo[i * 2] = buf_[idx];
                out_stereo[i * 2 + 1] = buf_[idx + 1];
            }
            uint32_t last_idx = static_cast<uint32_t>((r + consume - 1) & kMask) * 2;
            out_stereo[(req_frames - 1) * 2] = buf_[last_idx];
            out_stereo[(req_frames - 1) * 2 + 1] = buf_[last_idx + 1];
        }

        read_pos_.store(r + consume, std::memory_order_release);
    }

private:
    int16_t buf_[kCapacityFrames * 2]{};
    alignas(64) std::atomic<uint64_t> read_pos_{0};
    alignas(64) std::atomic<uint64_t> write_pos_{0};
    std::atomic<bool> prebuffering_{true};
    int drift_counter_ = 0;
};

} // namespace driftless
