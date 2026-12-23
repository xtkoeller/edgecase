#pragma once

#include "app/fighter_meshes.hpp"
#include "sim/state.hpp"

#include <array>
#include <vector>

namespace edgecase::app {

// Complete multi-material Brutalist Prism 3D mesh kit for one ItemKind,
// translated from the Pass 6.3 Nano Banana turnaround concept sheets.
struct ItemMeshKitData {
    std::vector<SculptedSubMesh> parts{};
    std::array<float, 3> accent_rgb{0.34f, 0.38f, 0.44f};
    std::array<float, 3> emissive_rgb{1.0f, 1.0f, 1.0f};
};

// Builds the sculpted faceted low-mid poly mesh kit for the given ItemKind.
// Returns an empty kit for ItemKind::None.
[[nodiscard]] ItemMeshKitData build_item_mesh_kit(sim::ItemKind kind);

}  // namespace edgecase::app
