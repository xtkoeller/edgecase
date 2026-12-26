#include "app/session_controller.hpp"

#include "app/move_list_data.hpp"
#include "sim/items.hpp"
#include "sim/physics.hpp"
#include "sim/sim.hpp"

#include <algorithm>
#include <cstdio>

namespace edgecase::app {

namespace {

[[nodiscard]] const char* fighter_breakdown_name(sim::CharacterId cid) noexcept {
    switch (cid) {
        case sim::CharacterId::Base: return "Vanguard";
        case sim::CharacterId::Striker: return "Striker";
        case sim::CharacterId::Blitz: return "Blitz";
        case sim::CharacterId::Zephyr: return "Zephyr";
        case sim::CharacterId::Titan: return "Titan";
        case sim::CharacterId::Quake: return "Quake";
        case sim::CharacterId::Esper: return "Esper";
        case sim::CharacterId::Civic: return "Civic";
        case sim::CharacterId::Fluxo: return "Fluxo";
        default: return "Custom Fighter";
    }
}

[[nodiscard]] std::string resolve_breakdown_actor_name(
    uint8_t slot,
    const MatchResult& mr,
    const std::array<std::string, sim::kMaxPlayers>& player_names,
    bool use_player_names) {
    if (use_player_names && slot < sim::kMaxPlayers && !player_names[slot].empty()) {
        return player_names[slot];
    }
    if (slot < sim::kMaxPlayers) {
        return std::string(fighter_breakdown_name(mr.characters[slot]));
    }
    return "Fighter";
}

[[nodiscard]] const char* blast_zone_label(uint8_t blast_zone) noexcept {
    switch (blast_zone) {
        case 0u: return "Bottom";
        case 1u: return "Left";
        case 2u: return "Right";
        case 3u: return "Top";
        default: return "Outer";
    }
}

void merge_rollback_stats(net::RollbackStats& dst, const net::RollbackStats& src) noexcept {
    dst.rollback_count += src.rollback_count;
    dst.frames_resimulated += src.frames_resimulated;
    if (src.max_rollback_depth > dst.max_rollback_depth) {
        dst.max_rollback_depth = src.max_rollback_depth;
    }
    dst.stall_frames += src.stall_frames;
    dst.packets_sent += src.packets_sent;
    dst.packets_received += src.packets_received;
    dst.desync_count += src.desync_count;
    if (src.first_desync_frame != net::kNoFrame) {
        if (dst.first_desync_frame == net::kNoFrame ||
            src.first_desync_frame < dst.first_desync_frame) {
            dst.first_desync_frame = src.first_desync_frame;
        }
    }
}

}  // namespace

std::vector<MatchCalloutBadge> compute_match_callouts(
    const MatchResult& mr,
    const std::array<std::string, sim::kMaxPlayers>& player_names,
    bool use_player_names) {
    std::vector<MatchCalloutBadge> badges;
    const uint8_t pcount = std::min<uint8_t>(mr.player_count, static_cast<uint8_t>(sim::kMaxPlayers));
    if (pcount == 0u) {
        return badges;
    }

    auto actor_name = [&](uint8_t slot) -> std::string {
        return resolve_breakdown_actor_name(slot, mr, player_names, use_player_names);
    };

    // 1. HEAVY HITTER: highest damage_dealt_x10 (> 0)
    {
        uint16_t best_dmg = 0u;
        uint8_t best_slot = 0u;
        for (uint8_t i = 0u; i < pcount; ++i) {
            if (mr.damage_dealt_x10[i] > best_dmg) {
                best_dmg = mr.damage_dealt_x10[i];
                best_slot = i;
            }
        }
        if (best_dmg > 0u) {
            char detail[64]{};
            const uint32_t pct = (static_cast<uint32_t>(best_dmg) + 5u) / 10u;
            std::snprintf(detail, sizeof(detail), "%s (%u%% dealt)", actor_name(best_slot).c_str(), pct);
            badges.push_back(MatchCalloutBadge{"HEAVY HITTER", detail, best_slot});
        }
    }

    // 2. CLEAN SWEEP: winner finished with 0 falls
    if (mr.winner_slot < pcount && mr.falls[mr.winner_slot] == 0u) {
        badges.push_back(MatchCalloutBadge{
            "CLEAN SWEEP",
            actor_name(mr.winner_slot) + " (0 falls)",
            mr.winner_slot});
    }

    // 3. ZERO SDs: highest-placing fighter with 0 self-destructs (when any KO/fall happened)
    {
        bool had_ko_or_fall = (mr.ko_log_count > 0u);
        if (!had_ko_or_fall) {
            for (uint8_t i = 0u; i < pcount; ++i) {
                if (mr.falls[i] > 0u || mr.kos[i] > 0u) {
                    had_ko_or_fall = true;
                    break;
                }
            }
        }
        if (had_ko_or_fall) {
            bool found = false;
            uint8_t zero_sd_slot = 0u;
            if (mr.winner_slot < pcount && mr.self_destructs[mr.winner_slot] == 0u) {
                found = true;
                zero_sd_slot = mr.winner_slot;
            } else {
                uint8_t best_place = 255u;
                for (uint8_t i = 0u; i < pcount; ++i) {
                    if (mr.self_destructs[i] == 0u) {
                        const uint8_t pl = (mr.placement[i] == 0u) ? 254u : mr.placement[i];
                        if (!found || pl < best_place) {
                            found = true;
                            best_place = pl;
                            zero_sd_slot = i;
                        }
                    }
                }
            }
            if (found) {
                badges.push_back(MatchCalloutBadge{
                    "ZERO SDs",
                    actor_name(zero_sd_slot) + " (0 self-destructs)",
                    zero_sd_slot});
            }
        }
    }

    // 4. IRON WALL: highest peak_damage_x10 >= 1200 (>= 120%)
    {
        uint16_t best_peak = 0u;
        uint8_t best_slot = 0u;
        for (uint8_t i = 0u; i < pcount; ++i) {
            if (mr.peak_damage_x10[i] >= 1200u && mr.peak_damage_x10[i] > best_peak) {
                best_peak = mr.peak_damage_x10[i];
                best_slot = i;
            }
        }
        if (best_peak >= 1200u) {
            char detail[64]{};
            const uint32_t pct = (static_cast<uint32_t>(best_peak) + 5u) / 10u;
            std::snprintf(detail, sizeof(detail), "%s (%u%% peak)", actor_name(best_slot).c_str(), pct);
            badges.push_back(MatchCalloutBadge{"IRON WALL", detail, best_slot});
        }
    }

    // 5. OVERDRIVE ACE: unique killer slot(s) with an Ultimate KO in ko_log
    {
        std::array<bool, sim::kMaxPlayers> awarded{};
        const uint8_t cnt = std::min<uint8_t>(mr.ko_log_count, static_cast<uint8_t>(sim::kMaxKoEvents));
        for (uint8_t e = 0u; e < cnt; ++e) {
            const sim::KoEvent& ev = mr.ko_log[e];
            if ((ev.flags & 0x01u) == 0u &&
                ev.killer_slot >= 0 &&
                static_cast<uint8_t>(ev.killer_slot) < pcount &&
                ev.move_id == sim::kProjMoveIdUltimate) {
                const uint8_t ks = static_cast<uint8_t>(ev.killer_slot);
                if (!awarded[ks]) {
                    awarded[ks] = true;
                    badges.push_back(MatchCalloutBadge{
                        "OVERDRIVE ACE",
                        actor_name(ks) + " (" + ultimate_display_name(mr.characters[ks]) + ")",
                        ks});
                }
            }
        }
    }

    // 6. CLUTCH FINISHER: winner finished with 1 stock remaining and >= 80% damage
    if (mr.winner_slot < pcount &&
        mr.remaining_stocks[mr.winner_slot] == 1u &&
        mr.final_damage_pct[mr.winner_slot] >= 80.0f) {
        char detail[80]{};
        const uint32_t dmg_rounded = static_cast<uint32_t>(mr.final_damage_pct[mr.winner_slot] + 0.5f);
        std::snprintf(
            detail, sizeof(detail), "%s (1 stock \xC2\xB7 %u%%)",
            actor_name(mr.winner_slot).c_str(), dmg_rounded);
        badges.push_back(MatchCalloutBadge{"CLUTCH FINISHER", detail, mr.winner_slot});
    }

    return badges;
}

std::string format_ko_feed_line(
    const sim::KoEvent& ev,
    const MatchResult& mr,
    const std::array<std::string, sim::kMaxPlayers>& player_names,
    bool use_player_names) {
    const uint32_t total_sec = ev.frame / sim::kTickRateHz;
    const uint32_t mm = total_sec / 60u;
    const uint32_t ss = total_sec % 60u;
    const uint32_t dmg_pct = (static_cast<uint32_t>(ev.victim_damage_x10) + 5u) / 10u;
    const std::string victim = resolve_breakdown_actor_name(ev.victim_slot, mr, player_names, use_player_names);

    char buf[200]{};
    if ((ev.flags & 0x01u) != 0u || ev.killer_slot < 0) {
        std::snprintf(
            buf, sizeof(buf),
            "%u:%02u  %s SD (%s Blast Zone \xC2\xB7 %u%%)",
            mm, ss, victim.c_str(), blast_zone_label(ev.blast_zone), dmg_pct);
        return std::string(buf);
    }

    const uint8_t ks = static_cast<uint8_t>(ev.killer_slot);
    const std::string killer = resolve_breakdown_actor_name(ks, mr, player_names, use_player_names);
    const sim::CharacterId killer_cid =
        (ks < sim::kMaxPlayers) ? mr.characters[ks] : sim::CharacterId::Base;
    const char* move_name = move_id_display_name(ev.move_id, killer_cid);
    std::snprintf(
        buf, sizeof(buf),
        "%u:%02u  %s KO'd %s (%s \xC2\xB7 %u%%)",
        mm, ss, killer.c_str(), victim.c_str(), move_name, dmg_pct);
    return std::string(buf);
}

SessionController::SessionController() {
    rules_.anim_bank = anim_bank_.get();
    reset_match(SessionMode::TrainingLab, 2u, 0u, 0xED6ECA5Eu);
}

void SessionController::reset_match(
    SessionMode mode,
    uint8_t player_count,
    uint8_t stocks,
    uint32_t seed,
    uint8_t countdown_frames) {
    if (mode_ == SessionMode::OnlineMatch) {
        end_online_match();
    }
    mode_ = mode;
    if (mode_ == SessionMode::TrainingLab) {
        player_count_ = 2u;
        starting_stocks_ = 0u;
    } else {
        player_count_ = static_cast<uint8_t>(
            std::clamp<int>(static_cast<int>(player_count), 2, static_cast<int>(sim::kMaxPlayers)));
        starting_stocks_ = stocks;
    }
    match_seed_ = seed;
    move_preview_active_ = false;
    pre_preview_paused_ = false;

    const uint8_t resolved_cd =
        (countdown_frames == 255u)
            ? ((mode_ == SessionMode::LocalVersus) ? uint8_t{180u} : uint8_t{0u})
            : countdown_frames;

    current_state_ = sim::init_game_state(
        match_seed_, player_count_, active_roster_, starting_stocks_, active_stage_, rules_,
        hazards_enabled_, items_mode_, ultimates_enabled_, resolved_cd);

    paused_ = false;
    scrubbed_since_step_ = false;
    history_start_ = 0u;
    history_count_ = 0u;
    history_cursor_ = 0u;
    push_history(current_state_);
    reset_match_result_tracking();

    dummy_driver_.reset();
    dummy_calm_frames_ = 0u;
    lab_cpu_was_in_hitlag_ = false;
    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        cpu_brains_[i].reset(match_seed_ ^ (0x9E3779B9u * static_cast<uint32_t>(i + 1u)));
    }
    accumulated_stats_ = net::RollbackStats{};
    destroy_rollback_peers();
    if (rollback_cfg_.enabled) {
        rebuild_rollback_peers();
    }
}

