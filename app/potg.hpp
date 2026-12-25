#pragma once

#include "sim/character.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace edgecase::app {

inline constexpr std::size_t kPotgClipFrames = 270u;          // 4.5s at 60 Hz
inline constexpr std::size_t kPotgPostPeakTailFrames = 50u;   // 0.83s trailing aftermath
inline constexpr float kPotgIntroDurationSec = 1.6f;
inline constexpr float kPotgMinSlowMoScale = 0.35f;
inline constexpr uint32_t kPotgMinHighlightScore = 100u;

struct PotgHighlightMeta {
    bool valid{false};
    uint8_t star_slot{0u};
    sim::CharacterId star_char{sim::CharacterId::Base};
    uint16_t frame_count{0u};
    uint16_t peak_offset{0u};
    uint32_t score{0u};
    uint8_t ko_count{0u};
    uint8_t used_ultimate{0u};
    uint8_t had_reversal{0u};
    uint8_t clutch_ko{0u};
    uint8_t offstage_ko{0u};
    uint8_t final_stock_ko{0u};
    std::array<char, 64> headline{};

    [[nodiscard]] const char* headline_cstr() const noexcept { return headline.data(); }
};

class PotgRecorder {
public:
    PotgRecorder();
    PotgRecorder(const PotgRecorder&) = delete;
    PotgRecorder& operator=(const PotgRecorder&) = delete;
    PotgRecorder(PotgRecorder&&) noexcept = default;
    PotgRecorder& operator=(PotgRecorder&&) noexcept = default;

    void reset() noexcept;
    void observe_frame(
        const sim::GameState& prev,
        const sim::GameState& curr,
        const sim::SimRules& rules) noexcept;
    void finalize_at_match_end() noexcept;

    [[nodiscard]] bool has_highlight() const noexcept { return best_meta_.valid && best_meta_.frame_count > 0u; }
    [[nodiscard]] const PotgHighlightMeta& meta() const noexcept { return best_meta_; }
    [[nodiscard]] std::size_t best_frame_count() const noexcept { return static_cast<std::size_t>(best_meta_.frame_count); }
    [[nodiscard]] const sim::GameState& frame_at(std::size_t idx) const noexcept;

private:
    struct SlotTickEvents {
        uint16_t dmg_dealt_x10{0u};
        uint8_t ko_count{0u};
        uint8_t ko_flags{0u};
        uint8_t event_flags{0u};
        uint8_t _pad{0u};
    };

    struct TickEvents {
        std::array<SlotTickEvents, sim::kMaxPlayers> slots{};
    };

    void evaluate_window(bool allow_recent_peak) noexcept;

    // Pre-allocated once in PotgRecorder() (< 900 KB total); zero heap allocs per tick/reset/finalize.
    std::unique_ptr<std::array<sim::GameState, kPotgClipFrames>> ring_;
    std::unique_ptr<std::array<TickEvents, kPotgClipFrames>> ring_events_;
    std::unique_ptr<std::array<sim::GameState, kPotgClipFrames>> best_frames_;

    std::size_t ring_start_{0u};
    std::size_t ring_count_{0u};
    bool has_observed_{false};
    uint32_t last_observed_frame_{0u};
    std::array<uint16_t, sim::kMaxPlayers> recent_ultimate_frames_{};
    std::array<uint16_t, sim::kMaxPlayers> recent_reversal_frames_{};
    PotgHighlightMeta best_meta_{};
};

enum class PotgPhase : uint8_t {
    Inactive = 0,
    IntroCard = 1,
    Replaying = 2,
    Finished = 3,
};

class PotgPlayer {
public:
    void start(const PotgRecorder& recorder) noexcept;
    void skip() noexcept;
    void stop() noexcept;
    void tick(float dt_sec, bool& out_stepped_frame) noexcept;

    [[nodiscard]] PotgPhase phase() const noexcept { return phase_; }
    [[nodiscard]] bool is_active() const noexcept {
        return phase_ == PotgPhase::IntroCard || phase_ == PotgPhase::Replaying;
    }
    [[nodiscard]] float intro_progress() const noexcept;
    [[nodiscard]] bool is_in_slow_mo() const noexcept { return time_scale_ < 0.72f && phase_ == PotgPhase::Replaying; }
    [[nodiscard]] float time_scale() const noexcept { return time_scale_; }
    [[nodiscard]] float interp_alpha() const noexcept { return interp_alpha_; }
    [[nodiscard]] const sim::GameState& prev_state() const noexcept;
    [[nodiscard]] const sim::GameState& curr_state() const noexcept;
    [[nodiscard]] const PotgHighlightMeta& meta() const noexcept { return meta_; }

private:
    const PotgRecorder* recorder_{nullptr};
    PotgHighlightMeta meta_{};
    PotgPhase phase_{PotgPhase::Inactive};
    float intro_elapsed_{0.0f};
    float cursor_f_{0.0f};
    std::size_t prev_idx_{0u};
    std::size_t curr_idx_{0u};
    float time_scale_{1.0f};
    float interp_alpha_{0.0f};
};

}  // namespace edgecase::app
