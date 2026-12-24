#include "app/dummy_driver.hpp"

#include "sim/fixed.hpp"
#include "sim/stage.hpp"

namespace edgecase::app {

void apply_dummy_di_stick(
    sim::PlayerInput& out,
    const sim::FighterState& f,
    DummyDIMode mode) noexcept {
    switch (mode) {
        case DummyDIMode::TowardCenter:
            out.stick_x = (f.pos.x > sim::Fixed32::zero()) ? static_cast<int8_t>(-127)
                                                           : static_cast<int8_t>(127);
            break;
        case DummyDIMode::AwayFromCenter:
            out.stick_x = (f.pos.x >= sim::Fixed32::zero()) ? static_cast<int8_t>(127)
                                                            : static_cast<int8_t>(-127);
            break;
        case DummyDIMode::Up:
            out.stick_y = static_cast<int8_t>(127);
            break;
        case DummyDIMode::Down:
            out.stick_y = static_cast<int8_t>(-127);
            break;
        case DummyDIMode::Neutral:
        default:
            break;
    }
}

sim::PlayerInput DummyDriver::compute_input(
    const sim::GameState& state,
    std::size_t slot,
    const DummyConfig& cfg,
    const sim::SimRules& rules) noexcept {
    sim::PlayerInput out{};
    if (slot >= sim::kMaxPlayers) {
        return out;
    }
    const sim::FighterState& f = state.fighters[slot];
    if (f.active == 0u) {
        was_in_hitlag_ = false;
        last_seen_frame_ = state.frame;
        return out;
    }

    const bool contiguous = (last_seen_frame_ != 0xFFFFFFFFu) && (state.frame == last_seen_frame_ + 1u);
    if (!contiguous) {
        was_in_hitlag_ = false;
    }
    last_seen_frame_ = state.frame;

    // During Hitlag: emit 1 neutral entry tick, then snap to DI direction on subsequent Hitlag ticks
    // so both Hitlag SDI (fresh tap edge) and Trajectory DI (held on Hitlag exit) trigger cleanly.
    if (f.action_state == sim::ActionState::Hitlag) {
        const bool first_hitlag_tick = !was_in_hitlag_;
        was_in_hitlag_ = true;
        if (!first_hitlag_tick && cfg.di_mode != DummyDIMode::Neutral) {
            apply_dummy_di_stick(out, f, cfg.di_mode);
        }
        return out;
    }
    was_in_hitlag_ = false;

    if (f.action_state == sim::ActionState::Hitstun) {
        if (cfg.di_mode != DummyDIMode::Neutral) {
            apply_dummy_di_stick(out, f, cfg.di_mode);
        }
        return out;
    }

    const sim::StageDef& stage = rules.stage(static_cast<sim::StageId>(state.stage.stage_id));
    const bool grounded_neutral =
        f.action_state == sim::ActionState::Idle ||
        f.action_state == sim::ActionState::Walk ||
        f.action_state == sim::ActionState::Run ||
        f.action_state == sim::ActionState::Crouch;

    switch (cfg.behavior) {
        case DummyBehavior::Stand:
            break;

        case DummyBehavior::Crouch:
            out.stick_y = static_cast<int8_t>(-127);
            break;

        case DummyBehavior::FullHop:
            if (f.action_state == sim::ActionState::Jumpsquat) {
                out.buttons = sim::InputButton::Jump;
            } else if (grounded_neutral && (state.frame % 50u) < 6u) {
                out.buttons = sim::InputButton::Jump;
            }
            break;

        case DummyBehavior::ShortHop:
            if (grounded_neutral && !f.prev_input.has_button(sim::InputButton::Jump) &&
                (state.frame % 45u) == 0u) {
                out.buttons = sim::InputButton::Jump;
            }
            break;

        case DummyBehavior::Shield:
            out.buttons = sim::InputButton::Shield;
            break;

        case DummyBehavior::JabSpam:
            if (grounded_neutral && !f.prev_input.has_button(sim::InputButton::Attack) &&
                (state.frame % 24u) == 0u) {
                out.buttons = sim::InputButton::Attack;
            }
            break;

        case DummyBehavior::UpSpecialRecover: {
            if (f.action_state == sim::ActionState::LedgeHang) {
                out.stick_x = static_cast<int8_t>(f.facing > 0 ? 127 : -127);
                break;
            }
            const uint8_t sc = sim::effective_solid_count(stage);
            bool over_any_solid = false;
            sim::Fixed32 lowest_top_y = sim::Fixed32::max_val();
            for (uint8_t s = 0u; s < sc; ++s) {
                const sim::SolidBlockDef blk = sim::effective_solid(stage, s);
                const sim::Fixed32 blk_min_top = sim::min(blk.top_y_left, blk.top_y_right);
                if (blk_min_top < lowest_top_y) {
                    lowest_top_y = blk_min_top;
                }
                if (f.pos.x >= blk.x_min && f.pos.x <= blk.x_max) {
                    const sim::Fixed32 surf_y = sim::sample_solid_top_y(blk, f.pos.x);
                    if (f.pos.y >= surf_y - sim::Fixed32::from_ratio(25, 100)) {
                        over_any_solid = true;
                    }
                }
            }
            if (lowest_top_y == sim::Fixed32::max_val()) {
                lowest_top_y = stage.floor_y;
            }
            const bool off_stage = !over_any_solid || f.pos.y < lowest_top_y;
            if (f.grounded == 0u && off_stage) {
                out.stick_x = (f.pos.x > sim::Fixed32::zero()) ? static_cast<int8_t>(-127)
                                                               : static_cast<int8_t>(127);
                if (f.jumps_remaining > 0u && f.vel.y <= sim::Fixed32::zero() &&
                    !f.prev_input.has_button(sim::InputButton::Jump)) {
                    out.buttons = sim::InputButton::Jump;
                } else if (f.jumps_remaining == 0u && f.helpless == 0u &&
                           (f.pos.y < lowest_top_y || (!over_any_solid && f.pos.y < stage.floor_y)) &&
                           !f.prev_input.has_button(sim::InputButton::Special)) {
                    out.stick_y = static_cast<int8_t>(127);
                    out.buttons = sim::InputButton::Special;
                }
            }
            break;
        }

        case DummyBehavior::CpuFight:
            break;
    }

    return out;
}

}  // namespace edgecase::app