void SessionController::set_stage(sim::StageId stage) noexcept {
    if (mode_ == SessionMode::OnlineMatch) {
        return;
    }
    if (static_cast<std::size_t>(stage) < sim::kStageCount) {
        active_stage_ = stage;
        if (move_preview_active_) {
            rebuild_move_preview_state();
        }
    }
}

void SessionController::set_hazards_enabled(bool enabled) {
    if (mode_ == SessionMode::OnlineMatch) {
        return;
    }
    truncate_history_if_scrubbed();
    hazards_enabled_ = enabled;
    current_state_.stage.hazards_enabled = enabled ? 1u : 0u;
    if (history_count_ > 0u) {
        (*history_)[(history_start_ + history_cursor_) % kRewindCapacity].stage.hazards_enabled =
            current_state_.stage.hazards_enabled;
    }
    if (rollback_cfg_.enabled) {
        bank_active_peer_stats();
        rebuild_rollback_peers();
    }
}

void SessionController::set_ultimates_enabled(bool enabled) {
    if (mode_ == SessionMode::OnlineMatch) {
        return;
    }
    truncate_history_if_scrubbed();
    ultimates_enabled_ = enabled;
    current_state_.stage.ultimates_enabled = enabled ? 1u : 0u;
    if (history_count_ > 0u) {
        (*history_)[(history_start_ + history_cursor_) % kRewindCapacity].stage.ultimates_enabled =
            current_state_.stage.ultimates_enabled;
    }
    if (rollback_cfg_.enabled) {
        bank_active_peer_stats();
        rebuild_rollback_peers();
    }
}

