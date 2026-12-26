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
inline constexpr std::size_t kMaxItems = 6;
inline constexpr std::size_t kMaxLedges = 4;
inline constexpr Fixed32 kShieldMaxHp = Fixed32::from_int(50);

enum class ItemsMode : uint8_t {
    Off = 0,
    Low = 1,
    Med = 2,
    High = 3,
};
inline constexpr uint8_t kItemsModeCount = 4u;

enum class ItemKind : uint8_t {
    None = 0,
    DataCrate = 1,
    PrismBlade = 2,
    ArcBlaster = 3,
    PulseMine = 4,
    VoidBomb = 5,
    MendCore = 6,
    OverclockShard = 7,
    SingularityCore = 8,
};
inline constexpr std::size_t kItemKindCount = 9u;

enum class ItemPhase : uint8_t {
    Inactive = 0,
    Falling = 1,
    Grounded = 2,
    Held = 3,
    Thrown = 4,
    Armed = 5,
    Exploding = 6,
};

inline constexpr uint8_t kItemFlagPickupGrace = 0x01u;
inline constexpr uint8_t kItemFlagArmedLive = 0x02u;
inline constexpr uint8_t kItemFlagPickupBurst = 0x04u;
inline constexpr uint8_t kItemFlagVolatileCrate = 0x08u;
inline constexpr uint8_t kItemFlagBlastHitsAll = 0x10u;
inline constexpr uint8_t kItemFlagPocketBoosted = 0x20u;

// FighterState::item_flags:
// Low nibble (0x0F): 1-tick presentation pulses cleared at top of step_physics (even during hitlag).
// High nibble (0xF0): persistent held-weapon state synced on pickup/drop/break/KO.
inline constexpr uint8_t kFighterItemFlagMendPulse = 0x01u;
inline constexpr uint8_t kFighterItemFlagOverclockPulse = 0x02u;
inline constexpr uint8_t kFighterItemFlagPickupPulse = 0x04u;
inline constexpr uint8_t kFighterItemFlagThrowPulse = 0x08u;
inline constexpr uint8_t kFighterItemFlagHoldingBlade = 0x10u;
inline constexpr uint8_t kFighterItemPulseMask = 0x0Fu;

// Sentinel move_ids inside ProjectileState (keeps ProjectileState == 24 B untouched).
inline constexpr uint16_t kProjMoveIdArcBolt = 0x8001u;
inline constexpr uint16_t kProjMoveIdChargedBlast = 0x8002u;
inline constexpr uint16_t kProjMoveIdPsiFlash = 0x8003u;
inline constexpr uint16_t kProjMoveIdPsiFire = 0x8004u;
inline constexpr uint16_t kProjMoveIdPsiThunder = 0x8005u;
inline constexpr uint16_t kProjMoveIdUltimate = 0x8006u;
inline constexpr uint16_t kProjMoveIdChargedBlastMid = 0x8007u;
inline constexpr uint16_t kProjMoveIdPsiFirePillar = 0x8008u;
inline constexpr uint16_t kProjMoveIdSlingshot = 0x8009u;
inline constexpr uint16_t kProjMoveIdBowlingCore = 0x800Au;
inline constexpr uint16_t kProjMoveIdDroneRocket = 0x800Bu;
inline constexpr uint16_t kProjMoveIdHoloTreeSeed = 0x800Cu;
inline constexpr uint16_t kProjMoveIdHoloTree = 0x800Du;
inline constexpr uint16_t kProjMoveIdHoloTreeFall = 0x800Eu;
inline constexpr uint16_t kProjMoveIdPocketShot = 0x800Fu;
inline constexpr uint16_t kProjMoveIdHydroStream = 0x8010u;
inline constexpr uint16_t kProjMoveIdBioDisc = 0x8011u;
inline constexpr uint16_t kProjMoveIdSolarBurst = 0x8012u;
inline constexpr uint16_t kProjMoveIdPyroFlame = 0x8013u;
// Melee KO sentinels (last_hit_move_id / KO Feed only; never spawned in ProjectileState pool).
inline constexpr uint16_t kProjMoveIdHydroSlide = 0x8014u;
inline constexpr uint16_t kProjMoveIdHydroSpiral = 0x8015u;
inline constexpr uint16_t kProjMoveIdVineTether = 0x8016u;
inline constexpr uint16_t kProjMoveIdFlareBlitz = 0x8017u;
inline constexpr uint16_t kProjMoveIdPyroAscent = 0x8018u;

inline constexpr uint8_t kFluxoFormHydro = 0u;
inline constexpr uint8_t kFluxoFormBio = 1u;
inline constexpr uint8_t kFluxoFormPyro = 2u;
inline constexpr uint8_t kFluxoFormCount = 3u;
inline constexpr uint8_t kFluxoSwapCooldownTicks = 45u;

