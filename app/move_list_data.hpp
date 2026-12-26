#pragma once

#include "app/controls_config.hpp"
#include "app/renderer.hpp"
#include "sim/character.hpp"
#include "sim/moves.hpp"
#include "sim/stage.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace edgecase::app {

struct FighterProfileMeta {
    sim::CharacterId id{sim::CharacterId::Base};
    const char* name{""};
    const char* archetype{""};
    const char* blurb{""};
    std::array<float, 3> accent_rgb{0.96f, 0.52f, 0.16f};
};

struct StageProfileMeta {
    sim::StageId id{sim::StageId::Arena};
    const char* name{""};
    const char* hazard_badge{""};
    const char* blurb{""};
};

enum class MoveListCategory : uint8_t {
    Normals = 0,
    Aerials = 1,
    Strongs = 2,
    Specials = 3,
    Throws = 4,
    Ultimate = 5,
};

struct MoveListEntry {
    MoveListCategory category{MoveListCategory::Normals};
    std::string name{};
    std::string input_combo{};
    std::string tip{};
};

struct MoveListColumnSplit {
    std::vector<MoveListEntry> left_specials_and_ult{};
    std::vector<MoveListEntry> right_normals_strongs_aerials{};
};

[[nodiscard]] inline MoveListColumnSplit split_move_list_two_columns(
    const std::vector<MoveListEntry>& all) {
    MoveListColumnSplit split{};
    split.left_specials_and_ult.reserve(8u);
    split.right_normals_strongs_aerials.reserve(all.size());
    for (const MoveListEntry& e : all) {
        if (e.category == MoveListCategory::Specials ||
            e.category == MoveListCategory::Ultimate) {
            split.left_specials_and_ult.push_back(e);
        } else {
            split.right_normals_strongs_aerials.push_back(e);
        }
    }
    return split;
}

[[nodiscard]] inline const FighterProfileMeta& fighter_profile_meta(sim::CharacterId cid) noexcept {
    static const std::array<FighterProfileMeta, sim::kBuiltInCharacterCount> kBuiltIn = [] {
        auto make = [](sim::CharacterId id, const char* name, const char* archetype, const char* blurb) {
            const auto acc = character_signature_accent(id);
            return FighterProfileMeta{id, name, archetype, blurb, {acc[0], acc[1], acc[2]}};
        };
        return std::array<FighterProfileMeta, sim::kBuiltInCharacterCount>{{
            make(sim::CharacterId::Base, "Vanguard", "ALL-ROUNDER",
                 "Balanced blade-striker with a chargeable, holsterable blaster and timed counter."),
            make(sim::CharacterId::Striker, "Striker", "RUSHDOWN",
                 "Fastfall combo brawler wielding a fierce charge punch, grapple leap, and dive kick."),
            make(sim::CharacterId::Blitz, "Blitz", "TECH BLASTER",
                 "Lightning-fast glass cannon with rapid-charge shots, deflector shield, and aimable thruster."),
            make(sim::CharacterId::Zephyr, "Zephyr", "AERIAL FLOATY",
                 "Five-jump acrobat who copies foes' neutral specials and drops armored monolith slams."),
            make(sim::CharacterId::Titan, "Titan", "HEAVY GRAPPLER",
                 "High-weight juggernaut packing armored windup blows, spinning lariat, and tremor slams."),
            make(sim::CharacterId::Quake, "Quake", "ARMORED SIEGE",
                 "Fortress sentinel firing ground shockwaves with armored rises and anchor shock rings."),
            make(sim::CharacterId::Esper, "Esper", "PSYCHIC PRODIGY",
                 "Agile psionic striker steering Psi Flash orbs, igniting fire pillars, and absorbing energy."),
            make(sim::CharacterId::Civic, "Civic", "URBAN ARCHITECT",
                 "Trap zoner who pockets attacks and items, rides Drone Rockets, lifts on Hover-Balloons, and fells a Holo-Tree."),
            make(sim::CharacterId::Fluxo, "Fluxo", "PRISM EXO-SHIFTER",
                 "3-stance exo-shifter (Hydro speedster, Bio whip-zoner, Pyro 3-jump heavy) cycling via Phase Shift or KO."),
        }};
    }();
    static const FighterProfileMeta kCustomFallback = [] {
        const auto acc = character_signature_accent(sim::CharacterId::Custom1);
        return FighterProfileMeta{
            sim::CharacterId::Custom1,
            "Custom Fighter",
            "CUSTOM SLOT",
            "User-authored fighter moveset and proportions loaded from disk.",
            {acc[0], acc[1], acc[2]},
        };
    }();

    const std::size_t idx = static_cast<std::size_t>(cid);
    if (idx < kBuiltIn.size()) {
        return kBuiltIn[idx];
    }
    return kCustomFallback;
}

