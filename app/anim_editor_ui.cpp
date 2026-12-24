#include "app/anim_editor_ui.hpp"

#include "app/content_io.hpp"
#include "app/debug_ui.hpp"
#include "app/session_controller.hpp"
#include "app/ui_theme.hpp"
#include "sim/anim.hpp"
#include "sim/moves.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

namespace edgecase::app {

namespace {

[[nodiscard]] float fx_to_f(sim::Fixed32 v) noexcept {
    return static_cast<float>(v.raw) / static_cast<float>(sim::kOneRaw);
}

[[nodiscard]] sim::Fixed32 f_to_fx(float v) noexcept {
    if (!std::isfinite(v)) {
        return sim::Fixed32::zero();
    }
    const double scaled = static_cast<double>(v) * static_cast<double>(sim::kOneRaw);
    const double clamped = std::clamp(scaled, -2147483647.0, 2147483647.0);
    return sim::Fixed32::from_raw(static_cast<int32_t>(std::llround(clamped)));
}

[[nodiscard]] float bam_to_signed_deg(sim::Angle16 a) noexcept {
    return static_cast<float>(static_cast<int16_t>(a)) * (360.0f / 65536.0f);
}

[[nodiscard]] sim::Angle16 deg_f_to_bam(float deg) noexcept {
    if (!std::isfinite(deg)) {
        return 0u;
    }
    const long long raw = std::llround(static_cast<double>(deg) * (65536.0 / 360.0));
    return static_cast<sim::Angle16>(raw & 0xFFFF);
}

[[nodiscard]] sim::ActionState preview_action_state_for(const AnimEditorState& ae, int move_idx) noexcept {
    if (ae.clip_is_state) {
        const int idx = std::clamp(ae.selected_state_idx, 0, static_cast<int>(sim::kEditableAnimStateCount) - 1);
        return sim::editable_to_action_state(static_cast<sim::EditableAnimState>(idx));
    }
    const auto mid = static_cast<sim::MoveId>(
        std::clamp(move_idx, 1, static_cast<int>(sim::kMoveCount) - 1));
    if (mid == sim::MoveId::Grab) {
        return sim::ActionState::Grab;
    }
    if (mid == sim::MoveId::LedgeAttack) {
        return sim::ActionState::LedgeAttack;
    }
    return sim::ActionState::Attack;
}

[[nodiscard]] sim::MoveId preview_move_id_for(const AnimEditorState& ae, int move_idx) noexcept {
    if (ae.clip_is_state) {
        return sim::MoveId::None;
    }
    return static_cast<sim::MoveId>(
        std::clamp(move_idx, 1, static_cast<int>(sim::kMoveCount) - 1));
}

[[nodiscard]] int clip_timeline_max_frame(const SessionController& session, const LabUiState& ui) noexcept {
    const AnimEditorState& ae = ui.anim_editor;
    int last_kf = 0;
    if (ae.working_clip.keyframe_count > 0u) {
        last_kf = static_cast<int>(ae.working_clip.keyframes[ae.working_clip.keyframe_count - 1u].frame);
    }
    if (!ae.clip_is_state) {
        const auto cid = static_cast<sim::CharacterId>(
            std::clamp(ui.studio_char_slot, 0, static_cast<int>(sim::kCharacterCount) - 1));
        const auto mid = static_cast<sim::MoveId>(
            std::clamp(ui.studio_move_idx, 1, static_cast<int>(sim::kMoveCount) - 1));
        const int move_total = static_cast<int>(session.rules().move(cid, mid).total_frames);
        return std::clamp(std::max({move_total, last_kf, 10}), 1, 240);
    }
    return std::clamp(std::max(last_kf, 16), 1, 240);
}

void cancel_active_drags(AnimEditorState& ae) noexcept {
    ae.active_axis = GizmoAxis::None;
    ae.dragging_timeline_kf = -1;
    ae.scrubbing_timeline = false;
    ae.dragging_bezier_handle = 0;
}

[[nodiscard]] sim::SkeletonLocalPose evaluate_studio_local_pose(const AnimEditorState& ae) noexcept {
    // Disable loop wrapping while paused/scrubbing so the final keyframe of looping clips
    // (Idle/Walk/Run) displays and edits its own pose instead of wrapping to frame 0.
    return sim::eval_anim_clip(ae.working_clip, ae.playhead_frame, ae.playing);
}

[[nodiscard]] sim::SkeletonWorldPose evaluate_studio_world_pose(
    const SessionController& session,
    const LabUiState& ui,
    sim::SkeletonLocalPose* out_local = nullptr) noexcept {
    const AnimEditorState& ae = ui.anim_editor;
    const sim::GameState& pst = session.preview_state();
    const sim::FighterState& pf = pst.fighters[0];
    const sim::CharacterDef& def = session.rules().character(pf.character_id);
    const sim::SkeletonLocalPose local = evaluate_studio_local_pose(ae);
    if (out_local != nullptr) {
        *out_local = local;
    }
    return sim::evaluate_skeleton(
        sim::Vec3{pf.pos.x, pf.pos.y, sim::Fixed32::zero()},
        pf.facing,
        def.rest_offsets,
        local);
}

void sync_preview_and_highlights(SessionController& session, LabUiState& ui) noexcept {
    AnimEditorState& ae = ui.anim_editor;
    if (!ae.active) {
        return;
    }
    const auto cid = static_cast<sim::CharacterId>(
        std::clamp(ui.studio_char_slot, 0, static_cast<int>(sim::kCharacterCount) - 1));
    const sim::ActionState st_kind = preview_action_state_for(ae, ui.studio_move_idx);
    const sim::MoveId mid = preview_move_id_for(ae, ui.studio_move_idx);

    session.update_anim_preview(cid, st_kind, mid, ae.playhead_frame, ae.show_reach_dummy);

    const int sel_idx = std::clamp(ae.selected_bone, 0, static_cast<int>(sim::kBoneCount) - 1);
    sim::SkeletonLocalPose local_pose{};
    const sim::SkeletonWorldPose studio_world = evaluate_studio_world_pose(session, ui, &local_pose);

    ui.highlights.show_bone_gizmo = true;
    ui.highlights.selected_bone = sel_idx;
    ui.highlights.selected_bone_ry = local_pose.bones[static_cast<std::size_t>(sel_idx)].ry;
    ui.highlights.selected_bone_rz = local_pose.bones[static_cast<std::size_t>(sel_idx)].rz;
    ui.highlights.hovered_gizmo_axis = static_cast<int>(ae.hovered_axis);
    ui.highlights.active_gizmo_axis = static_cast<int>(ae.active_axis);
    ui.highlights.show_onion_skin = ae.show_onion_skin;

    if (!ae.playing) {
        ui.highlights.override_p0_pose = true;
        ui.highlights.p0_override_pose = studio_world;
    } else {
        ui.highlights.override_p0_pose = false;
    }

    if (ae.show_onion_skin) {
        const sim::GameState& pst = session.preview_state();
        const sim::CharacterDef& def = session.rules().character(cid);
        compute_onion_skin_poses(
            ae.working_clip,
            ae.playhead_frame,
            pst.fighters[0],
            def,
            ui.highlights.has_onion_prev,
            ui.highlights.onion_prev_pose,
            ui.highlights.has_onion_next,
            ui.highlights.onion_next_pose);
    } else {
        ui.highlights.has_onion_prev = false;
        ui.highlights.has_onion_next = false;
    }
}

void ensure_working_clip_loaded(const SessionController& session, LabUiState& ui, bool force_reload = false) {
    AnimEditorState& ae = ui.anim_editor;
    const int cidx = std::clamp(ui.studio_char_slot, 0, static_cast<int>(sim::kCharacterCount) - 1);
    const int clip_id = ae.clip_is_state
                            ? std::clamp(ae.selected_state_idx, 0, static_cast<int>(sim::kEditableAnimStateCount) - 1)
                            : std::clamp(ui.studio_move_idx, 1, static_cast<int>(sim::kMoveCount) - 1);

    if (!force_reload && ae.working_clip_loaded &&
        ae.loaded_char_slot == cidx &&
        ae.loaded_is_state == ae.clip_is_state &&
        ae.loaded_clip_id == clip_id) {
        return;
    }

    const auto cid = static_cast<sim::CharacterId>(cidx);
    const sim::ActionState st_kind = preview_action_state_for(ae, ui.studio_move_idx);
    const sim::MoveId mid = preview_move_id_for(ae, ui.studio_move_idx);

    ae.working_clip = sim::resolve_fighter_clip(cid, st_kind, mid, session.rules());
    sim::sanitize_anim_clip(ae.working_clip);
    ae.working_clip_loaded = true;
    ae.loaded_char_slot = cidx;
    ae.loaded_is_state = ae.clip_is_state;
    ae.loaded_clip_id = clip_id;
    ae.selected_kf = 0;
    ae.playhead_frame = (ae.working_clip.keyframe_count > 0u) ? ae.working_clip.keyframes[0].frame : 0u;
    ae.playing = false;
    ae.play_accum = 0.0f;
    cancel_active_drags(ae);
    ae.undo.clear();
}

void commit_working_clip(SessionController& session, LabUiState& ui) {
    AnimEditorState& ae = ui.anim_editor;
    sim::sanitize_anim_clip(ae.working_clip);
    ae.selected_kf = std::clamp(
        ae.selected_kf, 0, std::max(0, static_cast<int>(ae.working_clip.keyframe_count) - 1));

    const auto cid = static_cast<sim::CharacterId>(
        std::clamp(ui.studio_char_slot, 0, static_cast<int>(sim::kCharacterCount) - 1));
    if (ae.clip_is_state) {
        const auto est = static_cast<sim::EditableAnimState>(
            std::clamp(ae.selected_state_idx, 0, static_cast<int>(sim::kEditableAnimStateCount) - 1));
        session.set_character_state_anim(cid, est, ae.working_clip);
    } else {
        const auto mid = static_cast<sim::MoveId>(
            std::clamp(ui.studio_move_idx, 1, static_cast<int>(sim::kMoveCount) - 1));
        session.set_character_move_anim(cid, mid, ae.working_clip);
    }
    sync_preview_and_highlights(session, ui);
}

void clone_fighter_to_custom_slot(SessionController& session, LabUiState& ui, int dst_slot) {
    const int src_slot = std::clamp(ui.studio_char_slot, 0, static_cast<int>(sim::kCharacterCount) - 1);
    if (!is_valid_custom_character_copy_target(dst_slot)) {
        return;
    }
    auto edited_storage = std::make_unique<sim::SimRules>(session.rules());
    sim::SimRules& edited = *edited_storage;
    edited.characters[static_cast<std::size_t>(dst_slot)] =
        edited.characters[static_cast<std::size_t>(src_slot)];
    sim::sanitize_character_def(edited.characters[static_cast<std::size_t>(dst_slot)]);
    session.set_rules(edited);
    session.clone_character_anims(
        static_cast<sim::CharacterId>(src_slot),
        static_cast<sim::CharacterId>(dst_slot));

    const int custom_num = dst_slot - static_cast<int>(sim::CharacterId::Custom1) + 1;
    const std::string src_name = ui.content_meta.character_names[static_cast<std::size_t>(src_slot)];
    ui.content_meta.character_names[static_cast<std::size_t>(dst_slot)] = src_name + " Copy";
    ui.studio_char_slot = dst_slot;
    ensure_working_clip_loaded(session, ui, true);
    sync_preview_and_highlights(session, ui);
    ui.studio_status_msg = "Cloned " + src_name + " (+ anims) -> Custom " + std::to_string(custom_num);
}

void perform_undo(SessionController& session, LabUiState& ui) {
    AnimEditorState& ae = ui.anim_editor;
    cancel_active_drags(ae);
    if (ae.undo.undo(ae.working_clip, ae.selected_kf)) {
        sim::sanitize_anim_clip(ae.working_clip);
        ae.selected_kf = std::clamp(
            ae.selected_kf, 0, std::max(0, static_cast<int>(ae.working_clip.keyframe_count) - 1));
        if (ae.working_clip.keyframe_count > 0u) {
            ae.playhead_frame = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)].frame;
        }
        commit_working_clip(session, ui);
    }
}