void SessionController::set_items_mode(sim::ItemsMode mode) {
    if (mode_ == SessionMode::OnlineMatch) {
        return;
    }
    const uint8_t raw = static_cast<uint8_t>(mode);
    const sim::ItemsMode clamped =
        (raw < sim::kItemsModeCount) ? mode : sim::ItemsMode::Off;
    truncate_history_if_scrubbed();
    items_mode_ = clamped;
    current_state_.stage.items_mode = static_cast<uint8_t>(clamped);
    if (clamped == sim::ItemsMode::Off) {
        current_state_.stage.item_spawn_timer = 0u;
    } else if (current_state_.stage.item_spawn_timer == 0u) {
        if (clamped == sim::ItemsMode::High) {
            current_state_.stage.item_spawn_timer = 150u;
        } else if (clamped == sim::ItemsMode::Med) {
            current_state_.stage.item_spawn_timer = 240u;
        } else {
            current_state_.stage.item_spawn_timer = 420u;
        }
    }
    if (history_count_ > 0u) {
        (*history_)[(history_start_ + history_cursor_) % kRewindCapacity].stage.items_mode =
            current_state_.stage.items_mode;
        (*history_)[(history_start_ + history_cursor_) % kRewindCapacity].stage.item_spawn_timer =
            current_state_.stage.item_spawn_timer;
    }
    if (rollback_cfg_.enabled) {
        bank_active_peer_stats();
        rebuild_rollback_peers();
    }
}

bool SessionController::spawn_lab_item(sim::ItemKind kind) {
    if (mode_ == SessionMode::OnlineMatch || kind == sim::ItemKind::None ||
        static_cast<std::size_t>(kind) >= sim::kItemKindCount) {
        return false;
    }
    truncate_history_if_scrubbed();

    const sim::StageDef& st = rules_.stage(static_cast<sim::StageId>(current_state_.stage.stage_id));
    std::size_t active_items = 0u;
    for (const sim::ItemState& it : current_state_.items) {
        if (it.kind != sim::ItemKind::None && it.phase != sim::ItemPhase::Inactive) {
            ++active_items;
        }
    }

    static constexpr std::array<int, 6> kOffsets100 = {0, -220, 220, -400, 400, -110};
    const sim::Fixed32 deck_mid = (st.floor_x_min + st.floor_x_max) / sim::Fixed32::from_int(2);
    const sim::Fixed32 margin = sim::Fixed32::from_ratio(120, 100);
    const sim::Fixed32 min_x = st.floor_x_min + margin;
    const sim::Fixed32 max_x = st.floor_x_max - margin;
    sim::Fixed32 spawn_x = deck_mid;
    sim::Fixed32 spawn_y = st.floor_y + sim::Fixed32::from_ratio(440, 100);

    for (std::size_t attempt = 0u; attempt < kOffsets100.size(); ++attempt) {
        const std::size_t idx = (active_items + attempt) % kOffsets100.size();
        sim::Fixed32 cand_x = deck_mid + sim::Fixed32::from_ratio(kOffsets100[idx], 100);
        if (min_x <= max_x) {
            cand_x = sim::clamp(cand_x, min_x, max_x);
        }
        if (!sim::is_point_inside_lava(st, cand_x, st.floor_y)) {
            spawn_x = cand_x;
            break;
        }
    }

    const int8_t slot = sim::spawn_item(current_state_, kind, sim::Vec2{spawn_x, spawn_y}, st, false);
    if (slot < 0) {
        return false;
    }
    if (history_count_ > 0u) {
        (*history_)[(history_start_ + history_cursor_) % kRewindCapacity] = current_state_;
    }
    if (rollback_cfg_.enabled) {
        bank_active_peer_stats();
        rebuild_rollback_peers();
    }
    return true;
}

void SessionController::clear_lab_items() {
    if (mode_ == SessionMode::OnlineMatch) {
        return;
    }
    truncate_history_if_scrubbed();
    for (sim::ItemState& it : current_state_.items) {
        it = sim::ItemState{};
    }
    for (sim::FighterState& f : current_state_.fighters) {
        f.held_item = -1;
        f.item_flags = static_cast<uint8_t>(f.item_flags & ~sim::kFighterItemFlagHoldingBlade);
    }
    if (history_count_ > 0u) {
        (*history_)[(history_start_ + history_cursor_) % kRewindCapacity] = current_state_;
    }
    if (rollback_cfg_.enabled) {
        bank_active_peer_stats();
        rebuild_rollback_peers();
    }
}

void SessionController::set_player_character(std::size_t slot, sim::CharacterId ch) noexcept {
    if (mode_ == SessionMode::OnlineMatch) {
        return;
    }
    if (slot < sim::kMaxPlayers && static_cast<std::size_t>(ch) < sim::kCharacterCount) {
        active_roster_[slot] = ch;
    }
}

void SessionController::set_cpu_level(std::size_t slot, uint8_t level) noexcept {
    if (slot >= sim::kMaxPlayers) {
        return;
    }
    const uint8_t prev = local_cpu_levels_[slot];
    const uint8_t next = (level == 0u)
                             ? 0u
                             : static_cast<uint8_t>(std::clamp<int>(
                                   static_cast<int>(level),
                                   static_cast<int>(sim::kMinCpuLevel),
                                   static_cast<int>(sim::kMaxCpuLevel)));
    local_cpu_levels_[slot] = next;
    if (prev == 0u && next > 0u) {
        cpu_brains_[slot].reset(match_seed_ ^ (0x9E3779B9u * static_cast<uint32_t>(slot + 1u)));
    }
}

uint8_t SessionController::cpu_level(std::size_t slot) const noexcept {
    return (slot < sim::kMaxPlayers) ? local_cpu_levels_[slot] : 0u;
}

namespace {

[[nodiscard]] sim::ActionState action_state_for_move_preview(sim::MoveId move) noexcept {
    if (move == sim::MoveId::Grab) {
        return sim::ActionState::Grab;
    }
    if (move == sim::MoveId::LedgeAttack) {
        return sim::ActionState::LedgeAttack;
    }
    if (move == sim::MoveId::None) {
        return sim::ActionState::Idle;
    }
    return sim::ActionState::Attack;
}

}  // namespace

void SessionController::begin_move_preview(sim::CharacterId ch, sim::MoveId move, uint16_t frame) noexcept {
    begin_anim_preview(ch, action_state_for_move_preview(move), move, frame, true);
}

void SessionController::update_move_preview(sim::CharacterId ch, sim::MoveId move, uint16_t frame) noexcept {
    update_anim_preview(ch, action_state_for_move_preview(move), move, frame, true);
}

void SessionController::begin_anim_preview(
    sim::CharacterId ch,
    sim::ActionState state_kind,
    sim::MoveId move,
    uint16_t frame,
    bool show_dummy) noexcept {
    if (mode_ == SessionMode::OnlineMatch) {
        return;
    }
    if (!move_preview_active_) {
        pre_preview_paused_ = paused_;
        move_preview_active_ = true;
    }
    update_anim_preview(ch, state_kind, move, frame, show_dummy);
}

