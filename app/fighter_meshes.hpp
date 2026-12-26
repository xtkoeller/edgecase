#pragma once

#include "app/renderer.hpp"
#include "sim/character.hpp"

#include <cstdint>
#include <vector>

namespace edgecase::app {

enum class ArmorMaterialRole : uint8_t {
    Obsidian = 0,     // Matte dark charcoal-obsidian faceted armor chassis
    Accent = 1,       // Player-color tinted armor plates, crests, gauntlets, trims
    Emissive = 2,     // High-intensity luminous visors, energy seams, lightning tail -> HDR bloom
    Shell = 3,        // Matte warm titanium-cream outer shell (Civic hard-hat, builder vest, gauntlets, pack)
    HazardAmber = 4,  // High-visibility safety-amber structural trim (Civic hazard-chevron sash)
};

struct SculptedSubMesh {
    std::vector<MeshVertex> vertices{};
    ArmorMaterialRole role{ArmorMaterialRole::Obsidian};
    float spec_strength{0.82f};
    float emissive{0.0f};
};

// Complete bone-attached Brutalist Prism faceted armor kit for one AnimStyle.
// Bone-attached slots (head, head_accessory, chest, back_gear, pelvis, tail, pauldron_l/r,
// hand, knee_guard, foot) use bone-local coordinates (+X forward, +Y up, +Z right) at mod=1.0.
// Segment slots (upper_arm, forearm, thigh, shin) span y in [-0.5, +0.5] from parent -> child
// with +X facing forward (for make_oriented_segment_mat).
struct ArchetypeMeshKitData {
    std::vector<SculptedSubMesh> head{};
    std::vector<SculptedSubMesh> head_accessory{};
    std::vector<SculptedSubMesh> chest{};
    std::vector<SculptedSubMesh> back_gear{};
    std::vector<SculptedSubMesh> pelvis{};
    std::vector<SculptedSubMesh> tail{};
    std::vector<SculptedSubMesh> pauldron_l{};
    std::vector<SculptedSubMesh> pauldron_r{};
    std::vector<SculptedSubMesh> upper_arm{};
    std::vector<SculptedSubMesh> forearm{};
    std::vector<SculptedSubMesh> hand{};
    std::vector<SculptedSubMesh> thigh{};
    std::vector<SculptedSubMesh> knee_guard{};
    std::vector<SculptedSubMesh> shin{};
    std::vector<SculptedSubMesh> foot{};
};

// Builds a flat-shaded outward-normal geodesic icosphere on the unit sphere (radius=1).
// subdivisions=1 emits exactly 80 triangles (240 vertices).
[[nodiscard]] std::vector<MeshVertex> build_geodesic_icosphere_mesh(int subdivisions = 1);

// Builds the full Brutalist Prism sculpted mesh kit for the requested fighter archetype style.
[[nodiscard]] ArchetypeMeshKitData build_archetype_mesh_kit(sim::AnimStyle style);

// Builds standalone sculpted headgear meshes for InhaleCopy ability copying.
// When for_round_core is true, mounts cleanly above y >= 0.0 on Zephyr's geodesic crown.
[[nodiscard]] std::vector<SculptedSubMesh> build_copied_headgear_meshes(
    sim::AnimStyle copied_style,
    bool for_round_core);

}  // namespace edgecase::app