inline constexpr std::size_t kMaxKoEvents = 24u;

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
    InhaleCarry = 27,
    Swallowed = 28,
    SpitStar = 29,
    StrongCharge = 30,
    Ultimate = 31,
    KoDelay = 32,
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
inline constexpr uint8_t kProjFlagSlingshotBack = 0x02u;
inline constexpr uint8_t kProjFlagRocketRidden = 0x02u;
inline constexpr uint8_t kProjFlagTreeChipped = 0x02u;
inline constexpr uint8_t kProjFlagHydroCharged = 0x02u;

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
    uint16_t overclock_frames{0};
    uint16_t overdrive_meter{0u};
    uint16_t ko_respawn_delay{0u};
    uint16_t last_hit_timer{0u};
    uint16_t last_hit_move_id{0u};
    uint16_t damage_dealt_x10{0u};
    uint16_t damage_taken_x10{0u};
    uint16_t peak_damage_x10{0u};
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
    int8_t held_item{-1};
    uint8_t item_flags{0};
    int8_t last_hit_by{-1};
    uint8_t kos{0u};
    uint8_t falls{0u};
    uint8_t self_destructs{0u};
    uint8_t weapon_holstered{0u};
    uint8_t strong_charge{0u};

    [[nodiscard]] constexpr bool operator==(const FighterState&) const noexcept = default;
};

static_assert(sizeof(FighterState) == 100);
static_assert(std::is_trivially_copyable_v<FighterState>);
static_assert(std::is_standard_layout_v<FighterState>);
static_assert(std::has_unique_object_representations_v<FighterState>);

// Fluxo form (bits 0..1) and swap cooldown (bits 2..7, ticked every 2nd sim frame -> 45 ticks = 90f)
// packed inside FighterState::weapon_holstered with zero struct growth.
[[nodiscard]] constexpr uint8_t fluxo_form(const FighterState& f) noexcept {
    const uint8_t raw = static_cast<uint8_t>(f.weapon_holstered & 0x03u);
    return (raw < kFluxoFormCount) ? raw : kFluxoFormHydro;
}

[[nodiscard]] constexpr uint8_t fluxo_swap_cd(const FighterState& f) noexcept {
    return static_cast<uint8_t>((f.weapon_holstered >> 2u) & 0x3Fu);
}

[[nodiscard]] constexpr uint8_t make_fluxo_state(uint8_t form, uint8_t cd) noexcept {
    const uint8_t sat_cd = (cd > 63u) ? 63u : cd;
    return static_cast<uint8_t>(((form < kFluxoFormCount ? form : kFluxoFormHydro) & 0x03u) |
                                (sat_cd << 2u));
}

