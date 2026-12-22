#include "app/voice_synth.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace edgecase::app {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kInvSr = 1.0f / static_cast<float>(VoiceSynth::kSampleRate);

struct PhonemeSeg {
    uint16_t duration_ms;
    float voiced_gain;
    float noise_gain;
    float noise_hz;
    uint8_t noise_is_hp;  // 0 = bandpass, 1 = highpass
    float f0_start;
    float f0_end;
    float f1_hz;
    float f1_q;
    float f2_hz;
    float f2_q;
    float f3_hz;
    float f3_q;
};

// "FIGHT!" — /f/ -> /a/ -> /I/ -> stop -> /t/
constexpr PhonemeSeg kScriptFight[] = {
    {62u,  0.00f, 0.72f, 4100.0f, 0u, 144.0f, 144.0f, 480.0f, 5.0f, 1400.0f, 6.0f, 2550.0f, 7.0f},
    {115u, 1.00f, 0.04f, 3800.0f, 0u, 146.0f, 138.0f, 740.0f, 7.0f, 1120.0f, 8.0f, 2480.0f, 8.0f},
    {130u, 0.95f, 0.03f, 3800.0f, 0u, 138.0f, 112.0f, 390.0f, 7.5f, 2050.0f, 9.0f, 2600.0f, 8.5f},
    {22u,  0.00f, 0.00f, 4000.0f, 1u, 112.0f, 110.0f, 400.0f, 5.0f, 1800.0f, 6.0f, 2600.0f, 7.0f},
    {38u,  0.00f, 0.85f, 4400.0f, 1u, 110.0f, 108.0f, 420.0f, 5.0f, 1900.0f, 6.0f, 2700.0f, 7.0f},
    {95u,  0.00f, 0.00f, 4000.0f, 1u, 108.0f, 108.0f, 420.0f, 5.0f, 1800.0f, 6.0f, 2600.0f, 7.0f},
};

// "K.O.!" — /k/ -> /e/ -> /I/ -> gap -> /o/ -> /u/
constexpr PhonemeSeg kScriptKO[] = {
    {28u,  0.00f, 0.85f, 2850.0f, 0u, 148.0f, 148.0f, 450.0f, 5.5f, 1850.0f, 7.0f, 2500.0f, 7.0f},
    {95u,  0.98f, 0.03f, 3400.0f, 0u, 148.0f, 154.0f, 520.0f, 7.5f, 1920.0f, 9.0f, 2520.0f, 8.5f},
    {85u,  0.90f, 0.02f, 3400.0f, 0u, 154.0f, 146.0f, 380.0f, 7.5f, 2120.0f, 9.0f, 2650.0f, 8.5f},
    {38u,  0.00f, 0.00f, 3200.0f, 0u, 136.0f, 134.0f, 500.0f, 5.5f, 1100.0f, 6.5f, 2400.0f, 7.0f},
    {150u, 1.00f, 0.02f, 3000.0f, 0u, 134.0f, 118.0f, 510.0f, 7.5f, 880.0f,  8.5f, 2380.0f, 8.0f},
    {125u, 0.82f, 0.00f, 2800.0f, 0u, 118.0f, 98.0f,  340.0f, 7.5f, 820.0f,  8.5f, 2280.0f, 8.0f},
    {80u,  0.00f, 0.00f, 2800.0f, 0u, 98.0f,  98.0f,  340.0f, 5.0f, 820.0f,  6.0f, 2280.0f, 7.0f},
};

// "FINAL TWO!" — /f/ /a/ /I/ /n/ /@/ /l/ gap /t/ /u/
constexpr PhonemeSeg kScriptFinalTwo[] = {
    {55u,  0.00f, 0.70f, 4000.0f, 0u, 140.0f, 140.0f, 500.0f, 5.5f, 1400.0f, 6.5f, 2500.0f, 7.0f},
    {90u,  0.98f, 0.03f, 3600.0f, 0u, 140.0f, 146.0f, 720.0f, 7.0f, 1140.0f, 8.0f, 2460.0f, 8.0f},
    {78u,  0.90f, 0.02f, 3600.0f, 0u, 146.0f, 134.0f, 400.0f, 7.5f, 2020.0f, 8.5f, 2580.0f, 8.0f},
    {46u,  0.55f, 0.00f, 2600.0f, 0u, 130.0f, 126.0f, 300.0f, 6.5f, 1320.0f, 7.0f, 2420.0f, 7.0f},
    {62u,  0.80f, 0.02f, 3000.0f, 0u, 126.0f, 120.0f, 510.0f, 6.5f, 1350.0f, 7.5f, 2450.0f, 7.5f},
    {52u,  0.65f, 0.00f, 2800.0f, 0u, 120.0f, 118.0f, 360.0f, 6.5f, 1020.0f, 7.5f, 2420.0f, 7.5f},
    {36u,  0.00f, 0.00f, 4000.0f, 1u, 134.0f, 134.0f, 360.0f, 5.0f, 1020.0f, 6.0f, 2400.0f, 7.0f},
    {28u,  0.00f, 0.82f, 4300.0f, 1u, 136.0f, 136.0f, 340.0f, 5.5f, 1500.0f, 6.5f, 2500.0f, 7.0f},
    {180u, 1.00f, 0.02f, 3000.0f, 0u, 136.0f, 104.0f, 320.0f, 8.0f, 870.0f,  9.0f, 2280.0f, 8.0f},
    {85u,  0.00f, 0.00f, 3000.0f, 0u, 104.0f, 104.0f, 320.0f, 5.0f, 870.0f,  6.0f, 2280.0f, 7.0f},
};