void perform_redo(SessionController& session, LabUiState& ui) {
    AnimEditorState& ae = ui.anim_editor;
    cancel_active_drags(ae);
    if (ae.undo.redo(ae.working_clip, ae.selected_kf)) {
        sim::sanitize_anim_clip(ae.working_clip);
        ae.selected_kf = std::clamp(
            ae.selected_kf, 0, std::max(0, static_cast<int>(ae.working_clip.keyframe_count) - 1));
        if (ae.working_clip.keyframe_count > 0u) {
            ae.playhead_frame = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)].frame;
        }
        commit_working_clip(session, ui);
    }
}

void perform_delete_selected_keyframe(SessionController& session, LabUiState& ui) {
    AnimEditorState& ae = ui.anim_editor;
    cancel_active_drags(ae);
    if (ae.working_clip.keyframe_count <= 1u) {
        return;
    }
    ae.undo.push(ae.working_clip, ae.selected_kf);
    ae.selected_kf = delete_keyframe(ae.working_clip, ae.selected_kf);
    ae.playhead_frame = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)].frame;
    commit_working_clip(session, ui);
}

[[nodiscard]] bool is_bone_keyed_in_kf(const sim::AnimKeyframe& kf, sim::BoneId bone) noexcept {
    const std::size_t cnt = std::min<std::size_t>(kf.key_count, sim::kMaxKeysPerKeyframe);
    for (std::size_t i = 0; i < cnt; ++i) {
        if (kf.keys[i].bone == bone) {
            const sim::BoneKey& k = kf.keys[i];
            if (k.rx != 0u || k.ry != 0u || k.rz != 0u ||
                k.offset.x.raw != 0 || k.offset.y.raw != 0 || k.offset.z.raw != 0) {
                return true;
            }
        }
    }
    return false;
}

void draw_2d_rig_picker(AnimEditorState& ae, const sim::AnimKeyframe& active_kf) {
    struct Node2D {
        sim::BoneId bone;
        float nx;  // [0..1]
        float ny;  // [0..1]
    };
    static constexpr std::array<Node2D, sim::kBoneCount> kNodes = {{
        {sim::BoneId::Root, 0.50f, 0.93f},
        {sim::BoneId::Pelvis, 0.50f, 0.54f},
        {sim::BoneId::Spine, 0.50f, 0.43f},
        {sim::BoneId::Chest, 0.50f, 0.31f},
        {sim::BoneId::Neck, 0.50f, 0.21f},
        {sim::BoneId::Head, 0.50f, 0.11f},
        {sim::BoneId::ShoulderL, 0.28f, 0.30f},
        {sim::BoneId::ElbowL, 0.18f, 0.45f},
        {sim::BoneId::HandL, 0.13f, 0.60f},
        {sim::BoneId::ShoulderR, 0.72f, 0.30f},
        {sim::BoneId::ElbowR, 0.82f, 0.45f},
        {sim::BoneId::HandR, 0.87f, 0.60f},
        {sim::BoneId::HipL, 0.37f, 0.58f},
        {sim::BoneId::KneeL, 0.34f, 0.74f},
        {sim::BoneId::FootL, 0.32f, 0.90f},
        {sim::BoneId::HipR, 0.63f, 0.58f},
        {sim::BoneId::KneeR, 0.66f, 0.74f},
        {sim::BoneId::FootR, 0.68f, 0.90f},
        {sim::BoneId::Extra, 0.50f, 0.36f},
    }};

    const ImVec2 canvas_size(148.0f, 172.0f);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##RigPicker2D", canvas_size);
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    const ImVec2 mp = ImGui::GetIO().MousePos;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(
        origin, ImVec2(origin.x + canvas_size.x, origin.y + canvas_size.y),
        ui::to_col32(ui::kBgVoid), 5.0f);
    dl->AddRect(
        origin, ImVec2(origin.x + canvas_size.x, origin.y + canvas_size.y),
        ui::to_col32(ui::kBorderSubtle), 5.0f);

    auto node_pos = [&](sim::BoneId bid) -> ImVec2 {
        const Node2D& n = kNodes[static_cast<std::size_t>(bid)];
        return ImVec2(origin.x + n.nx * canvas_size.x, origin.y + n.ny * canvas_size.y);
    };

    // Draw parent->child schematic lines in neutral graphite
    for (std::size_t b = 1; b < sim::kBoneCount; ++b) {
        const int8_t p = sim::kBoneParents[b];
        if (p >= 0 && b != static_cast<std::size_t>(sim::BoneId::Extra)) {
            dl->AddLine(
                node_pos(static_cast<sim::BoneId>(p)),
                node_pos(static_cast<sim::BoneId>(b)),
                IM_COL32(78, 86, 100, 220), 2.0f);
        }
    }

    int hovered_bone = -1;
    float best_d2 = 13.0f * 13.0f;
    for (std::size_t b = 0; b < sim::kBoneCount; ++b) {
        const ImVec2 pt = node_pos(static_cast<sim::BoneId>(b));
        const float dx = mp.x - pt.x;
        const float dy = mp.y - pt.y;
        const float d2 = dx * dx + dy * dy;
        if (hovered && d2 < best_d2) {
            best_d2 = d2;
            hovered_bone = static_cast<int>(b);
        }
    }
    if (clicked && hovered_bone >= 0) {
        ae.selected_bone = hovered_bone;
    }

    for (std::size_t b = 0; b < sim::kBoneCount; ++b) {
        const auto bid = static_cast<sim::BoneId>(b);
        const ImVec2 pt = node_pos(bid);
        const bool is_sel = (static_cast<int>(b) == ae.selected_bone);
        const bool is_hov = (static_cast<int>(b) == hovered_bone);
        const bool keyed = is_bone_keyed_in_kf(active_kf, bid);

        const float rad = is_sel ? 6.5f : (bid == sim::BoneId::Head ? 6.8f : 4.6f);
        ImU32 fill = IM_COL32(92, 99, 112, 235);
        if (is_sel) {
            fill = ui::to_col32(ui::kAccentAmber);
        } else if (keyed) {
            fill = ui::to_col32(ui::kAccentOrange);
        }
        dl->AddCircleFilled(pt, rad, fill);
        if (is_sel || is_hov) {
            dl->AddCircle(pt, rad + 2.5f, ui::to_col32(ui::kAccentAmber), 16, 1.6f);
        }
    }

    dl->AddText(ImVec2(origin.x + 6.0f, origin.y + 4.0f), ui::to_col32(ui::kTextMuted), "L");
    dl->AddText(ImVec2(origin.x + canvas_size.x - 14.0f, origin.y + 4.0f), ui::to_col32(ui::kTextMuted), "R");
    if (hovered_bone >= 0) {
        ImGui::SetTooltip("%s", bone_id_name(static_cast<sim::BoneId>(hovered_bone)));
    }
}