void SessionController::update_anim_preview(
    sim::CharacterId ch,
    sim::ActionState state_kind,
    sim::MoveId move,
    uint16_t frame,
    bool show_dummy) noexcept {
    if (mode_ == SessionMode::OnlineMatch) {
        return;
    }
    if (static_cast<std::size_t>(ch) < sim::kCharacterCount) {
        preview_char_ = ch;
    }
    preview_state_kind_ = state_kind;
    if (static_cast<std::size_t>(move) < sim::kMoveCount) {
        preview_move_ = move;
    }
    preview_frame_ = frame;
    preview_show_dummy_ = show_dummy;
    if (move_preview_active_) {
        rebuild_move_preview_state();
    }
}

void SessionController::end_move_preview() noexcept {
    if (move_preview_active_) {
        move_preview_active_ = false;
        paused_ = pre_preview_paused_;
    }
}

void SessionController::notify_anim_bank_changed() {
    rules_.anim_bank = anim_bank_.get();
    if (move_preview_active_) {
        rebuild_move_preview_state();
    }
    truncate_history_if_scrubbed();
    if (rollback_cfg_.enabled) {
        bank_active_peer_stats();
        rebuild_rollback_peers();
    }
}

void SessionController::set_anim_bank(const sim::AnimBank& bank) {
    *anim_bank_ = bank;
    for (auto& co : anim_bank_->characters) {
        for (auto& ms : co.moves) {
            if (ms.has_override != 0u) {
                sim::sanitize_anim_clip(ms.clip);
            }
        }
        for (auto& ss : co.states) {
            if (ss.has_override != 0u) {
                sim::sanitize_anim_clip(ss.clip);
            }
        }
    }
    notify_anim_bank_changed();
}

void SessionController::set_character_move_anim(sim::CharacterId cid, sim::MoveId mid, const sim::AnimClip& clip) {
    const std::size_t cidx = static_cast<std::size_t>(cid);
    const std::size_t midx = static_cast<std::size_t>(mid);
    if (cidx >= sim::kCharacterCount || midx >= sim::kMoveCount || mid == sim::MoveId::None) {
        return;
    }
    auto& slot = anim_bank_->characters[cidx].moves[midx];
    slot.has_override = 1u;
    slot.clip = clip;
    sim::sanitize_anim_clip(slot.clip);
    notify_anim_bank_changed();
}

void SessionController::clear_character_move_anim(sim::CharacterId cid, sim::MoveId mid) {
    const std::size_t cidx = static_cast<std::size_t>(cid);
    const std::size_t midx = static_cast<std::size_t>(mid);
    if (cidx >= sim::kCharacterCount || midx >= sim::kMoveCount) {
        return;
    }
    anim_bank_->characters[cidx].moves[midx] = sim::AnimClipSlot{};
    notify_anim_bank_changed();
}

void SessionController::set_character_state_anim(
    sim::CharacterId cid,
    sim::EditableAnimState st,
    const sim::AnimClip& clip) {
    const std::size_t cidx = static_cast<std::size_t>(cid);
    const std::size_t sidx = static_cast<std::size_t>(st);
    if (cidx >= sim::kCharacterCount || sidx >= sim::kEditableAnimStateCount) {
        return;
    }
    auto& slot = anim_bank_->characters[cidx].states[sidx];
    slot.has_override = 1u;
    slot.clip = clip;
    sim::sanitize_anim_clip(slot.clip);
    notify_anim_bank_changed();
}

void SessionController::clear_character_state_anim(sim::CharacterId cid, sim::EditableAnimState st) {
    const std::size_t cidx = static_cast<std::size_t>(cid);
    const std::size_t sidx = static_cast<std::size_t>(st);
    if (cidx >= sim::kCharacterCount || sidx >= sim::kEditableAnimStateCount) {
        return;
    }
    anim_bank_->characters[cidx].states[sidx] = sim::AnimClipSlot{};
    notify_anim_bank_changed();
}

void SessionController::clone_character_anims(sim::CharacterId src, sim::CharacterId dst) {
    const std::size_t sidx = static_cast<std::size_t>(src);
    const std::size_t didx = static_cast<std::size_t>(dst);
    if (sidx >= sim::kCharacterCount || didx >= sim::kCharacterCount || sidx == didx) {
        return;
    }
    anim_bank_->characters[didx] = anim_bank_->characters[sidx];
    notify_anim_bank_changed();
}

void SessionController::rebuild_move_preview_state() noexcept {
    std::array<sim::CharacterId, sim::kMaxPlayers> preview_roster = active_roster_;
    preview_roster[0] = preview_char_;
    preview_state_ = sim::init_game_state(
        match_seed_, 2u, preview_roster, 0u, active_stage_, rules_, false, sim::ItemsMode::Off);

    const sim::StageDef& st = rules_.stage(active_stage_);
    const sim::Vec2 p1_pos = sim::sample_stage_spawn_pos(st, 0u, 2u);
    sim::Vec2 p2_pos = sim::sample_stage_spawn_pos(st, 1u, 2u);
    const sim::Fixed32 melee_dx = sim::Fixed32::from_ratio(22, 10);
    const uint8_t sc = sim::effective_solid_count(st);
    for (uint8_t s = 0u; s < sc; ++s) {
        const sim::SolidBlockDef blk = sim::effective_solid(st, s);
        if (p1_pos.x >= blk.x_min && p1_pos.x <= blk.x_max &&
            sim::abs(p1_pos.y - sim::sample_solid_top_y(blk, p1_pos.x)) <= sim::Fixed32::from_ratio(20, 100)) {
            const sim::Fixed32 margin = sim::Fixed32::from_ratio(80, 100);
            const sim::Fixed32 cand_r = p1_pos.x + melee_dx;
            const sim::Fixed32 cand_l = p1_pos.x - melee_dx;
            if (cand_r <= blk.x_max - margin) {
                const sim::Fixed32 cy = sim::sample_solid_top_y(blk, cand_r);
                if (!sim::is_point_inside_lava(st, cand_r, cy)) {
                    p2_pos = sim::Vec2{cand_r, cy};
                }
            } else if (cand_l >= blk.x_min + margin) {
                const sim::Fixed32 cy = sim::sample_solid_top_y(blk, cand_l);
                if (!sim::is_point_inside_lava(st, cand_l, cy)) {
                    p2_pos = sim::Vec2{cand_l, cy};
                }
            }
            break;
        }
    }

    const bool is_move_state =
        preview_state_kind_ == sim::ActionState::Attack ||
        preview_state_kind_ == sim::ActionState::Grab ||
        preview_state_kind_ == sim::ActionState::LedgeAttack;
    const sim::MoveDef& mdef = rules_.move(preview_char_, preview_move_);

    const int8_t p0_face = (p2_pos.x >= p1_pos.x) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
    sim::FighterState& p0 = preview_state_.fighters[0];
    p0.pos = p1_pos;
    p0.vel = sim::Vec2::zero();
    p0.knockback_vel = sim::Vec2::zero();
    p0.facing = p0_face;
    p0.action_state = preview_state_kind_;
    p0.active_move_id = is_move_state ? static_cast<uint16_t>(preview_move_) : 0u;
    const bool airborne_state =
        preview_state_kind_ == sim::ActionState::Jump ||
        preview_state_kind_ == sim::ActionState::Fall ||
        preview_state_kind_ == sim::ActionState::AirDodge ||
        (is_move_state && mdef.is_aerial != 0u);
    p0.grounded = airborne_state ? 0u : 1u;
    p0.state_frame = (is_move_state && mdef.total_frames > 0u)
        ? std::min<uint16_t>(preview_frame_, mdef.total_frames)
        : preview_frame_;

    sim::FighterState& p1 = preview_state_.fighters[1];
    if (preview_show_dummy_) {
        p1.pos = p2_pos;
        p1.vel = sim::Vec2::zero();
        p1.knockback_vel = sim::Vec2::zero();
        p1.facing = static_cast<int8_t>(-p0_face);
        p1.grounded = 1u;
        p1.active = 1u;
        p1.action_state = sim::ActionState::Idle;
        p1.state_frame = 0u;
        p1.active_move_id = 0u;
    } else {
        p1.active = 0u;
        p1.action_state = sim::ActionState::Inactive;
    }
}

