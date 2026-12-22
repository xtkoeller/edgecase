#include "app/music_synth.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace edgecase::app {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kInvSr = 1.0f / static_cast<float>(MusicSynth::kSampleRate);

constexpr std::array<int, 7> kNaturalMinorSemis = {0, 2, 3, 5, 7, 8, 10};
constexpr std::array<int, 7> kDorianSemis = {0, 2, 3, 5, 7, 9, 10};

[[nodiscard]] int scale_degree_to_midi_internal(uint8_t root_midi, MusicScale scale, int degree) noexcept {
    const auto& table = (scale == MusicScale::Dorian) ? kDorianSemis : kNaturalMinorSemis;
    int oct = degree / 7;
    int deg = degree % 7;
    if (deg < 0) {
        deg += 7;
        --oct;
    }
    return static_cast<int>(root_midi) + oct * 12 + table[static_cast<std::size_t>(deg)];
}

[[nodiscard]] float midi_to_hz(float midi) noexcept {
    return 440.0f * std::pow(2.0f, (midi - 69.0f) / 12.0f);
}

[[nodiscard]] float next_noise(uint32_t& s) noexcept {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    if (s == 0u) {
        s = 0x51A7F00Du;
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

[[nodiscard]] float blep_saw(float phase01, float dt) noexcept {
    return (2.0f * phase01 - 1.0f) - poly_blep(phase01, dt);
}

[[nodiscard]] float blep_pulse(float phase01, float dt, float duty) noexcept {
    float v = (phase01 < duty) ? 1.0f : -1.0f;
    v += poly_blep(phase01, dt);
    float p2 = phase01 + (1.0f - duty);
    if (p2 >= 1.0f) {
        p2 -= 1.0f;
    }
    v -= poly_blep(p2, dt);
    return v;
}

[[nodiscard]] float step_svf(
    float input,
    float cutoff_hz,
    float q,
    uint8_t mode,  // 0=LP, 1=BP, 2=HP
    float& ic1,
    float& ic2) noexcept {
    const float fc = std::clamp(cutoff_hz, 35.0f, 17500.0f);
    const float g = std::tan(kPi * fc * kInvSr);
    const float k = 1.0f / std::clamp(q, 0.55f, 5.0f);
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
        return v1;
    }
    if (mode == 2u) {
        return input - k * v1 - v2;
    }
    return v2;
}

void set_name(char (&dst)[32], const char* src) noexcept {
    std::snprintf(dst, sizeof(dst), "%s", src);
}

[[nodiscard]] float clean_float(float v, float lo, float hi, float fallback) noexcept {
    if (!std::isfinite(v)) {
        return fallback;
    }
    return std::clamp(v, lo, hi);
}

}  // namespace

MusicTrackId music_track_for_stage(sim::StageId stage) noexcept {
    switch (stage) {
        case sim::StageId::Arena:
        case sim::StageId::CalderaForge:
            return MusicTrackId::ForgePulse;
        case sim::StageId::Dreamscape:
        case sim::StageId::NeonOverpass:
            return MusicTrackId::NeonDrift;
        case sim::StageId::FinalGrid:
        case sim::StageId::StarshipCruiser:
            return MusicTrackId::HexgridOverdrive;
        case sim::StageId::Spire:
        case sim::StageId::CascadeGorge:
            return MusicTrackId::CitadelSurge;
        case sim::StageId::Custom1:
        case sim::StageId::Custom2:
        case sim::StageId::Custom3:
        case sim::StageId::Custom4:
        default:
            return MusicTrackId::CircuitBit;
    }
}

const char* music_track_name(MusicTrackId track) noexcept {
    switch (track) {
        case MusicTrackId::ForgePulse:
            return "Forge Pulse";
        case MusicTrackId::NeonDrift:
            return "Neon Drift";
        case MusicTrackId::HexgridOverdrive:
            return "Hexgrid Overdrive";
        case MusicTrackId::CitadelSurge:
            return "Citadel Surge";
        case MusicTrackId::CircuitBit:
        default:
            return "Circuit Bit";
    }
}

const char* music_track_slug(MusicTrackId track) noexcept {
    switch (track) {
        case MusicTrackId::ForgePulse:
            return "forge_pulse";
        case MusicTrackId::NeonDrift:
            return "neon_drift";
        case MusicTrackId::HexgridOverdrive:
            return "hexgrid_overdrive";
        case MusicTrackId::CitadelSurge:
            return "citadel_surge";
        case MusicTrackId::CircuitBit:
        default:
            return "circuit_bit";
    }
}

const char* music_intensity_name(MusicIntensity intensity) noexcept {
    switch (intensity) {
        case MusicIntensity::Mellow:
            return "MELLOW";
        case MusicIntensity::Normal:
            return "NORMAL";
        case MusicIntensity::Tension:
            return "TENSION";
        case MusicIntensity::Climax:
            return "CLIMAX";
        case MusicIntensity::Victory:
        default:
            return "VICTORY";
    }
}

int music_scale_degree_to_midi(uint8_t root_midi, MusicScale scale, int degree) noexcept {
    return scale_degree_to_midi_internal(root_midi, scale, degree);
}

std::string music_note_label(int midi) {
    static constexpr const char* kNoteNames[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B",
    };
    const int clamped = std::clamp(midi, 0, 127);
    const int semi = clamped % 12;
    const int oct = (clamped / 12) - 1;
    char buf[8]{};
    std::snprintf(buf, sizeof(buf), "%s%d", kNoteNames[semi], oct);
    return std::string(buf);
}

const char* music_chord_roman_label(MusicScale scale, uint8_t degree) noexcept {
    static constexpr const char* kMinorNumerals[7] = {"i", "ii*", "III", "iv", "v", "VI", "VII"};
    static constexpr const char* kDorianNumerals[7] = {"i", "ii", "III", "IV", "v", "vi*", "VII"};
    const std::size_t d = static_cast<std::size_t>(degree % 7u);
    return (scale == MusicScale::Dorian) ? kDorianNumerals[d] : kMinorNumerals[d];
}

uint8_t cycle_drum_step(uint8_t cur) noexcept {
    return static_cast<uint8_t>((cur + 1u) % 3u);
}

int8_t step_melodic_degree(int8_t cur, int delta) noexcept {
    return static_cast<int8_t>(std::clamp<int>(static_cast<int>(cur) + delta, kMusicRest, 14));
}

