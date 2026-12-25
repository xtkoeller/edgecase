#pragma once

#include "app/dummy_driver.hpp"
#include "net/protocol.hpp"
#include "net/rollback.hpp"
#include "net/transport.hpp"
#include "sim/anim_bank.hpp"
#include "sim/cpu_ai.hpp"
#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace edgecase::app {

enum class SessionMode : uint8_t {
    TrainingLab = 0,
    LocalVersus = 1,
    OnlineMatch = 2,
};

struct MatchResult {
    bool match_over{false};
    bool dismissed{false};
    uint8_t winner_slot{net::kDrawWinnerSlot};
    uint32_t final_frame{0u};
    uint64_t final_checksum{0u};
    uint8_t player_count{0u};
    std::array<uint8_t, sim::kMaxPlayers> placement{};
    std::array<uint32_t, sim::kMaxPlayers> elimination_frame{};
    std::array<uint8_t, sim::kMaxPlayers> remaining_stocks{};
    std::array<float, sim::kMaxPlayers> final_damage_pct{};
    std::array<sim::CharacterId, sim::kMaxPlayers> characters{};
    std::array<uint8_t, sim::kMaxPlayers> kos{};
    std::array<uint8_t, sim::kMaxPlayers> falls{};
    std::array<uint8_t, sim::kMaxPlayers> self_destructs{};
    std::array<uint16_t, sim::kMaxPlayers> damage_dealt_x10{};
    std::array<uint16_t, sim::kMaxPlayers> damage_taken_x10{};
    std::array<uint16_t, sim::kMaxPlayers> peak_damage_x10{};
    std::array<sim::KoEvent, sim::kMaxKoEvents> ko_log{};
    uint8_t ko_log_count{0u};
};

struct MatchCalloutBadge {
    std::string title{};
    std::string detail{};
    uint8_t player_slot{0u};
};

[[nodiscard]] std::vector<MatchCalloutBadge> compute_match_callouts(
    const MatchResult& mr,
    const std::array<std::string, sim::kMaxPlayers>& player_names,
    bool use_player_names);

[[nodiscard]] std::string format_ko_feed_line(
    const sim::KoEvent& ev,
    const MatchResult& mr,
    const std::array<std::string, sim::kMaxPlayers>& player_names,
    bool use_player_names);

struct OnlineMatchParams {
    uint8_t player_count{2u};
    uint8_t local_slot{0u};
    uint8_t starting_stocks{4u};
    uint8_t input_delay{2u};
    sim::StageId stage{sim::StageId::Arena};
    uint32_t seed{0xED6ECA5Eu};
    std::array<sim::CharacterId, sim::kMaxPlayers> roster{
        sim::CharacterId::Base, sim::CharacterId::Base, sim::CharacterId::Base,
        sim::CharacterId::Base, sim::CharacterId::Base, sim::CharacterId::Base,
    };
    bool use_default_rules{true};
    bool hazards_enabled{true};
    sim::ItemsMode items_mode{sim::ItemsMode::Off};
    bool ultimates_enabled{true};
    uint8_t countdown_frames{180u};
};