[[nodiscard]] inline const StageProfileMeta& stage_profile_meta(sim::StageId sid) noexcept {
    static constexpr std::array<StageProfileMeta, 8> kBuiltIn = {{
        {sim::StageId::Arena, "Arena", "COMPETITIVE",
         "Symmetric three-platform forge deck built for crisp neutral footsies."},
        {sim::StageId::Dreamscape, "Dreamscape", "HIGH CEILING",
         "Wide sky sanctuary with generous blast zones and elevated top platform."},
        {sim::StageId::FinalGrid, "Final Grid", "FLAT DECK",
         "Clean single-deck horizon with zero platforms for pure ground control."},
        {sim::StageId::Spire, "Obsidian Citadel", "MULTI-TIER",
         "Sloped castle battlements over an enclosed stone cavern with open outer terraces."},
        {sim::StageId::StarshipCruiser, "Starship Cruiser", "THRUSTER BLAST",
         "Dual hull decks with a dorsal fin cliff and telegraphed aft plasma exhaust."},
        {sim::StageId::NeonOverpass, "Neon Overpass", "TRAFFIC HAZARD",
         "Sloped expressway ramps crossed by telegraphed hover-transit fly-bys."},
        {sim::StageId::CalderaForge, "Caldera Forge", "LAVA ERUPTION",
         "Twin basalt islands split by a molten trench and erupting magma geyser."},
        {sim::StageId::CascadeGorge, "Cascade Gorge", "WATERFALL CURRENT",
         "Stepped canyon cliffs with four ledges and a pulling central waterfall."},
    }};
    static constexpr StageProfileMeta kCustomFallback{
        sim::StageId::Custom1,
        "Custom Stage",
        "CUSTOM",
        "User-authored stage geometry loaded from local content data.",
    };

    const std::size_t idx = static_cast<std::size_t>(sid);
    if (idx < kBuiltIn.size()) {
        return kBuiltIn[idx];
    }
    return kCustomFallback;
}

[[nodiscard]] inline const char* ultimate_display_name(sim::CharacterId cid) noexcept {
    switch (cid) {
        case sim::CharacterId::Base: return "Aegis Hyperbeam";
        case sim::CharacterId::Striker: return "Crimson Overdrive";
        case sim::CharacterId::Blitz: return "Orbital Laser Volley";
        case sim::CharacterId::Zephyr: return "Supernova Star Cannon";
        case sim::CharacterId::Titan: return "Colossus Tremor";
        case sim::CharacterId::Quake: return "Tectonic Spire Barrage";
        case sim::CharacterId::Esper: return "Astral Comet Storm";
        case sim::CharacterId::Civic: return "Tower Blitz";
        case sim::CharacterId::Fluxo: return "Tri-Core Convergence";
        default: return "Aegis Hyperbeam";
    }
}