bool is_layer_active_in_intensity(MusicLayer layer, MusicIntensity intensity) noexcept {
    switch (intensity) {
        case MusicIntensity::Mellow:
            return layer == MusicLayer::Kick || layer == MusicLayer::Bass || layer == MusicLayer::Plucks;
        case MusicIntensity::Normal:
            return layer == MusicLayer::Kick || layer == MusicLayer::Snare ||
                   layer == MusicLayer::Bass || layer == MusicLayer::Plucks;
        case MusicIntensity::Tension:
            return layer != MusicLayer::Lead;
        case MusicIntensity::Climax:
            return true;
        case MusicIntensity::Victory:
        default:
            return layer == MusicLayer::Bass || layer == MusicLayer::Plucks;
    }
}

void sanitize_music_track_def(MusicTrackDef& def) noexcept {
    def.name[sizeof(def.name) - 1u] = '\0';
    std::size_t write = 0u;
    for (std::size_t i = 0u; i + 1u < sizeof(def.name) && def.name[i] != '\0'; ++i) {
        const unsigned char ch = static_cast<unsigned char>(def.name[i]);
        if (ch >= 0x20u && ch <= 0x7Eu) {
            def.name[write++] = static_cast<char>(ch);
        }
    }
    def.name[write] = '\0';
    if (def.name[0] == '\0') {
        set_name(def.name, "Custom Track");
    }
    def.bpm = clean_float(def.bpm, 85.0f, 155.0f, 122.0f);
    def.root_midi = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(def.root_midi), 48, 59));
    if (static_cast<uint8_t>(def.scale) > static_cast<uint8_t>(MusicScale::Dorian)) {
        def.scale = MusicScale::NaturalMinor;
    }
    for (uint8_t& cr : def.chord_roots) {
        cr = static_cast<uint8_t>(cr % 7u);
    }
    for (std::size_t s = 0u; s < kMusicSteps; ++s) {
        def.kick_steps[s] = std::min<uint8_t>(def.kick_steps[s], 2u);
        def.snare_steps[s] = std::min<uint8_t>(def.snare_steps[s], 2u);
        def.hat_steps[s] = std::min<uint8_t>(def.hat_steps[s], 2u);
        def.bass_steps[s] = std::clamp<int8_t>(def.bass_steps[s], kMusicRest, 14);
        def.pluck_steps[s] = std::clamp<int8_t>(def.pluck_steps[s], kMusicRest, 14);
        def.arp_steps[s] = std::clamp<int8_t>(def.arp_steps[s], kMusicRest, 14);
        def.lead_steps[s] = std::clamp<int8_t>(def.lead_steps[s], kMusicRest, 14);
    }
    const MusicTrackDef def_gains{};
    for (std::size_t l = 0u; l < kMusicLayerCount; ++l) {
        def.layer_muted[l] = (def.layer_muted[l] != 0u) ? 1u : 0u;
        def.layer_gain[l] = clean_float(def.layer_gain[l], 0.0f, 1.0f, def_gains.layer_gain[l]);
    }
    def.bass_warmth_hz = clean_float(def.bass_warmth_hz, 280.0f, 2200.0f, 800.0f);
    def.bass_grit_q = clean_float(def.bass_grit_q, 0.70f, 2.60f, 1.50f);
    def.pluck_echo_mix = clean_float(def.pluck_echo_mix, 0.0f, 0.65f, 0.35f);
}

