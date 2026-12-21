#include "app/audio.hpp"

#include <SDL3/SDL_audio.h>

#include <algorithm>
#include <cmath>

namespace edgecase::app {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;

[[nodiscard]] float next_noise(uint32_t& s) noexcept {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return (static_cast<float>(s & 0xFFFFu) / 32767.5f) - 1.0f;
}

}  // namespace

FeelAudio::~FeelAudio() {
    shutdown();
}

void FeelAudio::sdl_audio_callback(
    void* userdata,
    SDL_AudioStream* stream,
    int additional_amount,
    int /*total_amount*/) {
    if (userdata == nullptr || stream == nullptr || additional_amount <= 0) {
        return;
    }
    auto* self = static_cast<FeelAudio*>(userdata);
    std::array<float, 1024> chunk{};
    int remaining_bytes = additional_amount;
    while (remaining_bytes > 0) {
        const int frames = std::min<int>(
            static_cast<int>(chunk.size()),
            (remaining_bytes + static_cast<int>(sizeof(float)) - 1) / static_cast<int>(sizeof(float)));
        self->mix_samples(chunk.data(), static_cast<std::size_t>(frames));
        const int bytes = frames * static_cast<int>(sizeof(float));
        SDL_PutAudioStreamData(stream, chunk.data(), bytes);
        remaining_bytes -= bytes;
    }
}

bool FeelAudio::init() {
    shutdown();
    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = 1;
    spec.freq = kSampleRate;

    stream_ = SDL_OpenAudioDeviceStream(
        SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
        &spec,
        &FeelAudio::sdl_audio_callback,
        this);
    if (stream_ == nullptr) {
        return false;
    }
    SDL_ResumeAudioStreamDevice(stream_);
    return true;
}

void FeelAudio::shutdown() {
    if (stream_ != nullptr) {
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
}

void FeelAudio::set_muted(bool muted) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    muted_ = muted;
}

bool FeelAudio::is_muted() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return muted_;
}

void FeelAudio::set_volume(float volume) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    volume_ = std::clamp(volume, 0.0f, 1.0f);
}

float FeelAudio::volume() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return volume_;
}

void FeelAudio::trigger_cue(SoundCue cue, float intensity) {
    const float clamped = std::clamp(intensity, 0.25f, 2.0f);
    Voice v{};
    v.active = true;
    v.cue = cue;
    v.phase = 0.0f;
    v.elapsed_samples = 0u;

    switch (cue) {
        case SoundCue::Hit:
            v.start_freq = 210.0f + (90.0f * clamped);
            v.end_freq = 55.0f;
            v.gain = std::min(0.85f, 0.40f + 0.22f * clamped);
            v.noise_mix = 0.35f;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * (0.075f + 0.035f * clamped));
            break;

        case SoundCue::ShieldBlock:
            v.start_freq = 920.0f;
            v.end_freq = 640.0f;
            v.gain = 0.42f;
            v.noise_mix = 0.15f;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.065f);
            break;

        case SoundCue::ShieldBreak:
            v.start_freq = 1100.0f;
            v.end_freq = 140.0f;
            v.gain = 0.72f;
            v.noise_mix = 0.45f;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.32f);
            break;

        case SoundCue::Jump:
            v.start_freq = 260.0f;
            v.end_freq = 520.0f;
            v.gain = 0.24f;
            v.noise_mix = 0.0f;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.06f);
            break;

        case SoundCue::LedgeGrab:
            v.start_freq = 560.0f;
            v.end_freq = 420.0f;
            v.gain = 0.28f;
            v.noise_mix = 0.08f;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.04f);
            break;

        case SoundCue::Projectile:
            v.start_freq = 780.0f;
            v.end_freq = 420.0f;
            v.gain = 0.26f;
            v.noise_mix = 0.05f;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.07f);
            break;

        case SoundCue::KO:
            v.start_freq = 160.0f;
            v.end_freq = 36.0f;
            v.gain = 0.85f;
            v.noise_mix = 0.55f;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.42f);
            break;

        case SoundCue::Dodge:
            v.start_freq = 480.0f;
            v.end_freq = 220.0f;
            v.gain = 0.28f;
            v.noise_mix = 0.45f;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.08f);
            break;

        case SoundCue::Tech:
            v.start_freq = 860.0f;
            v.end_freq = 1320.0f;
            v.gain = 0.34f;
            v.noise_mix = 0.05f;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.065f);
            break;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t slot = 0u;
    uint32_t oldest_elapsed = 0u;
    for (std::size_t i = 0; i < kMaxVoices; ++i) {
        if (!voices_[i].active) {
            slot = i;
            break;
        }
        if (voices_[i].elapsed_samples >= oldest_elapsed) {
            oldest_elapsed = voices_[i].elapsed_samples;
            slot = i;
        }
    }
    voices_[slot] = v;
}

