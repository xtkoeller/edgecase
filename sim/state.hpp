#pragma once

#include "sim/character.hpp"
#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/rng.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace edgecase::sim {

inline constexpr uint32_t kTickRateHz = 60u;
inline constexpr std::size_t kMaxProjectiles = 16;
inline constexpr std::size_t kMaxLedges = 4;
inline constexpr Fixed32 kShieldMaxHp = Fixed32::from_int(50);

enum class ActionState : uint8_t {
    Inactive = 0,
    Idle = 1,
    Run = 2,
    Jump = 3,
    Fall = 4,
    Attack = 5,
    Hitlag = 6,
    Hitstun = 7,
    LedgeHang = 8,
    Respawn = 9,
    LedgeClimb = 10,
    LedgeAttack = 11,
    LedgeRoll = 12,
    LedgeDrop = 13,
    Walk = 14,
    Jumpsquat = 15,
    Crouch = 16,
    Landing = 17,
    Shield = 18,
    ShieldBreak = 19,
    Roll = 20,
    Grab = 21,
    GrabHold = 22,
    Grabbed = 23,
    AirDodge = 24,
    SpotDodge = 25,
    SpecialCharge = 26,
};

inline constexpr uint8_t kSpecialFlagReflector = 0x01u;
inline constexpr uint8_t kSpecialFlagArmor = 0x02u;
inline constexpr uint8_t kSpecialFlagCopyBurst = 0x04u;
inline constexpr uint8_t kSpecialFlagReflectBurst = 0x08u;
inline constexpr uint8_t kSpecialFlagUsingCopy = 0x10u;
inline constexpr uint8_t kSpecialFlagArmorHit = 0x20u;
inline constexpr uint8_t kSpecialFlagCounterStance = 0x40u;
inline constexpr uint8_t kSpecialFlagSpecialBurst = 0x80u;

inline constexpr uint8_t kProjFlagReflected = 0x01u;
inline constexpr uint8_t kProjFlagSeismicWave = 0x02u;
inline constexpr uint8_t kProjFlagSpitStar = 0x04u;
inline constexpr uint8_t kProjFlagCrescentWave = 0x08u;

static_assert(kCharacterCount <= 16u);

struct FighterState {
    Vec2 pos{};
    Vec2 vel{};
    Vec2 knockback_vel{};
    Fixed32 damage{};
    Fixed32 shield_hp{kShieldMaxHp};
    PlayerInput prev_input{};
    uint16_t state_frame{0};
    uint16_t hitlag_frames{0};
    uint16_t hitstun_frames{0};
    uint16_t invuln_frames{0};
    uint16_t ledge_cooldown{0};
    uint16_t active_move_id{0};
    uint16_t shieldstun_frames{0};
    uint16_t grab_timer{0};
    Angle16 special_angle{0};
    CharacterId character_id{CharacterId::Base};
    ActionState action_state{ActionState::Inactive};
    int8_t facing{1};
    uint8_t stocks{0};
    uint8_t jumps_remaining{0};
    uint8_t grounded{0};
    uint8_t active{0};
    int8_t grabbed_ledge{-1};
    uint8_t hit_targets_mask{0};
    int8_t grab_partner{-1};
    uint8_t drop_through_timer{0};
    uint8_t fast_falling{0};
    uint8_t flick_tap_x{0};
    uint8_t flick_tap_y{0};
    uint8_t helpless{0};
    // Bit 7 (0x80): L-cancel active in Landing; bits 0..6 (0x7F): Shield tap window (0..10f).
    uint8_t tech_window{0};
    uint8_t special_charge{0};
    uint8_t release_charge{0};
    int8_t copied_character{-1};
    uint8_t special_flags{0};
    uint8_t special_phase{0};
    uint8_t special_aux{0};

    [[nodiscard]] constexpr bool operator==(const FighterState&) const noexcept = default;
};

static_assert(sizeof(FighterState) == 76);
static_assert(std::is_trivially_copyable_v<FighterState>);
static_assert(std::is_standard_layout_v<FighterState>);
static_assert(std::has_unique_object_representations_v<FighterState>);