MusicBank MusicBank::defaults() noexcept {
    MusicBank bank{};
    constexpr int8_t R = kMusicRest;

    // 0. Forge Pulse (Arena) — 122 BPM, D minor (i - VI - III - VII)
    {
        MusicTrackDef& t = bank.tracks[static_cast<std::size_t>(MusicTrackId::ForgePulse)];
        set_name(t.name, "Forge Pulse");
        t.bpm = 122.0f;
        t.root_midi = 50u;  // D3
        t.scale = MusicScale::NaturalMinor;
        t.chord_roots = {0u, 5u, 2u, 6u};
        t.kick_steps  = {2, 0, 0, 0,  1, 0, 0, 0,  2, 0, 0, 0,  1, 0, 0, 0};
        t.snare_steps = {0, 0, 0, 0,  2, 0, 0, 0,  0, 0, 0, 0,  2, 0, 0, 0};
        t.hat_steps   = {0, 0, 1, 0,  0, 0, 2, 0,  0, 0, 1, 0,  0, 0, 2, 1};
        t.bass_steps  = {0, R, 0, R,  7, R, 0, R,  0, R, 7, R,  0, R, 4, R};
        t.pluck_steps = {0, R, R, R,  R, R, 2, R,  R, R, R, R,  0, R, R, R};
        t.arp_steps   = {R, R, 7, R,  R, R, 9, R,  R, R, 11, R, R, R, 9, R};
        t.lead_steps  = {7, R, R, R,  9, R, 11, R, R, R, 9, R,  7, R, R, R};
        t.bass_warmth_hz = 780.0f;
        t.bass_grit_q = 1.45f;
        t.pluck_echo_mix = 0.36f;
    }

    // 1. Neon Drift (Dreamscape) — 114 BPM, F# Dorian (i - IV - VII - v) — neon synthwave chill
    {
        MusicTrackDef& t = bank.tracks[static_cast<std::size_t>(MusicTrackId::NeonDrift)];
        set_name(t.name, "Neon Drift");
        t.bpm = 114.0f;
        t.root_midi = 54u;  // F#3
        t.scale = MusicScale::Dorian;
        t.chord_roots = {0u, 3u, 6u, 4u};
        t.kick_steps  = {2, 0, 0, 0,  1, 0, 0, 0,  2, 0, 0, 0,  1, 0, 0, 0};
        t.snare_steps = {0, 0, 0, 0,  1, 0, 0, 0,  0, 0, 0, 0,  2, 0, 0, 0};
        t.hat_steps   = {0, 0, 1, 0,  0, 0, 1, 0,  0, 0, 1, 0,  0, 0, 2, 0};
        t.bass_steps  = {0, R, 0, R,  0, R, 7, R,  0, R, 0, R,  4, R, 7, R};
        t.pluck_steps = {0, R, R, R,  R, R, R, R,  R, R, 4, R,  R, R, R, R};
        t.arp_steps   = {7, R, R, 9,  R, R, 11, R, R, R, R, R,  14, R, R, R};
        t.lead_steps  = {9, R, R, R,  R, R, 11, R, 9, R, R, R,  7, R, R, R};
        t.bass_warmth_hz = 660.0f;
        t.bass_grit_q = 1.22f;
        t.pluck_echo_mix = 0.44f;
    }

    // 2. Hexgrid Overdrive (FinalGrid) — 126 BPM, C minor (i - i - VI - VII) — hypnotic driving electro pulse
    {
        MusicTrackDef& t = bank.tracks[static_cast<std::size_t>(MusicTrackId::HexgridOverdrive)];
        set_name(t.name, "Hexgrid Overdrive");
        t.bpm = 126.0f;
        t.root_midi = 48u;  // C3
        t.scale = MusicScale::NaturalMinor;
        t.chord_roots = {0u, 0u, 5u, 6u};
        t.kick_steps  = {2, 0, 0, 0,  2, 0, 0, 0,  2, 0, 0, 0,  2, 0, 0, 0};
        t.snare_steps = {0, 0, 0, 0,  2, 0, 0, 0,  0, 0, 0, 0,  2, 0, 0, 0};
        t.hat_steps   = {0, 0, 2, 0,  0, 0, 2, 1,  0, 0, 2, 0,  0, 0, 2, 0};
        t.bass_steps  = {0, R, 0, 7,  R, R, 0, R,  0, R, 4, R,  6, R, 0, R};
        t.pluck_steps = {0, R, R, 2,  R, R, 0, R,  R, R, R, R,  4, R, R, R};
        t.arp_steps   = {R, R, 7, R,  R, R, 11, R, R, R, 9, R,  R, R, 14, R};
        t.lead_steps  = {7, R, R, 10, R, R, 9, R,  R, R, 7, R,  11, R, R, R};
        t.bass_warmth_hz = 960.0f;
        t.bass_grit_q = 1.92f;
        t.pluck_echo_mix = 0.34f;
    }

    // 3. Citadel Surge (Spire) — 120 BPM, A minor (i - VI - iv - v)
    {
        MusicTrackDef& t = bank.tracks[static_cast<std::size_t>(MusicTrackId::CitadelSurge)];
        set_name(t.name, "Citadel Surge");
        t.bpm = 120.0f;
        t.root_midi = 57u;  // A3 (sub drops 2 octaves -> A1 55 Hz)
        t.scale = MusicScale::NaturalMinor;
        t.chord_roots = {0u, 5u, 3u, 4u};
        t.kick_steps  = {2, 0, 0, 0,  1, 0, 0, 0,  2, 0, 1, 0,  1, 0, 0, 0};
        t.snare_steps = {0, 0, 0, 0,  2, 0, 0, 0,  0, 0, 0, 0,  2, 0, 0, 0};
        t.hat_steps   = {0, 0, 1, 0,  0, 0, 1, 0,  0, 0, 2, 0,  0, 0, 1, 0};
        t.bass_steps  = {0, R, 7, R,  0, R, 7, R,  0, R, 4, R,  7, R, 6, R};
        t.pluck_steps = {0, R, R, R,  R, R, R, R,  4, R, R, R,  2, R, R, R};
        t.arp_steps   = {7, R, R, R,  11, R, R, R, 14, R, R, R, 11, R, R, R};
        t.lead_steps  = {11, R, R, R, 10, R, R, R, 9, R, R, R,  7, R, R, R};
        t.bass_warmth_hz = 840.0f;
        t.bass_grit_q = 1.55f;
        t.pluck_echo_mix = 0.38f;
    }

    // 4. Circuit Bit (Custom1..4) — 118 BPM, E minor (i - III - VII - iv)
    {
        MusicTrackDef& t = bank.tracks[static_cast<std::size_t>(MusicTrackId::CircuitBit)];
        set_name(t.name, "Circuit Bit");
        t.bpm = 118.0f;
        t.root_midi = 52u;  // E3
        t.scale = MusicScale::NaturalMinor;
        t.chord_roots = {0u, 2u, 6u, 3u};
        t.kick_steps  = {2, 0, 0, 0,  1, 0, 0, 0,  2, 0, 0, 0,  1, 0, 0, 0};
        t.snare_steps = {0, 0, 0, 0,  2, 0, 0, 0,  0, 0, 0, 0,  2, 0, 0, 0};
        t.hat_steps   = {0, 0, 1, 0,  0, 0, 2, 0,  0, 0, 1, 0,  0, 0, 2, 0};
        t.bass_steps  = {0, R, 0, R,  4, R, 7, R,  0, R, 0, R,  6, R, 4, R};
        t.pluck_steps = {0, R, R, R,  R, R, 2, R,  R, R, R, R,  R, R, R, R};
        t.arp_steps   = {R, R, 7, R,  9, R, R, R,  R, R, 11, R, 14, R, R, R};
        t.lead_steps  = {7, R, R, R,  11, R, R, R, 9, R, R, R,  14, R, R, R};
        t.bass_warmth_hz = 880.0f;
        t.bass_grit_q = 1.40f;
        t.pluck_echo_mix = 0.30f;
    }

    for (MusicTrackDef& tr : bank.tracks) {
        sanitize_music_track_def(tr);
    }
    return bank;
}

MusicSynth::MusicSynth()
    : bank_(MusicBank::defaults()),
      delay_(std::make_unique<DelayLines>()) {}

void MusicSynth::reset_delay_buffers() noexcept {
    if (delay_ != nullptr) {
        delay_->l.fill(0.0f);
        delay_->r.fill(0.0f);
    }
    delay_write_ = 0u;
    delay_lp_l_ = 0.0f;
    delay_lp_r_ = 0.0f;
}

void MusicSynth::set_bank(const MusicBank& bank) noexcept {
    bank_ = bank;
    for (MusicTrackDef& tr : bank_.tracks) {
        sanitize_music_track_def(tr);
    }
}

void MusicSynth::set_track_def(MusicTrackId id, const MusicTrackDef& def) noexcept {
    const std::size_t idx = static_cast<std::size_t>(id);
    if (idx >= kMusicTrackCount) {
        return;
    }
    bank_.tracks[idx] = def;
    sanitize_music_track_def(bank_.tracks[idx]);
}

