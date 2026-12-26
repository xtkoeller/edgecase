#include "app/audio.hpp"

#include "sim/stage.hpp"

#include <SDL3/SDL_audio.h>

#include <algorithm>
#include <cmath>

namespace edgecase::app {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kInvSampleRate = 1.0f / static_cast<float>(FeelAudio::kSampleRate);

[[nodiscard]] float to_f(sim::Fixed32 f) noexcept {
    return static_cast<float>(f.raw) / 65536.0f;
}

[[nodiscard]] float sanitize_unit_float(float v, float fallback) noexcept {
    if (!std::isfinite(v)) {
        return fallback;
    }
    return std::clamp(v, 0.0f, 1.0f);
}

[[nodiscard]] float next_noise(uint32_t& s) noexcept {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    if (s == 0u) {
        s = 0xA511E9B3u;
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

[[nodiscard]] float eval_sfx_wave(uint8_t wave_kind, float phase01, float dt) noexcept {
    switch (wave_kind) {
        case 0u:  // Sine
            return std::sin(phase01 * kTwoPi);
        case 1u:  // Triangle
            return 1.0f - 4.0f * std::fabs(phase01 - 0.5f);
        case 2u:  // PolyBLEP Saw
            return (2.0f * phase01 - 1.0f) - poly_blep(phase01, dt);
        case 3u:  // PolyBLEP Square
        default: {
            float v = (phase01 < 0.5f) ? 1.0f : -1.0f;
            v += poly_blep(phase01, dt);
            float p2 = phase01 + 0.5f;
            if (p2 >= 1.0f) {
                p2 -= 1.0f;
            }
            v -= poly_blep(p2, dt);
            return v;
        }
    }
}

[[nodiscard]] float step_tpt_svf(
    float input,
    float cutoff_hz,
    float q,
    uint8_t mode,
    float& ic1,
    float& ic2) noexcept {
    const float fc = std::clamp(cutoff_hz, 30.0f, 18500.0f);
    const float g = std::tan(kPi * fc * kInvSampleRate);
    const float k = 1.0f / std::clamp(q, 0.55f, 6.0f);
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

    if (mode == 1u) {
        return v1;  // BandPass
    }
    if (mode == 2u) {
        return input - k * v1 - v2;  // HighPass
    }
    return v2;  // LowPass
}

[[nodiscard]] float compute_stage_pan(float world_x, const sim::StageDef& stage) noexcept {
    const float half_span = std::max(12.0f, 0.5f * (to_f(stage.floor_x_max) - to_f(stage.floor_x_min)));
    return std::clamp(world_x / half_span, -0.82f, 0.82f);
}

}  // namespace

void sanitize_audio_settings(AudioSettings& cfg) noexcept {
    const AudioSettings def = AudioSettings::defaults();
    cfg.master_volume = sanitize_unit_float(cfg.master_volume, def.master_volume);
    cfg.sfx_volume = sanitize_unit_float(cfg.sfx_volume, def.sfx_volume);
    cfg.music_volume = sanitize_unit_float(cfg.music_volume, def.music_volume);
    cfg.announcer_volume = sanitize_unit_float(cfg.announcer_volume, def.announcer_volume);
}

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
    constexpr int kChunkFrames = 512;
    constexpr int kFrameBytes = kChannels * static_cast<int>(sizeof(float));
    std::array<float, kChunkFrames * kChannels> chunk{};
    int remaining_bytes = additional_amount;
    while (remaining_bytes > 0) {
        const int req_frames = (remaining_bytes + kFrameBytes - 1) / kFrameBytes;
        const int frames = std::min<int>(kChunkFrames, req_frames);
        self->mix_stereo_frames(chunk.data(), static_cast<std::size_t>(frames));
        const int bytes = frames * kFrameBytes;
        SDL_PutAudioStreamData(stream, chunk.data(), bytes);
        remaining_bytes -= bytes;
    }
}

bool FeelAudio::init() {
    shutdown();
    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = kChannels;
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

void FeelAudio::set_settings(const AudioSettings& settings) noexcept {
    AudioSettings clean = settings;
    sanitize_audio_settings(clean);
    std::lock_guard<std::mutex> lock(mutex_);
    const bool was_muted = settings_.master_muted;
    settings_ = clean;
    if (settings_.master_muted) {
        smooth_master_gain_ = 0.0f;
        voice_.clear();
        callout_voice_.clear();
    } else if (was_muted) {
        // Unmute ramps smoothly up from 0 over ~8 ms.
        smooth_master_gain_ = 0.0f;
    }
    if (!settings_.music_enabled) {
        smooth_music_gain_ = 0.0f;
    }
    if (!settings_.announcer_enabled) {
        voice_.clear();
        smooth_announcer_gain_ = 0.0f;
    }
    if (!settings_.voice_callouts_enabled) {
        callout_voice_.clear();
        smooth_callout_gain_ = 0.0f;
    }
}

AudioSettings FeelAudio::settings() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return settings_;
}

void FeelAudio::set_muted(bool muted) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool was_muted = settings_.master_muted;
    settings_.master_muted = muted;
    if (muted) {
        voice_.clear();
        callout_voice_.clear();
    }
    if (muted || was_muted) {
        smooth_master_gain_ = 0.0f;
    }
}

bool FeelAudio::is_muted() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return settings_.master_muted;
}

void FeelAudio::set_volume(float volume) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    settings_.master_volume = sanitize_unit_float(volume, AudioSettings::defaults().master_volume);
}

float FeelAudio::volume() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return settings_.master_volume;
}

void FeelAudio::trigger_announcer(AnnouncerCue cue) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (settings_.master_muted || !settings_.announcer_enabled) {
        return;
    }
    voice_.trigger(cue);
}

void FeelAudio::trigger_callout(FighterCalloutCue cue) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (settings_.master_muted || !settings_.voice_callouts_enabled || cue == FighterCalloutCue::None) {
        return;
    }
    callout_voice_.trigger_callout(cue);
}

bool FeelAudio::is_announcer_active() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return voice_.is_active();
}

bool FeelAudio::is_callout_active() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return callout_voice_.is_active();
}

AnnouncerCue FeelAudio::active_announcer_cue() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return voice_.active_cue();
}

FighterCalloutCue FeelAudio::active_callout_cue() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return callout_voice_.active_callout();
}

void FeelAudio::set_music_playing(bool playing) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    music_playing_ = playing;
}

void FeelAudio::set_music_track(MusicTrackId id, uint8_t variant) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    music_.set_track(id, variant);
}

void FeelAudio::set_music_intensity(MusicIntensity intensity) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    music_.set_intensity(intensity);
}

void FeelAudio::set_music_bank(const MusicBank& bank) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    music_.set_bank(bank);
}

void FeelAudio::set_music_track_def(MusicTrackId id, const MusicTrackDef& def) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    music_.set_track_def(id, def);
}

MusicBank FeelAudio::music_bank() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return music_.bank();
}

void FeelAudio::trigger_music_beat_drop() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    music_.trigger_beat_drop();
}

void FeelAudio::restart_music_bar() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    music_.restart_bar();
}

MusicPlaybackSnapshot FeelAudio::music_playback_snapshot() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return music_.snapshot();
}

