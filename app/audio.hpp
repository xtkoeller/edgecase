#pragma once

#include "app/music_synth.hpp"
#include "app/session_controller.hpp"
#include "app/voice_synth.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

struct SDL_AudioStream;

namespace edgecase::app {

struct AudioSettings {
    bool master_muted{false};
    float master_volume{0.72f};
    float sfx_volume{0.85f};
    bool music_enabled{true};
    float music_volume{0.36f};
    bool announcer_enabled{true};
    float announcer_volume{0.68f};
    bool voice_callouts_enabled{true};

    [[nodiscard]] static constexpr AudioSettings defaults() noexcept {
        return AudioSettings{};
    }
};

void sanitize_audio_settings(AudioSettings& cfg) noexcept;

enum class SoundCue : uint8_t {
    Hit = 0,
    ShieldBlock = 1,
    ShieldBreak = 2,
    Jump = 3,
    DoubleJump = 4,
    Land = 5,
    LedgeGrab = 6,
    Grab = 7,
    Projectile = 8,
    KO = 9,
    Dodge = 10,
    Tech = 11,
    ChargeReady = 12,
    Reflect = 13,
    CopyAcquire = 14,
    SeismicSlam = 15,
    CounterTrigger = 16,
    GrappleBlast = 17,
    ThrusterIgnite = 18,
    MonolithSlam = 19,
    CitadelShock = 20,
    ItemPickup = 21,
    ItemThrow = 22,
    CrateBreak = 23,
    ArcBlaster = 24,
    ItemExplosion = 25,
    SingularityBurst = 26,
    CountdownTick = 27,
    CountdownGo = 28,
    StrongCharge = 29,
    BlasterCharge = 30,
    HolsterToggle = 31,
    PsiEnergy = 32,
    SuperFlash = 33,
};

class FeelAudio {
public:
    static constexpr int kSampleRate = 48000;
    static constexpr int kChannels = 2;
    static constexpr std::size_t kMaxVoices = 32;

    FeelAudio() = default;
    ~FeelAudio();

    FeelAudio(const FeelAudio&) = delete;
    FeelAudio& operator=(const FeelAudio&) = delete;

    bool init();
    void shutdown();

    void set_settings(const AudioSettings& settings) noexcept;
    [[nodiscard]] AudioSettings settings() const noexcept;

    void set_muted(bool muted) noexcept;
    [[nodiscard]] bool is_muted() const noexcept;

    void set_volume(float volume) noexcept;
    [[nodiscard]] float volume() const noexcept;

    void on_state_step(
        const sim::GameState& prev,
        const sim::GameState& curr,
        const sim::SimRules& rules = sim::default_rules());
    void trigger_cue(SoundCue cue, float intensity = 1.0f, float pan = 0.0f);

    // Procedural robot announcer, dedicated fighter callout channel & adaptive music controls
    void trigger_announcer(AnnouncerCue cue) noexcept;
    void trigger_callout(FighterCalloutCue cue) noexcept;
    [[nodiscard]] bool is_announcer_active() const noexcept;
    [[nodiscard]] bool is_callout_active() const noexcept;
    [[nodiscard]] AnnouncerCue active_announcer_cue() const noexcept;
    [[nodiscard]] FighterCalloutCue active_callout_cue() const noexcept;
    void set_music_playing(bool playing) noexcept;
    void set_music_track(MusicTrackId id, uint8_t variant = 0u) noexcept;
    void set_music_intensity(MusicIntensity intensity) noexcept;
    void set_music_bank(const MusicBank& bank) noexcept;
    void set_music_track_def(MusicTrackId id, const MusicTrackDef& def) noexcept;
    [[nodiscard]] MusicBank music_bank() const noexcept;
    void trigger_music_beat_drop() noexcept;
    void restart_music_bar() noexcept;
    [[nodiscard]] MusicPlaybackSnapshot music_playback_snapshot() const noexcept;

    // Primary 48 kHz stereo interleaved L/R mixer (frame_count stereo frames = 2 * frame_count floats).
    void mix_stereo_frames(float* out_interleaved, std::size_t frame_count) noexcept;

    // Backward-compatible mono sumdown helper (frame_count mono samples).
    void mix_samples(float* out_mono, std::size_t frame_count) noexcept;

    [[nodiscard]] uint32_t last_triggered_count() const noexcept { return last_triggered_count_; }
    [[nodiscard]] SoundCue last_triggered_cue() const noexcept { return last_triggered_cue_; }

private:
    enum class SfxWave : uint8_t {
        Sine = 0,
        Triangle = 1,
        Saw = 2,
        Square = 3,
    };