struct MatchPresentationMeta {
    std::array<uint8_t, sim::kMaxPlayers> color_slots{0u, 1u, 2u, 3u, 4u, 5u};
    std::array<std::string, sim::kMaxPlayers> player_names{};
    bool use_player_names{false};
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
        uint32_t seed = 0xED6ECA5Eu,
        uint8_t countdown_frames = 255u);

    void set_stage(sim::StageId stage) noexcept;
    [[nodiscard]] sim::StageId active_stage() const noexcept { return active_stage_; }

    void set_hazards_enabled(bool enabled);
    [[nodiscard]] bool hazards_enabled() const noexcept { return hazards_enabled_; }

    void set_ultimates_enabled(bool enabled);
    [[nodiscard]] bool ultimates_enabled() const noexcept { return ultimates_enabled_; }

    void set_items_mode(sim::ItemsMode mode);
    [[nodiscard]] sim::ItemsMode items_mode() const noexcept { return items_mode_; }
    bool spawn_lab_item(sim::ItemKind kind);
    void clear_lab_items();

    void set_player_character(std::size_t slot, sim::CharacterId ch) noexcept;
    [[nodiscard]] const std::array<sim::CharacterId, sim::kMaxPlayers>& active_roster() const noexcept {
        return active_roster_;
    }

    // Per-slot Local Versus CPU level (0 = human, 1..9 = deterministic sim::CpuBrain)
    void set_cpu_level(std::size_t slot, uint8_t level) noexcept;
    [[nodiscard]] uint8_t cpu_level(std::size_t slot) const noexcept;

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

    void set_paused(bool paused) noexcept;
    [[nodiscard]] bool is_paused() const noexcept { return paused_; }

    // Live Online Rollback Match lifecycle (Milestone 3.1)
    void start_online_match(const OnlineMatchParams& params, net::ITransport* transport);
    void end_online_match();
    void poll_online_network();
    [[nodiscard]] net::StepStatus advance_online_tick(const sim::PlayerInput& local_input);
    [[nodiscard]] int32_t online_frame_advantage() const noexcept;
    [[nodiscard]] uint8_t local_online_slot() const noexcept { return online_local_slot_; }
    [[nodiscard]] const MatchResult& match_result() const noexcept { return match_result_; }
    void dismiss_local_match_result() noexcept { match_result_.dismissed = true; }

    bool step_one_frame(
        const sim::FrameInputs& live_inputs,
        const DummyConfig& dummy_cfg,
        std::size_t dummy_slot = 1u,
        bool suppress_cpu = false);

    bool step_back_one_frame() noexcept;
    bool scrub_to_offset(std::size_t offset_from_oldest) noexcept;

    void advance_live_tick(
        const sim::FrameInputs& live_inputs,
        const DummyConfig& dummy_cfg,
        std::size_t dummy_slot = 1u,
        bool suppress_cpu = false);

    [[nodiscard]] const sim::GameState& state() const noexcept { return current_state_; }
    [[nodiscard]] const sim::GameState& latest_confirmed_state() const noexcept;
    [[nodiscard]] uint32_t latest_online_confirmed_frame() const noexcept;
    [[nodiscard]] const sim::GameState* online_confirmed_state(uint32_t state_frame) const noexcept;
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
    void reset_match_result_tracking() noexcept;
    void evaluate_match_result_on_state(const sim::GameState& st) noexcept;
    void evaluate_online_confirmed_results() noexcept;
    void step_forward_internal(
        const sim::FrameInputs& live_inputs,
        const DummyConfig& dummy_cfg,
        std::size_t dummy_slot,
        bool suppress_cpu);

    std::unique_ptr<sim::AnimBank> anim_bank_{std::make_unique<sim::AnimBank>()};
    sim::SimRules rules_{sim::SimRules::defaults()};
    sim::StageId active_stage_{sim::StageId::Arena};
    bool hazards_enabled_{true};
    bool ultimates_enabled_{true};
    sim::ItemsMode items_mode_{sim::ItemsMode::Off};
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

    std::unique_ptr<std::array<sim::GameState, kRewindCapacity>> history_{
        std::make_unique<std::array<sim::GameState, kRewindCapacity>>()};
    std::size_t history_start_{0};
    std::size_t history_count_{0};
    std::size_t history_cursor_{0};

    DummyDriver dummy_driver_{};
    uint32_t dummy_calm_frames_{0};
    std::array<sim::CpuBrain, sim::kMaxPlayers> cpu_brains_{};
    std::array<uint8_t, sim::kMaxPlayers> local_cpu_levels_{};
    bool lab_cpu_was_in_hitlag_{false};

    RollbackSimConfig rollback_cfg_{};
    uint32_t rollback_seed_counter_{1};
    uint64_t peer_rebuild_count_{0};
    net::RollbackStats accumulated_stats_{};
    std::unique_ptr<net::LoopbackNetwork> network_{};
    std::array<std::unique_ptr<net::LoopbackPeerTransport>, sim::kMaxPlayers> transports_{};
    std::array<std::unique_ptr<net::RollbackSession>, sim::kMaxPlayers> peers_{};

    // Live Online Match state & Match Results
    MatchResult match_result_{};
    std::array<uint8_t, sim::kMaxPlayers> prev_eval_active_{};
    uint32_t last_evaluated_confirmed_frame_{0u};
    uint8_t online_local_slot_{0u};
    std::unique_ptr<sim::SimRules> saved_studio_rules_{};
    std::unique_ptr<net::RollbackSession> online_peer_{};
};

}  // namespace edgecase::app
