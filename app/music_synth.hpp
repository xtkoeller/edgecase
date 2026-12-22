#pragma once

#include "sim/stage.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace edgecase::app {

enum class MusicTrackId : uint8_t {
    ForgePulse = 0,        // StageId::Arena (122 BPM, D minor)
    NeonDrift = 1,         // StageId::Dreamscape (114 BPM, F# Dorian)
    HexgridOverdrive = 2,  // StageId::FinalGrid (126 BPM, C minor)
    CitadelSurge = 3,      // StageId::Spire (120 BPM, A minor)
    CircuitBit = 4,        // StageId::Custom1..4 (118 BPM, E minor)
    Count = 5,
};

enum class MusicIntensity : uint8_t {
    Mellow = 0,   // Training Lab, Paused, Preview, Online Modal
    Normal = 1,   // Active Versus / Online match
    Tension = 2,  // High damage or comeback stock
    Climax = 3,   // Final 2 / Last Stock showdown (riser -> beat drop + +6% tempo + lead)
    Victory = 4,  // Match Results screen
};

enum class MusicScale : uint8_t {
    NaturalMinor = 0,
    Dorian = 1,
};

enum class MusicLayer : uint8_t {
    Kick = 0,
    Snare = 1,
    Hats = 2,
    Bass = 3,
    Plucks = 4,
    Arp = 5,
    Lead = 6,
    Count = 7,
};

inline constexpr std::size_t kMusicTrackCount = static_cast<std::size_t>(MusicTrackId::Count);
inline constexpr std::size_t kMusicLayerCount = static_cast<std::size_t>(MusicLayer::Count);
inline constexpr std::size_t kMusicSteps = 16u;
inline constexpr std::size_t kMusicChordBars = 4u;
inline constexpr int8_t kMusicRest = -1;

[[nodiscard]] constexpr std::array<int8_t, kMusicSteps> make_rest_steps() noexcept {
    return {
        kMusicRest, kMusicRest, kMusicRest, kMusicRest,
        kMusicRest, kMusicRest, kMusicRest, kMusicRest,
        kMusicRest, kMusicRest, kMusicRest, kMusicRest,
        kMusicRest, kMusicRest, kMusicRest, kMusicRest,
    };
}

struct MusicTrackDef {
    char name[32]{};
    float bpm{122.0f};
    uint8_t root_midi{50u};  // 48=C3..59=B3
    MusicScale scale{MusicScale::NaturalMinor};

    std::array<uint8_t, kMusicChordBars> chord_roots{0u, 5u, 2u, 6u};

    std::array<uint8_t, kMusicSteps> kick_steps{};
    std::array<uint8_t, kMusicSteps> snare_steps{};
    std::array<uint8_t, kMusicSteps> hat_steps{};

    std::array<int8_t, kMusicSteps> bass_steps{make_rest_steps()};
    std::array<int8_t, kMusicSteps> pluck_steps{make_rest_steps()};
    std::array<int8_t, kMusicSteps> arp_steps{make_rest_steps()};
    std::array<int8_t, kMusicSteps> lead_steps{make_rest_steps()};

    std::array<uint8_t, kMusicLayerCount> layer_muted{};
    std::array<float, kMusicLayerCount> layer_gain{
        0.88f, 0.74f, 0.42f, 0.84f, 0.62f, 0.40f, 0.64f};

    float bass_warmth_hz{800.0f};
    float bass_grit_q{1.50f};
    float pluck_echo_mix{0.35f};
};

struct MusicBank {
    std::array<MusicTrackDef, kMusicTrackCount> tracks{};

    [[nodiscard]] static MusicBank defaults() noexcept;
};

struct MusicPlaybackSnapshot {
    MusicTrackId track{MusicTrackId::ForgePulse};
    MusicIntensity intensity{MusicIntensity::Mellow};
    uint8_t bar_index{0u};   // 0..3 inside 4-bar chord cycle
    uint8_t step_index{0u};  // 0..15 inside 16-step bar
    bool in_riser{false};
    bool drop_impact_active{false};
    float effective_bpm{122.0f};
};

[[nodiscard]] MusicTrackId music_track_for_stage(sim::StageId stage) noexcept;
[[nodiscard]] const char* music_track_name(MusicTrackId track) noexcept;
[[nodiscard]] const char* music_track_slug(MusicTrackId track) noexcept;
[[nodiscard]] const char* music_intensity_name(MusicIntensity intensity) noexcept;

// Pure scale/step/mode helpers for Studio Music Editor & headless tests
[[nodiscard]] int music_scale_degree_to_midi(uint8_t root_midi, MusicScale scale, int degree) noexcept;
[[nodiscard]] std::string music_note_label(int midi);
[[nodiscard]] const char* music_chord_roman_label(MusicScale scale, uint8_t degree) noexcept;
[[nodiscard]] uint8_t cycle_drum_step(uint8_t cur) noexcept;
[[nodiscard]] int8_t step_melodic_degree(int8_t cur, int delta) noexcept;
[[nodiscard]] bool is_layer_active_in_intensity(MusicLayer layer, MusicIntensity intensity) noexcept;