    enum class SfxFilterMode : uint8_t {
        LowPass = 0,
        BandPass = 1,
        HighPass = 2,
    };

    struct SfxVoice {
        bool active{false};
        SoundCue cue{SoundCue::Hit};
        SfxWave wave_a{SfxWave::Sine};
        SfxWave wave_b{SfxWave::Triangle};
        SfxFilterMode filter_mode{SfxFilterMode::LowPass};

        float phase_a{0.0f};
        float phase_b{0.0f};
        float sub_phase{0.0f};

        float start_freq{220.0f};
        float end_freq{110.0f};
        float osc_b_ratio{1.5f};
        float osc_b_mix{0.25f};

        float sub_start_freq{0.0f};
        float sub_end_freq{0.0f};
        float sub_mix{0.0f};

        float filter_start_hz{6000.0f};
        float filter_end_hz{1200.0f};
        float filter_q{1.0f};
        float svf_ic1{0.0f};
        float svf_ic2{0.0f};

        float gain{0.5f};
        float noise_mix{0.0f};
        float pan_l{0.70710678f};
        float pan_r{0.70710678f};
        float stereo_spread{0.0f};
        float decay_power{2.0f};

        uint32_t attack_samples{96u};
        uint32_t elapsed_samples{0u};
        uint32_t duration_samples{1u};
    };

    static void sdl_audio_callback(
        void* userdata,
        SDL_AudioStream* stream,
        int additional_amount,
        int total_amount);

    void mix_stereo_locked(float* out_interleaved, std::size_t frame_count) noexcept;

    mutable std::mutex mutex_{};
    std::array<SfxVoice, kMaxVoices> voices_{};
    VoiceSynth voice_{};
    VoiceSynth callout_voice_{};
    MusicSynth music_{};
    uint32_t noise_state_{0xA511E9B3u};
    AudioSettings settings_{AudioSettings::defaults()};
    bool music_playing_{false};
    float smooth_master_gain_{AudioSettings::defaults().master_volume};
    float smooth_sfx_gain_{AudioSettings::defaults().sfx_volume};
    float smooth_music_gain_{AudioSettings::defaults().music_volume};
    float smooth_announcer_gain_{AudioSettings::defaults().announcer_volume};
    float smooth_callout_gain_{AudioSettings::defaults().announcer_volume};
    float ko_duck_{0.0f};
    uint32_t last_triggered_count_{0u};
    SoundCue last_triggered_cue_{SoundCue::Hit};
    SDL_AudioStream* stream_{nullptr};
};

struct AudioDirectorContext {
    SessionMode mode{SessionMode::TrainingLab};
    bool paused{false};
    bool in_preview{false};
    bool modal_open{false};
    bool match_over{false};
    uint8_t starting_stocks{0u};

    bool studio_music_override{false};
    MusicTrackId studio_track{MusicTrackId::ForgePulse};
    bool studio_override_intensity{false};
    MusicIntensity studio_intensity{MusicIntensity::Normal};
};

class MatchAudioDirector {
public:
    MatchAudioDirector() noexcept = default;

    void reset() noexcept;
    void update(const sim::GameState& state, const AudioDirectorContext& ctx, FeelAudio& audio) noexcept;

    [[nodiscard]] bool fired_announcer_this_update() const noexcept { return fired_this_update_; }
    [[nodiscard]] AnnouncerCue last_announcer_fired() const noexcept { return last_announcer_; }
    [[nodiscard]] MusicIntensity last_intensity() const noexcept { return last_intensity_; }
    [[nodiscard]] MusicTrackId last_track() const noexcept { return last_track_; }

private:
    void reset_match_latches(const sim::GameState& state, SessionMode mode) noexcept;

    bool initialized_{false};
    SessionMode last_mode_{SessionMode::TrainingLab};
    uint8_t last_stage_id_{0u};
    uint32_t last_frame_{0u};

    uint8_t peak_alive_count_{0u};
    bool fight_announced_{false};
    bool saw_countdown_{false};
    bool final_two_announced_{false};
    bool last_stock_announced_{false};
    bool game_announced_{false};

    std::array<uint8_t, sim::kMaxPlayers> prev_active_{};
    std::array<uint8_t, sim::kMaxPlayers> prev_stocks_{};
    std::array<uint8_t, sim::kMaxPlayers> prev_respawn_{};
    std::array<uint8_t, sim::kMaxPlayers> prev_ko_delay_{};

    bool fired_this_update_{false};
    AnnouncerCue last_announcer_{AnnouncerCue::Fight};
    MusicIntensity last_intensity_{MusicIntensity::Mellow};
    MusicTrackId last_track_{MusicTrackId::ForgePulse};
};

}  // namespace edgecase::app
