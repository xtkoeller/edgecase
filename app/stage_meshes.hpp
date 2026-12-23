#pragma once

#include "app/renderer.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace edgecase::app {

enum class StageMaterialRole : uint8_t {
    DeckArmor = 0,       // Primary dark deck/hull/cliff armor (theme.deck_base + deck_rim)
    UnderStruct = 1,     // Secondary steel truss/keel/masonry/roots (theme.under_base + deck_rim)
    RimTrim = 2,         // Luminous stage-color edge rails, seams, chevrons (theme.deck_rim + deck_trim)
    MicroAccent = 3,     // Sparing contrasting nodes, braziers, nav strobes, vents (theme.accent_micro + deck_trim)
    HazardPrimary = 4,   // Fixed-palette sculptural hazard chassis / rock crust / engine nacelle
    HazardAccent = 5,    // Fixed-palette secondary hazard canopy / magma fins / water curtain
    HazardEmissive = 6,  // High-energy luminous hazard core / headlights / plasma / foam mist
};

struct StageSubMesh {
    std::vector<MeshVertex> vertices{};
    StageMaterialRole role{StageMaterialRole::DeckArmor};
    std::array<float, 3> custom_base{0.15f, 0.15f, 0.18f};
    std::array<float, 3> custom_rim{0.80f, 0.85f, 0.95f};
    float spec_strength{0.68f};
    float emissive{0.0f};
    float facet_contrast{0.48f};
    float bloom_boost{0.0f};
    float alpha{1.0f};
    bool additive{false};
};

struct StageArchKitData {
    std::vector<StageSubMesh> parts{};
};

enum class StageHazardVisualKind : uint8_t {
    HoverSpeeder = 0,
    ThrusterNacelle = 1,
    ThrusterPlume = 2,
    MagmaGeyserPlume = 3,
    LavaCrustChunk = 4,
    WaterfallCurtain = 5,
    Count = 6,
};

// Static world-space Brutalist Prism architectural set-pieces anchored to canonical sim/stage.hpp coordinates.
[[nodiscard]] StageArchKitData build_stage_arch_kit(StageBackdropStyle style);

// Dynamic playable trim kits fitted at runtime to any StageDef platform or ledge.
[[nodiscard]] StageArchKitData build_platform_endcap_kit();
[[nodiscard]] StageArchKitData build_platform_arch_truss_kit();
[[nodiscard]] StageArchKitData build_ledge_cap_kit();

// Unit-normalized multi-material sculpted 3D hazard kits.
[[nodiscard]] StageArchKitData build_hazard_mesh_kit(StageHazardVisualKind kind);

// Sculpted distant backdrop unit meshes (all vertices strictly within [-0.5, +0.5] per axis).
[[nodiscard]] std::vector<MeshVertex> build_backdrop_monolith_mesh();
[[nodiscard]] std::vector<MeshVertex> build_backdrop_spire_mesh();
[[nodiscard]] std::vector<MeshVertex> build_backdrop_cruiser_mesh();

}  // namespace edgecase::app