void FeelAudio::trigger_cue(SoundCue cue, float intensity, float pan) {
    const float clamped = std::isfinite(intensity) ? std::clamp(intensity, 0.25f, 2.0f) : 1.0f;
    const float cpan = std::isfinite(pan) ? std::clamp(pan, -0.85f, 0.85f) : 0.0f;
    const float angle = (cpan + 1.0f) * (kPi * 0.25f);

    SfxVoice v{};
    v.active = true;
    v.cue = cue;
    v.pan_l = std::cos(angle);
    v.pan_r = std::sin(angle);
    v.elapsed_samples = 0u;

    switch (cue) {
        case SoundCue::Hit: {
            const bool heavy = (clamped >= 1.15f);
            v.wave_a = heavy ? SfxWave::Saw : SfxWave::Triangle;
            v.wave_b = SfxWave::Square;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 220.0f + (120.0f * clamped);
            v.end_freq = heavy ? 46.0f : 72.0f;
            v.osc_b_ratio = heavy ? 1.498f : 1.335f;
            v.osc_b_mix = heavy ? 0.36f : 0.24f;
            v.sub_start_freq = heavy ? 130.0f : 95.0f;
            v.sub_end_freq = heavy ? 38.0f : 48.0f;
            v.sub_mix = heavy ? 0.58f : 0.28f;
            v.filter_start_hz = heavy ? 5200.0f : 3800.0f;
            v.filter_end_hz = heavy ? 340.0f : 560.0f;
            v.filter_q = heavy ? 1.85f : 1.25f;
            v.gain = std::min(0.90f, 0.44f + 0.22f * clamped);
            v.noise_mix = heavy ? 0.42f : 0.30f;
            v.stereo_spread = heavy ? 0.28f : 0.14f;
            v.decay_power = heavy ? 1.8f : 2.3f;
            v.attack_samples = 64u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * (0.085f + 0.050f * clamped));
            break;
        }

        case SoundCue::ShieldBlock:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Sine;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 1120.0f;
            v.end_freq = 680.0f;
            v.osc_b_ratio = 1.505f;
            v.osc_b_mix = 0.45f;
            v.filter_start_hz = 2600.0f;
            v.filter_end_hz = 1150.0f;
            v.filter_q = 2.6f;
            v.gain = 0.52f;
            v.noise_mix = 0.18f;
            v.stereo_spread = 0.24f;
            v.decay_power = 2.1f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.085f);
            break;

        case SoundCue::ShieldBreak:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Square;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 1480.0f;
            v.end_freq = 120.0f;
            v.osc_b_ratio = 1.414f;
            v.osc_b_mix = 0.50f;
            v.sub_start_freq = 120.0f;
            v.sub_end_freq = 36.0f;
            v.sub_mix = 0.52f;
            v.filter_start_hz = 5600.0f;
            v.filter_end_hz = 420.0f;
            v.filter_q = 2.2f;
            v.gain = 0.80f;
            v.noise_mix = 0.48f;
            v.stereo_spread = 0.38f;
            v.decay_power = 1.6f;
            v.attack_samples = 64u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.38f);
            break;

        case SoundCue::Jump:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Sine;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 220.0f;
            v.end_freq = 510.0f;
            v.osc_b_ratio = 2.0f;
            v.osc_b_mix = 0.18f;
            v.filter_start_hz = 1200.0f;
            v.filter_end_hz = 3200.0f;
            v.filter_q = 1.4f;
            v.gain = 0.28f;
            v.noise_mix = 0.08f;
            v.stereo_spread = 0.10f;
            v.decay_power = 1.9f;
            v.attack_samples = 96u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.075f);
            break;

        case SoundCue::DoubleJump:
            v.wave_a = SfxWave::Sine;
            v.wave_b = SfxWave::Triangle;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 390.0f;
            v.end_freq = 860.0f;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.42f;
            v.filter_start_hz = 1800.0f;
            v.filter_end_hz = 4200.0f;
            v.filter_q = 1.7f;
            v.gain = 0.34f;
            v.noise_mix = 0.12f;
            v.stereo_spread = 0.30f;
            v.decay_power = 1.8f;
            v.attack_samples = 80u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.11f);
            break;

        case SoundCue::Land:
            v.wave_a = SfxWave::Sine;
            v.wave_b = SfxWave::Triangle;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 135.0f;
            v.end_freq = 52.0f;
            v.osc_b_ratio = 0.5f;
            v.osc_b_mix = 0.20f;
            v.filter_start_hz = 520.0f;
            v.filter_end_hz = 180.0f;
            v.filter_q = 0.9f;
            v.gain = 0.22f;
            v.noise_mix = 0.24f;
            v.stereo_spread = 0.08f;
            v.decay_power = 2.6f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.048f);
            break;

        case SoundCue::LedgeGrab:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Sine;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 620.0f;
            v.end_freq = 940.0f;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.35f;
            v.filter_start_hz = 2200.0f;
            v.filter_end_hz = 3100.0f;
            v.filter_q = 2.0f;
            v.gain = 0.34f;
            v.noise_mix = 0.12f;
            v.stereo_spread = 0.18f;
            v.decay_power = 2.2f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.055f);
            break;

        case SoundCue::Grab:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Saw;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 360.0f;
            v.end_freq = 190.0f;
            v.osc_b_ratio = 1.25f;
            v.osc_b_mix = 0.30f;
            v.filter_start_hz = 1800.0f;
            v.filter_end_hz = 640.0f;
            v.filter_q = 1.5f;
            v.gain = 0.38f;
            v.noise_mix = 0.28f;
            v.stereo_spread = 0.16f;
            v.decay_power = 2.1f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.075f);
            break;

        case SoundCue::Projectile:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Square;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 920.0f;
            v.end_freq = 360.0f;
            v.osc_b_ratio = 1.008f;
            v.osc_b_mix = 0.42f;
            v.filter_start_hz = 4600.0f;
            v.filter_end_hz = 950.0f;
            v.filter_q = 2.4f;
            v.gain = 0.32f;
            v.noise_mix = 0.10f;
            v.stereo_spread = 0.22f;
            v.decay_power = 1.8f;
            v.attack_samples = 64u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.095f);
            break;

        case SoundCue::KO:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Triangle;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 210.0f;
            v.end_freq = 34.0f;
            v.osc_b_ratio = 1.498f;
            v.osc_b_mix = 0.40f;
            v.sub_start_freq = 145.0f;
            v.sub_end_freq = 30.0f;
            v.sub_mix = 0.72f;
            v.filter_start_hz = 4400.0f;
            v.filter_end_hz = 240.0f;
            v.filter_q = 1.6f;
            v.gain = 0.90f;
            v.noise_mix = 0.52f;
            v.stereo_spread = 0.42f;
            v.decay_power = 1.5f;
            v.attack_samples = 72u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.50f);
            break;

        case SoundCue::Dodge:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Sine;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 560.0f;
            v.end_freq = 210.0f;
            v.osc_b_ratio = 1.25f;
            v.osc_b_mix = 0.25f;
            v.filter_start_hz = 3200.0f;
            v.filter_end_hz = 650.0f;
            v.filter_q = 1.9f;
            v.gain = 0.34f;
            v.noise_mix = 0.52f;
            v.stereo_spread = 0.26f;
            v.decay_power = 2.0f;
            v.attack_samples = 72u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.095f);
            break;

        case SoundCue::Tech:
            v.wave_a = SfxWave::Sine;
            v.wave_b = SfxWave::Triangle;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 880.0f;
            v.end_freq = 1320.0f;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.48f;
            v.filter_start_hz = 2200.0f;
            v.filter_end_hz = 4800.0f;
            v.filter_q = 2.1f;
            v.gain = 0.42f;
            v.noise_mix = 0.06f;
            v.stereo_spread = 0.34f;
            v.decay_power = 1.9f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.095f);
            break;

        case SoundCue::ChargeReady:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Sine;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 520.0f;
            v.end_freq = 1040.0f;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.55f;
            v.filter_start_hz = 1600.0f;
            v.filter_end_hz = 4400.0f;
            v.filter_q = 2.4f;
            v.gain = 0.46f;
            v.noise_mix = 0.04f;
            v.stereo_spread = 0.36f;
            v.decay_power = 1.5f;
            v.attack_samples = 64u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.16f);
            break;

        case SoundCue::Reflect:
            v.wave_a = SfxWave::Square;
            v.wave_b = SfxWave::Sine;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 1280.0f;
            v.end_freq = 1920.0f;
            v.osc_b_ratio = 1.414f;
            v.osc_b_mix = 0.52f;
            v.filter_start_hz = 3200.0f;
            v.filter_end_hz = 6200.0f;
            v.filter_q = 3.0f;
            v.gain = 0.50f;
            v.noise_mix = 0.08f;
            v.stereo_spread = 0.42f;
            v.decay_power = 2.1f;
            v.attack_samples = 32u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.12f);
            break;

        case SoundCue::CopyAcquire:
            v.wave_a = SfxWave::Sine;
            v.wave_b = SfxWave::Triangle;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 660.0f;
            v.end_freq = 1320.0f;
            v.osc_b_ratio = 1.25f;
            v.osc_b_mix = 0.50f;
            v.filter_start_hz = 2400.0f;
            v.filter_end_hz = 5600.0f;
            v.filter_q = 1.8f;
            v.gain = 0.48f;
            v.noise_mix = 0.05f;
            v.stereo_spread = 0.38f;
            v.decay_power = 1.6f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.17f);
            break;

        case SoundCue::SeismicSlam:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Triangle;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 165.0f;
            v.end_freq = 42.0f;
            v.osc_b_ratio = 0.50f;
            v.osc_b_mix = 0.45f;
            v.sub_start_freq = 120.0f;
            v.sub_end_freq = 36.0f;
            v.sub_mix = 0.68f;
            v.filter_start_hz = 1800.0f;
            v.filter_end_hz = 260.0f;
            v.filter_q = 1.4f;
            v.gain = 0.62f;
            v.noise_mix = 0.42f;
            v.stereo_spread = 0.24f;
            v.decay_power = 1.8f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.22f);
            break;

        case SoundCue::CounterTrigger:
            v.wave_a = SfxWave::Square;
            v.wave_b = SfxWave::Sine;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 1480.0f;
            v.end_freq = 2240.0f;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.55f;
            v.filter_start_hz = 2800.0f;
            v.filter_end_hz = 6400.0f;
            v.filter_q = 2.8f;
            v.gain = 0.54f;
            v.noise_mix = 0.14f;
            v.stereo_spread = 0.44f;
            v.decay_power = 1.9f;
            v.attack_samples = 24u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.16f);
            break;

        case SoundCue::GrappleBlast:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Square;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 260.0f;
            v.end_freq = 54.0f;
            v.osc_b_ratio = 0.75f;
            v.osc_b_mix = 0.42f;
            v.sub_start_freq = 145.0f;
            v.sub_end_freq = 38.0f;
            v.sub_mix = 0.72f;
            v.filter_start_hz = 3200.0f;
            v.filter_end_hz = 380.0f;
            v.filter_q = 1.5f;
            v.gain = 0.62f;
            v.noise_mix = 0.48f;
            v.stereo_spread = 0.30f;
            v.decay_power = 1.7f;
            v.attack_samples = 32u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.21f);
            break;

        case SoundCue::ThrusterIgnite:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Triangle;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 340.0f;
            v.end_freq = 920.0f;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.38f;
            v.filter_start_hz = 1200.0f;
            v.filter_end_hz = 4600.0f;
            v.filter_q = 1.7f;
            v.gain = 0.50f;
            v.noise_mix = 0.44f;
            v.stereo_spread = 0.38f;
            v.decay_power = 1.4f;
            v.attack_samples = 40u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.19f);
            break;

        case SoundCue::MonolithSlam:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Square;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 190.0f;
            v.end_freq = 48.0f;
            v.osc_b_ratio = 1.414f;
            v.osc_b_mix = 0.36f;
            v.sub_start_freq = 135.0f;
            v.sub_end_freq = 40.0f;
            v.sub_mix = 0.66f;
            v.filter_start_hz = 2400.0f;
            v.filter_end_hz = 320.0f;
            v.filter_q = 1.9f;
            v.gain = 0.60f;
            v.noise_mix = 0.34f;
            v.stereo_spread = 0.26f;
            v.decay_power = 1.9f;
            v.attack_samples = 36u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.20f);
            break;

        case SoundCue::CitadelShock:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Square;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 140.0f;
            v.end_freq = 34.0f;
            v.osc_b_ratio = 0.50f;
            v.osc_b_mix = 0.50f;
            v.sub_start_freq = 110.0f;
            v.sub_end_freq = 30.0f;
            v.sub_mix = 0.78f;
            v.filter_start_hz = 2600.0f;
            v.filter_end_hz = 240.0f;
            v.filter_q = 1.8f;
            v.gain = 0.64f;
            v.noise_mix = 0.46f;
            v.stereo_spread = 0.32f;
            v.decay_power = 1.6f;
            v.attack_samples = 40u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.24f);
            break;

        case SoundCue::ItemPickup:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Sine;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 580.0f;
            v.end_freq = 1160.0f;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.52f;
            v.filter_start_hz = 2000.0f;
            v.filter_end_hz = 4800.0f;
            v.filter_q = 2.0f;
            v.gain = std::min(0.62f, 0.38f * clamped);
            v.noise_mix = 0.05f;
            v.stereo_spread = 0.30f;
            v.decay_power = 1.7f;
            v.attack_samples = 36u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.11f);
            break;

        case SoundCue::ItemThrow:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Saw;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 460.0f;
            v.end_freq = 190.0f;
            v.osc_b_ratio = 1.25f;
            v.osc_b_mix = 0.28f;
            v.filter_start_hz = 2600.0f;
            v.filter_end_hz = 780.0f;
            v.filter_q = 1.6f;
            v.gain = 0.38f;
            v.noise_mix = 0.36f;
            v.stereo_spread = 0.22f;
            v.decay_power = 2.0f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.095f);
            break;

        case SoundCue::CrateBreak:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Square;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 320.0f;
            v.end_freq = 78.0f;
            v.osc_b_ratio = 1.414f;
            v.osc_b_mix = 0.44f;
            v.sub_start_freq = 115.0f;
            v.sub_end_freq = 42.0f;
            v.sub_mix = 0.46f;
            v.filter_start_hz = 4200.0f;
            v.filter_end_hz = 460.0f;
            v.filter_q = 1.7f;
            v.gain = 0.58f;
            v.noise_mix = 0.56f;
            v.stereo_spread = 0.34f;
            v.decay_power = 1.9f;
            v.attack_samples = 32u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.19f);
            break;

        case SoundCue::ArcBlaster:
            v.wave_a = SfxWave::Square;
            v.wave_b = SfxWave::Saw;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 1760.0f;
            v.end_freq = 420.0f;
            v.osc_b_ratio = 1.012f;
            v.osc_b_mix = 0.48f;
            v.filter_start_hz = 5200.0f;
            v.filter_end_hz = 1100.0f;
            v.filter_q = 2.6f;
            v.gain = 0.44f;
            v.noise_mix = 0.16f;
            v.stereo_spread = 0.28f;
            v.decay_power = 1.9f;
            v.attack_samples = 24u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.11f);
            break;

        case SoundCue::ItemExplosion:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Triangle;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 185.0f;
            v.end_freq = 32.0f;
            v.osc_b_ratio = 1.498f;
            v.osc_b_mix = 0.42f;
            v.sub_start_freq = 140.0f;
            v.sub_end_freq = 28.0f;
            v.sub_mix = 0.78f;
            v.filter_start_hz = 4200.0f;
            v.filter_end_hz = 220.0f;
            v.filter_q = 1.6f;
            v.gain = std::min(0.92f, 0.72f * clamped);
            v.noise_mix = 0.56f;
            v.stereo_spread = 0.44f;
            v.decay_power = 1.45f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.42f);
            break;

        case SoundCue::SingularityBurst:
            v.wave_a = SfxWave::Sine;
            v.wave_b = SfxWave::Saw;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 95.0f;
            v.end_freq = 620.0f;
            v.osc_b_ratio = 1.414f;
            v.osc_b_mix = 0.54f;
            v.sub_start_freq = 125.0f;
            v.sub_end_freq = 30.0f;
            v.sub_mix = 0.70f;
            v.filter_start_hz = 900.0f;
            v.filter_end_hz = 4400.0f;
            v.filter_q = 2.4f;
            v.gain = std::min(0.86f, 0.68f * clamped);
            v.noise_mix = 0.28f;
            v.stereo_spread = 0.48f;
            v.decay_power = 1.55f;
            v.attack_samples = 56u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.36f);
            break;

        case SoundCue::CountdownTick:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Sine;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 523.25f * clamped;
            v.end_freq = 659.25f * clamped;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.45f;
            v.filter_start_hz = 2200.0f * clamped;
            v.filter_end_hz = 3800.0f * clamped;
            v.filter_q = 2.0f;
            v.gain = 0.46f;
            v.noise_mix = 0.03f;
            v.stereo_spread = 0.28f;
            v.decay_power = 1.9f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.22f);
            break;

        case SoundCue::CountdownGo:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Square;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 440.0f;
            v.end_freq = 587.33f;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.50f;
            v.sub_start_freq = 146.83f;
            v.sub_end_freq = 110.0f;
            v.sub_mix = 0.42f;
            v.filter_start_hz = 5200.0f;
            v.filter_end_hz = 1900.0f;
            v.filter_q = 1.7f;
            v.gain = std::min(0.76f, 0.58f * clamped);
            v.noise_mix = 0.12f;
            v.stereo_spread = 0.44f;
            v.decay_power = 1.5f;
            v.attack_samples = 64u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.42f);
            break;

        case SoundCue::StrongCharge:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Triangle;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 190.0f * clamped;
            v.end_freq = 540.0f * clamped;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.44f;
            v.sub_start_freq = 95.0f;
            v.sub_end_freq = 155.0f;
            v.sub_mix = 0.24f;
            v.filter_start_hz = 780.0f;
            v.filter_end_hz = 3200.0f;
            v.filter_q = 2.1f;
            v.gain = std::min(0.62f, 0.36f * clamped);
            v.noise_mix = 0.14f;
            v.stereo_spread = 0.30f;
            v.decay_power = 1.35f;
            v.attack_samples = 192u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.34f);
            break;

        case SoundCue::BlasterCharge:
            v.wave_a = SfxWave::Square;
            v.wave_b = SfxWave::Saw;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 420.0f;
            v.end_freq = 1680.0f;
            v.osc_b_ratio = 1.015f;
            v.osc_b_mix = 0.48f;
            v.filter_start_hz = 1100.0f;
            v.filter_end_hz = 5400.0f;
            v.filter_q = 2.8f;
            v.gain = std::min(0.56f, 0.40f * clamped);
            v.noise_mix = 0.10f;
            v.stereo_spread = 0.32f;
            v.decay_power = 1.30f;
            v.attack_samples = 144u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.30f);
            break;

        case SoundCue::HolsterToggle:
            v.wave_a = SfxWave::Triangle;
            v.wave_b = SfxWave::Square;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = (clamped < 1.0f) ? 1480.0f : 980.0f;
            v.end_freq = (clamped < 1.0f) ? 620.0f : 1760.0f;
            v.osc_b_ratio = 1.50f;
            v.osc_b_mix = 0.32f;
            v.filter_start_hz = 2800.0f;
            v.filter_end_hz = 1600.0f;
            v.filter_q = 2.6f;
            v.gain = 0.38f;
            v.noise_mix = 0.28f;
            v.stereo_spread = 0.16f;
            v.decay_power = 2.6f;
            v.attack_samples = 24u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.055f);
            break;

        case SoundCue::PsiEnergy:
            v.wave_a = SfxWave::Sine;
            v.wave_b = SfxWave::Triangle;
            v.filter_mode = SfxFilterMode::BandPass;
            v.start_freq = 660.0f * std::min(1.35f, clamped);
            v.end_freq = 1320.0f * std::min(1.35f, clamped);
            v.osc_b_ratio = 1.498f;
            v.osc_b_mix = 0.56f;
            v.filter_start_hz = 1800.0f;
            v.filter_end_hz = 5600.0f;
            v.filter_q = 3.1f;
            v.gain = std::min(0.60f, 0.42f * clamped);
            v.noise_mix = 0.12f;
            v.stereo_spread = 0.46f;
            v.decay_power = 1.55f;
            v.attack_samples = 96u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.26f);
            break;

        case SoundCue::SuperFlash:
            v.wave_a = SfxWave::Saw;
            v.wave_b = SfxWave::Square;
            v.filter_mode = SfxFilterMode::LowPass;
            v.start_freq = 280.0f;
            v.end_freq = 44.0f;
            v.osc_b_ratio = 1.498f;
            v.osc_b_mix = 0.50f;
            v.sub_start_freq = 165.0f;
            v.sub_end_freq = 32.0f;
            v.sub_mix = 0.80f;
            v.filter_start_hz = 6200.0f;
            v.filter_end_hz = 420.0f;
            v.filter_q = 2.0f;
            v.gain = std::min(0.92f, 0.72f * clamped);
            v.noise_mix = 0.34f;
            v.stereo_spread = 0.50f;
            v.decay_power = 1.40f;
            v.attack_samples = 48u;
            v.duration_samples = static_cast<uint32_t>(kSampleRate * 0.46f);
            break;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    last_triggered_cue_ = cue;
    if (cue == SoundCue::KO) {
        ko_duck_ = std::max(ko_duck_, 0.42f);
    }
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