// "LAST STOCK!" — /l/ /ae/ /s/ /t/ gap /s/ /t/ /o/ stop /k/
constexpr PhonemeSeg kScriptLastStock[] = {
    {48u,  0.68f, 0.00f, 2800.0f, 0u, 136.0f, 138.0f, 360.0f, 6.5f, 1080.0f, 7.5f, 2440.0f, 7.5f},
    {105u, 0.98f, 0.03f, 3400.0f, 0u, 138.0f, 132.0f, 660.0f, 7.5f, 1740.0f, 8.5f, 2440.0f, 8.0f},
    {66u,  0.00f, 0.78f, 5500.0f, 1u, 132.0f, 130.0f, 420.0f, 5.0f, 1700.0f, 6.0f, 2600.0f, 7.0f},
    {22u,  0.00f, 0.72f, 4200.0f, 1u, 130.0f, 130.0f, 420.0f, 5.0f, 1700.0f, 6.0f, 2600.0f, 7.0f},
    {26u,  0.00f, 0.00f, 5000.0f, 1u, 132.0f, 132.0f, 420.0f, 5.0f, 1500.0f, 6.0f, 2500.0f, 7.0f},
    {62u,  0.00f, 0.78f, 5600.0f, 1u, 132.0f, 132.0f, 420.0f, 5.0f, 1500.0f, 6.0f, 2500.0f, 7.0f},
    {24u,  0.00f, 0.80f, 4300.0f, 1u, 132.0f, 132.0f, 460.0f, 5.5f, 1300.0f, 6.5f, 2450.0f, 7.0f},
    {135u, 1.00f, 0.03f, 3000.0f, 0u, 132.0f, 106.0f, 620.0f, 7.5f, 1020.0f, 8.5f, 2420.0f, 8.0f},
    {20u,  0.00f, 0.00f, 3000.0f, 0u, 106.0f, 104.0f, 540.0f, 5.5f, 1100.0f, 6.5f, 2420.0f, 7.0f},
    {32u,  0.00f, 0.86f, 2900.0f, 0u, 104.0f, 102.0f, 500.0f, 5.5f, 1350.0f, 6.5f, 2450.0f, 7.0f},
    {80u,  0.00f, 0.00f, 3000.0f, 0u, 102.0f, 102.0f, 500.0f, 5.0f, 1350.0f, 6.0f, 2450.0f, 7.0f},
};

// "GAME!" — /g/ -> /e/ -> /I/ -> /m/
constexpr PhonemeSeg kScriptGame[] = {
    {28u,  0.55f, 0.45f, 2200.0f, 0u, 144.0f, 144.0f, 360.0f, 6.0f, 1950.0f, 7.0f, 2500.0f, 7.0f},
    {135u, 1.00f, 0.03f, 3200.0f, 0u, 144.0f, 132.0f, 520.0f, 7.5f, 1890.0f, 9.0f, 2520.0f, 8.5f},
    {120u, 0.92f, 0.02f, 3200.0f, 0u, 132.0f, 116.0f, 390.0f, 7.5f, 2080.0f, 9.0f, 2600.0f, 8.5f},
    {145u, 0.62f, 0.00f, 2400.0f, 0u, 116.0f, 96.0f,  290.0f, 7.0f, 1050.0f, 7.5f, 2350.0f, 7.5f},
    {110u, 0.00f, 0.00f, 2400.0f, 0u, 96.0f,  96.0f,  290.0f, 5.0f, 1050.0f, 6.0f, 2350.0f, 7.0f},
};

