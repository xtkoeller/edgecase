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
    Three = 5,      // "THREE!"
    Two = 6,        // "TWO!"
    One = 7,        // "ONE!"
};

enum class FighterCalloutCue : uint8_t {
    None = 0,
    VanguardAegis = 1,      // "AE-GIS!"
    VanguardUltimate = 2,   // "HY-PER-BEAM!"
    StrikerPowerPunch = 3,  // "PO-WER PUNCH!"
    StrikerUltimate = 4,    // "O-VER-DRIVE!"
    BlitzRush = 5,          // "BLITZ!"
    BlitzUltimate = 6,      // "OR-BI-TAL!"
    ZephyrDrop = 7,         // "DROP!"
    ZephyrUltimate = 8,     // "SU-PER-NO-VA!"
    TitanMegaton = 9,       // "ME-GA-TON!"
    TitanUltimate = 10,     // "CO-LOS-SUS!"
    QuakeAnchor = 11,       // "QUAKE!"
    QuakeUltimate = 12,     // "TEC-TO-NIC!"
    EsperPsiFlash = 13,     // "PSI-FLASH!"
    EsperPsiBurn = 14,      // "PSI-BURN!"
    EsperPsiRocket = 15,    // "PSI-ROCK-ET!"
    EsperUltimate = 16,     // "AS-TRAL STORM!"
    CivicPocket = 17,       // "POCK-ET!"
    CivicRocket = 18,       // "ROCK-ET!"
    CivicTimber = 19,       // "TIM-BER!"
    CivicUltimate = 20,     // "TOW-ER BLITZ!"
    FluxoShift = 21,        // "PHASE SHIFT!"
    FluxoHydro = 22,        // "HY-DRO!"
    FluxoBio = 23,          // "BI-O WHIP!"
    FluxoPyro = 24,         // "FLARE BLITZ!"
    FluxoUltimate = 25,     // "TRI-CORE!"
};

[[nodiscard]] const char* announcer_cue_label(AnnouncerCue cue) noexcept;
[[nodiscard]] const char* fighter_callout_label(FighterCalloutCue cue) noexcept;

// Real-time procedural formant-vocoder announcer & fighter voice synth (48 kHz stereo, zero heap allocations).
class VoiceSynth {
public:
    static constexpr int kSampleRate = 48000;
    static constexpr std::size_t kDelaySamples = 1024u;

    VoiceSynth() noexcept = default;

    void trigger(AnnouncerCue cue) noexcept;
    void trigger_callout(FighterCalloutCue cue) noexcept;
    void clear() noexcept;

    [[nodiscard]] bool is_active() const noexcept { return active_; }
    [[nodiscard]] AnnouncerCue active_cue() const noexcept { return active_cue_; }
    [[nodiscard]] FighterCalloutCue active_callout() const noexcept { return active_callout_; }
    [[nodiscard]] float music_duck() const noexcept { return duck_env_; }

    void render_frame(float& out_l, float& out_r) noexcept;

private:
    struct FormantState {
        float ic1{0.0f};
        float ic2{0.0f};
    };

    void start_cue(AnnouncerCue cue) noexcept;
    void start_callout(FighterCalloutCue cue) noexcept;
    [[nodiscard]] static uint8_t cue_priority(AnnouncerCue cue) noexcept;
    [[nodiscard]] static uint8_t callout_priority(FighterCalloutCue cue) noexcept;

    bool active_{false};
    bool is_callout_{false};
    AnnouncerCue active_cue_{AnnouncerCue::Fight};
    FighterCalloutCue active_callout_{FighterCalloutCue::None};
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