void MusicSynth::apply_track_switch_now() noexcept {
    active_track_ = pending_track_;
    active_variant_ = pending_variant_;
    switching_track_ = false;
    macro_bar_ = 0u;
    step_index_ = 0u;
    sample_accum_ = 0.0;
    step_zero_triggered_ = false;
    const bool keep_pending_drop = (intensity_ == MusicIntensity::Climax && riser_steps_left_ > 0u);
    if (!keep_pending_drop) {
        riser_steps_left_ = 0u;
        drop_impact_pending_ = false;
    }
    riser_env_ = 0.0f;
    kick_env_ = 0.0f;
    snare_env_ = 0.0f;
    hat_env_ = 0.0f;
    bass_env_ = 0.0f;
    sub_env_ = 0.0f;
    pluck_env_ = 0.0f;
    arp_env_ = 0.0f;
    lead_env_ = 0.0f;
    reset_delay_buffers();
}

void MusicSynth::set_track(MusicTrackId id, uint8_t variant) noexcept {
    const std::size_t idx = static_cast<std::size_t>(id);
    const MusicTrackId clean_id = (idx < kMusicTrackCount) ? id : MusicTrackId::ForgePulse;
    const uint8_t clean_var = static_cast<uint8_t>(variant & 3u);
    if (clean_id == active_track_ && clean_var == active_variant_ && !switching_track_) {
        return;
    }
    pending_track_ = clean_id;
    pending_variant_ = clean_var;
    if (crossfade_gain_ <= 0.02f || (!step_zero_triggered_ && macro_bar_ == 0u && step_index_ == 0u)) {
        apply_track_switch_now();
    } else {
        switching_track_ = true;
    }
}

void MusicSynth::set_intensity(MusicIntensity intensity) noexcept {
    if (intensity == intensity_) {
        return;
    }
    const MusicIntensity prev = intensity_;
    intensity_ = intensity;
    if (intensity == MusicIntensity::Climax &&
        (prev == MusicIntensity::Mellow || prev == MusicIntensity::Normal || prev == MusicIntensity::Tension)) {
        riser_total_steps_ = 8u;
        riser_steps_left_ = 8u;
        drop_impact_pending_ = true;
    } else if (intensity != MusicIntensity::Climax) {
        riser_steps_left_ = 0u;
        drop_impact_pending_ = false;
        riser_env_ = 0.0f;
    }
}

void MusicSynth::trigger_beat_drop() noexcept {
    intensity_ = MusicIntensity::Climax;
    riser_total_steps_ = 8u;
    riser_steps_left_ = 8u;
    drop_impact_pending_ = true;
}

void MusicSynth::restart_bar() noexcept {
    macro_bar_ = 0u;
    step_index_ = 0u;
    sample_accum_ = 0.0;
    step_zero_triggered_ = false;
    crossfade_gain_ = std::min(crossfade_gain_, 0.25f);
}

MusicPlaybackSnapshot MusicSynth::snapshot() const noexcept {
    const MusicTrackDef& tr = bank_.tracks[static_cast<std::size_t>(active_track_)];
    MusicPlaybackSnapshot snap{};
    snap.track = active_track_;
    snap.intensity = intensity_;
    snap.bar_index = static_cast<uint8_t>(macro_bar_ & 3u);
    snap.step_index = step_index_;
    snap.in_riser = (riser_steps_left_ > 0u) || drop_impact_pending_;
    snap.drop_impact_active = (drop_sub_env_ > 0.05f);
    snap.effective_bpm = tr.bpm * tempo_mult_;
    return snap;
}