void draw_bezier_curve_graph(SessionController& session, LabUiState& ui) {
    AnimEditorState& ae = ui.anim_editor;
    if (ae.working_clip.keyframe_count == 0u) {
        return;
    }
    ae.selected_kf = std::clamp(
        ae.selected_kf, 0, static_cast<int>(ae.working_clip.keyframe_count) - 1);
    const bool has_outgoing = (ae.selected_kf + 1 < static_cast<int>(ae.working_clip.keyframe_count));

    ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "MOTION CURVE (BEZIER)");
    if (!has_outgoing) {
        ImGui::TextColored(
            ui::to_imvec4(ui::kTextMuted),
            "Select KF 0..%d to edit outgoing curve.",
            std::max(0, static_cast<int>(ae.working_clip.keyframe_count) - 2));
        return;
    }

    sim::AnimKeyframe& kf = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)];
    sim::EaseCurve& curve = kf.ease_out;
    bool curve_changed = false;

    const float avail_w = std::max(150.0f, ImGui::GetContentRegionAvail().x);
    const float graph_h = 112.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size(avail_w, graph_h);
    ImGui::InvisibleButton("##BezierGraphCanvas", size);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mp = ImGui::GetIO().MousePos;

    // Map normalized x in [0..1], y in [-0.55..1.55] inside padded inner box.
    const float pad_x = 14.0f;
    const float pad_y = 10.0f;
    const float x0 = origin.x + pad_x;
    const float x1 = origin.x + size.x - pad_x;
    const float y_top = origin.y + pad_y;
    const float y_bot = origin.y + size.y - pad_y;
    constexpr float kYMin = -0.55f;
    constexpr float kYMax = 1.55f;

    auto to_px = [&](float nx, float ny) -> ImVec2 {
        const float px = x0 + nx * (x1 - x0);
        const float t_y = (ny - kYMin) / (kYMax - kYMin);
        const float py = y_bot - t_y * (y_bot - y_top);
        return ImVec2(px, py);
    };

    const ImVec2 p0 = to_px(0.0f, 0.0f);
    const ImVec2 p3 = to_px(1.0f, 1.0f);
    const ImVec2 p1 = to_px(static_cast<float>(curve.p1x) / 1000.0f, static_cast<float>(curve.p1y) / 1000.0f);
    const ImVec2 p2 = to_px(static_cast<float>(curve.p2x) / 1000.0f, static_cast<float>(curve.p2y) / 1000.0f);

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const float d1 = (mp.x - p1.x) * (mp.x - p1.x) + (mp.y - p1.y) * (mp.y - p1.y);
        const float d2 = (mp.x - p2.x) * (mp.x - p2.x) + (mp.y - p2.y) * (mp.y - p2.y);
        if (d1 <= d2 && d1 <= 16.0f * 16.0f) {
            ae.undo.push(ae.working_clip, ae.selected_kf);
            ae.dragging_bezier_handle = 1;
        } else if (d2 <= 16.0f * 16.0f) {
            ae.undo.push(ae.working_clip, ae.selected_kf);
            ae.dragging_bezier_handle = 2;
        }
    }

    if (ae.dragging_bezier_handle != 0) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            ae.dragging_bezier_handle = 0;
        } else {
            const float nx = std::clamp((mp.x - x0) / std::max(1.0f, x1 - x0), 0.0f, 1.0f);
            const float ty = (y_bot - mp.y) / std::max(1.0f, y_bot - y_top);
            const float ny = std::clamp(kYMin + ty * (kYMax - kYMin), -0.75f, 1.75f);
            const auto ix = static_cast<int16_t>(std::lround(nx * 1000.0f));
            const auto iy = static_cast<int16_t>(std::lround(ny * 1000.0f));
            if (ae.dragging_bezier_handle == 1) {
                if (curve.p1x != ix || curve.p1y != iy) {
                    curve.p1x = ix;
                    curve.p1y = iy;
                    curve_changed = true;
                }
            } else {
                if (curve.p2x != ix || curve.p2y != iy) {
                    curve.p2x = ix;
                    curve.p2y = iy;
                    curve_changed = true;
                }
            }
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 canvas_max(origin.x + size.x, origin.y + size.y);
    dl->AddRectFilled(origin, canvas_max, ui::to_col32(ui::kBgVoid), 5.0f);
    dl->AddRect(origin, canvas_max, ui::to_col32(ui::kBorderSubtle), 5.0f);

    // Clip curve, tangent arms, and extreme anticipation/overshoot handles strictly inside the canvas.
    dl->PushClipRect(ImVec2(origin.x + 1.0f, origin.y + 1.0f), ImVec2(canvas_max.x - 1.0f, canvas_max.y - 1.0f), true);

    // Reference [0..1] unit square & diagonal linear guide
    dl->AddRect(to_px(0.0f, 1.0f), to_px(1.0f, 0.0f), ui::to_col32(ui::kBorderSubtle));
    dl->AddLine(p0, p3, ui::to_col32(ui::kBorderStrong.with_alpha(0.55f)), 1.0f);

    // Deterministic eval_ease_curve sampled polyline (matches sim 1:1!)
    constexpr int kSamples = 32;
    ImVec2 prev_pt = p0;
    for (int s = 1; s <= kSamples; ++s) {
        const sim::Fixed32 t = sim::Fixed32::from_ratio(s, kSamples);
        const sim::Fixed32 eased = sim::eval_ease_curve(t, curve);
        const ImVec2 cur_pt = to_px(static_cast<float>(s) / static_cast<float>(kSamples), fx_to_f(eased));
        dl->AddLine(prev_pt, cur_pt, ui::to_col32(ui::kAccentOrange), 2.4f);
        prev_pt = cur_pt;
    }

    // Current playhead dot on the curve if playhead lies inside this span!
    const uint16_t f0 = kf.frame;
    const uint16_t f1 = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf + 1)].frame;
    if (f1 > f0 && ae.playhead_frame >= f0 && ae.playhead_frame <= f1) {
        const sim::Fixed32 t = sim::Fixed32::from_ratio(ae.playhead_frame - f0, f1 - f0);
        const sim::Fixed32 eased = sim::eval_ease_curve(t, curve);
        const ImVec2 ph_pt = to_px(fx_to_f(t), fx_to_f(eased));
        dl->AddCircleFilled(ph_pt, 4.4f, ui::to_col32(ui::kAccentAmber));
    }

    // Tangent arms & draggable P1/P2 control handles
    const ImVec2 hp1 = to_px(static_cast<float>(curve.p1x) / 1000.0f, static_cast<float>(curve.p1y) / 1000.0f);
    const ImVec2 hp2 = to_px(static_cast<float>(curve.p2x) / 1000.0f, static_cast<float>(curve.p2y) / 1000.0f);
    dl->AddLine(p0, hp1, ui::to_col32(ui::kOnionPrev.with_alpha(0.75f)), 1.4f);
    dl->AddLine(p3, hp2, ui::to_col32(ui::kOnionNext.with_alpha(0.75f)), 1.4f);
    dl->AddCircleFilled(hp1, ae.dragging_bezier_handle == 1 ? 6.5f : 5.2f, ui::to_col32(ui::kOnionPrev));
    dl->AddCircleFilled(hp2, ae.dragging_bezier_handle == 2 ? 6.5f : 5.2f, ui::to_col32(ui::kOnionNext));
    dl->AddCircle(hp1, 6.2f, ui::to_col32(ui::kTextPrimary.with_alpha(0.85f)), 12, 1.2f);
    dl->AddCircle(hp2, 6.2f, ui::to_col32(ui::kTextPrimary.with_alpha(0.85f)), 12, 1.2f);

    dl->PopClipRect();

    // 6 one-click After Effects motion presets
    auto preset_btn = [&](const char* lbl, sim::EaseCurve preset) {
        if (ui::toggle_pill(lbl, curve == preset, true)) {
            ae.undo.push(ae.working_clip, ae.selected_kf);
            curve = preset;
            curve_changed = true;
        }
    };
    preset_btn("Lin", sim::EaseCurve::linear());
    ImGui::SameLine(0.0f, 3.0f);
    preset_btn("Out", sim::EaseCurve::ease_out());
    ImGui::SameLine(0.0f, 3.0f);
    preset_btn("In", sim::EaseCurve::ease_in());
    ImGui::SameLine(0.0f, 3.0f);
    preset_btn("I/O", sim::EaseCurve::ease_in_out());
    ImGui::SameLine(0.0f, 3.0f);
    preset_btn("Antic", sim::EaseCurve::anticipate());
    ImGui::SameLine(0.0f, 3.0f);
    preset_btn("Over", sim::EaseCurve::overshoot());

    {
        ui::ScopedFont mono_f(ui.fonts.mono);
        ImGui::TextColored(
            ui::to_imvec4(ui::kTextMuted),
            "P1(%.2f, %.2f)  P2(%.2f, %.2f)",
            static_cast<double>(curve.p1x) * 0.001,
            static_cast<double>(curve.p1y) * 0.001,
            static_cast<double>(curve.p2x) * 0.001,
            static_cast<double>(curve.p2y) * 0.001);
    }

    if (curve_changed) {
        commit_working_clip(session, ui);
    }
}

}  // namespace

void enter_anim_studio(SessionController& session, LabUiState& ui) noexcept {
    AnimEditorState& ae = ui.anim_editor;
    if (ae.active) {
        return;
    }

    // Close Moves tab isolated preview first so its saved overlay flags are restored cleanly.
    if (ui.studio_move_preview) {
        exit_move_preview(session, ui);
    }

    ae.pre_anim_cam_cfg = ui.camera_cfg;
    ae.pre_anim_show_hitboxes = ui.overlays.show_hitboxes;
    ae.pre_anim_show_hurtboxes = ui.overlays.show_hurtboxes;
    ae.pre_anim_show_bones = ui.overlays.show_bones;

    ui.camera_cfg.orbit_mode = true;
    ui.camera_cfg.orbit_target = Vec3f{0.0f, 1.05f, 0.0f};
    ui.camera_cfg.orbit_yaw_rad = 0.34f;
    ui.camera_cfg.orbit_pitch_rad = 0.16f;
    ui.camera_cfg.orbit_distance = 5.4f;

    ui.overlays.show_hitboxes = true;
    ui.overlays.show_hurtboxes = false;
    ui.overlays.show_bones = false;

    ae.active = true;
    ae.playing = false;
    ae.play_accum = 0.0f;
    cancel_active_drags(ae);
    ae.hovered_axis = GizmoAxis::None;
    ae.orbit_dragging = false;
    ae.pan_dragging = false;

    // Preserve undo history when re-entering the same clip; reload if switched or first entry.
    ensure_working_clip_loaded(session, ui, false);
    const auto cid = static_cast<sim::CharacterId>(
        std::clamp(ui.studio_char_slot, 0, static_cast<int>(sim::kCharacterCount) - 1));
    const sim::ActionState st_kind = preview_action_state_for(ae, ui.studio_move_idx);
    const sim::MoveId mid = preview_move_id_for(ae, ui.studio_move_idx);
    ae.working_clip = sim::resolve_fighter_clip(cid, st_kind, mid, session.rules());
    sim::sanitize_anim_clip(ae.working_clip);
    ae.selected_kf = std::clamp(
        ae.selected_kf, 0, std::max(0, static_cast<int>(ae.working_clip.keyframe_count) - 1));

    session.begin_anim_preview(cid, st_kind, mid, ae.playhead_frame, ae.show_reach_dummy);
    sync_preview_and_highlights(session, ui);
}

