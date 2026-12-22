#pragma once

#include <array>
#include <cstdint>

namespace edgecase::app {

enum class AnnouncerCue : uint8_t {
    Fight = 0,      // "FIGHT!"
    KO = 1,         // "K.O.!"
    FinalTwo = 2,   // "FINAL TWO!"
    LastStock = 3,  // "LAST LIFE!"
    Game = 4,       // "GAME!"
};

[[nodiscard]] const char* announcer_cue_label(AnnouncerCue cue) noexcept;

// Real-time procedural formant-vocoder robot announcer (48 kHz stereo, zero heap allocations).
class VoiceSynth {
public:
    static constexpr int kSampleRate = 48000;
    static constexpr std::size_t kDelaySamples = 1024u;

    VoiceSynth() noexcept = default;

    void trigger(AnnouncerCue cue) noexcept;
    void clear() noexcept;

    [[nodiscard]] bool is_active() const noexcept { return active_; }
    [[nodiscard]] AnnouncerCue active_cue() const noexcept { return active_cue_; }
    [[nodiscard]] float music_duck() const noexcept { return duck_env_; }

    void render_frame(float& out_l, float& out_r) noexcept;

private:
    struct FormantState {
        float ic1{0.0f};
        float ic2{0.0f};
    };

    void start_cue(AnnouncerCue cue) noexcept;
    [[nodiscard]] static uint8_t cue_priority(AnnouncerCue cue) noexcept;

    bool active_{false};
    AnnouncerCue active_cue_{AnnouncerCue::Fight};
    bool has_pending_{false};
    AnnouncerCue pending_cue_{AnnouncerCue::Fight};

    uint32_t seg_index_{0u};
    uint32_t seg_sample_{0u};
    uint32_t total_samples_{0u};

    // Glottal buzz & modulation oscillators
    float carrier_phase_a_{0.0f};
    float carrier_phase_b_{0.0f};
    float carrier_phase_fifth_{0.0f};
    float carrier_phase_oct_{0.0f};
    float vibrato_phase_{0.0f};
    float glottal_lp_{0.0f};
    float post_lp_{0.0f};
    float stinger_phase_1_{0.0f};
    float stinger_phase_2_{0.0f};
    float stinger_env_{0.0f};
    uint32_t rng_state_{0xC0DEC45Eu};

    // Smoothed formant & gain parameters (click-free diphthong glides)
    float cur_f0_{130.0f};
    float cur_f1_{500.0f};
    float cur_f2_{1400.0f};
    float cur_f3_{2500.0f};
    float cur_q1_{6.0f};
    float cur_q2_{7.0f};
    float cur_q3_{8.0f};
    float cur_voiced_{0.0f};
    float cur_noise_{0.0f};
    float cur_noise_hz_{3600.0f};

    FormantState f1_svf_{};
    FormantState f2_svf_{};
    FormantState f3_svf_{};
    FormantState noise_svf_{};

    // Fixed stereo arena sheen & subtle metallic robot comb delay
    std::array<float, kDelaySamples> delay_l_{};
    std::array<float, kDelaySamples> delay_r_{};
    std::size_t delay_write_{0u};

    float duck_env_{0.0f};
};

}  // namespace edgecase::app