void MusicSynth::trigger_step(uint8_t bar16, uint8_t step16) noexcept {
    const MusicTrackDef& tr = bank_.tracks[static_cast<std::size_t>(active_track_)];
    const uint8_t chord_bar = static_cast<uint8_t>(bar16 & 3u);
    const uint8_t section = static_cast<uint8_t>((bar16 >> 2) & 3u);  // 0=A, 1=A', 2=B, 3=B'+Fill
    const bool is_turnaround_fill = ((bar16 == 7u || bar16 == 15u) && step16 >= 12u);
    const bool in_riser = (riser_steps_left_ > 0u);

    auto layer_on = [&](MusicLayer l) noexcept -> bool {
        const std::size_t li = static_cast<std::size_t>(l);
        return tr.layer_muted[li] == 0u && tr.layer_gain[li] > 0.001f;
    };

    const int chord_root_deg = static_cast<int>(tr.chord_roots[chord_bar]);
    const int sub_oct_drop = (tr.root_midi >= 55u) ? 24 : 12;
    const int bass_oct_drop = (tr.root_midi >= 55u) ? 12 : 0;

    // Handle 8-step riser countdown -> beat drop downbeat aligned with kick & lead!
    if (in_riser) {
        const float prog =
            1.0f - (static_cast<float>(riser_steps_left_) / static_cast<float>(std::max<uint8_t>(1u, riser_total_steps_)));
        riser_env_ = 0.25f + 0.75f * prog;
        // Clean rising snare pickup during riser
        if (layer_on(MusicLayer::Snare) && ((riser_steps_left_ <= 4u) || ((step16 & 1u) == 0u))) {
            snare_env_ = 0.45f + 0.45f * prog;
            snare_accent_ = 0.75f + 0.35f * prog;
            snare_phase_ = 0.0f;
        }
        --riser_steps_left_;
    } else if (drop_impact_pending_) {
        drop_impact_pending_ = false;
        drop_sub_env_ = 1.0f;
        drop_sub_phase_ = 0.0f;
        riser_env_ = 0.0f;
    } else {
        riser_env_ *= 0.5f;
    }

    // 1. Kick Drum
    const bool kick_mode_ok =
        (intensity_ != MusicIntensity::Victory) && !in_riser && !is_turnaround_fill;
    if (kick_mode_ok && layer_on(MusicLayer::Kick) && tr.kick_steps[step16] > 0u) {
        const float mode_scale = (intensity_ == MusicIntensity::Mellow) ? 0.45f : 1.0f;
        const float accent = (tr.kick_steps[step16] >= 2u) ? 1.0f : 0.84f;
        kick_env_ = accent * mode_scale;
        kick_pitch_env_ = 1.0f;
        kick_phase_ = 0.0f;
        sidechain_env_ = std::max(sidechain_env_, (intensity_ == MusicIntensity::Mellow) ? 0.35f : 0.85f);
    }

    // 2. Snare / Clap
    const bool snare_mode_ok =
        (intensity_ == MusicIntensity::Normal ||
         intensity_ == MusicIntensity::Tension ||
         intensity_ == MusicIntensity::Climax);
    if (snare_mode_ok && !in_riser && layer_on(MusicLayer::Snare)) {
        uint8_t sh = tr.snare_steps[step16];
        if (is_turnaround_fill && (step16 == 12u || step16 == 14u || step16 == 15u)) {
            sh = (step16 == 15u) ? 2u : 1u;
        }
        if (sh > 0u) {
            snare_env_ = (sh >= 2u) ? 1.0f : 0.76f;
            snare_accent_ = (sh >= 2u) ? 1.0f : 0.80f;
            snare_phase_ = 0.0f;
        }
    }

    // 3. Silky Stereo Hi-Hats
    const bool hats_mode_ok =
        (intensity_ == MusicIntensity::Tension || intensity_ == MusicIntensity::Climax) ||
        (intensity_ == MusicIntensity::Normal && section >= 2u);
    if (hats_mode_ok && !in_riser && layer_on(MusicLayer::Hats)) {
        uint8_t hh = tr.hat_steps[step16];
        // Subtle double-time sparkle in Climax without harsh clutter
        if (intensity_ == MusicIntensity::Climax && hh == 0u && (step16 & 1u) == 1u && (step16 % 4u == 3u)) {
            hh = 1u;
        }
        if (hh > 0u) {
            const float mode_scale = (intensity_ == MusicIntensity::Normal) ? 0.55f : 1.0f;
            hat_env_ = ((hh >= 2u) ? 0.90f : 0.58f) * mode_scale;
            hat_decay_ = (hh >= 2u) ? 0.9982f : 0.9948f;
            hat_pan_ = ((step16 & 2u) == 0u) ? -0.52f : 0.52f;
        }
    }

    // 4 & 5. Fat Sub-Bass + Hypnotic Analog Mid-Bass
    if (layer_on(MusicLayer::Bass)) {
        int8_t bdeg = tr.bass_steps[step16];
        // Gentle Section A'/B' variation on step 14 (octave lift) without breaking groove
        if (bdeg == kMusicRest && section >= 1u && step16 == 14u && (active_variant_ & 1u) == 1u) {
            bdeg = 7;
        }
        if (intensity_ == MusicIntensity::Victory) {
            // Victory: warm sustained root sub pulse on beat 1 only
            if (step16 == 0u) {
                const int sub_midi = scale_degree_to_midi_internal(tr.root_midi, tr.scale, chord_root_deg) - sub_oct_drop;
                sub_freq_ = midi_to_hz(static_cast<float>(sub_midi));
                sub_env_ = 0.65f;
            }
        } else if (bdeg >= 0) {
            const int total_deg = chord_root_deg + static_cast<int>(bdeg);
            const int sub_midi = scale_degree_to_midi_internal(tr.root_midi, tr.scale, chord_root_deg) - sub_oct_drop;
            const int mid_midi = scale_degree_to_midi_internal(tr.root_midi, tr.scale, total_deg) - bass_oct_drop;
            sub_freq_ = midi_to_hz(static_cast<float>(sub_midi));
            bass_freq_ = midi_to_hz(static_cast<float>(mid_midi));
            sub_env_ = in_riser ? 0.35f : 0.92f;
            bass_env_ = in_riser ? 0.45f : 1.0f;
            bass_filt_env_ = 1.0f;
        }
    }

    // 6. Spacious Wide-Stereo Chord Plucks (3-note diatonic triad + inversion offset)
    if (layer_on(MusicLayer::Plucks)) {
        const int8_t pdeg = tr.pluck_steps[step16];
        const bool trigger_pluck =
            (intensity_ == MusicIntensity::Victory) ? (step16 == 0u) : (pdeg >= 0);
        if (trigger_pluck) {
            const int inv_shift = (pdeg > 0) ? static_cast<int>(pdeg) : 0;
            const int base_deg = chord_root_deg + inv_shift;
            const int m0 = scale_degree_to_midi_internal(tr.root_midi, tr.scale, base_deg);
            const int m1 = scale_degree_to_midi_internal(tr.root_midi, tr.scale, base_deg + 2);
            const int m2 = scale_degree_to_midi_internal(tr.root_midi, tr.scale, base_deg + 4);
            pluck_freq_[0] = midi_to_hz(static_cast<float>(m0));
            pluck_freq_[1] = midi_to_hz(static_cast<float>(m1));
            pluck_freq_[2] = midi_to_hz(static_cast<float>(m2));
            pluck_env_ = (intensity_ == MusicIntensity::Victory) ? 0.85f : 0.95f;
            pluck_filt_env_ = (intensity_ == MusicIntensity::Mellow) ? 0.55f : 1.0f;
        }
    }

    // 7. Sparse Chord-Tone Stereo Arp (Tension & Climax)
    const bool arp_mode_ok =
        (intensity_ == MusicIntensity::Tension || intensity_ == MusicIntensity::Climax);
    if (arp_mode_ok && layer_on(MusicLayer::Arp)) {
        const int8_t adeg = tr.arp_steps[step16];
        if (adeg >= 0) {
            const int midi = scale_degree_to_midi_internal(
                tr.root_midi, tr.scale, static_cast<int>(adeg) + (section == 2u ? 2 : 0));
            arp_freq_ = midi_to_hz(static_cast<float>(midi));
            arp_env_ = 0.95f;
        }
    }

    // 8. Climax Call-and-Response Lead (plays bars 0-1 & 4-5, breathes bars 2-3 & 6-7!)
    const bool lead_phrase_window = ((bar16 & 3u) < 2u);
    if (intensity_ == MusicIntensity::Climax && !in_riser && lead_phrase_window && layer_on(MusicLayer::Lead)) {
        const int8_t ldeg = tr.lead_steps[step16];
        if (ldeg >= 0) {
            const int midi = scale_degree_to_midi_internal(tr.root_midi, tr.scale, static_cast<int>(ldeg) + 7);
            lead_target_freq_ = midi_to_hz(static_cast<float>(midi));
            if (lead_env_ < 0.05f) {
                lead_freq_ = lead_target_freq_;
            }
            lead_env_ = 1.0f;
        }
    }
}