void exit_anim_studio(SessionController& session, LabUiState& ui) noexcept {
    AnimEditorState& ae = ui.anim_editor;
    if (!ae.active) {
        return;
    }

    ui.camera_cfg = ae.pre_anim_cam_cfg;
    ui.overlays.show_hitboxes = ae.pre_anim_show_hitboxes;
    ui.overlays.show_hurtboxes = ae.pre_anim_show_hurtboxes;
    ui.overlays.show_bones = ae.pre_anim_show_bones;

    ae.active = false;
    ae.playing = false;
    ae.play_accum = 0.0f;
    cancel_active_drags(ae);
    ae.hovered_axis = GizmoAxis::None;
    ae.orbit_dragging = false;
    ae.pan_dragging = false;

    ui.highlights.show_bone_gizmo = false;
    ui.highlights.show_onion_skin = false;
    ui.highlights.has_onion_prev = false;
    ui.highlights.has_onion_next = false;
    ui.highlights.override_p0_pose = false;
    ui.highlights.selected_bone = -1;
    ui.highlights.selected_bone_ry = 0u;
    ui.highlights.selected_bone_rz = 0u;
    ui.highlights.hovered_gizmo_axis = 0;
    ui.highlights.active_gizmo_axis = 0;

    session.end_move_preview();
}

void draw_anim_editor_inspector_tab(SessionController& session, LabUiState& ui) {
    AnimEditorState& ae = ui.anim_editor;
    if (!ae.active) {
        if (ui::begin_card("##AnimExitedCard", "ANIMATION STUDIO", &ui.fonts)) {
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Studio preview paused — live match active.");
            ImGui::Spacing();
            if (ui::primary_button("Enter Animation Studio", ImVec2(-1.0f, 0.0f))) {
                enter_anim_studio(session, ui);
            }
        }
        ui::end_card();
        return;
    }

    ui.studio_char_slot = std::clamp(ui.studio_char_slot, 0, static_cast<int>(sim::kCharacterCount) - 1);

    // ---- Card 1: Clip & Fighter Target + Save / Reset / Export ----
    if (ui::begin_card("##AnimTargetCard", "CLIP & FIGHTER", &ui.fonts)) {
        char cpreview[80]{};
        std::snprintf(
            cpreview, sizeof(cpreview), "%d: %s",
            ui.studio_char_slot,
            ui.content_meta.character_names[static_cast<std::size_t>(ui.studio_char_slot)].c_str());
        ImGui::SetNextItemWidth(-64.0f);
        if (ImGui::BeginCombo("Fighter##Anim", cpreview)) {
            for (int i = 0; i < static_cast<int>(sim::kCharacterCount); ++i) {
                ImGui::PushID(i);
                char item[80]{};
                std::snprintf(
                    item, sizeof(item), "%d: %s",
                    i, ui.content_meta.character_names[static_cast<std::size_t>(i)].c_str());
                const bool sel = (i == ui.studio_char_slot);
                if (ImGui::Selectable(item, sel)) {
                    ui.studio_char_slot = i;
                }
                if (sel) {
                    ImGui::SetItemDefaultFocus();
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }

        if (ui::toggle_pill("Moves (24)", !ae.clip_is_state, true)) {
            ae.clip_is_state = false;
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::toggle_pill("Core States (14)", ae.clip_is_state, true)) {
            ae.clip_is_state = true;
        }

        if (!ae.clip_is_state) {
            ui.studio_move_idx = std::clamp(ui.studio_move_idx, 1, static_cast<int>(sim::kMoveCount) - 1);
            const auto cur_mid = static_cast<sim::MoveId>(ui.studio_move_idx);
            ImGui::SetNextItemWidth(-64.0f);
            if (ImGui::BeginCombo("Clip##AnimMv", move_id_key_name(cur_mid))) {
                for (int m = 1; m < static_cast<int>(sim::kMoveCount); ++m) {
                    const auto mid = static_cast<sim::MoveId>(m);
                    const bool has_ov = session.anim_bank()
                                            .characters[static_cast<std::size_t>(ui.studio_char_slot)]
                                            .moves[static_cast<std::size_t>(m)]
                                            .has_override != 0u;
                    char lbl[64]{};
                    std::snprintf(lbl, sizeof(lbl), "%s%s", move_id_key_name(mid), has_ov ? " *" : "");
                    if (ImGui::Selectable(lbl, m == ui.studio_move_idx)) {
                        ui.studio_move_idx = m;
                    }
                }
                ImGui::EndCombo();
            }
        } else {
            ae.selected_state_idx = std::clamp(
                ae.selected_state_idx, 0, static_cast<int>(sim::kEditableAnimStateCount) - 1);
            const auto cur_st = static_cast<sim::EditableAnimState>(ae.selected_state_idx);
            ImGui::SetNextItemWidth(-64.0f);
            if (ImGui::BeginCombo("Clip##AnimSt", editable_anim_state_name(cur_st))) {
                for (int s = 0; s < static_cast<int>(sim::kEditableAnimStateCount); ++s) {
                    const auto est = static_cast<sim::EditableAnimState>(s);
                    const bool has_ov = session.anim_bank()
                                            .characters[static_cast<std::size_t>(ui.studio_char_slot)]
                                            .states[static_cast<std::size_t>(s)]
                                            .has_override != 0u;
                    char lbl[64]{};
                    std::snprintf(lbl, sizeof(lbl), "%s%s", editable_anim_state_name(est), has_ov ? " *" : "");
                    if (ImGui::Selectable(lbl, s == ae.selected_state_idx)) {
                        ae.selected_state_idx = s;
                    }
                }
                ImGui::EndCombo();
            }
        }

        ensure_working_clip_loaded(session, ui);

        const std::size_t cidx = static_cast<std::size_t>(ui.studio_char_slot);
        const auto cid = static_cast<sim::CharacterId>(cidx);

        ImGui::Spacing();
        if (ui::primary_button("Save Fighter##Anim", ImVec2(0.0f, 0.0f), true)) {
            std::string saved_path;
            const sim::CharacterDef& ch = session.rules().characters[cidx];
            if (save_character_file(
                    "data/characters",
                    ui.content_meta.character_names[cidx],
                    ch,
                    ui.studio_char_slot,
                    &saved_path,
                    &session.anim_bank().characters[cidx])) {
                ui.studio_status_msg = "Saved (+ anims): " + saved_path;
                ui.cached_char_files = list_json_files("data/characters");
            } else {
                ui.studio_status_msg = "Failed to save fighter JSON!";
            }
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::danger_button("Reset Clip##Anim", ImVec2(0.0f, 0.0f), true)) {
            cancel_active_drags(ae);
            ae.undo.push(ae.working_clip, ae.selected_kf);
            if (ae.clip_is_state) {
                session.clear_character_state_anim(cid, static_cast<sim::EditableAnimState>(ae.selected_state_idx));
            } else {
                session.clear_character_move_anim(cid, static_cast<sim::MoveId>(ui.studio_move_idx));
            }
            const sim::ActionState st_kind = preview_action_state_for(ae, ui.studio_move_idx);
            const sim::MoveId mid = preview_move_id_for(ae, ui.studio_move_idx);
            ae.working_clip = sim::resolve_fighter_clip(cid, st_kind, mid, session.rules());
            sim::sanitize_anim_clip(ae.working_clip);
            ae.selected_kf = std::clamp(
                ae.selected_kf, 0, std::max(0, static_cast<int>(ae.working_clip.keyframe_count) - 1));
            ae.playhead_frame = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)].frame;
            sync_preview_and_highlights(session, ui);
            ui.studio_status_msg = "Reset clip to built-in (Ctrl+Z to undo).";
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::ghost_button("Copy C++", ImVec2(0.0f, 0.0f), true)) {
            const std::string label = ae.clip_is_state
                                          ? editable_anim_state_name(static_cast<sim::EditableAnimState>(ae.selected_state_idx))
                                          : move_id_key_name(static_cast<sim::MoveId>(ui.studio_move_idx));
            const std::string code = format_anim_clip_cpp(label, ae.working_clip);
            SDL_SetClipboardText(code.c_str());
            ui.studio_status_msg = "Copied C++ AnimClip to clipboard.";
        }
    }
    ui::end_card();

    ensure_working_clip_loaded(session, ui);

    // ---- Card 2: 1-Click Clone to Custom Slots (Custom 1..6 = slots 6..11) ----
    if (ui::begin_card("##AnimCloneCard", "CLONE FIGHTER (+ ALL ANIMS)", &ui.fonts)) {
        const float bw = std::max(64.0f, (ImGui::GetContentRegionAvail().x - 12.0f) / 3.0f);
        const int first_custom = static_cast<int>(sim::CharacterId::Custom1);
        for (int dst = first_custom; dst < static_cast<int>(sim::kCharacterCount); ++dst) {
            const int local_idx = dst - first_custom;
            if (local_idx % 3 != 0) {
                ImGui::SameLine(0.0f, 6.0f);
            }
            char lbl[28]{};
            std::snprintf(lbl, sizeof(lbl), "-> Custom %d##AC%d", local_idx + 1, dst);
            if (ImGui::Button(lbl, ImVec2(bw, 0.0f))) {
                clone_fighter_to_custom_slot(session, ui, dst);
            }
        }
    }
    ui::end_card();

    ae.selected_kf = std::clamp(
        ae.selected_kf, 0, std::max(0, static_cast<int>(ae.working_clip.keyframe_count) - 1));
    const sim::AnimKeyframe& cur_kf = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)];
    ae.selected_bone = std::clamp(ae.selected_bone, 0, static_cast<int>(sim::kBoneCount) - 1);
    const auto sel_bone = static_cast<sim::BoneId>(ae.selected_bone);

    // ---- Card 3: Viewport Controls & 2D Humanoid Rig Picker ----
    if (ui::begin_card("##AnimViewCard", "VIEWPORT & RIG", &ui.fonts)) {
        const bool is_34 = std::fabs(ui.camera_cfg.orbit_yaw_rad - 0.34f) < 0.08f;
        const bool is_side = std::fabs(ui.camera_cfg.orbit_yaw_rad) < 0.08f;
        const bool is_front = std::fabs(ui.camera_cfg.orbit_yaw_rad - 1.5707963f) < 0.08f;

        if (ui::toggle_pill("3/4", is_34, true)) {
            ui.camera_cfg.orbit_mode = true;
            ui.camera_cfg.orbit_target = Vec3f{0.0f, 1.05f, 0.0f};
            ui.camera_cfg.orbit_yaw_rad = 0.34f;
            ui.camera_cfg.orbit_pitch_rad = 0.16f;
            ui.camera_cfg.orbit_distance = 5.4f;
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::toggle_pill("Side 2D", is_side, true)) {
            ui.camera_cfg.orbit_mode = true;
            ui.camera_cfg.orbit_target = Vec3f{0.0f, 1.05f, 0.0f};
            ui.camera_cfg.orbit_yaw_rad = 0.0f;
            ui.camera_cfg.orbit_pitch_rad = 0.04f;
            ui.camera_cfg.orbit_distance = 5.6f;
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::toggle_pill("Front", is_front, true)) {
            ui.camera_cfg.orbit_mode = true;
            ui.camera_cfg.orbit_target = Vec3f{0.0f, 1.05f, 0.0f};
            ui.camera_cfg.orbit_yaw_rad = 1.5707963f;
            ui.camera_cfg.orbit_pitch_rad = 0.10f;
            ui.camera_cfg.orbit_distance = 5.2f;
        }

        if (ui::toggle_pill("Onion", ae.show_onion_skin, true)) {
            ae.show_onion_skin = !ae.show_onion_skin;
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::toggle_pill("Hitboxes##Anim", ui.overlays.show_hitboxes, true)) {
            ui.overlays.show_hitboxes = !ui.overlays.show_hitboxes;
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::toggle_pill("Dummy", ae.show_reach_dummy, true)) {
            ae.show_reach_dummy = !ae.show_reach_dummy;
        }

        ImGui::Spacing();
        ImGui::Columns(2, "##AnimRigCols", false);
        ImGui::SetColumnWidth(0, 158.0f);
        draw_2d_rig_picker(ae, cur_kf);
        ImGui::NextColumn();

        {
            ui::ScopedFont hf(ui.fonts.heading);
            ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "%s", bone_id_name(sel_bone));
        }
        const sim::BoneId partner = mirror_bone_id(sel_bone);
        if (partner != sel_bone) {
            ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Mirror: %s", bone_id_name(partner));
        } else {
            ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Centerline");
        }
        ImGui::Spacing();
        ImGui::Checkbox("Mirror L<->R", &ae.mirror_edit);

        if (ui::ghost_button("Zero Bone", ImVec2(0.0f, 0.0f), true)) {
            ae.undo.push(ae.working_clip, ae.selected_kf);
            ae.selected_kf = find_or_insert_keyframe_at(ae.working_clip, ae.playhead_frame);
            set_bone_in_keyframe(
                ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)],
                sel_bone, sim::Vec3::zero(), 0u, 0u, 0u, ae.mirror_edit);
            commit_working_clip(session, ui);
        }

        ImGui::Spacing();
        {
            ui::ScopedFont mf(ui.fonts.mono);
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextSecondary),
                "KF #%d (f=%u)", ae.selected_kf, cur_kf.frame);
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextMuted),
                "%u / %zu keys",
                static_cast<unsigned>(ae.working_clip.keyframe_count),
                sim::kMaxKeyframesPerClip);
        }
        ImGui::Columns(1);

        ImGui::TextColored(
            ui::to_imvec4(ui::kTextMuted),
            "LMB Pick/Gizmo  |  RMB Orbit  |  MMB Pan  |  Wheel Zoom");
    }
    ui::end_card();

    // ---- Card 4: Bone Transform (RGB Axis-Coded Precision Controls) ----
    const sim::SkeletonLocalPose sampled_now = evaluate_studio_local_pose(ae);
    const sim::BoneLocalPose& cur_b = sampled_now.bones[static_cast<std::size_t>(sel_bone)];

    float rx_deg = bam_to_signed_deg(cur_b.rx);
    float ry_deg = bam_to_signed_deg(cur_b.ry);
    float rz_deg = bam_to_signed_deg(cur_b.rz);
    float ox = fx_to_f(cur_b.offset.x);
    float oy = fx_to_f(cur_b.offset.y);
    float oz = fx_to_f(cur_b.offset.z);

    bool pose_edited = false;
    auto axis_field = [&](const char* id, const char* tag, ui::UiColor col,
                          float& val, float speed, float vmin, float vmax, const char* fmt) {
        if (ui::axis_drag_float(id, tag, col, &val, speed, vmin, vmax, fmt, &ui.fonts)) {
            pose_edited = true;
        }
        if (ImGui::IsItemActivated()) {
            ae.undo.push(ae.working_clip, ae.selected_kf);
        }
    };

    if (ui::begin_card("##AnimXformCard", "BONE TRANSFORM", &ui.fonts)) {
        ui::section_label("ROTATION (DEG)", &ui.fonts);
        axis_field("##RotX", "X", ui::kAxisX, rx_deg, 1.0f, -180.0f, 180.0f, "%.1f deg");
        axis_field("##RotY", "Y", ui::kAxisY, ry_deg, 1.0f, -180.0f, 180.0f, "%.1f deg");
        axis_field("##RotZ", "Z", ui::kAxisZ, rz_deg, 1.0f, -180.0f, 180.0f, "%.1f deg");

        if (sel_bone == sim::BoneId::Pelvis || sel_bone == sim::BoneId::Root) {
            ui::section_label("ROOT / PELVIS OFFSET (M)", &ui.fonts);
            axis_field("##OffX", "X", ui::kAxisX, ox, 0.01f, -2.0f, 2.0f, "%.3f m");
            axis_field("##OffY", "Y", ui::kAxisY, oy, 0.01f, -2.0f, 2.0f, "%.3f m");
            axis_field("##OffZ", "Z", ui::kAxisZ, oz, 0.01f, -2.0f, 2.0f, "%.3f m");
        } else if (ImGui::TreeNode("Bone Offset (Advanced)")) {
            axis_field("##OffX", "X", ui::kAxisX, ox, 0.01f, -2.0f, 2.0f, "%.3f m");
            axis_field("##OffY", "Y", ui::kAxisY, oy, 0.01f, -2.0f, 2.0f, "%.3f m");
            axis_field("##OffZ", "Z", ui::kAxisZ, oz, 0.01f, -2.0f, 2.0f, "%.3f m");
            ImGui::TreePop();
        }
    }
    ui::end_card();

    if (pose_edited) {
        ae.playing = false;
        ae.selected_kf = find_or_insert_keyframe_at(ae.working_clip, ae.playhead_frame);
        ae.playhead_frame = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)].frame;
        set_bone_in_keyframe(
            ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)],
            sel_bone,
            sim::Vec3{f_to_fx(ox), f_to_fx(oy), f_to_fx(oz)},
            deg_f_to_bam(rx_deg),
            deg_f_to_bam(ry_deg),
            deg_f_to_bam(rz_deg),
            ae.mirror_edit);
        commit_working_clip(session, ui);
    }

    sync_preview_and_highlights(session, ui);
}