void sanitize_music_track_def(MusicTrackDef& def) noexcept;

// Real-time stereo procedural adaptive electro-synth music engine (48 kHz, zero heap allocations).
class MusicSynth {
public:
    static constexpr int kSampleRate = 48000;
    static constexpr std::size_t kDelayBufSize = 24000u;  // 500 ms max per channel @ 48 kHz

    MusicSynth();
    MusicSynth(const MusicSynth&) = delete;
    MusicSynth& operator=(const MusicSynth&) = delete;

    void set_bank(const MusicBank& bank) noexcept;
    void set_track_def(MusicTrackId id, const MusicTrackDef& def) noexcept;
    [[nodiscard]] const MusicBank& bank() const noexcept { return bank_; }

    void set_track(MusicTrackId id, uint8_t variant = 0u) noexcept;
    void set_intensity(MusicIntensity intensity) noexcept;
    void trigger_beat_drop() noexcept;
    void restart_bar() noexcept;

    [[nodiscard]] MusicPlaybackSnapshot snapshot() const noexcept;

    void render_frame(float& out_l, float& out_r) noexcept;

private:
    struct Svf2 {
        float ic1{0.0f};
        float ic2{0.0f};
    };

    void trigger_step(uint8_t bar16, uint8_t step16) noexcept;
    void reset_delay_buffers() noexcept;
    void apply_track_switch_now() noexcept;

    MusicBank bank_{};
    MusicTrackId active_track_{MusicTrackId::ForgePulse};
    MusicTrackId pending_track_{MusicTrackId::ForgePulse};
    uint8_t active_variant_{0u};
    uint8_t pending_variant_{0u};
    bool switching_track_{false};
    float crossfade_gain_{1.0f};

    MusicIntensity intensity_{MusicIntensity::Mellow};
    float tempo_mult_{1.0f};
    float master_lp_hz_{950.0f};
    uint8_t riser_steps_left_{0u};
    uint8_t riser_total_steps_{8u};
    bool drop_impact_pending_{false};

    // Sequencer clock
    double sample_accum_{0.0};
    uint8_t macro_bar_{0u};   // 0..15 (4x 4-bar chord sections: A, A', B, B'+Fill)
    uint8_t step_index_{0u};  // 0..15
    bool step_zero_triggered_{false};

    // Ch 1: Kick + Sidechain
    float kick_phase_{0.0f};
    float kick_env_{0.0f};
    float kick_pitch_env_{0.0f};
    float sidechain_env_{0.0f};

    // Ch 2: Snare / Clap
    float snare_phase_{0.0f};
    float snare_env_{0.0f};
    float snare_accent_{1.0f};
    Svf2 snare_svf_{};

    // Ch 3: Silky Stereo Hats
    float hat_env_{0.0f};
    float hat_decay_{0.996f};
    float hat_pan_{0.5f};
    Svf2 hat_svf_{};

    // Ch 4 & 5: Sub-Bass + Analog Mid-Bass
    float sub_phase_{0.0f};
    float sub_freq_{65.4f};
    float sub_env_{0.0f};
    float bass_phase_a_{0.0f};
    float bass_phase_b_{0.0f};
    float bass_freq_{130.8f};
    float bass_env_{0.0f};
    float bass_filt_env_{0.0f};
    float bass_lfo_phase_{0.0f};
    Svf2 bass_svf_l_{};
    Svf2 bass_svf_r_{};

    // Ch 6: 3-Voice Wide Stereo Chord Plucks + Ping-Pong Delay
    std::array<float, 3> pluck_phase_{};
    std::array<float, 3> pluck_freq_{261.6f, 311.1f, 392.0f};
    float pluck_env_{0.0f};
    float pluck_filt_env_{0.0f};
    Svf2 pluck_svf_l_{};
    Svf2 pluck_svf_r_{};
    struct DelayLines {
        std::array<float, kDelayBufSize> l{};
        std::array<float, kDelayBufSize> r{};
    };

    std::unique_ptr<DelayLines> delay_{};
    std::size_t delay_write_{0u};
    float delay_lp_l_{0.0f};
    float delay_lp_r_{0.0f};

    // Ch 7: Sparse Chord-Tone Stereo Arp
    float arp_phase_{0.0f};
    float arp_freq_{523.25f};
    float arp_env_{0.0f};
    float arp_pan_phase_{0.0f};
    Svf2 arp_svf_{};

    // Ch 8: Climax Call-and-Response Lead
    float lead_phase_a_{0.0f};
    float lead_phase_b_{0.0f};
    float lead_freq_{523.25f};
    float lead_target_freq_{523.25f};
    float lead_env_{0.0f};
    float lead_vib_phase_{0.0f};
    Svf2 lead_svf_l_{};
    Svf2 lead_svf_r_{};

    // Riser & Drop Impact FX
    float riser_env_{0.0f};
    Svf2 riser_svf_{};
    float drop_sub_phase_{0.0f};
    float drop_sub_env_{0.0f};

    // Master Music Sub-Bus Filter
    Svf2 master_svf_l_{};
    Svf2 master_svf_r_{};
    uint32_t rng_state_{0x51A7F00Du};
};

}  // namespace edgecase::app
