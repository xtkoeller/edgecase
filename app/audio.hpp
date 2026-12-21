#pragma once

#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

struct SDL_AudioStream;

namespace edgecase::app {

enum class SoundCue : uint8_t {
    Hit = 0,
    ShieldBlock = 1,
    ShieldBreak = 2,
    Jump = 3,
    LedgeGrab = 4,
    Projectile = 5,
    KO = 6,
    Dodge = 7,
    Tech = 8,
};

class FeelAudio {
public:
    static constexpr int kSampleRate = 48000;
    static constexpr std::size_t kMaxVoices = 16;

    FeelAudio() noexcept = default;
    ~FeelAudio();

    FeelAudio(const FeelAudio&) = delete;
    FeelAudio& operator=(const FeelAudio&) = delete;

    bool init();
    void shutdown();

    void set_muted(bool muted) noexcept;
    [[nodiscard]] bool is_muted() const noexcept;

    void set_volume(float volume) noexcept;
    [[nodiscard]] float volume() const noexcept;

    void on_state_step(const sim::GameState& prev, const sim::GameState& curr);
    void trigger_cue(SoundCue cue, float intensity = 1.0f);
    void mix_samples(float* out, std::size_t frame_count) noexcept;

    [[nodiscard]] uint32_t last_triggered_count() const noexcept { return last_triggered_count_; }

private:
    struct Voice {
        bool active{false};
        SoundCue cue{SoundCue::Hit};
        float phase{0.0f};
        float start_freq{220.0f};
        float end_freq{110.0f};
        float gain{0.5f};
        float noise_mix{0.0f};
        uint32_t elapsed_samples{0};
        uint32_t duration_samples{1};
    };

    static void sdl_audio_callback(
        void* userdata,
        SDL_AudioStream* stream,
        int additional_amount,
        int total_amount);

    mutable std::mutex mutex_{};
    std::array<Voice, kMaxVoices> voices_{};
    uint32_t noise_state_{0xA511E9B3u};
    bool muted_{false};
    float volume_{0.65f};
    uint32_t last_triggered_count_{0};
    SDL_AudioStream* stream_{nullptr};
};

}  // namespace edgecase::app