void FeelAudio::on_state_step(
    const sim::GameState& prev,
    const sim::GameState& curr,
    const sim::SimRules& rules) {
    last_triggered_count_ = 0u;
    const sim::StageDef& stage = rules.stage(static_cast<sim::StageId>(curr.stage.stage_id));

    auto ultimate_callout_for = [&](sim::CharacterId cid) noexcept -> FighterCalloutCue {
        switch (cid) {
            case sim::CharacterId::Base:    return FighterCalloutCue::VanguardUltimate;
            case sim::CharacterId::Striker: return FighterCalloutCue::StrikerUltimate;
            case sim::CharacterId::Blitz:   return FighterCalloutCue::BlitzUltimate;
            case sim::CharacterId::Zephyr:  return FighterCalloutCue::ZephyrUltimate;
            case sim::CharacterId::Titan:   return FighterCalloutCue::TitanUltimate;
            case sim::CharacterId::Quake:   return FighterCalloutCue::QuakeUltimate;
            case sim::CharacterId::Esper:   return FighterCalloutCue::EsperUltimate;
            case sim::CharacterId::Civic:   return FighterCalloutCue::CivicUltimate;
            case sim::CharacterId::Fluxo:   return FighterCalloutCue::FluxoUltimate;
            default: {
                switch (rules.character(cid).anim_style) {
                    case sim::AnimStyle::Rushdown:  return FighterCalloutCue::StrikerUltimate;
                    case sim::AnimStyle::Spacie:    return FighterCalloutCue::BlitzUltimate;
                    case sim::AnimStyle::Floaty:    return FighterCalloutCue::ZephyrUltimate;
                    case sim::AnimStyle::Heavy:     return FighterCalloutCue::TitanUltimate;
                    case sim::AnimStyle::Siege:     return FighterCalloutCue::QuakeUltimate;
                    case sim::AnimStyle::Psychic:   return FighterCalloutCue::EsperUltimate;
                    case sim::AnimStyle::Architect: return FighterCalloutCue::CivicUltimate;
                    case sim::AnimStyle::FluxHydro:
                    case sim::AnimStyle::FluxBio:
                    case sim::AnimStyle::FluxPyro:  return FighterCalloutCue::FluxoUltimate;
                    case sim::AnimStyle::Balanced:
                    default:                        return FighterCalloutCue::VanguardUltimate;
                }
            }
        }
    };

    // Global 3-2-1-FIGHT! countdown chimes & announcer cues
    const uint8_t p_cd = prev.stage.countdown_frames;
    const uint8_t c_cd = curr.stage.countdown_frames;
    if (p_cd >= 180u && c_cd < 180u) {
        trigger_announcer(AnnouncerCue::Three);
        trigger_cue(SoundCue::CountdownTick, 0.85f, 0.0f);
        ++last_triggered_count_;
    } else if (p_cd >= 120u && c_cd < 120u && c_cd > 60u) {
        trigger_announcer(AnnouncerCue::Two);
        trigger_cue(SoundCue::CountdownTick, 1.00f, 0.0f);
        ++last_triggered_count_;
    } else if (p_cd >= 60u && c_cd < 60u && c_cd > 0u) {
        trigger_announcer(AnnouncerCue::One);
        trigger_cue(SoundCue::CountdownTick, 1.20f, 0.0f);
        ++last_triggered_count_;
    } else if (p_cd > 0u && c_cd == 0u) {
        trigger_announcer(AnnouncerCue::Fight);
        trigger_cue(SoundCue::CountdownGo, 1.15f, 0.0f);
        ++last_triggered_count_;
    }

    // Global Super-Flash activation stinger
    if (prev.stage.super_flash_frames == 0u && curr.stage.super_flash_frames > 0u) {
        trigger_cue(SoundCue::SuperFlash, 1.15f, 0.0f);
        ++last_triggered_count_;
    }

    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& p = prev.fighters[i];
        const sim::FighterState& c = curr.fighters[i];

        const bool entered_ko_delay =
            (c.action_state == sim::ActionState::KoDelay && p.action_state != sim::ActionState::KoDelay);
        const bool entered_respawn_direct =
            (c.action_state == sim::ActionState::Respawn &&
             p.action_state != sim::ActionState::Respawn &&
             p.action_state != sim::ActionState::KoDelay);
        const bool ko_triggered =
            (p.active != 0u && c.active == 0u) ||
            (p.active != 0u && c.stocks < p.stocks && p.action_state != sim::ActionState::KoDelay) ||
            entered_ko_delay ||
            entered_respawn_direct;
        if (ko_triggered) {
            const float ko_x = (c.active == 0u)
                                   ? to_f(c.pos.x)
                                   : to_f(p.pos.x + p.vel.x + p.knockback_vel.x);
            trigger_cue(SoundCue::KO, 1.0f, compute_stage_pan(ko_x, stage));
            ++last_triggered_count_;
            continue;
        }
        if (c.active == 0u || c.action_state == sim::ActionState::KoDelay) {
            continue;
        }

        const float pan = compute_stage_pan(to_f(c.pos.x), stage);

        // Ultimate activation callout (dedicated 2nd voice channel)
        if (c.action_state == sim::ActionState::Ultimate && p.action_state != sim::ActionState::Ultimate) {
            trigger_callout(ultimate_callout_for(c.character_id));
            ++last_triggered_count_;
        }

        // Weapon holster magnetic stow/draw click (strictly gated on BlasterChargeOrMelee — never PocketVault!)
        if (p.weapon_holstered != c.weapon_holstered) {
            if (sim::effective_move_def(c, sim::MoveId::NeutralSpecial, rules).special_behavior ==
                sim::SpecialBehavior::BlasterChargeOrMelee) {
                trigger_cue(SoundCue::HolsterToggle, (c.weapon_holstered != 0u) ? 0.90f : 1.05f, pan);
                ++last_triggered_count_;
            }
        }

        // Strong charge anticipation turbine, threshold pulses & release emphasis
        if (c.action_state == sim::ActionState::StrongCharge &&
            p.action_state != sim::ActionState::StrongCharge) {
            trigger_cue(SoundCue::StrongCharge, 0.85f, pan);
            ++last_triggered_count_;
        } else if (c.action_state == sim::ActionState::StrongCharge) {
            if (p.strong_charge < 30u && c.strong_charge >= 30u) {
                trigger_cue(SoundCue::StrongCharge, 1.15f, pan);
                ++last_triggered_count_;
            } else if (p.strong_charge < 60u && c.strong_charge >= 60u) {
                trigger_cue(SoundCue::ChargeReady, 1.10f, pan);
                ++last_triggered_count_;
            }
        } else if (p.action_state == sim::ActionState::StrongCharge &&
                   c.action_state == sim::ActionState::Attack) {
            const float rel_i = std::clamp(1.10f + static_cast<float>(c.strong_charge) * 0.008f, 1.10f, 1.60f);
            trigger_cue(SoundCue::StrongCharge, rel_i, pan);
            ++last_triggered_count_;
        }

        // BlasterChargeOrMelee Phase 1 anticipation whine
        if (c.action_state == sim::ActionState::SpecialCharge &&
            c.special_phase == 1u &&
            (p.action_state != sim::ActionState::SpecialCharge || p.special_phase != 1u)) {
            const sim::MoveId chg_mid = static_cast<sim::MoveId>(c.active_move_id);
            if (sim::effective_move_def(c, chg_mid, rules).special_behavior == sim::SpecialBehavior::BlasterChargeOrMelee) {
                trigger_cue(SoundCue::BlasterCharge, 1.0f, pan);
                ++last_triggered_count_;
            }
        }

        // Signature special callouts & psychic energy SFX (honors copied specials via effective_move_character)
        const bool resumed_same_attack_from_hitlag =
            (p.action_state == sim::ActionState::Hitlag &&
             p.active_move_id == c.active_move_id);
        const bool entered_special_attack =
            (c.action_state == sim::ActionState::Attack) &&
            (p.action_state != sim::ActionState::Attack || p.active_move_id != c.active_move_id) &&
            !resumed_same_attack_from_hitlag;
        if (entered_special_attack) {
            const sim::MoveId sp_mid = static_cast<sim::MoveId>(c.active_move_id);
            const sim::CharacterId eff_cid = sim::effective_move_character(c, sp_mid, rules);
            const sim::SpecialBehavior sp_b = sim::effective_move_def(c, sp_mid, rules).special_behavior;
            if (eff_cid == sim::CharacterId::Striker && sp_mid == sim::MoveId::NeutralSpecial) {
                trigger_callout(FighterCalloutCue::StrikerPowerPunch);
            } else if (eff_cid == sim::CharacterId::Blitz && sp_mid == sim::MoveId::SideSpecial) {
                trigger_callout(FighterCalloutCue::BlitzRush);
            } else {
                switch (sp_b) {
                    case sim::SpecialBehavior::MultiHitRise:
                        trigger_callout(FighterCalloutCue::VanguardAegis);
                        break;
                    case sim::SpecialBehavior::MonolithDrop:
                        trigger_callout(FighterCalloutCue::ZephyrDrop);
                        break;
                    case sim::SpecialBehavior::ChargePunch:
                        trigger_callout(FighterCalloutCue::TitanMegaton);
                        break;
                    case sim::SpecialBehavior::CitadelAnchor:
                        trigger_callout(FighterCalloutCue::QuakeAnchor);
                        break;
                    case sim::SpecialBehavior::PsiFlash:
                        trigger_callout(FighterCalloutCue::EsperPsiFlash);
                        trigger_cue(SoundCue::PsiEnergy, 1.00f, pan);
                        ++last_triggered_count_;
                        break;
                    case sim::SpecialBehavior::PsiBurn:
                        trigger_callout(FighterCalloutCue::EsperPsiBurn);
                        trigger_cue(SoundCue::PsiEnergy, 0.95f, pan);
                        ++last_triggered_count_;
                        break;
                    case sim::SpecialBehavior::PsiRocket:
                        trigger_callout(FighterCalloutCue::EsperPsiRocket);
                        trigger_cue(SoundCue::PsiEnergy, 1.05f, pan);
                        ++last_triggered_count_;
                        break;
                    case sim::SpecialBehavior::PsiMagnet:
                        trigger_cue(SoundCue::PsiEnergy, 0.90f, pan);
                        ++last_triggered_count_;
                        break;
                    case sim::SpecialBehavior::PocketVault:
                        trigger_callout(FighterCalloutCue::CivicPocket);
                        trigger_cue(SoundCue::Reflect, (c.weapon_holstered != 0u) ? 1.15f : 0.88f, pan);
                        ++last_triggered_count_;
                        break;
                    case sim::SpecialBehavior::DroneRocket:
                        trigger_callout(FighterCalloutCue::CivicRocket);
                        break;
                    case sim::SpecialBehavior::BalloonLift:
                        trigger_cue(SoundCue::Jump, 1.15f, pan);
                        ++last_triggered_count_;
                        break;
                    case sim::SpecialBehavior::HoloTree:
                        // sim/physics.cpp assigns special_phase (0=plant, 1=water, 2=hatchet, 3=whiff)
                        // on state_frame == 1u; emit phase-specific SFX there instead of frame 0.
                        break;
                    case sim::SpecialBehavior::PhaseShift:
                        // Emit FluxoShift cleanly on frame 8 morph burst only (silence on cooldown fizzle!).
                        break;
                    case sim::SpecialBehavior::HydroStream:
                    case sim::SpecialBehavior::SolarBurst:
                    case sim::SpecialBehavior::BioDisc:
                    case sim::SpecialBehavior::PyroFlame:
                        // Emitted cleanly once on actual projectile spawn below.
                        break;
                    case sim::SpecialBehavior::HydroSlide:
                        trigger_cue(SoundCue::Dodge, 1.15f, pan);
                        ++last_triggered_count_;
                        break;
                    case sim::SpecialBehavior::VineTether:
                        trigger_callout(FighterCalloutCue::FluxoBio);
                        break;
                    case sim::SpecialBehavior::FlareBlitz:
                        trigger_callout(FighterCalloutCue::FluxoPyro);
                        break;
                    default:
                        break;
                }
            }
        }

        const bool entered_hitlag =
            (c.action_state == sim::ActionState::Hitlag) &&
            (p.action_state != sim::ActionState::Hitlag || c.hitlag_frames > p.hitlag_frames);
        const bool direct_hitstun_damage =
            (c.damage > p.damage) &&
            (c.action_state == sim::ActionState::Hitstun) &&
            (p.action_state != sim::ActionState::Hitlag);
        if (entered_hitlag || direct_hitstun_damage) {
            const float kb_speed = to_f(c.knockback_vel.length());
            const float dmg_delta = std::max(0.0f, to_f(c.damage - p.damage));
            const float intensity = std::clamp(0.45f + kb_speed * 1.25f + dmg_delta * 0.025f, 0.40f, 2.0f);
            trigger_cue(SoundCue::Hit, intensity, pan);
            ++last_triggered_count_;
        }

        if (c.action_state == sim::ActionState::ShieldBreak &&
            p.action_state != sim::ActionState::ShieldBreak) {
            trigger_cue(SoundCue::ShieldBreak, 1.0f, pan);
            ++last_triggered_count_;
        } else if (c.action_state == sim::ActionState::Shield) {
            const bool frame1_block = (p.action_state != sim::ActionState::Shield && c.shieldstun_frames > 0u);
            const bool ongoing_block =
                (p.action_state == sim::ActionState::Shield && c.shieldstun_frames > p.shieldstun_frames);
            if (frame1_block || ongoing_block) {
                trigger_cue(SoundCue::ShieldBlock, 1.0f, pan);
                ++last_triggered_count_;
            }
        }

        const bool air_double_jump =
            (p.grounded == 0u && c.grounded == 0u && c.jumps_remaining < p.jumps_remaining);
        const bool ground_or_state_jump =
            (c.action_state == sim::ActionState::Jump) &&
            (p.action_state != sim::ActionState::Jump || c.jumps_remaining < p.jumps_remaining);
        if (air_double_jump) {
            trigger_cue(SoundCue::DoubleJump, 1.0f, pan);
            ++last_triggered_count_;
        } else if (ground_or_state_jump) {
            trigger_cue(SoundCue::Jump, 1.0f, pan);
            ++last_triggered_count_;
        }

        if (c.action_state == sim::ActionState::LedgeHang &&
            p.action_state != sim::ActionState::LedgeHang) {
            trigger_cue(SoundCue::LedgeGrab, 1.0f, pan);
            ++last_triggered_count_;
        }

        if (c.action_state == sim::ActionState::GrabHold &&
            p.action_state != sim::ActionState::GrabHold) {
            trigger_cue(SoundCue::Grab, 1.0f, pan);
            ++last_triggered_count_;
        }

        const bool ground_roll_tech =
            (p.action_state == sim::ActionState::Hitstun) &&
            (c.action_state == sim::ActionState::Roll) &&
            (c.invuln_frames > 0u);
        const bool neutral_floor_tech =
            (p.action_state == sim::ActionState::Hitstun) &&
            (c.action_state == sim::ActionState::Landing) &&
            (((c.tech_window & 0x40u) != 0u) || c.invuln_frames > 0u);
        const bool l_cancelled =
            (c.action_state == sim::ActionState::Landing && p.action_state != sim::ActionState::Landing) &&
            ((c.tech_window & 0x80u) != 0u);
        const bool teched = ground_roll_tech || neutral_floor_tech || l_cancelled;
        if (teched) {
            trigger_cue(SoundCue::Tech, 1.0f, pan);
            ++last_triggered_count_;
        }

        const bool entered_dodge =
            (c.action_state == sim::ActionState::AirDodge && p.action_state != sim::ActionState::AirDodge) ||
            (c.action_state == sim::ActionState::SpotDodge && p.action_state != sim::ActionState::SpotDodge) ||
            (!ground_roll_tech && c.action_state == sim::ActionState::Roll && p.action_state != sim::ActionState::Roll);
        if (entered_dodge) {
            trigger_cue(SoundCue::Dodge, 1.0f, pan);
            ++last_triggered_count_;
        }

        const bool landed =
            (p.grounded == 0u && c.grounded != 0u) &&
            (c.action_state != sim::ActionState::Hitstun) &&
            (c.action_state != sim::ActionState::Respawn) &&
            !teched;
        if (landed) {
            trigger_cue(SoundCue::Land, 1.0f, pan);
            ++last_triggered_count_;
        }

        if (p.special_charge < 100u && c.special_charge >= 100u) {
            trigger_cue(SoundCue::ChargeReady, 1.0f, pan);
            ++last_triggered_count_;
        }
        if ((c.special_flags & sim::kSpecialFlagReflectBurst) != 0u) {
            trigger_cue(SoundCue::Reflect, 1.0f, pan);
            const sim::MoveId ref_mid = static_cast<sim::MoveId>(c.active_move_id);
            if (c.action_state == sim::ActionState::Attack &&
                sim::effective_move_def(c, ref_mid, rules).special_behavior ==
                    sim::SpecialBehavior::PsiMagnet) {
                trigger_cue(SoundCue::PsiEnergy, 1.15f, pan);
            }
            ++last_triggered_count_;
        }
        if ((c.special_flags & sim::kSpecialFlagCopyBurst) != 0u) {
            trigger_cue(SoundCue::CopyAcquire, 1.0f, pan);
            ++last_triggered_count_;
        }
        if ((c.special_flags & sim::kSpecialFlagArmorHit) != 0u) {
            trigger_cue(SoundCue::Hit, 0.85f, pan);
            ++last_triggered_count_;
        }
        // Civic BalloonLift pop SFX (special_aux drops 2->1 while airborne, or 1->0 into helpless Fall)
        bool emitted_balloon_pop = false;
        {
            const bool prev_balloon =
                (p.action_state == sim::ActionState::Attack &&
                 sim::effective_move_def(p, static_cast<sim::MoveId>(p.active_move_id), rules).special_behavior ==
                     sim::SpecialBehavior::BalloonLift);
            const bool popped_one =
                (prev_balloon && c.action_state == sim::ActionState::Attack &&
                 c.active_move_id == p.active_move_id && c.special_aux < p.special_aux);
            const bool popped_last =
                (prev_balloon && p.special_aux == 1u && c.action_state == sim::ActionState::Fall &&
                 c.helpless != 0u);
            if (popped_one || popped_last) {
                trigger_cue(SoundCue::CrateBreak, 1.15f, pan);
                ++last_triggered_count_;
                emitted_balloon_pop = true;
            }
        }
        // Civic HoloTree phase-specific entry SFX on state_frame == 1u (when sim/physics.cpp assigns special_phase).
        if (c.action_state == sim::ActionState::Attack &&
            c.state_frame == 1u &&
            (p.action_state != sim::ActionState::Attack ||
             p.state_frame != 1u ||
             p.active_move_id != c.active_move_id) &&
            sim::effective_move_def(c, static_cast<sim::MoveId>(c.active_move_id), rules).special_behavior ==
                sim::SpecialBehavior::HoloTree) {
            if (c.special_phase == 0u) {
                // Seed plant ItemPickup emits cleanly once on frame-10 kProjMoveIdHoloTreeSeed spawn below.
            } else if (c.special_phase == 1u) {
                trigger_cue(SoundCue::PsiEnergy, 0.72f, pan);   // Water/charge spray hiss
                ++last_triggered_count_;
            } else if (c.special_phase == 2u) {
                trigger_cue(SoundCue::ArcBlaster, 0.88f, pan);  // Laser hatchet swing
                ++last_triggered_count_;
            }
            // special_phase == 3u (dry/airborne whiff): intentionally silent.
        }
        // Civic HoloTree chopped/sprouted transition audio checks happen in projectile loop below.
        // Civic Laser Hatchet chop impact spark cue on frame 7 of DownSpecial phase 2
        if (c.action_state == sim::ActionState::Attack &&
            c.special_phase == 2u &&
            c.state_frame == 7u && p.state_frame != 7u &&
            sim::effective_move_def(c, static_cast<sim::MoveId>(c.active_move_id), rules).special_behavior ==
                sim::SpecialBehavior::HoloTree) {
            trigger_cue(SoundCue::ArcBlaster, 1.05f, pan);
            ++last_triggered_count_;
        }
        // Fluxo frame-timed special SFX (HydroSpiral launch, FlareBlitz ignition, PyroAscent launch)
        if (c.action_state == sim::ActionState::Attack) {
            const sim::SpecialBehavior fl_b =
                sim::effective_move_def(c, static_cast<sim::MoveId>(c.active_move_id), rules).special_behavior;
            if (fl_b == sim::SpecialBehavior::HydroSpiral && c.state_frame == 5u && p.state_frame != 5u) {
                trigger_cue(SoundCue::Jump, 1.18f, pan);
                ++last_triggered_count_;
            } else if (fl_b == sim::SpecialBehavior::FlareBlitz &&
                       p.special_phase == 0u && c.special_phase == 1u &&
                       p.action_state == sim::ActionState::Attack && p.active_move_id == c.active_move_id) {
                trigger_cue(SoundCue::ThrusterIgnite, 1.18f, pan);
                ++last_triggered_count_;
            } else if (fl_b == sim::SpecialBehavior::PyroAscent && c.state_frame == 6u && p.state_frame != 6u) {
                trigger_cue(SoundCue::ThrusterIgnite, 1.10f, pan);
                ++last_triggered_count_;
            }
        }

        if ((c.special_flags & sim::kSpecialFlagSpecialBurst) != 0u && !emitted_balloon_pop) {
            if (c.action_state == sim::ActionState::InhaleCarry) {
                if (c.special_phase == 0u) {
                    trigger_cue(SoundCue::Grab, 1.05f, pan);
                } else if (c.special_phase == 2u) {
                    trigger_cue(SoundCue::Projectile, 1.15f, pan);
                } else if (c.special_phase == 3u) {
                    trigger_cue(SoundCue::Hit, 0.78f, pan);
                }
                ++last_triggered_count_;
            } else if (c.action_state == sim::ActionState::Ultimate &&
                       c.character_id == sim::CharacterId::Fluxo) {
                trigger_cue(SoundCue::PsiEnergy, 1.18f, pan);
                ++last_triggered_count_;
            } else if (c.action_state == sim::ActionState::LedgeHang &&
                       p.action_state == sim::ActionState::Attack &&
                       sim::effective_move_def(p, static_cast<sim::MoveId>(p.active_move_id), rules).special_behavior ==
                           sim::SpecialBehavior::VineTether) {
                trigger_cue(SoundCue::Grab, 1.08f, pan);
                ++last_triggered_count_;
            } else {
                const sim::MoveId sp_mid = static_cast<sim::MoveId>(c.active_move_id);
                const sim::SpecialBehavior sp_b =
                    (c.action_state == sim::ActionState::Attack)
                        ? sim::effective_move_def(c, sp_mid, rules).special_behavior
                        : sim::SpecialBehavior::Standard;
                SoundCue burst_cue = SoundCue::Hit;
                bool emit_burst = true;
                switch (sp_b) {
                    case sim::SpecialBehavior::CounterRiposte:
                        burst_cue = SoundCue::CounterTrigger;
                        break;
                    case sim::SpecialBehavior::CommandGrabRise:
                        burst_cue = SoundCue::GrappleBlast;
                        break;
                    case sim::SpecialBehavior::AimableDashRise:
                    case sim::SpecialBehavior::ArmoredRise:
                        burst_cue = SoundCue::ThrusterIgnite;
                        break;
                    case sim::SpecialBehavior::MonolithDrop:
                    case sim::SpecialBehavior::DrumSlam:
                        burst_cue = SoundCue::MonolithSlam;
                        break;
                    case sim::SpecialBehavior::CitadelAnchor:
                        burst_cue = SoundCue::CitadelShock;
                        break;
                    case sim::SpecialBehavior::SplitDiveKick:
                    case sim::SpecialBehavior::ArcPlungeWave:
                        burst_cue = SoundCue::SeismicSlam;
                        break;
                    case sim::SpecialBehavior::PsiFlash:
                    case sim::SpecialBehavior::PsiBurn:
                    case sim::SpecialBehavior::PsiRocket:
                    case sim::SpecialBehavior::PsiMagnet:
                        burst_cue = SoundCue::PsiEnergy;
                        break;
                    case sim::SpecialBehavior::PocketVault:
                        burst_cue = SoundCue::CopyAcquire;
                        break;
                    case sim::SpecialBehavior::DroneRocket:
                        // ThrusterIgnite emits once on actual kProjMoveIdDroneRocket spawn below.
                        emit_burst = false;
                        break;
                    case sim::SpecialBehavior::BalloonLift:
                        // Actual balloon pops (2->1 and 1->0) emit CrateBreak via emitted_balloon_pop above;
                        // inflation (0->2 at frame 8) emits a buoyant air-whoosh instead of a pop.
                        if (p.special_aux == 0u && c.special_aux == 2u) {
                            trigger_cue(SoundCue::Dodge, 0.90f, pan);
                            ++last_triggered_count_;
                        }
                        emit_burst = false;
                        break;
                    case sim::SpecialBehavior::HoloTree:
                        // Per-stage cues emit cleanly via the projectile transition/spawn loop below
                        // (ItemPickup plant, ChargeReady sprout, CrateBreak chip, MonolithSlam TIMBER!).
                        emit_burst = false;
                        break;
                    case sim::SpecialBehavior::BlasterChargeOrMelee:
                        // Charged shots emit tier-scaled ArcBlaster + callout on projectile spawn;
                        // holstered melee (special_phase == 2u) also skips the mismatched GrappleBlast burst.
                        emit_burst = false;
                        break;
                    case sim::SpecialBehavior::PhaseShift:
                        if (c.special_phase == 1u) {
                            trigger_callout(FighterCalloutCue::FluxoShift);
                            burst_cue = SoundCue::CopyAcquire;
                        } else {
                            emit_burst = false;
                        }
                        break;
                    case sim::SpecialBehavior::HydroStream:
                    case sim::SpecialBehavior::HydroSlide:
                    case sim::SpecialBehavior::HydroSpiral:
                    case sim::SpecialBehavior::SolarBurst:
                    case sim::SpecialBehavior::BioDisc:
                    case sim::SpecialBehavior::PyroFlame:
                    case sim::SpecialBehavior::FlareBlitz:
                    case sim::SpecialBehavior::PyroAscent:
                        emit_burst = false;
                        break;
                    case sim::SpecialBehavior::VineTether:
                        burst_cue = SoundCue::Grab;
                        break;
                    default:
                        burst_cue = SoundCue::GrappleBlast;
                        break;
                }
                if (emit_burst) {
                    trigger_cue(burst_cue, 1.0f, pan);
                    ++last_triggered_count_;
                }
            }
        }

        // Pass 6.3 item fighter presentation pulses
        if ((c.item_flags & sim::kFighterItemFlagPickupPulse) != 0u) {
            trigger_cue(SoundCue::ItemPickup, 1.0f, pan);
            ++last_triggered_count_;
        }
        if ((c.item_flags & sim::kFighterItemFlagThrowPulse) != 0u) {
            trigger_cue(SoundCue::ItemThrow, 1.0f, pan);
            ++last_triggered_count_;
        }
        if ((c.item_flags & sim::kFighterItemFlagMendPulse) != 0u) {
            trigger_cue(SoundCue::ItemPickup, 1.25f, pan);
            ++last_triggered_count_;
        }
        if ((c.item_flags & sim::kFighterItemFlagOverclockPulse) != 0u) {
            trigger_cue(SoundCue::ChargeReady, 1.15f, pan);
            ++last_triggered_count_;
        }
    }

    for (std::size_t p = 0; p < sim::kMaxProjectiles; ++p) {
        const sim::ProjectileState& prev_proj = prev.projectiles[p];
        const sim::ProjectileState& proj = curr.projectiles[p];
        if (proj.active != 0u && prev_proj.active != 0u) {
            const float ppan = compute_stage_pan(to_f(proj.pos.x), stage);
            if (prev_proj.move_id == sim::kProjMoveIdHoloTreeSeed &&
                proj.move_id == sim::kProjMoveIdHoloTree) {
                trigger_cue(SoundCue::ChargeReady, 1.05f, ppan);
                ++last_triggered_count_;
            } else if (prev_proj.move_id == sim::kProjMoveIdHoloTree &&
                       proj.move_id == sim::kProjMoveIdHoloTree &&
                       !sim::proj_tree_is_chipped(prev_proj) && sim::proj_tree_is_chipped(proj)) {
                trigger_cue(SoundCue::CrateBreak, 1.10f, ppan);
                ++last_triggered_count_;
            } else if (prev_proj.move_id != sim::kProjMoveIdHoloTreeFall &&
                       proj.move_id == sim::kProjMoveIdHoloTreeFall) {
                trigger_callout(FighterCalloutCue::CivicTimber);
                trigger_cue(SoundCue::MonolithSlam, 1.25f, ppan);
                ++last_triggered_count_;
            }
        }
        if (proj.active != 0u && prev_proj.active == 0u) {
            const float ppan = compute_stage_pan(to_f(proj.pos.x), stage);
            // Guard ALL sentinel move_ids (>= 0x8000u) BEFORE any rules.move(...) lookup!
            if (sim::proj_is_arc_bolt(proj)) {
                trigger_cue(SoundCue::ArcBlaster, 1.0f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (sim::proj_is_charged_blast(proj)) {
                const bool high_tier = (proj.move_id == sim::kProjMoveIdChargedBlast);
                const sim::CharacterId src_cid = sim::proj_source_char(proj);
                trigger_cue(SoundCue::ArcBlaster, high_tier ? 1.55f : 1.25f, ppan);
                trigger_callout((src_cid == sim::CharacterId::Blitz)
                                    ? FighterCalloutCue::BlitzRush
                                    : FighterCalloutCue::VanguardAegis);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdPsiFlash ||
                proj.move_id == sim::kProjMoveIdPsiFire ||
                proj.move_id == sim::kProjMoveIdPsiFirePillar ||
                proj.move_id == sim::kProjMoveIdPsiThunder) {
                const float psi_i = (proj.move_id == sim::kProjMoveIdPsiFirePillar) ? 1.25f
                                  : ((proj.move_id == sim::kProjMoveIdPsiThunder) ? 1.15f : 1.00f);
                trigger_cue(SoundCue::PsiEnergy, psi_i, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdSlingshot) {
                trigger_cue(SoundCue::Projectile, 1.20f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdBowlingCore) {
                const float tier_b = 0.90f + 0.08f * static_cast<float>(sim::proj_bowling_charge_tier(proj));
                trigger_cue(SoundCue::SeismicSlam, tier_b, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdDroneRocket) {
                trigger_cue(SoundCue::ThrusterIgnite, 1.05f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdHoloTreeSeed) {
                trigger_cue(SoundCue::ItemPickup, 0.85f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdHoloTree) {
                trigger_cue(SoundCue::ChargeReady, 1.05f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdHoloTreeFall) {
                trigger_callout(FighterCalloutCue::CivicTimber);
                trigger_cue(SoundCue::MonolithSlam, 1.25f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdPocketShot) {
                trigger_cue(SoundCue::ArcBlaster, 1.20f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdHydroStream) {
                const bool charged = sim::proj_hydro_is_charged(proj);
                trigger_callout(FighterCalloutCue::FluxoHydro);
                trigger_cue(SoundCue::ArcBlaster, charged ? 1.25f : 0.95f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdBioDisc) {
                trigger_cue(SoundCue::Projectile, 1.18f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdSolarBurst) {
                trigger_cue(SoundCue::PsiEnergy, 1.05f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdPyroFlame) {
                trigger_cue(SoundCue::ThrusterIgnite, 0.85f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id == sim::kProjMoveIdUltimate) {
                trigger_cue(SoundCue::SingularityBurst, 0.95f, ppan);
                ++last_triggered_count_;
                continue;
            }
            if (proj.move_id >= 0x8000u) {
                trigger_cue(SoundCue::Projectile, 1.0f, ppan);
                ++last_triggered_count_;
                continue;
            }
            // CitadelAnchor already emits a dedicated CitadelShock cue on its burst tick;
            // suppress stacked SeismicSlam cues from its twin shockwaves on the same tick.
            if (sim::proj_is_seismic(proj) &&
                rules.move(sim::proj_source_char(proj), static_cast<sim::MoveId>(proj.move_id))
                        .special_behavior == sim::SpecialBehavior::CitadelAnchor) {
                continue;
            }
            if (sim::proj_is_seismic(proj)) {
                trigger_cue(SoundCue::SeismicSlam, 1.0f, ppan);
            } else {
                trigger_cue(SoundCue::Projectile, 1.0f, ppan);
            }
            ++last_triggered_count_;
        }
    }

    // Pass 6.3 world item destruction & explosion cues
    for (std::size_t s = 0u; s < sim::kMaxItems; ++s) {
        const sim::ItemState& ci = curr.items[s];
        const sim::ItemState& pi = prev.items[s];
        if (ci.kind == sim::ItemKind::None ||
            ci.phase != sim::ItemPhase::Exploding ||
            pi.phase == sim::ItemPhase::Exploding) {
            continue;
        }
        const float ipan = compute_stage_pan(to_f(ci.pos.x), stage);
        if (ci.kind == sim::ItemKind::DataCrate) {
            trigger_cue(SoundCue::CrateBreak, 1.0f, ipan);
            ++last_triggered_count_;
            if ((ci.flags & sim::kItemFlagVolatileCrate) != 0u) {
                trigger_cue(SoundCue::ItemExplosion, 0.90f, ipan);
                ++last_triggered_count_;
            }
        } else if (ci.kind == sim::ItemKind::SingularityCore) {
            trigger_cue(SoundCue::SingularityBurst, 1.15f, ipan);
            ++last_triggered_count_;
        } else if (ci.kind == sim::ItemKind::VoidBomb || ci.kind == sim::ItemKind::PulseMine) {
            const float boom_i = (ci.kind == sim::ItemKind::VoidBomb) ? 1.25f : 1.0f;
            trigger_cue(SoundCue::ItemExplosion, boom_i, ipan);
            ++last_triggered_count_;
        }
    }
}

void FeelAudio::mix_stereo_locked(float* out_interleaved, std::size_t frame_count) noexcept {
    constexpr float kMasterSlew = 1.0f / (0.010f * static_cast<float>(kSampleRate));
    constexpr float kUnmuteSlew = 1.0f / (0.008f * static_cast<float>(kSampleRate));
    constexpr float kKoDuckDecay = 1.0f / (0.450f * static_cast<float>(kSampleRate));

    if (settings_.master_muted) {
        smooth_master_gain_ = 0.0f;
        if (voice_.is_active()) {
            voice_.clear();
        }
        if (callout_voice_.is_active()) {
            callout_voice_.clear();
        }
        for (std::size_t s = 0u; s < frame_count * 2u; ++s) {
            out_interleaved[s] = 0.0f;
        }
        for (SfxVoice& v : voices_) {
            if (!v.active) {
                continue;
            }
            v.elapsed_samples += static_cast<uint32_t>(frame_count);
            if (v.elapsed_samples >= v.duration_samples) {
                v.active = false;
            }
        }
        ko_duck_ = std::max(0.0f, ko_duck_ - static_cast<float>(frame_count) * kKoDuckDecay);
        return;
    }

    const float target_master = settings_.master_volume;
    const float target_sfx = settings_.sfx_volume;
    const float target_music = (settings_.music_enabled && music_playing_) ? settings_.music_volume : 0.0f;
    const float target_announcer = settings_.announcer_enabled ? settings_.announcer_volume : 0.0f;
    const float target_callout = settings_.voice_callouts_enabled ? settings_.announcer_volume : 0.0f;

    for (std::size_t s = 0u; s < frame_count; ++s) {
        const float master_step = (smooth_master_gain_ < target_master) ? kUnmuteSlew : kMasterSlew;
        smooth_master_gain_ += (target_master - smooth_master_gain_) * std::min(1.0f, master_step * 4.0f);
        smooth_sfx_gain_ += (target_sfx - smooth_sfx_gain_) * std::min(1.0f, kMasterSlew * 4.0f);
        smooth_music_gain_ += (target_music - smooth_music_gain_) * std::min(1.0f, kMasterSlew * 4.0f);
        smooth_announcer_gain_ += (target_announcer - smooth_announcer_gain_) * std::min(1.0f, kMasterSlew * 4.0f);
        smooth_callout_gain_ += (target_callout - smooth_callout_gain_) * std::min(1.0f, kMasterSlew * 4.0f);
        if (ko_duck_ > 0.0f) {
            ko_duck_ = std::max(0.0f, ko_duck_ - kKoDuckDecay);
        }

        float sfx_l = 0.0f;
        float sfx_r = 0.0f;

        for (SfxVoice& v : voices_) {
            if (!v.active) {
                continue;
            }
            const float t = static_cast<float>(v.elapsed_samples) /
                            static_cast<float>(std::max<uint32_t>(1u, v.duration_samples));
            const float attack = (v.attack_samples > 0u && v.elapsed_samples < v.attack_samples)
                                     ? (static_cast<float>(v.elapsed_samples) / static_cast<float>(v.attack_samples))
                                     : 1.0f;
            const float env = attack * std::pow(std::max(0.0f, 1.0f - t), v.decay_power);

            const float freq_a = v.start_freq + (v.end_freq - v.start_freq) * t;
            const float dt_a = std::clamp(freq_a * kInvSampleRate, 0.0001f, 0.45f);
            v.phase_a += dt_a;
            if (v.phase_a >= 1.0f) {
                v.phase_a -= std::floor(v.phase_a);
            }

            const float dt_b = std::clamp((freq_a * v.osc_b_ratio) * kInvSampleRate, 0.0001f, 0.45f);
            v.phase_b += dt_b;
            if (v.phase_b >= 1.0f) {
                v.phase_b -= std::floor(v.phase_b);
            }

            const float sig_a = eval_sfx_wave(static_cast<uint8_t>(v.wave_a), v.phase_a, dt_a);
            const float sig_b = eval_sfx_wave(static_cast<uint8_t>(v.wave_b), v.phase_b, dt_b);
            const float noise = (v.noise_mix > 0.0f) ? next_noise(noise_state_) : 0.0f;

            const float raw_osc = sig_a * (1.0f - v.osc_b_mix) + sig_b * v.osc_b_mix;
            const float raw_mix = raw_osc * (1.0f - v.noise_mix) + noise * v.noise_mix;
            const float cutoff = v.filter_start_hz + (v.filter_end_hz - v.filter_start_hz) * t;
            const float filtered = step_tpt_svf(
                raw_mix, cutoff, v.filter_q, static_cast<uint8_t>(v.filter_mode), v.svf_ic1, v.svf_ic2);

            float sub_sig = 0.0f;
            if (v.sub_mix > 0.0f && v.sub_start_freq > 1.0f) {
                const float sub_f = v.sub_start_freq + (v.sub_end_freq - v.sub_start_freq) * std::min(1.0f, t * 1.4f);
                v.sub_phase += std::clamp(sub_f * kInvSampleRate, 0.0001f, 0.25f);
                if (v.sub_phase >= 1.0f) {
                    v.sub_phase -= std::floor(v.sub_phase);
                }
                sub_sig = std::sin(v.sub_phase * kTwoPi) * v.sub_mix;
            }

            const float body = (filtered + sub_sig) * env * v.gain;
            const float width_side = (sig_b - sig_a) * v.stereo_spread * env * v.gain * 0.22f;
            sfx_l += body * v.pan_l + width_side;
            sfx_r += body * v.pan_r - width_side;

            ++v.elapsed_samples;
            if (v.elapsed_samples >= v.duration_samples) {
                v.active = false;
            }
        }

        float voice_l = 0.0f;
        float voice_r = 0.0f;
        if (voice_.is_active() || voice_.music_duck() > 0.0001f) {
            voice_.render_frame(voice_l, voice_r);
        }

        float callout_l = 0.0f;
        float callout_r = 0.0f;
        if (settings_.voice_callouts_enabled &&
            (callout_voice_.is_active() || callout_voice_.music_duck() > 0.0001f)) {
            callout_voice_.render_frame(callout_l, callout_r);
        }

        float music_l = 0.0f;
        float music_r = 0.0f;
        if (music_playing_ && settings_.music_enabled && smooth_music_gain_ > 0.0001f) {
            music_.render_frame(music_l, music_r);
        }
        const float voice_duck = std::max(voice_.music_duck(), callout_voice_.music_duck());
        const float music_duck = 1.0f - std::max(voice_duck, ko_duck_);

        const float mix_l =
            (sfx_l * smooth_sfx_gain_ +
             voice_l * smooth_announcer_gain_ +
             callout_l * smooth_callout_gain_ +
             music_l * smooth_music_gain_ * music_duck) *
            smooth_master_gain_;
        const float mix_r =
            (sfx_r * smooth_sfx_gain_ +
             voice_r * smooth_announcer_gain_ +
             callout_r * smooth_callout_gain_ +
             music_r * smooth_music_gain_ * music_duck) *
            smooth_master_gain_;
        const float out_l = std::isfinite(mix_l) ? std::clamp(std::tanh(mix_l) * 0.95f, -1.0f, 1.0f) : 0.0f;
        const float out_r = std::isfinite(mix_r) ? std::clamp(std::tanh(mix_r) * 0.95f, -1.0f, 1.0f) : 0.0f;
        out_interleaved[s * 2u] = out_l;
        out_interleaved[s * 2u + 1u] = out_r;
    }
}

void FeelAudio::mix_stereo_frames(float* out_interleaved, std::size_t frame_count) noexcept {
    if (out_interleaved == nullptr || frame_count == 0u) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    mix_stereo_locked(out_interleaved, frame_count);
}

void FeelAudio::mix_samples(float* out_mono, std::size_t frame_count) noexcept {
    if (out_mono == nullptr || frame_count == 0u) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    constexpr std::size_t kChunk = 256u;
    std::array<float, kChunk * 2u> lr{};
    std::size_t offset = 0u;
    while (offset < frame_count) {
        const std::size_t n = std::min(kChunk, frame_count - offset);
        mix_stereo_locked(lr.data(), n);
        for (std::size_t i = 0u; i < n; ++i) {
            out_mono[offset + i] = 0.5f * (lr[i * 2u] + lr[i * 2u + 1u]);
        }
        offset += n;
    }
}

void MatchAudioDirector::reset() noexcept {
    initialized_ = false;
    peak_alive_count_ = 0u;
    fight_announced_ = false;
    saw_countdown_ = false;
    final_two_announced_ = false;
    last_stock_announced_ = false;
    game_announced_ = false;
    prev_active_.fill(0u);
    prev_stocks_.fill(0u);
    prev_respawn_.fill(0u);
    prev_ko_delay_.fill(0u);
    fired_this_update_ = false;
}

void MatchAudioDirector::reset_match_latches(const sim::GameState& state, SessionMode mode) noexcept {
    initialized_ = true;
    last_mode_ = mode;
    last_stage_id_ = state.stage.stage_id;
    last_frame_ = state.frame;
    peak_alive_count_ = 0u;
    fight_announced_ = false;
    saw_countdown_ = (state.stage.countdown_frames > 0u);
    final_two_announced_ = false;
    last_stock_announced_ = false;
    game_announced_ = false;
    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& f = state.fighters[i];
        const bool alive = (f.active != 0u && f.action_state != sim::ActionState::Inactive);
        if (alive) {
            ++peak_alive_count_;
        }
        prev_active_[i] = alive ? 1u : 0u;
        prev_stocks_[i] = f.stocks;
        prev_respawn_[i] = (f.action_state == sim::ActionState::Respawn) ? 1u : 0u;
        prev_ko_delay_[i] = (f.action_state == sim::ActionState::KoDelay) ? 1u : 0u;
    }
}

void MatchAudioDirector::update(
    const sim::GameState& state,
    const AudioDirectorContext& ctx,
    FeelAudio& audio) noexcept {
    fired_this_update_ = false;

    const bool new_match =
        !initialized_ ||
        (ctx.mode != last_mode_) ||
        (state.stage.stage_id != last_stage_id_) ||
        (state.frame == 0u && last_frame_ > 0u) ||
        (state.frame < last_frame_);
    if (new_match) {
        reset_match_latches(state, ctx.mode);
    }

    // Gather live survivor / stock / damage stats + detect confirmed KOs
    uint8_t alive_count = 0u;
    uint8_t min_stocks = 255u;
    uint8_t max_stocks = 0u;
    float max_damage = 0.0f;
    float max_last_stock_damage = 0.0f;
    bool ko_detected = false;

    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& f = state.fighters[i];
        const bool alive = (f.active != 0u && f.action_state != sim::ActionState::Inactive);
        const bool in_respawn = (f.action_state == sim::ActionState::Respawn);
        const bool in_ko_delay = (f.action_state == sim::ActionState::KoDelay);

        if (!new_match) {
            const bool entered_ko_delay = (in_ko_delay && prev_ko_delay_[i] == 0u);
            const bool entered_respawn_direct =
                (in_respawn && prev_respawn_[i] == 0u && prev_ko_delay_[i] == 0u);
            const bool stock_lost_outside_ko =
                (prev_active_[i] != 0u && f.stocks < prev_stocks_[i] && prev_ko_delay_[i] == 0u);
            if ((prev_active_[i] != 0u && !alive && prev_ko_delay_[i] == 0u) ||
                stock_lost_outside_ko ||
                entered_ko_delay ||
                entered_respawn_direct) {
                ko_detected = true;
            }
        }

        if (alive) {
            ++alive_count;
            min_stocks = std::min(min_stocks, f.stocks);
            max_stocks = std::max(max_stocks, f.stocks);
            const float dmg = to_f(f.damage);
            max_damage = std::max(max_damage, dmg);
            if (f.stocks == 1u) {
                max_last_stock_damage = std::max(max_last_stock_damage, dmg);
            }
        }

        prev_active_[i] = alive ? 1u : 0u;
        prev_stocks_[i] = f.stocks;
        prev_respawn_[i] = in_respawn ? 1u : 0u;
        prev_ko_delay_[i] = in_ko_delay ? 1u : 0u;
    }

    peak_alive_count_ = std::max(peak_alive_count_, alive_count);
    last_frame_ = state.frame;
    last_mode_ = ctx.mode;
    last_stage_id_ = state.stage.stage_id;

    // 1. Track & Adaptive Intensity selection (with Studio Music Editor override)
    const bool studio_override =
        ctx.studio_music_override &&
        (ctx.mode != SessionMode::OnlineMatch) &&
        !ctx.modal_open;

    const auto stage_id = static_cast<sim::StageId>(state.stage.stage_id);
    const MusicTrackId stage_track = music_track_for_stage(stage_id);
    const uint8_t stage_variant =
        (state.stage.stage_id >= static_cast<uint8_t>(sim::StageId::Custom1))
            ? static_cast<uint8_t>((state.stage.stage_id - static_cast<uint8_t>(sim::StageId::Custom1)) & 3u)
            : 0u;

    const MusicTrackId chosen_track = studio_override ? ctx.studio_track : stage_track;
    const uint8_t chosen_variant = studio_override ? 0u : stage_variant;

    MusicIntensity computed_intensity = MusicIntensity::Normal;
    if (ctx.paused || ctx.in_preview || ctx.modal_open || ctx.mode == SessionMode::TrainingLab) {
        computed_intensity = MusicIntensity::Mellow;
    } else if (ctx.match_over) {
        computed_intensity = MusicIntensity::Victory;
    } else if (ctx.starting_stocks > 0u) {
        const bool final_two_climax = (peak_alive_count_ >= 3u && alive_count == 2u && max_stocks <= 2u);
        const bool last_stock_showdown =
            (alive_count == 2u && max_stocks == 1u &&
             (ctx.starting_stocks >= 2u || max_damage >= 70.0f));
        const bool near_death_last_stock =
            (alive_count >= 2u && min_stocks == 1u && max_last_stock_damage >= 100.0f);

        if (final_two_climax || last_stock_showdown || near_death_last_stock) {
            computed_intensity = MusicIntensity::Climax;
        } else if (max_damage >= 90.0f ||
                   (ctx.starting_stocks >= 2u && min_stocks == 1u) ||
                   (peak_alive_count_ >= 3u && alive_count == 2u)) {
            computed_intensity = MusicIntensity::Tension;
        } else {
            computed_intensity = MusicIntensity::Normal;
        }
    } else {
        if (max_damage >= 145.0f) {
            computed_intensity = MusicIntensity::Climax;
        } else if (max_damage >= 90.0f) {
            computed_intensity = MusicIntensity::Tension;
        } else {
            computed_intensity = MusicIntensity::Normal;
        }
    }

    const MusicIntensity chosen_intensity =
        (studio_override && ctx.studio_override_intensity) ? ctx.studio_intensity : computed_intensity;

    audio.set_music_playing(true);
    audio.set_music_track(chosen_track, chosen_variant);
    audio.set_music_intensity(chosen_intensity);
    last_track_ = chosen_track;
    last_intensity_ = chosen_intensity;

    // 2. Rollback-proof Robot Announcer Triggers (LocalVersus & OnlineMatch only)
    const bool allow_announcer =
        (ctx.mode == SessionMode::LocalVersus || ctx.mode == SessionMode::OnlineMatch) &&
        !ctx.in_preview &&
        !ctx.modal_open;
    if (!allow_announcer) {
        return;
    }

    auto emit = [&](AnnouncerCue cue) noexcept {
        audio.trigger_announcer(cue);
        last_announcer_ = cue;
        fired_this_update_ = true;
    };

    if (ctx.match_over) {
        if (!game_announced_) {
            game_announced_ = true;
            emit(AnnouncerCue::Game);
        }
        return;
    }

    // Wait for pre-match countdown to finish; on_state_step owns the 1->0 Fight transition.
    if (state.stage.countdown_frames > 0u) {
        saw_countdown_ = true;
        return;
    }
    if (saw_countdown_) {
        saw_countdown_ = false;
        fight_announced_ = true;
    }

    if (!fight_announced_ && state.frame >= 1u && state.frame <= 30u) {
        fight_announced_ = true;
        emit(AnnouncerCue::Fight);
        return;
    }

    const bool trigger_last_stock =
        (ctx.starting_stocks >= 2u) &&
        (alive_count == 2u) &&
        (max_stocks == 1u) &&
        !last_stock_announced_;
    const bool trigger_final_two =
        (ctx.starting_stocks > 0u) &&
        (peak_alive_count_ >= 3u) &&
        (alive_count == 2u) &&
        !final_two_announced_;

    if (trigger_last_stock) {
        last_stock_announced_ = true;
        if (trigger_final_two) {
            final_two_announced_ = true;
        }
        emit(AnnouncerCue::LastStock);
        return;
    }
    if (trigger_final_two) {
        final_two_announced_ = true;
        emit(AnnouncerCue::FinalTwo);
        return;
    }

    if (ko_detected && (ctx.starting_stocks == 0u || alive_count >= 2u)) {
        emit(AnnouncerCue::KO);
    }
}

}  // namespace edgecase::app
