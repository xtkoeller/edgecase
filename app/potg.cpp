#include "app/potg.hpp"

#include "sim/moves.hpp"
#include "sim/stage.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace edgecase::app {

namespace {

constexpr uint8_t kKoFlagUltimate = 0x01u;
constexpr uint8_t kKoFlagReversal = 0x02u;
constexpr uint8_t kKoFlagClutch = 0x04u;
constexpr uint8_t kKoFlagOffstage = 0x08u;
constexpr uint8_t kKoFlagFinalStock = 0x10u;

constexpr uint8_t kEvUltimateActive = 0x01u;
constexpr uint8_t kEvReversal = 0x02u;

constexpr uint16_t kRecentMarkerWindowFrames = 120u;

static_assert(
    sizeof(std::array<sim::GameState, kPotgClipFrames>) * 2u +
        kPotgClipFrames * sim::kMaxPlayers * 6u <
    900u * 1024u);

[[nodiscard]] const sim::GameState& empty_game_state() noexcept {
    static const sim::GameState kEmpty{};
    return kEmpty;
}

[[nodiscard]] bool is_pos_offstage(const sim::Vec2& pos, const sim::StageDef& st) noexcept {
    return pos.x < st.floor_x_min || pos.x > st.floor_x_max || pos.y < st.floor_y;
}

[[nodiscard]] uint16_t sat_add_u16(uint16_t a, uint16_t b) noexcept {
    const uint32_t sum = static_cast<uint32_t>(a) + static_cast<uint32_t>(b);
    return (sum > 65535u) ? static_cast<uint16_t>(65535u) : static_cast<uint16_t>(sum);
}

[[nodiscard]] uint8_t sat_inc_u8(uint8_t v) noexcept {
    return (v < 255u) ? static_cast<uint8_t>(v + 1u) : static_cast<uint8_t>(255u);
}

[[nodiscard]] const char* select_headline_text(const PotgHighlightMeta& m) noexcept {
    if (m.ko_count >= 4u) {
        return "MULTI-KO RAMPAGE!";
    }
    if (m.ko_count == 3u) {
        return "TRIPLE KO!";
    }
    if (m.ko_count == 2u) {
        return (m.used_ultimate != 0u) ? "DOUBLE KO  //  OVERDRIVE" : "DOUBLE KO!";
    }
    if (m.final_stock_ko != 0u && m.used_ultimate != 0u) {
        return "OVERDRIVE MATCH CLINCHER";
    }
    if (m.final_stock_ko != 0u) {
        return "FINAL STOCK CLINCHER";
    }
    if (m.had_reversal != 0u && m.ko_count > 0u) {
        return "REVERSAL COUNTER KO";
    }
    if (m.offstage_ko != 0u && m.ko_count > 0u) {
        return "CLUTCH EDGEGUARD";
    }
    if (m.used_ultimate != 0u && m.ko_count > 0u) {
        return "OVERDRIVE FINISHER";
    }
    if (m.clutch_ko != 0u && m.ko_count > 0u) {
        return "CLUTCH COMEBACK KO";
    }
    if (m.ko_count > 0u) {
        return "KNOCKOUT HIGHLIGHT";
    }
    return "POWER COMBO";
}

[[nodiscard]] float smoothstep(float e0, float e1, float x) noexcept {
    const float span = e1 - e0;
    if (span <= 1e-6f) {
        return (x >= e1) ? 1.0f : 0.0f;
    }
    const float t = std::clamp((x - e0) / span, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

[[nodiscard]] float compute_potg_time_scale(float cursor, float peak) noexcept {
    if (cursor < peak - 34.0f) {
        return 1.0f;
    }
    if (cursor < peak - 20.0f) {
        const float u = smoothstep(peak - 34.0f, peak - 20.0f, cursor);
        return 1.0f + (kPotgMinSlowMoScale - 1.0f) * u;
    }
    if (cursor <= peak + 24.0f) {
        return kPotgMinSlowMoScale;
    }
    if (cursor < peak + 40.0f) {
        const float u = smoothstep(peak + 24.0f, peak + 40.0f, cursor);
        return kPotgMinSlowMoScale + (1.0f - kPotgMinSlowMoScale) * u;
    }
    return 1.0f;
}

}  // namespace

PotgRecorder::PotgRecorder()
    : ring_(std::make_unique<std::array<sim::GameState, kPotgClipFrames>>()),
      ring_events_(std::make_unique<std::array<TickEvents, kPotgClipFrames>>()),
      best_frames_(std::make_unique<std::array<sim::GameState, kPotgClipFrames>>()) {}

void PotgRecorder::reset() noexcept {
    ring_start_ = 0u;
    ring_count_ = 0u;
    has_observed_ = false;
    last_observed_frame_ = 0u;
    recent_ultimate_frames_.fill(0u);
    recent_reversal_frames_.fill(0u);
    best_meta_ = PotgHighlightMeta{};
}

void PotgRecorder::observe_frame(
    const sim::GameState& prev,
    const sim::GameState& curr,
    const sim::SimRules& rules) noexcept {
    if (ring_ == nullptr || ring_events_ == nullptr || best_frames_ == nullptr) {
        return;
    }
    if (curr.stage.countdown_frames > 0u) {
        return;
    }
    if (has_observed_ && curr.frame <= last_observed_frame_) {
        return;
    }
    has_observed_ = true;
    last_observed_frame_ = curr.frame;

    const sim::StageId sid = (static_cast<std::size_t>(curr.stage.stage_id) < sim::kStageCount)
                                 ? static_cast<sim::StageId>(curr.stage.stage_id)
                                 : sim::StageId::Arena;
    const sim::StageDef& st = rules.stage(sid);

    TickEvents ev_tick{};
    const bool same_stage_forward =
        (prev.stage.stage_id == curr.stage.stage_id) && (curr.frame > prev.frame);

    for (std::size_t s = 0u; s < sim::kMaxPlayers; ++s) {
        if (recent_ultimate_frames_[s] > 0u) {
            --recent_ultimate_frames_[s];
        }
        if (recent_reversal_frames_[s] > 0u) {
            --recent_reversal_frames_[s];
        }

        const sim::FighterState& pf = prev.fighters[s];
        const sim::FighterState& cf = curr.fighters[s];
        SlotTickEvents& se = ev_tick.slots[s];

        if (same_stage_forward && cf.damage_dealt_x10 > pf.damage_dealt_x10) {
            const uint16_t delta = static_cast<uint16_t>(cf.damage_dealt_x10 - pf.damage_dealt_x10);
            se.dmg_dealt_x10 = sat_add_u16(se.dmg_dealt_x10, delta);
        }

        if (cf.action_state == sim::ActionState::Ultimate) {
            recent_ultimate_frames_[s] = kRecentMarkerWindowFrames;
            se.event_flags = static_cast<uint8_t>(se.event_flags | kEvUltimateActive);
        }

        const bool counter_triggered =
            same_stage_forward &&
            (pf.special_flags & sim::kSpecialFlagCounterStance) != 0u &&
            (cf.special_flags & sim::kSpecialFlagSpecialBurst) != 0u &&
            cf.special_phase == 1u;
        const bool reflect_or_absorb_burst =
            (cf.special_flags & sim::kSpecialFlagReflectBurst) != 0u &&
            (!same_stage_forward || (pf.special_flags & sim::kSpecialFlagReflectBurst) == 0u);
        if (counter_triggered || reflect_or_absorb_burst) {
            recent_reversal_frames_[s] = kRecentMarkerWindowFrames;
            se.event_flags = static_cast<uint8_t>(se.event_flags | kEvReversal);
        }
    }

    for (std::size_t p = 0u; p < sim::kMaxProjectiles; ++p) {
        const sim::ProjectileState& cp = curr.projectiles[p];
        const sim::ProjectileState& pp = prev.projectiles[p];
        if (cp.active == 0u || !sim::proj_is_reflected(cp)) {
            continue;
        }
        const bool newly_reflected =
            !same_stage_forward || pp.active == 0u || !sim::proj_is_reflected(pp) || pp.owner != cp.owner;
        if (newly_reflected && cp.owner >= 0 &&
            cp.owner < static_cast<int8_t>(sim::kMaxPlayers)) {
            const std::size_t owner = static_cast<std::size_t>(cp.owner);
            recent_reversal_frames_[owner] = kRecentMarkerWindowFrames;
            ev_tick.slots[owner].event_flags =
                static_cast<uint8_t>(ev_tick.slots[owner].event_flags | kEvReversal);
        }
    }

    uint8_t remaining_alive = 0u;
    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        if (curr.fighters[i].active != 0u) {
            ++remaining_alive;
        }
    }

    const uint8_t prev_cnt =
        std::min<uint8_t>(prev.ko_log_count, static_cast<uint8_t>(sim::kMaxKoEvents));
    const uint8_t curr_cnt =
        std::min<uint8_t>(curr.ko_log_count, static_cast<uint8_t>(sim::kMaxKoEvents));
    if (same_stage_forward && curr_cnt > prev_cnt) {
        for (uint8_t k = prev_cnt; k < curr_cnt; ++k) {
            const sim::KoEvent& ko = curr.ko_log[k];
            if ((ko.flags & 0x01u) != 0u || ko.killer_slot < 0 ||
                ko.killer_slot >= static_cast<int8_t>(sim::kMaxPlayers)) {
                continue;
            }
            const std::size_t killer = static_cast<std::size_t>(ko.killer_slot);
            const std::size_t victim = static_cast<std::size_t>(ko.victim_slot);
            SlotTickEvents& ke = ev_tick.slots[killer];
            ke.ko_count = sat_inc_u8(ke.ko_count);

            const bool used_ult =
                (ko.move_id == sim::kProjMoveIdUltimate) ||
                (curr.fighters[killer].action_state == sim::ActionState::Ultimate) ||
                (recent_ultimate_frames_[killer] > 0u);
            if (used_ult) {
                ke.ko_flags = static_cast<uint8_t>(ke.ko_flags | kKoFlagUltimate);
            }

            if (recent_reversal_frames_[killer] > 0u) {
                ke.ko_flags = static_cast<uint8_t>(ke.ko_flags | kKoFlagReversal);
            }

            const bool offstage =
                is_pos_offstage(curr.fighters[killer].pos, st) ||
                (victim < sim::kMaxPlayers && is_pos_offstage(prev.fighters[victim].pos, st)) ||
                (ko.move_id == static_cast<uint16_t>(sim::MoveId::DownAir));
            if (offstage) {
                ke.ko_flags = static_cast<uint8_t>(ke.ko_flags | kKoFlagOffstage);
            }

            if (curr.fighters[killer].damage >= sim::Fixed32::from_int(100)) {
                ke.ko_flags = static_cast<uint8_t>(ke.ko_flags | kKoFlagClutch);
            }

            if (victim < sim::kMaxPlayers &&
                curr.fighters[victim].active == 0u &&
                curr.fighters[victim].stocks == 0u &&
                remaining_alive <= 1u) {
                ke.ko_flags = static_cast<uint8_t>(ke.ko_flags | kKoFlagFinalStock);
            }
        }
    }

    if (ring_count_ < kPotgClipFrames) {
        const std::size_t write_idx = (ring_start_ + ring_count_) % kPotgClipFrames;
        (*ring_)[write_idx] = curr;
        (*ring_events_)[write_idx] = ev_tick;
        ++ring_count_;
    } else {
        (*ring_)[ring_start_] = curr;
        (*ring_events_)[ring_start_] = ev_tick;
        ring_start_ = (ring_start_ + 1u) % kPotgClipFrames;
    }

    evaluate_window(false);
}

void PotgRecorder::finalize_at_match_end() noexcept {
    if (ring_ == nullptr || ring_events_ == nullptr || best_frames_ == nullptr) {
        return;
    }
    evaluate_window(true);
}

void PotgRecorder::evaluate_window(bool allow_recent_peak) noexcept {
    if (ring_count_ == 0u) {
        return;
    }

    for (std::size_t s = 0u; s < sim::kMaxPlayers; ++s) {
        uint32_t ko_count = 0u;
        uint32_t total_dmg_dealt_x10 = 0u;
        uint8_t used_ultimate = 0u;
        uint8_t had_reversal = 0u;
        uint8_t clutch_ko = 0u;
        uint8_t offstage_ko = 0u;
        uint8_t final_stock_ko = 0u;

        std::size_t peak_offset = 0u;
        uint32_t peak_impact = 0u;

        for (std::size_t i = 0u; i < ring_count_; ++i) {
            const std::size_t ring_idx = (ring_start_ + i) % kPotgClipFrames;
            const SlotTickEvents& se = (*ring_events_)[ring_idx].slots[s];
            total_dmg_dealt_x10 += static_cast<uint32_t>(se.dmg_dealt_x10);

            uint32_t tick_impact = static_cast<uint32_t>(se.dmg_dealt_x10);
            if (se.ko_count > 0u) {
                ko_count += static_cast<uint32_t>(se.ko_count);
                const bool t_ult = (se.ko_flags & kKoFlagUltimate) != 0u;
                const bool t_rev = (se.ko_flags & kKoFlagReversal) != 0u;
                const bool t_clu = (se.ko_flags & kKoFlagClutch) != 0u;
                const bool t_off = (se.ko_flags & kKoFlagOffstage) != 0u;
                const bool t_fin = (se.ko_flags & kKoFlagFinalStock) != 0u;

                if (t_ult) used_ultimate = 1u;
                if (t_rev) had_reversal = 1u;
                if (t_clu) clutch_ko = 1u;
                if (t_off) offstage_ko = 1u;
                if (t_fin) final_stock_ko = 1u;

                tick_impact = 10000u +
                              static_cast<uint32_t>(se.ko_count) * 1000u +
                              (t_fin ? 500u : 0u) +
                              (t_ult ? 300u : 0u) +
                              (t_rev ? 250u : 0u) +
                              (t_off ? 200u : 0u) +
                              (t_clu ? 150u : 0u);
            }

            if (tick_impact > 0u && tick_impact >= peak_impact) {
                peak_impact = tick_impact;
                peak_offset = i;
            }
        }

        if (peak_impact == 0u) {
            continue;
        }
        if (!allow_recent_peak && (peak_offset + kPotgPostPeakTailFrames > ring_count_ - 1u)) {
            continue;
        }

        uint32_t score = 220u * ko_count;
        if (ko_count == 2u) {
            score += 240u;
        } else if (ko_count >= 3u) {
            score += 520u;
        }
        if (used_ultimate != 0u && ko_count > 0u) {
            score += 140u;
        }
        if (offstage_ko != 0u && ko_count > 0u) {
            score += 110u;
        }
        if (had_reversal != 0u && ko_count > 0u) {
            score += 150u;
        }
        if (clutch_ko != 0u && ko_count > 0u) {
            score += 100u;
        }
        if (final_stock_ko != 0u) {
            score += 180u;
        }
        const uint32_t dmg_score = std::min<uint32_t>(140u, (total_dmg_dealt_x10 * 15u) / 100u);
        score += dmg_score;

        if (score > best_meta_.score && score >= kPotgMinHighlightScore) {
            for (std::size_t i = 0u; i < ring_count_; ++i) {
                const std::size_t ring_idx = (ring_start_ + i) % kPotgClipFrames;
                (*best_frames_)[i] = (*ring_)[ring_idx];
            }

            PotgHighlightMeta m{};
            m.valid = true;
            m.star_slot = static_cast<uint8_t>(s);
            m.star_char = (*best_frames_)[peak_offset].fighters[s].character_id;
            m.frame_count = static_cast<uint16_t>(ring_count_);
            m.peak_offset = static_cast<uint16_t>(peak_offset);
            m.score = score;
            m.ko_count = static_cast<uint8_t>(std::min<uint32_t>(ko_count, 255u));
            m.used_ultimate = used_ultimate;
            m.had_reversal = had_reversal;
            m.clutch_ko = clutch_ko;
            m.offstage_ko = offstage_ko;
            m.final_stock_ko = final_stock_ko;
            std::snprintf(m.headline.data(), m.headline.size(), "%s", select_headline_text(m));
            best_meta_ = m;
        }
    }
}

const sim::GameState& PotgRecorder::frame_at(std::size_t idx) const noexcept {
    if (best_frames_ == nullptr || !has_highlight()) {
        return empty_game_state();
    }
    const std::size_t clamped =
        std::min<std::size_t>(idx, static_cast<std::size_t>(best_meta_.frame_count - 1u));
    return (*best_frames_)[clamped];
}

void PotgPlayer::start(const PotgRecorder& recorder) noexcept {
    if (!recorder.has_highlight()) {
        recorder_ = nullptr;
        meta_ = PotgHighlightMeta{};
        phase_ = PotgPhase::Finished;
        intro_elapsed_ = 0.0f;
        cursor_f_ = 0.0f;
        prev_idx_ = 0u;
        curr_idx_ = 0u;
        time_scale_ = 1.0f;
        interp_alpha_ = 0.0f;
        return;
    }

    recorder_ = &recorder;
    meta_ = recorder.meta();
    phase_ = PotgPhase::IntroCard;
    intro_elapsed_ = 0.0f;
    cursor_f_ = 0.0f;
    prev_idx_ = 0u;
    curr_idx_ = 0u;
    time_scale_ = 1.0f;
    interp_alpha_ = 0.0f;
}

void PotgPlayer::skip() noexcept {
    if (is_active()) {
        phase_ = PotgPhase::Finished;
        time_scale_ = 1.0f;
        interp_alpha_ = 0.0f;
    }
}

void PotgPlayer::stop() noexcept {
    recorder_ = nullptr;
    meta_ = PotgHighlightMeta{};
    phase_ = PotgPhase::Inactive;
    intro_elapsed_ = 0.0f;
    cursor_f_ = 0.0f;
    prev_idx_ = 0u;
    curr_idx_ = 0u;
    time_scale_ = 1.0f;
    interp_alpha_ = 0.0f;
}

void PotgPlayer::tick(float dt_sec, bool& out_stepped_frame) noexcept {
    out_stepped_frame = false;
    const float dt = (std::isfinite(dt_sec) && dt_sec > 0.0f) ? std::min(dt_sec, 0.1f) : 0.0f;

    if (phase_ == PotgPhase::IntroCard) {
        intro_elapsed_ += dt;
        if (intro_elapsed_ >= kPotgIntroDurationSec) {
            intro_elapsed_ = kPotgIntroDurationSec;
            phase_ = PotgPhase::Replaying;
            time_scale_ = compute_potg_time_scale(cursor_f_, static_cast<float>(meta_.peak_offset));
        }
        return;
    }

    if (phase_ != PotgPhase::Replaying) {
        return;
    }

    if (recorder_ == nullptr || !recorder_->has_highlight() || meta_.frame_count <= 1u) {
        phase_ = PotgPhase::Finished;
        time_scale_ = 1.0f;
        interp_alpha_ = 0.0f;
        return;
    }

    time_scale_ = compute_potg_time_scale(cursor_f_, static_cast<float>(meta_.peak_offset));
    cursor_f_ += dt * static_cast<float>(sim::kTickRateHz) * time_scale_;

    const std::size_t last_idx = static_cast<std::size_t>(meta_.frame_count - 1u);
    const float max_idx_f = static_cast<float>(last_idx);
    if (cursor_f_ >= max_idx_f) {
        cursor_f_ = max_idx_f;
        prev_idx_ = last_idx;
        curr_idx_ = last_idx;
        interp_alpha_ = 0.0f;
        time_scale_ = 1.0f;
        phase_ = PotgPhase::Finished;
        return;
    }

    const float floored = std::floor(cursor_f_);
    const std::size_t new_idx = static_cast<std::size_t>(floored);
    if (new_idx > curr_idx_) {
        prev_idx_ = curr_idx_;
        curr_idx_ = new_idx;
        out_stepped_frame = true;
    }
    interp_alpha_ = std::clamp(cursor_f_ - floored, 0.0f, 1.0f);
}

float PotgPlayer::intro_progress() const noexcept {
    if (phase_ == PotgPhase::IntroCard) {
        return std::clamp(intro_elapsed_ / kPotgIntroDurationSec, 0.0f, 1.0f);
    }
    if (phase_ == PotgPhase::Replaying || phase_ == PotgPhase::Finished) {
        return 1.0f;
    }
    return 0.0f;
}

const sim::GameState& PotgPlayer::prev_state() const noexcept {
    if (recorder_ == nullptr || !recorder_->has_highlight()) {
        return empty_game_state();
    }
    return recorder_->frame_at(prev_idx_);
}

const sim::GameState& PotgPlayer::curr_state() const noexcept {
    if (recorder_ == nullptr || !recorder_->has_highlight()) {
        return empty_game_state();
    }
    return recorder_->frame_at(curr_idx_);
}

}  // namespace edgecase::app