void FeelAudio::on_state_step(const sim::GameState& prev, const sim::GameState& curr) {
    last_triggered_count_ = 0u;

    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& p = prev.fighters[i];
        const sim::FighterState& c = curr.fighters[i];

        if (c.active == 0u && p.active != 0u) {
            trigger_cue(SoundCue::KO, 1.0f);
            ++last_triggered_count_;
            continue;
        }
        if (c.active == 0u) {
            continue;
        }

        if (c.action_state == sim::ActionState::Respawn &&
            p.action_state != sim::ActionState::Respawn) {
            trigger_cue(SoundCue::KO, 1.0f);
            ++last_triggered_count_;
            continue;
        }

        if (c.action_state == sim::ActionState::Hitlag &&
            (p.action_state != sim::ActionState::Hitlag || c.hitlag_frames > p.hitlag_frames)) {
            const float kb_speed = static_cast<float>(c.knockback_vel.length().raw) / 65536.0f;
            trigger_cue(SoundCue::Hit, std::clamp(0.5f + kb_speed * 1.4f, 0.4f, 2.0f));
            ++last_triggered_count_;
        }

        if (c.action_state == sim::ActionState::ShieldBreak &&
            p.action_state != sim::ActionState::ShieldBreak) {
            trigger_cue(SoundCue::ShieldBreak, 1.0f);
            ++last_triggered_count_;
        } else if (c.action_state == sim::ActionState::Shield &&
                   c.shieldstun_frames > p.shieldstun_frames) {
            trigger_cue(SoundCue::ShieldBlock, 1.0f);
            ++last_triggered_count_;
        }

        if (c.action_state == sim::ActionState::Jump &&
            (p.action_state != sim::ActionState::Jump || c.jumps_remaining < p.jumps_remaining)) {
            trigger_cue(SoundCue::Jump, 1.0f);
            ++last_triggered_count_;
        }

        if (c.action_state == sim::ActionState::LedgeHang &&
            p.action_state != sim::ActionState::LedgeHang) {
            trigger_cue(SoundCue::LedgeGrab, 1.0f);
            ++last_triggered_count_;
        }

        if ((c.action_state == sim::ActionState::AirDodge && p.action_state != sim::ActionState::AirDodge) ||
            (c.action_state == sim::ActionState::SpotDodge && p.action_state != sim::ActionState::SpotDodge)) {
            trigger_cue(SoundCue::Dodge, 1.0f);
            ++last_triggered_count_;
        }

        const bool ground_teched =
            (p.action_state == sim::ActionState::Hitstun) &&
            (c.action_state == sim::ActionState::Landing || c.action_state == sim::ActionState::Roll) &&
            (c.invuln_frames > 0u);
        const bool l_cancelled =
            (c.action_state == sim::ActionState::Landing && p.action_state != sim::ActionState::Landing) &&
            ((c.tech_window & 0x80u) != 0u);
        if (ground_teched || l_cancelled) {
            trigger_cue(SoundCue::Tech, 1.0f);
            ++last_triggered_count_;
        }
    }

    for (std::size_t p = 0; p < sim::kMaxProjectiles; ++p) {
        if (curr.projectiles[p].active != 0u && prev.projectiles[p].active == 0u) {
            trigger_cue(SoundCue::Projectile, 1.0f);
            ++last_triggered_count_;
        }
    }
}

void FeelAudio::mix_samples(float* out, std::size_t frame_count) noexcept {
    if (out == nullptr || frame_count == 0u) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (muted_ || volume_ <= 0.0001f) {
        for (std::size_t s = 0; s < frame_count; ++s) {
            out[s] = 0.0f;
        }
        for (Voice& v : voices_) {
            if (!v.active) {
                continue;
            }
            v.elapsed_samples += static_cast<uint32_t>(frame_count);
            if (v.elapsed_samples >= v.duration_samples) {
                v.active = false;
            }
        }
        return;
    }

    for (std::size_t s = 0; s < frame_count; ++s) {
        float mix = 0.0f;
        for (Voice& v : voices_) {
            if (!v.active) {
                continue;
            }
            const float t = static_cast<float>(v.elapsed_samples) /
                            static_cast<float>(v.duration_samples);
            const float env = (1.0f - t) * (1.0f - t);
            const float freq = v.start_freq + (v.end_freq - v.start_freq) * t;
            v.phase += (kTwoPi * freq) / static_cast<float>(kSampleRate);
            if (v.phase > kTwoPi) {
                v.phase -= kTwoPi;
            }

            const float tone = std::sin(v.phase);
            const float noise = (v.noise_mix > 0.0f) ? next_noise(noise_state_) : 0.0f;
            const float sample = (tone * (1.0f - v.noise_mix)) + (noise * v.noise_mix);
            mix += sample * env * v.gain;

            ++v.elapsed_samples;
            if (v.elapsed_samples >= v.duration_samples) {
                v.active = false;
            }
        }
        // Soft-saturate via tanh so overlapping 6-player hits never hard-clip.
        out[s] = std::tanh(mix * volume_) * 0.95f;
    }
}

}  // namespace edgecase::app