void get_script(AnnouncerCue cue, const PhonemeSeg*& out_ptr, std::size_t& out_len) noexcept {
    switch (cue) {
        case AnnouncerCue::Fight:
            out_ptr = kScriptFight;
            out_len = sizeof(kScriptFight) / sizeof(kScriptFight[0]);
            return;
        case AnnouncerCue::KO:
            out_ptr = kScriptKO;
            out_len = sizeof(kScriptKO) / sizeof(kScriptKO[0]);
            return;
        case AnnouncerCue::FinalTwo:
            out_ptr = kScriptFinalTwo;
            out_len = sizeof(kScriptFinalTwo) / sizeof(kScriptFinalTwo[0]);
            return;
        case AnnouncerCue::LastStock:
            out_ptr = kScriptLastStock;
            out_len = sizeof(kScriptLastStock) / sizeof(kScriptLastStock[0]);
            return;
        case AnnouncerCue::Game:
        default:
            out_ptr = kScriptGame;
            out_len = sizeof(kScriptGame) / sizeof(kScriptGame[0]);
            return;
    }
}

[[nodiscard]] float next_rng_noise(uint32_t& s) noexcept {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    if (s == 0u) {
        s = 0xC0DEC45Eu;
    }
    return (static_cast<float>(s & 0xFFFFu) / 32767.5f) - 1.0f;
}

[[nodiscard]] float poly_blep(float t, float dt) noexcept {
    if (dt <= 0.0f) {
        return 0.0f;
    }
    if (t < dt) {
        const float x = t / dt;
        return x + x - x * x - 1.0f;
    }
    if (t > 1.0f - dt) {
        const float x = (t - 1.0f) / dt;
        return x * x + x + x + 1.0f;
    }
    return 0.0f;
}

[[nodiscard]] float step_svf_bp_or_hp(
    float input,
    float cutoff_hz,
    float q,
    bool highpass,
    float& ic1,
    float& ic2) noexcept {
    const float fc = std::clamp(cutoff_hz, 80.0f, 16000.0f);
    const float g = std::tan(kPi * fc * kInvSr);
    const float k = 1.0f / std::clamp(q, 0.7f, 14.0f);
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;

    const float v3 = input - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    if (!std::isfinite(ic1) || std::fabs(ic1) < 1e-24f) {
        ic1 = 0.0f;
    }
    if (!std::isfinite(ic2) || std::fabs(ic2) < 1e-24f) {
        ic2 = 0.0f;
    }
    return highpass ? (input - k * v1 - v2) : v1;
}

}  // namespace

uint8_t VoiceSynth::cue_priority(AnnouncerCue cue) noexcept {
    switch (cue) {
        case AnnouncerCue::Game:
            return 4u;
        case AnnouncerCue::KO:
        case AnnouncerCue::Fight:
            return 3u;
        case AnnouncerCue::LastStock:
            return 2u;
        case AnnouncerCue::FinalTwo:
        default:
            return 1u;
    }
}

void VoiceSynth::clear() noexcept {
    active_ = false;
    has_pending_ = false;
    seg_index_ = 0u;
    seg_sample_ = 0u;
    total_samples_ = 0u;
    stinger_env_ = 0.0f;
    f1_svf_ = {};
    f2_svf_ = {};
    f3_svf_ = {};
    noise_svf_ = {};
    delay_l_.fill(0.0f);
    delay_r_.fill(0.0f);
    delay_write_ = 0u;
    duck_env_ = 0.0f;
}

void VoiceSynth::start_cue(AnnouncerCue cue) noexcept {
    active_ = true;
    active_cue_ = cue;
    seg_index_ = 0u;
    seg_sample_ = 0u;
    total_samples_ = 0u;
    stinger_phase_1_ = 0.0f;
    stinger_phase_2_ = 0.0f;
    stinger_env_ = (cue == AnnouncerCue::Fight || cue == AnnouncerCue::Game) ? 1.0f : 0.0f;

    const PhonemeSeg* script = nullptr;
    std::size_t len = 0u;
    get_script(cue, script, len);
    if (len > 0u) {
        cur_f0_ = script[0].f0_start;
        cur_f1_ = script[0].f1_hz;
        cur_f2_ = script[0].f2_hz;
        cur_f3_ = script[0].f3_hz;
        cur_q1_ = script[0].f1_q;
        cur_q2_ = script[0].f2_q;
        cur_q3_ = script[0].f3_q;
        cur_noise_hz_ = script[0].noise_hz;
    }
}