[[nodiscard]] inline const char* move_id_display_name(
    uint16_t move_id,
    sim::CharacterId killer_cid) noexcept {
    switch (move_id) {
        case sim::kProjMoveIdUltimate: return ultimate_display_name(killer_cid);
        case sim::kProjMoveIdChargedBlast: return "Charged Plasma Blast";
        case sim::kProjMoveIdChargedBlastMid: return "Overcharged Blast";
        case sim::kProjMoveIdArcBolt: return "Arc Bolt";
        case sim::kProjMoveIdPsiFlash: return "Psi Flash";
        case sim::kProjMoveIdPsiFire: return "Psi Burn";
        case sim::kProjMoveIdPsiFirePillar: return "Psi Burn Pillar";
        case sim::kProjMoveIdPsiThunder: return "Psi Rocket";
        case sim::kProjMoveIdSlingshot: return "Holo-Slingshot";
        case sim::kProjMoveIdBowlingCore: return "Gravity Bowling Core";
        case sim::kProjMoveIdDroneRocket: return "Drone Rocket";
        case sim::kProjMoveIdHoloTreeSeed: return "Holo-Tree Seed";
        case sim::kProjMoveIdHoloTree: return "Holo-Tree Sprout";
        case sim::kProjMoveIdHoloTreeFall: return "Timber! Holo-Tree";
        case sim::kProjMoveIdPocketShot: return "Pocket Vault";
        case sim::kProjMoveIdHydroStream: return "Hydro Stream";
        case sim::kProjMoveIdBioDisc: return "Bio Razor Disc";
        case sim::kProjMoveIdSolarBurst: return "Solar Burst";
        case sim::kProjMoveIdPyroFlame: return "Pyro Flame";
        case sim::kProjMoveIdHydroSlide: return "Hydro Slide";
        case sim::kProjMoveIdHydroSpiral: return "Hydro Spiral";
        case sim::kProjMoveIdVineTether: return "Vine Tether";
        case sim::kProjMoveIdFlareBlitz: return "Flare Blitz";
        case sim::kProjMoveIdPyroAscent: return "Pyro Ascent";
        default: break;
    }

    if (move_id >= static_cast<uint16_t>(sim::MoveId::Count)) {
        return "Special Strike";
    }
    switch (static_cast<sim::MoveId>(move_id)) {
        case sim::MoveId::Jab: return "Jab";
        case sim::MoveId::ForwardTilt: return "Forward Tilt";
        case sim::MoveId::UpTilt: return "Up Tilt";
        case sim::MoveId::DownTilt: return "Down Tilt";
        case sim::MoveId::DashAttack: return "Dash Attack";
        case sim::MoveId::ForwardStrong: return "Forward Strong";
        case sim::MoveId::UpStrong: return "Up Strong";
        case sim::MoveId::DownStrong: return "Down Strong";
        case sim::MoveId::NeutralAir: return "Neutral Air";
        case sim::MoveId::ForwardAir: return "Forward Air";
        case sim::MoveId::BackAir: return "Back Air";
        case sim::MoveId::UpAir: return "Up Air";
        case sim::MoveId::DownAir: return "Down Air";
        case sim::MoveId::LedgeAttack: return "Ledge Attack";
        case sim::MoveId::Grab: return "Grab";
        case sim::MoveId::ForwardThrow: return "Forward Throw";
        case sim::MoveId::BackThrow: return "Back Throw";
        case sim::MoveId::UpThrow: return "Up Throw";
        case sim::MoveId::DownThrow: return "Down Throw";
        case sim::MoveId::NeutralSpecial:
            switch (killer_cid) {
                case sim::CharacterId::Base: return "Aegis Blaster";
                case sim::CharacterId::Striker: return "Power Punch";
                case sim::CharacterId::Blitz: return "Rapid Blaster";
                case sim::CharacterId::Zephyr: return "Inhale Spit";
                case sim::CharacterId::Titan: return "Megaton Charge";
                case sim::CharacterId::Quake: return "Seismic Shot";
                case sim::CharacterId::Esper: return "Psi Flash";
                case sim::CharacterId::Civic: return "Pocket Vault";
                case sim::CharacterId::Fluxo: return "Tri-Elemental Burst";
                default: return "Neutral Special";
            }
        case sim::MoveId::NeutralSpecialProjectile:
            if (killer_cid == sim::CharacterId::Quake) return "Seismic Wave";
            if (killer_cid == sim::CharacterId::Zephyr) return "Spit Star";
            return "Plasma Bolt";
        case sim::MoveId::SideSpecial:
            switch (killer_cid) {
                case sim::CharacterId::Base: return "Aegis Dash";
                case sim::CharacterId::Striker: return "Crimson Rush";
                case sim::CharacterId::Blitz: return "Vector Dash";
                case sim::CharacterId::Zephyr: return "Hammer Swing";
                case sim::CharacterId::Titan: return "Heavy Headbutt";
                case sim::CharacterId::Quake: return "Shoulder Ram";
                case sim::CharacterId::Esper: return "Psi Burn";
                case sim::CharacterId::Civic: return "Drone Rocket";
                case sim::CharacterId::Fluxo: return "Stance Rush / Disc";
                default: return "Side Special";
            }
        case sim::MoveId::UpSpecial:
            switch (killer_cid) {
                case sim::CharacterId::Base: return "Aegis Spiral";
                case sim::CharacterId::Striker: return "Crimson Grapple";
                case sim::CharacterId::Blitz: return "Vector Thruster";
                case sim::CharacterId::Zephyr: return "Crescent Arc";
                case sim::CharacterId::Titan: return "Cyclone Lariat";
                case sim::CharacterId::Quake: return "Bastion Launch";
                case sim::CharacterId::Esper: return "Psi Rocket";
                case sim::CharacterId::Civic: return "Balloon Lift";
                case sim::CharacterId::Fluxo: return "Stance Recovery";
                default: return "Up Special";
            }
        case sim::MoveId::DownSpecial:
            switch (killer_cid) {
                case sim::CharacterId::Base: return "Aegis Counter";
                case sim::CharacterId::Striker: return "Apex Dive";
                case sim::CharacterId::Blitz: return "Hex Reflector";
                case sim::CharacterId::Zephyr: return "Monolith Drop";
                case sim::CharacterId::Titan: return "Tremor Slam";
                case sim::CharacterId::Quake: return "Citadel Anchor";
                case sim::CharacterId::Esper: return "Psi Magnet";
                case sim::CharacterId::Civic: return "Holo-Tree";
                case sim::CharacterId::Fluxo: return "Phase Shift";
                default: return "Down Special";
            }
        case sim::MoveId::None:
        case sim::MoveId::Count:
        default:
            return "Blast Zone";
    }
}

