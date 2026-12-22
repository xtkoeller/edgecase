#pragma once

#include "app/camera.hpp"
#include "sim/anim_bank.hpp"
#include "sim/character.hpp"
#include "sim/fixed.hpp"
#include "sim/skeleton.hpp"
#include "sim/state.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace edgecase::app {

enum class GizmoAxis : uint8_t {
    None = 0,
    RotX = 1,
    RotY = 2,
    RotZ = 3,
    MoveX = 4,
    MoveY = 5,
};

struct GizmoEulerAxes {
    Vec3f x_axis{1.0f, 0.0f, 0.0f};  // parent * Rz(rz) * Ry(ry) * X
    Vec3f y_axis{0.0f, 1.0f, 0.0f};  // parent * Rz(rz) * Y
    Vec3f z_axis{0.0f, 0.0f, 1.0f};  // parent * Z
    Vec3f x_u{0.0f, 1.0f, 0.0f};     // ring basis for RotX
    Vec3f x_v{0.0f, 0.0f, 1.0f};
    Vec3f y_u{0.0f, 0.0f, 1.0f};     // ring basis for RotY
    Vec3f y_v{1.0f, 0.0f, 0.0f};
    Vec3f z_u{1.0f, 0.0f, 0.0f};     // ring basis for RotZ
    Vec3f z_v{0.0f, 1.0f, 0.0f};
};

// Computes exact intrinsic Euler gimbal axes matching Mat3x3::from_euler_xyz (Rz * Ry * Rx).
[[nodiscard]] GizmoEulerAxes compute_gizmo_euler_axes(
    const sim::Mat3x3& parent_rot,
    sim::Angle16 local_ry,
    sim::Angle16 local_rz) noexcept;

// Returns the world rotation frame of the bone's parent (identity for Root).
[[nodiscard]] sim::Mat3x3 gizmo_parent_world_rot(
    const sim::SkeletonWorldPose& pose,
    sim::BoneId bone) noexcept;

// Returns the left/right mirror partner for limb bones, or the bone itself for centerline bones.
[[nodiscard]] sim::BoneId mirror_bone_id(sim::BoneId bone) noexcept;

// Picks the closest humanoid bone joint or limb capsule hit by a world ray, or -1 if missed.
[[nodiscard]] int pick_bone_from_ray(
    Vec3f ray_origin,
    Vec3f ray_dir,
    const sim::SkeletonWorldPose& pose) noexcept;

// Picks the closest 3D gizmo handle (intrinsic XYZ Euler rings, plus XY arrows on Pelvis/Root).
[[nodiscard]] GizmoAxis pick_gizmo_axis(
    Vec3f ray_origin,
    Vec3f ray_dir,
    const sim::SkeletonWorldPose& pose,
    sim::BoneId selected_bone,
    float ring_radius = 0.42f,
    sim::Angle16 local_ry = 0u,
    sim::Angle16 local_rz = 0u) noexcept;

// Computes signed rotation delta in degrees around the selected intrinsic Euler gimbal axis.
// Latches screen-space fallback at drag start when viewing edge-on to avoid mid-drag jumps.
[[nodiscard]] float compute_gizmo_rotation_delta_deg(
    GizmoAxis axis,
    Vec3f pivot,
    const sim::Mat3x3& parent_rot,
    Vec3f start_ray_o,
    Vec3f start_ray_d,
    Vec3f curr_ray_o,
    Vec3f curr_ray_d,
    float mouse_dx,
    float mouse_dy,
    sim::Angle16 local_ry = 0u,
    sim::Angle16 local_rz = 0u) noexcept;

// Computes Pelvis/Root translation delta along MoveX or MoveY projected onto the Z=pivot.z plane.
[[nodiscard]] sim::Vec3 compute_gizmo_move_delta(
    GizmoAxis axis,
    Vec3f pivot,
    Vec3f start_ray_o,
    Vec3f start_ray_d,
    Vec3f curr_ray_o,
    Vec3f curr_ray_d) noexcept;

// Returns index of keyframe at `frame`, inserting an interpolated keyframe if room remains (< 8).
[[nodiscard]] int find_or_insert_keyframe_at(sim::AnimClip& clip, uint16_t frame) noexcept;

// Reads a bone's local pose from a keyframe (returns zeroed BoneKey if not keyed).
[[nodiscard]] sim::BoneKey get_bone_in_keyframe(const sim::AnimKeyframe& kf, sim::BoneId bone) noexcept;

// Updates or inserts a bone pose in a keyframe, optionally mirroring to its L<->R partner.
void set_bone_in_keyframe(
    sim::AnimKeyframe& kf,
    sim::BoneId bone,
    sim::Vec3 offset,
    sim::Angle16 rx,
    sim::Angle16 ry,
    sim::Angle16 rz,
    bool mirror_lr) noexcept;

// Mirrors an entire keyframe across the XY symmetry plane (Z -> -Z, swaps L<->R, flips rx & ry, preserves rz).
void mirror_pose_lr(sim::AnimKeyframe& kf) noexcept;

// Deletes keyframe `kf_idx` (refuses to delete the last remaining keyframe) and returns clamped index.
[[nodiscard]] int delete_keyframe(sim::AnimClip& clip, int kf_idx) noexcept;

// Moves keyframe `kf_idx` to `new_frame`, re-sorts canonically, and returns its new index.
[[nodiscard]] int retime_keyframe(sim::AnimClip& clip, int kf_idx, uint16_t new_frame) noexcept;

// Evaluates world poses for the adjacent previous and next keyframes around `frame` for onion skinning.
void compute_onion_skin_poses(
    const sim::AnimClip& clip,
    uint16_t frame,
    const sim::FighterState& fighter,
    const sim::CharacterDef& def,
    bool& out_has_prev,
    sim::SkeletonWorldPose& out_prev,
    bool& out_has_next,
    sim::SkeletonWorldPose& out_next) noexcept;

// Bounded 32-step undo/redo history stack for the currently edited AnimClip.
class AnimUndoStack {
public:
    static constexpr std::size_t kMaxDepth = 32;

    struct Entry {
        sim::AnimClip clip{};
        int selected_kf{0};
    };

    void push(const sim::AnimClip& clip, int selected_kf);
    [[nodiscard]] bool can_undo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !redo_.empty(); }
    [[nodiscard]] bool undo(sim::AnimClip& cur_clip, int& cur_selected_kf);
    [[nodiscard]] bool redo(sim::AnimClip& cur_clip, int& cur_selected_kf);
    void clear() noexcept;

private:
    std::vector<Entry> undo_{};
    std::vector<Entry> redo_{};
};

}  // namespace edgecase::app