void draw_anim_editor_bottom_timeline(
    SessionController& session,
    LabUiState& ui,
    float disp_w,
    float disp_h,
    float drawer_w) {
    AnimEditorState& ae = ui.anim_editor;
    if (!ae.active) {
        return;
    }
    ensure_working_clip_loaded(session, ui);

    const float pf_x = (ui.ui_viewport.w > 0) ? static_cast<float>(ui.ui_viewport.x) : 0.0f;
    const float pf_y = (ui.ui_viewport.h > 0) ? static_cast<float>(ui.ui_viewport.y) : 0.0f;
    const float avail_w = std::max(540.0f, disp_w - drawer_w - 20.0f);
    const float bar_h = 262.0f;
    ImGui::SetNextWindowPos(ImVec2(pf_x + 10.0f, pf_y + std::max(60.0f, disp_h - bar_h - 10.0f)), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(avail_w, bar_h), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.95f);

    const ImGuiWindowFlags tflags =
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;

    if (!ImGui::Begin("##AnimStudioTimeline", nullptr, tflags)) {
        ImGui::End();
        return;
    }

    const int max_frame = clip_timeline_max_frame(session, ui);
    ae.playhead_frame = static_cast<uint16_t>(std::clamp<int>(ae.playhead_frame, 0, max_frame));
    ae.selected_kf = std::clamp(
        ae.selected_kf, 0, std::max(0, static_cast<int>(ae.working_clip.keyframe_count) - 1));

    // ---- Row 1: Transport, Speed Pills, Loop & Exit ----
    if (ImGui::SmallButton("|<<")) {
        ae.playing = false;
        ae.playhead_frame = 0u;
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("< Key")) {
        ae.playing = false;
        for (int i = static_cast<int>(ae.working_clip.keyframe_count) - 1; i >= 0; --i) {
            if (ae.working_clip.keyframes[static_cast<std::size_t>(i)].frame < ae.playhead_frame) {
                ae.selected_kf = i;
                ae.playhead_frame = ae.working_clip.keyframes[static_cast<std::size_t>(i)].frame;
                break;
            }
        }
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("-1f")) {
        ae.playing = false;
        if (ae.playhead_frame > 0u) {
            --ae.playhead_frame;
        }
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ui::toggle_pill(ae.playing ? "Pause" : "Play", ae.playing, true)) {
        ae.playing = !ae.playing;
        ae.play_accum = 0.0f;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::SmallButton("+1f")) {
        ae.playing = false;
        if (static_cast<int>(ae.playhead_frame) < max_frame) {
            ++ae.playhead_frame;
        }
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("Key >")) {
        ae.playing = false;
        for (int i = 0; i < static_cast<int>(ae.working_clip.keyframe_count); ++i) {
            if (ae.working_clip.keyframes[static_cast<std::size_t>(i)].frame > ae.playhead_frame) {
                ae.selected_kf = i;
                ae.playhead_frame = ae.working_clip.keyframes[static_cast<std::size_t>(i)].frame;
                break;
            }
        }
    }
    ImGui::SameLine(0.0f, 10.0f);

    auto speed_pill = [&](const char* lbl, float spd) {
        if (ui::toggle_pill(lbl, std::fabs(ae.playback_speed - spd) < 0.01f, true)) {
            ae.playback_speed = spd;
        }
    };
    speed_pill("0.25x", 0.25f);
    ImGui::SameLine(0.0f, 2.0f);
    speed_pill("0.5x", 0.5f);
    ImGui::SameLine(0.0f, 2.0f);
    speed_pill("1x", 1.0f);

    ImGui::SameLine(0.0f, 10.0f);
    ImGui::Checkbox("Loop", &ae.loop_playback);
    ImGui::SameLine(0.0f, 6.0f);
    bool clip_loop_b = (ae.working_clip.loop != 0u);
    if (ImGui::Checkbox("ClipLoop", &clip_loop_b)) {
        ae.undo.push(ae.working_clip, ae.selected_kf);
        ae.working_clip.loop = clip_loop_b ? 1u : 0u;
        commit_working_clip(session, ui);
    }

    ImGui::SameLine(0.0f, 10.0f);
    {
        char fbadge[32]{};
        std::snprintf(fbadge, sizeof(fbadge), "F %u / %d", ae.playhead_frame, max_frame);
        ui::badge_pill(fbadge, ui::kBgInput, ui::kAccentAmber, &ui.fonts, true);
    }

    ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 8.0f, avail_w - 86.0f));
    if (ui::ghost_button("Exit (F2)", ImVec2(0.0f, 0.0f), true)) {
        exit_anim_studio(session, ui);
        ImGui::End();
        return;
    }

    // ---- Row 2: Keyframe, Pose Clipboard & Undo/Redo Controls ----
    const bool can_add_key = (ae.working_clip.keyframe_count < sim::kMaxKeyframesPerClip);
    const bool can_del_key = (ae.working_clip.keyframe_count > 1u);

    if (!can_add_key) {
        ImGui::BeginDisabled();
    }
    if (ui::primary_button("+Key", ImVec2(0.0f, 0.0f), true)) {
        ae.undo.push(ae.working_clip, ae.selected_kf);
        ae.selected_kf = find_or_insert_keyframe_at(ae.working_clip, ae.playhead_frame);
        commit_working_clip(session, ui);
    }
    if (!can_add_key) {
        ImGui::EndDisabled();
    }
    ImGui::SameLine(0.0f, 4.0f);

    if (!can_del_key) {
        ImGui::BeginDisabled();
    }
    if (ui::danger_button("-Key", ImVec2(0.0f, 0.0f), true)) {
        perform_delete_selected_keyframe(session, ui);
    }
    if (!can_del_key) {
        ImGui::EndDisabled();
    }
    ImGui::SameLine(0.0f, 4.0f);

    if (!can_add_key) {
        ImGui::BeginDisabled();
    }
    if (ImGui::SmallButton("Dup")) {
        ae.undo.push(ae.working_clip, ae.selected_kf);
        sim::AnimKeyframe dup = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)];
        uint16_t target_f = static_cast<uint16_t>(std::min<int>(240, static_cast<int>(dup.frame) + 2));
        dup.frame = target_f;
        ae.working_clip.keyframes[ae.working_clip.keyframe_count++] = dup;
        sim::sanitize_anim_clip(ae.working_clip);
        for (int i = 0; i < static_cast<int>(ae.working_clip.keyframe_count); ++i) {
            if (ae.working_clip.keyframes[static_cast<std::size_t>(i)].frame == target_f) {
                ae.selected_kf = i;
                ae.playhead_frame = target_f;
            }
        }
        commit_working_clip(session, ui);
    }
    if (!can_add_key) {
        ImGui::EndDisabled();
    }

    ImGui::SameLine(0.0f, 12.0f);
    if (ImGui::SmallButton("Copy")) {
        ae.copied_pose = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)];
        ae.has_copied_pose = true;
    }
    ImGui::SameLine(0.0f, 4.0f);

    if (!ae.has_copied_pose) {
        ImGui::BeginDisabled();
    }
    if (ImGui::SmallButton("Paste")) {
        ae.undo.push(ae.working_clip, ae.selected_kf);
        ae.selected_kf = find_or_insert_keyframe_at(ae.working_clip, ae.playhead_frame);
        sim::AnimKeyframe& dst = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)];
        const uint16_t keep_f = dst.frame;
        const sim::EaseCurve keep_e = dst.ease_out;
        dst = ae.copied_pose;
        dst.frame = keep_f;
        dst.ease_out = keep_e;
        commit_working_clip(session, ui);
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::SmallButton("Paste Mir")) {
        ae.undo.push(ae.working_clip, ae.selected_kf);
        ae.selected_kf = find_or_insert_keyframe_at(ae.working_clip, ae.playhead_frame);
        sim::AnimKeyframe& dst = ae.working_clip.keyframes[static_cast<std::size_t>(ae.selected_kf)];
        const uint16_t keep_f = dst.frame;
        const sim::EaseCurve keep_e = dst.ease_out;
        dst = ae.copied_pose;
        mirror_pose_lr(dst);
        dst.frame = keep_f;
        dst.ease_out = keep_e;
        commit_working_clip(session, ui);
    }
    if (!ae.has_copied_pose) {
        ImGui::EndDisabled();
    }

    ImGui::SameLine(0.0f, 12.0f);
    ImGui::BeginDisabled(!ae.undo.can_undo());
    if (ui::ghost_button("Undo", ImVec2(0.0f, 0.0f), true)) {
        perform_undo(session, ui);
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::BeginDisabled(!ae.undo.can_redo());
    if (ui::ghost_button("Redo", ImVec2(0.0f, 0.0f), true)) {
        perform_redo(session, ui);
    }
    ImGui::EndDisabled();

    ImGui::Separator();

    // ---- Split Body: Timeline Track (Left ~68%) | Bezier Curve Graph (Right ~32%) ----
    const float body_w = ImGui::GetContentRegionAvail().x;
    const float graph_w = std::clamp(body_w * 0.32f, 235.0f, 320.0f);
    const float track_w = std::max(260.0f, body_w - graph_w - 10.0f);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    if (ImGui::BeginChild("##TimelineTrackPane", ImVec2(track_w, 0.0f), ImGuiChildFlags_None)) {
        const ImVec2 canvas_pos = ImGui::GetCursorScreenPos();
        const float canvas_w = std::max(220.0f, ImGui::GetContentRegionAvail().x);
        const float canvas_h = std::max(122.0f, ImGui::GetContentRegionAvail().y - 24.0f);
        ImGui::InvisibleButton("##TimelineCanvas", ImVec2(canvas_w, canvas_h));
        const bool hovered = ImGui::IsItemHovered();
        const ImVec2 mp = ImGui::GetIO().MousePos;

        const float pad_l = 16.0f;
        const float pad_r = 16.0f;
        const float x0 = canvas_pos.x + pad_l;
        const float x1 = canvas_pos.x + canvas_w - pad_r;
        const float ruler_y0 = canvas_pos.y;
        const float ruler_y1 = canvas_pos.y + 24.0f;
        const float track_y0 = ruler_y1 + 3.0f;
        const float track_y1 = track_y0 + 54.0f;
        const float kf_mid_y = 0.5f * (track_y0 + track_y1);
        const float hb_y0 = track_y1 + 6.0f;
        const float hb_y1 = std::min(canvas_pos.y + canvas_h - 4.0f, hb_y0 + 26.0f);

        auto frame_to_x = [&](int f) -> float {
            const float u = static_cast<float>(f) / static_cast<float>(std::max(1, max_frame));
            return x0 + u * (x1 - x0);
        };
        auto x_to_frame = [&](float x) -> uint16_t {
            const float u = std::clamp((x - x0) / std::max(1.0f, x1 - x0), 0.0f, 1.0f);
            return static_cast<uint16_t>(std::lround(u * static_cast<float>(max_frame)));
        };

        // Mouse interactions on diamonds, spans, and ruler
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            int hit_kf = -1;
            float best_d = 12.0f;
            if (mp.y >= track_y0 - 4.0f && mp.y <= track_y1 + 4.0f) {
                for (int i = 0; i < static_cast<int>(ae.working_clip.keyframe_count); ++i) {
                    const float kx = frame_to_x(static_cast<int>(ae.working_clip.keyframes[static_cast<std::size_t>(i)].frame));
                    const float d = std::fabs(mp.x - kx) + std::fabs(mp.y - kf_mid_y) * 0.6f;
                    if (d < best_d) {
                        best_d = d;
                        hit_kf = i;
                    }
                }
            }

            if (hit_kf >= 0) {
                ae.playing = false;
                ae.selected_kf = hit_kf;
                ae.playhead_frame = ae.working_clip.keyframes[static_cast<std::size_t>(hit_kf)].frame;
                ae.undo.push(ae.working_clip, ae.selected_kf);
                ae.dragging_timeline_kf = hit_kf;
            } else {
                if (mp.y >= track_y0 && mp.y <= track_y1) {
                    const uint16_t cf = x_to_frame(mp.x);
                    for (int i = 0; i + 1 < static_cast<int>(ae.working_clip.keyframe_count); ++i) {
                        const uint16_t fa = ae.working_clip.keyframes[static_cast<std::size_t>(i)].frame;
                        const uint16_t fb = ae.working_clip.keyframes[static_cast<std::size_t>(i + 1)].frame;
                        if (cf >= fa && cf <= fb) {
                            ae.selected_kf = i;
                            break;
                        }
                    }
                }
                ae.playing = false;
                ae.scrubbing_timeline = true;
                ae.playhead_frame = x_to_frame(mp.x);
            }
        }

        if (ae.dragging_timeline_kf >= 0) {
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
                ae.dragging_timeline_kf >= static_cast<int>(ae.working_clip.keyframe_count)) {
                ae.dragging_timeline_kf = -1;
            } else {
                const uint16_t nf = x_to_frame(mp.x);
                if (nf != ae.working_clip.keyframes[static_cast<std::size_t>(ae.dragging_timeline_kf)].frame) {
                    ae.dragging_timeline_kf = retime_keyframe(ae.working_clip, ae.dragging_timeline_kf, nf);
                    ae.selected_kf = ae.dragging_timeline_kf;
                    ae.playhead_frame = nf;
                    commit_working_clip(session, ui);
                }
            }
        } else if (ae.scrubbing_timeline) {
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                ae.scrubbing_timeline = false;
            } else {
                ae.playhead_frame = x_to_frame(mp.x);
            }
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 canvas_max(canvas_pos.x + canvas_w, canvas_pos.y + canvas_h);
        dl->AddRectFilled(canvas_pos, canvas_max, ui::to_col32(ui::kBgVoid), 5.0f);
        dl->AddRect(canvas_pos, canvas_max, ui::to_col32(ui::kBorderSubtle), 5.0f);

        // Ruler ticks (adaptive stride keeps 240-frame clips legible)
        dl->AddRectFilled(
            ImVec2(canvas_pos.x + 1.0f, ruler_y0 + 1.0f),
            ImVec2(canvas_pos.x + canvas_w - 1.0f, ruler_y1),
            ui::to_col32(ui::rgba_hex(0x15181Eu)));
        const int major_step =
            (max_frame > 140) ? 20 : ((max_frame > 90) ? 10 : ((max_frame > 40) ? 5 : 2));
        {
            ui::ScopedFont mono_f(ui.fonts.mono);
            for (int f = 0; f <= max_frame; ++f) {
                const float fx = frame_to_x(f);
                const bool major = (f % major_step == 0) || (f == max_frame);
                const float tick_h = major ? 9.0f : 4.0f;
                dl->AddLine(
                    ImVec2(fx, ruler_y1 - tick_h), ImVec2(fx, ruler_y1),
                    major ? ui::to_col32(ui::kBorderStrong) : ui::to_col32(ui::kBorderSubtle));
                if (major) {
                    dl->AddLine(
                        ImVec2(fx, track_y0), ImVec2(fx, hb_y1),
                        ui::to_col32(ui::kBorderSubtle.with_alpha(0.55f)));
                    char ftxt[12]{};
                    std::snprintf(ftxt, sizeof(ftxt), "%d", f);
                    dl->AddText(ImVec2(fx - 4.0f, ruler_y0 + 3.0f), ui::to_col32(ui::kTextMuted), ftxt);
                }
            }
        }

        // Keyframe track backdrop & connecting curve span bars
        dl->AddRectFilled(
            ImVec2(x0 - 4.0f, track_y0), ImVec2(x1 + 4.0f, track_y1),
            ui::to_col32(ui::rgba_hex(0x14171Du)), 4.0f);
        for (int i = 0; i + 1 < static_cast<int>(ae.working_clip.keyframe_count); ++i) {
            const float ax = frame_to_x(static_cast<int>(ae.working_clip.keyframes[static_cast<std::size_t>(i)].frame));
            const float bx = frame_to_x(static_cast<int>(ae.working_clip.keyframes[static_cast<std::size_t>(i + 1)].frame));
            const bool is_sel_span = (i == ae.selected_kf);
            dl->AddRectFilled(
                ImVec2(ax, kf_mid_y - 4.0f), ImVec2(bx, kf_mid_y + 4.0f),
                is_sel_span ? ui::to_col32(ui::kAccentOrange.with_alpha(0.85f))
                            : ui::to_col32(ui::kBorderStrong),
                2.0f);
        }

        // Draggable AE Keyframe Diamonds (Warm Amber selected / muted amber-orange unselected)
        {
            ui::ScopedFont mono_f(ui.fonts.mono);
            for (int i = 0; i < static_cast<int>(ae.working_clip.keyframe_count); ++i) {
                const uint16_t kf_f = ae.working_clip.keyframes[static_cast<std::size_t>(i)].frame;
                const float kx = frame_to_x(static_cast<int>(kf_f));
                const bool is_sel = (i == ae.selected_kf);
                const float r = is_sel ? 9.5f : 7.5f;
                const ImVec2 pts[4] = {
                    ImVec2(kx, kf_mid_y - r),
                    ImVec2(kx + r, kf_mid_y),
                    ImVec2(kx, kf_mid_y + r),
                    ImVec2(kx - r, kf_mid_y),
                };
                dl->AddConvexPolyFilled(
                    pts, 4,
                    is_sel ? ui::to_col32(ui::kAccentAmber)
                           : ui::to_col32(ui::rgba_hex(0xC26D27u)));
                dl->AddPolyline(
                    pts, 4,
                    ui::to_col32(is_sel ? ui::kTextPrimary : ui::kTextSecondary.with_alpha(0.7f)),
                    ImDrawFlags_Closed, is_sel ? 1.8f : 1.1f);
                char ktxt[12]{};
                std::snprintf(ktxt, sizeof(ktxt), "%u", kf_f);
                dl->AddText(
                    ImVec2(kx - 6.0f, kf_mid_y + 11.0f),
                    ui::to_col32(is_sel ? ui::kAccentAmber : ui::kTextSecondary),
                    ktxt);
            }
        }

        // Hitbox Active Window Reference Bar (Moves only, strictly clipped inside lane)
        const ImVec2 hb_min(x0 - 4.0f, hb_y0);
        const ImVec2 hb_max(x1 + 4.0f, hb_y1);
        dl->AddRectFilled(hb_min, hb_max, ui::to_col32(ui::rgba_hex(0x14171Du)), 4.0f);
        dl->PushClipRect(hb_min, hb_max, true);
        uint8_t timeline_phase_count = 1u;
        if (!ae.clip_is_state) {
            const auto cid = static_cast<sim::CharacterId>(
                std::clamp(ui.studio_char_slot, 0, static_cast<int>(sim::kCharacterCount) - 1));
            const auto mid = static_cast<sim::MoveId>(
                std::clamp(ui.studio_move_idx, 1, static_cast<int>(sim::kMoveCount) - 1));
            const sim::MoveDef& mv = session.rules().move(cid, mid);
            timeline_phase_count = sim::special_behavior_phase_count(mv.special_behavior);
            ae.preview_special_phase =
                std::clamp(ae.preview_special_phase, 0, static_cast<int>(timeline_phase_count) - 1);
            const uint16_t max_fr = std::max<uint16_t>(1u, mv.total_frames);
            if (sim::is_state_machine_special_behavior(mv.special_behavior)) {
                const uint8_t ph_mode = static_cast<uint8_t>(ae.preview_special_phase);
                for (uint16_t fr = 0u; fr <= max_fr; ++fr) {
                    const uint8_t mask = sim::resolve_timeline_hitbox_mask(
                        session.rules(), cid, mid, fr, ph_mode);
                    if (mask == 0u) {
                        continue;
                    }
                    const float hx0 = frame_to_x(static_cast<int>(fr));
                    const float hx1 = std::max(hx0 + 3.0f, frame_to_x(static_cast<int>(fr + 1u)));
                    if ((mask & 0x04u) != 0u) {
                        dl->AddRectFilled(
                            ImVec2(hx0, hb_y0 + 3.0f), ImVec2(hx1, hb_y1 - 3.0f),
                            ui::to_col32(ui::kAccentAmber.with_alpha(0.70f)), 1.5f);
                    }
                    if ((mask & 0x01u) != 0u) {
                        dl->AddRectFilled(
                            ImVec2(hx0, hb_y0 + 3.0f), ImVec2(hx1, hb_y1 - 3.0f),
                            ui::to_col32(ui::kStatusDanger.with_alpha(0.80f)), 1.5f);
                    }
                    if ((mask & 0x02u) != 0u) {
                        dl->AddRectFilled(
                            ImVec2(hx0, hb_y0 + 3.0f), ImVec2(hx1, hb_y1 - 3.0f),
                            IM_COL32(198, 72, 245, 200), 1.5f);
                    }
                }
            } else {
                for (uint8_t h = 0u; h < mv.hitbox_count && h < sim::kMaxHitboxesPerMove; ++h) {
                    const sim::HitboxDef& hb = mv.hitboxes[h];
                    const float hx0 = frame_to_x(static_cast<int>(hb.start_frame));
                    const float hx1 = std::max(hx0 + 4.0f, frame_to_x(static_cast<int>(hb.end_frame)));
                    const ImU32 col = (hb.is_grab != 0u)
                                          ? IM_COL32(198, 72, 245, 200)
                                          : ui::to_col32(ui::kStatusDanger.with_alpha(0.80f));
                    dl->AddRectFilled(ImVec2(hx0, hb_y0 + 3.0f), ImVec2(hx1, hb_y1 - 3.0f), col, 2.0f);
                }
            }
            char hb_lbl[48]{};
            if (timeline_phase_count > 1u) {
                std::snprintf(
                    hb_lbl, sizeof(hb_lbl), "Hitbox Active Frames (Phase %d/%u)",
                    ae.preview_special_phase, static_cast<unsigned>(timeline_phase_count - 1u));
            } else {
                std::snprintf(hb_lbl, sizeof(hb_lbl), "Hitbox Active Frames");
            }
            dl->AddText(ImVec2(x0, hb_y0 + 4.0f), ui::to_col32(ui::kTextSecondary), hb_lbl);
        } else {
            dl->AddText(ImVec2(x0, hb_y0 + 4.0f), ui::to_col32(ui::kTextMuted), "Core State Animation");
        }
        dl->PopClipRect();

        // Playhead vertical needle + top handle in Signal Orange
        const float phx = frame_to_x(static_cast<int>(ae.playhead_frame));
        dl->AddLine(ImVec2(phx, ruler_y0), ImVec2(phx, hb_y1), ui::to_col32(ui::kAccentOrange), 2.0f);
        dl->AddTriangleFilled(
            ImVec2(phx - 6.0f, ruler_y0 + 1.0f),
            ImVec2(phx + 6.0f, ruler_y0 + 1.0f),
            ImVec2(phx, ruler_y0 + 10.0f),
            ui::to_col32(ui::kAccentOrange));

        if (timeline_phase_count > 1u) {
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Hitbox Phase:");
            for (int ph = 0; ph < static_cast<int>(timeline_phase_count); ++ph) {
                ImGui::SameLine(0.0f, 4.0f);
                char pbtn[24]{};
                std::snprintf(pbtn, sizeof(pbtn), "P%d##HBPhase", ph);
                const bool active_ph = (ae.preview_special_phase == ph);
                if (active_ph) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ui::to_imvec4(ui::kAccentAmber));
                    ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(ui::kBgVoid));
                }
                if (ImGui::SmallButton(pbtn)) {
                    ae.preview_special_phase = ph;
                }
                if (active_ph) {
                    ImGui::PopStyleColor(2);
                }
            }
            ImGui::SameLine(0.0f, 12.0f);
        }
        ImGui::TextColored(
            ui::to_imvec4(ui::kTextMuted),
            "Drag diamonds to retime  |  Click span for Bezier  |  Space Play  |  Ctrl+Z/Y Undo/Redo  |  Del Remove");
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 8.0f);

    if (ImGui::BeginChild("##BezierCurvePane", ImVec2(graph_w, 0.0f), ImGuiChildFlags_None)) {
        draw_bezier_curve_graph(session, ui);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::End();
    sync_preview_and_highlights(session, ui);
}