struct ProjectileState {
    Vec2 pos{};
    Vec2 vel{};
    uint16_t lifetime_frames{0};
    uint16_t move_id{0};
    int8_t owner{-1};
    int8_t facing{1};
    uint8_t active{0};
    // Bits 0..3: kProjFlag* (or Civic/Fluxo sentinel sub-flags); Bits 4..7: source CharacterId nibble (0..14).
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

[[nodiscard]] constexpr bool is_civic_proj_sentinel(uint16_t move_id) noexcept {
    return move_id >= kProjMoveIdSlingshot && move_id <= kProjMoveIdPocketShot;
}

[[nodiscard]] constexpr bool is_fluxo_proj_sentinel(uint16_t move_id) noexcept {
    return move_id >= kProjMoveIdHydroStream && move_id <= kProjMoveIdPyroFlame;
}

[[nodiscard]] constexpr bool proj_hydro_is_charged(const ProjectileState& p) noexcept {
    return p.move_id == kProjMoveIdHydroStream && (p.flags & kProjFlagHydroCharged) != 0u;
}

[[nodiscard]] constexpr bool proj_is_reflected(const ProjectileState& p) noexcept {
    return (p.flags & kProjFlagReflected) != 0u;
}

[[nodiscard]] constexpr bool proj_is_seismic(const ProjectileState& p) noexcept {
    return !is_civic_proj_sentinel(p.move_id) && !is_fluxo_proj_sentinel(p.move_id) &&
           (p.flags & kProjFlagSeismicWave) != 0u;
}

[[nodiscard]] constexpr bool proj_is_spit_star(const ProjectileState& p) noexcept {
    return !is_civic_proj_sentinel(p.move_id) && !is_fluxo_proj_sentinel(p.move_id) &&
           (p.flags & kProjFlagSpitStar) != 0u;
}

[[nodiscard]] constexpr bool proj_is_crescent(const ProjectileState& p) noexcept {
    return !is_civic_proj_sentinel(p.move_id) && !is_fluxo_proj_sentinel(p.move_id) &&
           (p.flags & kProjFlagCrescentWave) != 0u;
}

[[nodiscard]] constexpr bool proj_rocket_is_ridden(const ProjectileState& p) noexcept {
    return p.move_id == kProjMoveIdDroneRocket && (p.flags & kProjFlagRocketRidden) != 0u;
}

[[nodiscard]] constexpr bool proj_tree_is_chipped(const ProjectileState& p) noexcept {
    return p.move_id == kProjMoveIdHoloTree && (p.flags & kProjFlagTreeChipped) != 0u;
}

[[nodiscard]] constexpr uint8_t proj_pocket_class(const ProjectileState& p) noexcept {
    return static_cast<uint8_t>((p.flags >> 1u) & 0x07u);
}

[[nodiscard]] constexpr uint8_t proj_bowling_charge_tier(const ProjectileState& p) noexcept {
    return static_cast<uint8_t>((p.flags >> 1u) & 0x07u);
}

[[nodiscard]] constexpr uint8_t proj_tree_hit_mask(const ProjectileState& p) noexcept {
    if (p.move_id != kProjMoveIdHoloTree && p.move_id != kProjMoveIdHoloTreeFall) {
        return 0u;
    }
    return static_cast<uint8_t>(p.vel.y.raw & 0x3F);
}

constexpr void proj_tree_mark_hit(ProjectileState& p, uint8_t victim_idx) noexcept {
    if ((p.move_id == kProjMoveIdHoloTree || p.move_id == kProjMoveIdHoloTreeFall) &&
        victim_idx < 6u) {
        p.vel.y.raw |= static_cast<int32_t>(1u << victim_idx);
        p.vel.x = Fixed32::zero();
    }
}

[[nodiscard]] constexpr bool proj_is_arc_bolt(const ProjectileState& p) noexcept {
    return p.move_id == kProjMoveIdArcBolt;
}

[[nodiscard]] constexpr bool proj_is_charged_blast(const ProjectileState& p) noexcept {
    return p.move_id == kProjMoveIdChargedBlast || p.move_id == kProjMoveIdChargedBlastMid;
}

static_assert(sizeof(ProjectileState) == 24);
static_assert(std::is_trivially_copyable_v<ProjectileState>);
static_assert(std::is_standard_layout_v<ProjectileState>);
static_assert(std::has_unique_object_representations_v<ProjectileState>);

struct ItemState {
    Vec2 pos{};
    Vec2 vel{};
    uint16_t timer{0};
    uint16_t aux{0};
    Angle16 spin_angle{0};
    ItemKind kind{ItemKind::None};
    ItemPhase phase{ItemPhase::Inactive};
    int8_t owner{-1};
    int8_t facing{1};
    uint8_t hit_targets_mask{0};
    uint8_t flags{0};

    [[nodiscard]] constexpr bool operator==(const ItemState&) const noexcept = default;
};

static_assert(sizeof(ItemState) == 28);
static_assert(std::is_trivially_copyable_v<ItemState>);
static_assert(std::is_standard_layout_v<ItemState>);
static_assert(std::has_unique_object_representations_v<ItemState>);

struct StageState {
    uint32_t stage_timer{0};
    uint16_t item_spawn_timer{0};
    uint8_t stage_id{0};
    uint8_t hazards_enabled{1};
    uint8_t items_mode{0};
    uint8_t ultimates_enabled{1u};
    uint8_t countdown_frames{0u};
    uint8_t super_flash_frames{0u};
    std::array<int8_t, kMaxLedges> ledge_occupant{-1, -1, -1, -1};

    [[nodiscard]] constexpr bool operator==(const StageState&) const noexcept = default;
};

static_assert(sizeof(StageState) == 16);
static_assert(std::is_trivially_copyable_v<StageState>);
static_assert(std::is_standard_layout_v<StageState>);
static_assert(std::has_unique_object_representations_v<StageState>);

// blast_zone: 0=Bottom, 1=Left, 2=Right, 3=Top; flags & 0x01u: SD.
struct KoEvent {
    uint32_t frame{0};
    uint16_t move_id{0};
    uint16_t victim_damage_x10{0};
    int8_t killer_slot{-1};
    uint8_t victim_slot{0};
    uint8_t blast_zone{0};
    uint8_t flags{0};

    [[nodiscard]] constexpr bool operator==(const KoEvent&) const noexcept = default;
};

static_assert(sizeof(KoEvent) == 12);
static_assert(std::is_trivially_copyable_v<KoEvent>);
static_assert(std::is_standard_layout_v<KoEvent>);
static_assert(std::has_unique_object_representations_v<KoEvent>);

struct GameState {
    uint32_t frame{0};
    Xorshift32 rng{};
    StageState stage{};
    std::array<FighterState, kMaxPlayers> fighters{};
    std::array<ProjectileState, kMaxProjectiles> projectiles{};
    std::array<ItemState, kMaxItems> items{};
    std::array<KoEvent, kMaxKoEvents> ko_log{};
    uint8_t active_player_count{0};
    uint8_t ko_log_count{0u};
    std::array<uint8_t, 2> _pad{0, 0};

    [[nodiscard]] constexpr bool operator==(const GameState&) const noexcept = default;
};

static_assert(sizeof(GameState) == 1468);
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