void MusicSynth::render_frame(float& out_l, float& out_r) noexcept {
    // 1. Track crossfade handling (~80 ms fade out, instant reset at zero, ~80 ms fade in)
    constexpr float kFadeStep = 1.0f / (0.080f * static_cast<float>(kSampleRate));
    if (switching_track_) {
        crossfade_gain_ = std::max(0.0f, crossfade_gain_ - kFadeStep);
        if (crossfade_gain_ <= 0.0001f) {
            apply_track_switch_now();
        }
    } else if (crossfade_gain_ < 1.0f) {
        crossfade_gain_ = std::min(1.0f, crossfade_gain_ + kFadeStep);
    }

    const MusicTrackDef& tr = bank_.tracks[static_cast<std::size_t>(active_track_)];

    // 2. Smooth adaptive tempo & master filter targets
    float target_tempo = 1.0f;
    float target_lp = 9500.0f;
    switch (intensity_) {
        case MusicIntensity::Mellow:
            target_tempo = 1.00f;
            target_lp = 950.0f;
            break;
        case MusicIntensity::Normal:
            target_tempo = 1.00f;
            target_lp = 9500.0f;
            break;
        case MusicIntensity::Tension:
            target_tempo = 1.025f;
            target_lp = 10500.0f;
            break;
        case MusicIntensity::Climax:
            target_tempo = (riser_steps_left_ > 0u || drop_impact_pending_) ? 1.025f : 1.06f;
            target_lp = 11500.0f;
            break;
        case MusicIntensity::Victory:
            target_tempo = 0.96f;
            target_lp = 2200.0f;
            break;
    }
    constexpr float kTempoSlew = 1.0f / (0.65f * static_cast<float>(kSampleRate));
    constexpr float kLpSlew = 1.0f / (0.18f * static_cast<float>(kSampleRate));
    tempo_mult_ += (target_tempo - tempo_mult_) * (kTempoSlew * 4.0f);
    master_lp_hz_ += (target_lp - master_lp_hz_) * (kLpSlew * 4.0f);

    // 3. Advance 16th-note step clock
    const float eff_bpm = std::clamp(tr.bpm * tempo_mult_, 80.0f, 175.0f);
    const double samples_per_step = (static_cast<double>(kSampleRate) * 60.0) / (static_cast<double>(eff_bpm) * 4.0);
    if (!step_zero_triggered_) {
        step_zero_triggered_ = true;
        trigger_step(macro_bar_, step_index_);
    }
    sample_accum_ += 1.0;
    if (sample_accum_ >= samples_per_step) {
        sample_accum_ -= samples_per_step;
        step_index_ = static_cast<uint8_t>((step_index_ + 1u) & 15u);
        if (step_index_ == 0u) {
            macro_bar_ = static_cast<uint8_t>((macro_bar_ + 1u) & 15u);
        }
        trigger_step(macro_bar_, step_index_);
    }

    auto l_gain = [&](MusicLayer l) noexcept -> float {
        const std::size_t li = static_cast<std::size_t>(l);
        return (tr.layer_muted[li] != 0u) ? 0.0f : tr.layer_gain[li];
    };

    // Sidechain ducking scalar (pumps bass & plucks cleanly on every kick!)
    sidechain_env_ *= 0.99942f;  // ~175 ms smooth pump
    const float sc_bass = 1.0f - 0.30f * sidechain_env_;
    const float sc_mid = 1.0f - 0.44f * sidechain_env_;

    float sum_l = 0.0f;
    float sum_r = 0.0f;

    // Ch 1: Warm Analog Kick (Dead-Center Mono)
    if (kick_env_ > 0.0005f) {
        const float kfreq = 44.0f + 92.0f * kick_pitch_env_ * kick_pitch_env_;
        kick_phase_ += kfreq * kInvSr;
        if (kick_phase_ >= 1.0f) {
            kick_phase_ -= 1.0f;
        }
        const float click = (kick_pitch_env_ > 0.85f) ? (kick_pitch_env_ - 0.85f) * 2.0f : 0.0f;
        const float ksig = std::tanh((std::sin(kick_phase_ * kTwoPi) + click) * 1.35f) * kick_env_ * l_gain(MusicLayer::Kick) * 0.46f;
        sum_l += ksig;
        sum_r += ksig;
        kick_pitch_env_ *= 0.9985f;
        kick_env_ *= 0.99930f;
    }

    // Ch 2: Snare / Soft Stereo Clap
    if (snare_env_ > 0.0005f) {
        snare_phase_ += 185.0f * kInvSr;
        if (snare_phase_ >= 1.0f) {
            snare_phase_ -= 1.0f;
        }
        const float body = std::sin(snare_phase_ * kTwoPi) * snare_env_ * snare_env_ * 0.35f;
        const float n = next_noise(rng_state_);
        const float snap = step_svf(n, 2100.0f, 1.3f, 1u, snare_svf_.ic1, snare_svf_.ic2) * snare_env_ * 0.65f;
        const float sg = l_gain(MusicLayer::Snare) * snare_accent_ * 0.34f;
        sum_l += (body + snap * 1.10f) * sg;
        sum_r += (body + snap * 0.90f) * sg;
        snare_env_ *= 0.99915f;
    }

    // Ch 3: Silky Stereo Hi-Hats
    if (hat_env_ > 0.0005f) {
        const float n = next_noise(rng_state_);
        const float hp = step_svf(n, 7800.0f, 0.9f, 2u, hat_svf_.ic1, hat_svf_.ic2);
        const float hg = hat_env_ * l_gain(MusicLayer::Hats) * 0.14f;
        const float pl = 0.5f * (1.0f - hat_pan_);
        const float pr = 0.5f * (1.0f + hat_pan_);
        sum_l += hp * hg * (0.35f + 0.65f * pl);
        sum_r += hp * hg * (0.35f + 0.65f * pr);
        hat_env_ *= hat_decay_;
    }

    // Ch 4: Fat Centered Sub-Bass (< 120 Hz)
    const float bg = l_gain(MusicLayer::Bass);
    if (sub_env_ > 0.0005f && bg > 0.001f) {
        sub_phase_ += std::clamp(sub_freq_ * kInvSr, 0.0002f, 0.15f);
        if (sub_phase_ >= 1.0f) {
            sub_phase_ -= 1.0f;
        }
        const float sine = std::sin(sub_phase_ * kTwoPi);
        const float tri = 1.0f - 4.0f * std::fabs(sub_phase_ - 0.5f);
        const float sub = (sine * 0.86f + tri * 0.14f) * sub_env_ * sc_bass * bg * 0.30f;
        sum_l += sub;
        sum_r += sub;
        sub_env_ *= (intensity_ == MusicIntensity::Victory) ? 0.99993f : 0.99968f;
    }

    // Ch 5: Hypnotic Analog Mid-Bass (Subtle Stereo Detune + Warm Resonant SVF)
    if (bass_env_ > 0.0005f && bg > 0.001f && intensity_ != MusicIntensity::Victory) {
        const float dt_a = std::clamp(bass_freq_ * kInvSr, 0.0002f, 0.30f);
        const float dt_b = std::clamp((bass_freq_ * 1.0038f) * kInvSr, 0.0002f, 0.30f);
        bass_phase_a_ += dt_a;
        if (bass_phase_a_ >= 1.0f) {
            bass_phase_a_ -= 1.0f;
        }
        bass_phase_b_ += dt_b;
        if (bass_phase_b_ >= 1.0f) {
            bass_phase_b_ -= 1.0f;
        }
        bass_lfo_phase_ += 0.18f * kInvSr;
        if (bass_lfo_phase_ >= 1.0f) {
            bass_lfo_phase_ -= 1.0f;
        }
        const float lfo = 0.88f + 0.12f * std::sin(bass_lfo_phase_ * kTwoPi);

        const float raw_l = std::tanh((blep_saw(bass_phase_a_, dt_a) * 0.65f + blep_pulse(bass_phase_b_, dt_b, 0.38f) * 0.35f) * 1.25f);
        const float raw_r = std::tanh((blep_saw(bass_phase_b_, dt_b) * 0.65f + blep_pulse(bass_phase_a_, dt_a, 0.38f) * 0.35f) * 1.25f);

        float mode_cut_scale = 1.0f;
        float mode_q_add = 0.0f;
        if (intensity_ == MusicIntensity::Mellow) {
            mode_cut_scale = 0.65f;
        } else if (intensity_ == MusicIntensity::Tension) {
            mode_cut_scale = 1.28f;
            mode_q_add = 0.32f;
        } else if (intensity_ == MusicIntensity::Climax) {
            mode_cut_scale = 1.55f;
            mode_q_add = 0.45f;
        }
        const float cut = std::clamp(
            (tr.bass_warmth_hz * mode_cut_scale * lfo) + bass_filt_env_ * 720.0f, 220.0f, 3400.0f);
        const float q = std::clamp(tr.bass_grit_q + mode_q_add, 0.70f, 2.95f);

        const float fl = step_svf(raw_l, cut, q, 0u, bass_svf_l_.ic1, bass_svf_l_.ic2);
        const float fr = step_svf(raw_r, cut, q, 0u, bass_svf_r_.ic1, bass_svf_r_.ic2);
        const float mg = bass_env_ * sc_mid * bg * 0.25f;
        sum_l += (fl * 0.80f + fr * 0.20f) * mg;
        sum_r += (fr * 0.80f + fl * 0.20f) * mg;
        bass_env_ *= 0.99958f;
        bass_filt_env_ *= 0.99895f;
    }

    // Ch 6: Wide Stereo Chord Plucks + Tempo-Synced Dotted-8th Ping-Pong Delay
    const float pg = l_gain(MusicLayer::Plucks);
    float pluck_dry_l = 0.0f;
    float pluck_dry_r = 0.0f;
    if (pluck_env_ > 0.0005f && pg > 0.001f) {
        float c_l = 0.0f;
        float c_r = 0.0f;
        constexpr float pan_weights_l[3] = {0.82f, 0.50f, 0.28f};
        constexpr float pan_weights_r[3] = {0.28f, 0.50f, 0.82f};
        for (std::size_t v = 0u; v < 3u; ++v) {
            const float dt = std::clamp(pluck_freq_[v] * kInvSr, 0.0002f, 0.40f);
            pluck_phase_[v] += dt;
            if (pluck_phase_[v] >= 1.0f) {
                pluck_phase_[v] -= 1.0f;
            }
            const float osc = blep_saw(pluck_phase_[v], dt) * 0.55f +
                              std::sin(pluck_phase_[v] * kTwoPi) * 0.45f;
            c_l += osc * pan_weights_l[v];
            c_r += osc * pan_weights_r[v];
        }
        const float pcut = 420.0f + pluck_filt_env_ * 2600.0f;
        const float pl = step_svf(c_l * 0.45f, pcut, 1.15f, 0u, pluck_svf_l_.ic1, pluck_svf_l_.ic2);
        const float pr = step_svf(c_r * 0.45f, pcut, 1.15f, 0u, pluck_svf_r_.ic1, pluck_svf_r_.ic2);
        const float p_scale = pluck_env_ * sc_mid * pg * 0.24f;
        pluck_dry_l = pl * p_scale;
        pluck_dry_r = pr * p_scale;
        pluck_env_ *= (intensity_ == MusicIntensity::Victory) ? 0.99990f : 0.99962f;
        pluck_filt_env_ *= 0.99905f;
    }

    // Dotted-8th (3x 16th-step) Stereo Ping-Pong Delay (pre-allocated ring buffer, zero callback alloc)
    const std::size_t d_samples = std::clamp<std::size_t>(
        static_cast<std::size_t>(samples_per_step * 3.0), 1024u, kDelayBufSize - 1u);
    const std::size_t read_idx = (delay_write_ + kDelayBufSize - d_samples) % kDelayBufSize;
    const float tap_l = (delay_ != nullptr) ? delay_->l[read_idx] : 0.0f;
    const float tap_r = (delay_ != nullptr) ? delay_->r[read_idx] : 0.0f;
    // Warm one-pole LP damping inside delay feedback so echoes stay lush & recessed
    delay_lp_l_ += (tap_l - delay_lp_l_) * 0.22f;
    delay_lp_r_ += (tap_r - delay_lp_r_) * 0.22f;
    const float fb = 0.34f;
    // Ping-pong cross-feed: dry L feeds L delay, L tap feeds R delay, R tap feeds L delay
    if (delay_ != nullptr) {
        delay_->l[delay_write_] = std::clamp(pluck_dry_l + delay_lp_r_ * fb, -1.2f, 1.2f);
        delay_->r[delay_write_] = std::clamp(pluck_dry_r * 0.4f + delay_lp_l_ * fb, -1.2f, 1.2f);
    }
    delay_write_ = (delay_write_ + 1u) % kDelayBufSize;

    const float echo_wet = (pg > 0.001f) ? tr.pluck_echo_mix : 0.0f;
    sum_l += pluck_dry_l + delay_lp_l_ * echo_wet;
    sum_r += pluck_dry_r + delay_lp_r_ * echo_wet;

    // Ch 7: Sparse Chord-Tone Stereo Arp (Gentle Auto-Pan)
    const float ag = l_gain(MusicLayer::Arp);
    if (arp_env_ > 0.0005f && ag > 0.001f) {
        const float dt = std::clamp(arp_freq_ * kInvSr, 0.0002f, 0.42f);
        arp_phase_ += dt;
        if (arp_phase_ >= 1.0f) {
            arp_phase_ -= 1.0f;
        }
        arp_pan_phase_ += 0.35f * kInvSr;
        if (arp_pan_phase_ >= 1.0f) {
            arp_pan_phase_ -= 1.0f;
        }
        const float raw = blep_pulse(arp_phase_, dt, 0.30f) * 0.65f +
                          (1.0f - 4.0f * std::fabs(arp_phase_ - 0.5f)) * 0.35f;
        const float filt = step_svf(raw, 2600.0f, 1.1f, 0u, arp_svf_.ic1, arp_svf_.ic2);
        const float pan = 0.68f * std::sin(arp_pan_phase_ * kTwoPi);
        const float ang = (pan + 1.0f) * (kPi * 0.25f);
        const float a_sig = filt * arp_env_ * ag * 0.16f;
        sum_l += a_sig * std::cos(ang);
        sum_r += a_sig * std::sin(ang);
        arp_env_ *= 0.99935f;
    }

    // Ch 8: Climax Call-and-Response Lead (Warm Unison + Smooth Portamento + Gentle Vibrato)
    const float lg = l_gain(MusicLayer::Lead);
    if (lead_env_ > 0.0005f && lg > 0.001f) {
        constexpr float kPorta = 1.0f / (0.028f * static_cast<float>(kSampleRate));
        lead_freq_ += (lead_target_freq_ - lead_freq_) * std::min(1.0f, kPorta * 4.0f);
        lead_vib_phase_ += 5.2f * kInvSr;
        if (lead_vib_phase_ >= 1.0f) {
            lead_vib_phase_ -= 1.0f;
        }
        const float vib = 1.0f + 0.0055f * std::sin(lead_vib_phase_ * kTwoPi);
        const float dt_a = std::clamp(lead_freq_ * vib * 0.9965f * kInvSr, 0.0002f, 0.42f);
        const float dt_b = std::clamp(lead_freq_ * vib * 1.0035f * kInvSr, 0.0002f, 0.42f);
        lead_phase_a_ += dt_a;
        if (lead_phase_a_ >= 1.0f) {
            lead_phase_a_ -= 1.0f;
        }
        lead_phase_b_ += dt_b;
        if (lead_phase_b_ >= 1.0f) {
            lead_phase_b_ -= 1.0f;
        }
        const float osc_l = blep_saw(lead_phase_a_, dt_a) * 0.65f + std::sin(lead_phase_a_ * kTwoPi) * 0.35f;
        const float osc_r = blep_saw(lead_phase_b_, dt_b) * 0.65f + std::sin(lead_phase_b_ * kTwoPi) * 0.35f;
        const float fl = step_svf(osc_l, 3200.0f, 1.15f, 0u, lead_svf_l_.ic1, lead_svf_l_.ic2);
        const float fr = step_svf(osc_r, 3200.0f, 1.15f, 0u, lead_svf_r_.ic1, lead_svf_r_.ic2);
        const float lead_scale = lead_env_ * sc_mid * lg * 0.22f;
        sum_l += (fl * 0.80f + fr * 0.20f) * lead_scale;
        sum_r += (fr * 0.80f + fl * 0.20f) * lead_scale;
        lead_env_ *= 0.99982f;
    }

    // Riser Sweep & Beat Drop Sub-Impact
    if (riser_env_ > 0.002f) {
        const float n = next_noise(rng_state_);
        const float rcut = 350.0f + riser_env_ * 3250.0f;
        const float rsig = step_svf(n, rcut, 2.2f, 1u, riser_svf_.ic1, riser_svf_.ic2) * riser_env_ * 0.22f;
        sum_l += rsig * 1.10f;
        sum_r += rsig * 0.90f;
    }
    if (drop_sub_env_ > 0.001f) {
        const float dfreq = 36.0f + 95.0f * drop_sub_env_ * drop_sub_env_;
        drop_sub_phase_ += dfreq * kInvSr;
        if (drop_sub_phase_ >= 1.0f) {
            drop_sub_phase_ -= 1.0f;
        }
        const float dsig = std::sin(drop_sub_phase_ * kTwoPi) * drop_sub_env_ * 0.36f;
        sum_l += dsig;
        sum_r += dsig;
        drop_sub_env_ *= 0.99984f;
    }

    // Master Music Sub-Bus Warm LP Filter + Crossfade + Soft Limiter
    const float filt_l = step_svf(sum_l, master_lp_hz_, 0.72f, 0u, master_svf_l_.ic1, master_svf_l_.ic2);
    const float filt_r = step_svf(sum_r, master_lp_hz_, 0.72f, 0u, master_svf_r_.ic1, master_svf_r_.ic2);
    const float fin_l = filt_l * crossfade_gain_;
    const float fin_r = filt_r * crossfade_gain_;
    out_l = std::isfinite(fin_l) ? std::clamp(std::tanh(fin_l) * 0.94f, -1.0f, 1.0f) : 0.0f;
    out_r = std::isfinite(fin_r) ? std::clamp(std::tanh(fin_r) * 0.94f, -1.0f, 1.0f) : 0.0f;
}

}  // namespace edgecase::app