void SessionController::reset_dummy(std::size_t dummy_slot, sim::Fixed32 reset_damage) {
    if (mode_ == SessionMode::OnlineMatch || dummy_slot >= sim::kMaxPlayers ||
        dummy_slot >= static_cast<std::size_t>(player_count_)) {
        return;
    }

    truncate_history_if_scrubbed();

    sim::release_ledge(current_state_, dummy_slot);
    sim::release_grab_pair(current_state_, dummy_slot, rules_);
    sim::clear_fighter_held_item_on_ko(current_state_, dummy_slot);

    sim::FighterState& f = current_state_.fighters[dummy_slot];
    const sim::CharacterDef& def = sim::effective_character_def(f, rules_);
    const sim::StageDef& st = rules_.stage(static_cast<sim::StageId>(current_state_.stage.stage_id));
    const sim::Fixed32 clamped_dmg = sim::clamp(reset_damage, sim::Fixed32::zero(), sim::Fixed32::from_int(999));

    const sim::Fixed32 deck_mid = (st.floor_x_min + st.floor_x_max) / sim::Fixed32::from_int(2);
    f.pos = sim::sample_stage_spawn_pos(st, dummy_slot, player_count_);
    f.vel = sim::Vec2::zero();
    f.knockback_vel = sim::Vec2::zero();
    f.damage = clamped_dmg;
    f.shield_hp = sim::kShieldMaxHp;
    f.prev_input = sim::PlayerInput{};
    f.state_frame = 0u;
    f.hitlag_frames = 0u;
    f.hitstun_frames = 0u;
    f.invuln_frames = 0u;
    f.ledge_cooldown = 0u;
    f.active_move_id = 0u;
    f.shieldstun_frames = 0u;
    f.grab_timer = 0u;
    f.action_state = sim::ActionState::Idle;
    f.facing = (f.pos.x <= deck_mid) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
    f.jumps_remaining = def.max_jumps;
    f.grounded = 1u;
    f.active = 1u;
    f.grabbed_ledge = -1;
    f.hit_targets_mask = 0u;
    f.grab_partner = -1;
    f.drop_through_timer = 0u;
    f.fast_falling = 0u;
    f.flick_tap_x = 0u;
    f.flick_tap_y = 0u;
    f.helpless = 0u;
    f.tech_window = 0u;
    f.special_charge = 0u;
    f.release_charge = 0u;
    f.copied_character = -1;
    f.special_flags = 0u;

    dummy_driver_.reset();
    dummy_calm_frames_ = 0u;

    if (history_count_ > 0u) {
        (*history_)[(history_start_ + history_cursor_) % kRewindCapacity] = current_state_;
    }

    if (rollback_cfg_.enabled) {
        bank_active_peer_stats();
        rebuild_rollback_peers();
    }
}

void SessionController::truncate_history_if_scrubbed() noexcept {
    if (scrubbed_since_step_ && history_count_ > 0u) {
        history_count_ = history_cursor_ + 1u;
        scrubbed_since_step_ = false;
        dummy_driver_.reset();
    }
}

void SessionController::set_rules(const sim::SimRules& rules) {
    if (mode_ == SessionMode::OnlineMatch) {
        return;
    }
    rules_ = rules;
    rules_.anim_bank = anim_bank_.get();
    if (move_preview_active_) {
        rebuild_move_preview_state();
    }
    truncate_history_if_scrubbed();
    if (rollback_cfg_.enabled) {
        bank_active_peer_stats();
        rebuild_rollback_peers();
    }
}

void SessionController::set_rollback_config(const RollbackSimConfig& cfg) {
    RollbackSimConfig clamped = cfg;
    if (clamped.ping_rtt_ms > 240u) {
        clamped.ping_rtt_ms = 240u;
    }
    if (clamped.jitter_ms > 40u) {
        clamped.jitter_ms = 40u;
    }
    if (clamped.packet_drop_percent > 100u) {
        clamped.packet_drop_percent = 100u;
    }
    if (clamped.input_delay > 4u) {
        clamped.input_delay = 4u;
    }

    const bool was_enabled = rollback_cfg_.enabled;
    const uint32_t old_delay = rollback_cfg_.input_delay;
    rollback_cfg_ = clamped;

    if (!rollback_cfg_.enabled) {
        if (was_enabled) {
            bank_active_peer_stats();
            destroy_rollback_peers();
        }
        return;
    }

    // Live latency/jitter/drop changes mutate LoopbackNetwork directly without rebuilding peers.
    if (was_enabled && network_ != nullptr && peers_[0] != nullptr &&
        old_delay == rollback_cfg_.input_delay) {
        network_->set_one_way_latency_ms(rollback_cfg_.ping_rtt_ms / 2u);
        network_->set_jitter_ms(rollback_cfg_.jitter_ms);
        network_->set_packet_drop_percent(rollback_cfg_.packet_drop_percent);
        return;
    }

    if (was_enabled) {
        bank_active_peer_stats();
    }
    truncate_history_if_scrubbed();
    rebuild_rollback_peers();
}

void SessionController::trigger_rollback_spike(uint32_t hold_ticks) {
    if (network_ != nullptr) {
        network_->trigger_spike(hold_ticks);
    }
}

void SessionController::clear_rollback_stats() {
    accumulated_stats_ = net::RollbackStats{};
    truncate_history_if_scrubbed();
    if (rollback_cfg_.enabled) {
        rebuild_rollback_peers();
    }
}

void SessionController::set_paused(bool paused) noexcept {
    if (mode_ == SessionMode::OnlineMatch) {
        paused_ = false;
        return;
    }
    paused_ = paused;
}

