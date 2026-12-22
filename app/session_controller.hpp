#pragma once

#include "app/dummy_driver.hpp"
#include "net/rollback.hpp"
#include "net/transport.hpp"
#include "sim/anim_bank.hpp"
#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace edgecase::app {

enum class SessionMode : uint8_t {
    TrainingLab = 0,
    LocalVersus = 1,
};

struct RollbackSimConfig {
    bool enabled{false};
    uint32_t ping_rtt_ms{80};
    uint32_t jitter_ms{15};
    uint32_t packet_drop_percent{0};
    uint32_t input_delay{net::kDefaultInputDelay};
};

class SessionController {
public:
    static constexpr std::size_t kRewindCapacity = 600;

    SessionController();

    void reset_match(
        SessionMode mode,
        uint8_t player_count,
        uint8_t stocks,
        uint32_t seed = 0xED6ECA5Eu);

    void set_stage(sim::StageId stage) noexcept;
    [[nodiscard]] sim::StageId active_stage() const noexcept { return active_stage_; }

    void set_player_character(std::size_t slot, sim::CharacterId ch) noexcept;
    [[nodiscard]] const std::array<sim::CharacterId, sim::kMaxPlayers>& active_roster() const noexcept {
        return active_roster_;
    }

    void begin_move_preview(sim::CharacterId ch, sim::MoveId move, uint16_t frame) noexcept;
    void update_move_preview(sim::CharacterId ch, sim::MoveId move, uint16_t frame) noexcept;
    void begin_anim_preview(
        sim::CharacterId ch,
        sim::ActionState state_kind,
        sim::MoveId move,
        uint16_t frame,
        bool show_dummy = true) noexcept;
    void update_anim_preview(
        sim::CharacterId ch,
        sim::ActionState state_kind,
        sim::MoveId move,
        uint16_t frame,
        bool show_dummy = true) noexcept;
    void end_move_preview() noexcept;
    [[nodiscard]] bool is_move_preview_active() const noexcept { return move_preview_active_; }
    [[nodiscard]] const sim::GameState& preview_state() const noexcept { return preview_state_; }

    [[nodiscard]] const sim::AnimBank& anim_bank() const noexcept { return *anim_bank_; }
    void set_anim_bank(const sim::AnimBank& bank);
    void set_character_move_anim(sim::CharacterId cid, sim::MoveId mid, const sim::AnimClip& clip);
    void clear_character_move_anim(sim::CharacterId cid, sim::MoveId mid);
    void set_character_state_anim(sim::CharacterId cid, sim::EditableAnimState st, const sim::AnimClip& clip);
    void clear_character_state_anim(sim::CharacterId cid, sim::EditableAnimState st);
    void clone_character_anims(sim::CharacterId src, sim::CharacterId dst);

    void reset_dummy(
        std::size_t dummy_slot = 1u,
        sim::Fixed32 reset_damage = sim::Fixed32::zero());

    void set_rules(const sim::SimRules& rules);
    void set_rollback_config(const RollbackSimConfig& cfg);
    void trigger_rollback_spike(uint32_t hold_ticks = 6u);
    void clear_rollback_stats();

    void set_paused(bool paused) noexcept { paused_ = paused; }
    [[nodiscard]] bool is_paused() const noexcept { return paused_; }

    bool step_one_frame(
        const sim::FrameInputs& live_inputs,
        const DummyConfig& dummy_cfg,
        std::size_t dummy_slot = 1u);

    bool step_back_one_frame() noexcept;
    bool scrub_to_offset(std::size_t offset_from_oldest) noexcept;

    void advance_live_tick(
        const sim::FrameInputs& live_inputs,
        const DummyConfig& dummy_cfg,
        std::size_t dummy_slot = 1u);

    [[nodiscard]] const sim::GameState& state() const noexcept { return current_state_; }
    [[nodiscard]] const sim::SimRules& rules() const noexcept { return rules_; }
    [[nodiscard]] SessionMode mode() const noexcept { return mode_; }
    [[nodiscard]] uint8_t player_count() const noexcept { return player_count_; }
    [[nodiscard]] uint8_t starting_stocks() const noexcept { return starting_stocks_; }
    [[nodiscard]] const RollbackSimConfig& rollback_config() const noexcept { return rollback_cfg_; }
    [[nodiscard]] net::RollbackStats rollback_stats() const noexcept;
    [[nodiscard]] std::size_t history_count() const noexcept { return history_count_; }
    [[nodiscard]] std::size_t history_cursor() const noexcept { return history_cursor_; }
    [[nodiscard]] uint64_t peer_rebuild_count() const noexcept { return peer_rebuild_count_; }
    [[nodiscard]] bool is_damage_override_suspended() const noexcept { return rollback_cfg_.enabled; }

private:
    void truncate_history_if_scrubbed() noexcept;
    void push_history(const sim::GameState& st) noexcept;
    [[nodiscard]] const sim::GameState& history_at(std::size_t offset) const noexcept;
    void bank_active_peer_stats() noexcept;
    void destroy_rollback_peers() noexcept;
    void rebuild_rollback_peers();
    void rebuild_move_preview_state() noexcept;
    void notify_anim_bank_changed();
    void step_forward_internal(
        const sim::FrameInputs& live_inputs,
        const DummyConfig& dummy_cfg,
        std::size_t dummy_slot);

    std::unique_ptr<sim::AnimBank> anim_bank_{std::make_unique<sim::AnimBank>()};
    sim::SimRules rules_{sim::SimRules::defaults()};
    sim::StageId active_stage_{sim::StageId::Arena};
    std::array<sim::CharacterId, sim::kMaxPlayers> active_roster_{
        sim::CharacterId::Base, sim::CharacterId::Base, sim::CharacterId::Base,
        sim::CharacterId::Base, sim::CharacterId::Base, sim::CharacterId::Base,
    };
    sim::GameState current_state_{};
    SessionMode mode_{SessionMode::TrainingLab};
    uint8_t player_count_{2};
    uint8_t starting_stocks_{0};
    uint32_t match_seed_{0xED6ECA5Eu};
    bool paused_{false};
    bool scrubbed_since_step_{false};

    bool move_preview_active_{false};
    bool pre_preview_paused_{false};
    bool preview_show_dummy_{true};
    sim::CharacterId preview_char_{sim::CharacterId::Base};
    sim::ActionState preview_state_kind_{sim::ActionState::Attack};
    sim::MoveId preview_move_{sim::MoveId::Jab};
    uint16_t preview_frame_{0u};
    sim::GameState preview_state_{};

    std::array<sim::GameState, kRewindCapacity> history_{};
    std::size_t history_start_{0};
    std::size_t history_count_{0};
    std::size_t history_cursor_{0};

    DummyDriver dummy_driver_{};
    uint32_t dummy_calm_frames_{0};

    RollbackSimConfig rollback_cfg_{};
    uint32_t rollback_seed_counter_{1};
    uint64_t peer_rebuild_count_{0};
    net::RollbackStats accumulated_stats_{};
    std::unique_ptr<net::LoopbackNetwork> network_{};
    std::array<std::unique_ptr<net::LoopbackPeerTransport>, sim::kMaxPlayers> transports_{};
    std::array<std::unique_ptr<net::RollbackSession>, sim::kMaxPlayers> peers_{};
};

}  // namespace edgecase::app
