#include "app/rumble.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace edgecase::app {

namespace {

[[nodiscard]] float fixed_to_float(sim::Fixed32 f) noexcept {
    return static_cast<float>(f.raw) / 65536.0f;
}

void merge_pulse(RumblePulse& dst, RumblePulse src) noexcept {
    dst.low_freq = std::max(dst.low_freq, src.low_freq);
    dst.high_freq = std::max(dst.high_freq, src.high_freq);
    dst.duration_ms = std::max(dst.duration_ms, src.duration_ms);
}

}  // namespace

RumbleFrameEvents compute_rumble_pulses(
    const sim::GameState& prev,
    const sim::GameState& curr,
    const sim::SimRules& rules,
    SessionMode mode,
    uint8_t local_online_slot,
    bool rumble_enabled) noexcept {
    (void)rules;
    RumbleFrameEvents out{};
    if (!rumble_enabled ||
        curr.stage.stage_id != prev.stage.stage_id ||
        curr.frame == 0u ||
        curr.frame < prev.frame) {
        return out;
    }

    std::array<bool, sim::kMaxPlayers> is_defender{};
    float max_melee_confirm_strength = 0.0f;

    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& pf = prev.fighters[i];
        const sim::FighterState& cf = curr.fighters[i];

        const bool ko_triggered =
            (pf.active != 0u && cf.active == 0u) ||
            (pf.active != 0u && cf.stocks < pf.stocks) ||
            (cf.action_state == sim::ActionState::Respawn && pf.action_state != sim::ActionState::Respawn);
        if (ko_triggered) {
            merge_pulse(out.pulses[i], RumblePulse{54000u, 24000u, 175u});
            is_defender[i] = true;
            continue;
        }

        if (cf.active == 0u || cf.action_state == sim::ActionState::Inactive) {
            continue;
        }

        if (cf.action_state == sim::ActionState::ShieldBreak &&
            pf.action_state != sim::ActionState::ShieldBreak) {
            merge_pulse(out.pulses[i], RumblePulse{36000u, 42000u, 140u});
            is_defender[i] = true;
            max_melee_confirm_strength = std::max(max_melee_confirm_strength, 0.72f);
        }

        if ((cf.special_flags & sim::kSpecialFlagSpecialBurst) != 0u) {
            merge_pulse(out.pulses[i], RumblePulse{22000u, 28000u, 85u});
        }

        // Pass 6.3 item pickup / throw / consumable pulses
        if ((cf.item_flags & sim::kFighterItemFlagOverclockPulse) != 0u) {
            merge_pulse(out.pulses[i], RumblePulse{16000u, 28000u, 90u});
        } else if ((cf.item_flags & (sim::kFighterItemFlagPickupPulse | sim::kFighterItemFlagMendPulse)) != 0u) {
            merge_pulse(out.pulses[i], RumblePulse{10000u, 22000u, 65u});
        }
        if ((cf.item_flags & sim::kFighterItemFlagThrowPulse) != 0u) {
            merge_pulse(out.pulses[i], RumblePulse{12000u, 18000u, 55u});
        }

        if (pf.active != 0u && cf.damage > pf.damage) {
            const float dmg_delta = fixed_to_float(cf.damage - pf.damage);
            const float kbx = fixed_to_float(cf.knockback_vel.x);
            const float kby = fixed_to_float(cf.knockback_vel.y);
            const float kb_mag = std::hypot(kbx, kby);
            if (dmg_delta >= 3.0f || kb_mag >= 0.45f) {
                const float s = std::clamp((dmg_delta - 2.5f) / 18.0f + kb_mag * 0.35f, 0.15f, 1.0f);
                const uint16_t low = static_cast<uint16_t>(std::lround(18000.0f + s * 28000.0f));
                const uint16_t high = static_cast<uint16_t>(std::lround(14000.0f + s * 16000.0f));
                const uint32_t dur = static_cast<uint32_t>(std::lround(75.0f + s * 60.0f));
                merge_pulse(out.pulses[i], RumblePulse{low, high, dur});
                is_defender[i] = true;
                max_melee_confirm_strength = std::max(max_melee_confirm_strength, s);
            }
        }
    }

    // Melee attacker hit-confirm tap: sim/combat.cpp increments attacker hitlag_frames
    // while keeping the attacker in Attack/LedgeAttack (never ActionState::Hitlag).
    // Tuned above Xbox motor spin-up floor so jabs, tilts, aerials, and strongs all feel crisp.
    if (max_melee_confirm_strength > 0.0f) {
        const uint16_t low = static_cast<uint16_t>(std::lround(16000.0f + max_melee_confirm_strength * 20000.0f));
        const uint16_t high = static_cast<uint16_t>(std::lround(22000.0f + max_melee_confirm_strength * 22000.0f));
        const uint32_t dur = static_cast<uint32_t>(std::lround(75.0f + max_melee_confirm_strength * 40.0f));
        for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
            if (is_defender[i]) {
                continue;
            }
            const sim::FighterState& pf = prev.fighters[i];
            const sim::FighterState& cf = curr.fighters[i];
            if (cf.active == 0u || cf.action_state == sim::ActionState::Inactive) {
                continue;
            }
            const bool is_melee_attack_state =
                (cf.action_state == sim::ActionState::Attack) ||
                (cf.action_state == sim::ActionState::LedgeAttack);
            if (cf.hitlag_frames > pf.hitlag_frames && is_melee_attack_state) {
                merge_pulse(out.pulses[i], RumblePulse{low, high, dur});
            }
        }
    }

    // Pass 6.3 ArcBlaster firing tap on shooter
    for (std::size_t p = 0u; p < sim::kMaxProjectiles; ++p) {
        const sim::ProjectileState& cp = curr.projectiles[p];
        if (cp.active != 0u && prev.projectiles[p].active == 0u && sim::proj_is_arc_bolt(cp)) {
            if (cp.owner >= 0 && cp.owner < static_cast<int8_t>(sim::kMaxPlayers)) {
                merge_pulse(out.pulses[static_cast<std::size_t>(cp.owner)], RumblePulse{10000u, 24000u, 55u});
            }
        }
    }

    // Pass 6.3 Item explosion arena-wide rumble (filtered to local slot in OnlineMatch below)
    RumblePulse blast_pulse{};
    for (std::size_t s = 0u; s < sim::kMaxItems; ++s) {
        const sim::ItemState& ci = curr.items[s];
        const sim::ItemState& pi = prev.items[s];
        if (ci.kind == sim::ItemKind::None ||
            ci.phase != sim::ItemPhase::Exploding ||
            pi.phase == sim::ItemPhase::Exploding) {
            continue;
        }
        if (ci.kind == sim::ItemKind::VoidBomb) {
            merge_pulse(blast_pulse, RumblePulse{48000u, 32000u, 160u});
        } else if (ci.kind == sim::ItemKind::PulseMine) {
            merge_pulse(blast_pulse, RumblePulse{36000u, 28000u, 125u});
        } else if (ci.kind == sim::ItemKind::SingularityCore) {
            merge_pulse(blast_pulse, RumblePulse{40000u, 36000u, 145u});
        } else if (ci.kind == sim::ItemKind::DataCrate && (ci.flags & sim::kItemFlagVolatileCrate) != 0u) {
            merge_pulse(blast_pulse, RumblePulse{34000u, 26000u, 115u});
        }
    }
    if (blast_pulse.duration_ms > 0u) {
        for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
            if (curr.fighters[i].active != 0u && curr.fighters[i].action_state != sim::ActionState::Inactive) {
                merge_pulse(out.pulses[i], blast_pulse);
            }
        }
    }

    if (mode == SessionMode::OnlineMatch) {
        const std::size_t keep = static_cast<std::size_t>(local_online_slot);
        for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
            if (i != keep) {
                out.pulses[i] = RumblePulse{};
            }
        }
    }

    return out;
}

}  // namespace edgecase::app