struct ProjectileState {
    Vec2 pos{};
    Vec2 vel{};
    uint16_t lifetime_frames{0};
    uint16_t move_id{0};
    int8_t owner{-1};
    int8_t facing{1};
    uint8_t active{0};
    // Bits 0..3: kProjFlag* bits; Bits 4..7: source CharacterId nibble (0..11).
    uint8_t flags{0};

    [[nodiscard]] constexpr bool operator==(const ProjectileState&) const noexcept = default;
};

[[nodiscard]] constexpr uint8_t make_proj_flags(CharacterId src_cid, uint8_t low_bits) noexcept {
    const uint8_t hi = static_cast<uint8_t>((static_cast<uint8_t>(src_cid) & 0x0Fu) << 4u);
    return static_cast<uint8_t>(hi | (low_bits & 0x0Fu));
}

[[nodiscard]] constexpr CharacterId proj_source_char(const ProjectileState& p) noexcept {
    const uint8_t raw = static_cast<uint8_t>((p.flags >> 4u) & 0x0Fu);
    return (raw < static_cast<uint8_t>(kCharacterCount))
               ? static_cast<CharacterId>(raw)
               : CharacterId::Base;
}

[[nodiscard]] constexpr bool proj_is_reflected(const ProjectileState& p) noexcept {
    return (p.flags & kProjFlagReflected) != 0u;
}

[[nodiscard]] constexpr bool proj_is_seismic(const ProjectileState& p) noexcept {
    return (p.flags & kProjFlagSeismicWave) != 0u;
}

[[nodiscard]] constexpr bool proj_is_spit_star(const ProjectileState& p) noexcept {
    return (p.flags & kProjFlagSpitStar) != 0u;
}

[[nodiscard]] constexpr bool proj_is_crescent(const ProjectileState& p) noexcept {
    return (p.flags & kProjFlagCrescentWave) != 0u;
}

static_assert(sizeof(ProjectileState) == 24);
static_assert(std::is_trivially_copyable_v<ProjectileState>);
static_assert(std::is_standard_layout_v<ProjectileState>);
static_assert(std::has_unique_object_representations_v<ProjectileState>);

struct StageState {
    uint32_t stage_timer{0};
    uint8_t stage_id{0};
    uint8_t hazards_enabled{1};
    std::array<uint8_t, 2> _pad{0, 0};
    std::array<int8_t, kMaxLedges> ledge_occupant{-1, -1, -1, -1};

    [[nodiscard]] constexpr bool operator==(const StageState&) const noexcept = default;
};

static_assert(sizeof(StageState) == 12);
static_assert(std::is_trivially_copyable_v<StageState>);
static_assert(std::is_standard_layout_v<StageState>);
static_assert(std::has_unique_object_representations_v<StageState>);

struct GameState {
    uint32_t frame{0};
    Xorshift32 rng{};
    StageState stage{};
    std::array<FighterState, kMaxPlayers> fighters{};
    std::array<ProjectileState, kMaxProjectiles> projectiles{};
    uint8_t active_player_count{0};
    std::array<uint8_t, 3> _pad{0, 0, 0};

    [[nodiscard]] constexpr bool operator==(const GameState&) const noexcept = default;
};

static_assert(sizeof(GameState) == 864);
static_assert(std::is_trivially_copyable_v<GameState>);
static_assert(std::is_standard_layout_v<GameState>);
static_assert(std::has_unique_object_representations_v<GameState>);

[[nodiscard]] inline uint64_t checksum_state(const GameState& state) noexcept {
    constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
    constexpr uint64_t kFnvPrime = 1099511628211ULL;

    const auto* bytes = reinterpret_cast<const uint8_t*>(&state);
    uint64_t hash = kFnvOffsetBasis;
    for (std::size_t i = 0; i < sizeof(GameState); ++i) {
        hash ^= static_cast<uint64_t>(bytes[i]);
        hash *= kFnvPrime;
    }
    return hash;
}

}  // namespace edgecase::sim