void SessionController::reset_match_result_tracking() noexcept {
    match_result_ = MatchResult{};
    match_result_.player_count = player_count_;
    prev_eval_active_.fill(0u);
    for (uint8_t i = 0u; i < player_count_ && i < sim::kMaxPlayers; ++i) {
        prev_eval_active_[i] = current_state_.fighters[i].active;
    }
    last_evaluated_confirmed_frame_ = current_state_.frame;
}

void SessionController::evaluate_match_result_on_state(const sim::GameState& st) noexcept {
    if (match_result_.match_over || starting_stocks_ == 0u || player_count_ < 2u) {
        return;
    }

    uint8_t alive_count = 0u;
    uint8_t last_alive_slot = net::kDrawWinnerSlot;
    for (uint8_t i = 0u; i < player_count_ && i < sim::kMaxPlayers; ++i) {
        const uint8_t act = st.fighters[i].active;
        if (prev_eval_active_[i] != 0u && act == 0u && match_result_.elimination_frame[i] == 0u) {
            match_result_.elimination_frame[i] = std::max<uint32_t>(1u, st.frame);
        }
        prev_eval_active_[i] = act;
        if (act != 0u) {
            ++alive_count;
            last_alive_slot = i;
        }
    }

    if (alive_count <= 1u) {
        match_result_.match_over = true;
        match_result_.dismissed = false;
        match_result_.player_count = player_count_;
        match_result_.final_frame = st.frame;
        match_result_.final_checksum = sim::checksum(st);
        match_result_.winner_slot = (alive_count == 1u) ? last_alive_slot : net::kDrawWinnerSlot;

        for (uint8_t i = 0u; i < player_count_ && i < sim::kMaxPlayers; ++i) {
            match_result_.remaining_stocks[i] = st.fighters[i].stocks;
            match_result_.final_damage_pct[i] = static_cast<float>(st.fighters[i].damage.raw) / 65536.0f;
            match_result_.characters[i] = st.fighters[i].character_id;
            match_result_.kos[i] = st.fighters[i].kos;
            match_result_.falls[i] = st.fighters[i].falls;
            match_result_.self_destructs[i] = st.fighters[i].self_destructs;
            match_result_.damage_dealt_x10[i] = st.fighters[i].damage_dealt_x10;
            match_result_.damage_taken_x10[i] = st.fighters[i].damage_taken_x10;
            match_result_.peak_damage_x10[i] = st.fighters[i].peak_damage_x10;
            if (st.fighters[i].active == 0u && match_result_.elimination_frame[i] == 0u) {
                match_result_.elimination_frame[i] = std::max<uint32_t>(1u, st.frame);
            }
        }
        match_result_.ko_log = st.ko_log;
        match_result_.ko_log_count = std::min<uint8_t>(
            st.ko_log_count, static_cast<uint8_t>(sim::kMaxKoEvents));

        // Compute deterministic 1st..Nth placement:
        // Alive fighters rank 1st; eliminated fighters rank by descending elimination_frame (ties share rank).
        for (uint8_t i = 0u; i < player_count_ && i < sim::kMaxPlayers; ++i) {
            uint8_t better = 0u;
            const bool i_alive = (st.fighters[i].active != 0u);
            for (uint8_t j = 0u; j < player_count_ && j < sim::kMaxPlayers; ++j) {
                if (i == j) {
                    continue;
                }
                const bool j_alive = (st.fighters[j].active != 0u);
                if (j_alive && !i_alive) {
                    ++better;
                } else if (!j_alive && !i_alive &&
                           match_result_.elimination_frame[j] > match_result_.elimination_frame[i]) {
                    ++better;
                }
            }
            match_result_.placement[i] = static_cast<uint8_t>(1u + better);
        }
    }
}

void SessionController::evaluate_online_confirmed_results() noexcept {
    if (online_peer_ == nullptr || match_result_.match_over) {
        return;
    }
    const uint32_t synced_f = online_peer_->last_synced_state_frame();
    if (synced_f <= last_evaluated_confirmed_frame_) {
        return;
    }
    // Scan every newly confirmed frame sequentially so burst UDP delivery yields identical
    // final_frame, final_checksum, and KO placement ordering across all 6 peers.
    uint32_t start_f = last_evaluated_confirmed_frame_ + 1u;
    if (synced_f >= static_cast<uint32_t>(net::kSnapshotBufferSize) &&
        start_f + static_cast<uint32_t>(net::kSnapshotBufferSize) <= synced_f) {
        start_f = synced_f - static_cast<uint32_t>(net::kSnapshotBufferSize) + 1u;
    }
    for (uint32_t f = start_f; f <= synced_f; ++f) {
        const sim::GameState* st = online_peer_->confirmed_state(f);
        if (st != nullptr) {
            evaluate_match_result_on_state(*st);
            last_evaluated_confirmed_frame_ = f;
            if (match_result_.match_over) {
                break;
            }
        }
    }
}

void SessionController::start_online_match(const OnlineMatchParams& params, net::ITransport* transport) {
    if (mode_ == SessionMode::OnlineMatch) {
        end_online_match();
    }
    move_preview_active_ = false;
    pre_preview_paused_ = false;
    paused_ = false;
    scrubbed_since_step_ = false;
    destroy_rollback_peers();
    accumulated_stats_ = net::RollbackStats{};

    if (params.use_default_rules) {
        saved_studio_rules_ = std::make_unique<sim::SimRules>(rules_);
        rules_ = sim::default_rules();
        rules_.anim_bank = nullptr;
    } else {
        saved_studio_rules_.reset();
    }

    mode_ = SessionMode::OnlineMatch;
    player_count_ = static_cast<uint8_t>(
        std::clamp<int>(static_cast<int>(params.player_count), 2, static_cast<int>(sim::kMaxPlayers)));
    online_local_slot_ = static_cast<uint8_t>(
        std::min<int>(static_cast<int>(params.local_slot), static_cast<int>(player_count_) - 1));
    starting_stocks_ = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(params.starting_stocks), 1, 9));
    active_stage_ = (static_cast<std::size_t>(params.stage) < sim::kStageCount) ? params.stage : sim::StageId::Arena;
    active_roster_ = params.roster;
    match_seed_ = (params.seed != 0u) ? params.seed : 0xED6ECA5Eu;

    current_state_ = sim::init_game_state(
        match_seed_, player_count_, active_roster_, starting_stocks_, active_stage_, rules_,
        params.hazards_enabled, params.items_mode, params.ultimates_enabled, params.countdown_frames);

    history_start_ = 0u;
    history_count_ = 0u;
    history_cursor_ = 0u;
    push_history(current_state_);
    reset_match_result_tracking();

    net::RollbackConfig rcfg{};
    rcfg.player_count = player_count_;
    rcfg.local_player = online_local_slot_;
    rcfg.input_delay = std::clamp<uint32_t>(params.input_delay, 1u, 4u);
    rcfg.max_rollback = net::kMaxRollbackFrames;
    online_peer_ = std::make_unique<net::RollbackSession>(current_state_, rcfg, transport, &rules_);
}