void VoiceSynth::trigger(AnnouncerCue cue) noexcept {
    if (!active_) {
        start_cue(cue);
        return;
    }
    if (active_cue_ == cue) {
        return;  // Deduplicate identical cue already speaking
    }
    const uint8_t new_p = cue_priority(cue);
    const uint8_t cur_p = cue_priority(active_cue_);
    if (new_p > cur_p || cue == AnnouncerCue::Game || cue == AnnouncerCue::Fight) {
        // Immediate preemption for decisive cues (e.g., GAME! overrides KO!)
        has_pending_ = false;
        start_cue(cue);
        return;
    }
    if (!has_pending_ || new_p >= cue_priority(pending_cue_)) {
        if (pending_cue_ != cue || !has_pending_) {
            has_pending_ = true;
            pending_cue_ = cue;
        }
    }
}

void VoiceSynth::render_frame(float& out_l, float& out_r) noexcept {
    constexpr float kDuckAttack = 1.0f / (0.015f * static_cast<float>(kSampleRate));
    constexpr float kDuckRelease = 1.0f / (0.240f * static_cast<float>(kSampleRate));
    constexpr float kParamSmooth = 1.0f / (0.006f * static_cast<float>(kSampleRate));

    if (!active_) {
        if (has_pending_) {
            has_pending_ = false;
            start_cue(pending_cue_);
        }
    }

    float dry = 0.0f;
    float stinger_l = 0.0f;
    float stinger_r = 0.0f;

    if (active_) {
        const PhonemeSeg* script = nullptr;
        std::size_t script_len = 0u;
        get_script(active_cue_, script, script_len);

        if (seg_index_ >= script_len) {
            active_ = false;
        } else {
            const PhonemeSeg& seg = script[seg_index_];
            const uint32_t seg_dur = std::max<uint32_t>(
                1u, static_cast<uint32_t>((static_cast<uint64_t>(seg.duration_ms) * kSampleRate) / 1000u));
            const float seg_t = static_cast<float>(seg_sample_) / static_cast<float>(seg_dur);
            const float target_f0 = seg.f0_start + (seg.f0_end - seg.f0_start) * seg_t;

            cur_f0_ += (target_f0 - cur_f0_) * kParamSmooth;
            cur_f1_ += (seg.f1_hz - cur_f1_) * kParamSmooth;
            cur_f2_ += (seg.f2_hz - cur_f2_) * kParamSmooth;
            cur_f3_ += (seg.f3_hz - cur_f3_) * kParamSmooth;
            cur_q1_ += (seg.f1_q - cur_q1_) * kParamSmooth;
            cur_q2_ += (seg.f2_q - cur_q2_) * kParamSmooth;
            cur_q3_ += (seg.f3_q - cur_q3_) * kParamSmooth;
            cur_voiced_ += (seg.voiced_gain - cur_voiced_) * (kParamSmooth * 1.6f);
            cur_noise_ += (seg.noise_gain - cur_noise_) * (kParamSmooth * 2.2f);
            cur_noise_hz_ += (seg.noise_hz - cur_noise_hz_) * kParamSmooth;

            // Dual subtly detuned glottal buzz (PolyBLEP saw + narrow pulse)
            const float dt_a = std::clamp(cur_f0_ * kInvSr, 0.0005f, 0.15f);
            const float dt_b = std::clamp((cur_f0_ * 1.007f) * kInvSr, 0.0005f, 0.15f);
            carrier_phase_a_ += dt_a;
            if (carrier_phase_a_ >= 1.0f) {
                carrier_phase_a_ -= 1.0f;
            }
            carrier_phase_b_ += dt_b;
            if (carrier_phase_b_ >= 1.0f) {
                carrier_phase_b_ -= 1.0f;
            }
            ring_phase_ += 36.0f * kInvSr;
            if (ring_phase_ >= 1.0f) {
                ring_phase_ -= 1.0f;
            }

            const float saw_a = (2.0f * carrier_phase_a_ - 1.0f) - poly_blep(carrier_phase_a_, dt_a);
            float pulse_b = (carrier_phase_b_ < 0.24f) ? 1.0f : -1.0f;
            pulse_b += poly_blep(carrier_phase_b_, dt_b);
            float pb2 = carrier_phase_b_ + (1.0f - 0.24f);
            if (pb2 >= 1.0f) {
                pb2 -= 1.0f;
            }
            pulse_b -= poly_blep(pb2, dt_b);

            const float ring = 0.88f + 0.12f * std::sin(ring_phase_ * kTwoPi);
            const float glottal = (0.62f * saw_a + 0.38f * pulse_b) * ring * cur_voiced_;

            const float b1 = step_svf_bp_or_hp(glottal, cur_f1_, cur_q1_, false, f1_svf_.ic1, f1_svf_.ic2);
            const float b2 = step_svf_bp_or_hp(glottal, cur_f2_, cur_q2_, false, f2_svf_.ic1, f2_svf_.ic2);
            const float b3 = step_svf_bp_or_hp(glottal, cur_f3_, cur_q3_, false, f3_svf_.ic1, f3_svf_.ic2);
            const float voiced_out = b1 * 1.15f + b2 * 0.92f + b3 * 0.55f;

            const float raw_n = next_rng_noise(rng_state_);
            const float cons_out =
                step_svf_bp_or_hp(
                    raw_n, cur_noise_hz_, 1.6f, seg.noise_is_hp != 0u, noise_svf_.ic1, noise_svf_.ic2) *
                cur_noise_ * 0.65f;

            dry = std::tanh((voiced_out + cons_out) * 1.25f) * 0.85f;

            // Optional cyber stinger chord behind FIGHT! (rising fifth) and GAME! (descending fifth)
            if (stinger_env_ > 0.001f) {
                const bool is_fight = (active_cue_ == AnnouncerCue::Fight);
                const float f1 = is_fight ? 146.83f : 220.0f;   // D3 or A3
                const float f2 = is_fight ? 220.00f : 146.83f;  // A3 or D3
                stinger_phase_1_ += f1 * kInvSr;
                if (stinger_phase_1_ >= 1.0f) {
                    stinger_phase_1_ -= 1.0f;
                }
                stinger_phase_2_ += f2 * kInvSr;
                if (stinger_phase_2_ >= 1.0f) {
                    stinger_phase_2_ -= 1.0f;
                }
                const float s1 = std::sin(stinger_phase_1_ * kTwoPi);
                const float s2 = 1.0f - 4.0f * std::fabs(stinger_phase_2_ - 0.5f);
                const float st_gain = stinger_env_ * 0.14f;
                stinger_l = (s1 * 0.7f + s2 * 0.4f) * st_gain;
                stinger_r = (s1 * 0.4f + s2 * 0.7f) * st_gain;
                stinger_env_ *= 0.99991f;
            }

            ++seg_sample_;
            ++total_samples_;
            if (seg_sample_ >= seg_dur) {
                seg_sample_ = 0u;
                ++seg_index_;
                if (seg_index_ >= script_len) {
                    active_ = false;
                }
            }
        }
    }

    // Smooth music ducking envelope (~0.50 during speech, smooth 240 ms recovery)
    const float target_duck = active_ ? 0.50f : 0.0f;
    const float duck_rate = active_ ? kDuckAttack : kDuckRelease;
    duck_env_ += (target_duck - duck_env_) * std::min(1.0f, duck_rate * 3.5f);
    if (duck_env_ < 1e-5f) {
        duck_env_ = 0.0f;
    }

    // Subtle stereo Haas/comb arena sheen (zero heap allocations)
    constexpr std::size_t kCombTap = 202u;   // ~4.2 ms subtle metallic robot resonance
    constexpr std::size_t kHaasL = 312u;     // ~6.5 ms left arena reflection
    constexpr std::size_t kHaasR = 504u;     // ~10.5 ms right arena reflection
    const std::size_t idx_comb = (delay_write_ + kDelaySamples - kCombTap) % kDelaySamples;
    const std::size_t idx_l = (delay_write_ + kDelaySamples - kHaasL) % kDelaySamples;
    const std::size_t idx_r = (delay_write_ + kDelaySamples - kHaasR) % kDelaySamples;

    const float comb_in = dry + 0.15f * delay_l_[idx_comb];
    delay_l_[delay_write_] = std::clamp(comb_in, -1.5f, 1.5f);
    delay_r_[delay_write_] = std::clamp(dry + 0.14f * delay_r_[idx_comb], -1.5f, 1.5f);
    delay_write_ = (delay_write_ + 1u) % kDelaySamples;

    const float mix_l = dry * 0.86f + delay_l_[idx_l] * 0.24f + stinger_l;
    const float mix_r = dry * 0.84f + delay_r_[idx_r] * 0.26f + stinger_r;
    out_l = std::isfinite(mix_l) ? std::clamp(std::tanh(mix_l) * 0.95f, -1.0f, 1.0f) : 0.0f;
    out_r = std::isfinite(mix_r) ? std::clamp(std::tanh(mix_r) * 0.95f, -1.0f, 1.0f) : 0.0f;
}

}  // namespace edgecase::app