[[nodiscard]] inline std::vector<MoveListEntry> get_fighter_move_list(
    sim::CharacterId cid,
    const ControlsConfig& cfg,
    std::size_t slot,
    bool is_gamepad) {
    const std::size_t safe_slot = (slot < sim::kMaxPlayers) ? slot : 0u;
    const PlayerControlProfile& prof = cfg.profiles[safe_slot];

    const std::string atk = is_gamepad
                                ? gamepad_mask_compact_label(prof.gamepad.attack_mask)
                                : std::string(key_code_name(prof.keyboard.attack));
    const std::string spc = is_gamepad
                                ? gamepad_mask_compact_label(prof.gamepad.special_mask)
                                : std::string(key_code_name(prof.keyboard.special));
    const std::string shd = is_gamepad
                                ? gamepad_mask_compact_label(prof.gamepad.shield_mask)
                                : std::string(key_code_name(prof.keyboard.shield));
    const std::string grb = is_gamepad
                                ? gamepad_mask_compact_label(prof.gamepad.grab_mask)
                                : std::string(key_code_name(prof.keyboard.grab));
    const std::string jmp = is_gamepad
                                ? gamepad_mask_compact_label(prof.gamepad.jump_mask)
                                : std::string(key_code_name(prof.keyboard.jump));

    const std::string dir_fwd =
        is_gamepad ? std::string("Fwd")
                   : (std::string(key_code_name(prof.keyboard.move_left)) + "/" +
                      std::string(key_code_name(prof.keyboard.move_right)));
    const std::string dir_back = is_gamepad ? std::string("Back") : dir_fwd;
    const std::string dir_up =
        is_gamepad ? std::string("Up") : std::string(key_code_name(prof.keyboard.move_up));
    const std::string dir_down =
        is_gamepad ? std::string("Down") : std::string(key_code_name(prof.keyboard.move_down));

    auto norm_cid = cid;
    if (static_cast<std::size_t>(norm_cid) >= sim::kBuiltInCharacterCount) {
        norm_cid = sim::CharacterId::Base;
    }

    std::vector<MoveListEntry> out;
    out.reserve(24u);

    // ---- Normals (noting ~30% movement fluidity) ----
    out.push_back({MoveListCategory::Normals, "Jab", atk,
                   "Fast neutral starter. Retains ~30% horizontal drift fluidity."});
    out.push_back({MoveListCategory::Normals, "Forward Tilt", dir_fwd + " + " + atk,
                   "Controlled mid-range poke with ~30% step-in fluidity."});
    out.push_back({MoveListCategory::Normals, "Up Tilt", dir_up + " + " + atk,
                   "Quick anti-air juggle starter with ~30% slide fluidity."});
    out.push_back({MoveListCategory::Normals, "Down Tilt", dir_down + " + " + atk,
                   "Low-profile tripping sweep retaining ~30% movement drift."});
    out.push_back({MoveListCategory::Normals, "Dash Attack", "Run + " + atk,
                   "Momentum burst striker to catch landings and dashes."});

    // ---- Aerials (tailored per built-in fighter) ----
    switch (norm_cid) {
        case sim::CharacterId::Striker:
            out.push_back({MoveListCategory::Aerials, "Spin Hook Kick (Nair)", "Air + " + atk,
                           "Fast wrap-around combo extender for rushdown chains."});
            out.push_back({MoveListCategory::Aerials, "Lightning Knee (Fair)", "Air " + dir_fwd + " + " + atk,
                           "Sharp forward launcher great at closing offstage stocks."});
            out.push_back({MoveListCategory::Aerials, "Reverse Heel (Bair)", "Air " + dir_back + " + " + atk,
                           "High-velocity back kick that kills cleanly at ledge."});
            out.push_back({MoveListCategory::Aerials, "Crescent Up-Kick (Uair)", "Air " + dir_up + " + " + atk,
                           "Snappy vertical pop that links out of short hops."});
            out.push_back({MoveListCategory::Aerials, "Stomp Meteor (Dair)", "Air " + dir_down + " + " + atk,
                           "Steep downward spike driving recovering foes into the void."});
            break;
        case sim::CharacterId::Blitz:
            out.push_back({MoveListCategory::Aerials, "Static Spin Kick (Nair)", "Air + " + atk,
                           "Long-lasting horizontal kick for safe approach pressure."});
            out.push_back({MoveListCategory::Aerials, "Triple Snap Kick (Fair)", "Air " + dir_fwd + " + " + atk,
                           "Quick forward poke that sets up fastfall juggles."});
            out.push_back({MoveListCategory::Aerials, "Vector Dropkick (Bair)", "Air " + dir_back + " + " + atk,
                           "Crisp lethal back kick with minimal landing recovery."});
            out.push_back({MoveListCategory::Aerials, "Rising Twin-Kick (Uair)", "Air " + dir_up + " + " + atk,
                           "Reliable vertical finisher to take stocks off the ceiling."});
            out.push_back({MoveListCategory::Aerials, "Drill Heel (Dair)", "Air " + dir_down + " + " + atk,
                           "Rapid downward drill that sends foes tumbling below ledge."});
            break;
        case sim::CharacterId::Zephyr:
            out.push_back({MoveListCategory::Aerials, "Star Twirl (Nair)", "Air + " + atk,
                           "Lingering full-body spin that covers awkward landings."});
            out.push_back({MoveListCategory::Aerials, "Ribbon Kick (Fair)", "Air " + dir_fwd + " + " + atk,
                           "Multi-beat forward carry that ferries foes toward blast zones."});
            out.push_back({MoveListCategory::Aerials, "Arc Dropkick (Bair)", "Air " + dir_back + " + " + atk,
                           "Strong backward burst for spacing with 5 midair jumps."});
            out.push_back({MoveListCategory::Aerials, "Halo Flip (Uair)", "Air " + dir_up + " + " + atk,
                           "Generous overhead arc built for deep vertical juggling."});
            out.push_back({MoveListCategory::Aerials, "Meteor Flurry (Dair)", "Air " + dir_down + " + " + atk,
                           "Downward press that traps foes while controlling float height."});
            break;
        case sim::CharacterId::Titan:
            out.push_back({MoveListCategory::Aerials, "Power Lariat (Nair)", "Air + " + atk,
                           "Wide swinging arm covering both sides in scrambles."});
            out.push_back({MoveListCategory::Aerials, "Boulder Hook (Fair)", "Air " + dir_fwd + " + " + atk,
                           "Crushing forward swing with massive knockback growth."});
            out.push_back({MoveListCategory::Aerials, "Heavy Backhand (Bair)", "Air " + dir_back + " + " + atk,
                           "Devastating horizontal knock-out blow off either ledge."});
            out.push_back({MoveListCategory::Aerials, "Sky Headbutt (Uair)", "Air " + dir_up + " + " + atk,
                           "Broad upward arc that ends high-percentage juggles early."});
            out.push_back({MoveListCategory::Aerials, "Anvil Spike (Dair)", "Air " + dir_down + " + " + atk,
                           "Brutal two-handed dunk that spikes opponents downward."});
            break;
        case sim::CharacterId::Quake:
            out.push_back({MoveListCategory::Aerials, "Aegis Pulse Spin (Nair)", "Air + " + atk,
                           "Armored-feel aerial pulse pushing flankers off stage."});
            out.push_back({MoveListCategory::Aerials, "Slab Cleave (Fair)", "Air " + dir_fwd + " + " + atk,
                           "Heavy forward power-arc built for ledge traps."});
            out.push_back({MoveListCategory::Aerials, "Fortress Elbow (Bair)", "Air " + dir_back + " + " + atk,
                           "Dense rear strike with tremendous shield pressure."});
            out.push_back({MoveListCategory::Aerials, "Pillar Thrust (Uair)", "Air " + dir_up + " + " + atk,
                           "Tall vertical lift clearing platforms directly above."});
            out.push_back({MoveListCategory::Aerials, "Citadel Drop (Dair)", "Air " + dir_down + " + " + atk,
                           "Crashing downward slam sending targets steeply below."});
            break;
        case sim::CharacterId::Esper:
            out.push_back({MoveListCategory::Aerials, "Psi Halo Spin (Nair)", "Air + " + atk,
                           "Sweeping emerald spin ring covering all angles in close."});
            out.push_back({MoveListCategory::Aerials, "Psi Palm Thrust (Fair)", "Air " + dir_fwd + " + " + atk,
                           "Forward psychic push that chains cleanly into aerial pressure."});
            out.push_back({MoveListCategory::Aerials, "Psi Arc Kick (Bair)", "Air " + dir_back + " + " + atk,
                           "High-power emerald back kick for crisp mid-air KOs."});
            out.push_back({MoveListCategory::Aerials, "Psi Crown (Uair)", "Air " + dir_up + " + " + atk,
                           "Wide upward halo surge with strong vertical kill potential."});
            out.push_back({MoveListCategory::Aerials, "Psi Meteor Stomp (Dair)", "Air " + dir_down + " + " + atk,
                           "Charged psychic stomp spiking foes straight downward."});
            break;
        case sim::CharacterId::Civic:
            out.push_back({MoveListCategory::Aerials, "Spinning Tool (Nair)", "Air + " + atk,
                           "Fast all-angle tool whirl for close-range scrambles."});
            out.push_back({MoveListCategory::Aerials, "Holo-Slingshot (Fair)", "Air " + dir_fwd + " + " + atk,
                           "Fires an angled charting pellet for forward spacing."});
            out.push_back({MoveListCategory::Aerials, "Rear Slingshot (Bair)", "Air " + dir_back + " + " + atk,
                           "Quick rear pellet snap to zone recovering foes."});
            out.push_back({MoveListCategory::Aerials, "Data-Pod Arc (Uair)", "Air " + dir_up + " + " + atk,
                           "Snappy overhead pod burst for vertical juggles."});
            out.push_back({MoveListCategory::Aerials, "Data-Pod Meteor (Dair)", "Air " + dir_down + " + " + atk,
                           "Downward pod crash that spikes offstage targets."});
            break;
        case sim::CharacterId::Fluxo:
            out.push_back({MoveListCategory::Aerials, "Prism Spin (Nair)", "Air + " + atk,
                           "All-angle exo-frame whirl bridging stance transitions."});
            out.push_back({MoveListCategory::Aerials, "Tri-Edge Slash (Fair)", "Air " + dir_fwd + " + " + atk,
                           "Forward blade/whip/wing sweep tuned to active stance."});
            out.push_back({MoveListCategory::Aerials, "Prism Back-Kick (Bair)", "Air " + dir_back + " + " + atk,
                           "Rear KO burst scaling speed (Hydro) to power (Pyro)."});
            out.push_back({MoveListCategory::Aerials, "Apex Arc (Uair)", "Air " + dir_up + " + " + atk,
                           "Overhead juggle launcher built for aerial follow-ups."});
            out.push_back({MoveListCategory::Aerials, "Tri-Drop Spike (Dair)", "Air " + dir_down + " + " + atk,
                           "Downward diving strike threatening low offstage recoveries."});
            break;
        case sim::CharacterId::Base:
        default:
            out.push_back({MoveListCategory::Aerials, "Aegis Cross Kick (Nair)", "Air + " + atk,
                           "All-purpose aerial burst useful in neutral and scrambles."});
            out.push_back({MoveListCategory::Aerials, "Blade Sweep (Fair)", "Air " + dir_fwd + " + " + atk,
                           "Balanced forward arc great for edge-guarding chains."});
            out.push_back({MoveListCategory::Aerials, "Guard Back Kick (Bair)", "Air " + dir_back + " + " + atk,
                           "Crisp rear strike with dependable KO knockback."});
            out.push_back({MoveListCategory::Aerials, "Rising Slash (Uair)", "Air " + dir_up + " + " + atk,
                           "Fast overhead strike for platform follow-ups."});
            out.push_back({MoveListCategory::Aerials, "Aegis Plunge (Dair)", "Air " + dir_down + " + " + atk,
                           "Downward strike that threatens low recoveries."});
            break;
    }

    // ---- Strongs (all support hold-to-charge up to 1.4x) ----
    if (norm_cid == sim::CharacterId::Civic) {
        out.push_back({MoveListCategory::Strongs, "Gravity Bowling Core (F-Strong)", "Flick " + dir_fwd + " + " + atk,
                       "Hold " + atk + " up to 60f (1.4x): heavy core rolls and drops off ledges."});
        out.push_back({MoveListCategory::Strongs, "Skyward Flare (U-Strong)", "Flick " + dir_up + " + " + atk,
                       "Hold " + atk + " up to 60f (1.4x): high overhead flare launcher."});
        out.push_back({MoveListCategory::Strongs, "Excavator Shovel (D-Strong)", "Flick " + dir_down + " + " + atk,
                       "Hold " + atk + " up to 60f (1.4x): dual low-arc shovel scoop."});
    } else {
        out.push_back({MoveListCategory::Strongs, "Forward Strong", "Flick " + dir_fwd + " + " + atk,
                       "Hold " + atk + " up to 60f to charge damage and knockback up to 1.4x."});
        out.push_back({MoveListCategory::Strongs, "Up Strong", "Flick " + dir_up + " + " + atk,
                       "Hold " + atk + " up to 60f to charge an overhead finisher up to 1.4x."});
        out.push_back({MoveListCategory::Strongs, "Down Strong", "Flick " + dir_down + " + " + atk,
                       "Hold " + atk + " up to 60f to charge a sweeping low blast up to 1.4x."});
    }

    // ---- Specials (bespoke kits including Holster, Copy, and Psi) ----
    switch (norm_cid) {
        case sim::CharacterId::Base:
            out.push_back({MoveListCategory::Specials, "Aegis Blaster", spc + " (Hold to Charge)",
                           "Tap for a quick bolt or hold up to 45f for a heavy Charged Plasma Blast."});
            out.push_back({MoveListCategory::Specials, "Holster / Draw Blaster", shd + " + " + spc,
                           "Stows or draws the built-in blaster to switch Neutral Special modes."});
            out.push_back({MoveListCategory::Specials, "Aegis Palm Surge", spc + " (Holstered)",
                           "Close-quarters palm burst replacing the blaster while holstered."});
            out.push_back({MoveListCategory::Specials, "Aegis Dash", dir_fwd + " + " + spc,
                           "Crisp lunging strike that bridges mid-range neutral gaps."});
            out.push_back({MoveListCategory::Specials, "Aegis Spiral", dir_up + " + " + spc,
                           "Multi-hit rising uppercut for vertical recovery and combos."});
            out.push_back({MoveListCategory::Specials, "Aegis Counter", dir_down + " + " + spc,
                           "Timed energy stance that reflects force into a heavy riposte."});
            break;
        case sim::CharacterId::Striker:
            out.push_back({MoveListCategory::Specials, "Power Punch", spc + " (Hold)",
                           "Chargeable lunge punch delivering crushing knockout force."});
            out.push_back({MoveListCategory::Specials, "Crimson Rush", dir_fwd + " + " + spc,
                           "Explosive forward shoulder blow that bursts through spacing."});
            out.push_back({MoveListCategory::Specials, "Crimson Grapple", dir_up + " + " + spc,
                           "Rising command-grab leap that intercepts airborne rivals."});
            out.push_back({MoveListCategory::Specials, "Apex Surge / Meteor Dive", dir_down + " + " + spc,
                           "Grounded rushing kick or steep aerial dive-kick finisher."});
            break;
        case sim::CharacterId::Blitz:
            out.push_back({MoveListCategory::Specials, "Rapid Blaster", spc + " (Hold to Charge)",
                           "Tap for a laser bolt or hold up to 45f for a piercing charged blast."});
            out.push_back({MoveListCategory::Specials, "Holster / Draw Blaster", shd + " + " + spc,
                           "Stows or draws the built-in blaster to switch Neutral Special modes."});
            out.push_back({MoveListCategory::Specials, "Pulse Knee Burst", spc + " (Holstered)",
                           "Snappy close-range knee strike replacing the blaster while holstered."});
            out.push_back({MoveListCategory::Specials, "Vector Dash", dir_fwd + " + " + spc,
                           "High-speed horizontal burst ideal for quick edge intercepts."});
            out.push_back({MoveListCategory::Specials, "Hyper-Vector Thruster", dir_up + " + " + spc,
                           "Hover-charge then dash in any 360-degree stick direction."});
            out.push_back({MoveListCategory::Specials, "Hex Reflector", dir_down + " + " + spc,
                           "Reflects projectiles and jumps cleanly (" + jmp + ") out of hit-confirm."});
            break;
        case sim::CharacterId::Zephyr:
            out.push_back({MoveListCategory::Specials, "Inhale & Copy", spc,
                           "Draws foes in to spit as a star or copy their Neutral Special."});
            out.push_back({MoveListCategory::Specials, "Drop Copy Ability", shd + " + " + dir_down + " + " + spc,
                           "Discards your active copied Neutral Special to restore Inhale."});
            out.push_back({MoveListCategory::Specials, "Hammer Swing", dir_fwd + " + " + spc,
                           "Heavy sweeping hammer swing packed with early knockout power."});
            out.push_back({MoveListCategory::Specials, "Crescent Arc", dir_up + " + " + spc,
                           "High rise into plunging slash that unleashes a landing wave."});
            out.push_back({MoveListCategory::Specials, "Monolith Drop", dir_down + " + " + spc,
                           "Armored prism slam from above; cancel stance early if needed."});
            break;
        case sim::CharacterId::Titan:
            out.push_back({MoveListCategory::Specials, "Megaton Charge", spc + " (Hold)",
                           "Builds immense wind-up armor and knockback before unleashing."});
            out.push_back({MoveListCategory::Specials, "Heavy Headbutt", dir_fwd + " + " + spc,
                           "Shield-crushing forward slam with heavy stagger impact."});
            out.push_back({MoveListCategory::Specials, "Cyclone Lariat", dir_up + " + " + spc,
                           "Steerable three-hit spinning rise covering wide horizontal space."});
            out.push_back({MoveListCategory::Specials, "Tremor-Slap / Meteor Hammer", dir_down + " + " + spc,
                           "Ground quake pop-up or crushing aerial two-hand meteor."});
            break;
        case sim::CharacterId::Quake:
            out.push_back({MoveListCategory::Specials, "Seismic Shot", spc,
                           "Launches a low-traveling ground shockwave to dominate space."});
            out.push_back({MoveListCategory::Specials, "Armored Shoulder Ram", dir_fwd + " + " + spc,
                           "Unflinching forward charge powered through light pokes."});
            out.push_back({MoveListCategory::Specials, "Bastion Launch", dir_up + " + " + spc,
                           "Armored vertical fortress boost protecting recovery lines."});
            out.push_back({MoveListCategory::Specials, "Citadel Anchor", dir_down + " + " + spc,
                           "Plunging shock-anchor slam sending enemies upward."});
            break;
        case sim::CharacterId::Esper:
            out.push_back({MoveListCategory::Specials, "Psi Flash", spc + " (Hold & Steer)",
                           "Channels a steerable emerald orb; release to trigger a widening burst."});
            out.push_back({MoveListCategory::Specials, "Psi Burn", dir_fwd + " + " + spc,
                           "Fires a diagonal bolt that erupts into a multi-hit fire pillar."});
            out.push_back({MoveListCategory::Specials, "Psi Rocket", dir_up + " + " + spc,
                           "Guides a charged emerald bolt into your body for high recovery."});
            out.push_back({MoveListCategory::Specials, "Psi Magnet", dir_down + " + " + spc,
                           "Absorbs energy projectiles to recover damage and build Overdrive."});
            break;
        case sim::CharacterId::Civic:
            out.push_back({MoveListCategory::Specials, "Pocket Vault", spc,
                           "Snatches projectiles/items; press again to re-fire at 1.5x power."});
            out.push_back({MoveListCategory::Specials, "Drone Rocket", dir_fwd + " + " + spc,
                           "Tap to fire; hold to ride, press " + jmp + " to bail out."});
            out.push_back({MoveListCategory::Specials, "Balloon Lift", dir_up + " + " + spc,
                           "Steerable twin balloons; each pops separately under fire."});
            out.push_back({MoveListCategory::Specials, "Holo-Tree", dir_down + " + " + spc,
                           "Plant seed -> Water sprout -> Chop for Timber!"});
            break;
        case sim::CharacterId::Fluxo:
            out.push_back({MoveListCategory::Specials, "Hydro Stance (Speed, 2J)", "N/S/U + " + spc,
                           "Hydro Stream (charge) / Hydro Slide / Hydro Spiral rise."});
            out.push_back({MoveListCategory::Specials, "Bio Stance (Zoner, 2J)", "N/S/U + " + spc,
                           "Solar Burst / Bio Razor Disc (1 active) / Vine Tether."});
            out.push_back({MoveListCategory::Specials, "Pyro Stance (Heavy, 3J)", "N/S/U + " + spc,
                           "Pyro Flame / Flare Blitz (armored) / Pyro Ascent."});
            out.push_back({MoveListCategory::Specials, "Phase Shift", dir_down + " + " + spc,
                           "Hydro->Bio->Pyro morph (invuln, 1.5s cd); auto-shifts on KO."});
            break;
        default:
            break;
    }

    // ---- Throws ----
    if (norm_cid == sim::CharacterId::Civic) {
        out.push_back({MoveListCategory::Throws, "Holo-Net", grb + " (or " + shd + " + " + atk + ")",
                       "Tether net grab that bypasses shields for throw setups."});
    } else {
        out.push_back({MoveListCategory::Throws, "Grab", grb + " (or " + shd + " + " + atk + ")",
                       "Bypasses shields to secure directional throw positioning."});
    }
    out.push_back({MoveListCategory::Throws, "Directional Throws",
                   dir_fwd + " / " + dir_back + " / " + dir_up + " / " + dir_down + " (while holding)",
                   "Launch foes offstage, behind ledge, upward, or down for follow-ups."});

    // ---- Ultimate (Attack + Special at 100% Overdrive) ----
    const char* ult_tip = "Requires 100% Overdrive meter (Ultimates ON). Massive telegraphed finisher.";
    switch (norm_cid) {
        case sim::CharacterId::Base:
            ult_tip = "100% Overdrive: sweeps a devastating multi-hit golden beam straight ahead.";
            break;
        case sim::CharacterId::Striker:
            ult_tip = "100% Overdrive: blinding horizontal dash bursting into a 5-hit barrage.";
            break;
        case sim::CharacterId::Blitz:
            ult_tip = "100% Overdrive: calls down 4 staggered orbital beams piercing ceilings.";
            break;
        case sim::CharacterId::Zephyr:
            ult_tip = "100% Overdrive: pulls nearby foes inward before launching a bouncing mega-star.";
            break;
        case sim::CharacterId::Titan:
            ult_tip = "100% Overdrive: armored leap slam erupting dual shockwaves across the floor.";
            break;
        case sim::CharacterId::Quake:
            ult_tip = "100% Overdrive: erupts 5 sequential violet spires marching outward.";
            break;
        case sim::CharacterId::Esper:
            ult_tip = "100% Overdrive: rains 7 angled emerald comets from the upper sky.";
            break;
        case sim::CharacterId::Civic:
            ult_tip = "100% Overdrive: raises a towering dome that blasts rivals skyward.";
            break;
        case sim::CharacterId::Fluxo:
            ult_tip = "100% Overdrive: all 3 holographic stances fire a unified Aqua/Jade/Molten beam.";
            break;
        default:
            break;
    }
    out.push_back({MoveListCategory::Ultimate, ultimate_display_name(norm_cid),
                   atk + " + " + spc + " (100% Overdrive)", ult_tip});

    return out;
}

}  // namespace edgecase::app
