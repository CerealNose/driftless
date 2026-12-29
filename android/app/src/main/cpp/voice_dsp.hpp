#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace driftless {

enum class MicBoostMode : int {
    kNatural = 0,
    kClear = 1,
    kFarField = 2,
};

// Zero-allocation real-time 48 kHz mono vocal DSP chain:
// 1. 95 Hz 2nd-order Butterworth High-Pass Filter
// 2. 3 kHz Vocal Presence Peaking EQ
// 3. Soft Downward Expander / Noise Gate (-44 dBFS)
// 4. Speech-Gated Adaptive AGC + Broadcast Compressor
// 5. -1.0 dBFS Brickwall Limiter
class VoiceDsp {
public:
    static constexpr float kSampleRateF = 48000.0f;

    void init(int boost_mode) {
        reset();
        set_mode(boost_mode);
    }

    void reset() {
        hpf_.reset();
        presence_.reset();
        gate_env2_ = 1e-8f;
        gate_gain_ = 1.0f;
        agc_gain_db_ = 0.0f;
        comp_env_ = 0.0f;
        lim_gain_ = 1.0f;
    }

    void set_mode(int boost_mode) {
        mode_ = std::clamp(boost_mode, 0, 2);
        compute_hpf(95.0f, 0.70710678f);
        float presence_db = (mode_ == 0) ? 0.0f : (mode_ == 1 ? 2.5f : 3.5f);
        compute_presence(3000.0f, 0.9f, presence_db);
    }

    int mode() const { return mode_; }

    // Processes `count` mono S16LE samples in-place. Must be called on the audio thread.
    void process_inplace(int16_t* pcm, uint32_t count) {
        if (!pcm || count == 0) return;

        // Mode parameters
        const float makeup_db = (mode_ == 0) ? 0.0f : (mode_ == 1 ? 8.0f : 14.0f);
        const float target_db = (mode_ == 0) ? -18.0f : (mode_ == 1 ? -16.0f : -14.0f);
        const float max_agc_db = (mode_ == 0) ? 6.0f : (mode_ == 1 ? 10.0f : 16.0f);
        const float comp_thresh_db = (mode_ == 0) ? -18.0f : (mode_ == 1 ? -20.0f : -24.0f);
        const float comp_ratio = (mode_ == 0) ? 2.0f : (mode_ == 1 ? 3.0f : 3.5f);

        // Time constants @ 48 kHz
        constexpr float kGateAtk = 1.0f - 0.99308f; // ~3 ms
        constexpr float kGateRel = 1.0f - 0.99974f; // ~80 ms
        constexpr float kCompAtk = 1.0f - 0.99584f; // ~5 ms
        constexpr float kCompRel = 1.0f - 0.99985f; // ~140 ms
        constexpr float kLimAtk = 1.0f - 0.9011f;   // ~0.2 ms
        constexpr float kLimRel = 1.0f - 0.99954f;  // ~45 ms
        constexpr float kLimCeil = 0.89125f;        // -1.0 dBFS

        // Pass 1: HPF + Presence EQ + Downward Expander + accumulate speech energy for AGC
        double frame_energy = 0.0;
        float work[1024];
        if (count > 1024) return; // safety guard; 10ms = 480 samples

        for (uint32_t i = 0; i < count; ++i) {
            float x = static_cast<float>(pcm[i]) / 32768.0f;
            x = hpf_.process(x);
            x = presence_.process(x);

            float x2 = x * x;
            float alpha = (x2 > gate_env2_) ? kGateAtk : kGateRel;
            gate_env2_ += alpha * (x2 - gate_env2_);
            float env_db = 10.0f * std::log10(gate_env2_ + 1e-10f);

            // Soft downward expansion below -44 dBFS (floor -18 dB)
            float target_gate = 1.0f;
            if (env_db < -44.0f) {
                float below = -44.0f - env_db;
                float atten_db = std::min(18.0f, below * 1.5f);
                target_gate = db_to_lin(-atten_db);
            }
            gate_gain_ += 0.02f * (target_gate - gate_gain_);
            x *= gate_gain_;

            work[i] = x;
            frame_energy += static_cast<double>(x) * static_cast<double>(x);
        }

        // Speech-gated Adaptive AGC update once per frame (~10 ms)
        float frame_rms = std::sqrt(static_cast<float>(frame_energy / static_cast<double>(count)) + 1e-10f);
        float frame_db = 20.0f * std::log10(frame_rms + 1e-8f);
        if (frame_db > -40.0f) {
            float desired_agc = std::clamp(target_db - (frame_db + makeup_db), 0.0f, max_agc_db);
            float rate = (desired_agc > agc_gain_db_) ? 0.025f : 0.08f;
            agc_gain_db_ += rate * (desired_agc - agc_gain_db_);
        }

        const float pre_comp_lin = db_to_lin(makeup_db + agc_gain_db_);

        // Pass 2: Boost + Voice Compressor + Brickwall Limiter
        for (uint32_t i = 0; i < count; ++i) {
            float x = work[i] * pre_comp_lin;
            float abs_x = std::fabs(x);

            float c_alpha = (abs_x > comp_env_) ? kCompAtk : kCompRel;
            comp_env_ += c_alpha * (abs_x - comp_env_);
            float c_db = 20.0f * std::log10(comp_env_ + 1e-8f);
            if (c_db > comp_thresh_db) {
                float over = c_db - comp_thresh_db;
                float red_db = over * (1.0f - 1.0f / comp_ratio);
                x *= db_to_lin(-red_db);
            }

            // Brickwall limiter (-1.0 dBFS)
            float peak_x = std::fabs(x);
            float target_lim = (peak_x > kLimCeil) ? (kLimCeil / peak_x) : 1.0f;
            float l_alpha = (target_lim < lim_gain_) ? kLimAtk : kLimRel;
            lim_gain_ += l_alpha * (target_lim - lim_gain_);
            x *= lim_gain_;

            // Soft safety clamp so int16 never wraps
            if (x > 0.96f) x = 0.96f + 0.03f * std::tanh((x - 0.96f) * 10.0f);
            else if (x < -0.96f) x = -0.96f + 0.03f * std::tanh((x + 0.96f) * 10.0f);

            int32_t out_s = static_cast<int32_t>(std::lrintf(x * 32767.0f));
            pcm[i] = static_cast<int16_t>(std::clamp(out_s, -32767, 32767));
        }
    }

private:
    struct Biquad {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
        float a1 = 0.0f, a2 = 0.0f;
        float z1 = 0.0f, z2 = 0.0f;

