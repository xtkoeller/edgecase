#pragma once

#include "app/anim_gizmo.hpp"
#include "app/camera.hpp"
#include "app/display_config.hpp"
#include "sim/anim_bank.hpp"
#include "sim/skeleton.hpp"

#include <cstdint>
#include <string>

namespace edgecase::app {

class SessionController;
struct LabUiState;

struct AnimEditorState {
    bool active{false};
    bool clip_is_state{false};
    int selected_state_idx{0};
    int selected_bone{static_cast<int>(sim::BoneId::ShoulderR)};
    int selected_kf{0};
    uint16_t playhead_frame{0};
    int preview_special_phase{0};

    bool playing{false};
    bool loop_playback{true};
    float playback_speed{1.0f};
    float play_accum{0.0f};

    bool show_onion_skin{true};
    bool show_reach_dummy{true};
    bool mirror_edit{false};

    bool has_copied_pose{false};
    sim::AnimKeyframe copied_pose{};

    sim::AnimClip working_clip{};
    bool working_clip_loaded{false};
    int loaded_char_slot{-1};
    bool loaded_is_state{false};
    int loaded_clip_id{-1};
    AnimUndoStack undo{};

    // Interactive viewport & timeline drag state
    GizmoAxis active_axis{GizmoAxis::None};
    GizmoAxis hovered_axis{GizmoAxis::None};
    Vec3f drag_start_ray_o{};
    Vec3f drag_start_ray_d{};
    float drag_start_mouse_x{0.0f};
    float drag_start_mouse_y{0.0f};
    sim::BoneKey drag_start_key{};
    sim::Mat3x3 drag_parent_rot{sim::Mat3x3::identity()};
    Vec3f drag_pivot{};
    int drag_kf_idx{0};

    int dragging_timeline_kf{-1};
    bool scrubbing_timeline{false};
    int dragging_bezier_handle{0};  // 0=none, 1=P1, 2=P2

    bool orbit_dragging{false};
    bool pan_dragging{false};
    float last_mouse_x{0.0f};
    float last_mouse_y{0.0f};

    // Saved pre-studio state restored cleanly on exit
    CameraConfig pre_anim_cam_cfg{};
    bool pre_anim_show_hitboxes{false};
    bool pre_anim_show_hurtboxes{false};
    bool pre_anim_show_bones{false};
};

void enter_anim_studio(SessionController& session, LabUiState& ui) noexcept;
void exit_anim_studio(SessionController& session, LabUiState& ui) noexcept;

void draw_anim_editor_inspector_tab(SessionController& session, LabUiState& ui);

void draw_anim_editor_bottom_timeline(
    SessionController& session,
    LabUiState& ui,
    float disp_w,
    float disp_h,
    float drawer_w);

void tick_anim_studio_playback(
    SessionController& session,
    LabUiState& ui,
    float dt_sec) noexcept;

void handle_anim_viewport_input(
    SessionController& session,
    LabUiState& ui,
    const ArenaCamera& camera,
    const PresentationViewport& pixel_pv);

}  // namespace edgecase::app
