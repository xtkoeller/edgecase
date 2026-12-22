#pragma once

#include "app/music_synth.hpp"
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
    float announcer_volume{0.90f};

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
};

class FeelAudio {
public:
    static constexpr int kSampleRate = 48000;
    static constexpr int kChannels = 2;
    static constexpr std::size_t kMaxVoices = 32;

    FeelAudio() noexcept = default;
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

    void on_state_step(const sim::GameState& prev, const sim::GameState& curr);
    void trigger_cue(SoundCue cue, float intensity = 1.0f, float pan = 0.0f);

    // Procedural robot announcer & adaptive music controls
    void trigger_announcer(AnnouncerCue cue) noexcept;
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
    MusicSynth music_{};
    uint32_t noise_state_{0xA511E9B3u};
    AudioSettings settings_{AudioSettings::defaults()};
    bool music_playing_{false};
    float smooth_master_gain_{AudioSettings::defaults().master_volume};
    float smooth_sfx_gain_{AudioSettings::defaults().sfx_volume};
    float smooth_music_gain_{AudioSettings::defaults().music_volume};
    float smooth_announcer_gain_{AudioSettings::defaults().announcer_volume};
    float ko_duck_{0.0f};
    uint32_t last_triggered_count_{0u};
    SDL_AudioStream* stream_{nullptr};
};

}  // namespace edgecase::app