void tick_anim_studio_playback(
    SessionController& session,
    LabUiState& ui,
    float dt_sec) noexcept {
    AnimEditorState& ae = ui.anim_editor;
    if (!ae.active) {
        return;
    }
    if (ae.playing && dt_sec > 0.0f) {
        const int max_frame = clip_timeline_max_frame(session, ui);
        ae.play_accum += dt_sec * 60.0f * ae.playback_speed;
        const int step = static_cast<int>(ae.play_accum);
        if (step > 0) {
            ae.play_accum -= static_cast<float>(step);
            int next_f = static_cast<int>(ae.playhead_frame) + step;
            if (next_f > max_frame) {
                if (ae.loop_playback) {
                    next_f = (max_frame > 0) ? (next_f % (max_frame + 1)) : 0;
                } else {
                    next_f = max_frame;
                    ae.playing = false;
                }
            }
            ae.playhead_frame = static_cast<uint16_t>(std::clamp(next_f, 0, max_frame));
        }
    }
    sync_preview_and_highlights(session, ui);
}

void handle_anim_viewport_input(
    SessionController& session,
    LabUiState& ui,
    const ArenaCamera& camera,
    const PresentationViewport& pixel_pv) {
    AnimEditorState& ae = ui.anim_editor;
    const int vp_w = (pixel_pv.w > 0) ? pixel_pv.w : pixel_pv.full_w;
    const int vp_h = (pixel_pv.h > 0) ? pixel_pv.h : pixel_pv.full_h;
    if (!ae.active || vp_w <= 0 || vp_h <= 0) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();

    // Keyboard shortcuts (when not typing in a text field)
    if (!io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
            ae.playing = !ae.playing;
            ae.play_accum = 0.0f;
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
            if (io.KeyShift) {
                perform_redo(session, ui);
            } else {
                perform_undo(session, ui);
            }
        } else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) {
            perform_redo(session, ui);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            perform_delete_selected_keyframe(session, ui);
        }
    }

    float mx = 0.0f;
    float my = 0.0f;
    translate_mouse_to_viewport_pixels(
        io.MousePos.x, io.MousePos.y,
        io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y,
        pixel_pv, mx, my);

    sim::SkeletonLocalPose local_pose{};
    const sim::SkeletonWorldPose pose = evaluate_studio_world_pose(session, ui, &local_pose);
    const auto sel_bone = static_cast<sim::BoneId>(
        std::clamp(ae.selected_bone, 0, static_cast<int>(sim::kBoneCount) - 1));
    const sim::BoneLocalPose& sel_local = local_pose.bones[static_cast<std::size_t>(sel_bone)];

    Vec3f ray_o{};
    Vec3f ray_d{};
    camera.screen_point_to_ray(mx, my, vp_w, vp_h, ray_o, ray_d);

    const bool any_viewport_drag =
        (ae.active_axis != GizmoAxis::None) || ae.orbit_dragging || ae.pan_dragging;

    // 1. Mouse wheel zoom when over viewport
    if (!io.WantCaptureMouse && std::fabs(io.MouseWheel) > 1e-4f) {
        ui.camera_cfg.orbit_mode = true;
        ui.camera_cfg.orbit_distance = std::clamp(
            ui.camera_cfg.orbit_distance - io.MouseWheel * 0.45f, 2.2f, 16.0f);
    }

    // 2. RMB Orbit & MMB Pan
    if (!io.WantCaptureMouse && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        ae.orbit_dragging = true;
        ae.last_mouse_x = mx;
        ae.last_mouse_y = my;
    }
    if (ae.orbit_dragging) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            ae.orbit_dragging = false;
        } else {
            const float dx = mx - ae.last_mouse_x;
            const float dy = my - ae.last_mouse_y;
            ae.last_mouse_x = mx;
            ae.last_mouse_y = my;
            ui.camera_cfg.orbit_mode = true;
            ui.camera_cfg.orbit_yaw_rad -= dx * 0.007f;
            ui.camera_cfg.orbit_pitch_rad = std::clamp(
                ui.camera_cfg.orbit_pitch_rad + dy * 0.007f, -1.25f, 1.25f);
        }
    }

    if (!io.WantCaptureMouse && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
        ae.pan_dragging = true;
        ae.last_mouse_x = mx;
        ae.last_mouse_y = my;
    }
    if (ae.pan_dragging) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            ae.pan_dragging = false;
        } else {
            const float dx = mx - ae.last_mouse_x;
            const float dy = my - ae.last_mouse_y;
            ae.last_mouse_x = mx;
            ae.last_mouse_y = my;
            const float scale = ui.camera_cfg.orbit_distance * 0.0018f;
            const float cy = std::cos(ui.camera_cfg.orbit_yaw_rad);
            const float sy = std::sin(ui.camera_cfg.orbit_yaw_rad);
            // Right vector in orbit XZ plane is (cos(yaw), 0, -sin(yaw))
            ui.camera_cfg.orbit_target.x -= dx * scale * cy;
            ui.camera_cfg.orbit_target.z += dx * scale * sy;
            ui.camera_cfg.orbit_target.y = std::clamp(ui.camera_cfg.orbit_target.y + dy * scale, -2.0f, 5.0f);
        }
    }

    // 3. Hover feedback when idle over viewport
    if (!any_viewport_drag) {
        if (!io.WantCaptureMouse) {
            ae.hovered_axis = pick_gizmo_axis(
                ray_o, ray_d, pose, sel_bone, 0.42f, sel_local.ry, sel_local.rz);
        } else {
            ae.hovered_axis = GizmoAxis::None;
        }
    }

    // 4. LMB Click: gizmo axis drag OR bone ray picking
    if (!io.WantCaptureMouse && !ae.orbit_dragging && !ae.pan_dragging &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const GizmoAxis hit_axis = pick_gizmo_axis(
            ray_o, ray_d, pose, sel_bone, 0.42f, sel_local.ry, sel_local.rz);
        if (hit_axis != GizmoAxis::None) {
            ae.playing = false;
            ae.undo.push(ae.working_clip, ae.selected_kf);
            ae.drag_kf_idx = find_or_insert_keyframe_at(ae.working_clip, ae.playhead_frame);
            ae.selected_kf = ae.drag_kf_idx;
            ae.playhead_frame = ae.working_clip.keyframes[static_cast<std::size_t>(ae.drag_kf_idx)].frame;
            ae.active_axis = hit_axis;
            ae.drag_start_ray_o = ray_o;
            ae.drag_start_ray_d = ray_d;
            ae.drag_start_mouse_x = mx;
            ae.drag_start_mouse_y = my;
            ae.drag_start_key = get_bone_in_keyframe(
                ae.working_clip.keyframes[static_cast<std::size_t>(ae.drag_kf_idx)], sel_bone);
            ae.drag_parent_rot = gizmo_parent_world_rot(pose, sel_bone);
            const sim::Vec3 piv = pose.bones[static_cast<std::size_t>(sel_bone)].pos;
            ae.drag_pivot = Vec3f{fx_to_f(piv.x), fx_to_f(piv.y), fx_to_f(piv.z)};
        } else {
            const int picked = pick_bone_from_ray(ray_o, ray_d, pose);
            if (picked >= 0) {
                ae.selected_bone = picked;
            }
        }
    }

    // 5. Active Gizmo Drag Update (dirty-gated so static hold never spams commit_working_clip)
    if (ae.active_axis != GizmoAxis::None) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            ae.active_axis = GizmoAxis::None;
        } else {
            sim::Vec3 off = ae.drag_start_key.offset;
            sim::Angle16 rx = ae.drag_start_key.rx;
            sim::Angle16 ry = ae.drag_start_key.ry;
            sim::Angle16 rz = ae.drag_start_key.rz;

            if (ae.active_axis == GizmoAxis::RotX ||
                ae.active_axis == GizmoAxis::RotY ||
                ae.active_axis == GizmoAxis::RotZ) {
                const float deg_delta = compute_gizmo_rotation_delta_deg(
                    ae.active_axis,
                    ae.drag_pivot,
                    ae.drag_parent_rot,
                    ae.drag_start_ray_o,
                    ae.drag_start_ray_d,
                    ray_o,
                    ray_d,
                    mx - ae.drag_start_mouse_x,
                    my - ae.drag_start_mouse_y,
                    ae.drag_start_key.ry,
                    ae.drag_start_key.rz);
                const sim::Angle16 bam_delta = deg_f_to_bam(deg_delta);
                if (ae.active_axis == GizmoAxis::RotX) {
                    rx = static_cast<sim::Angle16>(rx + bam_delta);
                } else if (ae.active_axis == GizmoAxis::RotY) {
                    ry = static_cast<sim::Angle16>(ry + bam_delta);
                } else {
                    rz = static_cast<sim::Angle16>(rz + bam_delta);
                }
            } else if (ae.active_axis == GizmoAxis::MoveX || ae.active_axis == GizmoAxis::MoveY) {
                const sim::Vec3 d = compute_gizmo_move_delta(
                    ae.active_axis,
                    ae.drag_pivot,
                    ae.drag_start_ray_o,
                    ae.drag_start_ray_d,
                    ray_o,
                    ray_d);
                off = off + d;
            }

            if (ae.drag_kf_idx >= 0 && ae.drag_kf_idx < static_cast<int>(ae.working_clip.keyframe_count)) {
                const sim::BoneKey cur_key = get_bone_in_keyframe(
                    ae.working_clip.keyframes[static_cast<std::size_t>(ae.drag_kf_idx)], sel_bone);
                const bool value_changed =
                    (cur_key.offset.x.raw != off.x.raw) ||
                    (cur_key.offset.y.raw != off.y.raw) ||
                    (cur_key.offset.z.raw != off.z.raw) ||
                    (cur_key.rx != rx) || (cur_key.ry != ry) || (cur_key.rz != rz);
                if (value_changed) {
                    set_bone_in_keyframe(
                        ae.working_clip.keyframes[static_cast<std::size_t>(ae.drag_kf_idx)],
                        sel_bone, off, rx, ry, rz, ae.mirror_edit);
                    commit_working_clip(session, ui);
                }
            }
        }
    }

    sync_preview_and_highlights(session, ui);
}

}  // namespace edgecase::app