void SessionController::end_online_match() {
    if (online_peer_ != nullptr) {
        merge_rollback_stats(accumulated_stats_, online_peer_->stats());
        online_peer_.reset();
    }
    if (saved_studio_rules_ != nullptr) {
        rules_ = *saved_studio_rules_;
        rules_.anim_bank = anim_bank_.get();
        saved_studio_rules_.reset();
    }
    if (mode_ == SessionMode::OnlineMatch) {
        mode_ = SessionMode::TrainingLab;
        player_count_ = 2u;
        starting_stocks_ = 0u;
        current_state_ = sim::init_game_state(
            0xED6ECA5Eu, player_count_, active_roster_, starting_stocks_, active_stage_, rules_,
            hazards_enabled_, items_mode_, ultimates_enabled_, 0u);
        history_start_ = 0u;
        history_count_ = 0u;
        history_cursor_ = 0u;
        push_history(current_state_);
        reset_match_result_tracking();
        if (rollback_cfg_.enabled) {
            rebuild_rollback_peers();
        }
    }
}

void SessionController::poll_online_network() {
    if (mode_ != SessionMode::OnlineMatch || online_peer_ == nullptr) {
        return;
    }
    online_peer_->poll_and_resimulate();
    current_state_ = online_peer_->state();
    evaluate_online_confirmed_results();
}

net::StepStatus SessionController::advance_online_tick(const sim::PlayerInput& local_input) {
    if (mode_ != SessionMode::OnlineMatch || online_peer_ == nullptr) {
        return net::StepStatus::Advanced;
    }
    if (match_result_.match_over) {
        online_peer_->send_keepalive();
        online_peer_->poll_and_resimulate();
        return net::StepStatus::Advanced;
    }
    const net::StepStatus status = online_peer_->advance_frame(local_input);
    current_state_ = online_peer_->state();
    evaluate_online_confirmed_results();
    return status;
}

int32_t SessionController::online_frame_advantage() const noexcept {
    if (mode_ != SessionMode::OnlineMatch || online_peer_ == nullptr) {
        return 0;
    }
    return online_peer_->symmetric_frame_advantage();
}

const sim::GameState& SessionController::latest_confirmed_state() const noexcept {
    if (mode_ == SessionMode::OnlineMatch && online_peer_ != nullptr) {
        const sim::GameState* confirmed =
            online_peer_->confirmed_state(online_peer_->last_synced_state_frame());
        if (confirmed != nullptr) {
            return *confirmed;
        }
    }
    return current_state_;
}

uint32_t SessionController::latest_online_confirmed_frame() const noexcept {
    return (mode_ == SessionMode::OnlineMatch && online_peer_ != nullptr)
               ? online_peer_->last_synced_state_frame()
               : 0u;
}

const sim::GameState* SessionController::online_confirmed_state(uint32_t state_frame) const noexcept {
    return (mode_ == SessionMode::OnlineMatch && online_peer_ != nullptr)
               ? online_peer_->confirmed_state(state_frame)
               : nullptr;
}

net::RollbackStats SessionController::rollback_stats() const noexcept {
    net::RollbackStats out = accumulated_stats_;
    if (online_peer_ != nullptr) {
        merge_rollback_stats(out, online_peer_->stats());
    } else if (peers_[0] != nullptr) {
        merge_rollback_stats(out, peers_[0]->stats());
    }
    return out;
}

void SessionController::push_history(const sim::GameState& st) noexcept {
    if (history_count_ > 0u && history_cursor_ + 1u < history_count_) {
        history_count_ = history_cursor_ + 1u;
    }
    if (history_count_ < kRewindCapacity) {
        (*history_)[(history_start_ + history_count_) % kRewindCapacity] = st;
        ++history_count_;
        history_cursor_ = history_count_ - 1u;
    } else {
        (*history_)[history_start_] = st;
        history_start_ = (history_start_ + 1u) % kRewindCapacity;
        history_cursor_ = kRewindCapacity - 1u;
    }
}

const sim::GameState& SessionController::history_at(std::size_t offset) const noexcept {
    return (*history_)[(history_start_ + offset) % kRewindCapacity];
}

void SessionController::bank_active_peer_stats() noexcept {
    if (peers_[0] != nullptr) {
        merge_rollback_stats(accumulated_stats_, peers_[0]->stats());
    }
}

void SessionController::destroy_rollback_peers() noexcept {
    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        peers_[i].reset();
        transports_[i].reset();
    }
    network_.reset();
}

void SessionController::rebuild_rollback_peers() {
    destroy_rollback_peers();
    if (!rollback_cfg_.enabled) {
        return;
    }
    ++peer_rebuild_count_;

    net::NetworkSimConfig ncfg{};
    ncfg.seed = match_seed_ ^ (rollback_seed_counter_++ * 0x9E3779B9u);
    ncfg.one_way_latency_ms = rollback_cfg_.ping_rtt_ms / 2u;
    ncfg.jitter_ms = rollback_cfg_.jitter_ms;
    ncfg.packet_drop_percent = rollback_cfg_.packet_drop_percent;

    network_ = std::make_unique<net::LoopbackNetwork>(player_count_, ncfg);
    for (uint8_t p = 0u; p < player_count_; ++p) {
        transports_[p] = std::make_unique<net::LoopbackPeerTransport>(*network_, p);
        net::RollbackConfig rcfg{};
        rcfg.player_count = player_count_;
        rcfg.local_player = p;
        rcfg.input_delay = rollback_cfg_.input_delay;
        rcfg.max_rollback = net::kMaxRollbackFrames;
        peers_[p] = std::make_unique<net::RollbackSession>(
            current_state_, rcfg, transports_[p].get(), &rules_);
    }
}