        void reset() { z1 = z2 = 0.0f; }

        float process(float x) {
            float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    static float db_to_lin(float db) {
        return std::pow(10.0f, db / 20.0f);
    }

    void compute_hpf(float fc, float q) {
        constexpr float kTwoPi = 6.28318530718f;
        float w0 = kTwoPi * fc / kSampleRateF;
        float cos_w0 = std::cos(w0);
        float alpha = std::sin(w0) / (2.0f * q);
        float a0 = 1.0f + alpha;

        hpf_.b0 = ((1.0f + cos_w0) * 0.5f) / a0;
        hpf_.b1 = (-(1.0f + cos_w0)) / a0;
        hpf_.b2 = hpf_.b0;
        hpf_.a1 = (-2.0f * cos_w0) / a0;
        hpf_.a2 = (1.0f - alpha) / a0;
    }

    void compute_presence(float f0, float q, float gain_db) {
        if (std::fabs(gain_db) < 0.05f) {
            presence_.b0 = 1.0f;
            presence_.b1 = presence_.b2 = presence_.a1 = presence_.a2 = 0.0f;
            return;
        }
        constexpr float kTwoPi = 6.28318530718f;
        float A = std::pow(10.0f, gain_db / 40.0f);
        float w0 = kTwoPi * f0 / kSampleRateF;
        float cos_w0 = std::cos(w0);
        float alpha = std::sin(w0) / (2.0f * q);
        float a0 = 1.0f + alpha / A;

        presence_.b0 = (1.0f + alpha * A) / a0;
        presence_.b1 = (-2.0f * cos_w0) / a0;
        presence_.b2 = (1.0f - alpha * A) / a0;
        presence_.a1 = (-2.0f * cos_w0) / a0;
        presence_.a2 = (1.0f - alpha / A) / a0;
    }

    int mode_ = 1;
    Biquad hpf_{};
    Biquad presence_{};
    float gate_env2_ = 1e-8f;
    float gate_gain_ = 1.0f;
    float agc_gain_db_ = 0.0f;
    float comp_env_ = 0.0f;
    float lim_gain_ = 1.0f;
};

} // namespace driftless