void SessionController::step_forward_internal(
    const sim::FrameInputs& live_inputs,
    const DummyConfig& dummy_cfg,
    std::size_t dummy_slot,
    bool suppress_cpu) {
    if (scrubbed_since_step_) {
        truncate_history_if_scrubbed();
        if (rollback_cfg_.enabled) {
            bank_active_peer_stats();
            rebuild_rollback_peers();
        }
    }

    sim::FrameInputs inputs = live_inputs;

    auto compute_lab_dummy_input = [&](const sim::GameState& st) -> sim::PlayerInput {
        if (dummy_cfg.behavior != DummyBehavior::CpuFight) {
            lab_cpu_was_in_hitlag_ = false;
            return dummy_driver_.compute_input(st, dummy_slot, dummy_cfg, rules_);
        }
        if (suppress_cpu) {
            lab_cpu_was_in_hitlag_ = false;
            return sim::PlayerInput{};
        }
        const uint8_t lv = static_cast<uint8_t>(std::clamp(
            dummy_cfg.cpu_level,
            static_cast<int>(sim::kMinCpuLevel),
            static_cast<int>(sim::kMaxCpuLevel)));
        sim::PlayerInput ci = cpu_brains_[dummy_slot].compute_input(st, dummy_slot, lv, rules_);
        const sim::FighterState& df = st.fighters[dummy_slot];
        if (df.action_state == sim::ActionState::Hitlag) {
            const bool first_hl = !lab_cpu_was_in_hitlag_;
            lab_cpu_was_in_hitlag_ = true;
            if (dummy_cfg.di_mode != DummyDIMode::Neutral) {
                if (first_hl) {
                    ci.stick_x = 0;
                    ci.stick_y = 0;
                } else {
                    apply_dummy_di_stick(ci, df, dummy_cfg.di_mode);
                }
            }
        } else {
            lab_cpu_was_in_hitlag_ = false;
            if (df.action_state == sim::ActionState::Hitstun &&
                dummy_cfg.di_mode != DummyDIMode::Neutral) {
                apply_dummy_di_stick(ci, df, dummy_cfg.di_mode);
            }
        }
        return ci;
    };

    if (!rollback_cfg_.enabled) {
        if (mode_ == SessionMode::TrainingLab && dummy_slot < static_cast<std::size_t>(player_count_)) {
            inputs.players[dummy_slot] = compute_lab_dummy_input(current_state_);
        } else if (mode_ == SessionMode::LocalVersus) {
            for (std::size_t p = 0u; p < static_cast<std::size_t>(player_count_) && p < sim::kMaxPlayers; ++p) {
                if (local_cpu_levels_[p] > 0u) {
                    inputs.players[p] = suppress_cpu
                                            ? sim::PlayerInput{}
                                            : cpu_brains_[p].compute_input(current_state_, p, local_cpu_levels_[p], rules_);
                }
            }
        }
        sim::step_frame(current_state_, inputs, rules_);

        // Apply local Training Lab damage overrides (suspended during Rollback Stress Mode).
        if (mode_ == SessionMode::TrainingLab &&
            dummy_slot < static_cast<std::size_t>(player_count_) &&
            current_state_.fighters[dummy_slot].active != 0u) {
            sim::FighterState& df = current_state_.fighters[dummy_slot];
            const int pct = std::clamp(dummy_cfg.reset_damage_percent, 0, 999);
            const sim::Fixed32 target_dmg = sim::Fixed32::from_int(pct);

            if (dummy_cfg.damage_mode == DummyDamageMode::Locked) {
                df.damage = target_dmg;
                dummy_calm_frames_ = 0u;
            } else if (dummy_cfg.damage_mode == DummyDamageMode::AutoReset) {
                const bool in_combo =
                    df.action_state == sim::ActionState::Hitlag ||
                    df.action_state == sim::ActionState::Hitstun ||
                    df.action_state == sim::ActionState::Grabbed ||
                    df.action_state == sim::ActionState::Swallowed ||
                    df.action_state == sim::ActionState::SpitStar;
                if (in_combo) {
                    dummy_calm_frames_ = 0u;
                } else {
                    ++dummy_calm_frames_;
                    if (dummy_calm_frames_ >= 45u) {
                        df.damage = target_dmg;
                        dummy_calm_frames_ = 0u;
                    }
                }
            } else {
                dummy_calm_frames_ = 0u;
            }
        }

        push_history(current_state_);
        if (mode_ == SessionMode::LocalVersus) {
            evaluate_match_result_on_state(current_state_);
        }
        return;
    }

    // Rollback Stress Mode: step all N real RollbackSession peers over LoopbackNetwork.
    if (network_ == nullptr || peers_[0] == nullptr) {
        rebuild_rollback_peers();
    }

    if (mode_ == SessionMode::TrainingLab &&
        dummy_slot < static_cast<std::size_t>(player_count_) &&
        peers_[dummy_slot] != nullptr) {
        inputs.players[dummy_slot] = compute_lab_dummy_input(peers_[dummy_slot]->state());
    } else if (mode_ == SessionMode::LocalVersus) {
        for (std::size_t p = 0u; p < static_cast<std::size_t>(player_count_) && p < sim::kMaxPlayers; ++p) {
            if (local_cpu_levels_[p] > 0u && peers_[p] != nullptr) {
                inputs.players[p] = suppress_cpu
                                        ? sim::PlayerInput{}
                                        : cpu_brains_[p].compute_input(peers_[p]->state(), p, local_cpu_levels_[p], rules_);
            }
        }
    }

    for (uint8_t p = 0u; p < player_count_; ++p) {
        if (peers_[p] != nullptr) {
            (void)peers_[p]->advance_frame(inputs.players[p]);
        }
    }
    network_->advance_network_tick();
    for (uint8_t p = 0u; p < player_count_; ++p) {
        if (peers_[p] != nullptr) {
            peers_[p]->poll_and_resimulate();
        }
    }

    const uint32_t prev_frame = current_state_.frame;
    current_state_ = peers_[0]->state();
    if (history_count_ == 0u || current_state_.frame != prev_frame) {
        push_history(current_state_);
        if (mode_ == SessionMode::LocalVersus) {
            evaluate_match_result_on_state(current_state_);
        }
    }
}

bool SessionController::step_one_frame(
    const sim::FrameInputs& live_inputs,
    const DummyConfig& dummy_cfg,
    std::size_t dummy_slot,
    bool suppress_cpu) {
    if (move_preview_active_ || mode_ == SessionMode::OnlineMatch) {
        return false;
    }
    // If paused and viewing historical frames behind head, stepping forward walks history first
    // so scrubbing back and stepping +1f replays recorded frames cleanly; at head, steps live!
    if (history_count_ > 0u && history_cursor_ + 1u < history_count_) {
        ++history_cursor_;
        current_state_ = history_at(history_cursor_);
        scrubbed_since_step_ = (history_cursor_ + 1u < history_count_);
        return true;
    }
    step_forward_internal(live_inputs, dummy_cfg, dummy_slot, suppress_cpu);
    return true;
}

bool SessionController::step_back_one_frame() noexcept {
    if (move_preview_active_ || mode_ == SessionMode::OnlineMatch || history_count_ <= 1u || history_cursor_ == 0u) {
        return false;
    }
    --history_cursor_;
    current_state_ = history_at(history_cursor_);
    scrubbed_since_step_ = true;
    return true;
}

bool SessionController::scrub_to_offset(std::size_t offset_from_oldest) noexcept {
    if (move_preview_active_ || mode_ == SessionMode::OnlineMatch || history_count_ == 0u || offset_from_oldest >= history_count_) {
        return false;
    }
    history_cursor_ = offset_from_oldest;
    current_state_ = history_at(history_cursor_);
    scrubbed_since_step_ = (history_cursor_ + 1u < history_count_);
    return true;
}

void SessionController::advance_live_tick(
    const sim::FrameInputs& live_inputs,
    const DummyConfig& dummy_cfg,
    std::size_t dummy_slot,
    bool suppress_cpu) {
    if (paused_ || move_preview_active_) {
        return;
    }
    step_forward_internal(live_inputs, dummy_cfg, dummy_slot, suppress_cpu);
}

}  // namespace edgecase::app
