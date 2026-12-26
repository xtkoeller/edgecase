#include "app/anim_gizmo.hpp"
#include "app/app_icon.hpp"
#include "app/audio.hpp"
#include "app/audio_config.hpp"
#include "app/music_io.hpp"
#include "app/music_synth.hpp"
#include "app/voice_synth.hpp"
#include "app/camera.hpp"
#include "app/content_io.hpp"
#include "app/controls_config.hpp"
#include "app/crash_log.hpp"
#include "app/display_config.hpp"
#include "app/fighter_meshes.hpp"
#include "app/game_ui_state.hpp"
#include "app/input_driver.hpp"
#include "app/item_meshes.hpp"
#include "app/move_list_data.hpp"
#include "app/renderer.hpp"
#include "app/stage_meshes.hpp"
#include "app/rumble.hpp"
#include "app/online_config.hpp"
#include "app/potg.hpp"
#include "app/session_controller.hpp"
#include "net/transport.hpp"
#include "app/ui_theme_tokens.hpp"
#include "app/updater.hpp"
#include "app/user_paths.hpp"
#include "app/version.hpp"
#include "app/vfx.hpp"
#include "sim/anim.hpp"
#include "sim/anim_bank.hpp"
#include "sim/fixed.hpp"
#include "sim/items.hpp"
#include "sim/rules.hpp"
#include "sim/sim.hpp"
#include "sim/stage.hpp"
#include "sim/state.hpp"
#include "tests/test_harness.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <string_view>

using namespace edgecase::app;
using namespace edgecase::sim;

namespace {

bool is_mat4_finite(const Mat4& mat) noexcept {
    for (float v : mat.m) {
        if (!std::isfinite(v)) {
            return false;
        }
    }
    return true;
}

float max_abs_sample(const std::array<float, 1024>& buf) noexcept {
    float peak = 0.0f;
    for (float v : buf) {
        const float a = std::fabs(v);
        if (a > peak) {
            peak = a;
        }
    }
    return peak;
}

}  // namespace

EDGECASE_TEST(test_arena_camera_framing_clamping_and_zero_viewport) {
    const SimRules rules = SimRules::defaults();
    const StageDef& stage = rules.stage(StageId::Arena);
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    GameState close_s = init_game_state(1u, 2u, roster, 0u, rules);
    close_s.fighters[0].pos = Vec2{Fixed32::from_int(-1), Fixed32::zero()};
    close_s.fighters[1].pos = Vec2{Fixed32::from_int(1), Fixed32::zero()};

    ArenaCamera cam_close{};
    for (int i = 0; i < 60; ++i) {
        cam_close.update(close_s, stage, 1.0f / 60.0f);
    }

    GameState wide_s = close_s;
    wide_s.fighters[0].pos = Vec2{Fixed32::from_int(-14), Fixed32::zero()};
    wide_s.fighters[1].pos = Vec2{Fixed32::from_int(14), Fixed32::from_int(8)};

    ArenaCamera cam_wide{};
    for (int i = 0; i < 60; ++i) {
        cam_wide.update(wide_s, stage, 1.0f / 60.0f);
    }

    EXPECT_TRUE(cam_wide.eye().z > cam_close.eye().z + 4.0f);
    EXPECT_TRUE(cam_close.eye().z >= 14.0f && cam_close.eye().z <= 52.0f);
    EXPECT_TRUE(cam_wide.eye().z >= 14.0f && cam_wide.eye().z <= 52.0f);

    // Extreme off-screen positions stay clamped inside z <= 52.0f
    GameState extreme_s = close_s;
    extreme_s.fighters[0].pos = Vec2{Fixed32::from_int(-31), Fixed32::from_int(-17)};
    extreme_s.fighters[1].pos = Vec2{Fixed32::from_int(31), Fixed32::from_int(27)};
    ArenaCamera cam_ext{};
    for (int i = 0; i < 60; ++i) {
        cam_ext.update(extreme_s, stage, 1.0f / 60.0f);
    }
    EXPECT_TRUE(cam_ext.eye().z >= 14.0f && cam_ext.eye().z <= 52.0f);

    // Review Focus #5: Zero/minimized viewport (0x0) produces finite matrices (no NaN/Inf)
    EXPECT_TRUE(is_mat4_finite(cam_close.proj_matrix(0, 0)));
    EXPECT_TRUE(is_mat4_finite(cam_close.view_proj(0, 0)));
    EXPECT_TRUE(is_mat4_finite(cam_close.view_proj(1280, 0)));
    EXPECT_TRUE(is_mat4_finite(cam_close.view_proj(1280, 720)));

    // Manual lock mode holds exact target and zoom
    CameraConfig manual{};
    manual.manual_lock = true;
    manual.manual_x = 3.5f;
    manual.manual_y = 2.25f;
    manual.manual_z = 21.0f;
    cam_close.set_config(manual);
    cam_close.update(wide_s, stage, 1.0f / 60.0f);
    EXPECT_TRUE(std::fabs(cam_close.eye().x - 3.5f) < 0.01f);
    EXPECT_TRUE(std::fabs(cam_close.eye().z - 21.0f) < 0.01f);
}

EDGECASE_TEST(test_feel_audio_state_diff_triggers_and_dsp_bounds) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    const GameState base = init_game_state(1u, 2u, roster, 4u, rules);

    auto check_cue_diff = [&](const GameState& prev, const GameState& curr) {
        FeelAudio audio{};
        audio.on_state_step(prev, curr);
        EXPECT_TRUE(audio.last_triggered_count() >= 1u);
        std::array<float, 1024> buf{};
        audio.mix_samples(buf.data(), buf.size());
        const float peak = max_abs_sample(buf);
        EXPECT_TRUE(peak > 0.001f);
        EXPECT_TRUE(peak <= 1.0f);
        for (float v : buf) {
            EXPECT_TRUE(std::isfinite(v));
            EXPECT_TRUE(v >= -1.0f && v <= 1.0f);
        }
    };

    // Identical states trigger 0 cues and mix exact silence
    {
        FeelAudio audio{};
        audio.on_state_step(base, base);
        EXPECT_EQ(audio.last_triggered_count(), 0u);
        std::array<float, 1024> buf{};
        audio.mix_samples(buf.data(), buf.size());
        EXPECT_TRUE(max_abs_sample(buf) == 0.0f);
    }

    // 1. Hitlag entry
    {
        GameState curr = base;
        curr.fighters[1].action_state = ActionState::Hitlag;
        curr.fighters[1].hitlag_frames = 6u;
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(80, 100), Fixed32::from_ratio(40, 100)};
        check_cue_diff(base, curr);
    }
    // 2. Shield block (shieldstun increase)
    {
        GameState prev = base;
        prev.fighters[1].action_state = ActionState::Shield;
        GameState curr = prev;
        curr.fighters[1].shieldstun_frames = 8u;
        check_cue_diff(prev, curr);
    }
    // 3. ShieldBreak
    {
        GameState curr = base;
        curr.fighters[1].action_state = ActionState::ShieldBreak;
        check_cue_diff(base, curr);
    }
    // 4. Jump
    {
        GameState curr = base;
        curr.fighters[0].action_state = ActionState::Jump;
        check_cue_diff(base, curr);
    }
    // 5. LedgeGrab
    {
        GameState curr = base;
        curr.fighters[0].action_state = ActionState::LedgeHang;
        check_cue_diff(base, curr);
    }
    // 6. Projectile spawn
    {
        GameState curr = base;
        curr.projectiles[0].active = 1u;
        check_cue_diff(base, curr);
    }
    // 7. KO (transition to Respawn)
    {
        GameState curr = base;
        curr.fighters[1].action_state = ActionState::Respawn;
        check_cue_diff(base, curr);
    }

    // Mute outputs exact 0.0f even with active voices
    {
        FeelAudio audio{};
        audio.trigger_cue(SoundCue::KO, 1.0f);
        audio.set_muted(true);
        std::array<float, 1024> buf{};
        audio.mix_samples(buf.data(), buf.size());
        EXPECT_TRUE(max_abs_sample(buf) == 0.0f);
    }
}

EDGECASE_TEST(test_procedural_mesh_outward_winding_and_normals) {
    // Review Fix (Critical #1): Every procedural convex mesh (box, prism, sphere, octahedron)
    // centered on the origin must have outward-facing triangle winding & normals:
    // dot(centroid, cross(b-a, c-a)) > 0 and dot(centroid, vertex_normal) > 0 for every triangle.
    auto check_mesh_outward = [](const std::vector<MeshVertex>& verts) {
        EXPECT_TRUE(!verts.empty());
        EXPECT_EQ(verts.size() % 3u, static_cast<std::size_t>(0));
        for (std::size_t i = 0; i < verts.size(); i += 3u) {
            const MeshVertex& a = verts[i];
            const MeshVertex& b = verts[i + 1u];
            const MeshVertex& c = verts[i + 2u];
            const float cx = (a.px + b.px + c.px) / 3.0f;
            const float cy = (a.py + b.py + c.py) / 3.0f;
            const float cz = (a.pz + b.pz + c.pz) / 3.0f;

            const float e1x = b.px - a.px, e1y = b.py - a.py, e1z = b.pz - a.pz;
            const float e2x = c.px - a.px, e2y = c.py - a.py, e2z = c.pz - a.pz;
            const float nx = e1y * e2z - e1z * e2y;
            const float ny = e1z * e2x - e1x * e2z;
            const float nz = e1x * e2y - e1y * e2x;

            const float winding_dot = cx * nx + cy * ny + cz * nz;
            const float normal_dot = cx * a.nx + cy * a.ny + cz * a.nz;
            EXPECT_TRUE(winding_dot > 0.0f);
            EXPECT_TRUE(normal_dot > 0.0f);
        }
    };

    check_mesh_outward(build_unit_box_mesh());
    check_mesh_outward(build_unit_prism_mesh());
    check_mesh_outward(build_unit_sphere_mesh());
    check_mesh_outward(build_unit_octa_mesh());
    const std::vector<MeshVertex> taper = build_unit_taper_mesh();
    EXPECT_EQ(taper.size(), static_cast<std::size_t>(96));
    check_mesh_outward(taper);
    for (const MeshVertex& v : taper) {
        const float nlen = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
        EXPECT_TRUE(std::fabs(nlen - 1.0f) < 1e-4f);
    }
}

EDGECASE_TEST(test_gamepad_slot_table_non_compacting_unplug_and_6_slots) {
    // Review Fix (Important #2 & #5): Unplugging GP0 must NOT shift GP1 into slot 0 (no controller stealing),
    // and all 6 slots (0..5) must be supported for 6-player Local Versus.
    GamepadSlotTable tbl{};
    const int s0 = tbl.add_device(100u, "Pad A");
    const int s1 = tbl.add_device(200u, "Pad B");
    const int s2 = tbl.add_device(300u, "Pad C");
    const int s3 = tbl.add_device(400u, "Pad D");
    const int s4 = tbl.add_device(500u, "Pad E");
    const int s5 = tbl.add_device(600u, "Pad F");
    EXPECT_EQ(s0, 0);
    EXPECT_EQ(s1, 1);
    EXPECT_EQ(s2, 2);
    EXPECT_EQ(s3, 3);
    EXPECT_EQ(s4, 4);
    EXPECT_EQ(s5, 5);
    EXPECT_EQ(tbl.connected_count(), static_cast<std::size_t>(6));

    // Unplug Pad A (slot 0) -> Pad B MUST stay at slot 1, Pad F MUST stay at slot 5!
    const int removed = tbl.remove_device(100u);
    EXPECT_EQ(removed, 0);
    EXPECT_TRUE(!tbl.is_connected(0));
    EXPECT_TRUE(tbl.is_connected(1));
    EXPECT_EQ(tbl.instance_id(1), static_cast<uint32_t>(200u));
    EXPECT_TRUE(tbl.is_connected(5));
    EXPECT_EQ(tbl.instance_id(5), static_cast<uint32_t>(600u));
    EXPECT_EQ(tbl.connected_count(), static_cast<std::size_t>(5));

    // Plugging in a new Pad G reuses free slot 0 without disturbing slots 1..5
    const int s_new = tbl.add_device(700u, "Pad G");
    EXPECT_EQ(s_new, 0);
    EXPECT_EQ(tbl.instance_id(0), static_cast<uint32_t>(700u));
    EXPECT_EQ(tbl.instance_id(1), static_cast<uint32_t>(200u));
}

EDGECASE_TEST(test_high_refresh_render_interpolation_and_snap_guards) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const GameState base = init_game_state(1u, 2u, roster, 4u, rules);

    auto det3 = [](const std::array<float, 9>& m) -> float {
        return m[0] * (m[4] * m[8] - m[5] * m[7])
             - m[1] * (m[3] * m[8] - m[5] * m[6])
             + m[2] * (m[3] * m[7] - m[4] * m[6]);
    };

    // 1. Smooth fighter motion: midpoint at alpha = 0.5f, all 19 bone rot matrices orthonormal (det ~ +1)
    FighterState prev_f = base.fighters[0];
    prev_f.pos = Vec2{Fixed32::zero(), Fixed32::zero()};
    prev_f.action_state = ActionState::Run;
    prev_f.state_frame = 2u;
    prev_f.facing = 1;

    FighterState curr_f = prev_f;
    curr_f.pos = Vec2{Fixed32::from_ratio(30, 100), Fixed32::zero()};
    curr_f.state_frame = 3u;

    const RenderSkeletonPose mid = interpolate_fighter_pose(prev_f, curr_f, rules, 0.5f);
    EXPECT_TRUE(!mid.snapped);
    EXPECT_TRUE(std::fabs(mid.root_pos.x - 0.15f) < 0.001f);
    for (std::size_t b = 0; b < kBoneCount; ++b) {
        const float d = det3(mid.bones[b].rot);
        EXPECT_TRUE(std::fabs(d - 1.0f) < 0.01f);
    }

    // 2. Endpoints: alpha = 0.0f matches prev; alpha = 1.0f matches curr
    const RenderSkeletonPose at0 = interpolate_fighter_pose(prev_f, curr_f, rules, 0.0f);
    const RenderSkeletonPose at1 = interpolate_fighter_pose(prev_f, curr_f, rules, 1.0f);
    EXPECT_TRUE(std::fabs(at0.root_pos.x - 0.0f) < 0.001f);
    EXPECT_TRUE(std::fabs(at1.root_pos.x - 0.30f) < 0.001f);
    EXPECT_TRUE(at1.snapped);

    // 3. Teleport snap guards (Review Focus #1): Respawn, LedgeHang, and >2.5u jump snap to curr
    {
        FighterState resp_curr = prev_f;
        resp_curr.action_state = ActionState::Respawn;
        resp_curr.pos = Vec2{Fixed32::zero(), Fixed32::from_int(6)};
        const RenderSkeletonPose p = interpolate_fighter_pose(prev_f, resp_curr, rules, 0.5f);
        EXPECT_TRUE(p.snapped);
        EXPECT_TRUE(std::fabs(p.root_pos.y - 6.0f) < 0.001f);
    }
    {
        FighterState ledge_curr = prev_f;
        ledge_curr.action_state = ActionState::LedgeHang;
        ledge_curr.pos = Vec2{Fixed32::from_int(-8), Fixed32::from_ratio(-20, 100)};
        const RenderSkeletonPose p = interpolate_fighter_pose(prev_f, ledge_curr, rules, 0.5f);
        EXPECT_TRUE(p.snapped);
        EXPECT_TRUE(std::fabs(p.root_pos.x - (-8.0f)) < 0.001f);
    }
    {
        FighterState warp_curr = prev_f;
        warp_curr.pos = Vec2{Fixed32::from_int(4), Fixed32::zero()};
        const RenderSkeletonPose p = interpolate_fighter_pose(prev_f, warp_curr, rules, 0.5f);
        EXPECT_TRUE(p.snapped);
        EXPECT_TRUE(std::fabs(p.root_pos.x - 4.0f) < 0.001f);
    }

    // 4. Facing flip (1 -> -1): root_pos interpolates cleanly and Head rot stays orthonormal (never squashed to det=0)
    {
        FighterState flip_curr = curr_f;
        flip_curr.facing = -1;
        const RenderSkeletonPose p = interpolate_fighter_pose(prev_f, flip_curr, rules, 0.5f);
        EXPECT_TRUE(!p.snapped);
        EXPECT_TRUE(std::fabs(p.root_pos.x - 0.15f) < 0.001f);
        const float head_det = det3(p.bones[static_cast<std::size_t>(BoneId::Head)].rot);
        EXPECT_TRUE(std::fabs(head_det - 1.0f) < 0.01f);
    }

    // 5. Projectile interpolation: smooth travel vs newly spawned snap
    {
        ProjectileState prev_p{};
        prev_p.active = 1u;
        prev_p.owner = 0;
        prev_p.move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        prev_p.pos = Vec2{Fixed32::from_int(1), Fixed32::from_int(2)};

        ProjectileState curr_p = prev_p;
        curr_p.pos = Vec2{Fixed32::from_ratio(160, 100), Fixed32::from_int(2)};

        const Vec3f p_mid = interpolate_projectile_pos(prev_p, curr_p, 0.5f);
        EXPECT_TRUE(std::fabs(p_mid.x - 1.30f) < 0.001f);
        EXPECT_TRUE(std::fabs(p_mid.y - 2.0f) < 0.001f);

        ProjectileState inactive_prev{};
        inactive_prev.active = 0u;
        inactive_prev.pos = Vec2{Fixed32::from_int(-10), Fixed32::zero()};
        const Vec3f p_spawn = interpolate_projectile_pos(inactive_prev, curr_p, 0.5f);
        EXPECT_TRUE(std::fabs(p_spawn.x - 1.60f) < 0.001f);
    }

    // 6. Idle phase offset propagation matches sim::sample_fighter_pose identically for slots 0 & 1
    {
        FighterState idle_f{};
        idle_f.active = 1u;
        idle_f.character_id = CharacterId::Base;
        idle_f.facing = 1;
        idle_f.action_state = ActionState::Idle;
        idle_f.state_frame = 0u;

        const RenderSkeletonPose r0 = interpolate_fighter_pose(idle_f, idle_f, rules, 1.0f, 0u);
        const RenderSkeletonPose r1 =
            interpolate_fighter_pose(idle_f, idle_f, rules, 1.0f, kIdleSlotPhaseStep);
        const SkeletonWorldPose s1 =
            sample_fighter_pose(idle_f, rules, kIdleSlotPhaseStep);
        const std::size_t pelvis = static_cast<std::size_t>(BoneId::Pelvis);
        const std::size_t hand_r = static_cast<std::size_t>(BoneId::HandR);
        const float s1_hand_y = static_cast<float>(s1.bones[hand_r].pos.y.raw) / 65536.0f;
        EXPECT_TRUE(std::fabs(r1.bones[hand_r].pos.y - s1_hand_y) < 0.0005f);
        const bool differs =
            std::fabs(r0.bones[pelvis].pos.y - r1.bones[pelvis].pos.y) > 0.001f ||
            std::fabs(r0.bones[hand_r].pos.y - r1.bones[hand_r].pos.y) > 0.001f;
        EXPECT_TRUE(differs);
    }
}

EDGECASE_TEST(test_controls_config_json_roundtrip_and_corrupt_fallback) {
    ControlsConfig orig = ControlsConfig::defaults();
    orig.profiles[0].keyboard.jump = KeyCode::W;
    orig.profiles[0].keyboard.attack = KeyCode::Z;
    orig.profiles[0].keyboard.walk_stick_mag = 55;
    orig.profiles[0].keyboard.tap_jump = 1u;

    orig.profiles[1].gamepad.jump_mask = gamepad_bit(GamepadButton::South);
    orig.profiles[1].gamepad.attack_mask = gamepad_bit(GamepadButton::West);
    orig.profiles[1].gamepad.deadzone = 7000;
    orig.profiles[1].gamepad.invert_y = 1u;
    orig.profiles[1].gamepad.dpad_as_stick = 0u;
    orig.profiles[1].gamepad.tap_jump = 0u;

    const std::string json_text = serialize_controls_json(orig);
    EXPECT_TRUE(!json_text.empty());

    ControlsConfig roundtrip{};
    EXPECT_TRUE(deserialize_controls_json(json_text, roundtrip));
    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        const auto& ek = orig.profiles[i].keyboard;
        const auto& ak = roundtrip.profiles[i].keyboard;
        EXPECT_EQ(static_cast<int>(ak.move_left), static_cast<int>(ek.move_left));
        EXPECT_EQ(static_cast<int>(ak.move_right), static_cast<int>(ek.move_right));
        EXPECT_EQ(static_cast<int>(ak.move_up), static_cast<int>(ek.move_up));
        EXPECT_EQ(static_cast<int>(ak.move_down), static_cast<int>(ek.move_down));
        EXPECT_EQ(static_cast<int>(ak.walk_modifier), static_cast<int>(ek.walk_modifier));
        EXPECT_EQ(static_cast<int>(ak.jump), static_cast<int>(ek.jump));
        EXPECT_EQ(static_cast<int>(ak.attack), static_cast<int>(ek.attack));
        EXPECT_EQ(static_cast<int>(ak.special), static_cast<int>(ek.special));
        EXPECT_EQ(static_cast<int>(ak.shield), static_cast<int>(ek.shield));
        EXPECT_EQ(static_cast<int>(ak.grab), static_cast<int>(ek.grab));
        EXPECT_EQ(static_cast<int>(ak.taunt), static_cast<int>(ek.taunt));
        EXPECT_EQ(static_cast<int>(ak.walk_stick_mag), static_cast<int>(ek.walk_stick_mag));
        EXPECT_EQ(static_cast<int>(ak.tap_jump), static_cast<int>(ek.tap_jump));

        const auto& eg = orig.profiles[i].gamepad;
        const auto& ag = roundtrip.profiles[i].gamepad;
        EXPECT_EQ(ag.jump_mask, eg.jump_mask);
        EXPECT_EQ(ag.attack_mask, eg.attack_mask);
        EXPECT_EQ(ag.special_mask, eg.special_mask);
        EXPECT_EQ(ag.shield_mask, eg.shield_mask);
        EXPECT_EQ(ag.grab_mask, eg.grab_mask);
        EXPECT_EQ(ag.taunt_mask, eg.taunt_mask);
        EXPECT_EQ(static_cast<int>(ag.deadzone), static_cast<int>(eg.deadzone));
        EXPECT_EQ(static_cast<int>(ag.invert_y), static_cast<int>(eg.invert_y));
        EXPECT_EQ(static_cast<int>(ag.dpad_as_stick), static_cast<int>(eg.dpad_as_stick));
        EXPECT_EQ(static_cast<int>(ag.tap_jump), static_cast<int>(eg.tap_jump));
    }

    // Corrupt JSON returns false and restores valid defaults
    ControlsConfig corrupt_out = orig;
    EXPECT_TRUE(!deserialize_controls_json("{bad", corrupt_out));
    EXPECT_EQ(static_cast<int>(corrupt_out.profiles[0].keyboard.jump), static_cast<int>(KeyCode::Space));
    EXPECT_EQ(static_cast<int>(corrupt_out.profiles[1].gamepad.deadzone), 4915);

    // Partial/out-of-range JSON returns true with safe clamped values and fallback valid keys
    const std::string messy_json = R"({
        "version": 1,
        "players": [
            {
                "keyboard": {
                    "jump": "NotAKey",
                    "attack": "Q",
                    "walk_stick_mag": -5
                },
                "gamepad": {
                    "jump": ["NotAButton"],
                    "deadzone": 99999
                }
            }
        ]
    })";
    ControlsConfig messy_out{};
    EXPECT_TRUE(deserialize_controls_json(messy_json, messy_out));
    EXPECT_EQ(static_cast<int>(messy_out.profiles[0].keyboard.jump), static_cast<int>(KeyCode::Space));
    EXPECT_EQ(static_cast<int>(messy_out.profiles[0].keyboard.attack), static_cast<int>(KeyCode::Q));
    EXPECT_EQ(static_cast<int>(messy_out.profiles[0].keyboard.walk_stick_mag), 10);
    EXPECT_EQ(static_cast<int>(messy_out.profiles[0].gamepad.deadzone), 28000);
    EXPECT_EQ(messy_out.profiles[0].gamepad.jump_mask, ControlsConfig::defaults().profiles[0].gamepad.jump_mask);
}

EDGECASE_TEST(test_controls_labels_and_gamepad_mask_formatting) {
    EXPECT_EQ(std::string(key_code_name(KeyCode::Space)), std::string("Space"));
    EXPECT_EQ(std::string(key_code_name(KeyCode::None)), std::string("None"));
    EXPECT_EQ(std::string(gamepad_button_name(GamepadButton::North)), std::string("North"));
    EXPECT_EQ(gamepad_mask_label(0u), std::string("Unbound"));
    const uint16_t nw = static_cast<uint16_t>(
        gamepad_bit(GamepadButton::North) | gamepad_bit(GamepadButton::West));
    EXPECT_EQ(gamepad_mask_label(nw), std::string("North + West"));

    // Every KeyCode has a non-empty label
    for (std::size_t k = 0; k < kKeyCodeCount; ++k) {
        const char* nm = key_code_name(static_cast<KeyCode>(k));
        EXPECT_TRUE(nm != nullptr && nm[0] != '\0');
    }
}

EDGECASE_TEST(test_input_driver_rebind_capture_cancel_and_held_button_guard) {
    InputDriver driver{};
    EXPECT_TRUE(!driver.is_rebinding());

    // Keyboard capture + Escape cancel
    driver.begin_rebind_keyboard(0u, ControlAction::Jump);
    EXPECT_TRUE(driver.is_rebinding());
    EXPECT_TRUE(!driver.rebind_status_text().empty());

    SDL_Event esc_ev{};
    esc_ev.type = SDL_EVENT_KEY_DOWN;
    esc_ev.key.scancode = SDL_SCANCODE_ESCAPE;
    esc_ev.key.repeat = false;
    driver.handle_event(esc_ev);
    EXPECT_TRUE(!driver.is_rebinding());
    EXPECT_EQ(static_cast<int>(driver.controls().profiles[0].keyboard.jump), static_cast<int>(KeyCode::Space));
    EXPECT_TRUE(!driver.consume_controls_dirty());

    // Keyboard capture ignores F1 and binds valid key Z
    driver.begin_rebind_keyboard(0u, ControlAction::Attack);
    SDL_Event f1_ev{};
    f1_ev.type = SDL_EVENT_KEY_DOWN;
    f1_ev.key.scancode = SDL_SCANCODE_F1;
    f1_ev.key.repeat = false;
    driver.handle_event(f1_ev);
    EXPECT_TRUE(driver.is_rebinding());

    SDL_Event z_ev{};
    z_ev.type = SDL_EVENT_KEY_DOWN;
    z_ev.key.scancode = SDL_SCANCODE_Z;
    z_ev.key.repeat = false;
    driver.handle_event(z_ev);
    EXPECT_TRUE(!driver.is_rebinding());
    EXPECT_EQ(static_cast<int>(driver.controls().profiles[0].keyboard.attack), static_cast<int>(KeyCode::Z));
    EXPECT_TRUE(driver.consume_controls_dirty());

    // Gamepad fresh-press capture guard: already-held South and Start are ignored; fresh West binds
    const uint16_t held_south = gamepad_bit(GamepadButton::South);
    const uint16_t start_only = gamepad_bit(GamepadButton::Start);
    const uint16_t south_and_west = static_cast<uint16_t>(
        gamepad_bit(GamepadButton::South) | gamepad_bit(GamepadButton::West));
    EXPECT_EQ(find_fresh_bindable_gamepad_button(held_south, held_south), static_cast<uint16_t>(0u));
    EXPECT_EQ(find_fresh_bindable_gamepad_button(0u, start_only), static_cast<uint16_t>(0u));
    EXPECT_EQ(find_fresh_bindable_gamepad_button(held_south, south_and_west), gamepad_bit(GamepadButton::West));
}

EDGECASE_TEST(test_local_versus_keyboard_defaults_never_collide_across_gamepad_counts) {
    // Review Fix (Important #1): For any number of connected gamepads (0..4), two consecutive
    // auto-assigned keyboard slots in ControlsConfig::defaults() must never share WASD/WASD.
    const ControlsConfig def = ControlsConfig::defaults();
    for (std::size_t i = 0; i + 1u < kMaxPlayers; ++i) {
        const auto& a = def.profiles[i].keyboard;
        const auto& b = def.profiles[i + 1u].keyboard;
        EXPECT_TRUE(a.move_left != b.move_left);
        EXPECT_TRUE(a.move_right != b.move_right);
        EXPECT_TRUE(a.jump != b.jump);
        EXPECT_TRUE(a.attack != b.attack);
    }
}

EDGECASE_TEST(test_post_rebind_swallow_blocks_held_key_and_gamepad_button_until_release) {
    // Review Fix (Important #2): After capturing a key or gamepad button, holding that key/button
    // on the same/next poll must be masked out until a poll observes it released.
    InputDriver driver{};
    driver.begin_rebind_keyboard(0u, ControlAction::Attack);
    // While rebinding, poll_frame_inputs must return neutral inputs.
    const FrameInputs during_rebind = driver.poll_frame_inputs(false);
    EXPECT_EQ(during_rebind.players[0].buttons, static_cast<uint16_t>(0u));
    EXPECT_EQ(static_cast<int>(during_rebind.players[0].stick_x), 0);

    // Complete capture with Z
    SDL_Event z_ev{};
    z_ev.type = SDL_EVENT_KEY_DOWN;
    z_ev.key.scancode = SDL_SCANCODE_Z;
    z_ev.key.repeat = false;
    driver.handle_event(z_ev);
    EXPECT_TRUE(!driver.is_rebinding());
    EXPECT_EQ(static_cast<int>(driver.controls().profiles[0].keyboard.attack), static_cast<int>(KeyCode::Z));

    // Poll while Z is still held -> swallowed (not emitted!)
    KeyboardState kb_held{};
    kb_held.set(KeyCode::Z, true);
    driver.apply_keyboard_swallow(kb_held, false);
    EXPECT_TRUE(!kb_held.is_down(KeyCode::Z));

    // Poll while Z is released -> clears swallow
    KeyboardState kb_released{};
    driver.apply_keyboard_swallow(kb_released, false);

    // Subsequent fresh press of Z -> NOT swallowed, fires Attack cleanly!
    KeyboardState kb_fresh{};
    kb_fresh.set(KeyCode::Z, true);
    driver.apply_keyboard_swallow(kb_fresh, false);
    EXPECT_TRUE(kb_fresh.is_down(KeyCode::Z));

    // Gamepad swallow guard: arm West on GP0 -> held masks West, release clears, fresh press passes
    driver.arm_gamepad_swallow_for_test(0, gamepad_bit(GamepadButton::West));
    GamepadState gp_held{};
    gp_held.buttons = static_cast<uint16_t>(gamepad_bit(GamepadButton::West) | gamepad_bit(GamepadButton::South));
    driver.update_gamepad_swallow(0, gp_held.buttons);
    driver.apply_gamepad_swallow(0, gp_held);
    EXPECT_EQ(static_cast<uint16_t>(gp_held.buttons & gamepad_bit(GamepadButton::West)), static_cast<uint16_t>(0u));
    EXPECT_EQ(static_cast<uint16_t>(gp_held.buttons & gamepad_bit(GamepadButton::South)), gamepad_bit(GamepadButton::South));

    // Release West -> clears swallow
    driver.update_gamepad_swallow(0, 0u);
    GamepadState gp_fresh{};
    gp_fresh.buttons = gamepad_bit(GamepadButton::West);
    driver.apply_gamepad_swallow(0, gp_fresh);
    EXPECT_EQ(gp_fresh.buttons, gamepad_bit(GamepadButton::West));
}

EDGECASE_TEST(test_controls_save_debouncer_and_atomic_file_roundtrip) {
    // Review Fix (Important #3): Rapid edits coalesce via ControlsSaveDebouncer instead of flushing
    // on every frame, and save_controls_file / load_controls_file round-trip safely on overwrite.
    ControlsSaveDebouncer db{0.25f};
    EXPECT_TRUE(!db.is_dirty());
    EXPECT_TRUE(!db.tick(0.10f));

    // Simulate 10 rapid frames of edits: must NOT trigger a disk write during drag
    for (int f = 0; f < 10; ++f) {
        db.mark_dirty();
        EXPECT_TRUE(!db.tick(1.0f / 60.0f));
    }
    EXPECT_TRUE(db.is_dirty());
    // After 0.25s idle, debouncer triggers exactly one save and clears dirty
    EXPECT_TRUE(db.tick(0.26f));
    EXPECT_TRUE(!db.is_dirty());
    EXPECT_TRUE(!db.tick(0.50f));

    // Atomic file write & overwrite round-trip
    const std::string test_path = "edgecase_test_controls_roundtrip.json";
    ControlsConfig cfg1 = ControlsConfig::defaults();
    cfg1.profiles[0].keyboard.jump = KeyCode::Q;
    EXPECT_TRUE(save_controls_file(test_path, cfg1));

    ControlsConfig cfg2 = cfg1;
    cfg2.profiles[0].keyboard.jump = KeyCode::E;
    cfg2.profiles[3].gamepad.deadzone = 6200;
    EXPECT_TRUE(save_controls_file(test_path, cfg2));

    ControlsConfig loaded{};
    EXPECT_TRUE(load_controls_file(test_path, loaded));
    EXPECT_EQ(static_cast<int>(loaded.profiles[0].keyboard.jump), static_cast<int>(KeyCode::E));
    EXPECT_EQ(static_cast<int>(loaded.profiles[3].gamepad.deadzone), 6200);
    std::remove(test_path.c_str());
}

EDGECASE_TEST(test_content_io_stage_and_character_json_roundtrip_sanitization_and_autoload) {
    // 1. Stage round-trip
    const SimRules def_rules = SimRules::defaults();
    StageDef orig_st = def_rules.stage(StageId::Spire);
    orig_st.floor_y = Fixed32::from_ratio(15, 10);
    orig_st.respawn_pos = Vec2{Fixed32::from_int(2), Fixed32::from_int(14)};
    const std::string st_json = serialize_stage_json("Sky Fortress", orig_st, 5);
    std::string rt_st_name;
    StageDef rt_st{};
    int rt_st_slot = -1;
    EXPECT_TRUE(deserialize_stage_json(st_json, rt_st_name, rt_st, rt_st_slot));
    EXPECT_EQ(rt_st_name, std::string("Sky Fortress"));
    EXPECT_EQ(rt_st_slot, 5);
    EXPECT_EQ(rt_st.platform_count, static_cast<uint8_t>(4));
    EXPECT_NEAR_RAW(rt_st.floor_y.raw, orig_st.floor_y.raw, 64);
    EXPECT_NEAR_RAW(rt_st.platforms[3].y.raw, orig_st.platforms[3].y.raw, 64);
    EXPECT_NEAR_RAW(rt_st.blast_x_max.raw, orig_st.blast_x_max.raw, 64);

    // 2. Character round-trip (attributes, rest_offsets, hurtboxes, anim_style, 24 moves)
    CharacterDef orig_ch = def_rules.character(CharacterId::Titan);
    orig_ch.run_speed = Fixed32::from_ratio(34, 100);
    orig_ch.moves[static_cast<std::size_t>(MoveId::SideSpecial)].boost_mode = MoveBoostMode::LungeNoHelpless;
    orig_ch.moves[static_cast<std::size_t>(MoveId::SideSpecial)].boost_vel_x = Fixed32::from_ratio(48, 100);
    const std::string ch_json = serialize_character_json("Mega Titan", orig_ch, 6);
    std::string rt_ch_name;
    CharacterDef rt_ch{};
    int rt_ch_slot = -1;
    EXPECT_TRUE(deserialize_character_json(ch_json, rt_ch_name, rt_ch, rt_ch_slot));
    EXPECT_EQ(rt_ch_name, std::string("Mega Titan"));
    EXPECT_EQ(rt_ch_slot, 6);
    EXPECT_EQ(static_cast<int>(rt_ch.anim_style), static_cast<int>(AnimStyle::Heavy));
    EXPECT_NEAR_RAW(rt_ch.run_speed.raw, orig_ch.run_speed.raw, 64);
    EXPECT_NEAR_RAW(
        rt_ch.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)].z.raw,
        orig_ch.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)].z.raw, 64);
    EXPECT_EQ(
        static_cast<int>(rt_ch.moves[static_cast<std::size_t>(MoveId::SideSpecial)].boost_mode),
        static_cast<int>(MoveBoostMode::LungeNoHelpless));
    EXPECT_NEAR_RAW(
        rt_ch.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].proj_speed.raw,
        orig_ch.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].proj_speed.raw, 64);

    // 3. Corrupt JSON fallback + hostile out-of-range sanitization (Review Focus #3)
    {
        std::string n;
        StageDef bad_st{};
        int sl = 99;
        EXPECT_TRUE(!deserialize_stage_json("{bad", n, bad_st, sl));
        EXPECT_EQ(sl, -1);

        CharacterDef bad_ch{};
        EXPECT_TRUE(!deserialize_character_json("not json", n, bad_ch, sl));

        const std::string hostile_stage = R"({"version":1,"name":"Broken","floor":{"x_min":50,"x_max":-50,"y":2,"bottom_y":10}})";
        EXPECT_TRUE(deserialize_stage_json(hostile_stage, n, bad_st, sl));
        EXPECT_TRUE(bad_st.floor_x_max >= bad_st.floor_x_min + Fixed32::from_int(4));
        EXPECT_TRUE(bad_st.bottom_y <= bad_st.floor_y - Fixed32::one());

        const std::string hostile_char = R"({"version":1,"name":"Broken","attributes":{"gravity":-9,"weight_factor":0,"max_jumps":0},"moves":{"Jab":{"total_frames":0}}})";
        EXPECT_TRUE(deserialize_character_json(hostile_char, n, bad_ch, sl));
        EXPECT_TRUE(bad_ch.gravity > Fixed32::zero());
        EXPECT_TRUE(bad_ch.weight_factor > Fixed32::zero());
        EXPECT_TRUE(bad_ch.max_jumps >= 1u);
        EXPECT_TRUE(bad_ch.moves[static_cast<std::size_t>(MoveId::Jab)].total_frames >= 1u);
    }

    // 4. Path-traversal slug sanitization
    const std::string slug = sanitize_content_slug("../evil/..\\My Stage!!");
    EXPECT_TRUE(slug.find("..") == std::string::npos);
    EXPECT_TRUE(slug.find('/') == std::string::npos);
    EXPECT_TRUE(slug.find('\\') == std::string::npos);
    EXPECT_EQ(slug, std::string("evilmy_stage"));

    // 5. Startup auto-load honors explicit preferred_slot (0..7) and spills unslotted (-1) into custom slots only
    {
        const std::string tmp_root = "edgecase_test_data_autoload";
        std::error_code ec;
        std::filesystem::remove_all(tmp_root, ec);

        StageDef custom_st = orig_st;
        custom_st.floor_y = Fixed32::from_int(2);
        EXPECT_TRUE(save_stage_file(tmp_root + "/stages", "TunedArena", custom_st, 0));
        EXPECT_TRUE(save_stage_file(tmp_root + "/stages", "PreferredSix", custom_st, 6));
        EXPECT_TRUE(save_stage_file(tmp_root + "/stages", "UnslottedStage", custom_st, -1));

        CharacterDef custom_ch = orig_ch;
        custom_ch.max_jumps = 6u;
        EXPECT_TRUE(save_character_file(tmp_root + "/characters", "TunedVanguard", custom_ch, 0));
        EXPECT_TRUE(save_character_file(tmp_root + "/characters", "PreferredNine", custom_ch, 9));
        EXPECT_TRUE(save_character_file(tmp_root + "/characters", "UnslottedChar", custom_ch, -1));

        SimRules loaded_rules = SimRules::defaults();
        ContentMetadata meta = ContentMetadata::defaults();
        autoload_custom_content(tmp_root, loaded_rules, meta);

        // v0.9.0 protects ALL built-in character slots (0..8): preferred_slot=0 remaps to first free custom slot (10),
        // preferred_slot=9 stays at Custom1 (9), unslotted spills into Custom3 (11); built-ins remain untouched!
        EXPECT_EQ(meta.stage_names[0], std::string("TunedArena"));
        EXPECT_EQ(loaded_rules.stage(StageId::Arena).floor_y, Fixed32::from_int(2));
        EXPECT_EQ(meta.stage_names[1], std::string("Dreamscape"));
        EXPECT_EQ(meta.character_names[0], std::string("Vanguard"));
        EXPECT_EQ(loaded_rules.character(CharacterId::Base).max_jumps, static_cast<uint8_t>(2));
        EXPECT_EQ(meta.character_names[1], std::string("Striker"));
        EXPECT_EQ(meta.character_names[6], std::string("Esper"));
        EXPECT_EQ(meta.character_names[7], std::string("Civic"));
        EXPECT_EQ(meta.character_names[8], std::string("Fluxo"));

        // Preferred custom slots & unslotted spillover loaded cleanly into custom range (Custom1 = 9, Custom2 = 10, Custom3 = 11)
        EXPECT_EQ(meta.stage_names[6], std::string("PreferredSix"));
        EXPECT_EQ(meta.stage_names[8], std::string("UnslottedStage"));
        EXPECT_EQ(meta.character_names[9], std::string("PreferredNine"));
        EXPECT_EQ(meta.character_names[10], std::string("TunedVanguard"));
        EXPECT_EQ(meta.character_names[11], std::string("UnslottedChar"));
        EXPECT_EQ(loaded_rules.character(CharacterId::Custom2).max_jumps, static_cast<uint8_t>(6));

        std::filesystem::remove_all(tmp_root, ec);
    }
}

EDGECASE_TEST(test_review_fixes_content_io_empty_cross_type_and_canonical_roundtrip) {
    // Review Fix (Important #4): Empty {} and cross-type JSON objects MUST be rejected
    // rather than silently accepted as Arena/Base clones.
    const SimRules def_rules = SimRules::defaults();
    {
        std::string name;
        StageDef st{};
        CharacterDef ch{};
        int slot = 0;

        EXPECT_TRUE(!deserialize_stage_json("{}", name, st, slot));
        EXPECT_TRUE(!deserialize_character_json("{}", name, ch, slot));

        const std::string char_json = serialize_character_json("Titan", def_rules.character(CharacterId::Titan), 5);
        const std::string stage_json = serialize_stage_json("Arena", def_rules.stage(StageId::Arena), 4);
        EXPECT_TRUE(!deserialize_stage_json(char_json, name, st, slot));
        EXPECT_TRUE(!deserialize_character_json(stage_json, name, ch, slot));

        // Misplaced files in data/characters/ must NOT consume custom slots during autoload
        const std::string tmp_root = "edgecase_test_data_crosstype";
        std::error_code ec;
        std::filesystem::remove_all(tmp_root, ec);
        std::filesystem::create_directories(tmp_root + "/characters", ec);
        {
            std::ofstream f1(tmp_root + "/characters/empty.json", std::ios::binary | std::ios::trunc);
            EXPECT_TRUE(f1.is_open());
            f1 << "{}\n";
            std::ofstream f2(tmp_root + "/characters/wrong_stage.json", std::ios::binary | std::ios::trunc);
            EXPECT_TRUE(f2.is_open());
            f2 << stage_json;
        }
        SimRules r = SimRules::defaults();
        ContentMetadata meta = ContentMetadata::defaults();
        autoload_custom_content(tmp_root, r, meta);
        EXPECT_EQ(meta.character_names[5], std::string("Quake"));
        EXPECT_EQ(meta.character_names[6], std::string("Esper"));
        EXPECT_EQ(meta.character_names[7], std::string("Civic"));
        EXPECT_EQ(meta.character_names[8], std::string("Fluxo"));
        EXPECT_EQ(meta.character_names[9], std::string("Custom 1"));
        EXPECT_EQ(meta.character_names[10], std::string("Custom 2"));
        EXPECT_EQ(meta.character_names[11], std::string("Custom 3"));
        std::filesystem::remove_all(tmp_root, ec);
    }

    // Review Fix (Important #3): Canonical checksum_rules parity across serialize/deserialize
    // when platforms/hitboxes are removed (unused trailing slots zeroed).
    {
        SimRules r_edit = SimRules::defaults();
        StageDef& st = r_edit.stages[static_cast<std::size_t>(StageId::Custom1)];
        st.platform_count = 1u;
        st.platforms[1] = PlatformDef{Fixed32::from_int(3), Fixed32::from_int(9), Fixed32::from_int(7)};
        sanitize_stage_def(st);

        const std::string st_json = serialize_stage_json("OnePlat", st, 4);
        SimRules r_loaded = SimRules::defaults();
        std::string lname;
        int lslot = -1;
        EXPECT_TRUE(deserialize_stage_json(st_json, lname, r_loaded.stages[static_cast<std::size_t>(StageId::Custom1)], lslot));
        EXPECT_EQ(checksum_rules(r_edit), checksum_rules(r_loaded));

        CharacterDef& ch = r_edit.characters[static_cast<std::size_t>(CharacterId::Custom1)];
        ch.moves[static_cast<std::size_t>(MoveId::Jab)].hitbox_count = 0u;
        sanitize_character_def(ch);

        const std::string ch_json = serialize_character_json("NoJab", ch, 5);
        EXPECT_TRUE(deserialize_character_json(ch_json, lname, r_loaded.characters[static_cast<std::size_t>(CharacterId::Custom1)], lslot));
        EXPECT_EQ(checksum_rules(r_edit), checksum_rules(r_loaded));
    }
}

EDGECASE_TEST(test_content_io_character_animations_bezier_roundtrip_and_cpp_export) {
    // 1. Round-trip CharacterDef + custom Move & State animations with Bezier curves -> bit-exact checksum_rules!
    EXPECT_EQ(std::string(move_id_key_name(MoveId::ForwardStrong)), std::string("ForwardStrong"));
    EXPECT_EQ(std::string(move_id_key_name(MoveId::UpStrong)), std::string("UpStrong"));
    EXPECT_EQ(std::string(move_id_key_name(MoveId::DownStrong)), std::string("DownStrong"));

    auto orig_bank = std::make_unique<AnimBank>();
    auto rt_bank = std::make_unique<AnimBank>();

    AnimClip fstrong = get_builtin_clip(AnimStyle::Balanced, ActionState::Attack, MoveId::ForwardStrong);
    fstrong.keyframe_count = 5u;
    fstrong.keyframes[0].ease_out = EaseCurve::anticipate();
    fstrong.keyframes[1].ease_out = EaseCurve::ease_out();
    fstrong.keyframes[2].ease_out = EaseCurve::overshoot();
    fstrong.keyframes[3].frame = 26u;
    fstrong.keyframes[3].ease_out = EaseCurve::ease_in_out();
    fstrong.keyframes[3].key_count = 2u;
    fstrong.keyframes[3].keys[0] = BoneKey{BoneId::Pelvis, Vec3{Fixed32::from_ratio(12, 100), Fixed32::from_ratio(-8, 100), Fixed32::zero()}, 0u, degrees_to_bam(15), 0u};
    fstrong.keyframes[3].keys[1] = BoneKey{BoneId::ShoulderR, Vec3::zero(), degrees_to_bam(10), degrees_to_bam(-20), degrees_to_bam(105)};
    fstrong.keyframes[4].frame = 37u;
    fstrong.keyframes[4].key_count = 1u;
    fstrong.keyframes[4].keys[0] = BoneKey{BoneId::ShoulderR, Vec3::zero(), 0u, 0u, degrees_to_bam(12)};
    sanitize_anim_clip(fstrong);

    AnimClip run_clip = get_builtin_clip(AnimStyle::Balanced, ActionState::Run, MoveId::None);
    run_clip.keyframes[0].ease_out = EaseCurve::ease_in_out();
    sanitize_anim_clip(run_clip);

    CharacterAnimOverrides& orig_anims = orig_bank->characters[0];
    orig_anims.moves[static_cast<std::size_t>(MoveId::ForwardStrong)].has_override = 1u;
    orig_anims.moves[static_cast<std::size_t>(MoveId::ForwardStrong)].clip = fstrong;
    orig_anims.states[static_cast<std::size_t>(EditableAnimState::Run)].has_override = 1u;
    orig_anims.states[static_cast<std::size_t>(EditableAnimState::Run)].clip = run_clip;

    SimRules r_orig = SimRules::defaults();
    r_orig.anim_bank = orig_bank.get();
    const std::string json_text = serialize_character_json("Vanguard", r_orig.characters[0], 0, &orig_anims);

    SimRules r_rt = SimRules::defaults();
    r_rt.anim_bank = rt_bank.get();
    std::string out_name;
    int out_slot = -1;
    EXPECT_TRUE(deserialize_character_json(json_text, out_name, r_rt.characters[0], out_slot, &rt_bank->characters[0]));
    EXPECT_EQ(out_slot, 0);
    EXPECT_EQ(rt_bank->characters[0].moves[static_cast<std::size_t>(MoveId::ForwardStrong)].has_override, static_cast<uint8_t>(1));
    EXPECT_EQ(rt_bank->characters[0].states[static_cast<std::size_t>(EditableAnimState::Run)].has_override, static_cast<uint8_t>(1));
    EXPECT_EQ(checksum_rules(r_orig), checksum_rules(r_rt));

    // 2. Milestone 2.2a character JSON without "animations" loads cleanly with zero overrides
    {
        const std::string legacy_json = serialize_character_json("Legacy", r_orig.characters[0], 5);
        CharacterDef lch{};
        auto lanims = std::make_unique<CharacterAnimOverrides>();
        lanims->moves[static_cast<std::size_t>(MoveId::Jab)].has_override = 1u;
        int lslot = -1;
        EXPECT_TRUE(deserialize_character_json(legacy_json, out_name, lch, lslot, lanims.get()));
        EXPECT_EQ(lanims->moves[static_cast<std::size_t>(MoveId::Jab)].has_override, static_cast<uint8_t>(0));
    }

    // 3. Hostile "animations" JSON sanitizes cleanly (unsorted frames, out-of-range ease, >8 keyframes)
    {
        const std::string hostile = R"({
            "version": 1,
            "kind": "character",
            "name": "Hostile",
            "attributes": {"gravity": 0.03},
            "animations": {
                "moves": {
                    "Jab": {
                        "loop": false,
                        "keyframes": [
                            {"frame": 20, "ease": [9999, -9999, -5, 5000], "bones": {"BadBone": {"rot": [10,20,30]}, "HandR": {"offset": [50, -50, 0], "rot": [0, 0, 90]}}},
                            {"frame": 0, "bones": {"ShoulderR": {"rot": [0, 0, 45]}}},
                            {"frame": 2}, {"frame": 4}, {"frame": 6}, {"frame": 8}, {"frame": 10}, {"frame": 12}, {"frame": 14}, {"frame": 16}
                        ]
                    }
                }
            }
        })";
        CharacterDef hch{};
        auto hanims = std::make_unique<CharacterAnimOverrides>();
        int hslot = -1;
        EXPECT_TRUE(deserialize_character_json(hostile, out_name, hch, hslot, hanims.get()));
        const AnimClipSlot& jab_slot = hanims->moves[static_cast<std::size_t>(MoveId::Jab)];
        EXPECT_EQ(jab_slot.has_override, static_cast<uint8_t>(1));
        EXPECT_EQ(jab_slot.clip.keyframe_count, static_cast<uint8_t>(kMaxKeyframesPerClip));
        EXPECT_EQ(jab_slot.clip.keyframes[0].frame, static_cast<uint16_t>(0));
        EXPECT_TRUE(jab_slot.clip.keyframes[7].frame >= jab_slot.clip.keyframes[0].frame);
        // Verify clamped ease/offset and dropped BadBone on frame 20 (sorted last -> index 7)
        const AnimKeyframe& kf20 = jab_slot.clip.keyframes[7];
        EXPECT_EQ(kf20.frame, static_cast<uint16_t>(20));
        EXPECT_EQ(kf20.ease_out.p1x, static_cast<int16_t>(1000));
        EXPECT_EQ(kf20.ease_out.p1y, static_cast<int16_t>(-750));
        EXPECT_EQ(kf20.ease_out.p2x, static_cast<int16_t>(0));
        EXPECT_EQ(kf20.ease_out.p2y, static_cast<int16_t>(1750));
        EXPECT_EQ(kf20.key_count, static_cast<uint8_t>(1));
        EXPECT_EQ(kf20.keys[0].bone, BoneId::HandR);
        EXPECT_EQ(kf20.keys[0].offset.x, Fixed32::from_int(2));
        EXPECT_EQ(kf20.keys[0].offset.y, Fixed32::from_int(-2));

        // All-malformed non-object keyframes must be rejected (no T-pose override!) and mixed arrays compacted
        const std::string bad_kfs = R"({
            "version": 1,
            "kind": "character",
            "name": "BadKfs",
            "attributes": {"gravity": 0.03},
            "animations": {
                "moves": {
                    "Jab": {"loop": false, "keyframes": [null, "bad", 123]},
                    "ForwardTilt": {"loop": false, "keyframes": [null, {"frame": 4, "bones": {"HandR": {"rot": [0,0,45]}}}]}
                }
            }
        })";
        auto banims = std::make_unique<CharacterAnimOverrides>();
        EXPECT_TRUE(deserialize_character_json(bad_kfs, out_name, hch, hslot, banims.get()));
        EXPECT_EQ(banims->moves[static_cast<std::size_t>(MoveId::Jab)].has_override, static_cast<uint8_t>(0));
        EXPECT_EQ(banims->moves[static_cast<std::size_t>(MoveId::ForwardTilt)].has_override, static_cast<uint8_t>(1));
        EXPECT_EQ(banims->moves[static_cast<std::size_t>(MoveId::ForwardTilt)].clip.keyframe_count, static_cast<uint8_t>(1));
        EXPECT_EQ(banims->moves[static_cast<std::size_t>(MoveId::ForwardTilt)].clip.keyframes[0].frame, static_cast<uint16_t>(4));
    }

    // 4. Autoload protects built-in slots [0..7] and remaps preferred_slot 0 & 5 into custom slots [8..9] with AnimBank intact
    {
        const std::string tmp_root = "edgecase_test_data_anim_autoload";
        std::error_code ec;
        std::filesystem::remove_all(tmp_root, ec);

        EXPECT_TRUE(save_character_file(tmp_root + "/characters", "VanguardTuned", r_orig.characters[0], 0, nullptr, &orig_anims));
        EXPECT_TRUE(save_character_file(tmp_root + "/characters", "CustomAnim", r_orig.characters[0], 5, nullptr, &orig_anims));

        SimRules loaded_r = SimRules::defaults();
        auto loaded_bank = std::make_unique<AnimBank>();
        ContentMetadata meta = ContentMetadata::defaults();
        autoload_custom_content(tmp_root, loaded_r, meta, loaded_bank.get());

        // Built-in slots 0..8 (incl. Quake, Esper, Civic, Fluxo) stay protected; alphabetical Pass 2 places CustomAnim->9, VanguardTuned->10
        EXPECT_EQ(meta.character_names[0], std::string("Vanguard"));
        EXPECT_EQ(meta.character_names[5], std::string("Quake"));
        EXPECT_EQ(meta.character_names[6], std::string("Esper"));
        EXPECT_EQ(meta.character_names[7], std::string("Civic"));
        EXPECT_EQ(meta.character_names[8], std::string("Fluxo"));
        EXPECT_EQ(meta.character_names[9], std::string("CustomAnim"));
        EXPECT_EQ(loaded_bank->characters[9].states[static_cast<std::size_t>(EditableAnimState::Run)].has_override, static_cast<uint8_t>(1));
        EXPECT_EQ(meta.character_names[10], std::string("VanguardTuned"));
        EXPECT_EQ(loaded_bank->characters[10].moves[static_cast<std::size_t>(MoveId::ForwardStrong)].has_override, static_cast<uint8_t>(1));
        EXPECT_EQ(std::string(editable_anim_state_name(EditableAnimState::Run)), std::string("Run"));

        std::filesystem::remove_all(tmp_root, ec);
    }

    // 5. C++ clip export snippet formatting
    const std::string cpp = format_anim_clip_cpp("ForwardStrong", fstrong);
    EXPECT_TRUE(cpp.find("AnimKeyframe") != std::string::npos);
    EXPECT_TRUE(cpp.find("bk(") != std::string::npos);
    EXPECT_TRUE(cpp.find("EaseCurve") != std::string::npos);
}

EDGECASE_TEST(test_arena_camera_orbit_and_ray_projection_roundtrip) {
    const SimRules rules = SimRules::defaults();
    const StageDef& stage = rules.stage(StageId::Arena);
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const GameState s = init_game_state(1u, 2u, roster, 0u, rules);

    ArenaCamera cam{};
    CameraConfig cfg{};
    cfg.orbit_mode = true;
    cfg.orbit_target = Vec3f{0.0f, 1.0f, 0.0f};
    cfg.orbit_yaw_rad = 0.4f;
    cfg.orbit_pitch_rad = 0.25f;
    cfg.orbit_distance = 6.0f;
    cam.set_config(cfg);
    cam.update(s, stage, 1.0f / 60.0f);

    const Vec3f eye = cam.eye();
    const float dx = eye.x - cfg.orbit_target.x;
    const float dy = eye.y - cfg.orbit_target.y;
    const float dz = eye.z - cfg.orbit_target.z;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    EXPECT_TRUE(std::fabs(dist - 6.0f) < 0.01f);

    // Round-trip world_to_screen -> screen_point_to_ray passes right through target world point
    const Vec3f wp{0.35f, 1.40f, 0.22f};
    float sx = 0.0f;
    float sy = 0.0f;
    EXPECT_TRUE(cam.world_to_screen(wp, 1280, 720, sx, sy));
    EXPECT_TRUE(sx >= 0.0f && sx <= 1280.0f);
    EXPECT_TRUE(sy >= 0.0f && sy <= 720.0f);

    Vec3f ro{};
    Vec3f rd{};
    cam.screen_point_to_ray(sx, sy, 1280, 720, ro, rd);
    const float rd_len = std::sqrt(rd.x * rd.x + rd.y * rd.y + rd.z * rd.z);
    EXPECT_TRUE(std::fabs(rd_len - 1.0f) < 0.001f);

    const float vx = wp.x - ro.x;
    const float vy = wp.y - ro.y;
    const float vz = wp.z - ro.z;
    const float proj = vx * rd.x + vy * rd.y + vz * rd.z;
    EXPECT_TRUE(proj > 0.0f);
    const float px = ro.x + rd.x * proj - wp.x;
    const float py = ro.y + rd.y * proj - wp.y;
    const float pz = ro.z + rd.z * proj - wp.z;
    const float ray_err = std::sqrt(px * px + py * py + pz * pz);
    EXPECT_TRUE(ray_err < 0.005f);

    // Zero viewport safety -> finite ray
    cam.screen_point_to_ray(0.0f, 0.0f, 0, 0, ro, rd);
    EXPECT_TRUE(std::isfinite(ro.x) && std::isfinite(rd.z));
    EXPECT_TRUE(!cam.world_to_screen(wp, 0, 0, sx, sy));
}

EDGECASE_TEST(test_anim_gizmo_picking_drag_stability_mirror_and_undo_redo) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    GameState st = init_game_state(1u, 2u, roster, 0u, rules);
    st.fighters[0].pos = Vec2::zero();
    st.fighters[0].facing = 1;
    st.fighters[0].action_state = ActionState::Idle;
    const SkeletonWorldPose pose = sample_fighter_pose(st.fighters[0], rules);

    auto f3 = [](Vec3 v) -> Vec3f {
        return Vec3f{
            static_cast<float>(v.x.raw) / 65536.0f,
            static_cast<float>(v.y.raw) / 65536.0f,
            static_cast<float>(v.z.raw) / 65536.0f,
        };
    };

    // 1. Ray aimed directly at Head and HandR picks exact BoneId; off-stage ray misses (-1)
    const Vec3f head_p = f3(pose.bones[static_cast<std::size_t>(BoneId::Head)].pos);
    EXPECT_EQ(
        pick_bone_from_ray(Vec3f{head_p.x, head_p.y, 5.0f}, Vec3f{0.0f, 0.0f, -1.0f}, pose),
        static_cast<int>(BoneId::Head));

    const Vec3f handr_p = f3(pose.bones[static_cast<std::size_t>(BoneId::HandR)].pos);
    EXPECT_EQ(
        pick_bone_from_ray(Vec3f{handr_p.x, handr_p.y, 5.0f}, Vec3f{0.0f, 0.0f, -1.0f}, pose),
        static_cast<int>(BoneId::HandR));

    EXPECT_EQ(
        pick_bone_from_ray(Vec3f{10.0f, 10.0f, 5.0f}, Vec3f{0.0f, 0.0f, -1.0f}, pose),
        -1);

    // 2. Gizmo axis picking: RotZ ring on ElbowR; MoveY arrow only on Pelvis/Root
    const Vec3f elbow_p = f3(pose.bones[static_cast<std::size_t>(BoneId::ElbowR)].pos);
    // Point on XY ring (radius 0.42) around ElbowR
    const GizmoAxis hit_rz = pick_gizmo_axis(
        Vec3f{elbow_p.x + 0.42f, elbow_p.y, 5.0f},
        Vec3f{0.0f, 0.0f, -1.0f},
        pose, BoneId::ElbowR, 0.42f);
    EXPECT_EQ(static_cast<int>(hit_rz), static_cast<int>(GizmoAxis::RotZ));

    const Vec3f pelv_p = f3(pose.bones[static_cast<std::size_t>(BoneId::Pelvis)].pos);
    const GizmoAxis hit_my = pick_gizmo_axis(
        Vec3f{pelv_p.x, pelv_p.y + 0.50f, 5.0f},
        Vec3f{0.0f, 0.0f, -1.0f},
        pose, BoneId::Pelvis, 0.42f);
    EXPECT_EQ(static_cast<int>(hit_my), static_cast<int>(GizmoAxis::MoveY));

    // MoveY must NOT trigger when ElbowR is selected
    const GizmoAxis no_my = pick_gizmo_axis(
        Vec3f{elbow_p.x, elbow_p.y + 0.50f, 5.0f},
        Vec3f{0.0f, 0.0f, -1.0f},
        pose, BoneId::ElbowR, 0.42f);
    EXPECT_TRUE(no_my != GizmoAxis::MoveY);

    // 3. Rotation drag math: +90 deg sweep around RotZ + grazing-angle stability (Review Focus #4)
    const float deg90 = compute_gizmo_rotation_delta_deg(
        GizmoAxis::RotZ,
        Vec3f{0.0f, 1.0f, 0.0f},
        Mat3x3::identity(),
        Vec3f{1.0f, 1.0f, 5.0f}, Vec3f{0.0f, 0.0f, -1.0f},
        Vec3f{0.0f, 2.0f, 5.0f}, Vec3f{0.0f, 0.0f, -1.0f},
        0.0f, 0.0f);
    EXPECT_TRUE(std::fabs(deg90 - 90.0f) < 1.5f);

    // Exact grazing angle (ray parallel to XY plane, dot(ray, Z) == 0) -> finite & bounded fallback!
    const float grazing = compute_gizmo_rotation_delta_deg(
        GizmoAxis::RotZ,
        Vec3f{0.0f, 1.0f, 0.0f},
        Mat3x3::identity(),
        Vec3f{-5.0f, 1.0f, 0.0f}, Vec3f{1.0f, 0.0f, 0.0f},
        Vec3f{-5.0f, 1.5f, 0.0f}, Vec3f{1.0f, 0.0f, 0.0f},
        20.0f, -10.0f);
    EXPECT_TRUE(std::isfinite(grazing));
    EXPECT_TRUE(std::fabs(grazing) <= 180.0f);

    // Intrinsic Euler axes (Rz * Ry * Rx): when rz = +90 deg, RotY axis rotates from +Y to -X!
    const GizmoEulerAxes eax = compute_gizmo_euler_axes(Mat3x3::identity(), 0u, degrees_to_bam(90));
    EXPECT_TRUE(std::fabs(eax.y_axis.x - (-1.0f)) < 0.02f);
    EXPECT_TRUE(std::fabs(eax.y_axis.y) < 0.02f);
    EXPECT_TRUE(std::fabs(eax.y_axis.z) < 0.02f);

    // Front camera view (ray_d = (-1, 0, 0), dot(ray, +Z) == 0): MoveY arrow MUST still translate vertically!
    const Vec3 front_move = compute_gizmo_move_delta(
        GizmoAxis::MoveY,
        Vec3f{0.0f, 1.0f, 0.0f},
        Vec3f{5.0f, 1.0f, 0.0f}, Vec3f{-1.0f, 0.0f, 0.0f},
        Vec3f{5.0f, 1.45f, 0.0f}, Vec3f{-1.0f, 0.0f, 0.0f});
    EXPECT_TRUE(std::fabs(static_cast<float>(front_move.y.raw) / 65536.0f - 0.45f) < 0.02f);

    // 4. Keyframe insertion (seeded with interpolated pose), Mirror L<->R, Retime, Delete & 32-step Undo/Redo
    AnimClip clip{};
    clip.keyframe_count = 2u;
    clip.keyframes[0].frame = 0u;
    clip.keyframes[0].key_count = 1u;
    clip.keyframes[0].keys[0] = BoneKey{BoneId::ShoulderR, Vec3::zero(), degrees_to_bam(10), degrees_to_bam(20), degrees_to_bam(0)};
    clip.keyframes[1].frame = 10u;
    clip.keyframes[1].key_count = 1u;
    clip.keyframes[1].keys[0] = BoneKey{BoneId::ShoulderR, Vec3::zero(), degrees_to_bam(10), degrees_to_bam(20), degrees_to_bam(80)};
    sanitize_anim_clip(clip);

    const int mid_idx = find_or_insert_keyframe_at(clip, 5u);
    EXPECT_EQ(mid_idx, 1);
    EXPECT_EQ(clip.keyframe_count, static_cast<uint8_t>(3));
    const BoneKey mid_sr = get_bone_in_keyframe(clip.keyframes[1], BoneId::ShoulderR);
    EXPECT_TRUE(std::abs(static_cast<int>(static_cast<int16_t>(mid_sr.rz)) - static_cast<int>(static_cast<int16_t>(degrees_to_bam(40)))) < 120);

    // Mirror L<->R swaps ShoulderR -> ShoulderL, flips rx/ry and offset.z, preserves rz!
    AnimKeyframe mir = clip.keyframes[1];
    mir.keys[0].offset = Vec3{Fixed32::from_ratio(1, 4), Fixed32::from_ratio(1, 2), Fixed32::from_ratio(3, 10)};
    mirror_pose_lr(mir);
    const BoneKey mir_sl = get_bone_in_keyframe(mir, BoneId::ShoulderL);
    EXPECT_EQ(mir_sl.rx, degrees_to_bam(-10));
    EXPECT_EQ(mir_sl.ry, degrees_to_bam(-20));
    EXPECT_EQ(mir_sl.rz, mid_sr.rz);
    EXPECT_EQ(mir_sl.offset.z, Fixed32::from_ratio(-3, 10));

    // Retime keyframe 1 from frame 5 -> frame 16 re-sorts to index 2
    const int new_idx = retime_keyframe(clip, 1, 16u);
    EXPECT_EQ(new_idx, 2);
    EXPECT_EQ(clip.keyframes[2].frame, static_cast<uint16_t>(16u));

    // Delete keyframe -> count drops to 2
    const int after_del = delete_keyframe(clip, 2);
    EXPECT_EQ(clip.keyframe_count, static_cast<uint8_t>(2));
    EXPECT_TRUE(after_del >= 0 && after_del < 2);

    // 32-step Undo/Redo cap & integrity
    AnimUndoStack undo{};
    for (int step = 0; step < 35; ++step) {
        AnimClip snap = clip;
        snap.keyframes[0].frame = static_cast<uint16_t>(step);
        undo.push(snap, 0);
    }
    EXPECT_TRUE(undo.can_undo());
    EXPECT_TRUE(!undo.can_redo());
    AnimClip cur = clip;
    cur.keyframes[0].frame = 99u;
    int cur_kf = 1;
    EXPECT_TRUE(undo.undo(cur, cur_kf));
    EXPECT_EQ(cur.keyframes[0].frame, static_cast<uint16_t>(34u));
    EXPECT_TRUE(undo.can_redo());
    EXPECT_TRUE(undo.redo(cur, cur_kf));
    EXPECT_EQ(cur.keyframes[0].frame, static_cast<uint16_t>(99u));
    // Verify 32-step depth cap explicitly by popping all entries
    int popped = 0;
    while (undo.undo(cur, cur_kf)) {
        ++popped;
    }
    EXPECT_EQ(popped, static_cast<int>(AnimUndoStack::kMaxDepth));
    EXPECT_EQ(cur.keyframes[0].frame, static_cast<uint16_t>(3u));
}

EDGECASE_TEST(test_ui_theme_tokens_wcag_contrast_and_hud_card_layout) {
    using namespace edgecase::app::ui;

    // 1. WCAG luminance & contrast ratio math sanity
    const UiColor white = rgba_hex(0xFFFFFFu);
    const UiColor black = rgba_hex(0x000000u);
    const float wb = wcag_contrast_ratio(white, black);
    EXPECT_TRUE(std::fabs(wb - 21.0f) < 0.05f);
    EXPECT_TRUE(std::fabs(wcag_contrast_ratio(kTextPrimary, kBgCard) -
                          wcag_contrast_ratio(kBgCard, kTextPrimary)) < 0.001f);

    // 2. Primary, secondary, and muted text meet WCAG AA (>= 4.5:1) across all 4 neutral surfaces
    for (UiColor bg : {kBgVoid, kBgPanel, kBgCard, kBgInput}) {
        EXPECT_TRUE(wcag_contrast_ratio(kTextPrimary, bg) >= 4.5f);
        EXPECT_TRUE(wcag_contrast_ratio(kTextSecondary, bg) >= 4.5f);
        EXPECT_TRUE(wcag_contrast_ratio(kTextMuted, bg) >= 4.5f);
    }

    // 3. Dark text on bright Orange/Amber primary buttons & badges meets AAA (>= 7.0:1) / AA (>= 4.5:1)
    EXPECT_TRUE(wcag_contrast_ratio(kBgVoid, kAccentOrange) >= 7.0f);
    EXPECT_TRUE(wcag_contrast_ratio(kBgVoid, kAccentOrangeHover) >= 7.0f);
    EXPECT_TRUE(wcag_contrast_ratio(kBgVoid, kAccentAmber) >= 7.0f);
    EXPECT_TRUE(wcag_contrast_ratio(kBgVoid, kAccentOrangeActive) >= 4.5f);

    // 4. Semantic accents & status colors stay legible on elevated cards and danger buttons
    EXPECT_TRUE(wcag_contrast_ratio(kStatusSuccess, kBgCard) >= 4.5f);
    EXPECT_TRUE(wcag_contrast_ratio(kStatusDanger, kBgCard) >= 4.5f);
    EXPECT_TRUE(wcag_contrast_ratio(kAccentOrange, kBgCard) >= 6.0f);
    EXPECT_TRUE(wcag_contrast_ratio(kAccentAmber, kBgCard) >= 6.0f);
    EXPECT_TRUE(wcag_contrast_ratio(kDangerText, kDangerBg) >= 7.0f);
    EXPECT_TRUE(wcag_contrast_ratio(kDangerText, kDangerBgHover) >= 7.0f);
    EXPECT_TRUE(wcag_contrast_ratio(kDangerText, kDangerBgActive) >= 4.5f);
    EXPECT_TRUE(wcag_contrast_ratio(kBgVoid, kAxisX) >= 4.5f);
    EXPECT_TRUE(wcag_contrast_ratio(kBgVoid, kAxisY) >= 4.5f);
    EXPECT_TRUE(wcag_contrast_ratio(kBgVoid, kAxisZ) >= 4.5f);

    // 5. Responsive HUD card layout (Review Focus #2: zero 6P overlap behind 376px drawer at 1280x720)
    const HudCardLayout lay2 = compute_hud_card_layout(2, 1280.0f, 720.0f, true, 376.0f);
    EXPECT_TRUE(std::fabs(lay2.card_w - 174.0f) < 0.5f);
    EXPECT_TRUE(!lay2.compact);
    EXPECT_TRUE(lay2.start_x + 2.0f * lay2.card_w + lay2.gap < 1280.0f - 376.0f - 10.0f);

    const HudCardLayout lay4 = compute_hud_card_layout(4, 1280.0f, 720.0f, true, 376.0f);
    EXPECT_TRUE(std::fabs(lay4.card_w - 174.0f) < 0.5f);
    EXPECT_TRUE(lay4.start_x + 4.0f * lay4.card_w + 3.0f * lay4.gap < 1280.0f - 376.0f - 10.0f);

    const HudCardLayout lay6_open = compute_hud_card_layout(6, 1280.0f, 720.0f, true, 376.0f);
    EXPECT_TRUE(lay6_open.compact);
    EXPECT_TRUE(lay6_open.card_w >= 132.0f);
    EXPECT_TRUE(lay6_open.start_x >= 10.0f);
    const float right6 = lay6_open.start_x + 6.0f * lay6_open.card_w + 5.0f * lay6_open.gap;
    EXPECT_TRUE(right6 <= 1280.0f - 376.0f - 12.0f);

    const HudCardLayout lay6_closed = compute_hud_card_layout(6, 1280.0f, 720.0f, false, 376.0f);
    EXPECT_TRUE(std::fabs(lay6_closed.card_w - 174.0f) < 0.5f);
    EXPECT_TRUE(!lay6_closed.compact);
    EXPECT_TRUE(lay6_closed.start_x > 12.0f);
    EXPECT_TRUE(lay6_closed.start_x + 6.0f * lay6_closed.card_w + 5.0f * lay6_closed.gap < 1280.0f - 12.0f);
}

EDGECASE_TEST(test_online_config_roundtrip_and_sanitization) {
    using namespace edgecase::app;
    OnlineConfig cfg = OnlineConfig::defaults();
    cfg.player_name = "Bro\t\nLinuxPlayerWithAReallyLongName12345";
    cfg.server_address = "edgecase.fly.dev:7777";
    cfg.preferred_character = 99;
    cfg.preferred_color = -4;
    cfg.use_default_online_rules = false;
    cfg.auth_username = "Alice_01";
    cfg.auth_token_hex = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    cfg.auth_token_server = "EDGECASE.FLY.DEV:7777";
    cfg.prefer_guest = true;
    sanitize_online_config(cfg);
    EXPECT_EQ(cfg.player_name.size(), static_cast<std::size_t>(20u));
    EXPECT_TRUE(cfg.player_name.find('\t') == std::string::npos);
    EXPECT_TRUE(cfg.preferred_character >= 0 && cfg.preferred_character < static_cast<int>(edgecase::sim::kCharacterCount));
    EXPECT_TRUE(cfg.preferred_color >= 0 && cfg.preferred_color < static_cast<int>(edgecase::sim::kMaxPlayers));

    edgecase::net::Bytes32 tok{};
    EXPECT_TRUE(has_saved_token_for_server(cfg, tok));

    // Different server MUST NOT use saved bearer token
    OnlineConfig other_srv = cfg;
    other_srv.server_address = "127.0.0.1:7777";
    EXPECT_TRUE(!has_saved_token_for_server(other_srv, tok));

    // Corrupt / non-64-hex token wiped cleanly by sanitize_online_config
    OnlineConfig corrupt = cfg;
    corrupt.auth_token_hex = "not-valid-hex-token";
    sanitize_online_config(corrupt);
    EXPECT_TRUE(corrupt.auth_token_hex.empty());
    EXPECT_TRUE(corrupt.auth_token_server.empty());
    EXPECT_TRUE(!has_saved_token_for_server(corrupt, tok));

    const std::string path = "test_tmp_online_config.json";
    EXPECT_TRUE(save_online_config_file(path, cfg));
    OnlineConfig loaded{};
    EXPECT_TRUE(load_online_config_file(path, loaded));
    EXPECT_EQ(loaded.player_name, cfg.player_name);
    EXPECT_EQ(loaded.server_address, cfg.server_address);
    EXPECT_EQ(loaded.preferred_character, cfg.preferred_character);
    EXPECT_EQ(loaded.preferred_color, cfg.preferred_color);
    EXPECT_EQ(loaded.use_default_online_rules, false);
    EXPECT_EQ(loaded.auth_username, std::string("Alice_01"));
    EXPECT_EQ(loaded.auth_token_hex, cfg.auth_token_hex);
    EXPECT_EQ(loaded.auth_token_server, std::string("EDGECASE.FLY.DEV:7777"));
    EXPECT_EQ(loaded.prefer_guest, true);
    EXPECT_TRUE(has_saved_token_for_server(loaded, tok));

    clear_saved_auth_token(loaded);
    EXPECT_TRUE(loaded.auth_token_hex.empty());
    EXPECT_TRUE(loaded.auth_token_server.empty());
    EXPECT_TRUE(!has_saved_token_for_server(loaded, tok));

    std::error_code ec;
    std::filesystem::remove(path, ec);
}

EDGECASE_TEST(test_online_auth_form_draft_and_browser_tab_auto_fetch) {
    using namespace edgecase::app;
    // Review Fix (Important #1): Editing Username draft MUST NOT mutate or wipe OnlineConfig's saved token!
    OnlineConfig cfg = OnlineConfig::defaults();
    cfg.server_address = "127.0.0.1:7777";
    cfg.auth_username = "Alice";
    cfg.auth_token_hex = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    cfg.auth_token_server = "127.0.0.1:7777";

    OnlineAuthFormDraft draft{};
    draft.sync_initial_from(cfg);
    EXPECT_EQ(draft.username, std::string("Alice"));

    // Backspacing below 3 chars or switching to "Bob" only edits the draft, never cfg!
    draft.set_username("Al");
    EXPECT_EQ(draft.username, std::string("Al"));
    sanitize_online_config(cfg);
    edgecase::net::Bytes32 tok{};
    EXPECT_EQ(cfg.auth_username, std::string("Alice"));
    EXPECT_TRUE(has_saved_token_for_server(cfg, tok));

    draft.set_username("Bob_NewAccount_1234567890_Extra");
    EXPECT_EQ(draft.username.size(), edgecase::net::kMaxPlayerNameLen);
    EXPECT_EQ(cfg.auth_username, std::string("Alice"));
    EXPECT_TRUE(has_saved_token_for_server(cfg, tok));

    // Review Fix (Important #2): Re-entering InBrowser while already on Leaderboard/Profile auto-fetches once!
    bool lb_fetched = false;
    bool prof_fetched = false;
    std::string target{};

    // Not in browser yet -> None
    EXPECT_EQ(
        consume_browser_tab_auto_fetch(1, false, lb_fetched, prof_fetched, false, "Alice", "", target),
        BrowserAutoFetch::None);
    EXPECT_TRUE(!lb_fetched);

    // Already on Leaderboard tab (1) when entering InBrowser -> triggers Leaderboard once
    EXPECT_EQ(
        consume_browser_tab_auto_fetch(1, true, lb_fetched, prof_fetched, false, "Alice", "", target),
        BrowserAutoFetch::Leaderboard);
    EXPECT_TRUE(lb_fetched);
    EXPECT_EQ(
        consume_browser_tab_auto_fetch(1, true, lb_fetched, prof_fetched, false, "Alice", "", target),
        BrowserAutoFetch::None);

    // Already on Profile tab (2) after match/reconnect -> triggers Profile once for self (or lookup)
    EXPECT_EQ(
        consume_browser_tab_auto_fetch(2, true, lb_fetched, prof_fetched, false, "Alice", "", target),
        BrowserAutoFetch::Profile);
    EXPECT_TRUE(prof_fetched);
    EXPECT_EQ(target, std::string("Alice"));
    EXPECT_EQ(
        consume_browser_tab_auto_fetch(2, true, lb_fetched, prof_fetched, false, "Alice", "", target),
        BrowserAutoFetch::None);

    // Resetting profile_fetched with explicit lookup fetches that lookup even for Guest
    prof_fetched = false;
    target.clear();
    EXPECT_EQ(
        consume_browser_tab_auto_fetch(2, true, lb_fetched, prof_fetched, true, "GuestGuy", "Bob", target),
        BrowserAutoFetch::Profile);
    EXPECT_EQ(target, std::string("Bob"));
}

EDGECASE_TEST(test_fighter_silhouettes_and_stage_visual_themes) {
    using namespace edgecase::app;
    using namespace edgecase::sim;

    // 1. All 6 AnimStyle silhouettes are finite, positive, and visually distinct
    const FighterSilhouetteSpec s_bal = fighter_silhouette_for(AnimStyle::Balanced);
    const FighterSilhouetteSpec s_rush = fighter_silhouette_for(AnimStyle::Rushdown);
    const FighterSilhouetteSpec s_spac = fighter_silhouette_for(AnimStyle::Spacie);
    const FighterSilhouetteSpec s_flt = fighter_silhouette_for(AnimStyle::Floaty);
    const FighterSilhouetteSpec s_hvy = fighter_silhouette_for(AnimStyle::Heavy);
    const FighterSilhouetteSpec s_siege = fighter_silhouette_for(AnimStyle::Siege);

    for (const FighterSilhouetteSpec& s : {s_bal, s_rush, s_spac, s_flt, s_hvy, s_siege}) {
        EXPECT_TRUE(std::isfinite(s.torso_rx) && s.torso_rx > 0.05f);
        EXPECT_TRUE(std::isfinite(s.torso_rz) && s.torso_rz > 0.05f);
        EXPECT_TRUE(std::isfinite(s.chest_rx) && s.chest_rx > 0.05f);
        EXPECT_TRUE(std::isfinite(s.chest_rz) && s.chest_rz > 0.05f);
        EXPECT_TRUE(std::isfinite(s.upper_arm_r) && s.upper_arm_r > 0.03f);
        EXPECT_TRUE(std::isfinite(s.forearm_r) && s.forearm_r > 0.03f);
        EXPECT_TRUE(std::isfinite(s.hand_scale) && s.hand_scale > 0.05f);
        EXPECT_TRUE(std::isfinite(s.thigh_r) && s.thigh_r > 0.03f);
        EXPECT_TRUE(std::isfinite(s.shin_r) && s.shin_r > 0.03f);
        EXPECT_TRUE(std::isfinite(s.foot_len) && s.foot_len > 0.10f);
        EXPECT_TRUE(std::isfinite(s.foot_h) && s.foot_h > 0.05f);
        EXPECT_TRUE(std::isfinite(s.foot_w) && s.foot_w > 0.05f);
        EXPECT_TRUE(std::isfinite(s.head_sx) && s.head_sx > 0.10f);
        EXPECT_TRUE(std::isfinite(s.head_sy) && s.head_sy > 0.10f);
        EXPECT_TRUE(std::isfinite(s.head_sz) && s.head_sz > 0.10f);
        EXPECT_TRUE(std::isfinite(s.visor_w) && s.visor_w > 0.05f);
        EXPECT_TRUE(std::isfinite(s.visor_h) && s.visor_h > 0.03f);
        EXPECT_TRUE(std::isfinite(s.shoulder_pad_scale) && s.shoulder_pad_scale >= 0.0f);
    }

    // Rendered full-extent helpers: unit_box_ has extent 1.0, unit_sphere_ has diameter 2.0
    auto rendered_hand_width = [](const FighterSilhouetteSpec& s, float mod) -> float {
        const auto sc = fighter_hand_draw_scale(s, mod);
        return s.hand_boxy ? sc[0] : (sc[0] * 2.0f);
    };
    auto rendered_foot_len = [](const FighterSilhouetteSpec& s, float mod) -> float {
        const auto sc = fighter_foot_draw_scale(s, mod);
        return s.foot_round ? (sc[0] * 2.0f) : sc[0];
    };
    auto rendered_foot_height = [](const FighterSilhouetteSpec& s, float mod) -> float {
        const auto sc = fighter_foot_draw_scale(s, mod);
        return s.foot_round ? (sc[1] * 2.0f) : sc[1];
    };

    // Titan (Heavy): largest chest, forearms, blocky giant fists (even at mod=1.0 custom slot), and pauldrons
    EXPECT_TRUE(s_hvy.hand_boxy);
    EXPECT_EQ(s_hvy.accessory, HeadAccessory::HeavyHorns);
    EXPECT_TRUE(s_hvy.chest_rx > s_bal.chest_rx * 1.25f);
    EXPECT_TRUE(s_hvy.forearm_r > s_bal.forearm_r * 1.30f);
    EXPECT_TRUE(s_hvy.hand_scale > s_bal.hand_scale * 1.45f);
    EXPECT_TRUE(rendered_hand_width(s_hvy, 1.0f) > rendered_hand_width(s_bal, 1.0f) * 1.60f);
    EXPECT_TRUE(s_hvy.shoulder_pad_scale > s_bal.shoulder_pad_scale * 1.30f);

    // Zephyr (Floaty): plump round core, stubby arms, oversized round shoes, and unoccluded visor
    EXPECT_TRUE(s_flt.round_core);
    EXPECT_TRUE(s_flt.foot_round);
    EXPECT_EQ(s_flt.accessory, HeadAccessory::RoundBody);
    EXPECT_TRUE(s_flt.upper_arm_r < s_bal.upper_arm_r);
    EXPECT_TRUE(s_flt.foot_len > s_bal.foot_len * 1.30f);
    EXPECT_TRUE(rendered_foot_len(s_flt, 1.0f) > rendered_foot_len(s_bal, 1.0f) * 1.30f);
    EXPECT_TRUE(rendered_foot_len(s_flt, 1.0f) > rendered_foot_len(s_hvy, 1.0f));
    EXPECT_TRUE(std::fabs(rendered_foot_height(s_flt, 1.0f) - s_flt.foot_h) < 1e-4f);
    EXPECT_TRUE((s_flt.foot_len / s_flt.upper_arm_r) > (s_bal.foot_len / s_bal.upper_arm_r) * 1.5f);

    for (float test_mod : {0.9618f, 1.0f}) {
        const RoundCoreLayout rc = compute_round_core_layout(s_flt, test_mod);
        const float visor_front_x = rc.visor_center_x + 0.5f * rc.visor_depth_x;
        const float visor_back_x = rc.visor_center_x - 0.5f * rc.visor_depth_x;
        const float vh_half = 0.5f * s_flt.visor_h * test_mod;
        const float vw_half = 0.5f * s_flt.visor_w * test_mod;

        // Visor front face must cleanly protrude past the ellipsoid apex (zero occlusion anywhere)
        EXPECT_TRUE(visor_front_x > rc.radius_x + 0.02f * test_mod);

        // Visor back face must embed inside the ellipsoid even at the extreme top-outer visor corner
        const float y_top = rc.visor_rel_y + vh_half;
        const float radicand =
            1.0f - (y_top * y_top) / (rc.radius_y * rc.radius_y) - (vw_half * vw_half) / (rc.radius_z * rc.radius_z);
        EXPECT_TRUE(radicand > 0.0f);
        const float corner_sphere_x = rc.radius_x * std::sqrt(radicand);
        EXPECT_TRUE(visor_back_x < corner_sphere_x);
    }

    // Striker (Rushdown): sleek aerodynamic knee/shin greaves + swept helmet fin
    EXPECT_TRUE(s_rush.knee_guard);
    EXPECT_EQ(s_rush.accessory, HeadAccessory::SweptFin);

    // Blitz (Spacie): twin ears + back tail
    EXPECT_TRUE(s_spac.has_tail);
    EXPECT_EQ(s_spac.accessory, HeadAccessory::TwinEars);

    // Vanguard (Balanced): crested helmet, balanced proportions
    EXPECT_EQ(s_bal.accessory, HeadAccessory::Crest);
    EXPECT_TRUE(!s_bal.round_core);

    // Out-of-range AnimStyle falls back cleanly to Balanced
    const FighterSilhouetteSpec s_oor = fighter_silhouette_for(static_cast<AnimStyle>(99));
    EXPECT_EQ(s_oor.accessory, HeadAccessory::Crest);

    // 2. Stage visual themes: 8 built-in stages have distinct backdrop styles & palettes; Custom1..4 -> BlueprintGrid
    const StageVisualTheme t_arena = stage_visual_theme_for(StageId::Arena);
    const StageVisualTheme t_dream = stage_visual_theme_for(StageId::Dreamscape);
    const StageVisualTheme t_final = stage_visual_theme_for(StageId::FinalGrid);
    const StageVisualTheme t_spire = stage_visual_theme_for(StageId::Spire);
    const StageVisualTheme t_ship = stage_visual_theme_for(StageId::StarshipCruiser);
    const StageVisualTheme t_neon = stage_visual_theme_for(StageId::NeonOverpass);
    const StageVisualTheme t_cald = stage_visual_theme_for(StageId::CalderaForge);
    const StageVisualTheme t_casc = stage_visual_theme_for(StageId::CascadeGorge);
    const StageVisualTheme t_cust1 = stage_visual_theme_for(StageId::Custom1);
    const StageVisualTheme t_cust2 = stage_visual_theme_for(StageId::Custom2);
    const StageVisualTheme t_cust3 = stage_visual_theme_for(StageId::Custom3);
    const StageVisualTheme t_cust4 = stage_visual_theme_for(StageId::Custom4);
    const StageVisualTheme t_oor = stage_visual_theme_for(static_cast<StageId>(99));

    EXPECT_EQ(t_arena.backdrop_style, StageBackdropStyle::ForgeStruts);
    EXPECT_EQ(t_dream.backdrop_style, StageBackdropStyle::FloatingIsle);
    EXPECT_EQ(t_final.backdrop_style, StageBackdropStyle::SynthFins);
    EXPECT_EQ(t_spire.backdrop_style, StageBackdropStyle::CitadelPillars);
    EXPECT_EQ(t_ship.backdrop_style, StageBackdropStyle::StarshipFleet);
    EXPECT_EQ(t_neon.backdrop_style, StageBackdropStyle::NeonHighway);
    EXPECT_EQ(t_cald.backdrop_style, StageBackdropStyle::CalderaVolcano);
    EXPECT_EQ(t_casc.backdrop_style, StageBackdropStyle::CascadeCanyon);
    EXPECT_EQ(t_cust1.backdrop_style, StageBackdropStyle::BlueprintGrid);
    EXPECT_EQ(t_cust2.backdrop_style, StageBackdropStyle::BlueprintGrid);
    EXPECT_EQ(t_cust3.backdrop_style, StageBackdropStyle::BlueprintGrid);
    EXPECT_EQ(t_cust4.backdrop_style, StageBackdropStyle::BlueprintGrid);
    EXPECT_EQ(t_oor.backdrop_style, StageBackdropStyle::BlueprintGrid);

    auto color_dist = [](const std::array<float, 3>& a, const std::array<float, 3>& b) -> float {
        return std::fabs(a[0] - b[0]) + std::fabs(a[1] - b[1]) + std::fabs(a[2] - b[2]);
    };
    const std::array<StageVisualTheme, 8> builtins = {
        t_arena, t_dream, t_final, t_spire, t_ship, t_neon, t_cald, t_casc,
    };
    for (std::size_t i = 0; i < builtins.size(); ++i) {
        for (std::size_t j = i + 1u; j < builtins.size(); ++j) {
            EXPECT_TRUE(builtins[i].backdrop_style != builtins[j].backdrop_style);
            EXPECT_TRUE(color_dist(builtins[i].clear_color, builtins[j].clear_color) > 0.015f);
            EXPECT_TRUE(color_dist(builtins[i].deck_base, builtins[j].deck_base) > 0.05f);
            EXPECT_TRUE(
                color_dist(builtins[i].deck_rim, builtins[j].deck_rim) > 0.25f ||
                color_dist(builtins[i].plat_rim, builtins[j].plat_rim) > 0.25f);
        }
    }
}

EDGECASE_TEST(test_semver_user_paths_and_server_migration) {
    // 1. SemVer parsing & comparison
    {
        SemVer v{};
        EXPECT_TRUE(parse_semver("0.3.0", v));
        EXPECT_EQ(v.major, 0u);
        EXPECT_EQ(v.minor, 3u);
        EXPECT_EQ(v.patch, 0u);

        EXPECT_TRUE(parse_semver("v1.2.15", v));
        EXPECT_EQ(v.major, 1u);
        EXPECT_EQ(v.minor, 2u);
        EXPECT_EQ(v.patch, 15u);

        EXPECT_TRUE(parse_semver("V10.0.1", v));
        EXPECT_EQ(v.major, 10u);
        EXPECT_EQ(v.minor, 0u);
        EXPECT_EQ(v.patch, 1u);

        EXPECT_TRUE(!parse_semver("", v));
        EXPECT_TRUE(!parse_semver("0.3", v));
        EXPECT_TRUE(!parse_semver("0.3.0.1", v));
        EXPECT_TRUE(!parse_semver("v-1.0.0", v));
        EXPECT_TRUE(!parse_semver("1.2.abc", v));
        EXPECT_TRUE(!parse_semver("99999999999.0.0", v));
        EXPECT_TRUE(!parse_semver("1..0", v));

        EXPECT_EQ(compare_semver(SemVer{0u, 3u, 0u}, SemVer{0u, 3u, 1u}), -1);
        EXPECT_EQ(compare_semver(SemVer{0u, 3u, 1u}, SemVer{0u, 3u, 1u}), 0);
        EXPECT_EQ(compare_semver(SemVer{1u, 0u, 0u}, SemVer{0u, 99u, 99u}), 1);
        EXPECT_EQ(compare_semver(SemVer{0u, 4u, 0u}, SemVer{0u, 3u, 9u}), 1);

        SemVer cur{};
        EXPECT_TRUE(parse_semver(current_app_version(), cur));
#if defined(_WIN32)
        EXPECT_EQ(current_platform_key(), std::string_view("windows-x64"));
#elif defined(__linux__)
        EXPECT_EQ(current_platform_key(), std::string_view("linux-x64"));
#endif
    }

    // 2. Per-user config paths & non-destructive legacy migration + stale backup cleanup
    {
        const std::filesystem::path root =
            std::filesystem::temp_directory_path() / "edgecase_test_user_paths_3_3";
        std::error_code ec{};
        std::filesystem::remove_all(root, ec);
        std::filesystem::create_directories(root / "legacy", ec);

        const std::filesystem::path pref = root / "pref";
        const UserConfigPaths paths = build_user_config_paths(pref.string());
        EXPECT_TRUE(!paths.config_dir.empty());
        EXPECT_TRUE(paths.controls_json.find("edgecase_controls.json") != std::string::npos);
        EXPECT_TRUE(paths.online_json.find("edgecase_online.json") != std::string::npos);
        EXPECT_TRUE(paths.imgui_ini.find("imgui.ini") != std::string::npos);
        EXPECT_TRUE(paths.updates_dir.find("updates") != std::string::npos);

        const std::filesystem::path legacy_file = root / "legacy" / "edgecase_controls.json";
        // Missing legacy file -> false
        EXPECT_TRUE(!migrate_legacy_file_if_missing(legacy_file.string(), paths.controls_json));

        {
            std::ofstream ofs(legacy_file, std::ios::binary | std::ios::trunc);
            ofs << "{\"legacy\":true}\n";
        }
        // First migration copies legacy -> target while preserving legacy
        EXPECT_TRUE(migrate_legacy_file_if_missing(legacy_file.string(), paths.controls_json));
        EXPECT_TRUE(std::filesystem::exists(legacy_file));
        EXPECT_TRUE(std::filesystem::exists(paths.controls_json));

        // Second migration does NOT overwrite existing target
        {
            std::ofstream ofs(paths.controls_json, std::ios::binary | std::ios::trunc);
            ofs << "{\"updated\":true}\n";
        }
        EXPECT_TRUE(!migrate_legacy_file_if_missing(legacy_file.string(), paths.controls_json));
        {
            std::ifstream ifs(paths.controls_json, std::ios::binary);
            std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
            EXPECT_TRUE(content.find("updated") != std::string::npos);
        }

        // Identical source & target -> false
        EXPECT_TRUE(!migrate_legacy_file_if_missing(paths.controls_json, paths.controls_json));

        // Stale backup cleanup removes <exe>.old without touching <exe>
        const std::filesystem::path fake_exe = root / "edgecase_app.exe";
        const std::filesystem::path fake_old = root / "edgecase_app.exe.old";
        {
            std::ofstream ofs1(fake_exe, std::ios::binary);
            ofs1 << "MZ";
            std::ofstream ofs2(fake_old, std::ios::binary);
            ofs2 << "MZ";
        }
        cleanup_stale_backup_binary(fake_exe.string());
        EXPECT_TRUE(std::filesystem::exists(fake_exe));
        EXPECT_TRUE(!std::filesystem::exists(fake_old));

        std::filesystem::remove_all(root, ec);
    }

    // 3. Smart default-server migration & OnlineConfig persistence
    {
        OnlineConfig c1 = OnlineConfig::defaults();
        c1.server_address = "127.0.0.1:7777";
        c1.custom_server_address = false;
        apply_default_server_migration(c1, "edgecase.fly.dev:7777");
        EXPECT_EQ(c1.server_address, std::string("edgecase.fly.dev:7777"));
        EXPECT_TRUE(!c1.custom_server_address);

        // User explicitly typed 127.0.0.1:7777 -> preserved!
        OnlineConfig c2 = OnlineConfig::defaults();
        c2.server_address = "127.0.0.1:7777";
        c2.custom_server_address = true;
        apply_default_server_migration(c2, "edgecase.fly.dev:7777");
        EXPECT_EQ(c2.server_address, std::string("127.0.0.1:7777"));
        EXPECT_TRUE(c2.custom_server_address);

        // Non-loopback custom server -> preserved even if flag was false (legacy custom config)
        OnlineConfig c3 = OnlineConfig::defaults();
        c3.server_address = "lan.box:7777";
        c3.custom_server_address = false;
        apply_default_server_migration(c3, "edgecase.fly.dev:7777");
        EXPECT_EQ(c3.server_address, std::string("lan.box:7777"));

        // Save/load round-trip preserves custom_server_address and treats pre-3.3 JSON as false
        const std::filesystem::path cfg_path =
            std::filesystem::temp_directory_path() / "edgecase_test_online_cfg_3_3.json";
        std::error_code ec{};
        std::filesystem::remove(cfg_path, ec);

        OnlineConfig saved = OnlineConfig::defaults();
        saved.server_address = "127.0.0.1:7777";
        saved.custom_server_address = true;
        EXPECT_TRUE(save_online_config_file(cfg_path.string(), saved));

        OnlineConfig loaded{};
        EXPECT_TRUE(load_online_config_file(cfg_path.string(), loaded));
        EXPECT_TRUE(loaded.custom_server_address);
        EXPECT_EQ(loaded.server_address, std::string("127.0.0.1:7777"));

        // Legacy v2 JSON without custom_server_address field defaults to false
        {
            std::ofstream ofs(cfg_path, std::ios::binary | std::ios::trunc);
            ofs << "{\"version\":2,\"player_name\":\"Old\",\"server_address\":\"127.0.0.1:7777\"}\n";
        }
        OnlineConfig legacy_loaded{};
        EXPECT_TRUE(load_online_config_file(cfg_path.string(), legacy_loaded));
        EXPECT_TRUE(!legacy_loaded.custom_server_address);

        std::filesystem::remove(cfg_path, ec);
    }
}

EDGECASE_TEST(test_updater_manifest_validation_crypto_and_policy) {
    // 1. URL & artifact filename safety validators
    {
        EXPECT_TRUE(is_safe_update_url("https://github.com/xtkoeller/edgecase/releases/latest/download/manifest.json"));
        EXPECT_TRUE(!is_safe_update_url("http://example.com/manifest.json"));
        EXPECT_TRUE(!is_safe_update_url("file:///etc/passwd"));
        EXPECT_TRUE(!is_safe_update_url("https://evil.com/a;rm -rf /"));
        EXPECT_TRUE(!is_safe_update_url("https://evil.com/a\"b"));
        EXPECT_TRUE(!is_safe_update_url("https://evil.com/a b"));
        EXPECT_TRUE(!is_safe_update_url("https://evil.com/a\nb"));
        EXPECT_TRUE(!is_safe_update_url(""));
        EXPECT_TRUE(!is_safe_update_url("http://127.0.0.1:8080/m.json", false));
        EXPECT_TRUE(is_safe_update_url("http://127.0.0.1:8080/m.json", true));
        EXPECT_TRUE(is_safe_update_url("http://localhost:9000/m.json", true));

        EXPECT_TRUE(is_safe_artifact_filename("Edgecase-0.3.1-windows-x64.zip"));
        EXPECT_TRUE(is_safe_artifact_filename("Edgecase-0.3.1-linux-x64.AppImage"));
        EXPECT_TRUE(!is_safe_artifact_filename(""));
        EXPECT_TRUE(!is_safe_artifact_filename("../evil.exe"));
        EXPECT_TRUE(!is_safe_artifact_filename("sub/file.zip"));
        EXPECT_TRUE(!is_safe_artifact_filename("sub\\file.zip"));
        EXPECT_TRUE(!is_safe_artifact_filename("file name.zip"));
        EXPECT_TRUE(!is_safe_artifact_filename("a;b.zip"));
        EXPECT_TRUE(!is_safe_artifact_filename(".."));
    }

    // 2. Manifest parsing & strict rejection of malformed / unsafe inputs
    {
        const std::string good_hash_upper =
            "E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855";
        const std::string good_hash_lower =
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
        const std::string good_json =
            "{"
            "\"schema_version\":1,"
            "\"version\":\"0.3.1\","
            "\"protocol_version\":2,"
            "\"release_url\":\"https://github.com/xtkoeller/edgecase/releases/tag/v0.3.1\","
            "\"notes\":\"Balance pass\\t& fix\\nline2\","
            "\"artifacts\":{"
            "  \"windows-x64\":{"
            "    \"filename\":\"Edgecase-0.3.1-windows-x64.zip\","
            "    \"url\":\"https://github.com/xtkoeller/edgecase/releases/download/v0.3.1/Edgecase-0.3.1-windows-x64.zip\","
            "    \"sha256\":\"" + good_hash_upper + "\","
            "    \"size_bytes\":4200000"
            "  },"
            "  \"linux-x64\":{"
            "    \"filename\":\"Edgecase-0.3.1-linux-x64.AppImage\","
            "    \"url\":\"https://github.com/xtkoeller/edgecase/releases/download/v0.3.1/Edgecase-0.3.1-linux-x64.AppImage\","
            "    \"sha256\":\"" + good_hash_lower + "\","
            "    \"size_bytes\":4800000"
            "  }"
            "}}";

        UpdateManifestInfo m_win{};
        std::string err{};
        EXPECT_TRUE(parse_update_manifest(good_json, "windows-x64", m_win, err));
        EXPECT_EQ(m_win.version_str, std::string("0.3.1"));
        EXPECT_EQ(m_win.protocol_version, 2u);
        EXPECT_EQ(m_win.notes, std::string("Balance pass & fix line2"));
        EXPECT_TRUE(m_win.has_platform_artifact);
        EXPECT_EQ(m_win.artifact.filename, std::string("Edgecase-0.3.1-windows-x64.zip"));
        EXPECT_EQ(m_win.artifact.sha256_hex, good_hash_lower);
        EXPECT_EQ(m_win.artifact.size_bytes, 4200000ull);
        EXPECT_TRUE(is_update_available("0.3.0", m_win));
        EXPECT_TRUE(!is_update_available("0.3.1", m_win));
        EXPECT_TRUE(!is_update_available("0.4.0", m_win));

        UpdateManifestInfo m_lin{};
        EXPECT_TRUE(parse_update_manifest(good_json, "linux-x64", m_lin, err));
        EXPECT_TRUE(m_lin.has_platform_artifact);
        EXPECT_EQ(m_lin.artifact.filename, std::string("Edgecase-0.3.1-linux-x64.AppImage"));

        // Missing platform artifact still succeeds with has_platform_artifact == false (manual download fallback)
        UpdateManifestInfo m_other{};
        EXPECT_TRUE(parse_update_manifest(good_json, "macos-arm64", m_other, err));
        EXPECT_TRUE(!m_other.has_platform_artifact);

        // Reject bad schema_version
        UpdateManifestInfo bad{};
        EXPECT_TRUE(!parse_update_manifest(
            "{\"schema_version\":2,\"version\":\"0.3.1\",\"release_url\":\"https://github.com/xtkoeller/edgecase\"}",
            "windows-x64", bad, err));
        // Reject non-HTTPS artifact URL
        EXPECT_TRUE(!parse_update_manifest(
            "{\"schema_version\":1,\"version\":\"0.3.1\",\"release_url\":\"https://github.com/xtkoeller/edgecase\","
            "\"artifacts\":{\"windows-x64\":{\"filename\":\"a.zip\",\"url\":\"http://evil.com/a.zip\",\"sha256\":\""
            + good_hash_lower + "\",\"size_bytes\":100}}}",
            "windows-x64", bad, err));
        // Reject path traversal filename
        EXPECT_TRUE(!parse_update_manifest(
            "{\"schema_version\":1,\"version\":\"0.3.1\",\"release_url\":\"https://github.com/xtkoeller/edgecase\","
            "\"artifacts\":{\"windows-x64\":{\"filename\":\"../a.zip\",\"url\":\"https://github.com/a.zip\",\"sha256\":\""
            + good_hash_lower + "\",\"size_bytes\":100}}}",
            "windows-x64", bad, err));
        // Reject oversize artifact (> 256 MiB)
        EXPECT_TRUE(!parse_update_manifest(
            "{\"schema_version\":1,\"version\":\"0.3.1\",\"release_url\":\"https://github.com/xtkoeller/edgecase\","
            "\"artifacts\":{\"windows-x64\":{\"filename\":\"a.zip\",\"url\":\"https://github.com/a.zip\",\"sha256\":\""
            + good_hash_lower + "\",\"size_bytes\":300000000}}}",
            "windows-x64", bad, err));
        // Reject bad SHA-256 hex length
        EXPECT_TRUE(!parse_update_manifest(
            "{\"schema_version\":1,\"version\":\"0.3.1\",\"release_url\":\"https://github.com/xtkoeller/edgecase\","
            "\"artifacts\":{\"windows-x64\":{\"filename\":\"a.zip\",\"url\":\"https://github.com/a.zip\","
            "\"sha256\":\"deadbeef\",\"size_bytes\":100}}}",
            "windows-x64", bad, err));
    }

    // 3. File SHA-256 verification & PE/ELF executable magic checks
    {
        const std::filesystem::path tmp =
            std::filesystem::temp_directory_path() / "edgecase_test_updater_crypto_3_3";
        std::error_code ec{};
        std::filesystem::remove_all(tmp, ec);
        std::filesystem::create_directories(tmp, ec);

        const std::filesystem::path pe_file = tmp / "fake_win.exe";
        const std::filesystem::path elf_file = tmp / "fake_lin.AppImage";
        const std::filesystem::path txt_file = tmp / "garbage.bin";

        {
            std::ofstream ofs(pe_file, std::ios::binary | std::ios::trunc);
            const char bytes[] = {'M', 'Z', 0x00, 0x01, 'E', 'D', 'G', 'E'};
            ofs.write(bytes, sizeof(bytes));
        }
        {
            std::ofstream ofs(elf_file, std::ios::binary | std::ios::trunc);
            const char bytes[] = {0x7F, 'E', 'L', 'F', 0x02, 0x01, 0x01, 0x00};
            ofs.write(bytes, sizeof(bytes));
        }
        {
            std::ofstream ofs(txt_file, std::ios::binary | std::ios::trunc);
            ofs << "not an executable";
        }

        edgecase::net::Bytes32 pe_digest{};
        EXPECT_TRUE(sha256_file(pe_file.string(), pe_digest));
        const std::string pe_hex = edgecase::net::to_hex(pe_digest.data(), pe_digest.size());
        EXPECT_TRUE(verify_file_sha256(pe_file.string(), pe_hex));

        // 1-char tamper in expected hash fails
        std::string tampered = pe_hex;
        tampered[0] = (tampered[0] == 'a') ? 'b' : 'a';
        EXPECT_TRUE(!verify_file_sha256(pe_file.string(), tampered));

        EXPECT_TRUE(verify_executable_magic(pe_file.string(), "windows-x64"));
        EXPECT_TRUE(!verify_executable_magic(pe_file.string(), "linux-x64"));
        EXPECT_TRUE(verify_executable_magic(elf_file.string(), "linux-x64"));
        EXPECT_TRUE(!verify_executable_magic(elf_file.string(), "windows-x64"));
        EXPECT_TRUE(!verify_executable_magic(txt_file.string(), "windows-x64"));
        EXPECT_TRUE(!verify_executable_magic(txt_file.string(), "linux-x64"));

        std::filesystem::remove_all(tmp, ec);
    }

    // 4. Update apply-mode policy matrix (Studio guard, Windows, Linux AppImage vs loose binary/no curl)
    {
        std::string reason{};
        EXPECT_EQ(
            detect_update_apply_mode(true, "windows-x64", "C:/Edgecase/edgecase_app.exe", "", false, &reason),
            UpdateApplyMode::ManualDownloadOnly);
        EXPECT_TRUE(!reason.empty());

        EXPECT_EQ(
            detect_update_apply_mode(true, "linux-x64", "/tmp/edgecase_app", "/home/u/Edgecase.AppImage", true, &reason),
            UpdateApplyMode::ManualDownloadOnly);

        EXPECT_EQ(
            detect_update_apply_mode(false, "windows-x64", "C:/Edgecase/edgecase_app.exe", "", false, &reason),
            UpdateApplyMode::SelfReplace);

        EXPECT_EQ(
            detect_update_apply_mode(false, "windows-x64", "", "", false, &reason),
            UpdateApplyMode::ManualDownloadOnly);

        EXPECT_EQ(
            detect_update_apply_mode(false, "linux-x64", "/tmp/mount/usr/bin/edgecase_app", "/home/u/Edgecase.AppImage", true, &reason),
            UpdateApplyMode::SelfReplace);

        EXPECT_EQ(
            detect_update_apply_mode(false, "linux-x64", "/usr/local/bin/edgecase_app", "", true, &reason),
            UpdateApplyMode::ManualDownloadOnly);

        EXPECT_EQ(
            detect_update_apply_mode(false, "linux-x64", "/tmp/mount/usr/bin/edgecase_app", "/home/u/Edgecase.AppImage", false, &reason),
            UpdateApplyMode::ManualDownloadOnly);

        // Read-only install directories MUST fall back to ManualDownloadOnly on both Windows & Linux
        EXPECT_EQ(
            detect_update_apply_mode(false, "windows-x64", "C:/Program Files/Edgecase/edgecase_app.exe", "", false, &reason, false),
            UpdateApplyMode::ManualDownloadOnly);
        EXPECT_TRUE(reason.find("read-only") != std::string::npos || reason.find("writable") != std::string::npos);

        EXPECT_EQ(
            detect_update_apply_mode(false, "linux-x64", "/tmp/mount/usr/bin/edgecase_app", "/opt/Edgecase.AppImage", true, &reason, false),
            UpdateApplyMode::ManualDownloadOnly);

        // Directory writability probe returns true for writable temp dir and false for non-existent path
        const std::filesystem::path probe_dir =
            std::filesystem::temp_directory_path() / "edgecase_test_writable_probe_3_3";
        std::error_code probe_ec{};
        std::filesystem::remove_all(probe_dir, probe_ec);
        EXPECT_TRUE(!is_directory_writable(probe_dir.string()));
        std::filesystem::create_directories(probe_dir, probe_ec);
        EXPECT_TRUE(is_directory_writable(probe_dir.string()));
        std::filesystem::remove_all(probe_dir, probe_ec);

        // HTTPS-to-HTTP redirect downgrade protection MUST be enabled
        EXPECT_TRUE(updater_blocks_https_downgrade_redirects());

        // Update restart gate: never relaunch on user quit or while in OnlineMatch
        EXPECT_TRUE(should_apply_update_restart(true, false, false));
        EXPECT_TRUE(!should_apply_update_restart(false, false, false));
        EXPECT_TRUE(!should_apply_update_restart(true, true, false));
        EXPECT_TRUE(!should_apply_update_restart(true, false, true));
        EXPECT_TRUE(!should_apply_update_restart(true, true, true));
    }
}

EDGECASE_TEST(test_stylized_cyber_meshes_normals_bounds_and_flat_slab_top) {
    auto verify_mesh = [](const std::vector<MeshVertex>& verts,
                          float max_abs_x, float max_abs_y, float max_abs_z,
                          float min_rad, float max_rad) {
        EXPECT_TRUE(!verts.empty());
        EXPECT_EQ(verts.size() % 3u, static_cast<std::size_t>(0));
        for (std::size_t i = 0; i < verts.size(); i += 3u) {
            const MeshVertex& a = verts[i];
            const MeshVertex& b = verts[i + 1u];
            const MeshVertex& c = verts[i + 2u];
            for (const MeshVertex* v : {&a, &b, &c}) {
                EXPECT_TRUE(std::isfinite(v->px) && std::isfinite(v->py) && std::isfinite(v->pz));
                EXPECT_TRUE(std::isfinite(v->nx) && std::isfinite(v->ny) && std::isfinite(v->nz));
                EXPECT_TRUE(std::fabs(v->px) <= max_abs_x);
                EXPECT_TRUE(std::fabs(v->py) <= max_abs_y);
                EXPECT_TRUE(std::fabs(v->pz) <= max_abs_z);
                const float nlen = std::sqrt(v->nx * v->nx + v->ny * v->ny + v->nz * v->nz);
                EXPECT_TRUE(std::fabs(nlen - 1.0f) < 1e-4f);
                if (min_rad > 0.0f) {
                    const float r = std::sqrt(v->px * v->px + v->py * v->py + v->pz * v->pz);
                    EXPECT_TRUE(r >= min_rad && r <= max_rad);
                }
            }
            const float cx = (a.px + b.px + c.px) / 3.0f;
            const float cy = (a.py + b.py + c.py) / 3.0f;
            const float cz = (a.pz + b.pz + c.pz) / 3.0f;
            const float e1x = b.px - a.px, e1y = b.py - a.py, e1z = b.pz - a.pz;
            const float e2x = c.px - a.px, e2y = c.py - a.py, e2z = c.pz - a.pz;
            const float nx = e1y * e2z - e1z * e2y;
            const float ny = e1z * e2x - e1x * e2z;
            const float nz = e1x * e2y - e1y * e2x;
            const float winding_dot = cx * nx + cy * ny + cz * nz;
            const float normal_dot = cx * a.nx + cy * a.ny + cz * a.nz;
            EXPECT_TRUE(winding_dot > 0.0f);
            EXPECT_TRUE(normal_dot > 0.0f);
        }
    };

    // 1. Chamfer box default & clamped extreme bevel values
    const std::vector<MeshVertex> chamfer = build_chamfer_box_mesh(0.14f);
    EXPECT_TRUE(chamfer.size() >= static_cast<std::size_t>(44u * 3u));
    verify_mesh(chamfer, 0.501f, 0.501f, 0.501f, 0.0f, 0.0f);

    for (float b : {0.0f, 0.49f, -1.0f, 9.0f, std::numeric_limits<float>::quiet_NaN()}) {
        const std::vector<MeshVertex> clamped = build_chamfer_box_mesh(b);
        verify_mesh(clamped, 0.501f, 0.501f, 0.501f, 0.0f, 0.0f);
    }

    // 2. Bevel slab: full-width flat top at y = +0.5, tapered underside at y = -0.5
    const std::vector<MeshVertex> slab = build_bevel_slab_mesh();
    verify_mesh(slab, 0.501f, 0.501f, 0.501f, 0.0f, 0.0f);
    float top_min_x = 1e9f, top_max_x = -1e9f, top_min_z = 1e9f, top_max_z = -1e9f;
    float bot_min_x = 1e9f, bot_max_x = -1e9f, bot_min_z = 1e9f, bot_max_z = -1e9f;
    for (const MeshVertex& v : slab) {
        if (v.py >= 0.499f) {
            top_min_x = std::min(top_min_x, v.px);
            top_max_x = std::max(top_max_x, v.px);
            top_min_z = std::min(top_min_z, v.pz);
            top_max_z = std::max(top_max_z, v.pz);
        } else if (v.py <= -0.499f) {
            bot_min_x = std::min(bot_min_x, v.px);
            bot_max_x = std::max(bot_max_x, v.px);
            bot_min_z = std::min(bot_min_z, v.pz);
            bot_max_z = std::max(bot_max_z, v.pz);
        }
    }
    EXPECT_TRUE(top_min_x <= -0.499f && top_max_x >= 0.499f);
    EXPECT_TRUE(top_min_z <= -0.499f && top_max_z >= 0.499f);
    EXPECT_TRUE(bot_min_x >= -0.45f && bot_max_x <= 0.45f);
    EXPECT_TRUE(bot_min_z >= -0.44f && bot_max_z <= 0.44f);

    // 3. Faceted armor mesh (10-sided sculpted torso/armor with front ridge)
    const std::vector<MeshVertex> armor = build_faceted_armor_mesh();
    verify_mesh(armor, 0.65f, 0.501f, 0.65f, 0.0f, 0.0f);

    // 4. Geodesic hex shield mesh (exact 80-triangle subdivided icosahedron on unit sphere)
    const std::vector<MeshVertex> shield = build_hex_shield_mesh();
    EXPECT_EQ(shield.size(), static_cast<std::size_t>(80u * 3u));
    verify_mesh(shield, 1.02f, 1.02f, 1.02f, 0.98f, 1.02f);
}

EDGECASE_TEST(test_vfx_system_triggers_shield_filter_ko_edges_trails_and_caps) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<uint8_t, kMaxPlayers> colors = {0u, 1u, 2u, 3u, 4u, 5u};
    const GameState base = init_game_state(1u, 2u, roster, 4u, rules);

    // 1. Footwork dust & midair / dodge rings
    {
        VfxSystem vfx{};
        GameState prev = base;
        prev.fighters[0].grounded = 1u;
        prev.fighters[0].action_state = ActionState::Jumpsquat;
        GameState curr = prev;
        curr.fighters[0].grounded = 0u;
        curr.fighters[0].action_state = ActionState::Jump;
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_TRUE(vfx.active_particle_count() >= 3u);

        vfx.clear();
        prev = base;
        prev.fighters[0].grounded = 0u;
        prev.fighters[0].action_state = ActionState::Fall;
        curr = prev;
        curr.fighters[0].grounded = 1u;
        curr.fighters[0].action_state = ActionState::Landing;
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_TRUE(vfx.active_particle_count() >= 3u);

        // Midair jump spawns expanding horizontal ring
        vfx.clear();
        prev = base;
        prev.fighters[0].grounded = 0u;
        prev.fighters[0].action_state = ActionState::Fall;
        prev.fighters[0].jumps_remaining = 1u;
        curr = prev;
        curr.fighters[0].action_state = ActionState::Jump;
        curr.fighters[0].jumps_remaining = 0u;
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_TRUE(vfx.active_ring_count() >= 1u);
        bool found_horiz_ring = false;
        for (const VfxRing& r : vfx.rings()) {
            if (r.active && std::fabs(r.normal.y) > 0.8f) {
                found_horiz_ring = true;
            }
        }
        EXPECT_TRUE(found_horiz_ring);

        // AirDodge & SpotDodge spawn burst ring
        for (ActionState dodge_st : {ActionState::AirDodge, ActionState::SpotDodge}) {
            vfx.clear();
            prev = base;
            curr = prev;
            curr.fighters[0].action_state = dodge_st;
            vfx.on_state_step(prev, curr, rules, colors);
            EXPECT_TRUE(vfx.active_ring_count() >= 1u);
        }
    }

    // 2. Shield passive-drain filter & ShieldBreak shatter
    {
        VfxSystem vfx{};
        GameState prev = base;
        prev.fighters[1].action_state = ActionState::Shield;
        prev.fighters[1].shield_hp = Fixed32::from_int(40);
        prev.fighters[1].shieldstun_frames = 0u;

        // Passive drain per frame MUST spawn 0 rings and 0 sparks
        GameState passive_curr = prev;
        passive_curr.fighters[1].shield_hp = prev.fighters[1].shield_hp - rules.physics.shield_drain_per_frame;
        vfx.on_state_step(prev, passive_curr, rules, colors);
        EXPECT_EQ(vfx.active_ring_count(), static_cast<std::size_t>(0));
        EXPECT_EQ(vfx.active_particle_count(), static_cast<std::size_t>(0));

        // True block via shieldstun rise spawns ripple ring + sparks
        GameState block_stun = prev;
        block_stun.fighters[1].shieldstun_frames = 6u;
        vfx.on_state_step(prev, block_stun, rules, colors);
        EXPECT_TRUE(vfx.active_ring_count() >= 1u);
        EXPECT_TRUE(vfx.active_particle_count() >= 4u);

        // True block via shield_hp drop exceeding passive drain + 0.05
        vfx.clear();
        GameState block_hp = prev;
        block_hp.fighters[1].shield_hp = prev.fighters[1].shield_hp - Fixed32::from_int(4);
        vfx.on_state_step(prev, block_hp, rules, colors);
        EXPECT_TRUE(vfx.active_ring_count() >= 1u);
        EXPECT_TRUE(vfx.active_particle_count() >= 4u);

        // ShieldBreak spawns >= 10 shatter sparks + >= 2 rings
        vfx.clear();
        GameState broken = prev;
        broken.fighters[1].action_state = ActionState::ShieldBreak;
        broken.fighters[1].shield_hp = Fixed32::zero();
        vfx.on_state_step(prev, broken, rules, colors);
        EXPECT_TRUE(vfx.active_particle_count() >= 10u);
        EXPECT_TRUE(vfx.active_ring_count() >= 2u);
    }

    // 3. Light vs Heavy hit spark & ring scaling
    {
        VfxSystem light_vfx{};
        GameState prev = base;
        GameState light_curr = prev;
        light_curr.fighters[1].damage = prev.fighters[1].damage + Fixed32::from_int(4);
        light_curr.fighters[1].action_state = ActionState::Hitlag;
        light_curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(30, 100), Fixed32::from_ratio(15, 100)};
        light_vfx.on_state_step(prev, light_curr, rules, colors);
        const std::size_t light_sparks = light_vfx.active_particle_count();
        EXPECT_TRUE(light_sparks >= 5u);
        EXPECT_EQ(light_vfx.active_ring_count(), static_cast<std::size_t>(1));

        VfxSystem heavy_vfx{};
        GameState heavy_curr = prev;
        heavy_curr.fighters[1].damage = prev.fighters[1].damage + Fixed32::from_int(16);
        heavy_curr.fighters[1].action_state = ActionState::Hitlag;
        heavy_curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(120, 100), Fixed32::from_ratio(60, 100)};
        heavy_vfx.on_state_step(prev, heavy_curr, rules, colors);
        EXPECT_TRUE(heavy_vfx.active_particle_count() > light_sparks);
        EXPECT_EQ(heavy_vfx.active_ring_count(), static_cast<std::size_t>(2));
    }

    // 4. KO blast-zone flare edge selection (both Final-Stock Inactive & Non-Final-Stock Respawn)
    {
        const StageDef& st = rules.stage(static_cast<StageId>(base.stage.stage_id));
        const float bx_max = static_cast<float>(st.blast_x_max.raw) / 65536.0f;
        const float bx_min = static_cast<float>(st.blast_x_min.raw) / 65536.0f;

        // 4a. Final-stock KO: curr.active == 0, curr.pos = (+33, 4) past right blast wall
        VfxSystem vfx{};
        GameState prev = base;
        prev.fighters[1].stocks = 1u;
        prev.fighters[1].pos = Vec2{Fixed32::from_int(31), Fixed32::from_int(4)};
        GameState curr = prev;
        curr.fighters[1].active = 0u;
        curr.fighters[1].stocks = 0u;
        curr.fighters[1].action_state = ActionState::Inactive;
        curr.fighters[1].pos = Vec2{Fixed32::from_int(33), Fixed32::from_int(4)};
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_EQ(vfx.active_ko_flare_count(), static_cast<std::size_t>(1));
        bool verified_right = false;
        for (const VfxKoFlare& kf : vfx.ko_flares()) {
            if (kf.active) {
                EXPECT_TRUE(std::fabs(kf.origin.x - bx_max) < 0.05f);
                EXPECT_TRUE(kf.dir.x < -0.5f);
                verified_right = true;
            }
        }
        EXPECT_TRUE(verified_right);

        // 4b. Non-final-stock KO: curr teleported to Respawn (0, 10), prev crossed left wall
        vfx.clear();
        prev = base;
        prev.fighters[1].stocks = 3u;
        prev.fighters[1].pos = Vec2{Fixed32::from_ratio(-315, 10), Fixed32::from_int(2)};
        prev.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(-12, 10), Fixed32::zero()};
        curr = prev;
        curr.fighters[1].stocks = 2u;
        curr.fighters[1].action_state = ActionState::Respawn;
        curr.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::from_int(10)};
        curr.fighters[1].vel = Vec2{};
        curr.fighters[1].knockback_vel = Vec2{};
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_EQ(vfx.active_ko_flare_count(), static_cast<std::size_t>(1));
        bool verified_left = false;
        for (const VfxKoFlare& kf : vfx.ko_flares()) {
            if (kf.active) {
                EXPECT_TRUE(std::fabs(kf.origin.x - bx_min) < 0.05f);
                EXPECT_TRUE(kf.dir.x > 0.5f);
                verified_left = true;
            }
        }
        EXPECT_TRUE(verified_left);
    }

    // 5. Active-hitbox-only limb trails, fadeout, and teleport/clear wipe
    {
        VfxSystem vfx{};
        GameState prev = base;
        GameState curr = base;

        // Idle & Run produce 0 trail points
        curr.fighters[0].action_state = ActionState::Idle;
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_EQ(vfx.active_trail_point_count(0u), static_cast<std::size_t>(0));

        curr.fighters[0].action_state = ActionState::Run;
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_EQ(vfx.active_trail_point_count(0u), static_cast<std::size_t>(0));

        // Jab startup (frame 1) & recovery (frame 10) produce 0 trail points
        curr.fighters[0].action_state = ActionState::Attack;
        curr.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::Jab);
        curr.fighters[0].state_frame = 1u;
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_EQ(vfx.active_trail_point_count(0u), static_cast<std::size_t>(0));

        curr.fighters[0].state_frame = 10u;
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_EQ(vfx.active_trail_point_count(0u), static_cast<std::size_t>(0));

        // Jab active frames (3..5) record >= 2 trail points
        for (uint16_t f = 3u; f <= 5u; ++f) {
            prev = curr;
            curr.fighters[0].state_frame = f;
            vfx.on_state_step(prev, curr, rules, colors);
            vfx.tick(1.0f / 60.0f);
        }
        EXPECT_TRUE(vfx.active_trail_point_count(0u) >= 2u);

        // Advancing 0.20s in steps fades trails back to 0
        for (int i = 0; i < 6; ++i) {
            vfx.tick(0.04f);
        }
        EXPECT_EQ(vfx.active_trail_point_count(0u), static_cast<std::size_t>(0));

        // Respawn/teleport immediately wipes trails
        curr.fighters[0].state_frame = 3u;
        vfx.on_state_step(prev, curr, rules, colors);
        curr.fighters[0].state_frame = 4u;
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_TRUE(vfx.active_trail_point_count(0u) >= 2u);
        prev = curr;
        curr.fighters[0].action_state = ActionState::Respawn;
        curr.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(10)};
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_EQ(vfx.active_trail_point_count(0u), static_cast<std::size_t>(0));
    }

    // 6. Pool overflow caps & hostile dt safety (NaN / negative / huge dt)
    {
        VfxSystem vfx{};
        GameState prev = base;
        GameState curr = base;
        for (int i = 0; i < 500; ++i) {
            prev = curr;
            curr.fighters[1].damage = prev.fighters[1].damage + Fixed32::from_int(16);
            curr.fighters[1].action_state = ActionState::Hitlag;
            curr.fighters[1].knockback_vel = Vec2{Fixed32::from_int(1), Fixed32::from_ratio(50, 100)};
            if (i % 50 == 0) {
                curr.fighters[1].stocks = static_cast<uint8_t>(std::max(0, static_cast<int>(prev.fighters[1].stocks) - 1));
                curr.fighters[1].action_state = ActionState::Respawn;
            }
            vfx.on_state_step(prev, curr, rules, colors);
        }
        EXPECT_TRUE(vfx.active_particle_count() <= VfxSystem::kMaxParticles);
        EXPECT_TRUE(vfx.active_ring_count() <= VfxSystem::kMaxRings);
        EXPECT_TRUE(vfx.active_ko_flare_count() <= VfxSystem::kMaxKoFlares);

        vfx.tick(std::numeric_limits<float>::quiet_NaN());
        vfx.tick(-1.0f);
        vfx.tick(99.0f);
        for (const VfxParticle& p : vfx.particles()) {
            if (!p.active) continue;
            EXPECT_TRUE(std::isfinite(p.pos.x) && std::isfinite(p.pos.y) && std::isfinite(p.pos.z));
            EXPECT_TRUE(std::isfinite(p.vel.x) && std::isfinite(p.vel.y) && std::isfinite(p.vel.z));
            EXPECT_TRUE(std::isfinite(p.age) && p.age >= 0.0f && p.age < p.lifetime);
        }
        for (const VfxRing& r : vfx.rings()) {
            if (!r.active) continue;
            EXPECT_TRUE(std::isfinite(r.pos.x) && std::isfinite(r.pos.y) && std::isfinite(r.age));
        }
        for (const VfxKoFlare& kf : vfx.ko_flares()) {
            if (!kf.active) continue;
            EXPECT_TRUE(std::isfinite(kf.origin.x) && std::isfinite(kf.origin.y) && std::isfinite(kf.age));
        }
        vfx.clear();
        EXPECT_EQ(vfx.active_particle_count(), static_cast<std::size_t>(0));
        EXPECT_EQ(vfx.active_ring_count(), static_cast<std::size_t>(0));
        EXPECT_EQ(vfx.active_ko_flare_count(), static_cast<std::size_t>(0));
    }
}

EDGECASE_TEST(test_backdrop_depth_separation_and_vfx_ui_default) {
    // 1. Default VFX preference is enabled & lifecycle transition guard covers preview/F4/stage/mode/rewind
    EXPECT_TRUE(kDefaultVfxEnabled);
    EXPECT_TRUE(!should_clear_vfx_on_transition(false, false, false, false, false, false));
    EXPECT_TRUE(should_clear_vfx_on_transition(true, false, false, false, false, false));
    EXPECT_TRUE(should_clear_vfx_on_transition(false, false, true, false, false, false));
    EXPECT_TRUE(should_clear_vfx_on_transition(false, false, false, true, false, false));
    EXPECT_TRUE(should_clear_vfx_on_transition(false, false, false, false, true, false));
    EXPECT_TRUE(should_clear_vfx_on_transition(false, false, false, false, false, true));

    // 2. All 9 StageBackdropStyle stages produce non-empty, finite, deep (z <= -12), fog-blended moving backdrops
    const std::array<StageId, 9> stages = {
        StageId::Arena,
        StageId::Dreamscape,
        StageId::FinalGrid,
        StageId::Spire,
        StageId::StarshipCruiser,
        StageId::NeonOverpass,
        StageId::CalderaForge,
        StageId::CascadeGorge,
        StageId::Custom1,
    };
    for (StageId sid : stages) {
        const std::vector<BackdropElement> at0 = compute_stage_backdrop_elements(sid, 0.0f);
        const std::vector<BackdropElement> at1 = compute_stage_backdrop_elements(sid, 1.5f);
        const std::vector<BackdropElement> at_nan =
            compute_stage_backdrop_elements(sid, std::numeric_limits<float>::quiet_NaN());

        EXPECT_TRUE(!at0.empty());
        EXPECT_EQ(at0.size(), at1.size());
        EXPECT_EQ(at0.size(), at_nan.size());

        bool moved = false;
        for (std::size_t k = 0; k < at0.size(); ++k) {
            const BackdropElement& e0 = at0[k];
            const BackdropElement& e1 = at1[k];
            const BackdropElement& en = at_nan[k];

            EXPECT_TRUE(std::isfinite(e0.pos.x) && std::isfinite(e0.pos.y) && std::isfinite(e0.pos.z));
            EXPECT_TRUE(std::isfinite(e0.scale.x) && std::isfinite(e0.scale.y) && std::isfinite(e0.scale.z));
            EXPECT_TRUE(std::isfinite(e0.rot_x) && std::isfinite(e0.rot_y) && std::isfinite(e0.rot_z));
            EXPECT_TRUE(std::isfinite(en.pos.x) && std::isfinite(en.pos.y) && std::isfinite(en.pos.z));

            // Strict depth & atmospheric separation behind the active z in [-2, +2] combat plane
            EXPECT_TRUE(e0.pos.z <= -12.0f);
            EXPECT_TRUE(e1.pos.z <= -12.0f);
            EXPECT_TRUE(e0.fog_weight >= 0.50f && e0.fog_weight <= 0.90f);

            const float delta =
                std::fabs(e1.pos.x - e0.pos.x) +
                std::fabs(e1.pos.y - e0.pos.y) +
                std::fabs(e1.pos.z - e0.pos.z) +
                std::fabs(e1.rot_x - e0.rot_x) +
                std::fabs(e1.rot_y - e0.rot_y) +
                std::fabs(e1.rot_z - e0.rot_z) +
                std::fabs(e1.emissive - e0.emissive);
            if (delta > 0.005f) {
                moved = true;
            }
        }
        EXPECT_TRUE(moved);
    }
}

EDGECASE_TEST(test_pass_4_2_review_fixes_backdrop_z_extent_neutral_tech_and_frame1_shield) {
    // 1. Important #1: Every rotated backdrop ring & solid MUST stay strictly behind the z = -8.5 grid (max_z <= -9.5)
    const std::array<StageId, 9> stages = {
        StageId::Arena,
        StageId::Dreamscape,
        StageId::FinalGrid,
        StageId::Spire,
        StageId::StarshipCruiser,
        StageId::NeonOverpass,
        StageId::CalderaForge,
        StageId::CascadeGorge,
        StageId::Custom1,
    };
    const std::array<float, 8> sample_times = {0.0f, 1.5f, 4.0f, 7.85f, 11.2f, 15.7f, 23.5f, 31.4f};
    for (StageId sid : stages) {
        for (float t : sample_times) {
            const std::vector<BackdropElement> els = compute_stage_backdrop_elements(sid, t);
            for (const BackdropElement& el : els) {
                const float cx = std::cos(el.rot_x), sx = std::sin(el.rot_x);
                const float cy = std::cos(el.rot_y), sy = std::sin(el.rot_y);
                const float r20 = -sy;
                const float r21 = sx * cy;
                const float r22 = cx * cy;
                float front_z = el.pos.z;
                if (el.shape == BackdropShape::Ring) {
                    front_z = el.pos.z + el.scale.x * std::hypot(r20, r21);
                } else {
                    const float half_mul = (el.shape == BackdropShape::Octa) ? 1.0f : 0.65f;
                    front_z = el.pos.z + half_mul * (
                        std::fabs(r20) * el.scale.x +
                        std::fabs(r21) * el.scale.y +
                        std::fabs(r22) * el.scale.z);
                }
                EXPECT_TRUE(front_z <= -9.5f);
            }
        }
    }

    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<uint8_t, kMaxPlayers> colors = {0u, 1u, 2u, 3u, 4u, 5u};
    const GameState base = init_game_state(1u, 2u, roster, 4u, rules);

    // 2. Important #2: Neutral floor tech (Hitstun -> Landing with tech_window 0x40u) emits burst ring + additive sparks
    {
        VfxSystem vfx{};
        GameState prev = base;
        prev.fighters[0].grounded = 0u;
        prev.fighters[0].action_state = ActionState::Hitstun;
        prev.fighters[0].hitstun_frames = 12u;

        GameState curr = prev;
        curr.fighters[0].grounded = 1u;
        curr.fighters[0].action_state = ActionState::Landing;
        curr.fighters[0].hitstun_frames = 0u;
        curr.fighters[0].invuln_frames = 14u;
        curr.fighters[0].tech_window = 0x40u;

        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_TRUE(vfx.active_ring_count() >= 1u);
        std::size_t additive_sparks = 0u;
        for (const VfxParticle& p : vfx.particles()) {
            if (p.active && p.additive) {
                ++additive_sparks;
            }
        }
        EXPECT_TRUE(additive_sparks >= 4u);
    }

    // 3. Re-graded Important #3: Frame-1 instant shield raise + block emits ripple ring + sparks
    {
        VfxSystem vfx{};
        GameState prev = base;
        prev.fighters[1].action_state = ActionState::Idle;
        prev.fighters[1].shield_hp = kShieldMaxHp;
        prev.fighters[1].shieldstun_frames = 0u;

        GameState curr = prev;
        curr.fighters[1].action_state = ActionState::Shield;
        curr.fighters[1].shield_hp = kShieldMaxHp - Fixed32::from_int(5);
        curr.fighters[1].shieldstun_frames = 6u;

        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_TRUE(vfx.active_ring_count() >= 1u);
        EXPECT_TRUE(vfx.active_particle_count() >= 4u);
    }
}

EDGECASE_TEST(test_grounded_foot_ik_plants_idle_feet_flat_and_prevents_ground_sinking) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, 5> chars = {
        CharacterId::Base,
        CharacterId::Striker,
        CharacterId::Blitz,
        CharacterId::Zephyr,
        CharacterId::Titan,
    };

    auto det3 = [](const std::array<float, 9>& m) -> float {
        return m[0] * (m[4] * m[8] - m[5] * m[7])
             - m[1] * (m[3] * m[8] - m[5] * m[6])
             + m[2] * (m[3] * m[7] - m[4] * m[6]);
    };
    auto dist3 = [](Vec3f a, Vec3f b) -> float {
        const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    auto to_f = [](Fixed32 f) -> float { return static_cast<float>(f.raw) / 65536.0f; };

    const std::size_t pelvis_i = static_cast<std::size_t>(BoneId::Pelvis);
    const std::size_t hip_l_i = static_cast<std::size_t>(BoneId::HipL);
    const std::size_t knee_l_i = static_cast<std::size_t>(BoneId::KneeL);
    const std::size_t foot_l_i = static_cast<std::size_t>(BoneId::FootL);
    const std::size_t hip_r_i = static_cast<std::size_t>(BoneId::HipR);
    const std::size_t knee_r_i = static_cast<std::size_t>(BoneId::KneeR);
    const std::size_t foot_r_i = static_cast<std::size_t>(BoneId::FootR);

    // 1. All 5 characters in grounded Idle (both facings & elevated platform): feet locked flat on floor_y,
    //    exact bone lengths preserved, level boot soles, zero foot slide, and active breathing bob!
    for (CharacterId cid : chars) {
        const CharacterDef& def = rules.character(cid);
        const float l1_l = std::sqrt(
            to_f(def.rest_offsets[knee_l_i].x) * to_f(def.rest_offsets[knee_l_i].x) +
            to_f(def.rest_offsets[knee_l_i].y) * to_f(def.rest_offsets[knee_l_i].y) +
            to_f(def.rest_offsets[knee_l_i].z) * to_f(def.rest_offsets[knee_l_i].z));
        const float l2_l = std::sqrt(
            to_f(def.rest_offsets[foot_l_i].x) * to_f(def.rest_offsets[foot_l_i].x) +
            to_f(def.rest_offsets[foot_l_i].y) * to_f(def.rest_offsets[foot_l_i].y) +
            to_f(def.rest_offsets[foot_l_i].z) * to_f(def.rest_offsets[foot_l_i].z));

        for (int8_t facing : {static_cast<int8_t>(1), static_cast<int8_t>(-1)}) {
            const float floor_y = (facing > 0) ? 0.0f : 3.5f;
            FighterState f0{};
            f0.active = 1u;
            f0.grounded = 1u;
            f0.character_id = cid;
            f0.facing = facing;
            f0.action_state = ActionState::Idle;
            f0.pos = Vec2{Fixed32::from_int(2), Fixed32::from_ratio(static_cast<int>(floor_y * 100.0f), 100)};
            f0.state_frame = 0u;

            const RenderSkeletonPose p0 = interpolate_fighter_pose(f0, f0, rules, 1.0f, 0u);
            float min_pelv_y = 1e9f;
            float max_pelv_y = -1e9f;

            for (uint16_t frame = 0u; frame <= 72u; frame = static_cast<uint16_t>(frame + 3u)) {
                FighterState pf = f0;
                pf.state_frame = frame;
                FighterState cf = f0;
                cf.state_frame = static_cast<uint16_t>(frame + 1u);

                const RenderSkeletonPose p = interpolate_fighter_pose(pf, cf, rules, 0.5f, 0u);
                min_pelv_y = std::min(min_pelv_y, p.bones[pelvis_i].pos.y);
                max_pelv_y = std::max(max_pelv_y, p.bones[pelvis_i].pos.y);

                // Feet pinned strictly flush on floor_y (neither floating nor sunk underground)
                EXPECT_TRUE(std::fabs(p.bones[foot_l_i].pos.y - floor_y) < 0.002f);
                EXPECT_TRUE(std::fabs(p.bones[foot_r_i].pos.y - floor_y) < 0.002f);

                // Zero foot horizontal sliding across the idle breathing loop
                EXPECT_TRUE(std::fabs(p.bones[foot_l_i].pos.x - p0.bones[foot_l_i].pos.x) < 0.005f);
                EXPECT_TRUE(std::fabs(p.bones[foot_r_i].pos.x - p0.bones[foot_r_i].pos.x) < 0.005f);

                // Boots leveled flat on the floor (local +Y = world +Y, so toe never clips floor)
                EXPECT_TRUE(p.bones[foot_l_i].rot[4] >= 0.999f);
                EXPECT_TRUE(p.bones[foot_r_i].rot[4] >= 0.999f);

                // Exact thigh & shin bone lengths preserved (zero stretchy legs)
                EXPECT_TRUE(std::fabs(dist3(p.bones[hip_l_i].pos, p.bones[knee_l_i].pos) - l1_l) < 0.005f);
                EXPECT_TRUE(std::fabs(dist3(p.bones[knee_l_i].pos, p.bones[foot_l_i].pos) - l2_l) < 0.005f);
                EXPECT_TRUE(std::fabs(dist3(p.bones[hip_r_i].pos, p.bones[knee_r_i].pos) - l1_l) < 0.005f);
                EXPECT_TRUE(std::fabs(dist3(p.bones[knee_r_i].pos, p.bones[foot_r_i].pos) - l2_l) < 0.005f);

                // Knees bend forward in facing direction, never hyperextending backward
                const float mid_l_x = 0.5f * (p.bones[hip_l_i].pos.x + p.bones[foot_l_i].pos.x);
                const float mid_r_x = 0.5f * (p.bones[hip_r_i].pos.x + p.bones[foot_r_i].pos.x);
                EXPECT_TRUE((p.bones[knee_l_i].pos.x - mid_l_x) * static_cast<float>(facing) >= -0.01f);
                EXPECT_TRUE((p.bones[knee_r_i].pos.x - mid_r_x) * static_cast<float>(facing) >= -0.01f);

                // All 19 bone rotation matrices stay strictly right-handed orthonormal (det == +1)
                for (std::size_t b = 0; b < kBoneCount; ++b) {
                    EXPECT_TRUE(std::fabs(det3(p.bones[b].rot) - 1.0f) < 0.01f);
                }
            }

            // Breathing bounce still visibly animates Pelvis on every archetype (including Zephyr!)
            EXPECT_TRUE((max_pelv_y - min_pelv_y) >= 0.02f);
        }
    }

    // 2. Grounded Crouch, Shield, Landing, and DownTilt never push feet below floor_y
    for (CharacterId cid : chars) {
        for (ActionState st : {ActionState::Crouch, ActionState::Shield, ActionState::Landing}) {
            FighterState f{};
            f.active = 1u;
            f.grounded = 1u;
            f.character_id = cid;
            f.facing = 1;
            f.action_state = st;
            f.state_frame = 0u;
            const RenderSkeletonPose p = interpolate_fighter_pose(f, f, rules, 1.0f, 0u);
            EXPECT_TRUE(std::fabs(p.bones[foot_l_i].pos.y) < 0.002f);
            EXPECT_TRUE(std::fabs(p.bones[foot_r_i].pos.y) < 0.002f);
        }
        FighterState dt{};
        dt.active = 1u;
        dt.grounded = 1u;
        dt.character_id = cid;
        dt.facing = 1;
        dt.action_state = ActionState::Attack;
        dt.active_move_id = static_cast<uint16_t>(MoveId::DownTilt);
        dt.state_frame = 5u;
        const RenderSkeletonPose pdt = interpolate_fighter_pose(dt, dt, rules, 1.0f, 0u);
        EXPECT_TRUE(pdt.bones[foot_l_i].pos.y >= -0.002f);
        EXPECT_TRUE(pdt.bones[foot_r_i].pos.y >= -0.002f);
    }

    // 3. Airborne Jump does NOT pin feet to root_pos.y (feet tuck freely in midair)
    {
        FighterState air{};
        air.active = 1u;
        air.grounded = 0u;
        air.character_id = CharacterId::Striker;
        air.facing = 1;
        air.action_state = ActionState::Jump;
        air.pos = Vec2{Fixed32::zero(), Fixed32::from_int(4)};
        air.state_frame = 9u;
        const RenderSkeletonPose pa = interpolate_fighter_pose(air, air, rules, 1.0f, 0u);
        EXPECT_TRUE(pa.bones[foot_r_i].pos.y > 4.15f);
    }
}

EDGECASE_TEST(test_stereo_spatial_sfx_panning_expanded_cues_and_audio_config_roundtrip) {
    // 1. Default AudioSettings values & UserConfigPaths::audio_json
    const AudioSettings def = AudioSettings::defaults();
    EXPECT_TRUE(!def.master_muted);
    EXPECT_TRUE(def.music_enabled);
    EXPECT_TRUE(def.announcer_enabled);
    EXPECT_TRUE(std::fabs(def.music_volume - 0.36f) < 1e-4f);
    EXPECT_TRUE(def.master_volume > 0.5f && def.sfx_volume > 0.5f && def.announcer_volume > 0.5f);

    const std::filesystem::path tmp_root =
        std::filesystem::temp_directory_path() / "edgecase_audio_cfg_test";
    std::error_code ec{};
    std::filesystem::remove_all(tmp_root, ec);
    const UserConfigPaths paths = build_user_config_paths(tmp_root.string());
    EXPECT_TRUE(paths.audio_json.find("edgecase_audio.json") != std::string::npos);

    // 2. Audio config atomic save/load round-trip + NaN/range sanitization + corrupt file handling
    AudioSettings custom{};
    custom.master_muted = true;
    custom.master_volume = 0.55f;
    custom.sfx_volume = 0.92f;
    custom.music_enabled = false;
    custom.music_volume = 0.28f;
    custom.announcer_enabled = false;
    custom.announcer_volume = 0.77f;
    EXPECT_TRUE(save_audio_config_file(paths.audio_json, custom));

    AudioSettings loaded{};
    EXPECT_TRUE(load_audio_config_file(paths.audio_json, loaded));
    EXPECT_EQ(loaded.master_muted, custom.master_muted);
    EXPECT_TRUE(std::fabs(loaded.master_volume - 0.55f) < 1e-4f);
    EXPECT_TRUE(std::fabs(loaded.sfx_volume - 0.92f) < 1e-4f);
    EXPECT_EQ(loaded.music_enabled, false);
    EXPECT_TRUE(std::fabs(loaded.music_volume - 0.28f) < 1e-4f);
    EXPECT_EQ(loaded.announcer_enabled, false);
    EXPECT_TRUE(std::fabs(loaded.announcer_volume - 0.77f) < 1e-4f);

    AudioSettings hostile{};
    hostile.master_volume = std::numeric_limits<float>::quiet_NaN();
    hostile.sfx_volume = 9.0f;
    hostile.music_volume = -4.0f;
    hostile.announcer_volume = std::numeric_limits<float>::infinity();
    sanitize_audio_settings(hostile);
    EXPECT_TRUE(std::fabs(hostile.master_volume - def.master_volume) < 1e-4f);
    EXPECT_TRUE(std::fabs(hostile.sfx_volume - 1.0f) < 1e-4f);
    EXPECT_TRUE(std::fabs(hostile.music_volume - 0.0f) < 1e-4f);
    EXPECT_TRUE(std::fabs(hostile.announcer_volume - def.announcer_volume) < 1e-4f);

    const std::string corrupt_path = (tmp_root / "corrupt_audio.json").string();
    {
        std::ofstream ofs(corrupt_path, std::ios::binary | std::ios::trunc);
        ofs << "{ not valid json !!!";
    }
    AudioSettings from_corrupt = custom;
    EXPECT_TRUE(!load_audio_config_file(corrupt_path, from_corrupt));
    EXPECT_EQ(from_corrupt.master_muted, def.master_muted);
    EXPECT_EQ(from_corrupt.music_enabled, def.music_enabled);
    std::filesystem::remove_all(tmp_root, ec);

    // 3. Stereo spatial panning (left-side hit vs right-side hit)
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const GameState base = init_game_state(1u, 2u, roster, 4u, StageId::Arena, rules);

    auto measure_lr_rms = [](FeelAudio& a, std::size_t frames, float& out_rms_l, float& out_rms_r) {
        std::vector<float> lr(frames * 2u, 0.0f);
        a.mix_stereo_frames(lr.data(), frames);
        double sl = 0.0;
        double sr = 0.0;
        for (std::size_t i = 0u; i < frames; ++i) {
            const float l = lr[i * 2u];
            const float r = lr[i * 2u + 1u];
            EXPECT_TRUE(std::isfinite(l) && l >= -1.0f && l <= 1.0f);
            EXPECT_TRUE(std::isfinite(r) && r >= -1.0f && r <= 1.0f);
            sl += static_cast<double>(l) * static_cast<double>(l);
            sr += static_cast<double>(r) * static_cast<double>(r);
        }
        out_rms_l = static_cast<float>(std::sqrt(sl / static_cast<double>(frames)));
        out_rms_r = static_cast<float>(std::sqrt(sr / static_cast<double>(frames)));
    };

    {
        FeelAudio left_audio{};
        GameState prev = base;
        prev.fighters[1].pos.x = Fixed32::from_int(-12);
        GameState curr = prev;
        curr.fighters[1].action_state = ActionState::Hitlag;
        curr.fighters[1].hitlag_frames = 8u;
        curr.fighters[1].damage = Fixed32::from_int(20);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(-120, 100), Fixed32::from_ratio(60, 100)};
        left_audio.on_state_step(prev, curr);
        EXPECT_TRUE(left_audio.last_triggered_count() >= 1u);
        float rms_l = 0.0f, rms_r = 0.0f;
        measure_lr_rms(left_audio, 2048u, rms_l, rms_r);
        EXPECT_TRUE(rms_l > 0.01f);
        EXPECT_TRUE(rms_l > rms_r * 1.4f);
    }
    {
        FeelAudio right_audio{};
        GameState prev = base;
        prev.fighters[1].pos.x = Fixed32::from_int(12);
        GameState curr = prev;
        curr.fighters[1].action_state = ActionState::Hitlag;
        curr.fighters[1].hitlag_frames = 8u;
        curr.fighters[1].damage = Fixed32::from_int(20);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(120, 100), Fixed32::from_ratio(60, 100)};
        right_audio.on_state_step(prev, curr);
        EXPECT_TRUE(right_audio.last_triggered_count() >= 1u);
        float rms_l = 0.0f, rms_r = 0.0f;
        measure_lr_rms(right_audio, 2048u, rms_l, rms_r);
        EXPECT_TRUE(rms_r > 0.01f);
        EXPECT_TRUE(rms_r > rms_l * 1.4f);
    }

    // 4. Expanded cues via on_state_step + 32-voice stress saturation bounds
    auto check_stereo_diff = [&](const GameState& prev, const GameState& curr) {
        FeelAudio a{};
        a.on_state_step(prev, curr);
        EXPECT_TRUE(a.last_triggered_count() >= 1u);
        float rms_l = 0.0f, rms_r = 0.0f;
        measure_lr_rms(a, 1536u, rms_l, rms_r);
        EXPECT_TRUE(rms_l + rms_r > 0.005f);
    };

    // Frame-1 ShieldBlock
    {
        GameState prev = base;
        prev.fighters[1].action_state = ActionState::Idle;
        GameState curr = prev;
        curr.fighters[1].action_state = ActionState::Shield;
        curr.fighters[1].shieldstun_frames = 6u;
        check_stereo_diff(prev, curr);
    }
    // Midair DoubleJump
    {
        GameState prev = base;
        prev.fighters[0].grounded = 0u;
        prev.fighters[0].action_state = ActionState::Fall;
        prev.fighters[0].jumps_remaining = 1u;
        GameState curr = prev;
        curr.fighters[0].action_state = ActionState::Jump;
        curr.fighters[0].jumps_remaining = 0u;
        check_stereo_diff(prev, curr);
    }
    // Landing thud
    {
        GameState prev = base;
        prev.fighters[0].grounded = 0u;
        prev.fighters[0].action_state = ActionState::Fall;
        GameState curr = prev;
        curr.fighters[0].grounded = 1u;
        curr.fighters[0].action_state = ActionState::Landing;
        check_stereo_diff(prev, curr);
    }
    // Grab connect
    {
        GameState prev = base;
        GameState curr = prev;
        curr.fighters[0].action_state = ActionState::GrabHold;
        check_stereo_diff(prev, curr);
    }
    // Roll dodge
    {
        GameState prev = base;
        GameState curr = prev;
        curr.fighters[0].action_state = ActionState::Roll;
        check_stereo_diff(prev, curr);
    }
    // Neutral floor Tech (Hitstun -> Landing with tech_window & 0x40u)
    {
        GameState prev = base;
        prev.fighters[0].grounded = 0u;
        prev.fighters[0].action_state = ActionState::Hitstun;
        GameState curr = prev;
        curr.fighters[0].grounded = 1u;
        curr.fighters[0].action_state = ActionState::Landing;
        curr.fighters[0].tech_window = 0x40u;
        check_stereo_diff(prev, curr);
    }

    // 32 simultaneous max-intensity voices across all 12 cues stay strictly bounded in [-1, 1]
    {
        FeelAudio stress{};
        const SoundCue all_cues[] = {
            SoundCue::Hit, SoundCue::ShieldBlock, SoundCue::ShieldBreak, SoundCue::Jump,
            SoundCue::DoubleJump, SoundCue::Land, SoundCue::LedgeGrab, SoundCue::Grab,
            SoundCue::Projectile, SoundCue::KO, SoundCue::Dodge, SoundCue::Tech,
        };
        for (int i = 0; i < 36; ++i) {
            const float pan = -0.8f + (1.6f * static_cast<float>(i % 9) / 8.0f);
            stress.trigger_cue(all_cues[static_cast<std::size_t>(i) % 12u], 2.0f, pan);
        }
        float rms_l = 0.0f, rms_r = 0.0f;
        measure_lr_rms(stress, 4096u, rms_l, rms_r);
        EXPECT_TRUE(rms_l > 0.05f && rms_r > 0.05f);
    }
}

EDGECASE_TEST(test_robot_announcer_voice_synth_ducking_and_priority) {
    const AnnouncerCue all_cues[] = {
        AnnouncerCue::Fight,
        AnnouncerCue::KO,
        AnnouncerCue::FinalTwo,
        AnnouncerCue::LastStock,
        AnnouncerCue::Game,
    };

    for (AnnouncerCue cue : all_cues) {
        VoiceSynth vs{};
        vs.trigger(cue);
        EXPECT_TRUE(vs.is_active());

        double energy = 0.0;
        float max_lr_diff = 0.0f;
        float peak_duck = 0.0f;
        constexpr std::size_t kActiveFrames = 24000u;  // 0.5s
        for (std::size_t i = 0u; i < kActiveFrames; ++i) {
            float l = 0.0f;
            float r = 0.0f;
            vs.render_frame(l, r);
            EXPECT_TRUE(std::isfinite(l) && l >= -1.0f && l <= 1.0f);
            EXPECT_TRUE(std::isfinite(r) && r >= -1.0f && r <= 1.0f);
            energy += static_cast<double>(l) * static_cast<double>(l) +
                      static_cast<double>(r) * static_cast<double>(r);
            max_lr_diff = std::max(max_lr_diff, std::fabs(l - r));
            peak_duck = std::max(peak_duck, vs.music_duck());
        }
        const float rms = static_cast<float>(std::sqrt(energy / (2.0 * static_cast<double>(kActiveFrames))));
        EXPECT_TRUE(rms > 0.01f);
        EXPECT_TRUE(max_lr_diff > 0.002f);
        EXPECT_TRUE(peak_duck > 0.25f);

        // Render out remaining tail (~1.8s) so utterance finishes and ducking settles back near 0
        for (std::size_t i = 0u; i < 88000u; ++i) {
            float l = 0.0f;
            float r = 0.0f;
            vs.render_frame(l, r);
            EXPECT_TRUE(std::isfinite(l) && std::isfinite(r));
        }
        EXPECT_TRUE(!vs.is_active());
        EXPECT_TRUE(vs.music_duck() < 0.05f);
    }

    // Priority override: Game supersedes active KO; duplicate cue does not double-queue
    {
        VoiceSynth vs{};
        vs.trigger(AnnouncerCue::KO);
        vs.trigger(AnnouncerCue::KO);  // duplicate ignored
        for (int i = 0; i < 1200; ++i) {
            float l = 0.0f, r = 0.0f;
            vs.render_frame(l, r);
        }
        EXPECT_EQ(vs.active_cue(), AnnouncerCue::KO);
        vs.trigger(AnnouncerCue::Game);
        EXPECT_EQ(vs.active_cue(), AnnouncerCue::Game);
    }
}

EDGECASE_TEST(test_adaptive_music_synth_stereo_modes_beat_drop_and_music_io) {
    // 1. Default-constructed MusicTrackDef initializes all 4 melodic lanes to kMusicRest (-1)
    {
        MusicTrackDef blank{};
        for (std::size_t s = 0u; s < kMusicSteps; ++s) {
            EXPECT_EQ(blank.bass_steps[s], kMusicRest);
            EXPECT_EQ(blank.pluck_steps[s], kMusicRest);
            EXPECT_EQ(blank.arp_steps[s], kMusicRest);
            EXPECT_EQ(blank.lead_steps[s], kMusicRest);
        }
    }

    // 2. All 5 factory tracks render finite stereo audio with real stereo width
    const MusicBank bank = MusicBank::defaults();
    EXPECT_EQ(music_track_for_stage(StageId::Arena), MusicTrackId::ForgePulse);
    EXPECT_EQ(music_track_for_stage(StageId::Dreamscape), MusicTrackId::NeonDrift);
    EXPECT_EQ(music_track_for_stage(StageId::FinalGrid), MusicTrackId::HexgridOverdrive);
    EXPECT_EQ(music_track_for_stage(StageId::Spire), MusicTrackId::CitadelSurge);
    EXPECT_EQ(music_track_for_stage(StageId::StarshipCruiser), MusicTrackId::HexgridOverdrive);
    EXPECT_EQ(music_track_for_stage(StageId::NeonOverpass), MusicTrackId::NeonDrift);
    EXPECT_EQ(music_track_for_stage(StageId::CalderaForge), MusicTrackId::ForgePulse);
    EXPECT_EQ(music_track_for_stage(StageId::CascadeGorge), MusicTrackId::CitadelSurge);
    EXPECT_EQ(music_track_for_stage(StageId::Custom1), MusicTrackId::CircuitBit);

    for (std::size_t t = 0u; t < static_cast<std::size_t>(MusicTrackId::Count); ++t) {
        const auto tid = static_cast<MusicTrackId>(t);
        EXPECT_TRUE(bank.tracks[t].bpm >= 100.0f && bank.tracks[t].bpm <= 145.0f);
        MusicSynth ms{};
        ms.set_bank(bank);
        ms.set_track(tid, 0u);
        ms.set_intensity(MusicIntensity::Normal);

        double energy = 0.0;
        float max_diff = 0.0f;
        constexpr std::size_t kFrames = 48000u;  // 1.0s
        for (std::size_t i = 0u; i < kFrames; ++i) {
            float l = 0.0f, r = 0.0f;
            ms.render_frame(l, r);
            EXPECT_TRUE(std::isfinite(l) && l >= -1.0f && l <= 1.0f);
            EXPECT_TRUE(std::isfinite(r) && r >= -1.0f && r <= 1.0f);
            energy += static_cast<double>(l) * static_cast<double>(l) +
                      static_cast<double>(r) * static_cast<double>(r);
            max_diff = std::max(max_diff, std::fabs(l - r));
        }
        const float rms = static_cast<float>(std::sqrt(energy / (2.0 * static_cast<double>(kFrames))));
        EXPECT_TRUE(rms > 0.02f);
        EXPECT_TRUE(max_diff > 0.01f);
    }

    // 3. Mellow attenuates high-frequency energy compared to Normal
    auto measure_hf_proxy = [&](MusicIntensity mode) -> float {
        MusicSynth ms{};
        ms.set_bank(bank);
        ms.set_track(MusicTrackId::HexgridOverdrive, 0u);
        ms.set_intensity(mode);
        double hf_sum = 0.0;
        float prev_l = 0.0f;
        constexpr std::size_t kWarmup = 12000u;
        constexpr std::size_t kMeasure = 36000u;
        for (std::size_t i = 0u; i < kWarmup + kMeasure; ++i) {
            float l = 0.0f, r = 0.0f;
            ms.render_frame(l, r);
            if (i >= kWarmup) {
                hf_sum += std::fabs(static_cast<double>(l) - static_cast<double>(prev_l));
            }
            prev_l = l;
        }
        return static_cast<float>(hf_sum / static_cast<double>(kMeasure));
    };
    const float hf_mellow = measure_hf_proxy(MusicIntensity::Mellow);
    const float hf_normal = measure_hf_proxy(MusicIntensity::Normal);
    EXPECT_TRUE(hf_normal > hf_mellow * 1.25f);

    // 4. Climax enters 8-step riser -> beat drop with >1.04x BPM, trigger_beat_drop restarts riser, restart_bar resets
    {
        MusicSynth ms{};
        ms.set_bank(bank);
        ms.set_track(MusicTrackId::HexgridOverdrive, 0u);
        ms.set_intensity(MusicIntensity::Normal);
        const float base_bpm = bank.tracks[static_cast<std::size_t>(MusicTrackId::HexgridOverdrive)].bpm;

        for (int i = 0; i < 4800; ++i) {
            float l = 0.0f, r = 0.0f;
            ms.render_frame(l, r);
        }
        ms.set_intensity(MusicIntensity::Climax);
        EXPECT_TRUE(ms.snapshot().in_riser);

        // Advance ~1.6s past the 8-step riser into the dropped Climax groove
        for (int i = 0; i < 76800; ++i) {
            float l = 0.0f, r = 0.0f;
            ms.render_frame(l, r);
            EXPECT_TRUE(std::isfinite(l) && l >= -1.0f && l <= 1.0f);
            EXPECT_TRUE(std::isfinite(r) && r >= -1.0f && r <= 1.0f);
        }
        const MusicPlaybackSnapshot dropped = ms.snapshot();
        EXPECT_TRUE(!dropped.in_riser);
        EXPECT_TRUE(dropped.effective_bpm > base_bpm * 1.04f);

        // Imperative trigger_beat_drop restarts riser even when already in Climax
        ms.trigger_beat_drop();
        EXPECT_TRUE(ms.snapshot().in_riser);

        // Imperative restart_bar resets cleanly to Bar 0, Step 0
        ms.restart_bar();
        const MusicPlaybackSnapshot restarted = ms.snapshot();
        EXPECT_EQ(restarted.bar_index, 0u);
        EXPECT_EQ(restarted.step_index, 0u);
    }

    // 5. FeelAudio integration: live track def edits, music_enabled toggle, rapid track swaps & hostile values
    {
        FeelAudio audio{};
        audio.set_music_playing(true);
        audio.set_music_track(MusicTrackId::ForgePulse, 0u);
        audio.set_music_intensity(MusicIntensity::Normal);

        // Muting all layers in MusicTrackDef silences music output
        MusicTrackDef muted_def = bank.tracks[static_cast<std::size_t>(MusicTrackId::ForgePulse)];
        muted_def.layer_muted.fill(1u);
        audio.set_music_track_def(MusicTrackId::ForgePulse, muted_def);
        std::vector<float> buf(48000u * 2u, 0.0f);
        // Drain delay tail + crossfade, then confirm quiet
        audio.mix_stereo_frames(buf.data(), 48000u);
        std::fill(buf.begin(), buf.end(), 0.0f);
        audio.mix_stereo_frames(buf.data(), 8192u);
        float max_muted = 0.0f;
        for (float v : buf) {
            EXPECT_TRUE(std::isfinite(v));
            max_muted = std::max(max_muted, std::fabs(v));
        }
        EXPECT_TRUE(max_muted < 0.005f);

        // Restore defaults, disable music_enabled -> music silent while SFX still renders!
        audio.set_music_track_def(MusicTrackId::ForgePulse, bank.tracks[static_cast<std::size_t>(MusicTrackId::ForgePulse)]);
        AudioSettings s = AudioSettings::defaults();
        s.music_enabled = false;
        audio.set_settings(s);
        std::fill(buf.begin(), buf.end(), 0.0f);
        audio.mix_stereo_frames(buf.data(), 4096u);
        float max_off = 0.0f;
        for (std::size_t i = 0u; i < 4096u * 2u; ++i) {
            max_off = std::max(max_off, std::fabs(buf[i]));
        }
        EXPECT_TRUE(max_off < 0.001f);

        audio.trigger_cue(SoundCue::Hit, 1.5f, -0.5f);
        audio.mix_stereo_frames(buf.data(), 2048u);
        float max_sfx = 0.0f;
        for (std::size_t i = 0u; i < 2048u * 2u; ++i) {
            max_sfx = std::max(max_sfx, std::fabs(buf[i]));
        }
        EXPECT_TRUE(max_sfx > 0.02f);

        // Rapid track swaps + hostile track def sanitization stay strictly finite in [-1, 1]
        s.music_enabled = true;
        audio.set_settings(s);
        MusicTrackDef hostile = bank.tracks[0];
        hostile.bpm = std::numeric_limits<float>::quiet_NaN();
        hostile.bass_warmth_hz = 999999.0f;
        hostile.bass_grit_q = 100.0f;
        hostile.pluck_echo_mix = 5.0f;
        hostile.layer_gain.fill(std::numeric_limits<float>::infinity());
        audio.set_music_track_def(MusicTrackId::CircuitBit, hostile);
        for (int sw = 0; sw < 5; ++sw) {
            audio.set_music_track(static_cast<MusicTrackId>(sw), static_cast<uint8_t>(sw));
            audio.mix_stereo_frames(buf.data(), 1024u);
            for (std::size_t i = 0u; i < 1024u * 2u; ++i) {
                EXPECT_TRUE(std::isfinite(buf[i]) && buf[i] >= -1.0f && buf[i] <= 1.0f);
            }
        }
    }

    // 6. music_io save/load round-trip, partial JSON overlay preservation, corrupt rejection & autoload
    {
        const std::filesystem::path tmp_dir =
            std::filesystem::temp_directory_path() / "edgecase_music_io_test";
        std::error_code ec{};
        std::filesystem::remove_all(tmp_dir, ec);

        MusicTrackDef edited = bank.tracks[static_cast<std::size_t>(MusicTrackId::HexgridOverdrive)];
        edited.bpm = 132.0f;
        edited.root_midi = 52u;
        edited.scale = MusicScale::Dorian;
        edited.layer_muted[static_cast<std::size_t>(MusicLayer::Hats)] = 1u;
        edited.bass_steps[2] = 7;
        edited.pluck_echo_mix = 0.44f;

        std::string saved_path{};
        EXPECT_TRUE(save_music_track_file(tmp_dir.string(), MusicTrackId::HexgridOverdrive, edited, &saved_path));
        EXPECT_TRUE(saved_path.find("hexgrid_overdrive.json") != std::string::npos);

        MusicBank loaded_bank = MusicBank::defaults();
        autoload_music_bank(tmp_dir.string(), loaded_bank);
        const MusicTrackDef& got = loaded_bank.tracks[static_cast<std::size_t>(MusicTrackId::HexgridOverdrive)];
        EXPECT_TRUE(std::fabs(got.bpm - 132.0f) < 1e-3f);
        EXPECT_EQ(got.root_midi, 52u);
        EXPECT_EQ(got.scale, MusicScale::Dorian);
        EXPECT_EQ(got.layer_muted[static_cast<std::size_t>(MusicLayer::Hats)], 1u);
        EXPECT_EQ(got.bass_steps[2], 7);
        EXPECT_TRUE(std::fabs(got.pluck_echo_mix - 0.44f) < 1e-3f);

        // Partial JSON overlays only present fields onto caller's pre-populated factory preset
        const std::string partial_path = (tmp_dir / "partial.json").string();
        {
            std::ofstream ofs(partial_path, std::ios::binary | std::ios::trunc);
            ofs << "{\"version\": 1, \"bpm\": 116.5}\n";
        }
        MusicTrackDef overlaid = bank.tracks[static_cast<std::size_t>(MusicTrackId::NeonDrift)];
        const uint8_t orig_root = overlaid.root_midi;
        const int8_t orig_bass0 = overlaid.bass_steps[0];
        EXPECT_TRUE(load_music_track_file(partial_path, overlaid));
        EXPECT_TRUE(std::fabs(overlaid.bpm - 116.5f) < 1e-3f);
        EXPECT_EQ(overlaid.root_midi, orig_root);
        EXPECT_EQ(overlaid.bass_steps[0], orig_bass0);

        // Corrupt JSON returns false and leaves caller's out_def untouched
        const std::string corrupt_path = (tmp_dir / "corrupt.json").string();
        {
            std::ofstream ofs(corrupt_path, std::ios::binary | std::ios::trunc);
            ofs << "[1, 2, 3]";
        }
        MusicTrackDef preserved = overlaid;
        EXPECT_TRUE(!load_music_track_file(corrupt_path, preserved));
        EXPECT_TRUE(std::fabs(preserved.bpm - 116.5f) < 1e-3f);

        std::filesystem::remove_all(tmp_dir, ec);
    }
}

EDGECASE_TEST(test_match_audio_director_announcer_latches_intensity_and_studio_override) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. TrainingLab stays Mellow with zero announcer triggers
    {
        FeelAudio audio{};
        MatchAudioDirector dir{};
        GameState st = init_game_state(1u, 2u, roster, 0u, StageId::Arena, rules);
        AudioDirectorContext ctx{};
        ctx.mode = SessionMode::TrainingLab;
        ctx.starting_stocks = 0u;

        dir.update(st, ctx, audio);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Mellow);
        EXPECT_TRUE(!dir.fired_announcer_this_update());

        st.frame = 1u;
        dir.update(st, ctx, audio);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Mellow);
        EXPECT_TRUE(!dir.fired_announcer_this_update());

        st.frame = 2u;
        st.fighters[1].action_state = ActionState::Respawn;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(!dir.fired_announcer_this_update());
    }

    // 2. LocalVersus 2P 4-stock lifecycle: Fight -> mid KO -> Tension -> LastStock+Climax -> Game+Victory
    {
        FeelAudio audio{};
        MatchAudioDirector dir{};
        GameState st = init_game_state(1u, 2u, roster, 4u, StageId::FinalGrid, rules);
        AudioDirectorContext ctx{};
        ctx.mode = SessionMode::LocalVersus;
        ctx.starting_stocks = 4u;

        dir.update(st, ctx, audio);
        EXPECT_EQ(dir.last_track(), MusicTrackId::HexgridOverdrive);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Normal);
        EXPECT_TRUE(!dir.fired_announcer_this_update());

        // Frame 1 -> FIGHT! once
        st.frame = 1u;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(dir.fired_announcer_this_update());
        EXPECT_EQ(dir.last_announcer_fired(), AnnouncerCue::Fight);

        st.frame = 2u;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(!dir.fired_announcer_this_update());

        // Mid-match KO (4 -> 3 stocks) -> KO!
        st.frame = 60u;
        st.fighters[1].stocks = 3u;
        st.fighters[1].action_state = ActionState::Respawn;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(dir.fired_announcer_this_update());
        EXPECT_EQ(dir.last_announcer_fired(), AnnouncerCue::KO);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Normal);

        // P2 drops to 1 stock while P1 has 4 stocks -> Tension (not Climax!)
        st.frame = 120u;
        st.fighters[1].action_state = ActionState::Idle;
        st.fighters[1].stocks = 1u;
        dir.update(st, ctx, audio);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Tension);

        // P1 also drops to 1 stock -> LastStock + Climax!
        st.frame = 180u;
        st.fighters[0].stocks = 1u;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(dir.fired_announcer_this_update());
        EXPECT_EQ(dir.last_announcer_fired(), AnnouncerCue::LastStock);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Climax);

        // Speculative/pre-confirm final KO (alive_count <= 1 while match_over == false)
        // MUST suppress KO AND NOT fire Game early!
        st.frame = 240u;
        st.fighters[1].stocks = 0u;
        st.fighters[1].active = 0u;
        st.fighters[1].action_state = ActionState::Inactive;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(!dir.fired_announcer_this_update());

        // Confirmed match_over -> GAME! (and Victory intensity)
        st.frame = 241u;
        ctx.match_over = true;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(dir.fired_announcer_this_update());
        EXPECT_EQ(dir.last_announcer_fired(), AnnouncerCue::Game);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Victory);

        // F5 Reset (frame back to 0) re-arms latches cleanly
        ctx.match_over = false;
        st = init_game_state(2u, 2u, roster, 4u, StageId::FinalGrid, rules);
        dir.update(st, ctx, audio);
        st.frame = 1u;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(dir.fired_announcer_this_update());
        EXPECT_EQ(dir.last_announcer_fired(), AnnouncerCue::Fight);
    }

    // 3. 3P 3-stock dropping 3 -> 2 survivors fires FinalTwo (and Climax when max_stocks <= 2)
    {
        FeelAudio audio{};
        MatchAudioDirector dir{};
        GameState st = init_game_state(1u, 3u, roster, 3u, StageId::Arena, rules);
        AudioDirectorContext ctx{};
        ctx.mode = SessionMode::LocalVersus;
        ctx.starting_stocks = 3u;
        dir.update(st, ctx, audio);
        st.frame = 1u;
        dir.update(st, ctx, audio);
        EXPECT_EQ(dir.last_announcer_fired(), AnnouncerCue::Fight);

        st.frame = 100u;
        st.fighters[0].stocks = 2u;
        st.fighters[1].stocks = 2u;
        st.fighters[2].stocks = 0u;
        st.fighters[2].active = 0u;
        st.fighters[2].action_state = ActionState::Inactive;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(dir.fired_announcer_this_update());
        EXPECT_EQ(dir.last_announcer_fired(), AnnouncerCue::FinalTwo);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Climax);
    }

    // 4. 2P 1-stock opens in Normal (no LastStock on frame 1) and enters Climax at >= 70%
    {
        FeelAudio audio{};
        MatchAudioDirector dir{};
        GameState st = init_game_state(1u, 2u, roster, 1u, StageId::Spire, rules);
        AudioDirectorContext ctx{};
        ctx.mode = SessionMode::LocalVersus;
        ctx.starting_stocks = 1u;
        dir.update(st, ctx, audio);
        st.frame = 1u;
        dir.update(st, ctx, audio);
        EXPECT_EQ(dir.last_announcer_fired(), AnnouncerCue::Fight);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Normal);

        st.frame = 40u;
        st.fighters[0].damage = Fixed32::from_int(75);
        dir.update(st, ctx, audio);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Climax);
    }

    // 5. Studio audition override respected in TrainingLab, suppressed by modal_open & OnlineMatch
    {
        FeelAudio audio{};
        MatchAudioDirector dir{};
        GameState st = init_game_state(1u, 2u, roster, 0u, StageId::Arena, rules);
        AudioDirectorContext ctx{};
        ctx.mode = SessionMode::TrainingLab;
        ctx.studio_music_override = true;
        ctx.studio_track = MusicTrackId::NeonDrift;
        ctx.studio_override_intensity = true;
        ctx.studio_intensity = MusicIntensity::Climax;

        dir.update(st, ctx, audio);
        EXPECT_EQ(dir.last_track(), MusicTrackId::NeonDrift);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Climax);

        ctx.modal_open = true;
        dir.update(st, ctx, audio);
        EXPECT_EQ(dir.last_track(), MusicTrackId::ForgePulse);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Mellow);

        ctx.modal_open = false;
        ctx.mode = SessionMode::OnlineMatch;
        ctx.starting_stocks = 4u;
        dir.update(st, ctx, audio);
        EXPECT_EQ(dir.last_track(), MusicTrackId::ForgePulse);
        EXPECT_EQ(dir.last_intensity(), MusicIntensity::Normal);
    }

    // 6. SessionController::latest_confirmed_state() matches state() in local mode
    {
        SessionController sc{};
        sc.reset_match(SessionMode::LocalVersus, 2u, 4u);
        EXPECT_EQ(sc.latest_confirmed_state().frame, sc.state().frame);
        EXPECT_EQ(sc.latest_confirmed_state().stage.stage_id, sc.state().stage.stage_id);
    }
}

EDGECASE_TEST(test_music_editor_scale_degree_helpers_and_mode_layer_gating) {
    // 1. Strict diatonic pitch mapping: D Natural Minor (50) & D Dorian (50)
    const int expected_d_minor[8] = {50, 52, 53, 55, 57, 58, 60, 62};
    for (int d = 0; d < 8; ++d) {
        EXPECT_EQ(music_scale_degree_to_midi(50u, MusicScale::NaturalMinor, d), expected_d_minor[d]);
    }
    EXPECT_EQ(music_scale_degree_to_midi(50u, MusicScale::Dorian, 5), 59);  // raised 6th (B3)

    // 2. Clean note labels & diatonic chord numerals
    EXPECT_EQ(std::string(music_note_label(50)), std::string("D3"));
    EXPECT_EQ(std::string(music_note_label(60)), std::string("C4"));
    EXPECT_EQ(std::string(music_note_label(54)), std::string("F#3"));
    EXPECT_EQ(std::string(music_chord_roman_label(MusicScale::NaturalMinor, 0u)), std::string("i"));
    EXPECT_EQ(std::string(music_chord_roman_label(MusicScale::NaturalMinor, 2u)), std::string("III"));
    EXPECT_EQ(std::string(music_chord_roman_label(MusicScale::NaturalMinor, 3u)), std::string("iv"));
    EXPECT_EQ(std::string(music_chord_roman_label(MusicScale::NaturalMinor, 4u)), std::string("v"));
    EXPECT_EQ(std::string(music_chord_roman_label(MusicScale::NaturalMinor, 5u)), std::string("VI"));
    EXPECT_EQ(std::string(music_chord_roman_label(MusicScale::NaturalMinor, 6u)), std::string("VII"));
    EXPECT_EQ(std::string(music_chord_roman_label(MusicScale::Dorian, 3u)), std::string("IV"));

    // 3. Drum cycling (0 -> 1 -> 2 -> 0) & melodic degree clamping [-1, 14]
    EXPECT_EQ(cycle_drum_step(0u), 1u);
    EXPECT_EQ(cycle_drum_step(1u), 2u);
    EXPECT_EQ(cycle_drum_step(2u), 0u);
    EXPECT_EQ(step_melodic_degree(kMusicRest, -1), kMusicRest);
    EXPECT_EQ(step_melodic_degree(kMusicRest, 1), 0);
    EXPECT_EQ(step_melodic_degree(14, 1), 14);
    EXPECT_EQ(step_melodic_degree(0, -1), kMusicRest);

    // 4. Adaptive mode layer gating matches spec
    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Kick, MusicIntensity::Mellow));
    EXPECT_TRUE(!is_layer_active_in_intensity(MusicLayer::Snare, MusicIntensity::Mellow));
    EXPECT_TRUE(!is_layer_active_in_intensity(MusicLayer::Hats, MusicIntensity::Mellow));
    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Bass, MusicIntensity::Mellow));
    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Plucks, MusicIntensity::Mellow));
    EXPECT_TRUE(!is_layer_active_in_intensity(MusicLayer::Arp, MusicIntensity::Mellow));
    EXPECT_TRUE(!is_layer_active_in_intensity(MusicLayer::Lead, MusicIntensity::Mellow));

    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Kick, MusicIntensity::Normal));
    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Snare, MusicIntensity::Normal));
    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Bass, MusicIntensity::Normal));
    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Plucks, MusicIntensity::Normal));
    EXPECT_TRUE(!is_layer_active_in_intensity(MusicLayer::Arp, MusicIntensity::Normal));
    EXPECT_TRUE(!is_layer_active_in_intensity(MusicLayer::Lead, MusicIntensity::Normal));

    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Hats, MusicIntensity::Tension));
    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Arp, MusicIntensity::Tension));
    EXPECT_TRUE(!is_layer_active_in_intensity(MusicLayer::Lead, MusicIntensity::Tension));

    for (std::size_t l = 0u; l < kMusicLayerCount; ++l) {
        EXPECT_TRUE(is_layer_active_in_intensity(static_cast<MusicLayer>(l), MusicIntensity::Climax));
    }

    EXPECT_TRUE(!is_layer_active_in_intensity(MusicLayer::Kick, MusicIntensity::Victory));
    EXPECT_TRUE(!is_layer_active_in_intensity(MusicLayer::Snare, MusicIntensity::Victory));
    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Bass, MusicIntensity::Victory));
    EXPECT_TRUE(is_layer_active_in_intensity(MusicLayer::Plucks, MusicIntensity::Victory));
    EXPECT_TRUE(!is_layer_active_in_intensity(MusicLayer::Lead, MusicIntensity::Victory));
}

EDGECASE_TEST(test_pass_4_3_review_fixes_muted_voice_drop_alignment_crossfade_and_io) {
    // 1. Important #2: Muting clears active announcer so unmuting later never resumes stale callouts
    {
        FeelAudio audio{};
        audio.trigger_announcer(AnnouncerCue::Fight);
        std::vector<float> buf(4096u * 2u, 0.0f);
        audio.mix_stereo_frames(buf.data(), 1024u);
        audio.set_muted(true);
        audio.mix_stereo_frames(buf.data(), 2048u);
        audio.set_muted(false);
        std::fill(buf.begin(), buf.end(), 0.0f);
        audio.mix_stereo_frames(buf.data(), 4096u);
        float peak = 0.0f;
        for (float v : buf) {
            EXPECT_TRUE(std::isfinite(v));
            peak = std::max(peak, std::fabs(v));
        }
        EXPECT_TRUE(peak < 0.002f);
    }

    // 2. Important #3: Beat-drop sub-impact fires on the actual downbeat AFTER the 8-step riser, not 1/16th early
    {
        MusicSynth ms{};
        ms.set_bank(MusicBank::defaults());
        ms.set_track(MusicTrackId::HexgridOverdrive, 0u);
        ms.set_intensity(MusicIntensity::Normal);
        for (int i = 0; i < 4000; ++i) {
            float l = 0.0f, r = 0.0f;
            ms.render_frame(l, r);
        }
        ms.set_intensity(MusicIntensity::Climax);
        EXPECT_TRUE(ms.snapshot().in_riser);

        bool saw_riser_clean = false;
        bool saw_post_riser_impact = false;
        for (int i = 0; i < 70000; ++i) {
            float l = 0.0f, r = 0.0f;
            ms.render_frame(l, r);
            const MusicPlaybackSnapshot snap = ms.snapshot();
            if (snap.in_riser) {
                // Must NEVER fire drop sub-impact while still inside the riser!
                EXPECT_TRUE(!snap.drop_impact_active);
                saw_riser_clean = true;
            } else if (saw_riser_clean) {
                // Very first frame after riser completes must have drop sub-impact active!
                EXPECT_TRUE(snap.drop_impact_active);
                saw_post_riser_impact = true;
                break;
            }
        }
        EXPECT_TRUE(saw_riser_clean);
        EXPECT_TRUE(saw_post_riser_impact);
    }

    // 3. Re-graded Important (Minor #1): Test Beat Drop survives active 80ms track crossfade
    {
        MusicSynth ms{};
        ms.set_bank(MusicBank::defaults());
        ms.set_track(MusicTrackId::ForgePulse, 0u);
        ms.set_intensity(MusicIntensity::Normal);
        for (int i = 0; i < 4000; ++i) {
            float l = 0.0f, r = 0.0f;
            ms.render_frame(l, r);
        }
        ms.set_track(MusicTrackId::HexgridOverdrive, 0u);
        ms.trigger_beat_drop();
        // Advance 125ms (past the 80ms fade-out track switch, still inside 8-step riser!)
        for (int i = 0; i < 6000; ++i) {
            float l = 0.0f, r = 0.0f;
            ms.render_frame(l, r);
        }
        const MusicPlaybackSnapshot snap = ms.snapshot();
        EXPECT_EQ(snap.track, MusicTrackId::HexgridOverdrive);
        EXPECT_EQ(snap.intensity, MusicIntensity::Climax);
        EXPECT_TRUE(snap.in_riser);
    }

    // 4. Important #4: music_io invalid enum rejection, >INT_MAX clamping without wraparound, and invalid UTF-8 tail safety
    {
        const std::filesystem::path tmp_dir =
            std::filesystem::temp_directory_path() / "edgecase_music_io_review_test";
        std::error_code ec{};
        std::filesystem::remove_all(tmp_dir, ec);

        MusicTrackDef def = MusicBank::defaults().tracks[0];
        EXPECT_TRUE(!save_music_track_file(tmp_dir.string(), static_cast<MusicTrackId>(99), def));
        EXPECT_TRUE(!std::filesystem::exists(tmp_dir / "circuit_bit.json"));

        // Invalid UTF-8 trailing lead byte in name must sanitize cleanly and never throw from json::dump
        def.name[0] = 'O';
        def.name[1] = 'K';
        def.name[2] = static_cast<char>(0xC3u);
        def.name[3] = '\0';
        std::string saved_path{};
        EXPECT_TRUE(save_music_track_file(tmp_dir.string(), MusicTrackId::ForgePulse, def, &saved_path));

        // >INT_MAX JSON integers clamp to upper bound (59 / 2) rather than wrapping via 32-bit int truncation
        const std::string huge_path = (tmp_dir / "huge_ints.json").string();
        {
            std::ofstream ofs(huge_path, std::ios::binary | std::ios::trunc);
            ofs << "{\"version\": 1, \"root_midi\": 4294967296, \"kick_steps\": [9999999999]}\n";
        }
        MusicTrackDef loaded = MusicBank::defaults().tracks[0];
        EXPECT_TRUE(load_music_track_file(huge_path, loaded));
        EXPECT_EQ(loaded.root_midi, 59u);
        EXPECT_EQ(loaded.kick_steps[0], 2u);

        std::filesystem::remove_all(tmp_dir, ec);
    }
}

EDGECASE_TEST(test_robot_announcer_smooth_non_clipping_formant_headroom) {
    // Regression check: TPT SVF bandpass output must be unity-gain normalized (k * v1)
    // with smooth glottal tilt & de-harshed consonants so callouts have natural dynamic
    // crest factor (not square-wave brickwalled into tanh) and smooth spectral roll-off.
    const AnnouncerCue all_cues[] = {
        AnnouncerCue::Fight,
        AnnouncerCue::KO,
        AnnouncerCue::FinalTwo,
        AnnouncerCue::LastStock,
        AnnouncerCue::Game,
    };
    EXPECT_EQ(std::string(announcer_cue_label(AnnouncerCue::LastStock)), std::string("LAST LIFE!"));
    for (AnnouncerCue cue : all_cues) {
        VoiceSynth vs{};
        vs.trigger(cue);
        double energy = 0.0;
        double late_energy = 0.0;
        double diff_sum = 0.0;
        float peak = 0.0f;
        float prev_l = 0.0f;
        constexpr std::size_t kFrames = 31200u;  // 0.65s
        for (std::size_t i = 0u; i < kFrames; ++i) {
            float l = 0.0f, r = 0.0f;
            vs.render_frame(l, r);
            EXPECT_TRUE(std::isfinite(l) && std::isfinite(r));
            const float m = std::max(std::fabs(l), std::fabs(r));
            peak = std::max(peak, m);
            const double e = static_cast<double>(l) * static_cast<double>(l) +
                             static_cast<double>(r) * static_cast<double>(r);
            energy += e;
            if (i >= 18240u && i < 29760u) {  // 0.38s .. 0.62s sustained announcer exclamation window
                late_energy += e;
            }
            diff_sum += std::fabs(static_cast<double>(l) - static_cast<double>(prev_l));
            prev_l = l;
        }
        const float rms = static_cast<float>(std::sqrt(energy / (2.0 * static_cast<double>(kFrames))));
        const float late_rms = static_cast<float>(std::sqrt(late_energy / (2.0 * 11520.0)));
        const float crest = (rms > 1e-5f) ? (peak / rms) : 0.0f;
        const float hf_ratio = (rms > 1e-5f) ? static_cast<float>((diff_sum / static_cast<double>(kFrames)) / static_cast<double>(rms)) : 0.0f;
        EXPECT_TRUE(rms > 0.03f);
        EXPECT_TRUE(late_rms > 0.03f);
        EXPECT_TRUE(peak <= 0.78f);
        EXPECT_TRUE(crest >= 2.6f);
        EXPECT_TRUE(hf_ratio < 0.28f);
        EXPECT_TRUE(vs.is_active());
    }
}

EDGECASE_TEST(test_frontend_state_transitions_and_online_escape_policy) {
    FrontEndState fe{};
    bool online_modal = false;
    EXPECT_EQ(fe.screen, FrontEndScreen::Title);
    EXPECT_TRUE(!fe.show_perf_telemetry);
    EXPECT_TRUE(is_frontend_blocking_gameplay(fe, online_modal));

    // Opening Settings from Title (including redundant double-open) preserves Title return screen
    open_settings(fe);
    EXPECT_EQ(fe.screen, FrontEndScreen::Settings);
    EXPECT_EQ(fe.settings_return_screen, FrontEndScreen::Title);
    open_settings(fe);
    EXPECT_EQ(fe.settings_return_screen, FrontEndScreen::Title);
    close_settings(fe);
    EXPECT_EQ(fe.screen, FrontEndScreen::Title);

    // Opening Settings from paused InMatch preserves both InMatch and pause_menu_open
    fe.screen = FrontEndScreen::InMatch;
    fe.pause_menu_open = false;
    EXPECT_TRUE(!is_frontend_blocking_gameplay(fe, false));
    EXPECT_TRUE(is_frontend_blocking_gameplay(fe, true));
    fe.pause_menu_open = true;
    fe.local_sim_paused = false;
    EXPECT_TRUE(!is_frontend_blocking_gameplay(fe, false));
    fe.local_sim_paused = true;
    EXPECT_TRUE(is_frontend_blocking_gameplay(fe, false));
    open_settings(fe);
    EXPECT_EQ(fe.screen, FrontEndScreen::Settings);
    EXPECT_EQ(fe.settings_return_screen, FrontEndScreen::InMatch);
    EXPECT_TRUE(fe.pause_menu_open);
    EXPECT_TRUE(fe.local_sim_paused);
    close_settings(fe);
    EXPECT_EQ(fe.screen, FrontEndScreen::InMatch);
    EXPECT_TRUE(fe.pause_menu_open);
    EXPECT_TRUE(fe.local_sim_paused);

    // Online screen transitions sync online_modal_open and clear pause
    enter_online_screen(fe, online_modal);
    EXPECT_EQ(fe.screen, FrontEndScreen::Online);
    EXPECT_TRUE(online_modal);
    EXPECT_TRUE(!fe.pause_menu_open);
    EXPECT_TRUE(!fe.local_sim_paused);
    leave_online_screen(fe, online_modal);
    EXPECT_EQ(fe.screen, FrontEndScreen::Title);
    EXPECT_TRUE(!online_modal);

    // Online Escape policy across all 4 client states
    EXPECT_EQ(evaluate_online_escape(edgecase::net::OnlineClientState::Disconnected),
              OnlineEscapeAction::CloseToTitleWipePassword);
    EXPECT_EQ(evaluate_online_escape(edgecase::net::OnlineClientState::Connecting),
              OnlineEscapeAction::DisconnectAndCloseToTitle);
    EXPECT_EQ(evaluate_online_escape(edgecase::net::OnlineClientState::InBrowser),
              OnlineEscapeAction::CloseToTitleKeepConnection);
    EXPECT_EQ(evaluate_online_escape(edgecase::net::OnlineClientState::InLobby),
              OnlineEscapeAction::None);
}

EDGECASE_TEST(test_chamfer_polygon_clamping_and_edge_cases) {
    auto signed_area_2x = [](const ChamferPoly& poly) -> float {
        float acc = 0.0f;
        for (int i = 0; i < poly.count; ++i) {
            const ChamferVec2 a = poly.pts[static_cast<std::size_t>(i)];
            const ChamferVec2 b = poly.pts[static_cast<std::size_t>((i + 1) % poly.count)];
            acc += (a.x * b.y - b.x * a.y);
        }
        return acc;
    };

    // Diagonal asymmetric chamfer (TL + BR cut = 6 vertices)
    const ChamferPoly diag = compute_chamfer_polygon(10.0f, 20.0f, 210.0f, 80.0f, 12.0f, 0.0f, 12.0f, 0.0f);
    EXPECT_EQ(diag.count, 6);
    EXPECT_TRUE(signed_area_2x(diag) > 0.0f);
    for (int i = 0; i < diag.count; ++i) {
        const auto p = diag.pts[static_cast<std::size_t>(i)];
        EXPECT_TRUE(std::isfinite(p.x) && std::isfinite(p.y));
        EXPECT_TRUE(p.x >= 9.99f && p.x <= 210.01f);
        EXPECT_TRUE(p.y >= 19.99f && p.y <= 80.01f);
    }

    // Zero cuts -> 4 vertices
    const ChamferPoly rect = compute_chamfer_polygon(0.0f, 0.0f, 100.0f, 40.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    EXPECT_EQ(rect.count, 4);
    EXPECT_TRUE(signed_area_2x(rect) > 0.0f);

    // Oversized cuts clamp safely to <= 0.45 * min(w, h)
    const ChamferPoly clamped = compute_chamfer_polygon(0.0f, 0.0f, 20.0f, 10.0f, 999.0f, 999.0f, 999.0f, 999.0f);
    EXPECT_EQ(clamped.count, 8);
    EXPECT_TRUE(signed_area_2x(clamped) > 0.0f);
    EXPECT_TRUE(clamped.pts[0].x <= 4.51f && clamped.pts[0].x >= 4.49f);

    // Degenerate / inverted / NaN / negative inputs remain finite and safe
    const float nan_v = std::numeric_limits<float>::quiet_NaN();
    const ChamferPoly bad = compute_chamfer_polygon(50.0f, 50.0f, 10.0f, 10.0f, -5.0f, nan_v, 100.0f, -2.0f);
    EXPECT_EQ(bad.count, 4);
    for (int i = 0; i < bad.count; ++i) {
        EXPECT_TRUE(std::isfinite(bad.pts[static_cast<std::size_t>(i)].x));
        EXPECT_TRUE(std::isfinite(bad.pts[static_cast<std::size_t>(i)].y));
    }
}

EDGECASE_TEST(test_hud_impact_tracker_pop_shake_ko_and_rewind_safety) {
    HudImpactTracker tracker{};
    GameState st{};
    st.frame = 10u;
    st.fighters[0].active = 1u;
    st.fighters[0].action_state = ActionState::Idle;
    st.fighters[0].stocks = 4u;
    st.fighters[0].damage = Fixed32::from_int(25);
    st.fighters[1].active = 1u;
    st.fighters[1].action_state = ActionState::Idle;
    st.fighters[1].stocks = 4u;
    st.fighters[1].damage = Fixed32::from_int(0);

    // Initial observation must never trigger false flash/shake
    tracker.observe(st, 2u);
    {
        const HudFighterVisual v0 = tracker.visual(0u);
        EXPECT_TRUE(v0.hit_flash == 0.0f && v0.ko_flash == 0.0f && v0.pop_amount == 0.0f);
        EXPECT_TRUE(v0.shake_x == 0.0f && v0.shake_y == 0.0f);
    }

    // Damage jump 25% -> 42% triggers flash, pop, and shake
    st.frame = 11u;
    st.fighters[0].damage = Fixed32::from_int(42);
    tracker.observe(st, 2u);
    tracker.tick(0.016f);
    {
        const HudFighterVisual v0 = tracker.visual(0u);
        EXPECT_TRUE(v0.hit_flash > 0.5f);
        EXPECT_TRUE(v0.pop_amount > 0.5f);
        EXPECT_TRUE(std::fabs(v0.shake_x) > 0.5f || std::fabs(v0.shake_y) > 0.5f);
    }

    // Stock loss triggers full KO flash & strong shake
    st.frame = 12u;
    st.fighters[0].stocks = 3u;
    tracker.observe(st, 2u);
    EXPECT_TRUE(tracker.visual(0u).ko_flash >= 0.99f);

    // Decay over 1.2s settles back to near zero; bad dt values preserve finiteness
    for (int i = 0; i < 12; ++i) {
        tracker.tick(0.10f);
    }
    tracker.tick(-1.0f);
    tracker.tick(std::numeric_limits<float>::quiet_NaN());
    {
        const HudFighterVisual v0 = tracker.visual(0u);
        EXPECT_TRUE(std::isfinite(v0.hit_flash) && v0.hit_flash < 0.01f);
        EXPECT_TRUE(std::isfinite(v0.ko_flash) && v0.ko_flash < 0.01f);
        EXPECT_TRUE(std::isfinite(v0.pop_amount) && v0.pop_amount < 0.01f);
        EXPECT_TRUE(std::isfinite(v0.shake_x) && std::fabs(v0.shake_x) < 0.05f);
        EXPECT_TRUE(std::isfinite(v0.shake_y) && std::fabs(v0.shake_y) < 0.05f);
    }

    // Frame rewind (rollback / scrub) or match reset (frame == 0) must not emit false flash
    st.frame = 5u;
    st.fighters[0].damage = Fixed32::from_int(95);
    st.fighters[0].stocks = 1u;
    tracker.observe(st, 2u);
    EXPECT_TRUE(tracker.visual(0u).hit_flash < 0.01f);
    EXPECT_TRUE(tracker.visual(0u).ko_flash < 0.01f);

    st.frame = 0u;
    st.fighters[0].damage = Fixed32::from_int(120);
    tracker.observe(st, 2u);
    EXPECT_TRUE(tracker.visual(0u).hit_flash < 0.01f);
}

EDGECASE_TEST(test_callout_splash_timeline_labels_and_motion) {
    CalloutSplashState splash{};
    EXPECT_TRUE(!splash.is_active());
    EXPECT_TRUE(!splash.sample().active);

    const std::array<std::pair<AnnouncerCue, const char*>, 5> kCases = {{
        {AnnouncerCue::Fight, "FIGHT!"},
        {AnnouncerCue::KO, "K.O.!"},
        {AnnouncerCue::FinalTwo, "FINAL TWO!"},
        {AnnouncerCue::LastStock, "LAST LIFE!"},
        {AnnouncerCue::Game, "GAME!"},
    }};
    for (const auto& [cue, expected_lbl] : kCases) {
        splash.trigger(cue);
        EXPECT_TRUE(splash.is_active());
        const CalloutSplashSample s0 = splash.sample();
        EXPECT_TRUE(s0.active);
        EXPECT_EQ(std::string(s0.text), std::string(expected_lbl));
    }

    // Fight slam-in -> hold -> fade-out -> inactive
    splash.trigger(AnnouncerCue::Fight);
    const CalloutSplashSample start = splash.sample();
    EXPECT_TRUE(start.text_scale > 1.25f);

    for (int i = 0; i < 5; ++i) {
        splash.tick(0.09f);  // 0.45s elapsed (mid-hold)
    }
    const CalloutSplashSample hold = splash.sample();
    EXPECT_TRUE(hold.active);
    EXPECT_TRUE(hold.alpha >= 0.99f);
    EXPECT_TRUE(hold.text_scale >= 0.98f && hold.text_scale <= 1.08f);
    EXPECT_TRUE(hold.ribbon_expand >= 0.99f);

    // Bad dt must be ignored safely
    splash.tick(-0.5f);
    splash.tick(std::numeric_limits<float>::quiet_NaN());
    EXPECT_TRUE(std::isfinite(splash.sample().alpha));

    // Advance into tail fade (~0.98s of 1.05s)
    for (int i = 0; i < 6; ++i) {
        splash.tick(0.09f);  // 0.99s elapsed
    }
    EXPECT_TRUE(splash.is_active());
    EXPECT_TRUE(splash.sample().alpha < 0.5f);

    // Past duration -> inactive
    splash.tick(0.10f);
    splash.tick(0.10f);
    EXPECT_TRUE(!splash.is_active());
    EXPECT_TRUE(!splash.sample().active);

    // Clear immediately cancels active splash
    splash.trigger(AnnouncerCue::Game);
    EXPECT_TRUE(splash.is_active());
    splash.clear();
    EXPECT_TRUE(!splash.is_active());
}

EDGECASE_TEST(test_projectile_color_slot_resolution_and_sanitization) {
    const std::array<uint8_t, kMaxPlayers> custom_slots{3u, 5u, 1u, 0u, 2u, 4u};
    EXPECT_EQ(resolve_projectile_color_slot(0, custom_slots), 3u);
    EXPECT_EQ(resolve_projectile_color_slot(1, custom_slots), 5u);
    EXPECT_EQ(resolve_projectile_color_slot(5, custom_slots), 4u);

    // Negative / out-of-range owner falls back safely to slot 0
    EXPECT_EQ(resolve_projectile_color_slot(-1, custom_slots), 3u);
    EXPECT_EQ(resolve_projectile_color_slot(99, custom_slots), 3u);

    // Corrupted slot values modulo cleanly into [0, kMaxPlayers - 1]
    std::array<uint8_t, kMaxPlayers> dirty{255u, 12u, 7u, 6u, 100u, 200u};
    EXPECT_EQ(resolve_projectile_color_slot(0, dirty), static_cast<std::size_t>(255u % kMaxPlayers));
    sanitize_local_color_slots(dirty);
    for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
        EXPECT_TRUE(dirty[i] < kMaxPlayers);
    }
}

EDGECASE_TEST(test_review_fix_callout_splash_transition_and_online_rollback_preservation) {
    // 1. Just-triggered splash (e.g. FIGHT! on match frame 1 after frame rewind from Title/Rematch) must NOT be cleared
    EXPECT_TRUE(!should_clear_callout_splash_on_transition(
        SessionMode::LocalVersus, false, false, false, true, true, true, true));
    EXPECT_TRUE(!should_clear_callout_splash_on_transition(
        SessionMode::OnlineMatch, false, false, false, true, true, true, true));

    // 2. Online rollback frame rewind without stage/mode/preview change must NOT wipe active KO / Final Two splash
    EXPECT_TRUE(!should_clear_callout_splash_on_transition(
        SessionMode::OnlineMatch, false, false, false, false, false, true, false));

    // 3. Real stage/mode/preview change or local rewind/step-back clears stale splash when not just triggered
    EXPECT_TRUE(should_clear_callout_splash_on_transition(
        SessionMode::OnlineMatch, false, false, false, true, false, false, false));
    EXPECT_TRUE(should_clear_callout_splash_on_transition(
        SessionMode::LocalVersus, false, false, false, false, false, true, false));
    EXPECT_TRUE(should_clear_callout_splash_on_transition(
        SessionMode::TrainingLab, false, false, true, false, false, false, false));
    EXPECT_TRUE(should_clear_callout_splash_on_transition(
        SessionMode::TrainingLab, true, false, false, false, false, false, false));
}

EDGECASE_TEST(test_review_fix_local_input_defaults_preserve_manual_slots) {
    InputDriver drv{};
    drv.configure_defaults_for_local(2u, false);
    // Manually set P1 to Gamepad 2 and P2 to KeyboardP1
    drv.slots()[0] = PlayerInputSlot{InputSourceKind::Gamepad, 2, true};
    drv.mark_slot_manually_edited(0u);
    drv.slots()[1] = PlayerInputSlot{InputSourceKind::KeyboardP1, 0, false};
    drv.mark_slot_manually_edited(1u);

    // Expanding to 4 players with preserve_manual = true must keep P1 and P2 intact & avoid duplicating KeyboardP1
    drv.configure_defaults_for_local(4u, true);
    EXPECT_EQ(drv.slots()[0].kind, InputSourceKind::Gamepad);
    EXPECT_EQ(drv.slots()[0].gamepad_slot, 2);
    EXPECT_EQ(drv.slots()[1].kind, InputSourceKind::KeyboardP1);
    EXPECT_TRUE(drv.slots()[2].kind != InputSourceKind::KeyboardP1);
    EXPECT_EQ(drv.slots()[4].kind, InputSourceKind::None);
    EXPECT_EQ(drv.slots()[5].kind, InputSourceKind::None);

    // Shrinking back to 2 players on FIGHT! keeps P1 and P2 and clears P3/P4
    drv.configure_defaults_for_local(2u, true);
    EXPECT_EQ(drv.slots()[0].kind, InputSourceKind::Gamepad);
    EXPECT_EQ(drv.slots()[0].gamepad_slot, 2);
    EXPECT_EQ(drv.slots()[1].kind, InputSourceKind::KeyboardP1);
    EXPECT_EQ(drv.slots()[2].kind, InputSourceKind::None);
    EXPECT_EQ(drv.slots()[3].kind, InputSourceKind::None);
}

EDGECASE_TEST(test_review_fix_password_wipe_updater_restart_pause_gate_truncation_and_settings_tab) {
    // 1. Secure wipe zeroes all bytes including trailing bytes after an embedded NUL
    char secret[16] = {'a', 'b', '\0', 's', 'e', 'c', 'r', 'e', 't', '!', '1', '2', '3', '4', '5', '\0'};
    secure_wipe_char_buffer(secret, sizeof(secret));
    for (char ch : secret) {
        EXPECT_EQ(ch, '\0');
    }

    // 2. Updater ReadyToRestart only requests restart outside live OnlineMatch
    EXPECT_TRUE(should_request_restart_from_updater(UpdaterPhase::ReadyToRestart, SessionMode::TrainingLab));
    EXPECT_TRUE(should_request_restart_from_updater(UpdaterPhase::ReadyToRestart, SessionMode::LocalVersus));
    EXPECT_TRUE(!should_request_restart_from_updater(UpdaterPhase::ReadyToRestart, SessionMode::OnlineMatch));
    EXPECT_TRUE(!should_request_restart_from_updater(UpdaterPhase::Downloading, SessionMode::LocalVersus));

    // 3. Pause Menu toggle blocked whenever Match Results overlay is visible or OnlineMatch or non-InMatch
    EXPECT_TRUE(can_toggle_local_pause_menu(FrontEndScreen::InMatch, SessionMode::LocalVersus, false));
    EXPECT_TRUE(can_toggle_local_pause_menu(FrontEndScreen::InMatch, SessionMode::TrainingLab, false));
    EXPECT_TRUE(!can_toggle_local_pause_menu(FrontEndScreen::InMatch, SessionMode::LocalVersus, true));
    EXPECT_TRUE(!can_toggle_local_pause_menu(FrontEndScreen::InMatch, SessionMode::OnlineMatch, false));
    EXPECT_TRUE(!can_toggle_local_pause_menu(FrontEndScreen::Title, SessionMode::LocalVersus, false));

    // 4. Label truncation respects max_chars cleanly with "..." ellipsis
    EXPECT_EQ(truncate_ui_label("Arena", 12u), std::string("Arena"));
    EXPECT_EQ(truncate_ui_label("SuperLongRoomNameForPlaytestNight", 14u), std::string("SuperLongRo..."));
    EXPECT_EQ(truncate_ui_label("ABCDEF", 3u), std::string("ABC"));
    EXPECT_EQ(truncate_ui_label("ABCDEF", 0u), std::string(""));

    // 5. open_settings selects requested tab (0 = Display & Audio, 1 = Controls)
    FrontEndState fe{};
    fe.screen = FrontEndScreen::LocalSetup;
    open_settings(fe, 1);
    EXPECT_EQ(fe.screen, FrontEndScreen::Settings);
    EXPECT_EQ(fe.settings_return_screen, FrontEndScreen::LocalSetup);
    EXPECT_EQ(fe.settings_tab, 1);
    close_settings(fe);
    open_settings(fe);
    EXPECT_EQ(fe.settings_tab, 0);
}

EDGECASE_TEST(test_stage_themes_multi_hue_dark_value_contrast_against_players) {
    auto rgb_lum = [](const std::array<float, 3>& c) -> float {
        return ui::relative_luminance(ui::UiColor{c[0], c[1], c[2], 1.0f});
    };
    auto color_dist = [](const std::array<float, 3>& a, const std::array<float, 3>& b) -> float {
        return std::fabs(a[0] - b[0]) + std::fabs(a[1] - b[1]) + std::fabs(a[2] - b[2]);
    };

    float min_player_lum = 1.0f;
    for (std::size_t s = 0u; s < kMaxPlayers; ++s) {
        const auto acc = player_accent_color(s);
        const float plum = rgb_lum({acc[0], acc[1], acc[2]});
        EXPECT_TRUE(plum >= 0.16f);
        min_player_lum = std::min(min_player_lum, plum);
    }

    const std::array<StageId, 12> all_stages = {
        StageId::Arena,
        StageId::Dreamscape,
        StageId::FinalGrid,
        StageId::Spire,
        StageId::StarshipCruiser,
        StageId::NeonOverpass,
        StageId::CalderaForge,
        StageId::CascadeGorge,
        StageId::Custom1,
        StageId::Custom2,
        StageId::Custom3,
        StageId::Custom4,
    };
    for (StageId sid : all_stages) {
        const StageVisualTheme t = stage_visual_theme_for(sid);
        const float deck_lum = rgb_lum(t.deck_base);
        const float plat_lum = rgb_lum(t.plat_base);
        EXPECT_TRUE(deck_lum <= 0.055f);
        EXPECT_TRUE(plat_lum <= 0.085f);
        EXPECT_TRUE(min_player_lum > deck_lum);
        EXPECT_TRUE(min_player_lum > plat_lum);

        // Multi-hue architectural separation: distinct understructure & sparing decorative micro-accent
        EXPECT_TRUE(color_dist(t.under_base, t.deck_base) > 0.04f);
        EXPECT_TRUE(color_dist(t.accent_micro, t.deck_rim) > 0.35f);
    }

    // Distant backdrop elements stay atmospherically fogged and restrain large-solid emissives
    const std::array<StageId, 9> backdrop_stages = {
        StageId::Arena,
        StageId::Dreamscape,
        StageId::FinalGrid,
        StageId::Spire,
        StageId::StarshipCruiser,
        StageId::NeonOverpass,
        StageId::CalderaForge,
        StageId::CascadeGorge,
        StageId::Custom1,
    };
    for (StageId sid : backdrop_stages) {
        const std::vector<BackdropElement> bg = compute_stage_backdrop_elements(sid, 2.25f);
        EXPECT_TRUE(!bg.empty());
        for (const BackdropElement& el : bg) {
            EXPECT_TRUE(el.fog_weight >= 0.68f);
            const float max_dim = std::max(el.scale.x, std::max(el.scale.y, el.scale.z));
            if (el.shape != BackdropShape::Ring && max_dim >= 1.5f) {
                EXPECT_TRUE(el.emissive <= 0.35f);
            }
        }
    }
}

EDGECASE_TEST(test_archetype_projectile_visual_styles) {
    // Built-in archetypes map deterministically to their signature 3D silhouette regardless of AnimStyle
    EXPECT_EQ(projectile_visual_style_for(CharacterId::Base, AnimStyle::Heavy), ProjectileVisualStyle::CyberCrystal);
    EXPECT_EQ(projectile_visual_style_for(CharacterId::Striker, AnimStyle::Balanced), ProjectileVisualStyle::PlasmaDart);
    EXPECT_EQ(projectile_visual_style_for(CharacterId::Blitz, AnimStyle::Floaty), ProjectileVisualStyle::LaserLance);
    EXPECT_EQ(projectile_visual_style_for(CharacterId::Titan, AnimStyle::Spacie), ProjectileVisualStyle::SeismicCore);
    EXPECT_EQ(projectile_visual_style_for(CharacterId::Zephyr, AnimStyle::Rushdown), ProjectileVisualStyle::VortexStar);
    EXPECT_EQ(projectile_visual_style_for(CharacterId::Quake, AnimStyle::Balanced), ProjectileVisualStyle::SeismicCore);

    // Custom slots and out-of-range CharacterId dispatch cleanly via AnimStyle
    const std::array<CharacterId, 7> custom_ids = {
        CharacterId::Custom1,
        CharacterId::Custom2,
        CharacterId::Custom3,
        CharacterId::Custom4,
        CharacterId::Custom5,
        CharacterId::Custom6,
        static_cast<CharacterId>(99),
    };
    for (CharacterId cid : custom_ids) {
        EXPECT_EQ(projectile_visual_style_for(cid, AnimStyle::Balanced), ProjectileVisualStyle::CyberCrystal);
        EXPECT_EQ(projectile_visual_style_for(cid, AnimStyle::Rushdown), ProjectileVisualStyle::PlasmaDart);
        EXPECT_EQ(projectile_visual_style_for(cid, AnimStyle::Spacie), ProjectileVisualStyle::LaserLance);
        EXPECT_EQ(projectile_visual_style_for(cid, AnimStyle::Heavy), ProjectileVisualStyle::SeismicCore);
        EXPECT_EQ(projectile_visual_style_for(cid, AnimStyle::Siege), ProjectileVisualStyle::SeismicCore);
        EXPECT_EQ(projectile_visual_style_for(cid, AnimStyle::Floaty), ProjectileVisualStyle::VortexStar);
        EXPECT_EQ(projectile_visual_style_for(cid, static_cast<AnimStyle>(99)), ProjectileVisualStyle::CyberCrystal);
    }
}

EDGECASE_TEST(test_camera_shake_trauma_decay_suppression_and_combat_triggers) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const GameState base = init_game_state(1u, 2u, roster, 4u, rules);
    const StageDef& stage = rules.stage(StageId::Arena);

    // 1. Active trauma shifts shake_offset() and view_matrix() relative to unshaken camera
    ArenaCamera base_cam{};
    ArenaCamera shake_cam{};
    base_cam.update(base, stage, 0.016f);
    shake_cam.update(base, stage, 0.016f);

    shake_cam.add_shake(0.8f, 1.0f, 0.0f);
    base_cam.update(base, stage, 0.016f);
    shake_cam.update(base, stage, 0.016f);

    const Vec3f off1 = shake_cam.shake_offset();
    EXPECT_TRUE(std::isfinite(off1.x) && std::isfinite(off1.y) && std::isfinite(off1.z));
    EXPECT_TRUE(std::hypot(off1.x, off1.y) > 0.02f);

    const Mat4 m_base = base_cam.view_matrix();
    const Mat4 m_shake = shake_cam.view_matrix();
    EXPECT_TRUE(is_mat4_finite(m_shake));
    float max_diff = 0.0f;
    for (std::size_t k = 0u; k < 16u; ++k) {
        max_diff = std::max(max_diff, std::fabs(m_shake.m[k] - m_base.m[k]));
    }
    EXPECT_TRUE(max_diff > 0.01f);

    // 2. orbit_mode and manual_lock suppress camera shake completely (bit-identical view_matrix)
    {
        CameraConfig orb{};
        orb.orbit_mode = true;
        ArenaCamera orb_base{};
        ArenaCamera orb_shake{};
        orb_base.set_config(orb);
        orb_shake.set_config(orb);
        orb_shake.add_shake(0.95f, 1.0f, 0.5f);
        orb_base.update(base, stage, 0.016f);
        orb_shake.update(base, stage, 0.016f);
        const Mat4 a = orb_base.view_matrix();
        const Mat4 b = orb_shake.view_matrix();
        for (std::size_t k = 0u; k < 16u; ++k) {
            EXPECT_EQ(a.m[k], b.m[k]);
        }
    }
    {
        CameraConfig man{};
        man.manual_lock = true;
        ArenaCamera man_base{};
        ArenaCamera man_shake{};
        man_base.set_config(man);
        man_shake.set_config(man);
        man_shake.add_shake(0.95f, -1.0f, 0.2f);
        man_base.update(base, stage, 0.016f);
        man_shake.update(base, stage, 0.016f);
        const Mat4 a = man_base.view_matrix();
        const Mat4 b = man_shake.view_matrix();
        for (std::size_t k = 0u; k < 16u; ++k) {
            EXPECT_EQ(a.m[k], b.m[k]);
        }
    }

    // 3. Hostile inputs stay finite, clear_shake zeroes immediately, and 0.6s decay settles to zero
    const float nan_v = std::numeric_limits<float>::quiet_NaN();
    shake_cam.add_shake(nan_v, nan_v, -nan_v);
    shake_cam.add_shake(-2.0f, 0.0f, 0.0f);
    shake_cam.update(base, stage, nan_v);
    shake_cam.update(base, stage, -0.5f);
    EXPECT_TRUE(std::isfinite(shake_cam.shake_offset().x) && std::isfinite(shake_cam.shake_offset().y));

    shake_cam.clear_shake();
    EXPECT_EQ(shake_cam.shake_offset().x, 0.0f);
    EXPECT_EQ(shake_cam.shake_offset().y, 0.0f);
    EXPECT_EQ(shake_cam.shake_offset().z, 0.0f);

    shake_cam.add_shake(0.85f, 0.6f, 0.8f);
    for (int i = 0; i < 38; ++i) {  // ~0.608s
        shake_cam.update(base, stage, 0.016f);
    }
    EXPECT_EQ(shake_cam.shake_offset().x, 0.0f);
    EXPECT_EQ(shake_cam.shake_offset().y, 0.0f);
    EXPECT_EQ(shake_cam.shake_offset().z, 0.0f);

    // 4. Pure combat impulse detector thresholds & rewind/stage guards
    {
        GameState prev = base;
        prev.frame = 30u;
        GameState curr = prev;
        curr.frame = 31u;

        // Light hit (5% dmg, 0.3 kb) -> no shake
        curr.fighters[1].damage = prev.fighters[1].damage + Fixed32::from_int(5);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(3, 10), Fixed32::zero()};
        const CameraShakeImpulse light = compute_combat_camera_shake(prev, curr, rules);
        EXPECT_EQ(light.trauma, 0.0f);

        // Heavy hit (16% dmg, 1.1 kb along +X/+Y) -> strong directional impulse
        curr.fighters[1].damage = prev.fighters[1].damage + Fixed32::from_int(16);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(9, 10), Fixed32::from_ratio(6, 10)};
        const CameraShakeImpulse heavy = compute_combat_camera_shake(prev, curr, rules);
        EXPECT_TRUE(heavy.trauma >= 0.55f);
        EXPECT_TRUE(heavy.dir_x > 0.5f && heavy.dir_y > 0.3f);

        // ShieldBreak entry -> trauma >= 0.60f
        curr = prev;
        curr.frame = 31u;
        curr.fighters[1].action_state = ActionState::ShieldBreak;
        const CameraShakeImpulse sb = compute_combat_camera_shake(prev, curr, rules);
        EXPECT_TRUE(sb.trauma >= 0.60f);

        // KO -> trauma >= 0.85f with inward blast direction
        curr = prev;
        curr.frame = 31u;
        prev.fighters[1].pos = Vec2{Fixed32::from_int(-30), Fixed32::from_int(2)};
        curr.fighters[1].stocks = static_cast<uint8_t>(prev.fighters[1].stocks - 1u);
        curr.fighters[1].action_state = ActionState::Respawn;
        const CameraShakeImpulse ko = compute_combat_camera_shake(prev, curr, rules);
        EXPECT_TRUE(ko.trauma >= 0.85f);
        EXPECT_TRUE(ko.dir_x > 0.5f);

        // Frame rewind or stage mismatch -> zero trauma
        curr.frame = 20u;
        EXPECT_EQ(compute_combat_camera_shake(prev, curr, rules).trauma, 0.0f);
        curr.frame = 31u;
        curr.stage.stage_id = static_cast<uint8_t>(StageId::Dreamscape);
        EXPECT_EQ(compute_combat_camera_shake(prev, curr, rules).trauma, 0.0f);
    }
}

EDGECASE_TEST(test_vfx_multi_beam_ko_heavy_starburst_and_projectile_trails) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<uint8_t, kMaxPlayers> colors = {4u, 2u, 0u, 1u, 3u, 5u};
    const GameState base = init_game_state(1u, 2u, roster, 4u, rules);

    // 1. Projectile spawn -> muzzle flash ring + player-colored energy trail; continuing flight emits streaks
    {
        VfxSystem vfx{};
        GameState prev = base;
        GameState curr = base;
        curr.projectiles[0].active = 1u;
        curr.projectiles[0].owner = 0;  // color_slots[0] == 4 (Violet)
        curr.projectiles[0].pos = Vec2{Fixed32::from_int(2), Fixed32::from_int(1)};
        curr.projectiles[0].vel = Vec2{Fixed32::from_ratio(5, 10), Fixed32::zero()};
        curr.projectiles[0].facing = 1;

        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_TRUE(vfx.active_ring_count() >= 1u);
        EXPECT_TRUE(vfx.active_particle_count() >= 1u);

        const auto expected_acc = player_accent_color(colors[0]);
        bool matched_color = false;
        for (const VfxParticle& p : vfx.particles()) {
            if (p.active && p.additive && p.streak) {
                const float d = std::fabs(p.color[0] - expected_acc[0]) +
                                std::fabs(p.color[1] - expected_acc[1]) +
                                std::fabs(p.color[2] - expected_acc[2]);
                if (d < 0.45f) {
                    matched_color = true;
                }
            }
        }
        EXPECT_TRUE(matched_color);

        const std::size_t after_spawn = vfx.active_particle_count();
        prev = curr;
        curr.projectiles[0].pos.x = curr.projectiles[0].pos.x + curr.projectiles[0].vel.x;
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_TRUE(vfx.active_particle_count() > after_spawn);
    }

    // 2. Heavy hit (15% dmg) -> >= 14 particles (sparks + 6 starburst spikes) & >= 2 rings
    {
        VfxSystem vfx{};
        GameState prev = base;
        GameState curr = base;
        curr.fighters[1].damage = prev.fighters[1].damage + Fixed32::from_int(15);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(9, 10), Fixed32::from_ratio(4, 10)};
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_TRUE(vfx.active_particle_count() >= 14u);
        EXPECT_TRUE(vfx.active_ring_count() >= 2u);
    }

    // 3. KO -> upgraded flare (length >= 18.0, lifetime >= 0.50), >= 2 staggered rings, >= 20 directional embers
    {
        VfxSystem vfx{};
        GameState prev = base;
        prev.fighters[1].stocks = 3u;
        prev.fighters[1].pos = Vec2{Fixed32::from_int(31), Fixed32::from_int(4)};
        GameState curr = prev;
        curr.fighters[1].stocks = 2u;
        curr.fighters[1].action_state = ActionState::Respawn;
        vfx.on_state_step(prev, curr, rules, colors);

        EXPECT_EQ(vfx.active_ko_flare_count(), static_cast<std::size_t>(1));
        EXPECT_TRUE(vfx.active_ring_count() >= 2u);
        EXPECT_TRUE(vfx.active_particle_count() >= 20u);
        bool checked_flare = false;
        for (const VfxKoFlare& kf : vfx.ko_flares()) {
            if (kf.active) {
                EXPECT_TRUE(kf.length >= 18.0f);
                EXPECT_TRUE(kf.lifetime >= 0.50f);
                checked_flare = true;
            }
        }
        EXPECT_TRUE(checked_flare);
    }
}

EDGECASE_TEST(test_offscreen_indicator_clamping_hud_and_drawer_clearance) {
    // 1. On-screen fighter in front of camera -> hidden
    {
        const OffscreenIndicator ind = compute_offscreen_indicator(
            0u, 2u, 640.0f, 360.0f, true, 42.0f, 1280.0f, 720.0f);
        EXPECT_TRUE(!ind.visible);
    }

    // 2. Off-screen left -> clamped to left margin with outward left vector
    {
        const OffscreenIndicator ind = compute_offscreen_indicator(
            0u, 1u, -250.0f, 360.0f, true, 35.0f, 1280.0f, 720.0f);
        EXPECT_TRUE(ind.visible);
        EXPECT_EQ(ind.player_slot, 0u);
        EXPECT_EQ(ind.color_slot, 1u);
        EXPECT_TRUE(std::fabs(ind.screen_x - 38.0f) < 0.05f);
        EXPECT_TRUE(std::fabs(ind.screen_y - 360.0f) < 0.05f);
        EXPECT_TRUE(ind.dir_x < -0.95f);
        EXPECT_TRUE(std::fabs(std::hypot(ind.dir_x, ind.dir_y) - 1.0f) < 1e-3f);
    }

    // 3. Off-screen right -> respects default margin (38px) and open Lab drawer right_safe_margin (424px)
    {
        const OffscreenIndicator ind_closed = compute_offscreen_indicator(
            1u, 3u, 1550.0f, 360.0f, true, 50.0f, 1280.0f, 720.0f);
        EXPECT_TRUE(ind_closed.visible);
        EXPECT_TRUE(std::fabs(ind_closed.screen_x - (1280.0f - 38.0f)) < 0.05f);
        EXPECT_TRUE(ind_closed.dir_x > 0.95f);

        const OffscreenIndicator ind_drawer = compute_offscreen_indicator(
            1u, 3u, 1550.0f, 360.0f, true, 50.0f, 1280.0f, 720.0f, 38.0f, 140.0f, 424.0f);
        EXPECT_TRUE(ind_drawer.visible);
        EXPECT_TRUE(std::fabs(ind_drawer.screen_x - 856.0f) < 0.05f);
        EXPECT_TRUE(ind_drawer.dir_x > 0.95f);
    }

    // 4. Off-screen bottom -> clamped cleanly above shaking bottom HUD cards (720 - 140 = 580px)
    {
        const OffscreenIndicator ind = compute_offscreen_indicator(
            2u, 4u, 640.0f, 920.0f, true, 65.0f, 1280.0f, 720.0f);
        EXPECT_TRUE(ind.visible);
        EXPECT_TRUE(std::fabs(ind.screen_y - 580.0f) < 0.05f);
        EXPECT_TRUE(ind.dir_y > 0.95f);
    }

    // 5. Off-screen top with high damage -> clamped to top margin & marked urgent
    {
        const OffscreenIndicator ind = compute_offscreen_indicator(
            3u, 5u, 640.0f, -180.0f, true, 118.0f, 1280.0f, 720.0f);
        EXPECT_TRUE(ind.visible);
        EXPECT_TRUE(std::fabs(ind.screen_y - 38.0f) < 0.05f);
        EXPECT_TRUE(ind.dir_y < -0.95f);
        EXPECT_TRUE(ind.urgent);
    }

    // 6. Behind camera flips vector outward; exact center behind camera, NaN, tiny & zero viewports stay safe
    {
        const OffscreenIndicator behind = compute_offscreen_indicator(
            0u, 0u, 1000.0f, 360.0f, false, 40.0f, 1280.0f, 720.0f);
        EXPECT_TRUE(behind.visible);
        EXPECT_TRUE(behind.dir_x < -0.95f);
        EXPECT_TRUE(std::fabs(std::hypot(behind.dir_x, behind.dir_y) - 1.0f) < 1e-3f);

        const OffscreenIndicator center_behind = compute_offscreen_indicator(
            0u, 0u, 640.0f, 360.0f, false, 40.0f, 1280.0f, 720.0f);
        EXPECT_TRUE(center_behind.visible);
        EXPECT_TRUE(std::isfinite(center_behind.screen_x) && std::isfinite(center_behind.screen_y));
        EXPECT_TRUE(std::fabs(std::hypot(center_behind.dir_x, center_behind.dir_y) - 1.0f) < 1e-3f);

        const float nan_v = std::numeric_limits<float>::quiet_NaN();
        const OffscreenIndicator nan_ind = compute_offscreen_indicator(
            0u, 0u, nan_v, nan_v, true, nan_v, 1280.0f, 720.0f);
        EXPECT_TRUE(!nan_ind.visible);
        EXPECT_TRUE(std::isfinite(nan_ind.screen_x) && std::isfinite(nan_ind.screen_y));

        const OffscreenIndicator tiny = compute_offscreen_indicator(
            0u, 0u, -100.0f, 20.0f, true, 10.0f, 40.0f, 40.0f);
        EXPECT_TRUE(tiny.visible);
        EXPECT_TRUE(std::isfinite(tiny.screen_x) && std::isfinite(tiny.screen_y));
        EXPECT_TRUE(std::fabs(std::hypot(tiny.dir_x, tiny.dir_y) - 1.0f) < 1e-3f);

        const OffscreenIndicator zero_vp = compute_offscreen_indicator(
            0u, 0u, -100.0f, 20.0f, true, 10.0f, 0.0f, 0.0f);
        EXPECT_TRUE(!zero_vp.visible);
    }
}

EDGECASE_TEST(test_rumble_pulses_thresholds_melee_confirm_online_isolation_and_disable) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    GameState base = init_game_state(1u, 2u, roster, 4u, rules);
    base.frame = 40u;

    // 1. Tiny chip damage (1.5% dmg, 0.15 kb) -> zero rumble for both defender and attacker
    {
        GameState prev = base;
        prev.fighters[0].action_state = ActionState::Attack;
        GameState curr = prev;
        curr.frame = 41u;
        curr.fighters[1].damage = prev.fighters[1].damage + Fixed32::from_ratio(15, 10);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(15, 100), Fixed32::zero()};
        curr.fighters[0].hitlag_frames = 2u;
        const RumbleFrameEvents ev = compute_rumble_pulses(
            prev, curr, rules, SessionMode::LocalVersus, 0u, true);
        EXPECT_EQ(ev.pulses[0].duration_ms, 0u);
        EXPECT_EQ(ev.pulses[1].duration_ms, 0u);
    }

    // 1b. Jab / light melee hit (4% dmg, 0.30 kb on P1; P0 attacker hitlag 0 -> 3) -> crisp controller spin-up pulse
    {
        GameState prev = base;
        prev.fighters[0].action_state = ActionState::Attack;
        prev.fighters[0].hitlag_frames = 0u;
        GameState curr = prev;
        curr.frame = 41u;
        curr.fighters[1].damage = prev.fighters[1].damage + Fixed32::from_int(4);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(30, 100), Fixed32::zero()};
        curr.fighters[0].hitlag_frames = 3u;
        const RumbleFrameEvents ev = compute_rumble_pulses(
            prev, curr, rules, SessionMode::LocalVersus, 0u, true);
        EXPECT_TRUE(ev.pulses[1].low_freq >= 18000u);
        EXPECT_TRUE(ev.pulses[1].duration_ms >= 75u);
        EXPECT_TRUE(ev.pulses[0].low_freq >= 16000u);
        EXPECT_TRUE(ev.pulses[0].high_freq >= 22000u);
        EXPECT_TRUE(ev.pulses[0].duration_ms >= 75u);
    }

    // 2. Heavy melee hit (15% dmg, 1.0 kb on P1; P0 stays in Attack with hitlag_frames 0 -> 6)
    {
        GameState prev = base;
        prev.fighters[0].action_state = ActionState::Attack;
        prev.fighters[0].hitlag_frames = 0u;
        GameState curr = prev;
        curr.frame = 41u;
        curr.fighters[0].hitlag_frames = 6u;
        curr.fighters[1].action_state = ActionState::Hitlag;
        curr.fighters[1].hitlag_frames = 6u;
        curr.fighters[1].damage = prev.fighters[1].damage + Fixed32::from_int(15);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_int(1), Fixed32::zero()};

        const RumbleFrameEvents ev = compute_rumble_pulses(
            prev, curr, rules, SessionMode::LocalVersus, 0u, true);
        EXPECT_TRUE(ev.pulses[1].low_freq >= 24000u);
        EXPECT_TRUE(ev.pulses[1].duration_ms >= 85u && ev.pulses[1].duration_ms <= 140u);
        EXPECT_TRUE(ev.pulses[0].low_freq >= 16000u && ev.pulses[0].low_freq <= 36000u);
        EXPECT_TRUE(ev.pulses[0].high_freq >= 22000u && ev.pulses[0].high_freq <= 44000u);
        EXPECT_TRUE(ev.pulses[0].duration_ms >= 75u && ev.pulses[0].duration_ms <= 115u);
    }

    // 3. Shield Break on P1 + melee attacker P0 hitlag_frames 0 -> 6
    {
        GameState prev = base;
        prev.fighters[0].action_state = ActionState::Attack;
        prev.fighters[0].hitlag_frames = 0u;
        prev.fighters[1].action_state = ActionState::Shield;
        GameState curr = prev;
        curr.frame = 41u;
        curr.fighters[0].hitlag_frames = 6u;
        curr.fighters[1].action_state = ActionState::ShieldBreak;

        const RumbleFrameEvents ev = compute_rumble_pulses(
            prev, curr, rules, SessionMode::LocalVersus, 0u, true);
        EXPECT_EQ(ev.pulses[1].low_freq, 36000u);
        EXPECT_EQ(ev.pulses[1].high_freq, 42000u);
        EXPECT_EQ(ev.pulses[1].duration_ms, 140u);
        EXPECT_TRUE(ev.pulses[0].low_freq >= 7000u && ev.pulses[0].duration_ms >= 55u);
    }

    // 4. KO on P1 -> crisp heavy KO pulse
    {
        GameState prev = base;
        GameState curr = prev;
        curr.frame = 41u;
        curr.fighters[1].stocks = static_cast<uint8_t>(prev.fighters[1].stocks - 1u);
        curr.fighters[1].action_state = ActionState::Respawn;

        const RumbleFrameEvents ev = compute_rumble_pulses(
            prev, curr, rules, SessionMode::LocalVersus, 0u, true);
        EXPECT_EQ(ev.pulses[1].low_freq, 54000u);
        EXPECT_EQ(ev.pulses[1].high_freq, 24000u);
        EXPECT_EQ(ev.pulses[1].duration_ms, 175u);

        // rumble_enabled == false -> silent
        const RumbleFrameEvents off = compute_rumble_pulses(
            prev, curr, rules, SessionMode::LocalVersus, 0u, false);
        for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
            EXPECT_EQ(off.pulses[i].duration_ms, 0u);
        }

        // Frame rewind or stage mismatch -> silent
        curr.frame = 20u;
        EXPECT_EQ(compute_rumble_pulses(prev, curr, rules, SessionMode::LocalVersus, 0u, true).pulses[1].duration_ms, 0u);
        curr.frame = 41u;
        curr.stage.stage_id = static_cast<uint8_t>(StageId::Dreamscape);
        EXPECT_EQ(compute_rumble_pulses(prev, curr, rules, SessionMode::LocalVersus, 0u, true).pulses[1].duration_ms, 0u);
    }

    // 5. OnlineMatch isolation: only local_online_slot rumbles; out-of-range slot zeroes all
    {
        GameState prev = base;
        GameState curr = prev;
        curr.frame = 41u;
        curr.fighters[1].stocks = static_cast<uint8_t>(prev.fighters[1].stocks - 1u);
        curr.fighters[1].action_state = ActionState::Respawn;
        const RumbleFrameEvents remote_ko = compute_rumble_pulses(
            prev, curr, rules, SessionMode::OnlineMatch, 0u, true);
        EXPECT_EQ(remote_ko.pulses[0].duration_ms, 0u);
        EXPECT_EQ(remote_ko.pulses[1].duration_ms, 0u);

        curr = prev;
        curr.frame = 41u;
        curr.fighters[0].damage = prev.fighters[0].damage + Fixed32::from_int(14);
        curr.fighters[0].knockback_vel = Vec2{Fixed32::from_int(-1), Fixed32::zero()};
        const RumbleFrameEvents local_hit = compute_rumble_pulses(
            prev, curr, rules, SessionMode::OnlineMatch, 0u, true);
        EXPECT_TRUE(local_hit.pulses[0].duration_ms > 0u);
        EXPECT_EQ(local_hit.pulses[1].duration_ms, 0u);

        const RumbleFrameEvents bad_slot = compute_rumble_pulses(
            prev, curr, rules, SessionMode::OnlineMatch, 99u, true);
        for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
            EXPECT_EQ(bad_slot.pulses[i].duration_ms, 0u);
        }
    }
}

EDGECASE_TEST(test_controls_config_rumble_enabled_json_roundtrip_and_legacy_default) {
    const ControlsConfig def = ControlsConfig::defaults();
    EXPECT_TRUE(def.rumble_enabled);

    ControlsConfig custom = def;
    custom.rumble_enabled = false;
    custom.profiles[0].keyboard.jump = KeyCode::E;
    const std::string json_text = serialize_controls_json(custom);

    ControlsConfig loaded{};
    EXPECT_TRUE(deserialize_controls_json(json_text, loaded));
    EXPECT_TRUE(!loaded.rumble_enabled);
    EXPECT_EQ(loaded.profiles[0].keyboard.jump, KeyCode::E);

    // Legacy JSON without "rumble_enabled" defaults cleanly to true while preserving bindings
    const std::string legacy_json = R"({"version": 1, "players": [{"keyboard": {"jump": "G"}}]})";
    ControlsConfig from_legacy{};
    EXPECT_TRUE(deserialize_controls_json(legacy_json, from_legacy));
    EXPECT_TRUE(from_legacy.rumble_enabled);
    EXPECT_EQ(from_legacy.profiles[0].keyboard.jump, KeyCode::G);

    // Invalid type for "rumble_enabled" falls back cleanly to default true
    const std::string bad_field = R"({"version": 1, "rumble_enabled": "invalid", "players": [{"keyboard": {"jump": "H"}}]})";
    ControlsConfig from_bad{};
    EXPECT_TRUE(deserialize_controls_json(bad_field, from_bad));
    EXPECT_TRUE(from_bad.rumble_enabled);
    EXPECT_EQ(from_bad.profiles[0].keyboard.jump, KeyCode::H);
}

EDGECASE_TEST(test_pass_5_2_review_fixes_rumble_shield_inset_studio_guard_and_inf_shake) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Important #1: Shielding fighter gaining hitlag in 3P match must NOT get bogus melee attacker confirm rumble
    {
        GameState prev = init_game_state(1u, 3u, roster, 4u, rules);
        prev.frame = 60u;
        prev.fighters[0].action_state = ActionState::Attack;
        prev.fighters[0].hitlag_frames = 0u;
        prev.fighters[2].action_state = ActionState::Shield;
        prev.fighters[2].hitlag_frames = 0u;

        GameState curr = prev;
        curr.frame = 61u;
        curr.fighters[0].hitlag_frames = 6u;
        curr.fighters[1].action_state = ActionState::Hitlag;
        curr.fighters[1].hitlag_frames = 6u;
        curr.fighters[1].damage = prev.fighters[1].damage + Fixed32::from_int(15);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_int(1), Fixed32::zero()};
        // P2 blocked a light jab in Shield -> hitlag_frames jumped 0 -> 4 with no damage change
        curr.fighters[2].action_state = ActionState::Shield;
        curr.fighters[2].hitlag_frames = 4u;

        const RumbleFrameEvents ev = compute_rumble_pulses(
            prev, curr, rules, SessionMode::LocalVersus, 0u, true);
        EXPECT_TRUE(ev.pulses[0].duration_ms > 0u);   // Melee attacker confirms
        EXPECT_TRUE(ev.pulses[1].duration_ms > 0u);   // Heavy hit defender
        EXPECT_EQ(ev.pulses[2].duration_ms, 0u);      // Blocking P2 must NOT get attacker rumble!
    }

    // 2. Important #2: Off-screen indicator visibility guard keys on live editor active flags (not stale *_tab_was_open)
    {
        EXPECT_TRUE(should_draw_offscreen_indicators(
            FrontEndScreen::InMatch, false, false, false, false, false, false));
        EXPECT_TRUE(!should_draw_offscreen_indicators(
            FrontEndScreen::InMatch, false, false, false, false, true, false));
        EXPECT_TRUE(!should_draw_offscreen_indicators(
            FrontEndScreen::InMatch, false, false, false, false, false, true));
        EXPECT_TRUE(!should_draw_offscreen_indicators(
            FrontEndScreen::InMatch, true, false, false, false, false, false));
        EXPECT_TRUE(!should_draw_offscreen_indicators(
            FrontEndScreen::InMatch, false, false, false, true, false, false));
        EXPECT_TRUE(!should_draw_offscreen_indicators(
            FrontEndScreen::Title, false, false, false, false, false, false));
    }

    // 3. Important #4: On-screen hide box uses 12px inset so edge-clipped fighters show indicators
    {
        EXPECT_TRUE(compute_offscreen_indicator(0u, 0u, 5.0f, 360.0f, true, 40.0f, 1280.0f, 720.0f).visible);
        EXPECT_TRUE(compute_offscreen_indicator(0u, 0u, 1275.0f, 360.0f, true, 40.0f, 1280.0f, 720.0f).visible);
        EXPECT_TRUE(compute_offscreen_indicator(0u, 0u, 640.0f, 5.0f, true, 40.0f, 1280.0f, 720.0f).visible);
        EXPECT_TRUE(compute_offscreen_indicator(0u, 0u, 640.0f, 715.0f, true, 40.0f, 1280.0f, 720.0f).visible);
        EXPECT_TRUE(!compute_offscreen_indicator(0u, 0u, 20.0f, 360.0f, true, 40.0f, 1280.0f, 720.0f).visible);
    }

    // 4. Review Focus #1: +Inf / -Inf / huge dt passed to ArenaCamera shake stay strictly finite
    {
        const float inf_v = std::numeric_limits<float>::infinity();
        const GameState st = init_game_state(1u, 2u, roster, 4u, rules);
        const StageDef& stage = rules.stage(StageId::Arena);
        ArenaCamera cam{};
        cam.update(st, stage, 0.016f);
        cam.add_shake(inf_v, inf_v, -inf_v);
        cam.add_shake(0.8f, inf_v, 0.0f);
        cam.update(st, stage, inf_v);
        cam.update(st, stage, -inf_v);
        cam.update(st, stage, 100.0f);
        const Vec3f off = cam.shake_offset();
        EXPECT_TRUE(std::isfinite(off.x) && std::isfinite(off.y) && std::isfinite(off.z));
        EXPECT_TRUE(is_mat4_finite(cam.view_matrix()));
    }
}

EDGECASE_TEST(test_terrain_aware_slope_foot_ik_boot_angles_hip_tilt_and_zephyr_safety) {
    const SimRules rules = SimRules::defaults();
    const StageDef& ship = rules.stage(StageId::StarshipCruiser);
    // solids[1] is the rising central dorsal fin ramp: x in [-3.5, 1.2], y from +0.1 to +1.5 (slope ~ +0.298)
    const SolidBlockDef& ramp = ship.solids[1];
    const float slope = static_cast<float>(sample_solid_slope(ramp).raw) / static_cast<float>(kOneRaw);
    const float inv_n = 1.0f / std::sqrt(slope * slope + 1.0f);
    const float exp_nx = -slope * inv_n;
    const float exp_ny = inv_n;

    auto dist3 = [](Vec3f a, Vec3f b) -> float {
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        const float dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };

    const std::array<CharacterId, 3> chars = {CharacterId::Base, CharacterId::Titan, CharacterId::Zephyr};
    const std::array<ActionState, 3> states = {ActionState::Idle, ActionState::Walk, ActionState::Run};

    constexpr std::size_t kPelvis = static_cast<std::size_t>(BoneId::Pelvis);
    constexpr std::size_t kSpine = static_cast<std::size_t>(BoneId::Spine);
    constexpr std::size_t kHipL = static_cast<std::size_t>(BoneId::HipL);
    constexpr std::size_t kKneeL = static_cast<std::size_t>(BoneId::KneeL);
    constexpr std::size_t kFootL = static_cast<std::size_t>(BoneId::FootL);
    constexpr std::size_t kHipR = static_cast<std::size_t>(BoneId::HipR);
    constexpr std::size_t kKneeR = static_cast<std::size_t>(BoneId::KneeR);
    constexpr std::size_t kFootR = static_cast<std::size_t>(BoneId::FootR);

    for (CharacterId cid : chars) {
        const CharacterDef& cdef = rules.character(cid);
        const float rest_pelv_spine = std::sqrt(
            std::pow(static_cast<float>(cdef.rest_offsets[kSpine].x.raw) / kOneRaw, 2.0f) +
            std::pow(static_cast<float>(cdef.rest_offsets[kSpine].y.raw) / kOneRaw, 2.0f) +
            std::pow(static_cast<float>(cdef.rest_offsets[kSpine].z.raw) / kOneRaw, 2.0f));
        const float rest_l1 = std::sqrt(
            std::pow(static_cast<float>(cdef.rest_offsets[kKneeL].x.raw) / kOneRaw, 2.0f) +
            std::pow(static_cast<float>(cdef.rest_offsets[kKneeL].y.raw) / kOneRaw, 2.0f) +
            std::pow(static_cast<float>(cdef.rest_offsets[kKneeL].z.raw) / kOneRaw, 2.0f));
        const float rest_l2 = std::sqrt(
            std::pow(static_cast<float>(cdef.rest_offsets[kFootL].x.raw) / kOneRaw, 2.0f) +
            std::pow(static_cast<float>(cdef.rest_offsets[kFootL].y.raw) / kOneRaw, 2.0f) +
            std::pow(static_cast<float>(cdef.rest_offsets[kFootL].z.raw) / kOneRaw, 2.0f));

        for (ActionState st_kind : states) {
            FighterState f{};
            f.active = 1u;
            f.grounded = 1u;
            f.character_id = cid;
            f.facing = 1;
            f.action_state = st_kind;
            f.state_frame = (st_kind == ActionState::Idle) ? 0u : 4u;
            const Fixed32 px = Fixed32::from_ratio(-12, 10);
            f.pos = Vec2{px, sample_solid_top_y(ramp, px)};

            const RenderSkeletonPose pose =
                interpolate_fighter_pose(f, f, rules, 1.0f, 0u, StageId::StarshipCruiser);

            // Rigid Pelvis->Spine & exact 2-bone leg lengths preserved!
            EXPECT_TRUE(std::fabs(dist3(pose.bones[kPelvis].pos, pose.bones[kSpine].pos) - rest_pelv_spine) < 0.03f);
            EXPECT_TRUE(std::fabs(dist3(pose.bones[kHipL].pos, pose.bones[kKneeL].pos) - rest_l1) < 0.03f);
            EXPECT_TRUE(std::fabs(dist3(pose.bones[kKneeL].pos, pose.bones[kFootL].pos) - rest_l2) < 0.03f);
            EXPECT_TRUE(std::fabs(dist3(pose.bones[kHipR].pos, pose.bones[kKneeR].pos) - rest_l1) < 0.03f);
            EXPECT_TRUE(std::fabs(dist3(pose.bones[kKneeR].pos, pose.bones[kFootR].pos) - rest_l2) < 0.03f);

            // Hips stay strictly above both boots even for short-legged Zephyr!
            EXPECT_TRUE(pose.bones[kHipL].pos.y > pose.bones[kFootL].pos.y + 0.05f);
            EXPECT_TRUE(pose.bones[kHipR].pos.y > pose.bones[kFootR].pos.y + 0.05f);

            // Neither foot clips below the sloped surface at its own world X!
            const float surf_l = static_cast<float>(
                sample_solid_top_y(ramp, Fixed32::from_raw(static_cast<int32_t>(pose.bones[kFootL].pos.x * kOneRaw))).raw) / kOneRaw;
            const float surf_r = static_cast<float>(
                sample_solid_top_y(ramp, Fixed32::from_raw(static_cast<int32_t>(pose.bones[kFootR].pos.x * kOneRaw))).raw) / kOneRaw;
            EXPECT_TRUE(pose.bones[kFootL].pos.y >= surf_l - 0.03f);
            EXPECT_TRUE(pose.bones[kFootR].pos.y >= surf_r - 0.03f);

            if (st_kind == ActionState::Idle) {
                // Both feet conform to the exact sloped plane; wide stances separate > 0.08u, compact Zephyr > 0.02u
                const float dx_feet = pose.bones[kFootR].pos.x - pose.bones[kFootL].pos.x;
                const float dy_feet = pose.bones[kFootR].pos.y - pose.bones[kFootL].pos.y;
                EXPECT_TRUE(std::fabs(dy_feet - dx_feet * slope) < 0.02f);
                const float hi_y = std::max(pose.bones[kFootL].pos.y, pose.bones[kFootR].pos.y);
                const float lo_y = std::min(pose.bones[kFootL].pos.y, pose.bones[kFootR].pos.y);
                const float min_sep = (cid == CharacterId::Zephyr) ? 0.02f : 0.08f;
                EXPECT_TRUE((hi_y - lo_y) > min_sep);

                const auto& rL = pose.bones[kFootL].rot;
                const auto& rR = pose.bones[kFootR].rot;
                const float dot_l = rL[1] * exp_nx + rL[4] * exp_ny;
                const float dot_r = rR[1] * exp_nx + rR[4] * exp_ny;
                EXPECT_TRUE(dot_l > 0.98f);
                EXPECT_TRUE(dot_r > 0.98f);

                // Pelvis tilts subtly with the slope relative to flat-ground Idle pose (non-zero Z-roll delta)
                FighterState flat_ref = f;
                flat_ref.pos = Vec2{Fixed32::zero(), Fixed32::zero()};
                const RenderSkeletonPose flat_ref_pose =
                    interpolate_fighter_pose(flat_ref, flat_ref, rules, 1.0f, 0u, StageId::Arena);
                EXPECT_TRUE(std::fabs(pose.bones[kPelvis].rot[1] - flat_ref_pose.bones[kPelvis].rot[1]) > 0.06f);
            }
        }
    }

    // Flat Arena parity: boots remain completely level (+Y = (0, 1, 0))
    {
        FighterState flat_f{};
        flat_f.active = 1u;
        flat_f.grounded = 1u;
        flat_f.character_id = CharacterId::Base;
        flat_f.facing = 1;
        flat_f.action_state = ActionState::Idle;
        flat_f.pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        const RenderSkeletonPose flat_pose =
            interpolate_fighter_pose(flat_f, flat_f, rules, 1.0f, 0u, StageId::Arena);
        EXPECT_TRUE(flat_pose.bones[kFootL].rot[4] >= 0.999f);
        EXPECT_TRUE(flat_pose.bones[kFootR].rot[4] >= 0.999f);
    }
}

EDGECASE_TEST(test_unit_wedge_mesh_and_multi_solid_stage_json_roundtrip_plus_legacy) {
    // 1. build_unit_wedge_mesh() invariants: non-empty, multiple of 3, finite, unit normals, positive outward volume
    {
        const std::vector<MeshVertex> wedge = build_unit_wedge_mesh();
        EXPECT_TRUE(!wedge.empty());
        EXPECT_EQ(wedge.size() % 3u, static_cast<std::size_t>(0u));
        float signed_vol6 = 0.0f;
        for (std::size_t i = 0; i < wedge.size(); i += 3u) {
            const MeshVertex& a = wedge[i];
            const MeshVertex& b = wedge[i + 1u];
            const MeshVertex& c = wedge[i + 2u];
            for (const MeshVertex* v : {&a, &b, &c}) {
                EXPECT_TRUE(std::isfinite(v->px) && std::isfinite(v->py) && std::isfinite(v->pz));
                EXPECT_TRUE(std::isfinite(v->nx) && std::isfinite(v->ny) && std::isfinite(v->nz));
                const float nlen = std::sqrt(v->nx * v->nx + v->ny * v->ny + v->nz * v->nz);
                EXPECT_TRUE(std::fabs(nlen - 1.0f) < 1e-3f);
            }
            const float cx = b.py * c.pz - b.pz * c.py;
            const float cy = b.pz * c.px - b.px * c.pz;
            const float cz = b.px * c.py - b.py * c.px;
            signed_vol6 += a.px * cx + a.py * cy + a.pz * cz;
        }
        // Unit right-triangle wedge volume is 0.5 -> 6*V == 3.0 (positive confirms outward CCW winding!)
        EXPECT_TRUE(signed_vol6 > 2.8f && signed_vol6 < 3.2f);
    }

    // 2. Multi-solid + 4-ledge + hazard Stage JSON round-trip (StarshipCruiser)
    {
        const SimRules rules = SimRules::defaults();
        const StageDef& orig = rules.stage(StageId::StarshipCruiser);
        const std::string json_txt = serialize_stage_json("Starship Cruiser", orig, 4);
        std::string name_out;
        StageDef rt{};
        int slot_out = -1;
        EXPECT_TRUE(deserialize_stage_json(json_txt, name_out, rt, slot_out));
        EXPECT_EQ(name_out, std::string("Starship Cruiser"));
        EXPECT_EQ(slot_out, 4);
        EXPECT_EQ(rt.solid_count, orig.solid_count);
        EXPECT_EQ(rt.ledge_count, static_cast<uint8_t>(4u));
        EXPECT_EQ(rt.hazard_count, orig.hazard_count);
        for (uint8_t s = 0u; s < orig.solid_count; ++s) {
            EXPECT_NEAR_RAW(rt.solids[s].x_min.raw, orig.solids[s].x_min.raw, 4);
            EXPECT_NEAR_RAW(rt.solids[s].x_max.raw, orig.solids[s].x_max.raw, 4);
            EXPECT_NEAR_RAW(rt.solids[s].top_y_left.raw, orig.solids[s].top_y_left.raw, 4);
            EXPECT_NEAR_RAW(rt.solids[s].top_y_right.raw, orig.solids[s].top_y_right.raw, 4);
            EXPECT_NEAR_RAW(rt.solids[s].bottom_y.raw, orig.solids[s].bottom_y.raw, 4);
            EXPECT_EQ(rt.solids[s].style_hint, orig.solids[s].style_hint);
        }
        for (uint8_t l = 0u; l < orig.ledge_count; ++l) {
            EXPECT_NEAR_RAW(rt.ledges[l].grab_pos.x.raw, orig.ledges[l].grab_pos.x.raw, 4);
            EXPECT_NEAR_RAW(rt.ledges[l].grab_pos.y.raw, orig.ledges[l].grab_pos.y.raw, 4);
            EXPECT_EQ(rt.ledges[l].facing, orig.ledges[l].facing);
        }
        EXPECT_EQ(rt.hazards[0].kind, orig.hazards[0].kind);
        EXPECT_EQ(rt.hazards[0].period_frames, orig.hazards[0].period_frames);
        EXPECT_EQ(rt.hazards[0].warning_frames, orig.hazards[0].warning_frames);
        EXPECT_EQ(rt.hazards[0].active_frames, orig.hazards[0].active_frames);
        EXPECT_NEAR_RAW(rt.hazards[0].damage.raw, orig.hazards[0].damage.raw, 4);
    }

    // 3. Legacy 2-ledge Stage JSON (without solids / ledge_count / hazards) loads cleanly
    {
        const std::string legacy_json = R"({
            "version": 1,
            "kind": "stage",
            "name": "Legacy Flat",
            "floor": {"x_min": -14.0, "x_max": 14.0, "y": 0.0, "bottom_y": -5.0},
            "platforms": [{"x_min": -5.0, "x_max": 5.0, "y": 4.0}],
            "ledges": [
                {"grab_x": -14.0, "grab_y": 0.0, "stand_x": -13.0, "stand_y": 0.0, "facing": 1},
                {"grab_x": 14.0, "grab_y": 0.0, "stand_x": 13.0, "stand_y": 0.0, "facing": -1}
            ],
            "blast_zones": {"x_min": -32.0, "x_max": 32.0, "y_min": -18.0, "y_max": 26.0},
            "respawn_pos": {"x": 0.0, "y": 8.0}
        })";
        std::string lname;
        StageDef lst{};
        int lslot = -1;
        EXPECT_TRUE(deserialize_stage_json(legacy_json, lname, lst, lslot));
        EXPECT_EQ(lname, std::string("Legacy Flat"));
        EXPECT_EQ(lst.solid_count, static_cast<uint8_t>(0u));
        EXPECT_EQ(lst.ledge_count, static_cast<uint8_t>(2u));
        EXPECT_EQ(lst.hazard_count, static_cast<uint8_t>(0u));
        EXPECT_EQ(lst.platform_count, static_cast<uint8_t>(1u));
    }

    // 4. ContentMetadata::defaults() has all 12 curated stage names ("Obsidian Citadel" at Spire)
    {
        const ContentMetadata meta = ContentMetadata::defaults();
        EXPECT_EQ(meta.stage_names[static_cast<std::size_t>(StageId::Spire)], std::string("Obsidian Citadel"));
        EXPECT_EQ(meta.stage_names[static_cast<std::size_t>(StageId::StarshipCruiser)], std::string("Starship Cruiser"));
        EXPECT_EQ(meta.stage_names[static_cast<std::size_t>(StageId::NeonOverpass)], std::string("Neon Overpass"));
        EXPECT_EQ(meta.stage_names[static_cast<std::size_t>(StageId::CalderaForge)], std::string("Caldera Forge"));
        EXPECT_EQ(meta.stage_names[static_cast<std::size_t>(StageId::CascadeGorge)], std::string("Cascade Gorge"));
        EXPECT_EQ(meta.stage_names[static_cast<std::size_t>(StageId::Custom1)], std::string("Custom Stage 1"));
    }
}

EDGECASE_TEST(test_pass_5_3_review_fix_dormant_lava_crust_below_floor) {
    const SimRules rules = SimRules::defaults();
    const StageDef& caldera = rules.stage(StageId::CalderaForge);
    const float trench_floor_y = static_cast<float>(caldera.solids[1].top_y_left.raw) / static_cast<float>(kOneRaw);
    const float lava_hy0 = static_cast<float>(caldera.hazards[0].y_min.raw) / static_cast<float>(kOneRaw);

    float crust_cy = 0.0f;
    float crust_h = 0.0f;
    compute_dormant_lava_crust_box(lava_hy0, crust_cy, crust_h);
    EXPECT_TRUE(crust_h > 0.05f && crust_h <= 0.30f);
    // Top face of dormant cooled basalt crust must stay flush with trench_floor_y (never bury fighters!)
    const float crust_top = crust_cy + 0.5f * crust_h;
    EXPECT_TRUE(crust_top <= trench_floor_y + 0.02f);
    EXPECT_TRUE(crust_top >= trench_floor_y - 0.05f);
}

EDGECASE_TEST(test_pass54_content_io_siege_special_behavior_and_renderer_vfx_audio) {
    // 1. 12 default character names & AnimStyle::Siege + all 5 SpecialBehavior JSON round-trip + backward compat
    {
        const ContentMetadata meta = ContentMetadata::defaults();
        EXPECT_EQ(meta.character_names.size(), static_cast<std::size_t>(15u));
        EXPECT_EQ(meta.character_names[static_cast<std::size_t>(CharacterId::Quake)], std::string("Quake"));
        EXPECT_EQ(meta.character_names[static_cast<std::size_t>(CharacterId::Esper)], std::string("Esper"));
        EXPECT_EQ(meta.character_names[static_cast<std::size_t>(CharacterId::Civic)], std::string("Civic"));
        EXPECT_EQ(meta.character_names[static_cast<std::size_t>(CharacterId::Fluxo)], std::string("Fluxo"));
        EXPECT_EQ(meta.character_names[static_cast<std::size_t>(CharacterId::Custom1)], std::string("Custom 1"));
        EXPECT_EQ(meta.character_names[static_cast<std::size_t>(CharacterId::Custom6)], std::string("Custom 6"));

        CharacterDef ch = default_rules().character(CharacterId::Quake);
        ch.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior = SpecialBehavior::SeismicWave;
        ch.moves[static_cast<std::size_t>(MoveId::SideSpecial)].special_behavior = SpecialBehavior::ChargePunch;
        ch.moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior = SpecialBehavior::InhaleCopy;
        ch.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior = SpecialBehavior::Reflector;

        const std::string js = serialize_character_json("SiegeCustom", ch, 11);
        std::string out_name;
        CharacterDef out_ch{};
        int out_slot = -1;
        EXPECT_TRUE(deserialize_character_json(js, out_name, out_ch, out_slot));
        EXPECT_EQ(out_name, std::string("SiegeCustom"));
        EXPECT_EQ(out_slot, 11);
        EXPECT_EQ(out_ch.anim_style, AnimStyle::Siege);
        EXPECT_EQ(out_ch.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior, SpecialBehavior::SeismicWave);
        EXPECT_EQ(out_ch.moves[static_cast<std::size_t>(MoveId::SideSpecial)].special_behavior, SpecialBehavior::ChargePunch);
        EXPECT_EQ(out_ch.moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior, SpecialBehavior::InhaleCopy);
        EXPECT_EQ(out_ch.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior, SpecialBehavior::Reflector);

        // Legacy JSON missing "special_behavior" defaults cleanly to Standard
        const std::string legacy_char = R"({
            "version": 1,
            "kind": "character",
            "name": "LegacyFighter",
            "anim_style": "Balanced",
            "moves": {
                "NeutralSpecial": {
                    "total_frames": 30,
                    "spawns_projectile": true,
                    "projectile_spawn_frame": 10,
                    "proj_speed": 0.45,
                    "proj_lifetime": 60,
                    "hitboxes": []
                }
            }
        })";
        EXPECT_TRUE(deserialize_character_json(legacy_char, out_name, out_ch, out_slot));
        EXPECT_EQ(out_ch.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior, SpecialBehavior::Standard);
    }

    // 2. Renderer SiegeCrown silhouette & SpecialCharge slope-IK planted state
    {
        const FighterSilhouetteSpec siege = fighter_silhouette_for(AnimStyle::Siege);
        EXPECT_EQ(siege.accessory, HeadAccessory::SiegeCrown);
        EXPECT_TRUE(is_two_foot_planted_state(ActionState::SpecialCharge));
    }

    // 3. VFX & FeelAudio respond cleanly to ChargeReady, Reflect, CopyAcquire, ArmorHit, and SeismicSlam
    {
        const SimRules& rules = default_rules();
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Titan, CharacterId::Blitz, CharacterId::Zephyr,
            CharacterId::Quake, CharacterId::Base, CharacterId::Base,
        };
        const std::array<uint8_t, kMaxPlayers> cols = {0u, 1u, 2u, 3u, 4u, 5u};
        GameState prev = init_game_state(777u, 4u, roster, 3u, StageId::Arena, rules, false);
        GameState curr = prev;
        curr.frame = prev.frame + 1u;

        // Titan reaches 100 charge + tanks armor hit; Blitz triggers ReflectBurst; Zephyr triggers CopyBurst; Quake spawns SeismicWave
        prev.fighters[0].special_charge = 99u;
        curr.fighters[0].special_charge = 100u;
        curr.fighters[0].special_flags = kSpecialFlagArmorHit;
        curr.fighters[1].special_flags = kSpecialFlagReflectBurst;
        curr.fighters[2].special_flags = kSpecialFlagCopyBurst;
        curr.projectiles[0].active = 1u;
        curr.projectiles[0].owner = 3;
        curr.projectiles[0].facing = 1;
        curr.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        curr.projectiles[0].flags = make_proj_flags(CharacterId::Quake, kProjFlagSeismicWave);
        curr.projectiles[0].pos = Vec2{Fixed32::from_int(2), Fixed32::from_ratio(35, 100)};
        curr.projectiles[0].vel = Vec2{Fixed32::from_ratio(34, 100), Fixed32::zero()};

        VfxSystem vfx{};
        vfx.on_state_step(prev, curr, rules, cols);
        EXPECT_TRUE(vfx.active_ring_count() >= 3u);
        EXPECT_TRUE(vfx.active_particle_count() >= 10u);

        FeelAudio audio{};
        audio.on_state_step(prev, curr);
        EXPECT_TRUE(audio.last_triggered_count() >= 5u);

        // Explicitly mix stereo samples for all 4 new SoundCues and confirm non-zero audio
        FeelAudio cue_audio{};
        for (SoundCue cue : {SoundCue::ChargeReady, SoundCue::Reflect, SoundCue::CopyAcquire, SoundCue::SeismicSlam}) {
            cue_audio.trigger_cue(cue, 1.0f, 0.0f);
        }
        std::array<float, 512> stereo{};
        cue_audio.mix_stereo_frames(stereo.data(), stereo.size() / 2u);
        float peak = 0.0f;
        for (float s : stereo) {
            peak = std::max(peak, std::fabs(s));
        }
        EXPECT_TRUE(peak > 0.01f);
    }
}

EDGECASE_TEST(test_pass54_custom_slot_copy_guard_and_special_summary) {
    // 1. Review Focus #5: Custom-slot copy range targets Custom1..Custom6 (9..14) and NEVER overwrites Fluxo (8), Civic (7), Esper (6), or Quake (5)
    EXPECT_EQ(static_cast<int>(CharacterId::Quake), 5);
    EXPECT_EQ(static_cast<int>(CharacterId::Esper), 6);
    EXPECT_EQ(static_cast<int>(CharacterId::Civic), 7);
    EXPECT_EQ(static_cast<int>(CharacterId::Fluxo), 8);
    EXPECT_EQ(static_cast<int>(CharacterId::Custom1), 9);
    for (int sl = -2; sl < static_cast<int>(CharacterId::Custom1); ++sl) {
        EXPECT_TRUE(!is_valid_custom_character_copy_target(sl));
    }
    for (int sl = static_cast<int>(CharacterId::Custom1); sl < static_cast<int>(kCharacterCount); ++sl) {
        EXPECT_TRUE(is_valid_custom_character_copy_target(sl));
    }
    EXPECT_TRUE(!is_valid_custom_character_copy_target(static_cast<int>(kCharacterCount)));

    // 2. Data-driven fighter_special_summary reflects all signature specials & custom swaps
    const SimRules& rules = default_rules();
    const std::string sum_titan = fighter_special_summary(rules.character(CharacterId::Titan));
    const std::string sum_quake = fighter_special_summary(rules.character(CharacterId::Quake));
    const std::string sum_zephyr = fighter_special_summary(rules.character(CharacterId::Zephyr));
    const std::string sum_blitz = fighter_special_summary(rules.character(CharacterId::Blitz));
    const std::string sum_striker = fighter_special_summary(rules.character(CharacterId::Striker));
    const std::string sum_base = fighter_special_summary(rules.character(CharacterId::Base));

    EXPECT_TRUE(sum_titan.find("Windup") != std::string::npos);
    EXPECT_TRUE(sum_quake.find("Seismic") != std::string::npos);
    EXPECT_TRUE(sum_zephyr.find("Inhale") != std::string::npos);
    EXPECT_TRUE(sum_blitz.find("Reflector") != std::string::npos);
    EXPECT_TRUE(sum_striker.find("Melee") != std::string::npos);
    EXPECT_TRUE(sum_base.find("Projectile") != std::string::npos);

    // Custom fighter swapping NeutralSpecial to SeismicWave updates summary dynamically
    CharacterDef custom = rules.character(CharacterId::Base);
    custom.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior =
        SpecialBehavior::SeismicWave;
    EXPECT_TRUE(fighter_special_summary(custom).find("Seismic") != std::string::npos);
}

EDGECASE_TEST(test_pass54_review_fixes_hud_copy_badge_armor_vfx_and_summary_width) {
    // 1. Important #1: HUD COPY badge floats cleanly above the card top (never collides with damage % at card_y+26 or bleeds past card_w)
    for (bool compact : {false, true}) {
        const float card_x = 120.0f;
        const float card_y = 600.0f;
        const float card_w = compact ? 110.0f : 174.0f;
        const HudCopyBadgeRect r = compute_hud_copy_badge_rect(card_x, card_y, card_w, compact);
        EXPECT_TRUE(r.y1 <= card_y - 2.0f);       // Strictly above card top -> zero overlap with damage %
        EXPECT_TRUE(r.x0 >= card_x);
        EXPECT_TRUE(r.x1 <= card_x + card_w);     // Never bleeds into adjacent 6P card
        EXPECT_TRUE((r.y1 - r.y0) >= 14.0f);
    }

    // 2. Important #3: Titan absorbing a poke on armor (kSpecialFlagArmorHit + hitlag jump + release_charge==100)
    //    must emit ONLY the armor-clang ring (1 ring), NOT the false attacker-landed dual blast rings (3 rings!)
    {
        const SimRules& rules = default_rules();
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Titan, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        const std::array<uint8_t, kMaxPlayers> cols = {0u, 1u, 2u, 3u, 4u, 5u};
        GameState prev = init_game_state(5491u, 2u, roster, 3u, StageId::Arena, rules, false);
        prev.fighters[0].action_state = ActionState::Attack;
        prev.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        prev.fighters[0].release_charge = 100u;
        prev.fighters[0].special_flags = kSpecialFlagArmor;
        prev.fighters[0].hitlag_frames = 0u;

        GameState curr = prev;
        curr.frame = prev.frame + 1u;
        curr.fighters[0].damage = Fixed32::from_int(2);  // 50% of 4% Jab
        curr.fighters[0].hitlag_frames = 3u;
        curr.fighters[0].special_flags = static_cast<uint8_t>(kSpecialFlagArmor | kSpecialFlagArmorHit);

        VfxSystem vfx{};
        vfx.on_state_step(prev, curr, rules, cols);
        // Hit impact (damage > prev.damage) spawns 1 light ring + ArmorHit spawns 1 clang ring = 2 rings max.
        // Without fix, false high-charge attacker burst added 2 extra rings (total 4 rings!).
        EXPECT_EQ(vfx.active_ring_count(), static_cast<std::size_t>(2u));
    }

    // 3. Important #4: All built-in fighter_special_summary strings stay concise (<= 36 chars) for 3-col 6P cards
    const SimRules& rules = default_rules();
    for (CharacterId cid : {CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
                            CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake}) {
        const std::string s = fighter_special_summary(rules.character(cid));
        EXPECT_TRUE(!s.empty() && s.size() <= 36u);
    }
}

EDGECASE_TEST(test_pass61_fighter_mesh_kits_valid_normals_and_bounds) {
    // 1. Geodesic icosphere (subdivisions=1) has exact 80 flat-shaded triangles (240 verts) on unit sphere
    const std::vector<MeshVertex> ico = build_geodesic_icosphere_mesh(1);
    EXPECT_EQ(ico.size(), static_cast<std::size_t>(240u));
    for (std::size_t i = 0u; i < ico.size(); i += 3u) {
        float cx = 0.0f, cy = 0.0f, cz = 0.0f;
        for (std::size_t k = 0u; k < 3u; ++k) {
            const MeshVertex& v = ico[i + k];
            EXPECT_TRUE(std::isfinite(v.px) && std::isfinite(v.py) && std::isfinite(v.pz));
            EXPECT_TRUE(std::isfinite(v.nx) && std::isfinite(v.ny) && std::isfinite(v.nz));
            const float r = std::sqrt(v.px * v.px + v.py * v.py + v.pz * v.pz);
            EXPECT_TRUE(r >= 0.99f && r <= 1.01f);
            const float nl = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
            EXPECT_TRUE(std::fabs(nl - 1.0f) < 1e-3f);
            cx += v.px;
            cy += v.py;
            cz += v.pz;
        }
        // Outward face normal check
        const float outward = (cx / 3.0f) * ico[i].nx + (cy / 3.0f) * ico[i].ny + (cz / 3.0f) * ico[i].nz;
        EXPECT_TRUE(outward > 0.5f);
    }

    auto validate_submesh_list = [](const std::vector<SculptedSubMesh>& parts,
                                    bool& seen_obs, bool& seen_acc, bool& seen_em) {
        for (const SculptedSubMesh& sm : parts) {
            EXPECT_TRUE(sm.vertices.size() >= 12u);
            EXPECT_EQ(sm.vertices.size() % 3u, static_cast<std::size_t>(0u));
            if (sm.role == ArmorMaterialRole::Obsidian) seen_obs = true;
            if (sm.role == ArmorMaterialRole::Accent) seen_acc = true;
            if (sm.role == ArmorMaterialRole::Emissive) seen_em = true;
            for (const MeshVertex& v : sm.vertices) {
                EXPECT_TRUE(std::isfinite(v.px) && std::isfinite(v.py) && std::isfinite(v.pz));
                EXPECT_TRUE(std::isfinite(v.nx) && std::isfinite(v.ny) && std::isfinite(v.nz));
                const float nl = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
                EXPECT_TRUE(std::fabs(nl - 1.0f) < 1e-3f);
            }
        }
    };

    const std::array<AnimStyle, 6> styles = {
        AnimStyle::Balanced, AnimStyle::Rushdown, AnimStyle::Spacie,
        AnimStyle::Floaty,   AnimStyle::Heavy,    AnimStyle::Siege,
    };

    float balanced_pauldron_width = 0.0f;
    float siege_pauldron_width = 0.0f;

    for (AnimStyle st : styles) {
        const ArchetypeMeshKitData kit = build_archetype_mesh_kit(st);
        bool seen_obs = false, seen_acc = false, seen_em = false;

        EXPECT_TRUE(!kit.head.empty() || st == AnimStyle::Floaty);
        EXPECT_TRUE(!kit.chest.empty());
        EXPECT_TRUE(!kit.forearm.empty());
        EXPECT_TRUE(!kit.hand.empty());
        EXPECT_TRUE(!kit.shin.empty());
        EXPECT_TRUE(!kit.foot.empty());
        if (st != AnimStyle::Floaty) {
            EXPECT_TRUE(!kit.pelvis.empty());
            EXPECT_TRUE(!kit.pauldron_l.empty());
            EXPECT_TRUE(!kit.pauldron_r.empty());
        }

        validate_submesh_list(kit.head, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.head_accessory, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.chest, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.back_gear, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.pelvis, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.tail, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.pauldron_l, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.pauldron_r, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.upper_arm, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.forearm, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.hand, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.thigh, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.knee_guard, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.shin, seen_obs, seen_acc, seen_em);
        validate_submesh_list(kit.foot, seen_obs, seen_acc, seen_em);

        EXPECT_TRUE(seen_obs);
        EXPECT_TRUE(seen_acc);
        EXPECT_TRUE(seen_em);

        // Archetype-specific Brutalist Prism silhouette checks
        if (st == AnimStyle::Spacie) {
            // Blitz jagged lightning-bolt tail extending rearward (px < -0.35) with Emissive part
            EXPECT_TRUE(!kit.tail.empty());
            float min_tail_x = 1e9f;
            bool tail_emissive = false;
            for (const auto& sm : kit.tail) {
                if (sm.role == ArmorMaterialRole::Emissive) tail_emissive = true;
                for (const auto& v : sm.vertices) min_tail_x = std::min(min_tail_x, v.px);
            }
            EXPECT_TRUE(min_tail_x < -0.35f);
            EXPECT_TRUE(tail_emissive);
        } else if (st == AnimStyle::Floaty) {
            // Zephyr 80-tri geodesic icosphere chest + rear hover-vent back_gear (px < -0.25)
            bool has_ico = false;
            for (const auto& sm : kit.chest) {
                if (sm.vertices.size() == 240u) has_ico = true;
            }
            EXPECT_TRUE(has_ico);
            EXPECT_TRUE(!kit.back_gear.empty());
            float min_back_x = 1e9f;
            for (const auto& sm : kit.back_gear) {
                for (const auto& v : sm.vertices) min_back_x = std::min(min_back_x, v.px);
            }
            EXPECT_TRUE(min_back_x < -0.25f);
        } else if (st == AnimStyle::Heavy) {
            // Titan twin dorsal pylons reaching py > 0.25 + asymmetric horns (right peak > left peak)
            EXPECT_TRUE(!kit.back_gear.empty());
            float max_pylon_y = -1e9f;
            for (const auto& sm : kit.back_gear) {
                for (const auto& v : sm.vertices) max_pylon_y = std::max(max_pylon_y, v.py);
            }
            EXPECT_TRUE(max_pylon_y > 0.25f);
            float left_horn_max_y = -1e9f;
            float right_horn_max_y = -1e9f;
            for (const auto& sm : kit.head_accessory) {
                for (const auto& v : sm.vertices) {
                    if (v.pz < -0.05f) left_horn_max_y = std::max(left_horn_max_y, v.py);
                    if (v.pz > 0.05f) right_horn_max_y = std::max(right_horn_max_y, v.py);
                }
            }
            EXPECT_TRUE(right_horn_max_y > left_horn_max_y + 0.03f);
        } else if (st == AnimStyle::Rushdown) {
            // Striker popped collar + asymmetric diagonal jacket lapel in chest
            EXPECT_TRUE(kit.chest.size() >= 3u);
        }

        auto measure_z_span = [](const std::vector<SculptedSubMesh>& parts) {
            float mn = 1e9f, mx = -1e9f;
            for (const auto& sm : parts) {
                for (const auto& v : sm.vertices) {
                    mn = std::min(mn, v.pz);
                    mx = std::max(mx, v.pz);
                }
            }
            return (mx > mn) ? (mx - mn) : 0.0f;
        };
        if (st == AnimStyle::Balanced) balanced_pauldron_width = measure_z_span(kit.pauldron_r);
        if (st == AnimStyle::Siege) siege_pauldron_width = measure_z_span(kit.pauldron_r);
    }
    EXPECT_TRUE(siege_pauldron_width > balanced_pauldron_width * 1.45f);

    // Copied headgear for Zephyr (for_round_core=true) clears crown cleanly (all py >= -0.02)
    for (AnimStyle copied : {AnimStyle::Balanced, AnimStyle::Rushdown, AnimStyle::Spacie,
                             AnimStyle::Heavy, AnimStyle::Siege}) {
        const std::vector<SculptedSubMesh> gear = build_copied_headgear_meshes(copied, true);
        EXPECT_TRUE(!gear.empty());
        bool so = false, sa = false, se = false;
        validate_submesh_list(gear, so, sa, se);
        for (const auto& sm : gear) {
            for (const auto& v : sm.vertices) {
                EXPECT_TRUE(v.py >= -0.02f);
            }
        }
    }
}

EDGECASE_TEST(test_pass61_drop_shadow_projection_slopes_platforms_and_abyss) {
    const SimRules& rules = default_rules();
    const StageDef& arena = rules.stage(StageId::Arena);

    // 1. Grounded on flat Arena floor -> valid, y=0, slope=0, strong alpha
    const FighterDropShadow s_ground = compute_fighter_drop_shadow(arena, 0.0f, 0.0f, 0.44f, 0.36f);
    EXPECT_TRUE(s_ground.valid);
    EXPECT_TRUE(std::fabs(s_ground.world_y) < 1e-3f);
    EXPECT_TRUE(std::fabs(s_ground.slope_angle_rad) < 1e-3f);
    EXPECT_TRUE(s_ground.alpha > 0.50f);

    // 2. Airborne above a pass-through platform -> projects onto platform, not main floor
    EXPECT_TRUE(arena.platform_count >= 1u);
    const PlatformDef& pl = arena.platforms[0];
    const float pl_mid_x = 0.5f * (static_cast<float>(pl.x_min.raw) / 65536.0f +
                                   static_cast<float>(pl.x_max.raw) / 65536.0f);
    const float pl_y = static_cast<float>(pl.y.raw) / 65536.0f;
    const FighterDropShadow s_above_pl = compute_fighter_drop_shadow(arena, pl_mid_x, pl_y + 1.5f, 0.44f, 0.36f);
    EXPECT_TRUE(s_above_pl.valid);
    EXPECT_TRUE(std::fabs(s_above_pl.world_y - pl_y) < 0.05f);
    EXPECT_TRUE(s_above_pl.radius_x < s_ground.radius_x);
    EXPECT_TRUE(s_above_pl.alpha < s_ground.alpha);

    // 3. Airborne below that platform -> projects onto main floor below
    const FighterDropShadow s_below_pl = compute_fighter_drop_shadow(arena, pl_mid_x, pl_y - 0.8f, 0.44f, 0.36f);
    EXPECT_TRUE(s_below_pl.valid);
    EXPECT_TRUE(std::fabs(s_below_pl.world_y) < 0.05f);

    // 4. Sloped stage block -> valid with non-zero slope angle matching incline sign
    const StageDef& cruiser = rules.stage(StageId::StarshipCruiser);
    bool found_slope = false;
    const uint8_t sc = effective_solid_count(cruiser);
    for (uint8_t si = 0u; si < sc; ++si) {
        const SolidBlockDef blk = effective_solid(cruiser, si);
        if (blk.top_y_left != blk.top_y_right) {
            const float x0 = static_cast<float>(blk.x_min.raw) / 65536.0f;
            const float x1 = static_cast<float>(blk.x_max.raw) / 65536.0f;
            const float tl = static_cast<float>(blk.top_y_left.raw) / 65536.0f;
            const float tr = static_cast<float>(blk.top_y_right.raw) / 65536.0f;
            const float mx = 0.5f * (x0 + x1);
            const float my = 0.5f * (tl + tr);
            const FighterDropShadow s_slope = compute_fighter_drop_shadow(cruiser, mx, my + 0.5f, 0.44f, 0.36f);
            EXPECT_TRUE(s_slope.valid);
            EXPECT_TRUE(std::fabs(s_slope.slope_angle_rad) > 0.05f);
            EXPECT_TRUE((tr > tl) ? (s_slope.slope_angle_rad > 0.0f) : (s_slope.slope_angle_rad < 0.0f));
            found_slope = true;
            break;
        }
    }
    EXPECT_TRUE(found_slope);

    // 5. High altitude (> 9u above highest surface) or offstage over abyss -> valid == false
    const StageDef& flat_grid = rules.stage(StageId::FinalGrid);
    const FighterDropShadow s_high_grid = compute_fighter_drop_shadow(flat_grid, 0.0f, 12.0f, 0.44f, 0.36f);
    EXPECT_TRUE(!s_high_grid.valid);
    const FighterDropShadow s_high_arena = compute_fighter_drop_shadow(arena, 0.0f, 17.5f, 0.44f, 0.36f);
    EXPECT_TRUE(!s_high_arena.valid);
    const FighterDropShadow s_abyss = compute_fighter_drop_shadow(arena, -24.0f, 1.0f, 0.44f, 0.36f);
    EXPECT_TRUE(!s_abyss.valid);
}

EDGECASE_TEST(test_pass61_bloom_fbo_dims_and_stage_lighting_valid) {
    // 1. Zero/minimized viewport FBO safety
    EXPECT_TRUE(!compute_bloom_fbo_dims(0, 720).valid);
    EXPECT_TRUE(!compute_bloom_fbo_dims(1280, 0).valid);
    EXPECT_TRUE(!compute_bloom_fbo_dims(-10, 720).valid);

    const BloomFboDims tiny = compute_bloom_fbo_dims(1, 1);
    EXPECT_TRUE(tiny.valid);
    EXPECT_EQ(tiny.full_w, 1);
    EXPECT_EQ(tiny.full_h, 1);
    EXPECT_EQ(tiny.half_w, 1);
    EXPECT_EQ(tiny.half_h, 1);

    const BloomFboDims hd = compute_bloom_fbo_dims(1280, 720);
    EXPECT_TRUE(hd.valid);
    EXPECT_EQ(hd.full_w, 1280);
    EXPECT_EQ(hd.full_h, 720);
    EXPECT_EQ(hd.half_w, 640);
    EXPECT_EQ(hd.half_h, 360);

    // 2. Every stage theme has unit-length key_light_dir and bounded positive key/bounce colors
    for (std::size_t s = 0u; s < kStageCount; ++s) {
        const StageVisualTheme t = stage_visual_theme_for(static_cast<StageId>(s));
        const float len = std::sqrt(
            t.key_light_dir[0] * t.key_light_dir[0] +
            t.key_light_dir[1] * t.key_light_dir[1] +
            t.key_light_dir[2] * t.key_light_dir[2]);
        EXPECT_TRUE(std::fabs(len - 1.0f) < 1e-3f);
        for (int c = 0; c < 3; ++c) {
            EXPECT_TRUE(t.key_light_color[c] >= 0.5f && t.key_light_color[c] <= 1.25f);
            EXPECT_TRUE(t.bounce_color[c] >= 0.0f && t.bounce_color[c] <= 0.70f);
        }
    }
}

EDGECASE_TEST(test_pass61_lethal_hit_zoom_impulse_and_camera_recovery) {
    const SimRules& rules = default_rules();
    const StageDef& stage = rules.stage(StageId::Arena);

    auto make_base_state = [&]() {
        GameState st{};
        st.frame = 100u;
        st.stage.stage_id = static_cast<uint8_t>(StageId::Arena);
        st.fighters[0].active = 1u;
        st.fighters[0].stocks = 3u;
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].action_state = ActionState::Attack;
        st.fighters[1].active = 1u;
        st.fighters[1].stocks = 3u;
        st.fighters[1].pos = Vec2{Fixed32::from_int(2), Fixed32::zero()};
        st.fighters[1].action_state = ActionState::Idle;
        return st;
    };

    // 1. Light jab -> NOT lethal zoom
    {
        GameState prev = make_base_state();
        GameState curr = prev;
        curr.frame = 101u;
        curr.fighters[1].action_state = ActionState::Hitlag;
        curr.fighters[1].hitlag_frames = 4u;
        curr.fighters[1].hitstun_frames = 12u;
        curr.fighters[1].damage = Fixed32::from_int(4);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(25, 100), Fixed32::from_ratio(20, 100)};
        const LethalZoomImpulse imp = compute_lethal_hit_impulse(prev, curr, rules);
        EXPECT_TRUE(!imp.triggered);
    }

    // 2. Attacker entering melee hitlag (hitstun_frames == 0, damage unchanged) -> NOT lethal zoom
    {
        GameState prev = make_base_state();
        GameState curr = prev;
        curr.frame = 101u;
        curr.fighters[0].action_state = ActionState::Hitlag;
        curr.fighters[0].hitlag_frames = 8u;
        curr.fighters[0].hitstun_frames = 0u;
        curr.fighters[0].knockback_vel = Vec2{Fixed32::from_ratio(140, 100), Fixed32::from_ratio(30, 100)};
        const LethalZoomImpulse imp = compute_lethal_hit_impulse(prev, curr, rules);
        EXPECT_TRUE(!imp.triggered);
    }

    // 3. Heavy armor hit (damage increases, hitlag increases, hitstun_frames == 0) -> NOT lethal zoom
    {
        GameState prev = make_base_state();
        GameState curr = prev;
        curr.frame = 101u;
        curr.fighters[1].action_state = ActionState::Attack;
        curr.fighters[1].hitlag_frames = 6u;
        curr.fighters[1].hitstun_frames = 0u;
        curr.fighters[1].damage = Fixed32::from_int(14);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(130, 100), Fixed32::from_ratio(20, 100)};
        const LethalZoomImpulse imp = compute_lethal_hit_impulse(prev, curr, rules);
        EXPECT_TRUE(!imp.triggered);
    }

    // 4. Fresh heavy launch (Hitlag + hitstun > 0 + damage up + kb >= 1.10) -> triggers ONCE!
    GameState heavy_curr = make_base_state();
    {
        GameState prev = make_base_state();
        heavy_curr = prev;
        heavy_curr.frame = 101u;
        heavy_curr.fighters[1].action_state = ActionState::Hitlag;
        heavy_curr.fighters[1].hitlag_frames = 10u;
        heavy_curr.fighters[1].hitstun_frames = 42u;
        heavy_curr.fighters[1].damage = Fixed32::from_int(22);
        heavy_curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(115, 100), Fixed32::from_ratio(40, 100)};
        const LethalZoomImpulse imp = compute_lethal_hit_impulse(prev, heavy_curr, rules);
        EXPECT_TRUE(imp.triggered);
        EXPECT_TRUE(imp.strength >= 0.65f && imp.strength <= 1.0f);
        EXPECT_EQ(static_cast<int>(imp.victim_slot), 1);

        // 5. Subsequent flight frame -> must NOT re-trigger!
        GameState fly = heavy_curr;
        fly.frame = 102u;
        fly.fighters[1].action_state = ActionState::Hitstun;
        fly.fighters[1].hitlag_frames = 0u;
        fly.fighters[1].hitstun_frames = 41u;
        const LethalZoomImpulse imp_fly = compute_lethal_hit_impulse(heavy_curr, fly, rules);
        EXPECT_TRUE(!imp_fly.triggered);
    }

    // 6. Final-stock lethal blast trajectory (stocks == 1, kb >= 0.80 crossing blast zone within 24f)
    {
        GameState prev = make_base_state();
        prev.fighters[1].stocks = 1u;
        prev.fighters[1].pos = Vec2{Fixed32::from_int(18), Fixed32::from_int(2)};
        GameState curr = prev;
        curr.frame = 101u;
        curr.fighters[1].action_state = ActionState::Hitlag;
        curr.fighters[1].hitlag_frames = 9u;
        curr.fighters[1].hitstun_frames = 36u;
        curr.fighters[1].damage = Fixed32::from_int(12);
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(90, 100), Fixed32::from_ratio(15, 100)};
        const LethalZoomImpulse imp = compute_lethal_hit_impulse(prev, curr, rules);
        EXPECT_TRUE(imp.triggered);
        EXPECT_TRUE(std::fabs(imp.strength - 1.0f) < 1e-3f);
    }

    // 7. ArenaCamera zoom envelope pulls eye.z closer, recovers smoothly, and respects orbit/manual locks
    {
        GameState st = make_base_state();
        ArenaCamera cam{};
        cam.update(st, stage, 0.0f);
        for (int k = 0; k < 40; ++k) {
            cam.update(st, stage, 1.0f / 60.0f);
        }
        const float base_z = cam.eye().z;
        EXPECT_TRUE(!cam.is_lethal_zoom_active());

        cam.trigger_lethal_zoom(Vec3f{2.0f, 1.0f, 0.0f}, 1.0f);
        EXPECT_TRUE(cam.is_lethal_zoom_active());
        cam.update(st, stage, 0.05f);
        const float zoomed_z = cam.eye().z;
        EXPECT_TRUE(zoomed_z < base_z - 1.0f);

        for (int k = 0; k < 30; ++k) {
            cam.update(st, stage, 0.02f);
        }
        EXPECT_TRUE(!cam.is_lethal_zoom_active());
        EXPECT_TRUE(std::fabs(cam.eye().z - base_z) < 0.35f);

        // Orbit mode & manual lock ignore zoom
        CameraConfig orb{};
        orb.orbit_mode = true;
        orb.orbit_distance = 6.0f;
        cam.set_config(orb);
        cam.update(st, stage, 0.016f);
        const Vec3f orb_eye = cam.eye();
        cam.trigger_lethal_zoom(Vec3f{2.0f, 1.0f, 0.0f}, 1.0f);
        cam.update(st, stage, 0.05f);
        EXPECT_TRUE(std::fabs(cam.eye().z - orb_eye.z) < 1e-4f);
        cam.clear_lethal_zoom();
        EXPECT_TRUE(!cam.is_lethal_zoom_active());
    }

    // 8. VfxSystem emits high-intensity lethal burst ring + streak particles on lethal trigger
    {
        VfxSystem vfx_light{};
        GameState prev = make_base_state();
        GameState light_curr = prev;
        light_curr.frame = 101u;
        light_curr.fighters[1].action_state = ActionState::Hitlag;
        light_curr.fighters[1].hitlag_frames = 4u;
        light_curr.fighters[1].hitstun_frames = 12u;
        light_curr.fighters[1].damage = Fixed32::from_int(5);
        light_curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(25, 100), Fixed32::from_ratio(20, 100)};
        vfx_light.on_state_step(prev, light_curr, rules, {0u, 1u, 2u, 3u, 4u, 5u});

        VfxSystem vfx_lethal{};
        vfx_lethal.on_state_step(prev, heavy_curr, rules, {0u, 1u, 2u, 3u, 4u, 5u});

        std::size_t light_particles = 0u, lethal_particles = 0u;
        std::size_t light_rings = 0u, lethal_rings = 0u;
        for (const auto& p : vfx_light.particles()) { if (p.active) ++light_particles; }
        for (const auto& p : vfx_lethal.particles()) { if (p.active) ++lethal_particles; }
        for (const auto& r : vfx_light.rings()) { if (r.active) ++light_rings; }
        for (const auto& r : vfx_lethal.rings()) { if (r.active) ++lethal_rings; }
        EXPECT_TRUE(lethal_particles >= light_particles + 8u);
        EXPECT_TRUE(lethal_rings > light_rings);
    }
}

EDGECASE_TEST(test_pass61_review_fixes_bloom_retry_latch_and_infinite_stock_zoom) {
    // 1. Bloom FBO failure latch prevents unbounded per-frame GPU allocation retry churn
    EXPECT_TRUE(should_attempt_bloom_fbo_alloc(1280, 720, 0, 0));
    EXPECT_TRUE(!should_attempt_bloom_fbo_alloc(1280, 720, 1280, 720));
    EXPECT_TRUE(should_attempt_bloom_fbo_alloc(1920, 1080, 1280, 720));
    EXPECT_TRUE(!should_attempt_bloom_fbo_alloc(0, 720, 0, 0));
    EXPECT_TRUE(!should_attempt_bloom_fbo_alloc(1280, 0, 0, 0));

    // 2. Infinite-stock Training mode (stocks == 0u) must NOT misfire the final-stock lethal zoom branch
    const SimRules& rules = default_rules();
    GameState prev{};
    prev.frame = 200u;
    prev.stage.stage_id = static_cast<uint8_t>(StageId::Arena);
    prev.fighters[0].active = 1u;
    prev.fighters[0].stocks = 0u;
    prev.fighters[1].active = 1u;
    prev.fighters[1].stocks = 0u;  // Infinite stocks!
    prev.fighters[1].pos = Vec2{Fixed32::from_int(18), Fixed32::from_int(2)};

    GameState curr_mod = prev;
    curr_mod.frame = 201u;
    curr_mod.fighters[1].action_state = ActionState::Hitlag;
    curr_mod.fighters[1].hitlag_frames = 8u;
    curr_mod.fighters[1].hitstun_frames = 30u;
    curr_mod.fighters[1].damage = Fixed32::from_int(12);
    curr_mod.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(95, 100), Fixed32::from_ratio(10, 100)};
    const LethalZoomImpulse inf_mod = compute_lethal_hit_impulse(prev, curr_mod, rules);
    EXPECT_TRUE(!inf_mod.triggered);

    // True heavy launch (kb >= 1.10) still triggers even in infinite-stock mode
    GameState curr_heavy = curr_mod;
    curr_heavy.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(135, 100), Fixed32::from_ratio(20, 100)};
    const LethalZoomImpulse inf_heavy = compute_lethal_hit_impulse(prev, curr_heavy, rules);
    EXPECT_TRUE(inf_heavy.triggered);

    // True final stock (stocks == 1u) still triggers full-strength zoom on moderate blast trajectory
    prev.fighters[1].stocks = 1u;
    curr_mod.fighters[1].stocks = 1u;
    const LethalZoomImpulse last_stock = compute_lethal_hit_impulse(prev, curr_mod, rules);
    EXPECT_TRUE(last_stock.triggered);
    EXPECT_TRUE(std::fabs(last_stock.strength - 1.0f) < 1e-3f);
}

EDGECASE_TEST(test_pass62_vfx_audio_and_rumble_for_special_bursts) {
    auto rules = std::make_unique<SimRules>(default_rules());
    const std::array<uint8_t, kMaxPlayers> cols = {0u, 1u, 2u, 3u, 4u, 5u};
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
        CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake,
    };

    // 1. VfxSystem emits distinct rings & sparks on kSpecialFlagSpecialBurst across all 6 fighters
    {
        GameState prev = init_game_state(6260u, 6u, roster, 3u, StageId::Arena, *rules, false);
        GameState curr = prev;
        curr.frame = prev.frame + 1u;
        const MoveId burst_moves[6] = {
            MoveId::DownSpecial, MoveId::UpSpecial, MoveId::UpSpecial,
            MoveId::DownSpecial, MoveId::DownSpecial, MoveId::DownSpecial,
        };
        const uint8_t burst_phases[6] = {1u, 1u, 1u, 2u, 0u, 0u};
        for (std::size_t i = 0u; i < 6u; ++i) {
            curr.fighters[i].action_state = ActionState::Attack;
            curr.fighters[i].active_move_id = static_cast<uint16_t>(burst_moves[i]);
            curr.fighters[i].special_phase = burst_phases[i];
            curr.fighters[i].state_frame = (i == 2u) ? 20u : 1u;
            curr.fighters[i].special_flags = kSpecialFlagSpecialBurst;
        }
        // Plus active CrescentWave projectile flight trail
        curr.projectiles[0].active = 1u;
        curr.projectiles[0].owner = 3;
        curr.projectiles[0].facing = 1;
        curr.projectiles[0].move_id = static_cast<uint16_t>(MoveId::UpSpecial);
        curr.projectiles[0].flags = make_proj_flags(CharacterId::Zephyr, kProjFlagCrescentWave);
        curr.projectiles[0].pos = Vec2{Fixed32::from_int(2), Fixed32::from_ratio(35, 100)};
        curr.projectiles[0].vel = Vec2{Fixed32::from_ratio(48, 100), Fixed32::zero()};

        VfxSystem vfx{};
        vfx.on_state_step(prev, curr, *rules, cols);
        EXPECT_TRUE(vfx.active_ring_count() >= 6u);
        EXPECT_TRUE(vfx.active_particle_count() >= 24u);
    }

    // 2. All 5 new procedural SoundCues synthesize finite bounded stereo audio, and on_state_step uses SimRules
    {
        FeelAudio cue_audio{};
        for (SoundCue cue : {
                 SoundCue::CounterTrigger,
                 SoundCue::GrappleBlast,
                 SoundCue::ThrusterIgnite,
                 SoundCue::MonolithSlam,
                 SoundCue::CitadelShock,
             }) {
            cue_audio.trigger_cue(cue, 1.0f, 0.0f);
        }
        std::array<float, 512> stereo{};
        cue_audio.mix_stereo_frames(stereo.data(), stereo.size() / 2u);
        float peak = 0.0f;
        for (float s : stereo) {
            EXPECT_TRUE(std::isfinite(s) && std::fabs(s) <= 1.0f);
            peak = std::max(peak, std::fabs(s));
        }
        EXPECT_TRUE(peak > 0.02f);

        // Custom1 assigned CounterRiposte triggers audio via FeelAudio::on_state_step(prev, curr, rules)
        rules->characters[static_cast<std::size_t>(CharacterId::Custom1)] = rules->character(CharacterId::Blitz);
        rules->characters[static_cast<std::size_t>(CharacterId::Custom1)]
            .moves[static_cast<std::size_t>(MoveId::DownSpecial)]
            .special_behavior = SpecialBehavior::CounterRiposte;
        const std::array<CharacterId, kMaxPlayers> c_roster = {
            CharacterId::Custom1, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState p2 = init_game_state(6261u, 2u, c_roster, 3u, StageId::Arena, *rules, false);
        GameState c2 = p2;
        c2.frame = p2.frame + 1u;
        c2.fighters[0].action_state = ActionState::Attack;
        c2.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        c2.fighters[0].special_phase = 1u;
        c2.fighters[0].special_flags = kSpecialFlagSpecialBurst;
        FeelAudio step_audio{};
        step_audio.on_state_step(p2, c2, *rules);
        EXPECT_TRUE(step_audio.last_triggered_count() >= 1u);
    }

    // 3. compute_rumble_pulses fires crisp rumble on kSpecialFlagSpecialBurst & respects OnlineMatch slot filter
    {
        GameState p3 = init_game_state(6262u, 2u, roster, 3u, StageId::Arena, *rules, false);
        GameState c3 = p3;
        c3.frame = p3.frame + 1u;
        c3.fighters[1].action_state = ActionState::Attack;
        c3.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
        c3.fighters[1].special_phase = 1u;
        c3.fighters[1].special_flags = kSpecialFlagSpecialBurst;

        const RumbleFrameEvents local_ev =
            compute_rumble_pulses(p3, c3, *rules, SessionMode::LocalVersus, 0u, true);
        EXPECT_TRUE(local_ev.pulses[1].duration_ms > 0u);
        EXPECT_EQ(local_ev.pulses[0].duration_ms, 0u);

        const RumbleFrameEvents online_ev =
            compute_rumble_pulses(p3, c3, *rules, SessionMode::OnlineMatch, 0u, true);
        EXPECT_EQ(online_ev.pulses[1].duration_ms, 0u);
    }
}

EDGECASE_TEST(test_pass62_content_io_special_behaviors_and_css_summaries) {
    // 1. All 16 SpecialBehavior values have unique non-empty names and round-trip cleanly through JSON
    std::vector<std::string> seen_names;
    const SimRules& rules = default_rules();
    for (uint8_t v = 0u; v < static_cast<uint8_t>(kSpecialBehaviorCount); ++v) {
        const auto sb = static_cast<SpecialBehavior>(v);
        const std::string name = special_behavior_name(sb);
        EXPECT_TRUE(!name.empty());
        for (const std::string& prev_n : seen_names) {
            EXPECT_TRUE(prev_n != name);
        }
        seen_names.push_back(name);

        CharacterDef ch = rules.character(CharacterId::Base);
        ch.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior = sb;
        const std::string json = serialize_character_json("SpecRT", ch, 6);
        std::string out_name;
        CharacterDef out_ch{};
        int out_slot = -1;
        EXPECT_TRUE(deserialize_character_json(json, out_name, out_ch, out_slot));
        EXPECT_EQ(out_ch.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior, sb);
    }

    // Unknown special_behavior string falls back safely to Standard without crashing
    {
        CharacterDef ch = rules.character(CharacterId::Base);
        std::string bad_json = serialize_character_json("UnknownSpec", ch, 6);
        const std::size_t pos = bad_json.find("\"CounterRiposte\"");
        EXPECT_TRUE(pos != std::string::npos);
        bad_json.replace(pos, std::string("\"CounterRiposte\"").size(), "\"FutureMysteryBehavior\"");
        std::string out_name;
        CharacterDef out_ch{};
        int out_slot = -1;
        EXPECT_TRUE(deserialize_character_json(bad_json, out_name, out_ch, out_slot));
        EXPECT_EQ(
            out_ch.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior,
            SpecialBehavior::Standard);
    }

    // 2. Concise multi-special CSS summaries cover NeutralB, UpB, and DownB (all <= 36 chars for 6P cards)
    const std::string s_base = fighter_special_summary(rules.character(CharacterId::Base));
    const std::string s_striker = fighter_special_summary(rules.character(CharacterId::Striker));
    const std::string s_blitz = fighter_special_summary(rules.character(CharacterId::Blitz));
    const std::string s_zephyr = fighter_special_summary(rules.character(CharacterId::Zephyr));
    const std::string s_titan = fighter_special_summary(rules.character(CharacterId::Titan));
    const std::string s_quake = fighter_special_summary(rules.character(CharacterId::Quake));

    EXPECT_TRUE(s_base.find("Counter") != std::string::npos);
    EXPECT_TRUE(s_striker.find("Grapple") != std::string::npos);
    EXPECT_TRUE(s_blitz.find("Thruster") != std::string::npos);
    EXPECT_TRUE(s_zephyr.find("Monolith") != std::string::npos);
    EXPECT_TRUE(s_titan.find("Lariat") != std::string::npos);
    EXPECT_TRUE(s_quake.find("Citadel") != std::string::npos);

    for (const std::string& s : {s_base, s_striker, s_blitz, s_zephyr, s_titan, s_quake}) {
        EXPECT_TRUE(!s.empty() && s.size() <= 36u);
    }

    // Custom fighter swapping UpSpecial to AimableDashRise and DownSpecial to CounterRiposte updates dynamically
    CharacterDef custom = rules.character(CharacterId::Base);
    custom.moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior = SpecialBehavior::AimableDashRise;
    custom.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior = SpecialBehavior::CounterRiposte;
    const std::string s_custom = fighter_special_summary(custom);
    EXPECT_TRUE(s_custom.find("Thruster") != std::string::npos);
    EXPECT_TRUE(s_custom.find("Counter") != std::string::npos);
}

EDGECASE_TEST(test_pass62_review_fix_citadel_anchor_single_audio_cue) {
    // Re-graded Minor #3: Grounded CitadelAnchor f14 emitting kSpecialFlagSpecialBurst + 2 shockwaves
    // must trigger 1 dedicated CitadelShock cue, NOT 3 stacked bass cues (CitadelShock + 2x SeismicSlam)!
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Quake, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    GameState prev = init_game_state(6280u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
    prev.fighters[0].action_state = ActionState::Attack;
    prev.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
    prev.fighters[0].state_frame = 13u;

    GameState curr = prev;
    curr.frame = prev.frame + 1u;
    curr.fighters[0].state_frame = 14u;
    curr.fighters[0].special_flags = kSpecialFlagSpecialBurst;
    for (int p = 0; p < 2; ++p) {
        curr.projectiles[p].active = 1u;
        curr.projectiles[p].owner = 0;
        curr.projectiles[p].facing = (p == 0) ? 1 : -1;
        curr.projectiles[p].move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        curr.projectiles[p].flags = make_proj_flags(CharacterId::Quake, kProjFlagSeismicWave);
        curr.projectiles[p].pos = Vec2{Fixed32::from_ratio(p == 0 ? 115 : -115, 100), Fixed32::zero()};
    }

    FeelAudio audio{};
    audio.on_state_step(prev, curr, rules);
    EXPECT_EQ(audio.last_triggered_count(), 1u);
}

EDGECASE_TEST(test_pass63_brutalist_prism_item_meshes_valid_normals_and_bounds) {
    // ItemKind::None returns empty kit
    EXPECT_TRUE(build_item_mesh_kit(ItemKind::None).parts.empty());

    // All 8 Brutalist Prism items must have Obsidian + Emissive submeshes, finite unit normals,
    // non-degenerate triangle areas, and sensible bounded extents (<= 1.6 radius around origin).
    for (uint8_t k = 1u; k < static_cast<uint8_t>(kItemKindCount); ++k) {
        const ItemMeshKitData kit = build_item_mesh_kit(static_cast<ItemKind>(k));
        EXPECT_TRUE(!kit.parts.empty());
        bool has_obsidian = false;
        bool has_emissive = false;
        float max_r = 0.0f;
        std::size_t total_tris = 0u;
        for (const SculptedSubMesh& sm : kit.parts) {
            EXPECT_TRUE(!sm.vertices.empty());
            EXPECT_EQ(sm.vertices.size() % 3u, static_cast<std::size_t>(0u));
            if (sm.role == ArmorMaterialRole::Obsidian) has_obsidian = true;
            if (sm.role == ArmorMaterialRole::Emissive) has_emissive = true;
            for (std::size_t i = 0u; i < sm.vertices.size(); i += 3u) {
                ++total_tris;
                const MeshVertex& a = sm.vertices[i];
                const MeshVertex& b = sm.vertices[i + 1u];
                const MeshVertex& c = sm.vertices[i + 2u];
                for (const MeshVertex* v : {&a, &b, &c}) {
                    EXPECT_TRUE(std::isfinite(v->px) && std::isfinite(v->py) && std::isfinite(v->pz));
                    EXPECT_TRUE(std::isfinite(v->nx) && std::isfinite(v->ny) && std::isfinite(v->nz));
                    const float nlen = std::sqrt(v->nx * v->nx + v->ny * v->ny + v->nz * v->nz);
                    EXPECT_TRUE(std::fabs(nlen - 1.0f) < 0.02f);
                    const float r = std::sqrt(v->px * v->px + v->py * v->py + v->pz * v->pz);
                    if (r > max_r) max_r = r;
                }
                const float ex1 = b.px - a.px, ey1 = b.py - a.py, ez1 = b.pz - a.pz;
                const float ex2 = c.px - a.px, ey2 = c.py - a.py, ez2 = c.pz - a.pz;
                const float cx = ey1 * ez2 - ez1 * ey2;
                const float cy = ez1 * ex2 - ex1 * ez2;
                const float cz = ex1 * ey2 - ey1 * ex2;
                EXPECT_TRUE((cx * cx + cy * cy + cz * cz) > 1e-10f);
            }
        }
        EXPECT_TRUE(has_obsidian);
        EXPECT_TRUE(has_emissive);
        EXPECT_TRUE(total_tris >= 24u);
        EXPECT_TRUE(max_r >= 0.25f && max_r <= 1.60f);
    }
}

EDGECASE_TEST(test_pass63_item_vfx_audio_camera_shake_and_rumble) {
    const SimRules rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<uint8_t, kMaxPlayers> colors{0u, 1u, 2u, 3u, 4u, 5u};

    // 1. All 6 new Pass 6.3 SoundCues synthesize finite, non-zero, bounded stereo PCM (|s| <= 1.0f)
    const std::array<SoundCue, 6> item_cues = {
        SoundCue::ItemPickup,
        SoundCue::ItemThrow,
        SoundCue::CrateBreak,
        SoundCue::ArcBlaster,
        SoundCue::ItemExplosion,
        SoundCue::SingularityBurst,
    };
    for (SoundCue cue : item_cues) {
        FeelAudio audio{};
        audio.set_music_playing(false);
        audio.trigger_cue(cue, 1.0f, 0.25f);
        std::array<float, 1024> buf{};
        audio.mix_stereo_frames(buf.data(), buf.size() / 2u);
        float peak = 0.0f;
        for (float s : buf) {
            EXPECT_TRUE(std::isfinite(s));
            EXPECT_TRUE(std::fabs(s) <= 1.0f);
            peak = std::max(peak, std::fabs(s));
        }
        EXPECT_TRUE(peak > 0.01f);
    }

    // 2. FeelAudio::on_state_step triggers cleanly for pickup, throw, Mend/Overclock, ArcBolt (Review Focus #1!),
    //    crate break, VoidBomb/PulseMine explosion, and SingularityCore burst
    {
        GameState prev = init_game_state(6340u, 2u, roster, 3u, StageId::Arena, rules, false);
        prev.frame = 10u;
        GameState curr = prev;
        curr.frame = 11u;
        curr.fighters[0].item_flags = kFighterItemFlagPickupPulse | kFighterItemFlagMendPulse;
        curr.fighters[1].item_flags = kFighterItemFlagThrowPulse | kFighterItemFlagOverclockPulse;
        // Fresh ArcBlaster plasma bolt with sentinel move_id = kProjMoveIdArcBolt (0x8001)
        curr.projectiles[0].active = 1u;
        curr.projectiles[0].owner = 0;
        curr.projectiles[0].facing = 1;
        curr.projectiles[0].move_id = kProjMoveIdArcBolt;
        curr.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        curr.projectiles[0].pos = Vec2{Fixed32::from_int(1), Fixed32::from_int(1)};
        curr.projectiles[0].vel = Vec2{Fixed32::from_ratio(72, 100), Fixed32::zero()};
        // Exploding DataCrate + VoidBomb + SingularityCore transitions
        prev.items[0].kind = ItemKind::DataCrate;
        prev.items[0].phase = ItemPhase::Grounded;
        curr.items[0].kind = ItemKind::DataCrate;
        curr.items[0].phase = ItemPhase::Exploding;
        prev.items[1].kind = ItemKind::VoidBomb;
        prev.items[1].phase = ItemPhase::Armed;
        curr.items[1].kind = ItemKind::VoidBomb;
        curr.items[1].phase = ItemPhase::Exploding;
        prev.items[2].kind = ItemKind::SingularityCore;
        prev.items[2].phase = ItemPhase::Armed;
        curr.items[2].kind = ItemKind::SingularityCore;
        curr.items[2].phase = ItemPhase::Exploding;

        FeelAudio audio{};
        audio.on_state_step(prev, curr, rules);
        EXPECT_TRUE(audio.last_triggered_count() >= 7u);
    }

    // 3. VfxSystem::on_state_step spawns particles & rings for explosions, Mend/Overclock, ArcBolt & armed SingularityCore
    {
        GameState prev = init_game_state(6341u, 2u, roster, 3u, StageId::Arena, rules, false);
        prev.frame = 20u;
        GameState curr = prev;
        curr.frame = 21u;
        curr.fighters[0].item_flags = kFighterItemFlagMendPulse | kFighterItemFlagOverclockPulse;
        curr.fighters[0].overclock_frames = 300u;
        curr.projectiles[0].active = 1u;
        curr.projectiles[0].owner = 0;
        curr.projectiles[0].facing = 1;
        curr.projectiles[0].move_id = kProjMoveIdArcBolt;
        curr.projectiles[0].pos = Vec2{Fixed32::from_int(2), Fixed32::from_int(1)};
        curr.projectiles[0].vel = Vec2{Fixed32::from_ratio(72, 100), Fixed32::zero()};
        prev.items[0].kind = ItemKind::VoidBomb;
        prev.items[0].phase = ItemPhase::Armed;
        curr.items[0].kind = ItemKind::VoidBomb;
        curr.items[0].phase = ItemPhase::Exploding;
        curr.items[1].kind = ItemKind::SingularityCore;
        curr.items[1].phase = ItemPhase::Armed;
        curr.items[1].pos = Vec2{Fixed32::zero(), Fixed32::from_int(1)};

        VfxSystem vfx{};
        vfx.on_state_step(prev, curr, rules, colors);
        EXPECT_TRUE(vfx.active_particle_count() >= 12u);
        EXPECT_TRUE(vfx.active_ring_count() >= 4u);
    }

    // 4. Camera shake emits trauma >= 0.50f on VoidBomb / PulseMine / SingularityCore / volatile DataCrate explosions
    {
        for (ItemKind kind : {ItemKind::VoidBomb, ItemKind::PulseMine, ItemKind::SingularityCore, ItemKind::DataCrate}) {
            GameState prev = init_game_state(6342u, 2u, roster, 3u, StageId::Arena, rules, false);
            prev.frame = 30u;
            prev.items[0].kind = kind;
            prev.items[0].phase = (kind == ItemKind::DataCrate) ? ItemPhase::Grounded : ItemPhase::Armed;
            if (kind == ItemKind::DataCrate) {
                prev.items[0].flags = kItemFlagVolatileCrate;
            }
            GameState curr = prev;
            curr.frame = 31u;
            curr.items[0].phase = ItemPhase::Exploding;
            const CameraShakeImpulse imp = compute_combat_camera_shake(prev, curr, rules);
            EXPECT_TRUE(imp.trauma >= 0.55f);
        }
    }

    // 5. Rumble emits crisp pickup/throw/explosion pulses and filters remote slots in SessionMode::OnlineMatch
    {
        GameState prev = init_game_state(6343u, 2u, roster, 3u, StageId::Arena, rules, false);
        prev.frame = 40u;
        GameState curr = prev;
        curr.frame = 41u;
        curr.fighters[0].item_flags = kFighterItemFlagPickupPulse;
        curr.fighters[1].item_flags = kFighterItemFlagThrowPulse;

        const RumbleFrameEvents local_ev = compute_rumble_pulses(
            prev, curr, rules, SessionMode::LocalVersus, 0u, true);
        EXPECT_TRUE(local_ev.pulses[0].duration_ms > 0u);
        EXPECT_TRUE(local_ev.pulses[1].duration_ms > 0u);

        const RumbleFrameEvents online_ev = compute_rumble_pulses(
            prev, curr, rules, SessionMode::OnlineMatch, 0u, true);
        EXPECT_TRUE(online_ev.pulses[0].duration_ms > 0u);
        EXPECT_EQ(online_ev.pulses[1].duration_ms, 0u);

        // Explosion shakes all active local players (and local online slot only in OnlineMatch)
        GameState exp_prev = init_game_state(6344u, 2u, roster, 3u, StageId::Arena, rules, false);
        exp_prev.frame = 45u;
        exp_prev.items[0].kind = ItemKind::VoidBomb;
        exp_prev.items[0].phase = ItemPhase::Armed;
        GameState exp_curr = exp_prev;
        exp_curr.frame = 46u;
        exp_curr.items[0].phase = ItemPhase::Exploding;
        const RumbleFrameEvents exp_local = compute_rumble_pulses(
            exp_prev, exp_curr, rules, SessionMode::LocalVersus, 0u, true);
        EXPECT_TRUE(exp_local.pulses[0].low_freq >= 30000u);
        EXPECT_TRUE(exp_local.pulses[1].low_freq >= 30000u);
        const RumbleFrameEvents exp_online = compute_rumble_pulses(
            exp_prev, exp_curr, rules, SessionMode::OnlineMatch, 1u, true);
        EXPECT_EQ(exp_online.pulses[0].duration_ms, 0u);
        EXPECT_TRUE(exp_online.pulses[1].low_freq >= 30000u);
    }
}

EDGECASE_TEST(test_pass63_review_fixes_item_hitbox_radii_and_pulse_mine_live_flag) {
    // Important #3: pulse_mine_is_live checks kItemFlagArmedLive (never timer == 0u!)
    {
        ItemState arming{};
        arming.kind = ItemKind::PulseMine;
        arming.phase = ItemPhase::Armed;
        arming.timer = 1190u;
        arming.flags = 0u;
        EXPECT_TRUE(!pulse_mine_is_live(arming));

        ItemState live = arming;
        live.timer = 1100u;
        live.flags = kItemFlagArmedLive;
        EXPECT_TRUE(pulse_mine_is_live(live));

        ItemState expired = arming;
        expired.timer = 0u;
        expired.flags = 0u;
        EXPECT_TRUE(!pulse_mine_is_live(expired));
    }

    // Important #5: Shared single-source-of-truth radii match sim combat/pull geometry exactly
    EXPECT_EQ(item_thrown_hit_radius(ItemKind::DataCrate), Fixed32::from_ratio(58, 100));
    EXPECT_EQ(item_thrown_hit_radius(ItemKind::PrismBlade), Fixed32::from_ratio(45, 100));
    EXPECT_EQ(item_thrown_hit_radius(ItemKind::VoidBomb), Fixed32::from_ratio(45, 100));
    EXPECT_EQ(item_thrown_hit_radius(ItemKind::ArcBlaster), Fixed32::from_ratio(38, 100));
    EXPECT_EQ(item_thrown_hit_radius(ItemKind::PulseMine), Fixed32::from_ratio(38, 100));
    EXPECT_EQ(item_thrown_hit_radius(ItemKind::SingularityCore), Fixed32::from_ratio(42, 100));

    ItemState normal_crate{};
    normal_crate.kind = ItemKind::DataCrate;
    normal_crate.phase = ItemPhase::Exploding;
    EXPECT_EQ(item_blast_radius(normal_crate), Fixed32::zero());

    ItemState vol_crate = normal_crate;
    vol_crate.flags = kItemFlagVolatileCrate;
    EXPECT_EQ(item_blast_radius(vol_crate), Fixed32::from_ratio(240, 100));

    ItemState mine{};
    mine.kind = ItemKind::PulseMine;
    mine.phase = ItemPhase::Exploding;
    EXPECT_EQ(item_blast_radius(mine), Fixed32::from_ratio(260, 100));

    ItemState bomb{};
    bomb.kind = ItemKind::VoidBomb;
    bomb.phase = ItemPhase::Exploding;
    EXPECT_EQ(item_blast_radius(bomb), Fixed32::from_ratio(320, 100));

    ItemState sing{};
    sing.kind = ItemKind::SingularityCore;
    sing.phase = ItemPhase::Exploding;
    EXPECT_EQ(item_blast_radius(sing), Fixed32::from_ratio(290, 100));

    EXPECT_EQ(kSingularityPullRadius, Fixed32::from_ratio(460, 100));
    EXPECT_EQ(kPulseMineTriggerRadius, Fixed32::from_ratio(115, 100));
}

EDGECASE_TEST(test_pass_6_4_stage_sky_themes_grid_styles_backdrops_and_canonical_layout) {
    auto rgb_lum = [](const std::array<float, 3>& c) {
        return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
    };

    // 1. Sky gradient luminance caps & stage-aware bg_grid_style across all 12 slots
    for (std::size_t s = 0u; s < kStageCount; ++s) {
        const auto sid = static_cast<StageId>(s);
        const StageVisualTheme t = stage_visual_theme_for(sid);
        EXPECT_TRUE(rgb_lum(t.sky_zenith) <= 0.075f);
        EXPECT_TRUE(rgb_lum(t.sky_abyss) <= 0.075f);
        EXPECT_TRUE(rgb_lum(t.sky_horizon) <= 0.115f);
        EXPECT_TRUE(t.sky_glow_strength >= 0.0f && t.sky_glow_strength <= 0.22f);
        EXPECT_TRUE(rgb_lum(t.sky_horizon) >= rgb_lum(t.sky_zenith));
    }
    EXPECT_EQ(stage_visual_theme_for(StageId::Arena).bg_grid_style, StageGridStyle::TechSquare);
    EXPECT_EQ(stage_visual_theme_for(StageId::FinalGrid).bg_grid_style, StageGridStyle::HexSynth);
    EXPECT_EQ(stage_visual_theme_for(StageId::Custom1).bg_grid_style, StageGridStyle::Blueprint);
    EXPECT_EQ(stage_visual_theme_for(StageId::Dreamscape).bg_grid_style, StageGridStyle::None);
    EXPECT_EQ(stage_visual_theme_for(StageId::Spire).bg_grid_style, StageGridStyle::None);
    EXPECT_EQ(stage_visual_theme_for(StageId::StarshipCruiser).bg_grid_style, StageGridStyle::None);
    EXPECT_EQ(stage_visual_theme_for(StageId::NeonOverpass).bg_grid_style, StageGridStyle::None);
    EXPECT_EQ(stage_visual_theme_for(StageId::CalderaForge).bg_grid_style, StageGridStyle::None);
    EXPECT_EQ(stage_visual_theme_for(StageId::CascadeGorge).bg_grid_style, StageGridStyle::None);

    // 2. FinalGrid emits hexagonal (6-segment) rings; sculpted BackdropShapes appear on signature stages
    bool has_hex_ring = false;
    for (const BackdropElement& el : compute_stage_backdrop_elements(StageId::FinalGrid, 1.0f)) {
        if (el.shape == BackdropShape::Ring && el.ring_segments == 6u) {
            has_hex_ring = true;
        }
    }
    EXPECT_TRUE(has_hex_ring);

    auto has_shape = [](StageId sid, BackdropShape want) {
        for (const BackdropElement& el : compute_stage_backdrop_elements(sid, 1.0f)) {
            if (el.shape == want) {
                return true;
            }
        }
        return false;
    };
    EXPECT_TRUE(has_shape(StageId::Arena, BackdropShape::Monolith));
    EXPECT_TRUE(has_shape(StageId::NeonOverpass, BackdropShape::Monolith));
    EXPECT_TRUE(has_shape(StageId::Dreamscape, BackdropShape::Spire));
    EXPECT_TRUE(has_shape(StageId::CalderaForge, BackdropShape::Spire));
    EXPECT_TRUE(has_shape(StageId::CascadeGorge, BackdropShape::Spire));
    EXPECT_TRUE(has_shape(StageId::StarshipCruiser, BackdropShape::Cruiser));

    // 3. Canonical layout matcher accepts unmodified built-ins and rejects Custom / edited stages
    for (std::size_t s = 0u; s < 8u; ++s) {
        const auto sid = static_cast<StageId>(s);
        EXPECT_TRUE(stage_matches_canonical_layout(sid, get_stage_def(sid)));
    }
    EXPECT_TRUE(!stage_matches_canonical_layout(StageId::Custom1, get_stage_def(StageId::Custom1)));
    StageDef edited = get_stage_def(StageId::Arena);
    edited.floor_x_max = edited.floor_x_max + Fixed32::from_int(2);
    EXPECT_TRUE(!stage_matches_canonical_layout(StageId::Arena, edited));
    StageDef edited_multi = get_stage_def(StageId::StarshipCruiser);
    edited_multi.solids[1].top_y_right = edited_multi.solids[1].top_y_right + Fixed32::from_int(1);
    EXPECT_TRUE(!stage_matches_canonical_layout(StageId::StarshipCruiser, edited_multi));
}

EDGECASE_TEST(test_pass_6_4_stage_shared_kits_hazards_and_backdrop_meshes) {
    auto verify_verts = [](const std::vector<MeshVertex>& verts, bool check_unit_half_box) {
        EXPECT_TRUE(verts.size() >= 3u);
        EXPECT_EQ(verts.size() % 3u, static_cast<std::size_t>(0u));
        for (const MeshVertex& v : verts) {
            EXPECT_TRUE(std::isfinite(v.px) && std::isfinite(v.py) && std::isfinite(v.pz));
            EXPECT_TRUE(std::isfinite(v.nx) && std::isfinite(v.ny) && std::isfinite(v.nz));
            const float nlen = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
            EXPECT_TRUE(std::fabs(nlen - 1.0f) < 0.02f);
            if (check_unit_half_box) {
                EXPECT_TRUE(std::fabs(v.px) <= 0.501f);
                EXPECT_TRUE(std::fabs(v.py) <= 0.501f);
                EXPECT_TRUE(std::fabs(v.pz) <= 0.501f);
            }
        }
    };
    auto verify_kit = [&](const StageArchKitData& kit) {
        EXPECT_TRUE(!kit.parts.empty());
        for (const StageSubMesh& sm : kit.parts) {
            verify_verts(sm.vertices, false);
        }
    };

    // 1. Dynamic playable trim kits (platform end-cap, platform arch truss, ledge grab-fang)
    verify_kit(build_platform_endcap_kit());
    verify_kit(build_ledge_cap_kit());
    const StageArchKitData arch_truss = build_platform_arch_truss_kit();
    verify_kit(arch_truss);
    for (const StageSubMesh& sm : arch_truss.parts) {
        for (const MeshVertex& v : sm.vertices) {
            EXPECT_TRUE(v.px >= -0.501f && v.px <= 0.501f);
            EXPECT_TRUE(v.py >= -1.001f && v.py <= 0.001f);
        }
    }

    // 2. All 6 sculpted hazard kits
    for (std::size_t k = 0u; k < static_cast<std::size_t>(StageHazardVisualKind::Count); ++k) {
        verify_kit(build_hazard_mesh_kit(static_cast<StageHazardVisualKind>(k)));
    }
    const StageArchKitData speeder = build_hazard_mesh_kit(StageHazardVisualKind::HoverSpeeder);
    bool has_hp = false, has_ha = false, has_he = false;
    for (const StageSubMesh& sm : speeder.parts) {
        if (sm.role == StageMaterialRole::HazardPrimary) has_hp = true;
        if (sm.role == StageMaterialRole::HazardAccent) has_ha = true;
        if (sm.role == StageMaterialRole::HazardEmissive) has_he = true;
    }
    EXPECT_TRUE(has_hp && has_ha && has_he);

    const StageArchKitData wf = build_hazard_mesh_kit(StageHazardVisualKind::WaterfallCurtain);
    bool has_translucent = false;
    for (const StageSubMesh& sm : wf.parts) {
        if (sm.alpha < 0.99f) has_translucent = true;
    }
    EXPECT_TRUE(has_translucent);

    for (StageHazardVisualKind pk : {StageHazardVisualKind::ThrusterPlume, StageHazardVisualKind::MagmaGeyserPlume}) {
        const StageArchKitData plume = build_hazard_mesh_kit(pk);
        bool has_add = false;
        for (const StageSubMesh& sm : plume.parts) {
            if (sm.additive) has_add = true;
        }
        EXPECT_TRUE(has_add);
    }

    // 3. Sculpted backdrop unit primitives stay strictly within [-0.5, +0.5] per axis
    verify_verts(build_backdrop_monolith_mesh(), true);
    verify_verts(build_backdrop_spire_mesh(), true);
    verify_verts(build_backdrop_cruiser_mesh(), true);
}

EDGECASE_TEST(test_pass_6_4_sheet_a_stage_arch_kits_and_corridor_clearance) {
    const std::array<StageBackdropStyle, 4> sheet_a = {
        StageBackdropStyle::ForgeStruts,
        StageBackdropStyle::FloatingIsle,
        StageBackdropStyle::SynthFins,
        StageBackdropStyle::CitadelPillars,
    };
    const StageDef spire_def = get_stage_def(StageId::Spire);

    for (StageBackdropStyle style : sheet_a) {
        const StageArchKitData kit = build_stage_arch_kit(style);
        EXPECT_TRUE(!kit.parts.empty());

        std::array<bool, 7> seen_roles{};
        for (const StageSubMesh& sm : kit.parts) {
            EXPECT_TRUE(sm.vertices.size() >= 3u);
            EXPECT_EQ(sm.vertices.size() % 3u, static_cast<std::size_t>(0u));
            seen_roles[static_cast<std::size_t>(sm.role)] = true;
            for (const MeshVertex& v : sm.vertices) {
                EXPECT_TRUE(std::isfinite(v.px) && std::isfinite(v.py) && std::isfinite(v.pz));
                const float nlen = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
                EXPECT_TRUE(std::fabs(nlen - 1.0f) < 0.02f);

                // Strict playable-corridor clearance: zero fake geometry above floors in active fighter lane
                if (style == StageBackdropStyle::ForgeStruts ||
                    style == StageBackdropStyle::FloatingIsle ||
                    style == StageBackdropStyle::SynthFins) {
                    if (std::fabs(v.pz) < 1.10f) {
                        EXPECT_TRUE(v.py <= 0.02f);
                    }
                    if (style == StageBackdropStyle::SynthFins && std::fabs(v.px) > 15.55f) {
                        EXPECT_TRUE(v.py <= -0.60f);
                    }
                } else if (style == StageBackdropStyle::CitadelPillars) {
                    if (std::fabs(v.pz) < 1.10f) {
                        // Must never intrude into playable cavern lane or above sloped upper battlements
                        if (std::fabs(v.px) <= 13.2f) {
                            const bool in_cavern_lane = (v.py > -7.0f && v.py < -2.0f);
                            EXPECT_TRUE(!in_cavern_lane);
                        }
                        if (std::fabs(v.px) <= 17.5f) {
                            const float upper_top =
                                (v.px < -5.0f)
                                    ? static_cast<float>(sample_solid_top_y(spire_def.solids[0], Fixed32::from_ratio(static_cast<int>(v.px * 100.0f), 100)).raw) / 65536.0f
                                    : ((v.px > 5.0f)
                                           ? static_cast<float>(sample_solid_top_y(spire_def.solids[2], Fixed32::from_ratio(static_cast<int>(v.px * 100.0f), 100)).raw) / 65536.0f
                                           : 0.0f);
                            EXPECT_TRUE(v.py <= upper_top + 0.02f);
                        }
                    }
                }
            }
        }
        int distinct_roles = 0;
        for (bool b : seen_roles) {
            if (b) ++distinct_roles;
        }
        EXPECT_TRUE(distinct_roles >= 3);
    }
}

EDGECASE_TEST(test_pass_6_4_sheet_b_stage_arch_kits_and_corridor_clearance) {
    const std::array<StageBackdropStyle, 4> sheet_b = {
        StageBackdropStyle::StarshipFleet,
        StageBackdropStyle::NeonHighway,
        StageBackdropStyle::CalderaVolcano,
        StageBackdropStyle::CascadeCanyon,
    };
    const StageDef ship_def = get_stage_def(StageId::StarshipCruiser);
    const StageDef caldera_def = get_stage_def(StageId::CalderaForge);
    const StageDef cascade_def = get_stage_def(StageId::CascadeGorge);

    auto sample_top = [](const SolidBlockDef& blk, float x) {
        const Fixed32 fx = Fixed32::from_ratio(static_cast<int>(std::lround(x * 100.0f)), 100);
        return static_cast<float>(sample_solid_top_y(blk, fx).raw) / 65536.0f;
    };

    for (StageBackdropStyle style : sheet_b) {
        const StageArchKitData kit = build_stage_arch_kit(style);
        EXPECT_TRUE(!kit.parts.empty());

        std::array<bool, 7> seen_roles{};
        for (const StageSubMesh& sm : kit.parts) {
            EXPECT_TRUE(sm.vertices.size() >= 3u);
            EXPECT_EQ(sm.vertices.size() % 3u, static_cast<std::size_t>(0u));
            seen_roles[static_cast<std::size_t>(sm.role)] = true;
            for (const MeshVertex& v : sm.vertices) {
                EXPECT_TRUE(std::isfinite(v.px) && std::isfinite(v.py) && std::isfinite(v.pz));
                const float nlen = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
                EXPECT_TRUE(std::fabs(nlen - 1.0f) < 0.02f);

                if (style == StageBackdropStyle::StarshipFleet) {
                    const float fin_x0 = static_cast<float>(ship_def.solids[1].x_min.raw) / 65536.0f;
                    const float fin_x1 = static_cast<float>(ship_def.solids[1].x_max.raw) / 65536.0f;
                    // Bow prow must never protrude past real right bow ledge x = 17.5
                    EXPECT_TRUE(v.px <= 17.55f);
                    // Bridge tower & upper superstructure stay recessed behind combat corridor
                    if (std::fabs(v.pz) < 1.10f) {
                        if (v.py > 6.22f) {
                            EXPECT_TRUE(false);
                        }
                        if (v.px >= fin_x0 && v.px <= fin_x1) {
                            EXPECT_TRUE(v.py <= sample_top(ship_def.solids[1], v.px) + 0.02f);
                        }
                        if (v.px > fin_x1 && v.px <= 7.4f) {
                            EXPECT_TRUE(v.py <= sample_top(ship_def.solids[2], v.px) + 0.02f);
                        }
                    }
                } else if (style == StageBackdropStyle::NeonHighway) {
                    if (std::fabs(v.pz) < 1.10f) {
                        EXPECT_TRUE(v.py <= 0.02f);
                    }
                } else if (style == StageBackdropStyle::CalderaVolcano) {
                    if (std::fabs(v.pz) < 1.10f) {
                        if (std::fabs(v.px) <= 3.0f) {
                            EXPECT_TRUE(v.py <= -3.50f);
                        } else if (v.px < -3.2f && v.px >= -17.0f) {
                            EXPECT_TRUE(v.py <= sample_top(caldera_def.solids[0], v.px) + 0.02f);
                        } else if (v.px > 3.2f && v.px <= 17.0f) {
                            EXPECT_TRUE(v.py <= sample_top(caldera_def.solids[2], v.px) + 0.02f);
                        }
                    }
                } else if (style == StageBackdropStyle::CascadeCanyon) {
                    if (std::fabs(v.pz) < 1.10f) {
                        if (std::fabs(v.px) <= 3.4f) {
                            EXPECT_TRUE(v.py <= -2.05f);
                        } else if (v.px < -3.5f && v.px >= -17.0f) {
                            EXPECT_TRUE(v.py <= sample_top(cascade_def.solids[0], v.px) + 0.02f);
                        } else if (v.px > 3.5f && v.px <= 17.0f) {
                            EXPECT_TRUE(v.py <= sample_top(cascade_def.solids[1], v.px) + 0.02f);
                        }
                    }
                }
            }
        }
        int distinct_roles = 0;
        for (bool b : seen_roles) {
            if (b) ++distinct_roles;
        }
        EXPECT_TRUE(distinct_roles >= 3);

        if (style == StageBackdropStyle::StarshipFleet) {
            // Front dorsal fin armor wedge must rise cleanly to track the tall dorsal fin crest
            const float fin_top_r = static_cast<float>(ship_def.solids[1].top_y_right.raw) / 65536.0f;
            float max_fin_armor_y = -100.0f;
            for (const StageSubMesh& sm : kit.parts) {
                if (sm.role != StageMaterialRole::DeckArmor) continue;
                for (const MeshVertex& v : sm.vertices) {
                    if (v.pz > 1.30f && v.px >= -1.0f && v.px <= 1.20f) {
                        max_fin_armor_y = std::max(max_fin_armor_y, v.py);
                    }
                }
            }
            EXPECT_TRUE(max_fin_armor_y >= fin_top_r - 0.35f);
            EXPECT_TRUE(max_fin_armor_y <= fin_top_r + 0.02f);
        }
    }
}

EDGECASE_TEST(test_pass_6_4_renderer_mirror_det_and_stage_showcase_timings) {
    // 1. Positive-determinant 3x3 guard (rot_y = pi mirrors cleanly with det > 0; negative X scale fails)
    EXPECT_TRUE(mat4_has_positive_det3(Mat4::identity()));

    Mat4 rot_y_pi = Mat4::identity();
    rot_y_pi.m[0] = -1.0f;
    rot_y_pi.m[10] = -1.0f;
    EXPECT_TRUE(mat4_has_positive_det3(rot_y_pi));

    Mat4 neg_x_mirror = Mat4::identity();
    neg_x_mirror.m[0] = -1.0f;
    EXPECT_TRUE(!mat4_has_positive_det3(neg_x_mirror));

    // 2. Deterministic showcase hazard timings hit signature Active frames on all 4 hazard stages
    {
        const StageDef& ship = get_stage_def(StageId::StarshipCruiser);
        const HazardRuntimeState hrs = evaluate_stage_hazard(ship.hazards[0], 315u);
        EXPECT_EQ(hrs.phase, HazardPhase::Active);
    }
    {
        const StageDef& neon = get_stage_def(StageId::NeonOverpass);
        const HazardRuntimeState hrs = evaluate_stage_hazard(neon.hazards[0], 391u);
        EXPECT_EQ(hrs.phase, HazardPhase::Active);
        const float cx = 0.5f * (static_cast<float>(hrs.cur_x_min.raw + hrs.cur_x_max.raw) / 65536.0f);
        EXPECT_TRUE(std::fabs(cx) < 1.5f);
    }
    {
        const StageDef& caldera = get_stage_def(StageId::CalderaForge);
        const HazardRuntimeState hrs = evaluate_stage_hazard(caldera.hazards[1], 245u);
        EXPECT_EQ(hrs.phase, HazardPhase::Active);
        EXPECT_EQ(hrs.cur_y_max, caldera.hazards[1].y_max);
    }
    {
        const StageDef& cascade = get_stage_def(StageId::CascadeGorge);
        const HazardRuntimeState hrs = evaluate_stage_hazard(cascade.hazards[0], 260u);
        EXPECT_EQ(hrs.phase, HazardPhase::Active);
    }
}

EDGECASE_TEST(test_pass_6_4_review_fixes_convex_caps_hazard_override_speeder_waterfall_and_wireframe) {
    // Important #1: Zero folded/overlapping coplanar cap triangles on ledge_cap_kit_ and StarshipFleet ventral keel
    auto check_no_folded_caps = [](const StageArchKitData& kit) {
        struct Tri2D {
            float ax, ay, bx, by, cx, cy, z;
        };
        for (const StageSubMesh& sm : kit.parts) {
            std::vector<Tri2D> front_caps;
            for (std::size_t i = 0u; i + 2u < sm.vertices.size(); i += 3u) {
                const MeshVertex& a = sm.vertices[i];
                const MeshVertex& b = sm.vertices[i + 1u];
                const MeshVertex& c = sm.vertices[i + 2u];
                if (a.nz > 0.99f && std::fabs(a.pz - b.pz) < 1e-3f && std::fabs(a.pz - c.pz) < 1e-3f) {
                    front_caps.push_back(Tri2D{a.px, a.py, b.px, b.py, c.px, c.py, a.pz});
                }
            }
            auto pt_strictly_in_tri = [](float px, float py, const Tri2D& t) {
                auto cross2 = [](float ux, float uy, float vx, float vy) { return ux * vy - uy * vx; };
                const float c0 = cross2(t.bx - t.ax, t.by - t.ay, px - t.ax, py - t.ay);
                const float c1 = cross2(t.cx - t.bx, t.cy - t.by, px - t.bx, py - t.by);
                const float c2 = cross2(t.ax - t.cx, t.ay - t.cy, px - t.cx, py - t.cy);
                const bool pos = (c0 > 1e-5f && c1 > 1e-5f && c2 > 1e-5f);
                const bool neg = (c0 < -1e-5f && c1 < -1e-5f && c2 < -1e-5f);
                return pos || neg;
            };
            for (std::size_t i = 0u; i < front_caps.size(); ++i) {
                const float mx = (front_caps[i].ax + front_caps[i].bx + front_caps[i].cx) / 3.0f;
                const float my = (front_caps[i].ay + front_caps[i].by + front_caps[i].cy) / 3.0f;
                for (std::size_t j = 0u; j < front_caps.size(); ++j) {
                    if (i == j || std::fabs(front_caps[i].z - front_caps[j].z) > 1e-3f) {
                        continue;
                    }
                    EXPECT_TRUE(!pt_strictly_in_tri(mx, my, front_caps[j]));
                }
            }
        }
    };
    check_no_folded_caps(build_ledge_cap_kit());
    check_no_folded_caps(build_stage_arch_kit(StageBackdropStyle::StarshipFleet));

    // Important #2: ThrusterNacelle Warning override tints HazardAccent & HazardEmissive orange (not ignored!)
    {
        const StageVisualTheme theme = stage_visual_theme_for(StageId::StarshipCruiser);
        const std::array<float, 3> warn_col{1.0f, 0.58f, 0.14f};
        const std::array<float, 3> cyan_core{0.58f, 0.92f, 1.0f};
        const std::array<float, 3> white_rim{1.0f, 1.0f, 1.0f};
        std::array<float, 3> out_base{};
        std::array<float, 3> out_rim{};
        resolve_stage_submesh_material(
            static_cast<uint8_t>(StageMaterialRole::HazardEmissive),
            theme, cyan_core, white_rim, &warn_col, out_base, out_rim);
        EXPECT_TRUE(std::fabs(out_base[0] - warn_col[0]) < 1e-4f);
        EXPECT_TRUE(std::fabs(out_base[1] - warn_col[1]) < 1e-4f);
        EXPECT_TRUE(std::fabs(out_base[2] - warn_col[2]) < 1e-4f);

        resolve_stage_submesh_material(
            static_cast<uint8_t>(StageMaterialRole::HazardAccent),
            theme, cyan_core, white_rim, &warn_col, out_base, out_rim);
        EXPECT_TRUE(std::fabs(out_base[0] - warn_col[0]) < 1e-4f);
    }

    // Important #3: HoverSpeeder amber headlight proud of prow & cyan side rails proud of intake pods
    {
        const StageArchKitData speeder = build_hazard_mesh_kit(StageHazardVisualKind::HoverSpeeder);
        float max_hull_x = -10.0f;
        float max_headlight_x = -10.0f;
        float max_rail_abs_z_mid = 0.0f;
        for (const StageSubMesh& sm : speeder.parts) {
            if (sm.role == StageMaterialRole::HazardPrimary) {
                for (const MeshVertex& v : sm.vertices) {
                    max_hull_x = std::max(max_hull_x, v.px);
                }
            } else if (sm.role == StageMaterialRole::HazardEmissive) {
                for (const MeshVertex& v : sm.vertices) {
                    max_headlight_x = std::max(max_headlight_x, v.px);
                }
            } else if (sm.role == StageMaterialRole::HazardAccent && !sm.additive) {
                for (const MeshVertex& v : sm.vertices) {
                    if (v.px >= -0.40f && v.px <= 0.30f) {
                        max_rail_abs_z_mid = std::max(max_rail_abs_z_mid, std::fabs(v.pz));
                    }
                }
            }
        }
        EXPECT_TRUE(max_headlight_x > max_hull_x);
        EXPECT_TRUE(max_rail_abs_z_mid > 0.501f);
    }

    // Important #4: CascadeGorge waterfall streaks sit behind active fighters (z <= -0.35) & no giant sawtooth base mist
    {
        EXPECT_TRUE(waterfall_streak_render_z() <= -0.35f);
        const StageArchKitData wf = build_hazard_mesh_kit(StageHazardVisualKind::WaterfallCurtain);
        for (const StageSubMesh& sm : wf.parts) {
            if (sm.role == StageMaterialRole::HazardEmissive) {
                float min_y = 10.0f, max_y = -10.0f;
                for (const MeshVertex& v : sm.vertices) {
                    if (v.py < -0.30f) {
                        min_y = std::min(min_y, v.py);
                        max_y = std::max(max_y, v.py);
                    }
                }
                if (max_y > min_y) {
                    EXPECT_TRUE((max_y - min_y) <= 0.025f);
                }
            }
        }
    }

    // Important #5: Legacy lower rectangular wireframe suppressed on canonical arch stages, retained on Custom/edited
    EXPECT_TRUE(!should_draw_legacy_solid_box_wireframe(true));
    EXPECT_TRUE(should_draw_legacy_solid_box_wireframe(false));
}

EDGECASE_TEST(test_pass65_display_config_alt_enter_and_16_9_presentation_viewport) {
    // 1. Default display mode is BorderlessFullscreen
    const DisplayConfig def = DisplayConfig::defaults();
    EXPECT_EQ(def.mode, DisplayMode::BorderlessFullscreen);
    EXPECT_EQ(def.last_fullscreen_mode, DisplayMode::BorderlessFullscreen);

    // 2. JSON round-trip for all 3 modes + corrupt/unknown fallback (Review Focus #5)
    for (DisplayMode m : {DisplayMode::BorderlessFullscreen, DisplayMode::Fullscreen, DisplayMode::Windowed}) {
        DisplayConfig in = DisplayConfig::defaults();
        in.mode = m;
        in.last_fullscreen_mode = (m == DisplayMode::Fullscreen)
                                      ? DisplayMode::Fullscreen
                                      : DisplayMode::BorderlessFullscreen;
        const std::string json = serialize_display_config_json(in);
        DisplayConfig out{};
        EXPECT_TRUE(deserialize_display_config_json(json, out));
        EXPECT_EQ(out.mode, in.mode);
        EXPECT_EQ(out.last_fullscreen_mode, in.last_fullscreen_mode);
    }
    {
        DisplayConfig fallback{};
        fallback.mode = DisplayMode::Windowed;
        EXPECT_TRUE(!deserialize_display_config_json("{not valid json", fallback));
        EXPECT_EQ(fallback.mode, DisplayMode::BorderlessFullscreen);
        DisplayConfig unknown{};
        EXPECT_TRUE(deserialize_display_config_json(R"({"mode":"weird_future_mode","last_fullscreen_mode":"bad"})", unknown));
        EXPECT_EQ(unknown.mode, DisplayMode::BorderlessFullscreen);
        EXPECT_EQ(unknown.last_fullscreen_mode, DisplayMode::BorderlessFullscreen);
    }

    // 3. Alt+Enter toggles cleanly between Windowed and last fullscreen mode
    {
        DisplayConfig cfg = DisplayConfig::defaults();
        EXPECT_EQ(toggle_display_mode_alt_enter(cfg), DisplayMode::Windowed);
        EXPECT_EQ(cfg.mode, DisplayMode::Windowed);
        EXPECT_EQ(toggle_display_mode_alt_enter(cfg), DisplayMode::BorderlessFullscreen);
        EXPECT_EQ(cfg.mode, DisplayMode::BorderlessFullscreen);

        cfg.mode = DisplayMode::Fullscreen;
        cfg.last_fullscreen_mode = DisplayMode::Fullscreen;
        EXPECT_EQ(toggle_display_mode_alt_enter(cfg), DisplayMode::Windowed);
        EXPECT_EQ(toggle_display_mode_alt_enter(cfg), DisplayMode::Fullscreen);
    }

    // 4. Centered 16:9 presentation viewport for standard, 21:9, 32:9, 16:10, and degenerate sizes (Review Focus #1)
    {
        const PresentationViewport p1080 = compute_presentation_viewport(1920, 1080);
        EXPECT_EQ(p1080.x, 0);
        EXPECT_EQ(p1080.y, 0);
        EXPECT_EQ(p1080.w, 1920);
        EXPECT_EQ(p1080.h, 1080);
        EXPECT_TRUE(!p1080.pillarboxed && !p1080.letterboxed);

        const PresentationViewport p219 = compute_presentation_viewport(3440, 1440);
        EXPECT_EQ(p219.w, 2560);
        EXPECT_EQ(p219.h, 1440);
        EXPECT_EQ(p219.x, 440);
        EXPECT_EQ(p219.y, 0);
        EXPECT_TRUE(p219.pillarboxed && !p219.letterboxed);

        const PresentationViewport p329 = compute_presentation_viewport(5120, 1440);
        EXPECT_EQ(p329.w, 2560);
        EXPECT_EQ(p329.h, 1440);
        EXPECT_EQ(p329.x, 1280);
        EXPECT_EQ(p329.y, 0);
        EXPECT_TRUE(p329.pillarboxed && !p329.letterboxed);

        const PresentationViewport p1610 = compute_presentation_viewport(1920, 1200);
        EXPECT_EQ(p1610.w, 1920);
        EXPECT_EQ(p1610.h, 1080);
        EXPECT_EQ(p1610.x, 0);
        EXPECT_EQ(p1610.y, 60);
        EXPECT_TRUE(!p1610.pillarboxed && p1610.letterboxed);

        for (const auto [rw, rh] : std::array<std::pair<int, int>, 4>{{{0, 0}, {-10, 500}, {1, 1}, {800, 1600}}}) {
            const PresentationViewport pv = compute_presentation_viewport(rw, rh);
            EXPECT_TRUE(pv.x >= 0 && pv.y >= 0 && pv.w >= 0 && pv.h >= 0);
            EXPECT_TRUE(pv.x + pv.w <= pv.full_w);
            EXPECT_TRUE(pv.y + pv.h <= pv.full_h);
        }
    }

    // 5. UserConfigPaths includes display_json and crash_log_path
    {
        const UserConfigPaths paths = build_user_config_paths("C:/Users/test/Edgecase");
        EXPECT_TRUE(paths.display_json.find("edgecase_display.json") != std::string::npos);
        EXPECT_TRUE(paths.crash_log_path.find("edgecase_crash.log") != std::string::npos);
    }
}

EDGECASE_TEST(test_pass65_gamepad_menu_nav_cancel_guard_and_xbox_rumble_tuning) {
    // 1. ImGui gamepad nav enabled on all front-end menus, overlays, and results; disabled in live combat or rebind
    {
        FrontEndState fe{};
        fe.screen = FrontEndScreen::Title;
        EXPECT_TRUE(should_enable_imgui_gamepad_nav(fe, false, false, false));
        EXPECT_TRUE(!should_enable_imgui_gamepad_nav(fe, false, false, true));

        fe.screen = FrontEndScreen::LocalSetup;
        EXPECT_TRUE(should_enable_imgui_gamepad_nav(fe, false, false, false));

        fe.screen = FrontEndScreen::Settings;
        EXPECT_TRUE(should_enable_imgui_gamepad_nav(fe, false, false, false));
        EXPECT_TRUE(!should_enable_imgui_gamepad_nav(fe, false, false, true));

        fe.screen = FrontEndScreen::Online;
        EXPECT_TRUE(should_enable_imgui_gamepad_nav(fe, true, false, false));

        fe.screen = FrontEndScreen::InMatch;
        fe.pause_menu_open = false;
        fe.online_match_menu_open = false;
        EXPECT_TRUE(!should_enable_imgui_gamepad_nav(fe, false, false, false));
        EXPECT_TRUE(should_enable_imgui_gamepad_nav(fe, false, true, false));  // Results overlay

        fe.pause_menu_open = true;
        EXPECT_TRUE(should_enable_imgui_gamepad_nav(fe, false, false, false));
        fe.pause_menu_open = false;
        fe.online_match_menu_open = true;
        EXPECT_TRUE(should_enable_imgui_gamepad_nav(fe, false, false, false));
    }

    // 2. Gamepad B cancel action respects typing_text and rebinding_active guards (Review Focus #2)
    {
        FrontEndState fe{};
        fe.screen = FrontEndScreen::Settings;
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, false, false, false), GamepadCancelAction::CloseSettings);
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, false, true, false), GamepadCancelAction::None);
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, false, false, true), GamepadCancelAction::None);

        fe.screen = FrontEndScreen::LocalSetup;
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, false, false, false), GamepadCancelAction::BackToTitle);

        fe.screen = FrontEndScreen::Online;
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, true, false, false), GamepadCancelAction::OnlineEscape);
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, true, true, false), GamepadCancelAction::None);

        fe.screen = FrontEndScreen::InMatch;
        fe.pause_menu_open = true;
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, false, false, false), GamepadCancelAction::ClosePause);

        fe.pause_menu_open = false;
        fe.online_match_menu_open = true;
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, false, false, false), GamepadCancelAction::CloseOnlineMatchMenu);

        fe.online_match_menu_open = false;
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, false, false, false), GamepadCancelAction::None);
    }

    // 3. Test rumble cleanly returns false when no gamepad is connected (never crashes)
    {
        InputDriver drv{};
        EXPECT_TRUE(!drv.trigger_test_rumble());
        EXPECT_TRUE(!drv.consume_gamepad_cancel_pressed());
    }
}

EDGECASE_TEST(test_pass65_online_match_overlay_gating_feedback_url_and_crash_log) {
    // 1. Online Match Overlay gating: only in live OnlineMatch without results visible
    EXPECT_TRUE(can_toggle_online_match_menu(FrontEndScreen::InMatch, SessionMode::OnlineMatch, false));
    EXPECT_TRUE(!can_toggle_online_match_menu(FrontEndScreen::InMatch, SessionMode::OnlineMatch, true));
    EXPECT_TRUE(!can_toggle_online_match_menu(FrontEndScreen::InMatch, SessionMode::LocalVersus, false));
    EXPECT_TRUE(!can_toggle_online_match_menu(FrontEndScreen::InMatch, SessionMode::TrainingLab, false));
    EXPECT_TRUE(!can_toggle_online_match_menu(FrontEndScreen::Title, SessionMode::OnlineMatch, false));

    // 2. Non-pausing Online Match Overlay & in-match Settings suppress local match inputs without stalling rollback (Review Focus #3)
    {
        FrontEndState fe{};
        fe.screen = FrontEndScreen::InMatch;
        fe.online_match_menu_open = true;
        EXPECT_TRUE(!is_frontend_blocking_gameplay(fe, false));
        EXPECT_TRUE(should_suppress_local_match_inputs(fe, false, SessionMode::OnlineMatch));

        fe.online_match_menu_open = false;
        EXPECT_TRUE(!should_suppress_local_match_inputs(fe, false, SessionMode::OnlineMatch));

        // Opening Settings during live OnlineMatch suppresses local match inputs while rollback continues
        open_settings(fe, 0);
        EXPECT_TRUE(should_suppress_local_match_inputs(fe, false, SessionMode::OnlineMatch));
    }

    // 3. Auto-close Online Match Overlay on Match Results, peer disconnect, or leaving OnlineMatch (Review Focus #4)
    EXPECT_TRUE(!should_auto_close_online_match_menu(SessionMode::OnlineMatch, false, false));
    EXPECT_TRUE(should_auto_close_online_match_menu(SessionMode::OnlineMatch, true, false));
    EXPECT_TRUE(should_auto_close_online_match_menu(SessionMode::OnlineMatch, false, true));
    EXPECT_TRUE(should_auto_close_online_match_menu(SessionMode::LocalVersus, false, false));

    // 4. Crash log formatter & safe write (Review Focus #5)
    {
        CrashContext ctx{};
        ctx.app_version = "0.5.0";
        ctx.platform = "windows-x64";
        ctx.screen = "InMatch";
        ctx.mode = "OnlineMatch";
        ctx.stage_id = 4u;
        ctx.sim_frame = 1234u;
        const std::string rep = format_crash_report("UNHANDLED_EXCEPTION", 0xC0000005u, ctx);
        EXPECT_TRUE(rep.find("0.5.0") != std::string::npos);
        EXPECT_TRUE(rep.find("windows-x64") != std::string::npos);
        EXPECT_TRUE(rep.find("UNHANDLED_EXCEPTION") != std::string::npos);
        EXPECT_TRUE(rep.find("0xC0000005") != std::string::npos);
        EXPECT_TRUE(rep.find("OnlineMatch") != std::string::npos);
        EXPECT_TRUE(rep.find("1234") != std::string::npos);

        const std::string ok_path =
            (std::filesystem::temp_directory_path() / "edgecase_test_crash_log_65.log").string();
        std::error_code ec{};
        std::filesystem::remove(ok_path, ec);
        EXPECT_TRUE(write_crash_log_file(ok_path, rep));
        EXPECT_TRUE(std::filesystem::exists(ok_path, ec));
        std::filesystem::remove(ok_path, ec);

        // Empty / invalid path returns false without throwing
        EXPECT_TRUE(!write_crash_log_file("", rep));
    }

    // 5. GitHub feedback URL pre-fills version, platform, and screen with proper URL encoding
    {
        const std::string url = build_github_feedback_url("0.5.0", "windows-x64", "Online Match");
        EXPECT_TRUE(url.rfind("https://github.com/xtkoeller/edgecase/issues/new?", 0u) == 0u);
        EXPECT_TRUE(url.find("0.5.0") != std::string::npos);
        EXPECT_TRUE(url.find("windows-x64") != std::string::npos);
        EXPECT_TRUE(url.find(' ') == std::string::npos);
    }
}

EDGECASE_TEST(test_pass65_brutalist_prism_app_icon_rgba_geometry_and_palette) {
    // 1. Invalid sizes return empty safely
    EXPECT_EQ(generate_brutalist_prism_icon_rgba(0).width, 0);
    EXPECT_TRUE(generate_brutalist_prism_icon_rgba(-16).pixels.empty());

    // 2. 64x64 procedural Brutalist Prism icon matches packaging/linux/edgecase.svg layers
    const AppIconRgba ic = generate_brutalist_prism_icon_rgba(64);
    EXPECT_EQ(ic.width, 64);
    EXPECT_EQ(ic.height, 64);
    EXPECT_EQ(ic.pixels.size(), static_cast<std::size_t>(64u * 64u * 4u));

    auto px_at = [&](int x, int y) {
        const std::size_t off = static_cast<std::size_t>((y * ic.width + x) * 4);
        return std::array<uint8_t, 4>{ic.pixels[off], ic.pixels[off + 1u], ic.pixels[off + 2u], ic.pixels[off + 3u]};
    };

    // Rounded corners stay transparent
    EXPECT_EQ(px_at(0, 0)[3], static_cast<uint8_t>(0u));
    EXPECT_EQ(px_at(63, 63)[3], static_cast<uint8_t>(0u));

    // Upper signal-orange prism chevron (#F97316) around (128, 88) -> (32, 22)
    const auto top_orange = px_at(32, 22);
    EXPECT_EQ(top_orange[3], static_cast<uint8_t>(255u));
    EXPECT_TRUE(top_orange[0] > 210u && top_orange[1] >= 90u && top_orange[1] <= 150u && top_orange[2] < 50u);

    // Lower warm amber prism chevron (#F59E0B) around (128, 184) -> (32, 46)
    const auto bot_amber = px_at(32, 46);
    EXPECT_EQ(bot_amber[3], static_cast<uint8_t>(255u));
    EXPECT_TRUE(bot_amber[0] > 210u && bot_amber[1] > 140u && bot_amber[2] < 50u);

    // Inner dark obsidian diamond core (#0D0F12) around (128, 156) -> (32, 39)
    const auto inner_core = px_at(32, 39);
    EXPECT_EQ(inner_core[3], static_cast<uint8_t>(255u));
    EXPECT_TRUE(inner_core[0] < 35u && inner_core[1] < 35u && inner_core[2] < 45u);
}

EDGECASE_TEST(test_pass65_review_fixes_online_drawer_exclusivity_popup_guard_menu_swallow_and_compact_labels) {
    // Critical #1: Online Match Overlay & F1 Lab Drawer are mutually exclusive
    {
        FrontEndState fe{};
        fe.screen = FrontEndScreen::InMatch;
        bool show_drawer = true;
        EXPECT_TRUE(toggle_online_match_menu(fe, show_drawer, SessionMode::OnlineMatch, false));
        EXPECT_TRUE(fe.online_match_menu_open);
        EXPECT_TRUE(!show_drawer);
        EXPECT_TRUE(!can_toggle_lab_drawer(fe, false));

        // Toggling off closes overlay + cheatsheet cleanly and re-enables drawer gating
        fe.show_controls_cheatsheet = true;
        EXPECT_TRUE(toggle_online_match_menu(fe, show_drawer, SessionMode::OnlineMatch, false));
        EXPECT_TRUE(!fe.online_match_menu_open);
        EXPECT_TRUE(!fe.show_controls_cheatsheet);
        EXPECT_TRUE(can_toggle_lab_drawer(fe, false));

        // Blocked while results are visible
        EXPECT_TRUE(!toggle_online_match_menu(fe, show_drawer, SessionMode::OnlineMatch, true));
    }

    // Important #2: Ultrawide / 16:10 right-drawer anchoring & 3D gizmo mouse pixel offset
    {
        const PresentationViewport pv_uw = compute_presentation_viewport(3440, 1440);
        float dx = 0.0f;
        float dy = 0.0f;
        compute_right_drawer_origin(pv_uw, 376.0f, 10.0f, 10.0f, dx, dy);
        EXPECT_TRUE(std::fabs(dx - (440.0f + 2560.0f - 376.0f - 10.0f)) < 0.5f);
        EXPECT_TRUE(std::fabs(dy - 10.0f) < 0.5f);

        const PresentationViewport pv_1610 = compute_presentation_viewport(1920, 1200);
        compute_right_drawer_origin(pv_1610, 376.0f, 10.0f, 10.0f, dx, dy);
        EXPECT_TRUE(std::fabs(dx - (1920.0f - 376.0f - 10.0f)) < 0.5f);
        EXPECT_TRUE(std::fabs(dy - 70.0f) < 0.5f);

        float vx = 0.0f;
        float vy = 0.0f;
        translate_mouse_to_viewport_pixels(1000.0f, 500.0f, 1.0f, 1.0f, pv_uw, vx, vy);
        EXPECT_TRUE(std::fabs(vx - 560.0f) < 0.5f);
        EXPECT_TRUE(std::fabs(vy - 500.0f) < 0.5f);
        translate_mouse_to_viewport_pixels(500.0f, 250.0f, 2.0f, 2.0f, pv_uw, vx, vy);
        EXPECT_TRUE(std::fabs(vx - 560.0f) < 0.5f);
        EXPECT_TRUE(std::fabs(vy - 500.0f) < 0.5f);
    }

    // Important #3: Clean Leave Match presentation & cache reset helper
    {
        bool use_names = true;
        bool match_end_rep = true;
        bool lb_fetched = true;
        bool prof_fetched = true;
        std::array<uint8_t, kMaxPlayers> active_colors{3u, 4u, 5u, 0u, 1u, 2u};
        const std::array<uint8_t, kMaxPlayers> local_colors{0u, 1u, 2u, 3u, 4u, 5u};
        reset_online_leave_match_flags(
            use_names, match_end_rep, lb_fetched, prof_fetched, active_colors, local_colors);
        EXPECT_TRUE(!use_names);
        EXPECT_TRUE(!match_end_rep);
        EXPECT_TRUE(!lb_fetched);
        EXPECT_TRUE(!prof_fetched);
        EXPECT_EQ(active_colors[0], static_cast<uint8_t>(0u));
        EXPECT_EQ(active_colors[1], static_cast<uint8_t>(1u));
    }

    // Important #4: Gamepad A/B held during menu dismissal are swallowed until physically released
    {
        InputDriver drv{};
        const uint16_t a_bit = gamepad_bit(GamepadButton::South);
        const uint16_t b_bit = gamepad_bit(GamepadButton::East);
        const uint16_t x_bit = gamepad_bit(GamepadButton::West);
        drv.arm_menu_exit_gamepad_swallow(0, static_cast<uint16_t>(a_bit | b_bit));

        GamepadState gs{};
        gs.buttons = static_cast<uint16_t>(a_bit | b_bit | x_bit);
        drv.update_gamepad_swallow(0, gs.buttons);
        drv.apply_gamepad_swallow(0, gs);
        EXPECT_EQ(gs.buttons, x_bit);  // A and B swallowed; unrelated X passes through

        // Releasing A clears A's swallow bit while B remains swallowed until released
        drv.update_gamepad_swallow(0, b_bit);
        GamepadState gs2{};
        gs2.buttons = static_cast<uint16_t>(a_bit | b_bit);
        drv.apply_gamepad_swallow(0, gs2);
        EXPECT_EQ(gs2.buttons, a_bit);
    }

    // Important #5: Gamepad B cancel returns None when an ImGui Combo/Popup is open
    {
        FrontEndState fe{};
        fe.screen = FrontEndScreen::LocalSetup;
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, false, false, false, false), GamepadCancelAction::BackToTitle);
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, false, false, false, true), GamepadCancelAction::None);

        fe.screen = FrontEndScreen::Online;
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, true, false, false, true), GamepadCancelAction::None);

        fe.screen = FrontEndScreen::Settings;
        EXPECT_EQ(evaluate_gamepad_cancel_action(fe, false, false, false, true), GamepadCancelAction::None);
    }

    // Important #6: Compact gamepad mask labels fit cleanly in cheat-sheet table without clipping
    {
        const auto def_gp = default_gamepad_binding();
        EXPECT_EQ(gamepad_mask_compact_label(def_gp.attack_mask), std::string("A"));
        EXPECT_EQ(gamepad_mask_compact_label(def_gp.special_mask), std::string("B"));
        EXPECT_EQ(gamepad_mask_compact_label(def_gp.shield_mask), std::string("LT / RT"));
        EXPECT_EQ(gamepad_mask_compact_label(def_gp.grab_mask), std::string("LB / RB"));
        EXPECT_TRUE(gamepad_mask_compact_label(def_gp.jump_mask).size() <= 14u);
        EXPECT_TRUE(gamepad_mask_compact_label(def_gp.shield_mask).size() <= 14u);
        EXPECT_TRUE(gamepad_mask_compact_label(def_gp.grab_mask).size() <= 14u);
    }
}

EDGECASE_TEST(test_input_driver_local_defaults_assign_cpu_to_open_slots) {
    InputDriver drv{};
    // With 0 connected gamepads: P1 = KeyboardP1, P2 = CPU Lv 5
    drv.configure_defaults_for_local(2u, false);
    EXPECT_EQ(drv.slots()[0].kind, InputSourceKind::KeyboardP1);
    EXPECT_EQ(drv.slots()[1].kind, InputSourceKind::Cpu);
    EXPECT_EQ(drv.slots()[1].cpu_level, kDefaultCpuLevel);
    EXPECT_EQ(drv.slots()[2].kind, InputSourceKind::None);

    // Expanding to 4P defaults P2..P4 to CPU Lv 5
    drv.configure_defaults_for_local(4u, false);
    EXPECT_EQ(drv.slots()[0].kind, InputSourceKind::KeyboardP1);
    for (std::size_t i = 1u; i < 4u; ++i) {
        EXPECT_EQ(drv.slots()[i].kind, InputSourceKind::Cpu);
        EXPECT_EQ(drv.slots()[i].cpu_level, kDefaultCpuLevel);
    }

    // Manual override on P2 (KeyboardP2) preserved while P3..P4 stay CPU
    drv.slots()[1] = PlayerInputSlot{InputSourceKind::KeyboardP2, 0, false, 5u};
    drv.mark_slot_manually_edited(1u);
    drv.configure_defaults_for_local(4u, true);
    EXPECT_EQ(drv.slots()[1].kind, InputSourceKind::KeyboardP2);
    EXPECT_EQ(drv.slots()[2].kind, InputSourceKind::Cpu);
    EXPECT_EQ(drv.slots()[3].kind, InputSourceKind::Cpu);
}

EDGECASE_TEST(test_session_controller_cpu_suppression_and_live_execution) {
    SessionController sess{};
    sess.set_stage(StageId::Arena);
    sess.set_hazards_enabled(false);
    sess.set_items_mode(ItemsMode::Off);
    sess.reset_match(SessionMode::LocalVersus, 2u, 3u, 0xCAFE1234u, 0u);
    sess.set_cpu_level(0u, 0u);
    sess.set_cpu_level(1u, 6u);
    EXPECT_EQ(sess.cpu_level(0u), static_cast<uint8_t>(0u));
    EXPECT_EQ(sess.cpu_level(1u), static_cast<uint8_t>(6u));

    const Vec2 start_p1 = sess.state().fighters[1].pos;
    const FrameInputs neutral{};
    const DummyConfig dummy{};

    // Calm backdrop behind Local Setup: suppress_cpu = true keeps P2 completely idle!
    for (int f = 0; f < 30; ++f) {
        sess.advance_live_tick(neutral, dummy, 1u, true);
    }
    EXPECT_EQ(sess.state().fighters[1].pos.x.raw, start_p1.x.raw);
    EXPECT_EQ(sess.state().fighters[1].action_state, ActionState::Idle);

    // Entering InMatch (suppress_cpu = false): P2 wakes and actively approaches/attacks P1!
    for (int f = 0; f < 90; ++f) {
        sess.advance_live_tick(neutral, dummy, 1u, false);
    }
    EXPECT_TRUE(sess.state().fighters[1].pos.x != start_p1.x);

    // Live human<->CPU hot-swap off: clearing cpu_level(1) to 0 stops CPU inputs cleanly
    sess.set_cpu_level(1u, 0u);
    EXPECT_EQ(sess.cpu_level(1u), static_cast<uint8_t>(0u));
    for (int f = 0; f < 40; ++f) {
        sess.advance_live_tick(neutral, dummy, 1u, false);
    }
    EXPECT_EQ(sess.state().fighters[1].prev_input, PlayerInput{});
}

EDGECASE_TEST(test_training_lab_cpu_fight_and_di_override) {
    SessionController sess{};
    sess.set_stage(StageId::Arena);
    sess.set_hazards_enabled(false);
    sess.reset_match(SessionMode::TrainingLab, 2u, 0u, 0xBEEF0001u);

    DummyConfig dcfg{};
    dcfg.behavior = DummyBehavior::CpuFight;
    dcfg.cpu_level = 6;
    dcfg.di_mode = DummyDIMode::Neutral;

    const Vec2 start_p1 = sess.state().fighters[1].pos;
    const FrameInputs neutral{};
    for (int f = 0; f < 80; ++f) {
        sess.advance_live_tick(neutral, dcfg, 1u, false);
    }
    EXPECT_TRUE(sess.state().fighters[1].pos.x != start_p1.x);

    // Explicit DI override during Hitstun overrides CpuBrain's own survival DI
    dcfg.di_mode = DummyDIMode::AwayFromCenter;
    // Launch P2 in Training Lab with a strong hit so P2 enters Hitlag/Hitstun on right side
    sess.reset_match(SessionMode::TrainingLab, 2u, 0u, 0xBEEF0002u);
    FrameInputs attack_in{};
    attack_in.players[0].stick_x = 127;
    // Walk P1 close to P2 and strike
    bool saw_overridden_di = false;
    for (int f = 0; f < 160; ++f) {
        FrameInputs in{};
        const Fixed32 dx = sess.state().fighters[1].pos.x - sess.state().fighters[0].pos.x;
        if (abs(dx) > Fixed32::from_ratio(160, 100)) {
            in.players[0].stick_x = (dx.raw >= 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
        } else {
            in.players[0].stick_x = (dx.raw >= 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
            if ((f & 1) == 0) {
                in.players[0].buttons = InputButton::Attack;
            }
        }
        sess.advance_live_tick(in, dcfg, 1u, false);
        const FighterState& p2 = sess.state().fighters[1];
        if (p2.action_state == ActionState::Hitstun) {
            const int8_t expected_away = (p2.pos.x >= Fixed32::zero()) ? static_cast<int8_t>(127)
                                                                       : static_cast<int8_t>(-127);
            if (p2.prev_input.stick_x == expected_away) {
                saw_overridden_di = true;
                break;
            }
        }
    }
    EXPECT_TRUE(saw_overridden_di);
}

EDGECASE_TEST(test_local_slot_label_and_cpu_sync_helper) {
    EXPECT_EQ(format_local_slot_label(0u, 0u, false), std::string("P1"));
    EXPECT_EQ(format_local_slot_label(1u, 5u, false), std::string("P2 CPU-5"));
    EXPECT_EQ(format_local_slot_label(1u, 0u, true), std::string("P2 DUMMY"));
    EXPECT_EQ(format_local_slot_label(3u, 9u, false), std::string("P4 CPU-9"));

    InputDriver drv{};
    drv.configure_defaults_for_local(3u, false);
    drv.slots()[1].cpu_level = 7u;
    drv.slots()[2].kind = InputSourceKind::Cpu;
    drv.slots()[2].cpu_level = 3u;

    SessionController sess{};
    sess.reset_match(SessionMode::LocalVersus, 3u, 3u, 0x4242u);
    sync_input_slots_to_session_cpu(drv.slots(), sess);
    EXPECT_EQ(sess.cpu_level(0u), static_cast<uint8_t>(0u));
    EXPECT_EQ(sess.cpu_level(1u), static_cast<uint8_t>(7u));
    EXPECT_EQ(sess.cpu_level(2u), static_cast<uint8_t>(3u));

    // Flipping slot 1 back to Keyboard clears session cpu_level to 0
    drv.slots()[1].kind = InputSourceKind::KeyboardP2;
    sync_input_slots_to_session_cpu(drv.slots(), sess);
    EXPECT_EQ(sess.cpu_level(1u), static_cast<uint8_t>(0u));
}

EDGECASE_TEST(test_compute_online_header_layout_prevents_overlap) {
    // Wide modal: single row, right group flush to right edge with >= min_gap clearance
    const OnlineHeaderLayout wide = compute_online_header_layout(980.0f, 410.0f, 430.0f, 16.0f);
    EXPECT_TRUE(!wide.two_row);
    EXPECT_TRUE(std::fabs(wide.right_group_x - 550.0f) < 0.01f);
    EXPECT_TRUE(wide.right_group_x >= 410.0f + 16.0f);
    EXPECT_TRUE(wide.right_group_x + 430.0f <= 980.0f + 0.01f);

    // Narrow modal: left + gap + right exceeds content_w -> cleanly wraps to row 2
    const OnlineHeaderLayout narrow = compute_online_header_layout(660.0f, 390.0f, 340.0f, 16.0f);
    EXPECT_TRUE(narrow.two_row);
    EXPECT_TRUE(std::fabs(narrow.right_group_x) < 0.01f);

    // Boundary exact fit: left(400) + gap(16) + right(384) == 800
    const OnlineHeaderLayout exact = compute_online_header_layout(800.0f, 400.0f, 384.0f, 16.0f);
    EXPECT_TRUE(!exact.two_row);
    EXPECT_TRUE(std::fabs(exact.right_group_x - 416.0f) < 0.01f);
}

EDGECASE_TEST(test_resolve_playfield_rect_handles_standard_and_ultrawide) {
    const PresentationViewport uw{320, 0, 1920, 1080};
    const UiPlayfieldRect r_uw = resolve_playfield_rect(uw, 2560.0f, 1080.0f);
    EXPECT_TRUE(std::fabs(r_uw.x - 320.0f) < 0.01f);
    EXPECT_TRUE(std::fabs(r_uw.y - 0.0f) < 0.01f);
    EXPECT_TRUE(std::fabs(r_uw.w - 1920.0f) < 0.01f);
    EXPECT_TRUE(std::fabs(r_uw.h - 1080.0f) < 0.01f);

    const PresentationViewport uninit{0, 0, 0, 0};
    const UiPlayfieldRect r_fb = resolve_playfield_rect(uninit, 1280.0f, 720.0f);
    EXPECT_TRUE(std::fabs(r_fb.x - 0.0f) < 0.01f);
    EXPECT_TRUE(std::fabs(r_fb.y - 0.0f) < 0.01f);
    EXPECT_TRUE(std::fabs(r_fb.w - 1280.0f) < 0.01f);
    EXPECT_TRUE(std::fabs(r_fb.h - 720.0f) < 0.01f);
}

EDGECASE_TEST(test_compute_split_pane_widths_never_overflows) {
    // 720p Lobby body_w = 1044px, 62% split, 12px gap, 200px min right
    const SplitPaneWidths lob = compute_split_pane_widths(1044.0f, 0.62f, 12.0f, 200.0f);
    EXPECT_TRUE(lob.left_w + 12.0f + lob.right_w <= 1044.0f + 0.01f);
    EXPECT_TRUE(lob.right_w >= 200.0f);
    EXPECT_TRUE(lob.left_w > 0.0f);

    // Narrow 680px modal body_w = 644px, 62% split, 12px gap, 260px min right
    const SplitPaneWidths narrow = compute_split_pane_widths(644.0f, 0.62f, 12.0f, 260.0f);
    EXPECT_TRUE(narrow.left_w + 12.0f + narrow.right_w <= 644.0f + 0.01f);
    EXPECT_TRUE(narrow.right_w >= 260.0f - 0.01f);
}

EDGECASE_TEST(test_clamp_round_core_floating_hand_clears_normal_and_puffed_orb) {
    const Vec3f chest{1.0f, 2.0f, 0.0f};
    const Vec3f side_axis{0.0f, 0.0f, 1.0f};

    // 1. Hand inside normal orb (orb_r = 0.45, pad = 0.16 -> min_r = 0.61)
    {
        const Vec3f raw{1.10f, 2.05f, 0.0f};
        const Vec3f out = clamp_round_core_floating_hand(chest, raw, side_axis, 1.0f, 0.45f, 0.16f);
        const float dx = out.x - chest.x;
        const float dy = out.y - chest.y;
        const float dz = out.z - chest.z;
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        EXPECT_TRUE(dist >= 0.609f);
        EXPECT_TRUE(dx > 0.0f && dy > 0.0f && std::fabs(dx - 2.0f * dy) < 0.01f);
    }

    // 2. Degenerate zero-offset hand at exact orb center -> pushed cleanly along side_axis * side_sign
    {
        const Vec3f out = clamp_round_core_floating_hand(chest, chest, side_axis, -1.0f, 0.45f, 0.16f);
        EXPECT_TRUE(std::fabs(out.x - chest.x) < 1e-4f);
        EXPECT_TRUE(std::fabs(out.y - chest.y) < 1e-4f);
        EXPECT_TRUE(std::fabs((out.z - chest.z) - (-0.61f)) < 1e-3f);
    }

    // 3. Hand inside puffed InhaleCarry orb (orb_r = 0.45 * 1.26 = 0.567, pad = 0.16 -> min_r = 0.727)
    {
        const Vec3f raw{1.40f, 2.20f, 0.15f};
        const Vec3f out = clamp_round_core_floating_hand(chest, raw, side_axis, 1.0f, 0.45f * 1.26f, 0.16f);
        const float dx = out.x - chest.x;
        const float dy = out.y - chest.y;
        const float dz = out.z - chest.z;
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        EXPECT_TRUE(dist >= 0.726f);
    }

    // 4. Hand already safely outside orb -> returned unchanged
    {
        const Vec3f raw{1.95f, 2.10f, 0.20f};
        const Vec3f out = clamp_round_core_floating_hand(chest, raw, side_axis, 1.0f, 0.45f, 0.16f);
        EXPECT_TRUE(std::fabs(out.x - raw.x) < 1e-5f);
        EXPECT_TRUE(std::fabs(out.y - raw.y) < 1e-5f);
        EXPECT_TRUE(std::fabs(out.z - raw.z) < 1e-5f);
    }
}

EDGECASE_TEST(test_format_combo_slot_label_disambiguates_duplicate_names) {
    // 1. Unique roster -> returns bare name unchanged
    {
        const std::array<std::string, 3> names = {"Vanguard", "Striker", "Custom 1"};
        EXPECT_EQ(format_combo_slot_label(names.data(), names.size(), 0u), std::string("Vanguard"));
        EXPECT_EQ(format_combo_slot_label(names.data(), names.size(), 1u), std::string("Striker"));
        EXPECT_EQ(format_combo_slot_label(names.data(), names.size(), 2u), std::string("Custom 1"));
    }

    // 2. Duplicate roster -> appends "(Slot #)" ONLY to duplicated names; unique entries unchanged
    {
        const std::array<std::string, 4> names = {"Vanguard", "Striker", "Striker", "Zephyr"};
        EXPECT_EQ(format_combo_slot_label(names.data(), names.size(), 0u), std::string("Vanguard"));
        EXPECT_EQ(format_combo_slot_label(names.data(), names.size(), 1u), std::string("Striker (Slot 2)"));
        EXPECT_EQ(format_combo_slot_label(names.data(), names.size(), 2u), std::string("Striker (Slot 3)"));
        EXPECT_EQ(format_combo_slot_label(names.data(), names.size(), 3u), std::string("Zephyr"));
    }

    // 3. Empty name falls back cleanly to "Slot #"
    {
        const std::array<std::string, 3> names = {"Arena", "", "Spire"};
        EXPECT_EQ(format_combo_slot_label(names.data(), names.size(), 1u), std::string("Slot 2"));
    }
}

EDGECASE_TEST(test_training_lab_autoreset_preserves_damage_while_swallowed_and_spitstar) {
    SessionController sess{};
    sess.set_stage(StageId::FinalGrid);
    sess.set_hazards_enabled(false);
    sess.set_items_mode(ItemsMode::Off);
    sess.set_player_character(0u, CharacterId::Zephyr);
    sess.set_player_character(1u, CharacterId::Base);
    sess.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x6755u);

    // Put P1 at 50% damage and capture P1 into InhaleCarry via live NeutralSpecial!
    DummyConfig dcfg{};
    dcfg.behavior = DummyBehavior::Stand;
    dcfg.damage_mode = DummyDamageMode::AutoReset;
    dcfg.reset_damage_percent = 0;

    // Walk P0 Zephyr up to P1 Base, deal damage, wait for idle, and inhale into InhaleCarry!
    for (int f = 0; f < 160; ++f) {
        FrameInputs in{};
        const Fixed32 dx = sess.state().fighters[1].pos.x - sess.state().fighters[0].pos.x;
        if (abs(dx) > Fixed32::from_ratio(115, 100)) {
            in.players[0].stick_x = (dx.raw >= 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
        } else if (sess.state().fighters[1].damage < Fixed32::from_int(3)) {
            if ((f & 1) == 0) {
                in.players[0].buttons = InputButton::Attack;
            }
        } else if (sess.state().fighters[0].action_state == ActionState::Attack &&
                   sess.state().fighters[0].active_move_id == static_cast<uint16_t>(MoveId::NeutralSpecial)) {
            in.players[0].buttons = InputButton::Special;
        } else if (sess.state().fighters[0].action_state != ActionState::InhaleCarry &&
                   sess.state().fighters[0].action_state != ActionState::Attack) {
            in.players[0].buttons = InputButton::Special;
        }
        sess.advance_live_tick(in, dcfg, 1u, false);
        if (sess.state().fighters[0].action_state == ActionState::InhaleCarry) {
            break;
        }
    }
    EXPECT_EQ(sess.state().fighters[0].action_state, ActionState::InhaleCarry);
    EXPECT_EQ(sess.state().fighters[1].action_state, ActionState::Swallowed);
    const Fixed32 dmg_on_capture = sess.state().fighters[1].damage;
    EXPECT_TRUE(dmg_on_capture > Fixed32::zero());

    // Hold calmly for 55 ticks (> 45f AutoReset calm window) — AutoReset MUST NOT clear damage while Swallowed!
    for (int f = 0; f < 55; ++f) {
        sess.advance_live_tick(FrameInputs{}, dcfg, 1u, false);
    }
    EXPECT_EQ(sess.state().fighters[1].action_state, ActionState::Swallowed);
    EXPECT_EQ(sess.state().fighters[1].damage.raw, dmg_on_capture.raw);

    // Spit P1 into SpitStar (+10% damage) and hold 20 ticks — AutoReset MUST NOT clear damage in SpitStar!
    FrameInputs spit{};
    spit.players[0].buttons = InputButton::Attack;
    sess.advance_live_tick(spit, dcfg, 1u, false);
    EXPECT_EQ(sess.state().fighters[1].action_state, ActionState::SpitStar);
    const Fixed32 dmg_on_spit = sess.state().fighters[1].damage;
    EXPECT_EQ(dmg_on_spit.raw, (dmg_on_capture + Fixed32::from_int(10)).raw);
    for (int f = 0; f < 18; ++f) {
        sess.advance_live_tick(FrameInputs{}, dcfg, 1u, false);
        EXPECT_EQ(sess.state().fighters[1].damage.raw, dmg_on_spit.raw);
    }
}

EDGECASE_TEST(test_pass68_zephyr_orb_and_boot_mesh_polish) {
    // 1. Zephyr (Floaty): side shoulder-socket cubes removed AND dual eyes conform flush to geodesic orb
    {
        const ArchetypeMeshKitData zkit = build_archetype_mesh_kit(AnimStyle::Floaty);
        bool saw_emissive_eyes = false;
        for (const SculptedSubMesh& sm : zkit.chest) {
            // Leftover side shoulder cubes were the Accent submesh protruding at |z| > 0.415
            EXPECT_TRUE(sm.role != ArmorMaterialRole::Accent);
            if (sm.role == ArmorMaterialRole::Emissive) {
                saw_emissive_eyes = true;
                EXPECT_TRUE(sm.vertices.size() >= 24u);
                float max_r_norm = 0.0f;
                for (const MeshVertex& v : sm.vertices) {
                    const float nx = v.px / 0.445f;
                    const float ny = (v.py + 0.01f) / 0.435f;
                    const float nz = v.pz / 0.430f;
                    const float r_norm = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (r_norm > max_r_norm) {
                        max_r_norm = r_norm;
                    }
                    // Every eye vertex must stay tightly pinned to the orb (no protruding corners > 1.07)
                    EXPECT_TRUE(r_norm <= 1.07f);
                    // Unit-length outward/bevel normals
                    const float nl = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
                    EXPECT_TRUE(std::fabs(nl - 1.0f) < 1e-3f);
                }
                // Front face sits cleanly proud of the geodesic facets (no z-fighting)
                EXPECT_TRUE(max_r_norm >= 1.015f);
            }
        }
        EXPECT_TRUE(saw_emissive_eyes);
    }

    // 2. All 6 archetypes: seamless shin-to-ankle reach + enlarged low-cut sculpted boots (no high-top break)
    static constexpr std::array<AnimStyle, 6> kStyles = {
        AnimStyle::Balanced, AnimStyle::Rushdown, AnimStyle::Spacie,
        AnimStyle::Floaty, AnimStyle::Heavy, AnimStyle::Siege,
    };
    for (AnimStyle st : kStyles) {
        const ArchetypeMeshKitData kit = build_archetype_mesh_kit(st);

        float shin_max_y = -10.0f;
        for (const SculptedSubMesh& sm : kit.shin) {
            for (const MeshVertex& v : sm.vertices) {
                if (v.py > shin_max_y) {
                    shin_max_y = v.py;
                }
            }
        }
        // Shin tapers all the way down into the ankle joint (closes old 0.28 gap)
        EXPECT_TRUE(shin_max_y >= 0.42f);

        float foot_min_x = 10.0f;
        float foot_max_x = -10.0f;
        float foot_min_y = 10.0f;
        float foot_max_y = -10.0f;
        for (const SculptedSubMesh& sm : kit.foot) {
            for (const MeshVertex& v : sm.vertices) {
                if (v.px < foot_min_x) foot_min_x = v.px;
                if (v.px > foot_max_x) foot_max_x = v.px;
                if (v.py < foot_min_y) foot_min_y = v.py;
                if (v.py > foot_max_y) foot_max_y = v.py;
            }
        }
        // Flat sole flush on floor, enlarged boot footprint (>= 0.31u), low-cut collar (<= 0.155u, no stovepipe high-top)
        EXPECT_TRUE(foot_min_y >= -0.002f && foot_min_y <= 0.002f);
        EXPECT_TRUE((foot_max_x - foot_min_x) >= 0.31f);
        EXPECT_TRUE(foot_max_y <= 0.155f);
    }
}

EDGECASE_TEST(test_pass70_autoload_protects_builtin_esper_slot_and_defaults) {
    const ContentMetadata meta_def = ContentMetadata::defaults();
    EXPECT_EQ(meta_def.character_names.size(), static_cast<std::size_t>(15u));
    EXPECT_EQ(meta_def.character_names[6], std::string("Esper"));
    EXPECT_EQ(meta_def.character_names[7], std::string("Civic"));
    EXPECT_EQ(meta_def.character_names[8], std::string("Fluxo"));
    EXPECT_EQ(meta_def.character_names[9], std::string("Custom 1"));
    EXPECT_EQ(meta_def.character_names[14], std::string("Custom 6"));
    EXPECT_EQ(std::string(anim_style_name(AnimStyle::Psychic)), std::string("Psychic"));
    EXPECT_EQ(std::string(special_behavior_name(SpecialBehavior::BlasterChargeOrMelee)), std::string("BlasterChargeOrMelee"));
    EXPECT_EQ(std::string(special_behavior_name(SpecialBehavior::PsiFlash)), std::string("PsiFlash"));
    EXPECT_EQ(std::string(special_behavior_name(SpecialBehavior::PsiBurn)), std::string("PsiBurn"));
    EXPECT_EQ(std::string(special_behavior_name(SpecialBehavior::PsiRocket)), std::string("PsiRocket"));
    EXPECT_EQ(std::string(special_behavior_name(SpecialBehavior::PsiMagnet)), std::string("PsiMagnet"));

    const std::string tmp_root = "edgecase_test_data_pass70_protect";
    std::error_code ec;
    std::filesystem::remove_all(tmp_root, ec);

    CharacterDef custom_ch = SimRules::defaults().character(CharacterId::Titan);
    custom_ch.max_jumps = 6u;
    EXPECT_TRUE(save_character_file(tmp_root + "/characters", "TriesSlotSix", custom_ch, 6));

    SimRules rules = SimRules::defaults();
    ContentMetadata meta = ContentMetadata::defaults();
    autoload_custom_content(tmp_root, rules, meta);

    // Built-in Esper (slot 6) MUST be untouched; custom JSON remaps to Custom1 (slot 7)!
    EXPECT_EQ(meta.character_names[static_cast<std::size_t>(CharacterId::Esper)], std::string("Esper"));
    EXPECT_EQ(rules.character(CharacterId::Esper).anim_style, AnimStyle::Psychic);
    EXPECT_EQ(meta.character_names[static_cast<std::size_t>(CharacterId::Custom1)], std::string("TriesSlotSix"));
    EXPECT_EQ(rules.character(CharacterId::Custom1).max_jumps, static_cast<uint8_t>(6u));
    std::filesystem::remove_all(tmp_root, ec);
}

EDGECASE_TEST(test_pass70_esper_mesh_and_asymmetric_camera) {
    // 1. Esper silhouette & Concept A mesh kit integrity
    const FighterSilhouetteSpec sil = fighter_silhouette_for(AnimStyle::Psychic);
    EXPECT_EQ(sil.accessory, HeadAccessory::CyberCap);
    EXPECT_TRUE(sil.torso_rx > 0.05f && sil.chest_rx > 0.05f);
    EXPECT_TRUE(sil.head_sx > 0.05f && sil.foot_len > 0.20f);
    EXPECT_TRUE(!sil.round_core);

    const ArchetypeMeshKitData kit = build_archetype_mesh_kit(AnimStyle::Psychic);
    auto check_submeshes = [](const std::vector<SculptedSubMesh>& parts) {
        EXPECT_TRUE(!parts.empty());
        std::size_t total_verts = 0u;
        for (const SculptedSubMesh& sm : parts) {
            EXPECT_TRUE(!sm.vertices.empty());
            EXPECT_TRUE((sm.vertices.size() % 3u) == 0u);
            for (const MeshVertex& v : sm.vertices) {
                EXPECT_TRUE(std::isfinite(v.px) && std::isfinite(v.py) && std::isfinite(v.pz));
                EXPECT_TRUE(std::isfinite(v.nx) && std::isfinite(v.ny) && std::isfinite(v.nz));
                const float nlen = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
                EXPECT_TRUE(std::fabs(nlen - 1.0f) < 1e-2f);
            }
            total_verts += sm.vertices.size();
        }
        EXPECT_TRUE(total_verts >= 12u);
    };
    check_submeshes(kit.head);
    check_submeshes(kit.head_accessory);
    check_submeshes(kit.chest);
    check_submeshes(kit.back_gear);
    check_submeshes(kit.pelvis);
    check_submeshes(kit.upper_arm);
    check_submeshes(kit.forearm);
    check_submeshes(kit.hand);
    check_submeshes(kit.thigh);
    check_submeshes(kit.shin);
    check_submeshes(kit.foot);

    // Esper back_gear includes Obsidian pack/halo arcs, Accent node collars, and Emissive 8-node Psi-Halo
    bool bg_obs = false, bg_acc = false, bg_emi = false;
    for (const SculptedSubMesh& sm : kit.back_gear) {
        if (sm.role == ArmorMaterialRole::Obsidian) bg_obs = true;
        if (sm.role == ArmorMaterialRole::Accent) bg_acc = true;
        if (sm.role == ArmorMaterialRole::Emissive) bg_emi = true;
    }
    EXPECT_TRUE(bg_obs && bg_acc && bg_emi);

    // Esper boot & shin invariants matching pass 6.8 polish
    float shin_max_y = -10.0f;
    for (const SculptedSubMesh& sm : kit.shin) {
        for (const MeshVertex& v : sm.vertices) {
            shin_max_y = std::max(shin_max_y, v.py);
        }
    }
    EXPECT_TRUE(shin_max_y >= 0.42f);

    float foot_min_x = 10.0f, foot_max_x = -10.0f, foot_min_y = 10.0f, foot_max_y = -10.0f;
    bool foot_has_emissive_sole = false;
    for (const SculptedSubMesh& sm : kit.foot) {
        if (sm.role == ArmorMaterialRole::Emissive) {
            foot_has_emissive_sole = true;
        }
        for (const MeshVertex& v : sm.vertices) {
            foot_min_x = std::min(foot_min_x, v.px);
            foot_max_x = std::max(foot_max_x, v.px);
            foot_min_y = std::min(foot_min_y, v.py);
            foot_max_y = std::max(foot_max_y, v.py);
        }
    }
    EXPECT_TRUE(foot_has_emissive_sole);
    EXPECT_TRUE(foot_min_y >= -0.002f && foot_min_y <= 0.002f);
    EXPECT_TRUE((foot_max_x - foot_min_x) >= 0.31f);
    EXPECT_TRUE(foot_max_y <= 0.155f);

    // Copied headgear for Zephyr (for_round_core=true) and humanoid (false)
    const std::vector<SculptedSubMesh> gear_round = build_copied_headgear_meshes(AnimStyle::Psychic, true);
    const std::vector<SculptedSubMesh> gear_std = build_copied_headgear_meshes(AnimStyle::Psychic, false);
    check_submeshes(gear_round);
    check_submeshes(gear_std);
    for (const SculptedSubMesh& sm : gear_round) {
        for (const MeshVertex& v : sm.vertices) {
            EXPECT_TRUE(v.py >= -0.05f);
        }
    }

    // Esper signature emerald-mint accent color (#22E58B) without perturbing player_accent_color(0..5)
    const auto esp_col = character_signature_accent(CharacterId::Esper);
    EXPECT_TRUE(std::fabs(esp_col[0] - 0.133f) < 0.01f);
    EXPECT_TRUE(std::fabs(esp_col[1] - 0.898f) < 0.01f);
    EXPECT_TRUE(std::fabs(esp_col[2] - 0.545f) < 0.01f);

    // Canonical Spire layout still matches with 4 platforms
    const SimRules& rules = default_rules();
    EXPECT_EQ(rules.stage(StageId::Spire).platform_count, static_cast<uint8_t>(4u));
    EXPECT_TRUE(stage_matches_canonical_layout(StageId::Spire, rules.stage(StageId::Spire)));

    // 2. ArenaCamera asymmetric zoom damping: zoom OUT > 2x faster than zoom IN over dt=0.05s
    const StageDef& arena = rules.stage(StageId::Arena);
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Esper, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    GameState mid_s = init_game_state(1u, 2u, roster, 0u, rules);
    mid_s.fighters[0].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
    mid_s.fighters[1].pos = Vec2{Fixed32::from_int(6), Fixed32::zero()};
    ArenaCamera cam_out{};
    cam_out.update(mid_s, arena, 0.0f);
    const float z0 = cam_out.eye().z;
    GameState far_s = mid_s;
    far_s.fighters[0].pos = Vec2{Fixed32::from_int(-18), Fixed32::zero()};
    far_s.fighters[1].pos = Vec2{Fixed32::from_int(18), Fixed32::zero()};
    cam_out.update(far_s, arena, 0.05f);
    const float dz_out = cam_out.eye().z - z0;

    ArenaCamera cam_in{};
    cam_in.update(mid_s, arena, 0.0f);
    GameState close_s = mid_s;
    close_s.fighters[0].pos = Vec2{Fixed32::from_int(-1), Fixed32::zero()};
    close_s.fighters[1].pos = Vec2{Fixed32::from_int(1), Fixed32::zero()};
    cam_in.update(close_s, arena, 0.05f);
    const float dz_in = z0 - cam_in.eye().z;
    EXPECT_TRUE(dz_out > 0.5f);
    EXPECT_TRUE(dz_in > 0.05f);
    EXPECT_TRUE(dz_out > dz_in * 2.0f);

    // 3. ArenaCamera post-KO hold (0.35s) + KoDelay exclusion from framing box
    GameState wide_ko = mid_s;
    wide_ko.fighters[0].pos = Vec2{Fixed32::from_int(-1), Fixed32::zero()};
    wide_ko.fighters[1].pos = Vec2{Fixed32::from_int(22), Fixed32::zero()};
    ArenaCamera cam_ko{};
    cam_ko.update(wide_ko, arena, 0.0f);
    const float z_before_ko = cam_ko.eye().z;
    wide_ko.fighters[1].action_state = ActionState::KoDelay;
    wide_ko.fighters[1].pos = Vec2{Fixed32::from_int(42), Fixed32::from_int(30)};  // Offscreen KO coord
    // Step 0.25s (< 0.35s hold): z must NOT zoom in and must NOT snap out to (42, 30) or instantly snap to -1!
    for (int f = 0; f < 15; ++f) {
        cam_ko.update(wide_ko, arena, 1.0f / 60.0f);
    }
    EXPECT_TRUE(std::fabs(cam_ko.eye().z - z_before_ko) < 0.05f);
    // Initial center was (22 + (-1)) / 2 = 10.5; gentle 3.0/s XY damping eases smoothly toward -1 (~4.4)
    EXPECT_TRUE(cam_ko.target().x > 2.5f && cam_ko.target().x < 9.5f);
    // Step another 0.45s (past 0.35s hold): z now glides smoothly inward!
    for (int f = 0; f < 27; ++f) {
        cam_ko.update(wide_ko, arena, 1.0f / 60.0f);
    }
    EXPECT_TRUE(cam_ko.eye().z < z_before_ko - 1.5f);

    // 4. ArenaCamera tracks wide fighters ±13.0u beyond floor edges with eye.z <= 52.5f
    GameState edge_s = mid_s;
    const float fx_min = static_cast<float>(arena.floor_x_min.raw) / 65536.0f;
    const float fx_max = static_cast<float>(arena.floor_x_max.raw) / 65536.0f;
    edge_s.fighters[0].pos = Vec2{Fixed32::from_int(static_cast<int>(fx_min - 13.0f)), Fixed32::zero()};
    edge_s.fighters[1].pos = Vec2{Fixed32::from_int(static_cast<int>(fx_max + 13.0f)), Fixed32::zero()};
    ArenaCamera cam_edge{};
    cam_edge.update(edge_s, arena, 0.0f);
    EXPECT_TRUE(cam_edge.eye().z > 42.0f);
    EXPECT_TRUE(cam_edge.eye().z <= 52.5f);

    // 5. VfxSystem spawns finite particles/rings on StrongCharge hit, SuperFlash, PsiFlash burst, Ultimate
    const std::array<uint8_t, kMaxPlayers> cslots = {0u, 1u, 2u, 3u, 4u, 5u};
    auto check_vfx_finite = [](const VfxSystem& fx) {
        for (const VfxParticle& p : fx.particles()) {
            if (!p.active) continue;
            EXPECT_TRUE(std::isfinite(p.pos.x) && std::isfinite(p.pos.y) && std::isfinite(p.pos.z));
            EXPECT_TRUE(std::isfinite(p.vel.x) && std::isfinite(p.vel.y) && std::isfinite(p.vel.z));
        }
        for (const VfxRing& r : fx.rings()) {
            if (!r.active) continue;
            EXPECT_TRUE(std::isfinite(r.pos.x) && std::isfinite(r.pos.y) && std::isfinite(r.end_radius));
        }
    };

    // StrongCharge hit
    {
        VfxSystem fx{};
        GameState prev = mid_s;
        GameState curr = mid_s;
        prev.fighters[0].action_state = ActionState::StrongCharge;
        prev.fighters[0].strong_charge = 45u;
        curr.frame = 2u;
        curr.fighters[0].action_state = ActionState::Attack;
        curr.fighters[0].strong_charge = 45u;
        curr.fighters[1].damage = Fixed32::from_int(22);
        curr.fighters[1].last_hit_by = 0;
        curr.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(9, 10), Fixed32::from_ratio(5, 10)};
        fx.on_state_step(prev, curr, rules, cslots);
        EXPECT_TRUE(fx.active_ring_count() >= 2u);
        EXPECT_TRUE(fx.active_particle_count() >= 8u);
        check_vfx_finite(fx);
    }
    // SuperFlash + Ultimate activation
    {
        VfxSystem fx{};
        GameState prev = mid_s;
        GameState curr = mid_s;
        curr.frame = 2u;
        curr.stage.super_flash_frames = 18u;
        curr.fighters[1].action_state = ActionState::Ultimate;
        curr.fighters[1].special_phase = 0u;
        fx.on_state_step(prev, curr, rules, cslots);
        EXPECT_TRUE(fx.active_ring_count() >= 1u);
        EXPECT_TRUE(fx.active_particle_count() >= 6u);
        check_vfx_finite(fx);
    }
    // PsiFlash detonation burst
    {
        VfxSystem fx{};
        GameState prev = mid_s;
        GameState curr = mid_s;
        prev.fighters[1].action_state = ActionState::Attack;
        prev.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        prev.fighters[1].special_phase = 0u;
        prev.projectiles[0].active = 1u;
        prev.projectiles[0].owner = 1;
        prev.projectiles[0].move_id = kProjMoveIdPsiFlash;
        prev.projectiles[0].pos = Vec2{Fixed32::from_int(3), Fixed32::from_int(2)};
        prev.projectiles[0].flags = make_proj_flags(CharacterId::Esper, 0u);
        curr.frame = 2u;
        curr.fighters[1] = prev.fighters[1];
        curr.fighters[1].special_phase = 1u;
        curr.fighters[1].release_charge = 50u;
        curr.fighters[1].special_flags = kSpecialFlagSpecialBurst;
        curr.projectiles[0] = prev.projectiles[0];
        curr.projectiles[0].lifetime_frames = 7u;
        fx.on_state_step(prev, curr, rules, cslots);
        EXPECT_TRUE(fx.active_ring_count() >= 1u);
        EXPECT_TRUE(fx.active_particle_count() >= 6u);
        check_vfx_finite(fx);
    }
}

EDGECASE_TEST(test_pass70_blaster_transform_orthogonality_and_muzzle_alignment) {
    // 1. Holstered blaster transform stays strictly orthonormal (zero shear!) across arbitrary anchor rotations
    auto verify_orthonormal_pos_det = [](const RenderBoneTransform& bt) {
        const auto& r = bt.rot;
        const Vec3f c0{r[0], r[3], r[6]};
        const Vec3f c1{r[1], r[4], r[7]};
        const Vec3f c2{r[2], r[5], r[8]};
        auto dot3 = [](Vec3f a, Vec3f b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
        EXPECT_TRUE(std::fabs(dot3(c0, c0) - 1.0f) < 1e-4f);
        EXPECT_TRUE(std::fabs(dot3(c1, c1) - 1.0f) < 1e-4f);
        EXPECT_TRUE(std::fabs(dot3(c2, c2) - 1.0f) < 1e-4f);
        EXPECT_TRUE(std::fabs(dot3(c0, c1)) < 1e-4f);
        EXPECT_TRUE(std::fabs(dot3(c0, c2)) < 1e-4f);
        EXPECT_TRUE(std::fabs(dot3(c1, c2)) < 1e-4f);
        const float det =
            c0.x * (c1.y * c2.z - c1.z * c2.y) -
            c1.x * (c0.y * c2.z - c0.z * c2.y) +
            c2.x * (c0.y * c1.z - c0.z * c1.y);
        EXPECT_TRUE(std::fabs(det - 1.0f) < 1e-4f);
    };

    const float mod = 1.15f;
    RenderBoneTransform id_anchor{};
    id_anchor.pos = Vec3f{2.0f, 1.0f, 0.0f};
    const RenderBoneTransform hol_id = compute_builtin_blaster_transform(id_anchor, Vec3f{0.1f, 0.0f, 0.0f}, mod, true);
    verify_orthonormal_pos_det(hol_id);
    // Holstered barrel (+X column) points strongly downward (-Y)
    EXPECT_TRUE(hol_id.rot[3] < -0.90f);

    // Non-trivial yaw/facing=-1 anchor (180 deg around Y)
    RenderBoneTransform flipped_anchor{};
    flipped_anchor.pos = Vec3f{-3.0f, 2.5f, 0.0f};
    flipped_anchor.rot = {
        -1.0f, 0.0f,  0.0f,
         0.0f, 1.0f,  0.0f,
         0.0f, 0.0f, -1.0f,
    };
    const RenderBoneTransform hol_flip = compute_builtin_blaster_transform(flipped_anchor, Vec3f{}, mod, true);
    verify_orthonormal_pos_det(hol_flip);
    EXPECT_TRUE(hol_flip.rot[3] < -0.90f);

    // 2. Unholstered charging muzzle orb center matches exact muzzle sub-part barrel tip (base_off + {0.31, 0.025, 0})
    const RenderBoneTransform act_id = compute_builtin_blaster_transform(id_anchor, Vec3f{}, mod, false);
    verify_orthonormal_pos_det(act_id);
    const Vec3f muz_id = transform_bone_local_point(act_id, Vec3f{0.31f * mod, 0.025f * mod, 0.0f});
    EXPECT_TRUE(std::fabs(muz_id.x - (2.0f + 0.41f * mod)) < 1e-4f);
    EXPECT_TRUE(std::fabs(muz_id.y - (1.0f + 0.035f * mod)) < 1e-4f);
    EXPECT_TRUE(std::fabs(muz_id.z - (0.06f * mod)) < 1e-4f);

    // Flipped anchor transforms both base_off and muzzle local Y/Z cleanly
    const RenderBoneTransform act_flip = compute_builtin_blaster_transform(flipped_anchor, Vec3f{}, mod, false);
    const Vec3f muz_flip = transform_bone_local_point(act_flip, Vec3f{0.31f * mod, 0.025f * mod, 0.0f});
    EXPECT_TRUE(std::fabs(muz_flip.x - (-3.0f - 0.41f * mod)) < 1e-4f);
    EXPECT_TRUE(std::fabs(muz_flip.y - (2.5f + 0.035f * mod)) < 1e-4f);
    EXPECT_TRUE(std::fabs(muz_flip.z - (-0.06f * mod)) < 1e-4f);
}

EDGECASE_TEST(test_pass70_voice_callouts_dual_channel_and_countdown_audio) {
    // 1. AudioSettings::voice_callouts_enabled JSON round-trip (true/false) + legacy fallback -> true
    {
        const std::filesystem::path tmp_dir =
            std::filesystem::temp_directory_path() / "edgecase_test_pass70_audio_cfg";
        std::error_code ec{};
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        const std::string cfg_path = (tmp_dir / "audio.json").string();
        AudioSettings cfg = AudioSettings::defaults();
        EXPECT_TRUE(cfg.voice_callouts_enabled);

        cfg.voice_callouts_enabled = false;
        cfg.announcer_enabled = true;
        cfg.announcer_volume = 0.77f;
        EXPECT_TRUE(save_audio_config_file(cfg_path, cfg));

        AudioSettings loaded_false{};
        EXPECT_TRUE(load_audio_config_file(cfg_path, loaded_false));
        EXPECT_TRUE(!loaded_false.voice_callouts_enabled);
        EXPECT_TRUE(loaded_false.announcer_enabled);
        EXPECT_TRUE(std::fabs(loaded_false.announcer_volume - 0.77f) < 1e-4f);

        cfg.voice_callouts_enabled = true;
        EXPECT_TRUE(save_audio_config_file(cfg_path, cfg));
        AudioSettings loaded_true{};
        EXPECT_TRUE(load_audio_config_file(cfg_path, loaded_true));
        EXPECT_TRUE(loaded_true.voice_callouts_enabled);

        // Legacy audio.json omitting "voice_callouts_enabled" must default to true
        const std::string legacy_path = (tmp_dir / "legacy_audio.json").string();
        {
            std::ofstream ofs(legacy_path, std::ios::binary | std::ios::trunc);
            ofs << R"({"version":1,"master_muted":false,"master_volume":0.8,"sfx_volume":0.9,"music_enabled":true,"music_volume":0.4,"announcer_enabled":true,"announcer_volume":0.6})";
        }
        AudioSettings loaded_legacy{};
        loaded_legacy.voice_callouts_enabled = false;
        EXPECT_TRUE(load_audio_config_file(legacy_path, loaded_legacy));
        EXPECT_TRUE(loaded_legacy.voice_callouts_enabled);

        std::filesystem::remove_all(tmp_dir, ec);
    }

    // 2. AnnouncerCue countdown labels + all 16 FighterCalloutCue labels & VoiceSynth rendering
    EXPECT_EQ(std::string(announcer_cue_label(AnnouncerCue::Three)), std::string("THREE!"));
    EXPECT_EQ(std::string(announcer_cue_label(AnnouncerCue::Two)), std::string("TWO!"));
    EXPECT_EQ(std::string(announcer_cue_label(AnnouncerCue::One)), std::string("ONE!"));
    const FighterCalloutCue all_callouts[] = {
        FighterCalloutCue::VanguardAegis,
        FighterCalloutCue::VanguardUltimate,
        FighterCalloutCue::StrikerPowerPunch,
        FighterCalloutCue::StrikerUltimate,
        FighterCalloutCue::BlitzRush,
        FighterCalloutCue::BlitzUltimate,
        FighterCalloutCue::ZephyrDrop,
        FighterCalloutCue::ZephyrUltimate,
        FighterCalloutCue::TitanMegaton,
        FighterCalloutCue::TitanUltimate,
        FighterCalloutCue::QuakeAnchor,
        FighterCalloutCue::QuakeUltimate,
        FighterCalloutCue::EsperPsiFlash,
        FighterCalloutCue::EsperPsiBurn,
        FighterCalloutCue::EsperPsiRocket,
        FighterCalloutCue::EsperUltimate,
    };
    EXPECT_EQ(std::string(fighter_callout_label(FighterCalloutCue::None)), std::string(""));
    for (FighterCalloutCue cc : all_callouts) {
        const char* lbl = fighter_callout_label(cc);
        EXPECT_TRUE(lbl != nullptr && lbl[0] != '\0');
        VoiceSynth vs{};
        vs.trigger_callout(cc);
        EXPECT_TRUE(vs.is_active());
        EXPECT_EQ(vs.active_callout(), cc);
        float peak = 0.0f;
        for (int i = 0; i < 4096; ++i) {
            float l = 0.0f, r = 0.0f;
            vs.render_frame(l, r);
            EXPECT_TRUE(std::isfinite(l) && std::isfinite(r));
            EXPECT_TRUE(l >= -1.0f && l <= 1.0f && r >= -1.0f && r <= 1.0f);
            peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
        }
        EXPECT_TRUE(peak > 0.01f);
    }

    // 3. Dual-channel concurrency: fighter callouts NEVER cancel or silence active announcer cues
    {
        FeelAudio audio{};
        audio.trigger_announcer(AnnouncerCue::KO);
        EXPECT_TRUE(audio.is_announcer_active());
        EXPECT_EQ(audio.active_announcer_cue(), AnnouncerCue::KO);

        audio.trigger_callout(FighterCalloutCue::StrikerPowerPunch);
        EXPECT_TRUE(audio.is_announcer_active());
        EXPECT_EQ(audio.active_announcer_cue(), AnnouncerCue::KO);
        EXPECT_TRUE(audio.is_callout_active());
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::StrikerPowerPunch);

        audio.trigger_callout(FighterCalloutCue::EsperPsiFlash);
        EXPECT_TRUE(audio.is_announcer_active());
        EXPECT_EQ(audio.active_announcer_cue(), AnnouncerCue::KO);
        EXPECT_TRUE(audio.is_callout_active());
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::EsperPsiFlash);

        std::array<float, 4096 * 2> stereo{};
        audio.mix_stereo_frames(stereo.data(), 4096u);
        float peak = 0.0f;
        for (float s : stereo) {
            EXPECT_TRUE(std::isfinite(s));
            EXPECT_TRUE(s >= -1.05f && s <= 1.05f);
            peak = std::max(peak, std::fabs(s));
        }
        EXPECT_TRUE(peak > 0.02f);
        EXPECT_TRUE(audio.is_announcer_active());
        EXPECT_TRUE(audio.is_callout_active());
    }

    // 4. voice_callouts_enabled == false silences callouts while announcer still plays cleanly
    {
        FeelAudio audio{};
        AudioSettings cfg = AudioSettings::defaults();
        cfg.announcer_enabled = true;
        cfg.voice_callouts_enabled = false;
        audio.set_settings(cfg);

        audio.trigger_announcer(AnnouncerCue::KO);
        audio.trigger_callout(FighterCalloutCue::EsperUltimate);
        EXPECT_TRUE(audio.is_announcer_active());
        EXPECT_EQ(audio.active_announcer_cue(), AnnouncerCue::KO);
        EXPECT_TRUE(!audio.is_callout_active());

        std::array<float, 2048 * 2> stereo{};
        audio.mix_stereo_frames(stereo.data(), 2048u);
        float peak = 0.0f;
        for (float s : stereo) {
            EXPECT_TRUE(std::isfinite(s));
            peak = std::max(peak, std::fabs(s));
        }
        EXPECT_TRUE(peak > 0.01f);

        // Conversely: announcer_enabled == false while voice_callouts_enabled == true still plays callout!
        cfg.announcer_enabled = false;
        cfg.voice_callouts_enabled = true;
        audio.set_settings(cfg);
        EXPECT_TRUE(!audio.is_announcer_active());
        audio.trigger_announcer(AnnouncerCue::KO);
        audio.trigger_callout(FighterCalloutCue::TitanMegaton);
        EXPECT_TRUE(!audio.is_announcer_active());
        EXPECT_TRUE(audio.is_callout_active());
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::TitanMegaton);

        std::array<float, 2048 * 2> stereo2{};
        audio.mix_stereo_frames(stereo2.data(), 2048u);
        float peak2 = 0.0f;
        for (float s : stereo2) {
            EXPECT_TRUE(std::isfinite(s));
            peak2 = std::max(peak2, std::fabs(s));
        }
        EXPECT_TRUE(peak2 > 0.01f);
    }

    // 5. FeelAudio::on_state_step transitions (countdown, KoDelay, StrongCharge, holster, BlasterCharge, SuperFlash, Ultimates, Esper, copy)
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Esper, CharacterId::Striker, CharacterId::Blitz,
        CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake,
    };
    const GameState base = init_game_state(1u, 2u, roster, 4u, StageId::Arena, rules);

    // 5a. Countdown 180->179 (Three), 120->119 (Two), 60->59 (One), 1->0 (Fight)
    {
        FeelAudio audio{};
        auto step_cd = [&](uint8_t p_cd, uint8_t c_cd, AnnouncerCue expected) {
            GameState prev = base;
            GameState curr = base;
            prev.stage.countdown_frames = p_cd;
            curr.stage.countdown_frames = c_cd;
            audio.on_state_step(prev, curr, rules);
            EXPECT_TRUE(audio.last_triggered_count() >= 1u);
            EXPECT_TRUE(audio.is_announcer_active());
            EXPECT_EQ(audio.active_announcer_cue(), expected);
        };
        step_cd(180u, 179u, AnnouncerCue::Three);
        step_cd(120u, 119u, AnnouncerCue::Two);
        step_cd(60u, 59u, AnnouncerCue::One);
        step_cd(1u, 0u, AnnouncerCue::Fight);
    }

    // 5b. MatchAudioDirector::update with countdown_frames == 180u does NOT prematurely announce Fight on frame 1
    {
        FeelAudio audio{};
        MatchAudioDirector dir{};
        GameState st = init_game_state(1u, 2u, roster, 4u, StageId::Arena, rules, true, ItemsMode::Off, true, 180u);
        AudioDirectorContext ctx{};
        ctx.mode = SessionMode::LocalVersus;
        ctx.starting_stocks = 4u;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(!dir.fired_announcer_this_update());
        st.frame = 1u;
        st.stage.countdown_frames = 179u;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(!dir.fired_announcer_this_update());
        st.frame = 180u;
        st.stage.countdown_frames = 0u;
        dir.update(st, ctx, audio);
        EXPECT_TRUE(!dir.fired_announcer_this_update());  // on_state_step owns 1->0 Fight!
    }

    // 5c. KoDelay fires KO once and does NOT double-fire on KoDelay -> Respawn
    {
        FeelAudio audio{};
        GameState s0 = base;
        GameState s1 = base;
        s1.fighters[1].stocks = 3u;
        s1.fighters[1].action_state = ActionState::KoDelay;
        audio.on_state_step(s0, s1, rules);
        EXPECT_EQ(audio.last_triggered_count(), 1u);

        GameState s2 = s1;
        s2.fighters[1].action_state = ActionState::Respawn;
        audio.on_state_step(s1, s2, rules);
        EXPECT_EQ(audio.last_triggered_count(), 0u);
    }

    // 5d. StrongCharge entry triggers SFX
    {
        FeelAudio audio{};
        GameState curr = base;
        curr.fighters[0].action_state = ActionState::StrongCharge;
        curr.fighters[0].strong_charge = 1u;
        audio.on_state_step(base, curr, rules);
        EXPECT_TRUE(audio.last_triggered_count() >= 1u);
    }

    // 5e. weapon_holstered 0 -> 1 triggers HolsterToggle SFX strictly for BlasterChargeOrMelee (Vanguard)
    {
        const std::array<CharacterId, kMaxPlayers> h_roster = {
            CharacterId::Base, CharacterId::Blitz, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        const GameState h_base = init_game_state(1u, 2u, h_roster, 4u, StageId::Arena, rules);
        FeelAudio audio{};
        GameState curr = h_base;
        curr.fighters[0].weapon_holstered = 1u;
        audio.on_state_step(h_base, curr, rules);
        EXPECT_TRUE(audio.last_triggered_count() >= 1u);
    }

    // 5f. BlasterChargeOrMelee Phase 1 entry triggers SFX + kProjMoveIdChargedBlast fires callout
    {
        const std::array<CharacterId, kMaxPlayers> vb_roster = {
            CharacterId::Base, CharacterId::Blitz, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        const GameState vb_base = init_game_state(1u, 2u, vb_roster, 4u, StageId::Arena, rules);
        FeelAudio audio{};
        GameState chg = vb_base;
        chg.fighters[0].action_state = ActionState::SpecialCharge;
        chg.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        chg.fighters[0].special_phase = 1u;
        chg.fighters[0].special_charge = 1u;
        audio.on_state_step(vb_base, chg, rules);
        EXPECT_TRUE(audio.last_triggered_count() >= 1u);

        GameState blast_prev = vb_base;
        blast_prev.fighters[0].action_state = ActionState::Attack;
        blast_prev.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        blast_prev.fighters[0].special_phase = 1u;
        blast_prev.fighters[0].state_frame = 1u;
        GameState blast = blast_prev;
        blast.fighters[0].state_frame = 2u;
        blast.fighters[0].special_flags = kSpecialFlagSpecialBurst;
        blast.projectiles[0].active = 1u;
        blast.projectiles[0].owner = 0;
        blast.projectiles[0].move_id = kProjMoveIdChargedBlast;
        blast.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        audio.on_state_step(blast_prev, blast, rules);
        // Must emit ONLY ArcBlaster + callout (no stacked GrappleBlast from kSpecialFlagSpecialBurst).
        EXPECT_EQ(audio.last_triggered_count(), 1u);
        EXPECT_TRUE(audio.is_callout_active());
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::VanguardAegis);

        FeelAudio blitz_audio{};
        GameState blitz_prev = vb_base;
        blitz_prev.fighters[1].action_state = ActionState::Attack;
        blitz_prev.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        blitz_prev.fighters[1].special_phase = 1u;
        blitz_prev.fighters[1].state_frame = 1u;
        GameState blitz_blast = blitz_prev;
        blitz_blast.fighters[1].state_frame = 2u;
        blitz_blast.fighters[1].special_flags = kSpecialFlagSpecialBurst;
        blitz_blast.projectiles[0].active = 1u;
        blitz_blast.projectiles[0].owner = 1;
        blitz_blast.projectiles[0].move_id = kProjMoveIdChargedBlastMid;
        blitz_blast.projectiles[0].flags = make_proj_flags(CharacterId::Blitz, 0u);
        blitz_audio.on_state_step(blitz_prev, blitz_blast, rules);
        EXPECT_EQ(blitz_audio.last_triggered_count(), 1u);
        EXPECT_TRUE(blitz_audio.is_callout_active());
        EXPECT_EQ(blitz_audio.active_callout_cue(), FighterCalloutCue::BlitzRush);

        // Holstered melee (special_phase == 2u) also skips GrappleBlast burst SFX cleanly.
        FeelAudio melee_audio{};
        GameState melee_prev = vb_base;
        melee_prev.fighters[0].action_state = ActionState::Attack;
        melee_prev.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        melee_prev.fighters[0].weapon_holstered = 1u;
        melee_prev.fighters[0].special_phase = 2u;
        GameState melee_curr = melee_prev;
        melee_curr.fighters[0].special_flags = kSpecialFlagSpecialBurst;
        melee_audio.on_state_step(melee_prev, melee_curr, rules);
        EXPECT_EQ(melee_audio.last_triggered_count(), 0u);
    }

    // 5g. SuperFlash 0 -> 18 + Ultimate activation triggers SFX + matching FighterCalloutCue (Esper & Striker)
    {
        FeelAudio audio{};
        GameState curr = base;
        curr.stage.super_flash_frames = 18u;
        curr.fighters[0].action_state = ActionState::Ultimate;
        audio.on_state_step(base, curr, rules);
        EXPECT_TRUE(audio.last_triggered_count() >= 1u);
        EXPECT_TRUE(audio.is_callout_active());
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::EsperUltimate);

        std::array<float, 4096 * 2> mix{};
        audio.mix_stereo_frames(mix.data(), 4096u);
        float peak = 0.0f;
        for (float s : mix) {
            EXPECT_TRUE(std::isfinite(s));
            EXPECT_TRUE(s >= -1.0f && s <= 1.0f);
            peak = std::max(peak, std::fabs(s));
        }
        EXPECT_TRUE(peak > 0.02f);

        FeelAudio striker_audio{};
        GameState s_curr = base;
        s_curr.stage.super_flash_frames = 18u;
        s_curr.fighters[1].action_state = ActionState::Ultimate;
        striker_audio.on_state_step(base, s_curr, rules);
        EXPECT_TRUE(striker_audio.last_triggered_count() >= 1u);
        EXPECT_TRUE(striker_audio.is_callout_active());
        EXPECT_EQ(striker_audio.active_callout_cue(), FighterCalloutCue::StrikerUltimate);
    }

    // 5h. Signature special callouts (incl. Esper PsiFlash & Zephyr copied Striker PowerPunch)
    {
        FeelAudio audio{};
        GameState curr = base;
        curr.fighters[0].action_state = ActionState::Attack;
        curr.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        audio.on_state_step(base, curr, rules);
        EXPECT_TRUE(audio.last_triggered_count() >= 1u);
        EXPECT_TRUE(audio.is_callout_active());
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::EsperPsiFlash);

        // Zephyr copying Striker PowerPunch via effective_move_character
        const std::array<CharacterId, kMaxPlayers> z_roster = {
            CharacterId::Zephyr, CharacterId::Striker, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        const GameState z_base = init_game_state(1u, 2u, z_roster, 4u, StageId::Arena, rules);
        GameState z_curr = z_base;
        z_curr.fighters[0].action_state = ActionState::Attack;
        z_curr.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        z_curr.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Striker);
        z_curr.fighters[0].special_flags = kSpecialFlagUsingCopy;
        FeelAudio z_audio{};
        z_audio.on_state_step(z_base, z_curr, rules);
        EXPECT_TRUE(z_audio.is_callout_active());
        EXPECT_EQ(z_audio.active_callout_cue(), FighterCalloutCue::StrikerPowerPunch);

        // Remaining signature specials across all 7 fighters
        auto check_special = [&](CharacterId cid, MoveId mid, FighterCalloutCue expected) {
            const std::array<CharacterId, kMaxPlayers> r = {
                cid, CharacterId::Base, CharacterId::Base,
                CharacterId::Base, CharacterId::Base, CharacterId::Base,
            };
            const GameState s0 = init_game_state(1u, 2u, r, 4u, StageId::Arena, rules);
            GameState s1 = s0;
            s1.fighters[0].action_state = ActionState::Attack;
            s1.fighters[0].active_move_id = static_cast<uint16_t>(mid);
            FeelAudio a{};
            a.on_state_step(s0, s1, rules);
            EXPECT_TRUE(a.is_callout_active());
            EXPECT_EQ(a.active_callout_cue(), expected);
        };
        check_special(CharacterId::Base, MoveId::UpSpecial, FighterCalloutCue::VanguardAegis);
        check_special(CharacterId::Blitz, MoveId::SideSpecial, FighterCalloutCue::BlitzRush);
        check_special(CharacterId::Zephyr, MoveId::DownSpecial, FighterCalloutCue::ZephyrDrop);
        check_special(CharacterId::Titan, MoveId::NeutralSpecial, FighterCalloutCue::TitanMegaton);
        check_special(CharacterId::Quake, MoveId::DownSpecial, FighterCalloutCue::QuakeAnchor);
        check_special(CharacterId::Esper, MoveId::SideSpecial, FighterCalloutCue::EsperPsiBurn);
        check_special(CharacterId::Esper, MoveId::UpSpecial, FighterCalloutCue::EsperPsiRocket);

        // PsiMagnet enter & absorb
        {
            GameState m0 = base;
            GameState m1 = base;
            m1.fighters[0].action_state = ActionState::Attack;
            m1.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
            FeelAudio a{};
            a.on_state_step(m0, m1, rules);
            EXPECT_TRUE(a.last_triggered_count() >= 1u);
            GameState m2 = m1;
            m2.fighters[0].special_flags = kSpecialFlagReflectBurst;
            a.on_state_step(m1, m2, rules);
            EXPECT_TRUE(a.last_triggered_count() >= 1u);
        }

        // Multi-hit Hitlag -> Attack with the same active_move_id must NOT re-trigger PsiEnergy or callout
        {
            GameState hl_prev = base;
            hl_prev.fighters[0].action_state = ActionState::Hitlag;
            hl_prev.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
            hl_prev.fighters[0].hitlag_frames = 1u;
            GameState hl_curr = base;
            hl_curr.fighters[0].action_state = ActionState::Attack;
            hl_curr.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
            hl_curr.fighters[0].hitlag_frames = 0u;
            FeelAudio hl_audio{};
            hl_audio.on_state_step(hl_prev, hl_curr, rules);
            EXPECT_EQ(hl_audio.last_triggered_count(), 0u);
            EXPECT_TRUE(!hl_audio.is_callout_active());
        }

        // Remaining 5 Ultimates
        auto check_ult = [&](CharacterId cid, FighterCalloutCue expected) {
            const std::array<CharacterId, kMaxPlayers> r = {
                cid, CharacterId::Base, CharacterId::Base,
                CharacterId::Base, CharacterId::Base, CharacterId::Base,
            };
            const GameState s0 = init_game_state(1u, 2u, r, 4u, StageId::Arena, rules);
            GameState s1 = s0;
            s1.fighters[0].action_state = ActionState::Ultimate;
            FeelAudio a{};
            a.on_state_step(s0, s1, rules);
            EXPECT_TRUE(a.is_callout_active());
            EXPECT_EQ(a.active_callout_cue(), expected);
        };
        check_ult(CharacterId::Base, FighterCalloutCue::VanguardUltimate);
        check_ult(CharacterId::Blitz, FighterCalloutCue::BlitzUltimate);
        check_ult(CharacterId::Zephyr, FighterCalloutCue::ZephyrUltimate);
        check_ult(CharacterId::Titan, FighterCalloutCue::TitanUltimate);
        check_ult(CharacterId::Quake, FighterCalloutCue::QuakeUltimate);

        // 5i. All 7 new anticipation SoundCues render finite non-zero stereo audio
        const SoundCue new_cues[] = {
            SoundCue::CountdownTick,
            SoundCue::CountdownGo,
            SoundCue::StrongCharge,
            SoundCue::BlasterCharge,
            SoundCue::HolsterToggle,
            SoundCue::PsiEnergy,
            SoundCue::SuperFlash,
        };
        for (SoundCue sc : new_cues) {
            FeelAudio a{};
            a.trigger_cue(sc, 1.0f, 0.0f);
            std::array<float, 2048 * 2> st{};
            a.mix_stereo_frames(st.data(), 2048u);
            float peak = 0.0f;
            for (float s : st) {
                EXPECT_TRUE(std::isfinite(s) && s >= -1.0f && s <= 1.0f);
                peak = std::max(peak, std::fabs(s));
            }
            EXPECT_TRUE(peak > 0.01f);
        }

        // 5j. announcer_volume scales callout channel, and voice_callouts_enabled=false blocks on_state_step callouts
        {
            FeelAudio a{};
            AudioSettings cfg = AudioSettings::defaults();
            cfg.voice_callouts_enabled = false;
            a.set_settings(cfg);
            GameState s1 = base;
            s1.fighters[0].action_state = ActionState::Ultimate;
            a.on_state_step(base, s1, rules);
            EXPECT_TRUE(!a.is_callout_active());

            cfg.voice_callouts_enabled = true;
            cfg.announcer_volume = 0.0f;
            a.set_settings(cfg);
            a.trigger_callout(FighterCalloutCue::EsperUltimate);
            std::array<float, 2048 * 2> st{};
            a.mix_stereo_frames(st.data(), 2048u);
            float peak = 0.0f;
            for (float s : st) {
                peak = std::max(peak, std::fabs(s));
            }
            EXPECT_TRUE(peak < 0.001f);
        }

        // 5k. Distinct per-fighter voice character: Esper has higher spectral brightness (ZCR) than Titan
        auto measure_zcr = [](FighterCalloutCue cc) {
            VoiceSynth vs{};
            vs.trigger_callout(cc);
            int crossings = 0;
            float prev = 0.0f;
            for (int i = 0; i < 16000; ++i) {
                float l = 0.0f, r = 0.0f;
                vs.render_frame(l, r);
                if (i >= 2400 && ((prev < 0.0f && l >= 0.0f) || (prev >= 0.0f && l < 0.0f))) {
                    ++crossings;
                }
                prev = l;
            }
            return crossings;
        };
        EXPECT_TRUE(measure_zcr(FighterCalloutCue::EsperUltimate) >
                    measure_zcr(FighterCalloutCue::TitanUltimate));
    }
}

EDGECASE_TEST(test_pass70_move_list_per_player_start_and_controller_hotswap) {
    // 1. All built-in fighters (0..8) have rich metadata and complete move list coverage
    const std::array<const char*, kBuiltInCharacterCount> expected_ultimates = {{
        "Aegis Hyperbeam",
        "Crimson Overdrive",
        "Orbital Laser Volley",
        "Supernova Star Cannon",
        "Colossus Tremor",
        "Tectonic Spire Barrage",
        "Astral Comet Storm",
        "Tower Blitz",
        "Tri-Core Convergence",
    }};
    ControlsConfig cfg = ControlsConfig::defaults();
    for (std::size_t i = 0u; i < expected_ultimates.size(); ++i) {
        const auto cid = static_cast<CharacterId>(i);
        const FighterProfileMeta& meta = fighter_profile_meta(cid);
        EXPECT_EQ(static_cast<int>(meta.id), static_cast<int>(i));
        EXPECT_TRUE(meta.name != nullptr && meta.name[0] != '\0');
        EXPECT_TRUE(meta.archetype != nullptr && meta.archetype[0] != '\0');
        EXPECT_TRUE(meta.blurb != nullptr && meta.blurb[0] != '\0');

        const auto moves = get_fighter_move_list(cid, cfg, 0u, false);
        std::array<int, 6> cat_counts{};
        bool found_ultimate = false;
        bool found_holster = false;
        bool found_palm_or_knee = false;
        int psi_specials = 0;
        int civic_specials = 0;
        for (const MoveListEntry& e : moves) {
            EXPECT_TRUE(!e.name.empty());
            EXPECT_TRUE(!e.input_combo.empty());
            EXPECT_TRUE(!e.tip.empty());
            const auto cidx = static_cast<std::size_t>(e.category);
            EXPECT_TRUE(cidx < cat_counts.size());
            cat_counts[cidx]++;
            if (e.category == MoveListCategory::Ultimate && e.name == expected_ultimates[i]) {
                found_ultimate = true;
            }
            if (e.category == MoveListCategory::Specials) {
                if (e.name.find("Holster") != std::string::npos) {
                    found_holster = true;
                }
                if (cid == CharacterId::Base && e.name == "Aegis Palm Surge") {
                    found_palm_or_knee = true;
                }
                if (cid == CharacterId::Blitz && e.name == "Pulse Knee Burst") {
                    found_palm_or_knee = true;
                }
                if (cid == CharacterId::Esper && e.name.rfind("Psi ", 0) == 0) {
                    ++psi_specials;
                }
                if (cid == CharacterId::Civic &&
                    (e.name == "Pocket Vault" || e.name == "Drone Rocket" ||
                     e.name == "Balloon Lift" || e.name == "Holo-Tree")) {
                    ++civic_specials;
                }
            }
        }
        EXPECT_TRUE(cat_counts[static_cast<std::size_t>(MoveListCategory::Normals)] >= 4);
        EXPECT_TRUE(cat_counts[static_cast<std::size_t>(MoveListCategory::Aerials)] >= 5);
        EXPECT_TRUE(cat_counts[static_cast<std::size_t>(MoveListCategory::Strongs)] >= 3);
        EXPECT_TRUE(cat_counts[static_cast<std::size_t>(MoveListCategory::Specials)] >= 4);
        EXPECT_TRUE(cat_counts[static_cast<std::size_t>(MoveListCategory::Throws)] >= 2);
        EXPECT_TRUE(cat_counts[static_cast<std::size_t>(MoveListCategory::Ultimate)] >= 1);
        EXPECT_TRUE(found_ultimate);
        if (cid == CharacterId::Base || cid == CharacterId::Blitz) {
            EXPECT_TRUE(found_holster);
            EXPECT_TRUE(found_palm_or_knee);
        }
        if (cid == CharacterId::Esper) {
            EXPECT_EQ(psi_specials, 4);
        }
        if (cid == CharacterId::Civic) {
            EXPECT_EQ(civic_specials, 4);
        }
    }

    // Custom fighter fallback stays non-empty and safe
    const FighterProfileMeta& custom_meta = fighter_profile_meta(CharacterId::Custom1);
    EXPECT_TRUE(custom_meta.name != nullptr && custom_meta.name[0] != '\0');
    EXPECT_TRUE(!get_fighter_move_list(CharacterId::Custom1, cfg, 0u, false).empty());

    // 2. All 8 built-in stages match canonical ContentMetadata::defaults().stage_names
    const ContentMetadata def_meta = ContentMetadata::defaults();
    for (std::size_t s = 0u; s < 8u; ++s) {
        const auto sid = static_cast<StageId>(s);
        const StageProfileMeta& sm = stage_profile_meta(sid);
        EXPECT_EQ(static_cast<int>(sm.id), static_cast<int>(s));
        EXPECT_EQ(std::string(sm.name), def_meta.stage_names[s]);
        EXPECT_TRUE(sm.hazard_badge != nullptr && sm.hazard_badge[0] != '\0');
        EXPECT_TRUE(sm.blurb != nullptr && sm.blurb[0] != '\0');
    }
    const StageProfileMeta& custom_stage = stage_profile_meta(StageId::Custom1);
    EXPECT_TRUE(custom_stage.name != nullptr && custom_stage.name[0] != '\0');

    // 3. Dynamic rebind reflection for both keyboard and gamepad bindings
    {
        ControlsConfig dyn_cfg = ControlsConfig::defaults();
        dyn_cfg.profiles[0].keyboard.attack = KeyCode::Z;
        dyn_cfg.profiles[0].gamepad.special_mask = gamepad_bit(GamepadButton::RightShoulder);

        const auto kb_moves = get_fighter_move_list(CharacterId::Base, dyn_cfg, 0u, false);
        bool saw_z = false;
        for (const MoveListEntry& e : kb_moves) {
            if (e.category == MoveListCategory::Normals && e.name == "Jab") {
                saw_z = (e.input_combo.find("Z") != std::string::npos);
            }
        }
        EXPECT_TRUE(saw_z);

        const auto gp_moves = get_fighter_move_list(CharacterId::Esper, dyn_cfg, 0u, true);
        bool saw_rb = false;
        for (const MoveListEntry& e : gp_moves) {
            if (e.category == MoveListCategory::Specials && e.name == "Psi Flash") {
                saw_rb = (e.input_combo.find("RB") != std::string::npos);
            }
        }
        EXPECT_TRUE(saw_rb);

        // move_id_display_name covers sentinel projectiles and Ultimates cleanly
        EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdUltimate, CharacterId::Esper)),
                  std::string("Astral Comet Storm"));
        EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdPsiFlash, CharacterId::Esper)),
                  std::string("Psi Flash"));
        EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdChargedBlast, CharacterId::Base)),
                  std::string("Charged Plasma Blast"));
        EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdArcBolt, CharacterId::Base)),
                  std::string("Arc Bolt"));
    }

    // 4. Per-player non-pausing Start ownership & suppression bitmask
    {
        FrontEndState fe{};
        fe.screen = FrontEndScreen::InMatch;
        fe.pause_menu_open = true;
        fe.local_sim_paused = false;
        fe.start_menu_owner_slot = 1u;

        EXPECT_TRUE(!is_frontend_blocking_gameplay(fe, false));
        EXPECT_TRUE(should_suppress_slot_gameplay_input(fe, false, SessionMode::LocalVersus, 1u));
        EXPECT_TRUE(!should_suppress_slot_gameplay_input(fe, false, SessionMode::LocalVersus, 0u));
        EXPECT_TRUE(!should_suppress_slot_gameplay_input(fe, false, SessionMode::LocalVersus, 2u));
        EXPECT_TRUE(!should_suppress_slot_gameplay_input(fe, false, SessionMode::LocalVersus, 3u));
        EXPECT_TRUE(!should_suppress_slot_gameplay_input(fe, false, SessionMode::LocalVersus, 4u));
        EXPECT_TRUE(!should_suppress_slot_gameplay_input(fe, false, SessionMode::LocalVersus, 5u));
        EXPECT_EQ(compute_suppressed_slot_mask(fe, false, SessionMode::LocalVersus),
                  static_cast<uint8_t>(1u << 1));

        // Explicit local pause blocks simulation & suppresses all 6 slots
        fe.local_sim_paused = true;
        EXPECT_TRUE(is_frontend_blocking_gameplay(fe, false));
        EXPECT_EQ(compute_suppressed_slot_mask(fe, false, SessionMode::LocalVersus),
                  static_cast<uint8_t>(0x3Fu));

        // OnlineMatch non-pausing Start menu suppresses ONLY start_menu_owner_slot
        fe.pause_menu_open = false;
        fe.local_sim_paused = false;
        fe.online_match_menu_open = true;
        fe.start_menu_owner_slot = 2u;
        EXPECT_TRUE(!is_frontend_blocking_gameplay(fe, false));
        EXPECT_EQ(compute_suppressed_slot_mask(fe, false, SessionMode::OnlineMatch),
                  static_cast<uint8_t>(1u << 2));
    }

    // 5. Live controller hot-swap & claim-P1 on InputDriver without hardware
    {
        InputDriver drv{};
        const int gp0 = drv.register_virtual_gamepad_for_test(101u, "Pad A");
        const int gp1 = drv.register_virtual_gamepad_for_test(102u, "Pad B");
        EXPECT_EQ(gp0, 0);
        EXPECT_EQ(gp1, 1);

        drv.assign_slot_gamepad(0u, 0);
        drv.assign_slot_gamepad(1u, 1);
        EXPECT_EQ(drv.slots()[0].kind, InputSourceKind::Gamepad);
        EXPECT_EQ(drv.slots()[0].gamepad_slot, 0);
        EXPECT_EQ(drv.slots()[1].kind, InputSourceKind::Gamepad);
        EXPECT_EQ(drv.slots()[1].gamepad_slot, 1);

        // Hot-swap P1 -> GP1: GP0 stays connected, P2 cleanly swaps to GP0
        drv.assign_slot_gamepad(0u, 1);
        EXPECT_EQ(drv.slots()[0].gamepad_slot, 1);
        EXPECT_EQ(drv.slots()[1].kind, InputSourceKind::Gamepad);
        EXPECT_EQ(drv.slots()[1].gamepad_slot, 0);
        EXPECT_TRUE(drv.is_gamepad_slot_connected(0u));
        EXPECT_TRUE(drv.is_gamepad_slot_connected(1u));

        // Claim-controller mode binds P1 to whichever pad presses a fresh button
        drv.begin_claim_controller_for_slot(0u);
        EXPECT_TRUE(drv.is_claiming_controller());
        EXPECT_EQ(drv.claim_target_slot(), static_cast<std::size_t>(0u));
        drv.inject_gamepad_button_for_claim_test(0, gamepad_bit(GamepadButton::South));
        EXPECT_TRUE(!drv.is_claiming_controller());
        EXPECT_EQ(drv.slots()[0].gamepad_slot, 0);
        EXPECT_EQ(drv.slots()[1].gamepad_slot, 1);

        // Start ownership returns false when no Start was pressed
        int owner_p = 99;
        int owner_gp = 99;
        EXPECT_TRUE(!drv.consume_start_pressed_owner(owner_p, owner_gp));
        EXPECT_EQ(owner_p, -1);
        EXPECT_EQ(owner_gp, -1);

        // Cancel ownership attributes East per gamepad (preventing non-owner Special from closing Start menu)
        EXPECT_TRUE(!drv.consume_gamepad_cancel_pressed_owner(owner_p, owner_gp));
        EXPECT_EQ(owner_p, -1);
        EXPECT_EQ(owner_gp, -1);
        drv.inject_gamepad_cancel_for_test(0);
        EXPECT_TRUE(drv.consume_gamepad_cancel_pressed_owner(owner_p, owner_gp));
        EXPECT_EQ(owner_p, 0);
        EXPECT_EQ(owner_gp, 0);
        drv.inject_gamepad_cancel_for_test(1);
        EXPECT_TRUE(drv.consume_gamepad_cancel_pressed_owner(owner_p, owner_gp));
        EXPECT_EQ(owner_p, 1);
        EXPECT_EQ(owner_gp, 1);

        // Per-player menu-exit swallow arms ONLY the owner's gamepad (GP1) and leaves GP0 untouched
        drv.update_gamepad_swallow(0, 0u);  // Release prior claim button on GP0
        const uint16_t hold_mask = static_cast<uint16_t>(
            gamepad_bit(GamepadButton::South) | gamepad_bit(GamepadButton::East));
        drv.arm_menu_exit_gamepad_swallow_for_player_slot(1u, hold_mask);
        drv.swallow_held_gamepad_buttons_for_player_slot(1u);
        GamepadState gp0_state{};
        gp0_state.buttons = hold_mask;
        drv.apply_gamepad_swallow(0, gp0_state);
        EXPECT_EQ(gp0_state.buttons, hold_mask);
        GamepadState gp1_state{};
        gp1_state.buttons = hold_mask;
        drv.apply_gamepad_swallow(1, gp1_state);
        EXPECT_EQ(gp1_state.buttons, static_cast<uint16_t>(0u));
    }

    // 6. HudImpactTracker does not double-flash across KoDelay -> Respawn, and CalloutSplash handles 3-2-1
    {
        const SimRules& rules = default_rules();
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Base, CharacterId::Striker, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState gs = init_game_state(1u, 2u, roster, 3u, StageId::Arena, rules);
        HudImpactTracker tracker{};
        tracker.observe(gs, 2u);

        gs.frame = 1u;
        gs.fighters[0].stocks = 2u;
        gs.fighters[0].action_state = ActionState::KoDelay;
        tracker.observe(gs, 2u);
        EXPECT_TRUE(tracker.visual(0u).ko_flash > 0.99f);

        tracker.tick(0.08f);
        const float mid_flash = tracker.visual(0u).ko_flash;
        EXPECT_TRUE(mid_flash < 0.95f);

        gs.frame = 2u;
        gs.fighters[0].action_state = ActionState::Respawn;
        tracker.observe(gs, 2u);
        EXPECT_TRUE(tracker.visual(0u).ko_flash <= mid_flash + 1e-4f);

        CalloutSplashState splash{};
        splash.trigger(AnnouncerCue::Three);
        EXPECT_TRUE(splash.is_active());
        EXPECT_EQ(std::string(splash.sample().text), std::string("THREE!"));
        splash.trigger(AnnouncerCue::Two);
        EXPECT_EQ(std::string(splash.sample().text), std::string("TWO!"));
        splash.trigger(AnnouncerCue::One);
        EXPECT_EQ(std::string(splash.sample().text), std::string("ONE!"));
    }
}

EDGECASE_TEST(test_pass70_endgame_breakdown_stats_ko_feed_and_medals) {
    // 1. Default countdown & ultimates flags on SessionController
    SessionController sess{};
    EXPECT_EQ(sess.state().stage.countdown_frames, static_cast<uint8_t>(0u));
    EXPECT_TRUE(sess.ultimates_enabled());
    EXPECT_EQ(sess.state().stage.ultimates_enabled, static_cast<uint8_t>(1u));

    sess.set_stage(StageId::Arena);
    sess.set_hazards_enabled(false);
    sess.set_items_mode(ItemsMode::Off);
    sess.set_player_character(0u, CharacterId::Striker);
    sess.set_player_character(1u, CharacterId::Base);
    sess.reset_match(SessionMode::LocalVersus, 2u, 2u, 0x7070u);
    EXPECT_EQ(sess.state().stage.countdown_frames, static_cast<uint8_t>(180u));
    EXPECT_TRUE(sess.ultimates_enabled());
    EXPECT_EQ(sess.state().stage.ultimates_enabled, static_cast<uint8_t>(1u));

    // Toggle ultimates OFF persists across reset_match
    sess.set_ultimates_enabled(false);
    EXPECT_TRUE(!sess.ultimates_enabled());
    sess.reset_match(SessionMode::LocalVersus, 2u, 2u, 0x7071u);
    EXPECT_EQ(sess.state().stage.ultimates_enabled, static_cast<uint8_t>(0u));
    sess.set_ultimates_enabled(true);
    sess.reset_match(SessionMode::LocalVersus, 2u, 2u, 0x7072u);
    EXPECT_EQ(sess.state().stage.countdown_frames, static_cast<uint8_t>(180u));
    EXPECT_EQ(sess.state().stage.ultimates_enabled, static_cast<uint8_t>(1u));

    // 2. Step past the 180-frame countdown and execute a real LocalVersus match with damage + KO + SD
    const DummyConfig dummy{};
    for (int f = 0; f < 180; ++f) {
        sess.advance_live_tick(FrameInputs{}, dummy);
    }
    EXPECT_EQ(sess.state().stage.countdown_frames, static_cast<uint8_t>(0u));

    // Drive P0 (Striker) to strike P1 (Vanguard) for damage, then walk P1 off the right blast zone for stock 1 (KO),
    // then wait out respawn and walk P1 straight off right again for stock 2 (SD)!
    bool landed_hit = false;
    bool saw_first_fall = false;
    int post_respawn_sd_delay = 0;
    for (int f = 0; f < 900 && !sess.match_result().match_over; ++f) {
        FrameInputs in{};
        const FighterState& p0 = sess.state().fighters[0];
        const FighterState& p1 = sess.state().fighters[1];
        if (!landed_hit) {
            const Fixed32 dx = p1.pos.x - p0.pos.x;
            if (abs(dx) > Fixed32::from_ratio(140, 100)) {
                in.players[0].stick_x = (dx.raw >= 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
            } else {
                in.players[0].stick_x = 0;
                if ((f % 4) == 0) {
                    in.players[0].buttons = InputButton::Attack;
                }
            }
            if (p1.damage.raw > 0) {
                landed_hit = true;
            }
        } else if (!saw_first_fall) {
            in.players[1].stick_x = 127;
            if (p1.falls >= 1u) {
                saw_first_fall = true;
                post_respawn_sd_delay = 0;
            }
        } else {
            if (p1.action_state != ActionState::Respawn && p1.action_state != ActionState::KoDelay) {
                ++post_respawn_sd_delay;
                if (post_respawn_sd_delay > 10) {
                    in.players[1].stick_x = 127;
                }
            }
        }
        sess.advance_live_tick(in, dummy);
    }

    EXPECT_TRUE(landed_hit);
    EXPECT_TRUE(saw_first_fall);
    EXPECT_TRUE(sess.match_result().match_over);

    const MatchResult& live_mr = sess.match_result();
    EXPECT_EQ(live_mr.winner_slot, static_cast<uint8_t>(0u));
    EXPECT_EQ(live_mr.characters[0], CharacterId::Striker);
    EXPECT_EQ(live_mr.characters[1], CharacterId::Base);
    EXPECT_TRUE(live_mr.damage_dealt_x10[0] > 0u);
    EXPECT_TRUE(live_mr.damage_taken_x10[1] > 0u);
    EXPECT_TRUE(live_mr.peak_damage_x10[1] > 0u);
    EXPECT_EQ(live_mr.kos[0], static_cast<uint8_t>(1u));
    EXPECT_EQ(live_mr.falls[0], static_cast<uint8_t>(0u));
    EXPECT_EQ(live_mr.falls[1], static_cast<uint8_t>(2u));
    EXPECT_EQ(live_mr.self_destructs[0], static_cast<uint8_t>(0u));
    EXPECT_EQ(live_mr.self_destructs[1], static_cast<uint8_t>(1u));
    EXPECT_EQ(live_mr.ko_log_count, static_cast<uint8_t>(2u));
    EXPECT_EQ(live_mr.ko_log[0].killer_slot, static_cast<int8_t>(0));
    EXPECT_EQ(live_mr.ko_log[0].victim_slot, static_cast<uint8_t>(1u));
    EXPECT_EQ(static_cast<uint8_t>(live_mr.ko_log[1].flags & 0x01u), static_cast<uint8_t>(0x01u));

    // 3. Deterministic KO feed formatting (fighter names vs player names, KO vs SD, rounding & timestamp)
    std::array<std::string, kMaxPlayers> names{};
    names[0] = "Nova";
    names[1] = "Atlas";

    MatchResult synth{};
    synth.match_over = true;
    synth.player_count = 2u;
    synth.winner_slot = 0u;
    synth.placement = {1u, 2u, 0u, 0u, 0u, 0u};
    synth.remaining_stocks = {1u, 0u, 0u, 0u, 0u, 0u};
    synth.final_damage_pct = {92.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    synth.characters = {CharacterId::Striker, CharacterId::Base, CharacterId::Base,
                        CharacterId::Base, CharacterId::Base, CharacterId::Base};
    synth.kos = {2u, 0u, 0u, 0u, 0u, 0u};
    synth.falls = {0u, 3u, 0u, 0u, 0u, 0u};
    synth.self_destructs = {0u, 1u, 0u, 0u, 0u, 0u};
    synth.damage_dealt_x10 = {2450u, 1340u, 0u, 0u, 0u, 0u};
    synth.damage_taken_x10 = {1340u, 2450u, 0u, 0u, 0u, 0u};
    synth.peak_damage_x10 = {920u, 1480u, 0u, 0u, 0u, 0u};
    synth.ko_log_count = 3u;
    synth.ko_log[0] = KoEvent{2520u, static_cast<uint16_t>(MoveId::ForwardStrong), 1184u, 0, 1u, 2u, 0u};
    synth.ko_log[1] = KoEvent{3900u, 0u, 452u, -1, 1u, 0u, 0x01u};
    synth.ko_log[2] = KoEvent{4500u, kProjMoveIdUltimate, 1325u, 0, 1u, 3u, 0u};

    const std::string ko_char = format_ko_feed_line(synth.ko_log[0], synth, names, false);
    EXPECT_EQ(ko_char, std::string("0:42  Striker KO'd Vanguard (Forward Strong \xC2\xB7 118%)"));
    const std::string ko_user = format_ko_feed_line(synth.ko_log[0], synth, names, true);
    EXPECT_EQ(ko_user, std::string("0:42  Nova KO'd Atlas (Forward Strong \xC2\xB7 118%)"));
    const std::string sd_char = format_ko_feed_line(synth.ko_log[1], synth, names, false);
    EXPECT_EQ(sd_char, std::string("1:05  Vanguard SD (Bottom Blast Zone \xC2\xB7 45%)"));
    const std::string ult_char = format_ko_feed_line(synth.ko_log[2], synth, names, false);
    EXPECT_EQ(ult_char, std::string("1:15  Striker KO'd Vanguard (Crimson Overdrive \xC2\xB7 133%)"));

    // 4. Deterministic callout medals cover HEAVY HITTER, CLEAN SWEEP, ZERO SDs, IRON WALL, OVERDRIVE ACE, CLUTCH FINISHER
    const std::vector<MatchCalloutBadge> medals = compute_match_callouts(synth, names, false);
    auto has_medal = [&](const char* title, uint8_t slot) -> bool {
        for (const MatchCalloutBadge& b : medals) {
            if (b.title == title && b.player_slot == slot) {
                return true;
            }
        }
        return false;
    };
    EXPECT_TRUE(has_medal("HEAVY HITTER", 0u));
    EXPECT_TRUE(has_medal("CLEAN SWEEP", 0u));
    EXPECT_TRUE(has_medal("ZERO SDs", 0u));
    EXPECT_TRUE(has_medal("IRON WALL", 1u));
    EXPECT_TRUE(has_medal("OVERDRIVE ACE", 0u));
    EXPECT_TRUE(has_medal("CLUTCH FINISHER", 0u));

    // 5. Fix Round 1: Online effective input slot & Overdrive binding hint helpers + CPU hot-swap sync
    EXPECT_EQ(resolve_effective_input_slot(SessionMode::OnlineMatch, 0u), static_cast<std::size_t>(0u));
    EXPECT_EQ(resolve_effective_input_slot(SessionMode::OnlineMatch, 2u), static_cast<std::size_t>(0u));
    EXPECT_EQ(resolve_effective_input_slot(SessionMode::OnlineMatch, 5u), static_cast<std::size_t>(0u));
    EXPECT_EQ(resolve_effective_input_slot(SessionMode::LocalVersus, 2u), static_cast<std::size_t>(2u));
    EXPECT_EQ(resolve_effective_input_slot(SessionMode::TrainingLab, 1u), static_cast<std::size_t>(1u));

    EXPECT_TRUE(should_show_overdrive_binding_hint(SessionMode::OnlineMatch, 2u, 2u));
    EXPECT_TRUE(!should_show_overdrive_binding_hint(SessionMode::OnlineMatch, 2u, 0u));
    EXPECT_TRUE(!should_show_overdrive_binding_hint(SessionMode::OnlineMatch, 2u, 3u));
    EXPECT_TRUE(should_show_overdrive_binding_hint(SessionMode::LocalVersus, 0u, 1u));

    {
        InputDriver drv{};
        SessionController hs_sess{};
        hs_sess.reset_match(SessionMode::LocalVersus, 2u, 3u, 0x70F1u, 0u);
        drv.assign_slot_source(1u, InputSourceKind::Cpu, 0);
        drv.slots()[1].cpu_level = 7u;
        sync_input_slots_to_session_cpu(drv.slots(), hs_sess);
        EXPECT_EQ(hs_sess.cpu_level(1u), static_cast<uint8_t>(7u));
        drv.assign_slot_source(1u, InputSourceKind::KeyboardP1, 0);
        sync_input_slots_to_session_cpu(drv.slots(), hs_sess);
        EXPECT_EQ(hs_sess.cpu_level(1u), static_cast<uint8_t>(0u));
    }
}

EDGECASE_TEST(test_final_fix_wave_non_pausing_start_imgui_isolation) {
    InputDriver drv{};
    const int gp0 = drv.register_virtual_gamepad_for_test(201u, "Pad P1");
    const int gp1 = drv.register_virtual_gamepad_for_test(202u, "Pad P2");
    EXPECT_EQ(gp0, 0);
    EXPECT_EQ(gp1, 1);
    drv.assign_slot_gamepad(0u, 0);
    drv.assign_slot_gamepad(1u, 1);

    // Ownership lookup by SDL instance ID
    EXPECT_TRUE(drv.gamepad_instance_belongs_to_slot(201u, 0u));
    EXPECT_TRUE(!drv.gamepad_instance_belongs_to_slot(202u, 0u));
    EXPECT_TRUE(drv.gamepad_instance_belongs_to_slot(202u, 1u));
    EXPECT_TRUE(!drv.gamepad_instance_belongs_to_slot(201u, 1u));
    EXPECT_TRUE(!drv.gamepad_instance_belongs_to_slot(999u, 1u));
    EXPECT_TRUE(!drv.gamepad_instance_belongs_to_slot(201u, kMaxPlayers));

    SDL_Event gp0_btn{};
    gp0_btn.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    gp0_btn.gbutton.which = 201u;
    SDL_Event gp0_btn_up{};
    gp0_btn_up.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
    gp0_btn_up.gbutton.which = 201u;
    SDL_Event gp0_axis{};
    gp0_axis.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    gp0_axis.gaxis.which = 201u;
    SDL_Event gp0_touch{};
    gp0_touch.type = SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN;
    gp0_touch.gtouchpad.which = 201u;

    SDL_Event gp1_btn{};
    gp1_btn.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    gp1_btn.gbutton.which = 202u;
    SDL_Event gp1_axis{};
    gp1_axis.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    gp1_axis.gaxis.which = 202u;
    SDL_Event gp1_touch{};
    gp1_touch.type = SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION;
    gp1_touch.gtouchpad.which = 202u;

    SDL_Event kb_down{};
    kb_down.type = SDL_EVENT_KEY_DOWN;
    SDL_Event kb_up{};
    kb_up.type = SDL_EVENT_KEY_UP;
    SDL_Event gp_added{};
    gp_added.type = SDL_EVENT_GAMEPAD_ADDED;
    gp_added.gdevice.which = 203u;
    SDL_Event gp_removed{};
    gp_removed.type = SDL_EVENT_GAMEPAD_REMOVED;
    gp_removed.gdevice.which = 201u;
    SDL_Event mouse_btn{};
    mouse_btn.type = SDL_EVENT_MOUSE_BUTTON_DOWN;

    // Filter active, P2 (Gamepad GP1, instance 202) owns non-pausing Start Menu
    EXPECT_TRUE(!should_forward_event_to_imgui_during_non_pausing_start(gp0_btn, drv, true, 1u, false));
    EXPECT_TRUE(!should_forward_event_to_imgui_during_non_pausing_start(gp0_btn_up, drv, true, 1u, false));
    EXPECT_TRUE(!should_forward_event_to_imgui_during_non_pausing_start(gp0_axis, drv, true, 1u, false));
    EXPECT_TRUE(!should_forward_event_to_imgui_during_non_pausing_start(gp0_touch, drv, true, 1u, false));
    EXPECT_TRUE(!should_forward_event_to_imgui_during_non_pausing_start(kb_down, drv, true, 1u, false));
    EXPECT_TRUE(!should_forward_event_to_imgui_during_non_pausing_start(kb_up, drv, true, 1u, false));

    EXPECT_TRUE(should_forward_event_to_imgui_during_non_pausing_start(gp1_btn, drv, true, 1u, false));
    EXPECT_TRUE(should_forward_event_to_imgui_during_non_pausing_start(gp1_axis, drv, true, 1u, false));
    EXPECT_TRUE(should_forward_event_to_imgui_during_non_pausing_start(gp1_touch, drv, true, 1u, false));
    EXPECT_TRUE(should_forward_event_to_imgui_during_non_pausing_start(kb_down, drv, true, 1u, true));
    EXPECT_TRUE(should_forward_event_to_imgui_during_non_pausing_start(gp_added, drv, true, 1u, false));
    EXPECT_TRUE(should_forward_event_to_imgui_during_non_pausing_start(gp_removed, drv, true, 1u, false));
    EXPECT_TRUE(should_forward_event_to_imgui_during_non_pausing_start(mouse_btn, drv, true, 1u, false));

    // When filter is inactive, all events pass through
    EXPECT_TRUE(should_forward_event_to_imgui_during_non_pausing_start(gp0_btn, drv, false, 1u, false));
    EXPECT_TRUE(should_forward_event_to_imgui_during_non_pausing_start(kb_down, drv, false, 1u, false));

    // Nav flag resolution for Gamepad owner vs Keyboard owner vs None/Cpu/Dummy vs inactive filter
    const auto f_gp = resolve_non_pausing_start_imgui_nav_flags(true, InputSourceKind::Gamepad);
    EXPECT_TRUE(f_gp.enable_gamepad);
    EXPECT_TRUE(!f_gp.enable_keyboard);

    const auto f_kb = resolve_non_pausing_start_imgui_nav_flags(true, InputSourceKind::KeyboardP1);
    EXPECT_TRUE(!f_kb.enable_gamepad);
    EXPECT_TRUE(f_kb.enable_keyboard);

    const auto f_kb2 = resolve_non_pausing_start_imgui_nav_flags(true, InputSourceKind::KeyboardP2);
    EXPECT_TRUE(!f_kb2.enable_gamepad);
    EXPECT_TRUE(f_kb2.enable_keyboard);

    const auto f_cpu = resolve_non_pausing_start_imgui_nav_flags(true, InputSourceKind::Cpu);
    EXPECT_TRUE(f_cpu.enable_gamepad);
    EXPECT_TRUE(f_cpu.enable_keyboard);

    const auto f_none = resolve_non_pausing_start_imgui_nav_flags(true, InputSourceKind::None);
    EXPECT_TRUE(f_none.enable_gamepad);
    EXPECT_TRUE(f_none.enable_keyboard);

    const auto f_off = resolve_non_pausing_start_imgui_nav_flags(false, InputSourceKind::Gamepad);
    EXPECT_TRUE(f_off.enable_gamepad);
    EXPECT_TRUE(f_off.enable_keyboard);

    // Keyboard owner blocks ALL gamepads from forwarding while allowing keys
    drv.assign_slot_source(0u, InputSourceKind::KeyboardP1, 0);
    EXPECT_TRUE(!should_forward_event_to_imgui_during_non_pausing_start(gp1_btn, drv, true, 0u, false));
    EXPECT_TRUE(should_forward_event_to_imgui_during_non_pausing_start(kb_down, drv, true, 0u, false));
    EXPECT_TRUE(!drv.gamepad_instance_belongs_to_slot(201u, 0u));

    // Manual ImGui SDL3 gamepad handle collection (prevents AutoFirst polling pad 0)
    int dummy_pad0 = 0;
    int dummy_pad1 = 0;
    auto* const h0 = reinterpret_cast<SDL_Gamepad*>(&dummy_pad0);
    auto* const h1 = reinterpret_cast<SDL_Gamepad*>(&dummy_pad1);
    drv.set_virtual_gamepad_handle_for_test(0, h0);
    drv.set_virtual_gamepad_handle_for_test(1, h1);
    std::array<SDL_Gamepad*, GamepadSlotTable::kMaxSlots> collected{};

    // Non-pausing local Start owned by P2 (Gamepad GP1) collects ONLY GP1's handle
    drv.assign_slot_gamepad(0u, 0);
    drv.assign_slot_gamepad(1u, 1);
    EXPECT_EQ(drv.collect_imgui_gamepad_handles(true, 1u, collected), 1);
    EXPECT_EQ(collected[0], h1);
    EXPECT_TRUE(collected[0] != h0);
    EXPECT_EQ(collected[1], static_cast<SDL_Gamepad*>(nullptr));

    // Non-pausing local Start owned by KeyboardP1 collects 0 handles
    drv.assign_slot_source(0u, InputSourceKind::KeyboardP1, 0);
    EXPECT_EQ(drv.collect_imgui_gamepad_handles(true, 0u, collected), 0);
    EXPECT_EQ(collected[0], static_cast<SDL_Gamepad*>(nullptr));

    // Non-pausing local Start with out-of-range owner collects 0 handles
    EXPECT_EQ(drv.collect_imgui_gamepad_handles(true, kMaxPlayers, collected), 0);

    // Other menus (Title/Setup/Lobby/Settings/paused Start) collect ALL connected handles
    EXPECT_EQ(drv.collect_imgui_gamepad_handles(false, 0u, collected), 2);
    EXPECT_EQ(collected[0], h0);
    EXPECT_EQ(collected[1], h1);
}

EDGECASE_TEST(test_pass71_screen_focus_tracker_and_tab_cycling) {
    FrontEndState fe{};
    EXPECT_TRUE(fe.focus_tracker.reset_title);

    ScreenFocusTracker ft{};
    EXPECT_TRUE(ft.reset_title);
    EXPECT_TRUE(!ft.initialized);

    // First update on Title keeps reset_title true; second frame clears it.
    ft.update(FrontEndScreen::Title, false, false, false, false, false);
    EXPECT_TRUE(ft.reset_title);
    EXPECT_TRUE(ft.initialized);
    ft.update(FrontEndScreen::Title, false, false, false, false, false);
    EXPECT_TRUE(!ft.reset_title);

    // Title -> LocalSetup
    ft.update(FrontEndScreen::LocalSetup, false, false, false, false, false);
    EXPECT_TRUE(ft.reset_local_setup);
    ft.update(FrontEndScreen::LocalSetup, false, false, false, false, false);
    EXPECT_TRUE(!ft.reset_local_setup);

    // Setup move list modal open
    ft.update(FrontEndScreen::LocalSetup, false, false, false, true, false);
    EXPECT_TRUE(ft.reset_move_list_modal);
    ft.update(FrontEndScreen::LocalSetup, false, false, false, true, false);
    EXPECT_TRUE(!ft.reset_move_list_modal);

    // Settings
    ft.update(FrontEndScreen::Settings, false, false, false, false, false);
    EXPECT_TRUE(ft.reset_settings);
    ft.update(FrontEndScreen::Settings, false, false, false, false, false);
    EXPECT_TRUE(!ft.reset_settings);

    // Online + lobby move list modal open
    ft.update(FrontEndScreen::Online, false, false, false, false, false, false);
    EXPECT_TRUE(ft.reset_online);
    ft.update(FrontEndScreen::Online, false, false, false, false, true, false);
    EXPECT_TRUE(ft.reset_move_list_modal);
    EXPECT_TRUE(!ft.reset_online);
    ft.update(FrontEndScreen::Online, false, false, false, false, true, false);
    EXPECT_TRUE(!ft.reset_move_list_modal);

    // Online AuthGate -> InBrowser transition pulses reset_online for one frame
    ft.update(FrontEndScreen::Online, false, false, false, false, false, true);
    EXPECT_TRUE(ft.reset_online);
    ft.update(FrontEndScreen::Online, false, false, false, false, false, true);
    EXPECT_TRUE(!ft.reset_online);

    // Transitioning online_in_browser true while NOT on Online screen does not pulse reset_online
    ft.update(FrontEndScreen::InMatch, false, false, false, false, false, false);
    ft.update(FrontEndScreen::InMatch, false, false, false, false, false, true);
    EXPECT_TRUE(!ft.reset_online);

    // InMatch with pause_open = true
    ft.update(FrontEndScreen::InMatch, true, false, false, false, false);
    EXPECT_TRUE(ft.reset_start_menu);
    ft.update(FrontEndScreen::InMatch, true, false, false, false, false);
    EXPECT_TRUE(!ft.reset_start_menu);

    // Online match menu open
    ft.update(FrontEndScreen::InMatch, false, true, false, false, false);
    EXPECT_TRUE(ft.reset_start_menu);
    ft.update(FrontEndScreen::InMatch, false, true, false, false, false);
    EXPECT_TRUE(!ft.reset_start_menu);

    // Results visible
    ft.update(FrontEndScreen::InMatch, false, false, true, false, false);
    EXPECT_TRUE(ft.reset_results);
    ft.update(FrontEndScreen::InMatch, false, false, true, false, false);
    EXPECT_TRUE(!ft.reset_results);

    // Return to Title
    ft.update(FrontEndScreen::Title, false, false, false, false, false);
    EXPECT_TRUE(ft.reset_title);

    // Tab cycling across Settings (2), Start Menu (4), Online Browser (3), and empty (0)
    EXPECT_EQ(cycle_tab_index(0, -1, 2), 1);
    EXPECT_EQ(cycle_tab_index(1, +1, 2), 0);
    EXPECT_EQ(cycle_tab_index(0, -1, 4), 3);
    EXPECT_EQ(cycle_tab_index(2, +1, 3), 0);
    EXPECT_EQ(cycle_tab_index(0, 0, 0), 0);
    EXPECT_EQ(cycle_tab_index(1, -5, 4), 0);

    // Nav windowing key filter predicate
    EXPECT_TRUE(should_drop_imgui_nav_windowing_key(42, 42));
    EXPECT_TRUE(!should_drop_imgui_nav_windowing_key(41, 42));
}

EDGECASE_TEST(test_pass71_two_column_move_list_split_covers_all_fighters) {
    const ControlsConfig cfg = ControlsConfig::defaults();
    for (int ci = static_cast<int>(CharacterId::Base); ci < static_cast<int>(kBuiltInCharacterCount); ++ci) {
        const auto cid = static_cast<CharacterId>(ci);
        const std::vector<MoveListEntry> all = get_fighter_move_list(cid, cfg, 0u, true);
        const MoveListColumnSplit split = split_move_list_two_columns(all);

        EXPECT_EQ(split.left_specials_and_ult.size() + split.right_normals_strongs_aerials.size(), all.size());
        EXPECT_TRUE(split.left_specials_and_ult.size() >= 5u && split.left_specials_and_ult.size() <= 7u);

        std::size_t expected_left = 0u;
        std::size_t expected_normals = 0u;
        std::size_t expected_throws = 0u;
        std::size_t expected_strongs = 0u;
        std::size_t expected_aerials = 0u;
        for (const MoveListEntry& e : all) {
            switch (e.category) {
                case MoveListCategory::Specials:
                case MoveListCategory::Ultimate:
                    ++expected_left;
                    break;
                case MoveListCategory::Normals:
                    ++expected_normals;
                    break;
                case MoveListCategory::Throws:
                    ++expected_throws;
                    break;
                case MoveListCategory::Strongs:
                    ++expected_strongs;
                    break;
                case MoveListCategory::Aerials:
                    ++expected_aerials;
                    break;
            }
        }
        EXPECT_EQ(split.left_specials_and_ult.size(), expected_left);
        EXPECT_EQ(expected_aerials, static_cast<std::size_t>(5u));

        std::size_t got_specials = 0u;
        std::size_t got_ult = 0u;
        for (const MoveListEntry& e : split.left_specials_and_ult) {
            EXPECT_TRUE(e.category == MoveListCategory::Specials || e.category == MoveListCategory::Ultimate);
            if (e.category == MoveListCategory::Specials) {
                ++got_specials;
            } else {
                ++got_ult;
            }
        }
        EXPECT_TRUE(got_specials >= 4u);
        EXPECT_EQ(got_ult, static_cast<std::size_t>(1u));

        std::size_t got_normals = 0u;
        std::size_t got_throws = 0u;
        std::size_t got_strongs = 0u;
        std::size_t got_aerials = 0u;
        for (const MoveListEntry& e : split.right_normals_strongs_aerials) {
            EXPECT_TRUE(e.category != MoveListCategory::Specials && e.category != MoveListCategory::Ultimate);
            if (e.category == MoveListCategory::Normals) ++got_normals;
            else if (e.category == MoveListCategory::Throws) ++got_throws;
            else if (e.category == MoveListCategory::Strongs) ++got_strongs;
            else if (e.category == MoveListCategory::Aerials) ++got_aerials;
        }
        EXPECT_EQ(got_normals, expected_normals);
        EXPECT_EQ(got_throws, expected_throws);
        EXPECT_EQ(got_strongs, expected_strongs);
        EXPECT_EQ(got_aerials, expected_aerials);
    }
}

EDGECASE_TEST(test_pass71_couch_pad_polling_simultaneous_and_hysteresis) {
    InputDriver drv{};
    const int gp0 = drv.register_virtual_gamepad_for_test(301u, "Couch Pad 1");
    const int gp1 = drv.register_virtual_gamepad_for_test(302u, "Couch Pad 2");
    const int gp2 = drv.register_virtual_gamepad_for_test(303u, "Couch Pad 3");
    EXPECT_EQ(gp0, 0);
    EXPECT_EQ(gp1, 1);
    EXPECT_EQ(gp2, 2);

    drv.assign_slot_gamepad(0u, 0);
    drv.assign_slot_gamepad(1u, 1);
    EXPECT_EQ(drv.find_player_slot_for_gamepad(0), 0);
    EXPECT_EQ(drv.find_player_slot_for_gamepad(1), 1);
    EXPECT_EQ(drv.find_player_slot_for_gamepad(2), -1);

    drv.reset_couch_lobby_latches();

    // Frame 1: simultaneous inputs across GP0 (P1 RB + stick right), GP1 (P2 stick right + Y), GP2 (unjoined A)
    drv.inject_virtual_couch_state_for_test(0, kCouchBtnRB, 120);
    drv.inject_virtual_couch_state_for_test(1, kCouchBtnNorth, 100);
    drv.inject_virtual_couch_state_for_test(2, kCouchBtnSouth, 0);
    {
        const auto acts = drv.poll_couch_lobby_actions();
        EXPECT_EQ(acts[0].gp_slot, 0);
        EXPECT_EQ(acts[0].assigned_player_slot, 0);
        EXPECT_EQ(static_cast<int>(acts[0].fighter_delta), 1);
        EXPECT_EQ(acts[1].gp_slot, 1);
        EXPECT_EQ(acts[1].assigned_player_slot, 1);
        EXPECT_EQ(static_cast<int>(acts[1].fighter_delta), 1);
        EXPECT_TRUE(acts[1].cycle_color);
        EXPECT_EQ(acts[2].gp_slot, 2);
        EXPECT_EQ(acts[2].assigned_player_slot, -1);
        EXPECT_TRUE(acts[2].confirm_or_join);
    }

    // Frame 2: GP0 releases RB while holding stick_x=+120 (P1 stick must never cycle fighter); GP1 holds stick+Y
    drv.inject_virtual_couch_state_for_test(0, 0u, 120);
    drv.inject_virtual_couch_state_for_test(1, kCouchBtnNorth, 100);
    drv.inject_virtual_couch_state_for_test(2, 0u, 0);
    {
        const auto acts = drv.poll_couch_lobby_actions();
        EXPECT_EQ(static_cast<int>(acts[0].fighter_delta), 0);
        EXPECT_EQ(static_cast<int>(acts[1].fighter_delta), 0);
        EXPECT_TRUE(!acts[1].cycle_color);
        EXPECT_TRUE(!acts[2].confirm_or_join);
    }

    // Frame 3: GP1 lowers stick_x=+40 (~0.31 > 0.20 hysteresis reset threshold)
    drv.inject_virtual_couch_state_for_test(1, 0u, 40);
    {
        const auto acts = drv.poll_couch_lobby_actions();
        EXPECT_EQ(static_cast<int>(acts[1].fighter_delta), 0);
    }

    // Frame 4: GP1 pushes back to +100 without dropping <= 0.20 -> must NOT re-trigger
    drv.inject_virtual_couch_state_for_test(1, 0u, 100);
    {
        const auto acts = drv.poll_couch_lobby_actions();
        EXPECT_EQ(static_cast<int>(acts[1].fighter_delta), 0);
    }

    // Frame 5: GP1 returns to neutral (0 <= 0.20), clearing latch
    drv.inject_virtual_couch_state_for_test(1, 0u, 0);
    {
        const auto acts = drv.poll_couch_lobby_actions();
        EXPECT_EQ(static_cast<int>(acts[1].fighter_delta), 0);
    }

    // Frame 6: GP1 pushes left (-100) -> emits -1 edge
    drv.inject_virtual_couch_state_for_test(1, 0u, -100);
    {
        const auto acts = drv.poll_couch_lobby_actions();
        EXPECT_EQ(static_cast<int>(acts[1].fighter_delta), -1);
    }
}

EDGECASE_TEST(test_pass71_couch_lobby_auto_join_ready_and_p1_only_back) {
    InputDriver drv{};
    const int gp0 = drv.register_virtual_gamepad_for_test(401u, "Lobby Pad 1");
    const int gp1 = drv.register_virtual_gamepad_for_test(402u, "Lobby Pad 2");
    const int gp2 = drv.register_virtual_gamepad_for_test(403u, "Lobby Pad 3");
    EXPECT_EQ(gp0, 0);
    EXPECT_EQ(gp1, 1);
    EXPECT_EQ(gp2, 2);

    int dummy0 = 0;
    int dummy1 = 0;
    int dummy2 = 0;
    auto* const h0 = reinterpret_cast<SDL_Gamepad*>(&dummy0);
    auto* const h1 = reinterpret_cast<SDL_Gamepad*>(&dummy1);
    auto* const h2 = reinterpret_cast<SDL_Gamepad*>(&dummy2);
    drv.set_virtual_gamepad_handle_for_test(0, h0);
    drv.set_virtual_gamepad_handle_for_test(1, h1);
    drv.set_virtual_gamepad_handle_for_test(2, h2);

    drv.assign_slot_gamepad(0u, 0);
    drv.assign_slot_gamepad(1u, 1);

    int local_player_count = 2;
    std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    std::array<uint8_t, kMaxPlayers> color_slots = {0u, 1u, 2u, 3u, 4u, 5u};
    FrontEndState fe{};
    auto& ready = fe.local_player_ready;
    bool show_setup_ml = false;
    uint8_t ml_owner = 0u;
    CharacterId ml_char = CharacterId::Base;

    auto empty_actions = []() {
        return std::array<CouchPadAction, GamepadSlotTable::kMaxSlots>{};
    };

    // Unjoined GP2 presses A -> auto-joins into P3, expanding local_player_count 2 -> 3
    {
        auto acts = empty_actions();
        acts[2].gp_slot = 2;
        acts[2].assigned_player_slot = -1;
        acts[2].confirm_or_join = true;
        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_EQ(local_player_count, 3);
        EXPECT_EQ(drv.slots()[2].kind, InputSourceKind::Gamepad);
        EXPECT_EQ(drv.slots()[2].gamepad_slot, 2);
        EXPECT_TRUE(r.roster_or_rules_changed);
        EXPECT_TRUE(!ready[2]);
    }

    // P2 cycles fighter (Base -> Striker) and color (1 -> 2)
    {
        auto acts = empty_actions();
        acts[1].gp_slot = 1;
        acts[1].assigned_player_slot = 1;
        acts[1].fighter_delta = 1;
        acts[1].cycle_color = true;
        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_EQ(roster[1], CharacterId::Striker);
        EXPECT_EQ(static_cast<int>(color_slots[1]), 2);
        EXPECT_TRUE(r.roster_or_rules_changed);
        EXPECT_TRUE(r.colors_changed);
    }

    // P2 locks READY! with A
    {
        auto acts = empty_actions();
        acts[1].gp_slot = 1;
        acts[1].assigned_player_slot = 1;
        acts[1].confirm_or_join = true;
        (void)apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_TRUE(ready[1]);
    }

    // While READY!, P2 fighter/color changes are ignored (soft lock)
    {
        auto acts = empty_actions();
        acts[1].gp_slot = 1;
        acts[1].assigned_player_slot = 1;
        acts[1].fighter_delta = 1;
        acts[1].cycle_color = true;
        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_EQ(roster[1], CharacterId::Striker);
        EXPECT_EQ(static_cast<int>(color_slots[1]), 2);
        EXPECT_TRUE(!r.roster_or_rules_changed);
        EXPECT_TRUE(!r.colors_changed);
    }

    // P2 presses B -> unlocks READY!, NEVER backs out to Title
    {
        auto acts = empty_actions();
        acts[1].gp_slot = 1;
        acts[1].assigned_player_slot = 1;
        acts[1].back_or_unready = true;
        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_TRUE(!ready[1]);
        EXPECT_TRUE(!r.request_back_to_title);
    }

    // P2 presses B again while already unlocked -> STILL never backs out to Title
    {
        auto acts = empty_actions();
        acts[1].gp_slot = 1;
        acts[1].assigned_player_slot = 1;
        acts[1].back_or_unready = true;
        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_TRUE(!r.request_back_to_title);
    }

    // P2 presses X -> opens P2 Move List showing Striker
    {
        auto acts = empty_actions();
        acts[1].gp_slot = 1;
        acts[1].assigned_player_slot = 1;
        acts[1].toggle_moves = true;
        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_TRUE(show_setup_ml);
        EXPECT_EQ(static_cast<int>(ml_owner), 1);
        EXPECT_EQ(ml_char, CharacterId::Striker);
        EXPECT_TRUE(r.opened_or_toggled_move_list);
        EXPECT_EQ(static_cast<int>(r.move_list_owner_slot), 1);
        EXPECT_EQ(r.move_list_char, CharacterId::Striker);
    }

    // While Move List modal is open, P1 pressing B closes modal without exiting LocalSetup
    {
        auto acts = empty_actions();
        acts[0].gp_slot = 0;
        acts[0].assigned_player_slot = 0;
        acts[0].back_or_unready = true;
        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_TRUE(!show_setup_ml);
        EXPECT_TRUE(!r.request_back_to_title);
    }

    // With modal closed, P1 pressing Start launches fight (>= 2 active combatants)
    {
        auto acts = empty_actions();
        acts[0].gp_slot = 0;
        acts[0].assigned_player_slot = 0;
        acts[0].start_pressed = true;
        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_TRUE(r.request_launch_fight);
        EXPECT_TRUE(!r.request_back_to_title);
    }

    // With modal closed, P1 pressing B returns to Title
    {
        auto acts = empty_actions();
        acts[0].gp_slot = 0;
        acts[0].assigned_player_slot = 0;
        acts[0].back_or_unready = true;
        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_TRUE(r.request_back_to_title);
    }

    // P1-only ImGui gamepad handle isolation and event filtering during LocalSetup
    {
        std::array<SDL_Gamepad*, GamepadSlotTable::kMaxSlots> collected{};
        EXPECT_EQ(drv.collect_imgui_gamepad_handles(true, 0u, collected), 1);
        EXPECT_EQ(collected[0], h0);
        EXPECT_EQ(collected[1], static_cast<SDL_Gamepad*>(nullptr));

        SDL_Event gp0_btn{};
        gp0_btn.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        gp0_btn.gbutton.which = 401u;
        SDL_Event gp1_btn{};
        gp1_btn.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        gp1_btn.gbutton.which = 402u;
        SDL_Event gp1_axis{};
        gp1_axis.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        gp1_axis.gaxis.which = 402u;
        SDL_Event kb_ev{};
        kb_ev.type = SDL_EVENT_KEY_DOWN;
        SDL_Event mouse_ev{};
        mouse_ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;

        EXPECT_TRUE(should_forward_event_to_imgui_during_local_setup(gp0_btn, drv, true, false));
        EXPECT_TRUE(!should_forward_event_to_imgui_during_local_setup(gp1_btn, drv, true, false));
        EXPECT_TRUE(!should_forward_event_to_imgui_during_local_setup(gp1_axis, drv, true, false));
        EXPECT_TRUE(should_forward_event_to_imgui_during_local_setup(kb_ev, drv, true, false));
        EXPECT_TRUE(should_forward_event_to_imgui_during_local_setup(mouse_ev, drv, true, false));
        EXPECT_TRUE(should_forward_event_to_imgui_during_local_setup(gp1_btn, drv, false, false));
    }
}

EDGECASE_TEST(test_pass71_couch_lobby_reset_latches_suppresses_held_b_and_a) {
    InputDriver drv{};
    const int gp0 = drv.register_virtual_gamepad_for_test(501u, "Return Pad 1");
    const int gp1 = drv.register_virtual_gamepad_for_test(502u, "Return Pad 2");
    EXPECT_EQ(gp0, 0);
    EXPECT_EQ(gp1, 1);
    drv.assign_slot_gamepad(0u, 0);
    drv.assign_slot_gamepad(1u, 1);

    // Simulate returning to LocalSetup from Settings while P1 holds B+A and P2 holds B + stick right (+100)
    drv.inject_virtual_couch_state_for_test(0, static_cast<uint16_t>(kCouchBtnEast | kCouchBtnSouth), 0);
    drv.inject_virtual_couch_state_for_test(1, kCouchBtnEast, 100);
    drv.reset_couch_lobby_latches();

    int local_player_count = 2;
    std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    std::array<uint8_t, kMaxPlayers> color_slots = {0u, 1u, 2u, 3u, 4u, 5u};
    FrontEndState fe{};
    fe.local_player_ready[1] = true;
    bool show_setup_ml = false;
    uint8_t ml_owner = 0u;
    CharacterId ml_char = CharacterId::Base;

    // Immediately polling while B, A, and stick right remain held must emit ZERO edges
    // (no exit to Title, no P2 unlock, no phantom fighter_delta)
    {
        const auto acts = drv.poll_couch_lobby_actions();
        EXPECT_TRUE(!acts[0].back_or_unready);
        EXPECT_TRUE(!acts[0].confirm_or_join);
        EXPECT_TRUE(!acts[1].back_or_unready);
        EXPECT_EQ(static_cast<int>(acts[1].fighter_delta), 0);

        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, fe.local_player_ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_TRUE(!r.request_back_to_title);
        EXPECT_TRUE(fe.local_player_ready[1]);
    }

    // Releasing B/A and returning stick below 0.20f clears latches; subsequent pushes fire cleanly
    drv.inject_virtual_couch_state_for_test(0, 0u, 0);
    drv.inject_virtual_couch_state_for_test(1, 0u, 0);
    {
        const auto acts = drv.poll_couch_lobby_actions();
        EXPECT_EQ(static_cast<int>(acts[1].fighter_delta), 0);
    }

    drv.inject_virtual_couch_state_for_test(0, kCouchBtnEast, 0);
    drv.inject_virtual_couch_state_for_test(1, 0u, 100);
    {
        const auto acts = drv.poll_couch_lobby_actions();
        EXPECT_TRUE(acts[0].back_or_unready);
        EXPECT_EQ(static_cast<int>(acts[1].fighter_delta), 1);
        const CouchLobbyApplyResult r = apply_couch_lobby_actions(
            acts, drv, local_player_count, roster, color_slots, fe.local_player_ready,
            show_setup_ml, ml_owner, ml_char);
        EXPECT_TRUE(r.request_back_to_title);
    }
}

EDGECASE_TEST(test_pass71_potg_scoring_ranks_multi_ko_and_ult_over_single_ko) {
    const SimRules rules = SimRules::defaults();
    const StageDef& st = rules.stage(StageId::Arena);
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    PotgRecorder recorder{};
    GameState prev = init_game_state(101u, 2u, roster, 4u, StageId::Arena, rules, false, ItemsMode::Off, true, 0u);
    prev.fighters[0].pos = Vec2{Fixed32::zero(), st.floor_y};
    prev.fighters[1].pos = Vec2{Fixed32::from_int(2), st.floor_y};
    prev.frame = 1u;

    auto step_neutral = [&](uint32_t count) {
        for (uint32_t i = 0u; i < count; ++i) {
            GameState curr = prev;
            curr.frame = prev.frame + 1u;
            recorder.observe_frame(prev, curr, rules);
            prev = curr;
        }
    };

    // Window A: 80 neutral frames + single normal KO by P0 + 60 tail frames
    step_neutral(80u);
    {
        GameState curr = prev;
        curr.frame = prev.frame + 1u;
        KoEvent ev{};
        ev.frame = curr.frame;
        ev.move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
        ev.victim_damage_x10 = 1150u;
        ev.killer_slot = 0;
        ev.victim_slot = 1u;
        ev.blast_zone = 2u;
        ev.flags = 0u;
        curr.ko_log[curr.ko_log_count++] = ev;
        curr.fighters[0].kos = 1u;
        curr.fighters[1].stocks = 3u;
        recorder.observe_frame(prev, curr, rules);
        prev = curr;
    }
    step_neutral(60u);

    EXPECT_TRUE(recorder.has_highlight());
    EXPECT_EQ(static_cast<int>(recorder.meta().star_slot), 0);
    EXPECT_EQ(static_cast<int>(recorder.meta().ko_count), 1);
    const uint32_t window_a_score = recorder.meta().score;
    EXPECT_TRUE(window_a_score >= kPotgMinHighlightScore);

    // Gap long enough to roll Window A completely out of the 270-frame ring
    step_neutral(270u);

    // Window B: P1 at 125% damage offstage in Ultimate scores 2 KOs + 60 tail frames
    {
        GameState curr = prev;
        curr.frame = prev.frame + 1u;
        curr.fighters[1].damage = Fixed32::from_int(125);
        curr.fighters[1].pos = Vec2{st.floor_x_max + Fixed32::from_int(3), st.floor_y + Fixed32::from_int(1)};
        curr.fighters[1].action_state = ActionState::Ultimate;

        KoEvent ev1{};
        ev1.frame = curr.frame;
        ev1.move_id = kProjMoveIdUltimate;
        ev1.victim_damage_x10 = 1200u;
        ev1.killer_slot = 1;
        ev1.victim_slot = 0u;
        ev1.blast_zone = 2u;
        ev1.flags = 0u;
        curr.ko_log[curr.ko_log_count++] = ev1;

        KoEvent ev2 = ev1;
        ev2.victim_damage_x10 = 1350u;
        curr.ko_log[curr.ko_log_count++] = ev2;
        curr.fighters[1].kos = 2u;

        recorder.observe_frame(prev, curr, rules);
        prev = curr;
    }
    step_neutral(60u);

    EXPECT_TRUE(recorder.has_highlight());
    EXPECT_EQ(static_cast<int>(recorder.meta().star_slot), 1);
    EXPECT_EQ(static_cast<int>(recorder.meta().ko_count), 2);
    EXPECT_EQ(static_cast<int>(recorder.meta().used_ultimate), 1);
    EXPECT_EQ(static_cast<int>(recorder.meta().clutch_ko), 1);
    EXPECT_EQ(static_cast<int>(recorder.meta().offstage_ko), 1);
    EXPECT_TRUE(recorder.meta().score > window_a_score);
    EXPECT_TRUE(std::string_view(recorder.meta().headline_cstr()).find("DOUBLE KO") != std::string_view::npos);

    // Grounded center-stage ForwardStrong KO where victim is offstage must NOT set offstage_ko or CLUTCH EDGEGUARD
    {
        PotgRecorder rec_grounded{};
        GameState gp = init_game_state(102u, 2u, roster, 4u, StageId::Arena, rules, false, ItemsMode::Off, true, 0u);
        gp.fighters[0].pos = Vec2{Fixed32::zero(), st.floor_y};
        gp.fighters[1].pos = Vec2{st.floor_x_max + Fixed32::from_int(4), st.floor_y};
        gp.frame = 1u;
        for (uint32_t i = 0u; i < 60u; ++i) {
            GameState gc = gp;
            gc.frame = gp.frame + 1u;
            rec_grounded.observe_frame(gp, gc, rules);
            gp = gc;
        }
        GameState gc = gp;
        gc.frame = gp.frame + 1u;
        KoEvent ev{};
        ev.frame = gc.frame;
        ev.move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
        ev.victim_damage_x10 = 1150u;
        ev.killer_slot = 0;
        ev.victim_slot = 1u;
        ev.blast_zone = 2u;
        ev.flags = 0u;
        gc.ko_log[gc.ko_log_count++] = ev;
        gc.fighters[0].kos = 1u;
        gc.fighters[1].stocks = 3u;
        rec_grounded.observe_frame(gp, gc, rules);
        rec_grounded.finalize_at_match_end();

        EXPECT_TRUE(rec_grounded.has_highlight());
        EXPECT_EQ(static_cast<int>(rec_grounded.meta().offstage_ko), 0);
        EXPECT_TRUE(std::string_view(rec_grounded.meta().headline_cstr()).find("CLUTCH EDGEGUARD") ==
                    std::string_view::npos);
    }

    // DownAir spike KO sets offstage_ko == 1 even when killer is onstage
    {
        PotgRecorder rec_spike{};
        GameState gp = init_game_state(103u, 2u, roster, 4u, StageId::Arena, rules, false, ItemsMode::Off, true, 0u);
        gp.fighters[0].pos = Vec2{Fixed32::zero(), st.floor_y};
        gp.fighters[1].pos = Vec2{Fixed32::from_int(1), st.floor_y};
        gp.frame = 1u;
        for (uint32_t i = 0u; i < 60u; ++i) {
            GameState gc = gp;
            gc.frame = gp.frame + 1u;
            rec_spike.observe_frame(gp, gc, rules);
            gp = gc;
        }
        GameState gc = gp;
        gc.frame = gp.frame + 1u;
        KoEvent ev{};
        ev.frame = gc.frame;
        ev.move_id = static_cast<uint16_t>(MoveId::DownAir);
        ev.victim_damage_x10 = 1150u;
        ev.killer_slot = 0;
        ev.victim_slot = 1u;
        ev.blast_zone = 3u;
        ev.flags = 0u;
        gc.ko_log[gc.ko_log_count++] = ev;
        gc.fighters[0].kos = 1u;
        gc.fighters[1].stocks = 3u;
        rec_spike.observe_frame(gp, gc, rules);
        rec_spike.finalize_at_match_end();

        EXPECT_TRUE(rec_spike.has_highlight());
        EXPECT_EQ(static_cast<int>(rec_spike.meta().offstage_ko), 1);
    }
}

EDGECASE_TEST(test_pass71_potg_final_stock_clincher_and_zero_highlight_skip) {
    const SimRules rules = SimRules::defaults();
    const StageDef& st = rules.stage(StageId::Arena);
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    PotgRecorder recorder{};

    // Case A: Zero-highlight match (90 idle/low-damage frames, 0 KOs)
    {
        GameState prev = init_game_state(202u, 2u, roster, 4u, StageId::Arena, rules, false, ItemsMode::Off, true, 0u);
        prev.frame = 1u;
        for (uint32_t i = 0u; i < 90u; ++i) {
            GameState curr = prev;
            curr.frame = prev.frame + 1u;
            if (i == 30u) {
                curr.fighters[0].damage_dealt_x10 = 150u;  // 15% poke -> < 100 pts
            }
            recorder.observe_frame(prev, curr, rules);
            prev = curr;
        }
        recorder.finalize_at_match_end();
        EXPECT_TRUE(!recorder.has_highlight());
    }

    // Case B: Final-stock KO only 12 frames before match end
    {
        recorder.reset();
        GameState prev = init_game_state(203u, 2u, roster, 1u, StageId::Arena, rules, false, ItemsMode::Off, true, 0u);
        prev.fighters[0].pos = Vec2{Fixed32::zero(), st.floor_y};
        prev.fighters[1].pos = Vec2{Fixed32::from_int(2), st.floor_y};
        prev.frame = 1u;

        for (uint32_t i = 0u; i < 80u; ++i) {
            GameState curr = prev;
            curr.frame = prev.frame + 1u;
            recorder.observe_frame(prev, curr, rules);
            prev = curr;
        }
        {
            GameState curr = prev;
            curr.frame = prev.frame + 1u;
            KoEvent ev{};
            ev.frame = curr.frame;
            ev.move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
            ev.victim_damage_x10 = 1100u;
            ev.killer_slot = 0;
            ev.victim_slot = 1u;
            ev.blast_zone = 2u;
            ev.flags = 0u;
            curr.ko_log[curr.ko_log_count++] = ev;
            curr.fighters[0].kos = 1u;
            curr.fighters[1].stocks = 0u;
            curr.fighters[1].active = 0u;
            recorder.observe_frame(prev, curr, rules);
            prev = curr;
        }
        for (uint32_t i = 0u; i < 12u; ++i) {
            GameState curr = prev;
            curr.frame = prev.frame + 1u;
            recorder.observe_frame(prev, curr, rules);
            prev = curr;
        }
        recorder.finalize_at_match_end();
        EXPECT_TRUE(recorder.has_highlight());
        EXPECT_EQ(static_cast<int>(recorder.meta().final_stock_ko), 1);
        EXPECT_EQ(static_cast<int>(recorder.meta().star_slot), 0);
        EXPECT_TRUE(recorder.best_frame_count() >= 12u);
    }

    // Case C: Countdown & duplicate/rewound frame guard
    {
        recorder.reset();
        GameState prev = init_game_state(204u, 2u, roster, 2u, StageId::Arena, rules, false, ItemsMode::Off, true, 10u);
        prev.frame = 1u;
        {
            // Countdown frame carrying a bogus KO must be ignored
            GameState cd = prev;
            cd.frame = 2u;
            cd.stage.countdown_frames = 5u;
            KoEvent ev{};
            ev.frame = 2u;
            ev.killer_slot = 0;
            ev.victim_slot = 1u;
            cd.ko_log[cd.ko_log_count++] = ev;
            recorder.observe_frame(prev, cd, rules);
            recorder.finalize_at_match_end();
            EXPECT_TRUE(!recorder.has_highlight());
        }
        {
            // Valid frame 10 -> duplicate frame 10 -> rewound frame 9 -> valid frame 11
            GameState f10 = prev;
            f10.stage.countdown_frames = 0u;
            f10.frame = 10u;
            recorder.observe_frame(prev, f10, rules);

            GameState dup = f10;
            dup.ko_log_count = 1u;
            dup.ko_log[0].killer_slot = 0;
            dup.ko_log[0].victim_slot = 1u;
            recorder.observe_frame(prev, dup, rules);

            GameState rew = f10;
            rew.frame = 9u;
            rew.ko_log_count = 1u;
            rew.ko_log[0].killer_slot = 0;
            rew.ko_log[0].victim_slot = 1u;
            recorder.observe_frame(prev, rew, rules);

            recorder.finalize_at_match_end();
            EXPECT_TRUE(!recorder.has_highlight());
        }
    }
}

EDGECASE_TEST(test_pass71_potg_player_slow_mo_curve_and_camera_zoom) {
    const SimRules rules = SimRules::defaults();
    const StageDef& st = rules.stage(StageId::Arena);
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    PotgRecorder recorder{};
    GameState prev = init_game_state(303u, 2u, roster, 4u, StageId::Arena, rules, false, ItemsMode::Off, true, 0u);
    prev.fighters[0].pos = Vec2{Fixed32::from_int(-2), st.floor_y};
    prev.fighters[1].pos = Vec2{Fixed32::from_int(2), st.floor_y};
    prev.frame = 1u;

    // 130 neutral lead-in + KO at index 130 + 60 tail => frame_count >= 180, peak_offset == 130
    for (uint32_t i = 0u; i < 130u; ++i) {
        GameState curr = prev;
        curr.frame = prev.frame + 1u;
        recorder.observe_frame(prev, curr, rules);
        prev = curr;
    }
    {
        GameState curr = prev;
        curr.frame = prev.frame + 1u;
        KoEvent ev{};
        ev.frame = curr.frame;
        ev.move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
        ev.victim_damage_x10 = 1200u;
        ev.killer_slot = 0;
        ev.victim_slot = 1u;
        ev.blast_zone = 2u;
        curr.ko_log[curr.ko_log_count++] = ev;
        recorder.observe_frame(prev, curr, rules);
        prev = curr;
    }
    for (uint32_t i = 0u; i < 60u; ++i) {
        GameState curr = prev;
        curr.frame = prev.frame + 1u;
        recorder.observe_frame(prev, curr, rules);
        prev = curr;
    }
    recorder.finalize_at_match_end();
    EXPECT_TRUE(recorder.has_highlight());
    EXPECT_TRUE(recorder.best_frame_count() >= 180u);

    PotgPlayer player{};
    player.start(recorder);
    EXPECT_EQ(static_cast<int>(player.phase()), static_cast<int>(PotgPhase::IntroCard));
    EXPECT_TRUE(player.is_active());
    EXPECT_TRUE(std::fabs(player.intro_progress() - 0.0f) < 1e-4f);

    bool stepped = false;
    // Step 0.8s in safe 0.05s increments (tick clamps dt_sec to [0.0f, 0.1f]).
    for (int i = 0; i < 16; ++i) {
        player.tick(0.05f, stepped);
    }
    EXPECT_EQ(static_cast<int>(player.phase()), static_cast<int>(PotgPhase::IntroCard));
    EXPECT_TRUE(player.intro_progress() > 0.45f && player.intro_progress() < 0.55f);

    // Finish intro card (remaining 0.8s + safety margin)
    for (int i = 0; i < 20 && player.phase() == PotgPhase::IntroCard; ++i) {
        player.tick(0.05f, stepped);
    }
    EXPECT_EQ(static_cast<int>(player.phase()), static_cast<int>(PotgPhase::Replaying));

    float min_scale = 2.0f;
    float early_scale = 0.0f;
    float late_scale = 0.0f;
    bool saw_slow_mo = false;
    bool saw_frac_alpha = false;
    int ticks = 0;
    while (player.phase() == PotgPhase::Replaying && ticks < 1000) {
        player.tick(1.0f / 60.0f, stepped);
        if (ticks == 2) {
            early_scale = player.time_scale();
        }
        if (player.phase() == PotgPhase::Replaying) {
            late_scale = player.time_scale();
            min_scale = std::min(min_scale, player.time_scale());
            if (player.is_in_slow_mo()) {
                saw_slow_mo = true;
                if (player.interp_alpha() > 0.01f && player.interp_alpha() < 0.99f) {
                    saw_frac_alpha = true;
                }
            }
        }
        ++ticks;
    }

    EXPECT_EQ(static_cast<int>(player.phase()), static_cast<int>(PotgPhase::Finished));
    EXPECT_TRUE(!player.is_active());
    EXPECT_TRUE(early_scale > 0.98f);
    EXPECT_TRUE(min_scale <= 0.36f);
    EXPECT_TRUE(late_scale > 0.98f);
    EXPECT_TRUE(saw_slow_mo);
    EXPECT_TRUE(saw_frac_alpha);

    // Skip during IntroCard -> Finished
    player.start(recorder);
    EXPECT_EQ(static_cast<int>(player.phase()), static_cast<int>(PotgPhase::IntroCard));
    player.skip();
    EXPECT_EQ(static_cast<int>(player.phase()), static_cast<int>(PotgPhase::Finished));
    EXPECT_TRUE(!player.is_active());

    // Skip during Replaying -> Finished
    player.start(recorder);
    for (int i = 0; i < 40 && player.phase() == PotgPhase::IntroCard; ++i) {
        player.tick(0.05f, stepped);
    }
    EXPECT_EQ(static_cast<int>(player.phase()), static_cast<int>(PotgPhase::Replaying));
    player.skip();
    EXPECT_EQ(static_cast<int>(player.phase()), static_cast<int>(PotgPhase::Finished));
    EXPECT_TRUE(!player.is_active());

    // Camera zoom comparison: POTG slow-mo framing vs normal ArenaCamera framing
    GameState cam_state = init_game_state(304u, 2u, roster, 4u, StageId::Arena, rules, false, ItemsMode::Off, true, 0u);
    cam_state.fighters[0].pos = Vec2{Fixed32::from_int(-4), st.floor_y};
    cam_state.fighters[1].pos = Vec2{Fixed32::from_int(4), st.floor_y};
    ArenaCamera normal_cam{};
    ArenaCamera potg_cam{};
    for (int i = 0; i < 60; ++i) {
        normal_cam.update(cam_state, st, 1.0f / 60.0f);
        potg_cam.update_potg(cam_state, st, 0u, true, 1.0f / 60.0f);
    }
    EXPECT_TRUE(std::isfinite(potg_cam.eye().x) && std::isfinite(potg_cam.eye().y) && std::isfinite(potg_cam.eye().z));
    EXPECT_TRUE(potg_cam.eye().z >= 10.5f && potg_cam.eye().z <= 34.0f);
    EXPECT_TRUE(potg_cam.eye().z < normal_cam.eye().z - 1.5f);
}

EDGECASE_TEST(test_pass71_session_online_confirmed_state_accessor) {
    SessionController local_ctrl{};
    EXPECT_EQ(local_ctrl.latest_online_confirmed_frame(), 0u);
    EXPECT_EQ(local_ctrl.online_confirmed_state(0u), static_cast<const GameState*>(nullptr));

    SessionController p0{};
    SessionController p1{};
    edgecase::net::NetworkSimConfig ncfg{};
    ncfg.one_way_latency_ms = 20u;
    ncfg.jitter_ms = 0u;
    edgecase::net::LoopbackNetwork loop(2u, ncfg);
    edgecase::net::LoopbackPeerTransport t0(loop, 0u);
    edgecase::net::LoopbackPeerTransport t1(loop, 1u);

    OnlineMatchParams mp{};
    mp.player_count = 2u;
    mp.starting_stocks = 4u;
    mp.input_delay = 2u;
    mp.stage = StageId::Arena;
    mp.seed = 0x717171u;
    mp.roster.fill(CharacterId::Base);
    mp.use_default_rules = true;
    mp.countdown_frames = 0u;

    mp.local_slot = 0u;
    p0.start_online_match(mp, &t0);
    mp.local_slot = 1u;
    p1.start_online_match(mp, &t1);

    PlayerInput neutral{};
    for (int i = 0; i < 12; ++i) {
        (void)p0.advance_online_tick(neutral);
        (void)p1.advance_online_tick(neutral);
        loop.advance_network_tick();
        p0.poll_online_network();
        p1.poll_online_network();
    }

    const uint32_t latest = p0.latest_online_confirmed_frame();
    EXPECT_TRUE(latest > 0u);
    for (uint32_t f = 1u; f <= latest; ++f) {
        const GameState* st = p0.online_confirmed_state(f);
        EXPECT_TRUE(st != nullptr);
        if (st != nullptr) {
            EXPECT_EQ(st->frame, f);
        }
    }
}

EDGECASE_TEST(test_pass71_potg_online_abort_and_nav_suppression) {
    EXPECT_TRUE(should_abort_online_potg(
        SessionMode::OnlineMatch, edgecase::net::OnlineClientState::InLobby));
    EXPECT_TRUE(should_abort_online_potg(
        SessionMode::OnlineMatch, edgecase::net::OnlineClientState::InBrowser));
    EXPECT_TRUE(should_abort_online_potg(
        SessionMode::OnlineMatch, edgecase::net::OnlineClientState::Disconnected));
    EXPECT_TRUE(!should_abort_online_potg(
        SessionMode::OnlineMatch, edgecase::net::OnlineClientState::InMatch));
    EXPECT_TRUE(!should_abort_online_potg(
        SessionMode::LocalVersus, edgecase::net::OnlineClientState::Disconnected));

    FrontEndState fe_in_match{};
    fe_in_match.screen = FrontEndScreen::InMatch;
    EXPECT_TRUE(should_enable_imgui_gamepad_nav(fe_in_match, false, true, false, false));
    EXPECT_TRUE(!should_enable_imgui_gamepad_nav(fe_in_match, false, true, false, true));
    EXPECT_TRUE(!should_draw_offscreen_indicators(
        FrontEndScreen::InMatch, false, false, false, false, false, false, true));
}

EDGECASE_TEST(test_pass71_potg_skip_latch_and_reset_safety) {
    InputDriver input{};
    const int gp0 = input.register_virtual_gamepad_for_test(9001u, "VirtualPad0");
    EXPECT_EQ(gp0, 0);

    // Button A held at match end must NOT auto-skip on frame 1 after latching
    input.inject_virtual_couch_state_for_test(gp0, kCouchBtnSouth, 0);
    input.reset_potg_skip_latches();
    EXPECT_TRUE(!input.consume_potg_skip_pressed());

    // Release -> poll false -> fresh press South (A) -> true -> hold -> false
    input.inject_virtual_couch_state_for_test(gp0, 0u, 0);
    EXPECT_TRUE(!input.consume_potg_skip_pressed());
    input.inject_virtual_couch_state_for_test(gp0, kCouchBtnSouth, 0);
    EXPECT_TRUE(input.consume_potg_skip_pressed());
    EXPECT_TRUE(!input.consume_potg_skip_pressed());

    // Release -> fresh press East (B) -> true
    input.inject_virtual_couch_state_for_test(gp0, 0u, 0);
    EXPECT_TRUE(!input.consume_potg_skip_pressed());
    input.inject_virtual_couch_state_for_test(gp0, kCouchBtnEast, 0);
    EXPECT_TRUE(input.consume_potg_skip_pressed());
    EXPECT_TRUE(!input.consume_potg_skip_pressed());

    // Release -> fresh press Start -> true
    input.inject_virtual_couch_state_for_test(gp0, 0u, 0);
    EXPECT_TRUE(!input.consume_potg_skip_pressed());
    input.inject_virtual_couch_state_for_test(gp0, kCouchBtnStart, 0);
    EXPECT_TRUE(input.consume_potg_skip_pressed());
    EXPECT_TRUE(!input.consume_potg_skip_pressed());

    // Reset helper stops active PotgPlayer BEFORE resetting PotgRecorder and clears flags
    const SimRules rules = SimRules::defaults();
    const StageDef& st = rules.stage(StageId::Arena);
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    PotgRecorder recorder{};
    GameState prev = init_game_state(777u, 2u, roster, 1u, StageId::Arena, rules, false, ItemsMode::Off, true, 0u);
    prev.fighters[0].pos = Vec2{Fixed32::zero(), st.floor_y};
    prev.fighters[1].pos = Vec2{Fixed32::from_int(2), st.floor_y};
    prev.frame = 1u;
    for (uint32_t i = 0u; i < 60u; ++i) {
        GameState curr = prev;
        curr.frame = prev.frame + 1u;
        recorder.observe_frame(prev, curr, rules);
        prev = curr;
    }
    {
        GameState curr = prev;
        curr.frame = prev.frame + 1u;
        KoEvent ev{};
        ev.frame = curr.frame;
        ev.move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
        ev.victim_damage_x10 = 1200u;
        ev.killer_slot = 0;
        ev.victim_slot = 1u;
        ev.blast_zone = 2u;
        curr.ko_log[curr.ko_log_count++] = ev;
        curr.fighters[0].kos = 1u;
        curr.fighters[1].stocks = 0u;
        curr.fighters[1].active = 0u;
        recorder.observe_frame(prev, curr, rules);
        prev = curr;
    }
    recorder.finalize_at_match_end();
    EXPECT_TRUE(recorder.has_highlight());

    PotgPlayer player{};
    player.start(recorder);
    EXPECT_TRUE(player.is_active());

    bool auto_played = true;
    bool replay_req = true;
    uint32_t last_online_f = 42u;
    bool has_prev_online = true;
    reset_potg_lifecycle_state(
        recorder, player, auto_played, replay_req, last_online_f, has_prev_online);
    EXPECT_TRUE(!player.is_active());
    EXPECT_EQ(player.phase(), PotgPhase::Inactive);
    EXPECT_TRUE(!recorder.has_highlight());
    EXPECT_TRUE(!auto_played);
    EXPECT_TRUE(!replay_req);
    EXPECT_EQ(last_online_f, 0u);
    EXPECT_TRUE(!has_prev_online);

    // has_any_potg_skip_swallowed_button() ignores unrelated buttons/triggers while guarding South/East/Start
    {
        const uint16_t unrelated = static_cast<uint16_t>(
            gamepad_bit(GamepadButton::LeftTrigger) |
            gamepad_bit(GamepadButton::RightShoulder));
        input.arm_menu_exit_gamepad_swallow(gp0, unrelated);
        EXPECT_TRUE(input.has_any_menu_swallowed_button());
        EXPECT_TRUE(!input.has_any_potg_skip_swallowed_button());
        input.update_gamepad_swallow(gp0, 0u);

        for (GamepadButton btn : {GamepadButton::South, GamepadButton::East, GamepadButton::Start}) {
            const uint16_t bit = gamepad_bit(btn);
            input.arm_menu_exit_gamepad_swallow(gp0, bit);
            EXPECT_TRUE(input.has_any_potg_skip_swallowed_button());
            input.update_gamepad_swallow(gp0, 0u);
            EXPECT_TRUE(!input.has_any_potg_skip_swallowed_button());
        }
    }
}

EDGECASE_TEST(test_pass71_shrink_players_clears_manual_slot_flag) {
    InputDriver drv{};
    drv.configure_defaults_for_local(3u, false);
    drv.assign_slot_source(2u, InputSourceKind::KeyboardP2);
    EXPECT_EQ(static_cast<int>(drv.slots()[2].kind), static_cast<int>(InputSourceKind::KeyboardP2));

    // Shrink 3P -> 2P clears slot 2 to None AND resets slot_manual_[2]
    drv.configure_defaults_for_local(2u, true);
    EXPECT_EQ(static_cast<int>(drv.slots()[2].kind), static_cast<int>(InputSourceKind::None));

    // Expand 2P -> 3P auto-assigns slot 2 instead of leaving it stuck as None
    drv.configure_defaults_for_local(3u, true);
    EXPECT_TRUE(drv.slots()[2].kind != InputSourceKind::None);
}

EDGECASE_TEST(CivicMeshKitSilhouetteCopiedGearAndAccentDistinctness) {
    EXPECT_EQ(TelemetryRenderer::kBuiltInArchetypeCount, static_cast<std::size_t>(11u));
    EXPECT_EQ(TelemetryRenderer::kFighterMeshKitCount, static_cast<std::size_t>(11u));
    EXPECT_EQ(TelemetryRenderer::kPortraitCount, static_cast<std::size_t>(9u));

    const FighterSilhouetteSpec sil = fighter_silhouette_for(AnimStyle::Architect);
    EXPECT_EQ(sil.accessory, HeadAccessory::HardHat);
    EXPECT_TRUE(!sil.round_core);
    EXPECT_TRUE(sil.knee_guard);
    EXPECT_TRUE(sil.torso_rx > 0.05f && sil.chest_rx > 0.05f);
    EXPECT_TRUE(sil.head_sx > 0.05f && sil.foot_len > 0.25f);

    EXPECT_EQ(
        projectile_visual_style_for(CharacterId::Civic, AnimStyle::Architect),
        ProjectileVisualStyle::ArchitectPellet);

    const ArchetypeMeshKitData kit = build_archetype_mesh_kit(AnimStyle::Architect);
    auto check_submeshes = [](const std::vector<SculptedSubMesh>& parts) {
        EXPECT_TRUE(!parts.empty());
        std::size_t total_verts = 0u;
        for (const SculptedSubMesh& sm : parts) {
            EXPECT_TRUE(!sm.vertices.empty());
            EXPECT_TRUE((sm.vertices.size() % 3u) == 0u);
            for (const MeshVertex& v : sm.vertices) {
                EXPECT_TRUE(std::isfinite(v.px) && std::isfinite(v.py) && std::isfinite(v.pz));
                EXPECT_TRUE(std::isfinite(v.nx) && std::isfinite(v.ny) && std::isfinite(v.nz));
                const float nlen = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
                EXPECT_TRUE(std::fabs(nlen - 1.0f) < 1e-2f);
            }
            total_verts += sm.vertices.size();
        }
        EXPECT_TRUE(total_verts >= 12u);
    };
    check_submeshes(kit.head);
    check_submeshes(kit.head_accessory);
    check_submeshes(kit.chest);
    check_submeshes(kit.back_gear);
    check_submeshes(kit.pelvis);
    check_submeshes(kit.pauldron_l);
    check_submeshes(kit.pauldron_r);
    check_submeshes(kit.upper_arm);
    check_submeshes(kit.forearm);
    check_submeshes(kit.hand);
    check_submeshes(kit.thigh);
    check_submeshes(kit.knee_guard);
    check_submeshes(kit.shin);
    check_submeshes(kit.foot);

    // Concept B material roles: warm titanium-cream Shell, HazardAmber diagonal sash, Emissive visor/brim/soles
    auto has_role = [](const std::vector<SculptedSubMesh>& parts, ArmorMaterialRole r) {
        for (const SculptedSubMesh& sm : parts) {
            if (sm.role == r) {
                return true;
            }
        }
        return false;
    };
    EXPECT_TRUE(has_role(kit.head_accessory, ArmorMaterialRole::Shell));
    EXPECT_TRUE(has_role(kit.head_accessory, ArmorMaterialRole::Emissive));
    EXPECT_TRUE(has_role(kit.chest, ArmorMaterialRole::Shell));
    EXPECT_TRUE(has_role(kit.chest, ArmorMaterialRole::HazardAmber));
    EXPECT_TRUE(has_role(kit.chest, ArmorMaterialRole::Obsidian));
    EXPECT_TRUE(has_role(kit.back_gear, ArmorMaterialRole::Shell));
    EXPECT_TRUE(has_role(kit.back_gear, ArmorMaterialRole::Emissive));
    EXPECT_TRUE(has_role(kit.foot, ArmorMaterialRole::Emissive));

    // Shin top seats seamlessly into boot cuff; boot sole grounded flush at y = 0.00
    float shin_max_y = -10.0f;
    for (const SculptedSubMesh& sm : kit.shin) {
        for (const MeshVertex& v : sm.vertices) {
            shin_max_y = std::max(shin_max_y, v.py);
        }
    }
    EXPECT_TRUE(shin_max_y >= 0.42f);

    float foot_min_y = 10.0f;
    for (const SculptedSubMesh& sm : kit.foot) {
        for (const MeshVertex& v : sm.vertices) {
            foot_min_y = std::min(foot_min_y, v.py);
        }
    }
    EXPECT_TRUE(foot_min_y >= -0.002f && foot_min_y <= 0.002f);

    // Copied hard-hat headgear for both round-core (Zephyr) and standard humanoid fighters
    const std::vector<SculptedSubMesh> gear_round = build_copied_headgear_meshes(AnimStyle::Architect, true);
    const std::vector<SculptedSubMesh> gear_std = build_copied_headgear_meshes(AnimStyle::Architect, false);
    check_submeshes(gear_round);
    check_submeshes(gear_std);
    EXPECT_TRUE(has_role(gear_round, ArmorMaterialRole::Shell));
    EXPECT_TRUE(has_role(gear_round, ArmorMaterialRole::Emissive));
    for (const SculptedSubMesh& sm : gear_round) {
        for (const MeshVertex& v : sm.vertices) {
            EXPECT_TRUE(v.py >= -0.002f);
        }
    }

    // Electric Chartreuse-Lime (#B4F82A) distinct in RGB distance (>= 0.25) from all 7 other built-ins
    const auto civic_col = character_signature_accent(CharacterId::Civic);
    EXPECT_TRUE(std::fabs(civic_col[0] - 0.706f) < 0.01f);
    EXPECT_TRUE(std::fabs(civic_col[1] - 0.973f) < 0.01f);
    EXPECT_TRUE(std::fabs(civic_col[2] - 0.165f) < 0.01f);
    const CharacterId others[] = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
        CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake, CharacterId::Esper,
    };
    for (CharacterId oc : others) {
        const auto c = character_signature_accent(oc);
        const float dr = civic_col[0] - c[0];
        const float dg = civic_col[1] - c[1];
        const float db = civic_col[2] - c[2];
        const float dist = std::sqrt(dr * dr + dg * dg + db * db);
        EXPECT_TRUE(dist >= 0.25f);
    }
}

EDGECASE_TEST(CivicVoiceCalloutsAndHolsterAudioIsolation) {
    struct CalloutExpect {
        FighterCalloutCue cue;
        uint8_t raw_id;
        const char* label;
    };
    const CalloutExpect kCivicCallouts[] = {
        {FighterCalloutCue::CivicPocket, 17u, "POCK-ET!"},
        {FighterCalloutCue::CivicRocket, 18u, "ROCK-ET!"},
        {FighterCalloutCue::CivicTimber, 19u, "TIM-BER!"},
        {FighterCalloutCue::CivicUltimate, 20u, "TOW-ER BLITZ!"},
    };
    for (const CalloutExpect& ce : kCivicCallouts) {
        EXPECT_EQ(static_cast<uint8_t>(ce.cue), ce.raw_id);
        EXPECT_EQ(std::string(fighter_callout_label(ce.cue)), std::string(ce.label));
        VoiceSynth vs{};
        vs.trigger_callout(ce.cue);
        EXPECT_TRUE(vs.is_active());
        EXPECT_EQ(vs.active_callout(), ce.cue);
        float peak = 0.0f;
        for (int i = 0; i < 4096; ++i) {
            float l = 0.0f, r = 0.0f;
            vs.render_frame(l, r);
            EXPECT_TRUE(std::isfinite(l) && std::isfinite(r));
            EXPECT_TRUE(l >= -1.0f && l <= 1.0f && r >= -1.0f && r <= 1.0f);
            peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
        }
        EXPECT_TRUE(peak > 0.01f);
    }

    // Review Focus #5 Audio Isolation: HolsterToggle fires ONLY for BlasterChargeOrMelee, never PocketVault
    const SimRules rules = SimRules::defaults();
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Civic, CharacterId::Base, CharacterId::Zephyr,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        const GameState base = init_game_state(1u, 3u, roster, 4u, StageId::Arena, rules);

        // Civic PocketVault weapon_holstered 0 -> 0x80 and 0x80 -> 0 MUST NOT trigger HolsterToggle
        {
            FeelAudio audio{};
            GameState loaded = base;
            loaded.fighters[0].weapon_holstered = 0x80u;
            audio.on_state_step(base, loaded, rules);
            EXPECT_EQ(audio.last_triggered_count(), 0u);

            GameState empty = loaded;
            empty.fighters[0].weapon_holstered = 0u;
            audio.on_state_step(loaded, empty, rules);
            EXPECT_EQ(audio.last_triggered_count(), 0u);
        }

        // Zephyr copying Civic PocketVault MUST NOT trigger HolsterToggle either
        {
            FeelAudio audio{};
            GameState p = base;
            p.fighters[2].copied_character = static_cast<int8_t>(CharacterId::Civic);
            GameState c = p;
            c.fighters[2].weapon_holstered = 0x80u;
            audio.on_state_step(p, c, rules);
            EXPECT_EQ(audio.last_triggered_count(), 0u);
        }

        // Vanguard (BlasterChargeOrMelee) weapon_holstered 0 -> 1 MUST trigger HolsterToggle
        {
            FeelAudio audio{};
            GameState c = base;
            c.fighters[1].weapon_holstered = 1u;
            audio.on_state_step(base, c, rules);
            EXPECT_TRUE(audio.last_triggered_count() >= 1u);
        }

        // Civic callouts via FeelAudio::on_state_step
        {
            FeelAudio audio{};
            GameState ult = base;
            ult.fighters[0].action_state = ActionState::Ultimate;
            audio.on_state_step(base, ult, rules);
            EXPECT_TRUE(audio.is_callout_active());
            EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::CivicUltimate);
        }
        {
            FeelAudio audio{};
            GameState pk = base;
            pk.fighters[0].action_state = ActionState::Attack;
            pk.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
            audio.on_state_step(base, pk, rules);
            EXPECT_TRUE(audio.is_callout_active());
            EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::CivicPocket);
        }
        {
            FeelAudio audio{};
            GameState rk = base;
            rk.fighters[0].action_state = ActionState::Attack;
            rk.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::SideSpecial);
            audio.on_state_step(base, rk, rules);
            EXPECT_TRUE(audio.is_callout_active());
            EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::CivicRocket);
        }
        {
            FeelAudio audio{};
            GameState tree_p = base;
            tree_p.projectiles[0].active = 1u;
            tree_p.projectiles[0].owner = 0;
            tree_p.projectiles[0].move_id = kProjMoveIdHoloTree;
            tree_p.projectiles[0].flags = make_proj_flags(CharacterId::Civic, kProjFlagTreeChipped);
            GameState tree_c = tree_p;
            tree_c.projectiles[0].move_id = kProjMoveIdHoloTreeFall;
            tree_c.projectiles[0].lifetime_frames = 22u;
            audio.on_state_step(tree_p, tree_c, rules);
            EXPECT_TRUE(audio.is_callout_active());
            EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::CivicTimber);
            EXPECT_TRUE(audio.last_triggered_count() >= 1u);
        }
        // Balloon pop SFX (special_aux 2 -> 1 and 1 -> 0 into helpless Fall; single CrateBreak, no double-trigger!)
        {
            FeelAudio audio{};
            GameState b0 = base;
            b0.fighters[0].action_state = ActionState::Attack;
            b0.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
            b0.fighters[0].special_phase = 1u;
            b0.fighters[0].special_aux = 2u;
            GameState b1 = b0;
            b1.fighters[0].special_aux = 1u;
            b1.fighters[0].special_flags = kSpecialFlagSpecialBurst;
            audio.on_state_step(b0, b1, rules);
            EXPECT_EQ(audio.last_triggered_count(), 1u);
            EXPECT_EQ(audio.last_triggered_cue(), SoundCue::CrateBreak);

            GameState b2 = b1;
            b2.fighters[0].special_aux = 0u;
            b2.fighters[0].helpless = 1u;
            b2.fighters[0].action_state = ActionState::Fall;
            b2.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::None);
            b2.fighters[0].special_phase = 0u;
            b2.fighters[0].special_flags = kSpecialFlagSpecialBurst;
            audio.on_state_step(b1, b2, rules);
            EXPECT_EQ(audio.last_triggered_count(), 1u);
            EXPECT_EQ(audio.last_triggered_cue(), SoundCue::CrateBreak);
        }

        // HoloTree phase-specific SFX fires on state_frame 0 -> 1 (not frame 0):
        // phase 0=ItemPickup (plant), phase 1=PsiEnergy (water hiss), phase 2=ArcBlaster (hatchet), phase 3=silent whiff
        {
            auto make_tree_entry = [&](uint8_t state_frame, uint8_t phase) {
                GameState s = base;
                s.fighters[0].action_state = ActionState::Attack;
                s.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
                s.fighters[0].state_frame = state_frame;
                s.fighters[0].special_phase = phase;
                return s;
            };
            // Frame 0 entry emits 0 cues (special_phase not yet assigned by sim/physics.cpp)
            {
                FeelAudio audio{};
                audio.on_state_step(base, make_tree_entry(0u, 0u), rules);
                EXPECT_EQ(audio.last_triggered_count(), 0u);
            }
            // Frame 0 -> 1, phase 0 (Plant) -> silent (ItemPickup emits cleanly once on frame-10 seed spawn)
            {
                FeelAudio audio{};
                audio.on_state_step(make_tree_entry(0u, 0u), make_tree_entry(1u, 0u), rules);
                EXPECT_EQ(audio.last_triggered_count(), 0u);
            }
            // Frame 0 -> 1, phase 1 (Water spray) -> PsiEnergy (NOT ItemPickup)
            {
                FeelAudio audio{};
                audio.on_state_step(make_tree_entry(0u, 0u), make_tree_entry(1u, 1u), rules);
                EXPECT_EQ(audio.last_triggered_count(), 1u);
                EXPECT_EQ(audio.last_triggered_cue(), SoundCue::PsiEnergy);
            }
            // Frame 0 -> 1, phase 2 (Laser Hatchet) -> ArcBlaster (NOT ItemPickup)
            {
                FeelAudio audio{};
                audio.on_state_step(make_tree_entry(0u, 0u), make_tree_entry(1u, 2u), rules);
                EXPECT_EQ(audio.last_triggered_count(), 1u);
                EXPECT_EQ(audio.last_triggered_cue(), SoundCue::ArcBlaster);
            }
            // Frame 0 -> 1, phase 3 (Dry/airborne whiff) -> silent (NO ItemPickup)
            {
                FeelAudio audio{};
                audio.on_state_step(make_tree_entry(0u, 0u), make_tree_entry(1u, 3u), rules);
                EXPECT_EQ(audio.last_triggered_count(), 0u);
            }
        }

        // BalloonLift VFX pop burst spawns at balloon height (y ~ 2.25f) for BOTH 2->1 and final 1->0 (Attack->Fall)
        {
            const std::array<uint8_t, kMaxPlayers> cols{3u, 1u, 2u, 0u, 4u, 5u};
            auto verify_balloon_pop_vfx = [&](const GameState& p, const GameState& c,
                                              const std::array<float, 3>& expected_col) {
                VfxSystem vfx{};
                vfx.on_state_step(p, c, rules, cols);
                bool found_ring = false;
                for (const VfxRing& r : vfx.rings()) {
                    if (r.active && std::fabs(r.pos.y - 2.25f) < 0.05f &&
                        std::fabs(r.color[0] - expected_col[0]) < 0.02f &&
                        std::fabs(r.color[1] - expected_col[1]) < 0.02f &&
                        std::fabs(r.color[2] - expected_col[2]) < 0.02f) {
                        found_ring = true;
                        break;
                    }
                }
                EXPECT_TRUE(found_ring);
                bool found_particle = false;
                for (const VfxParticle& pt : vfx.particles()) {
                    if (pt.active && std::fabs(pt.pos.y - 2.25f) < 0.05f &&
                        std::fabs(pt.color[0] - expected_col[0]) < 0.02f &&
                        std::fabs(pt.color[1] - expected_col[1]) < 0.02f &&
                        std::fabs(pt.color[2] - expected_col[2]) < 0.02f) {
                        found_particle = true;
                        break;
                    }
                }
                EXPECT_TRUE(found_particle);
            };
            GameState b0 = base;
            b0.fighters[0].pos = Vec2::zero();
            b0.fighters[0].action_state = ActionState::Attack;
            b0.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
            b0.fighters[0].special_phase = 1u;
            b0.fighters[0].special_aux = 2u;

            GameState b1 = b0;
            b1.fighters[0].special_aux = 1u;
            b1.fighters[0].special_flags = kSpecialFlagSpecialBurst;
            verify_balloon_pop_vfx(b0, b1, {0.961f, 0.620f, 0.043f});  // Safety-amber balloon #2

            GameState b2 = b1;
            b2.fighters[0].special_aux = 0u;
            b2.fighters[0].helpless = 1u;
            b2.fighters[0].action_state = ActionState::Fall;
            b2.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::None);
            b2.fighters[0].special_phase = 0u;
            b2.fighters[0].special_flags = kSpecialFlagSpecialBurst;
            verify_balloon_pop_vfx(b1, b2, {0.706f, 0.973f, 0.165f});  // Final chartreuse-lime balloon #1
        }

        // BalloonLift frame-8 inflation (0 -> 2) emits buoyant Dodge puff (NEVER CrateBreak) and ZERO pop VFX
        {
            const std::array<uint8_t, kMaxPlayers> cols{3u, 1u, 2u, 0u, 4u, 5u};
            GameState pre = base;
            pre.fighters[0].pos = Vec2::zero();
            pre.fighters[0].action_state = ActionState::Attack;
            pre.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
            pre.fighters[0].special_phase = 0u;
            pre.fighters[0].special_aux = 0u;
            pre.fighters[0].state_frame = 7u;

            GameState inf = pre;
            inf.fighters[0].special_phase = 1u;
            inf.fighters[0].special_aux = 2u;
            inf.fighters[0].state_frame = 8u;
            inf.fighters[0].special_flags = kSpecialFlagSpecialBurst;

            FeelAudio audio{};
            audio.on_state_step(pre, inf, rules);
            EXPECT_EQ(audio.last_triggered_count(), 1u);
            EXPECT_EQ(audio.last_triggered_cue(), SoundCue::Dodge);

            VfxSystem vfx{};
            vfx.on_state_step(pre, inf, rules, cols);
            EXPECT_EQ(vfx.active_ring_count(), static_cast<std::size_t>(0u));
            EXPECT_EQ(vfx.active_particle_count(), static_cast<std::size_t>(0u));
        }

        // HoloTree seed plant (frame 10 + SpecialBurst) emits ItemPickup once (no MonolithSlam);
        // TIMBER! emits MonolithSlam once (no double burst); DroneRocket emits ThrusterIgnite once on spawn;
        // PocketVault release emits "POCK-ET!" callout only on frame 0 (not again on kProjMoveIdPocketShot spawn).
        {
            // Seed plant at frame 10 with kSpecialFlagSpecialBurst
            GameState sp_prev = base;
            sp_prev.fighters[0].action_state = ActionState::Attack;
            sp_prev.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
            sp_prev.fighters[0].special_phase = 0u;
            sp_prev.fighters[0].state_frame = 9u;
            GameState sp_curr = sp_prev;
            sp_curr.fighters[0].state_frame = 10u;
            sp_curr.fighters[0].special_flags = kSpecialFlagSpecialBurst;
            sp_curr.projectiles[0].active = 1u;
            sp_curr.projectiles[0].owner = 0;
            sp_curr.projectiles[0].move_id = kProjMoveIdHoloTreeSeed;
            sp_curr.projectiles[0].flags = make_proj_flags(CharacterId::Civic, 0u);
            FeelAudio sp_audio{};
            sp_audio.on_state_step(sp_prev, sp_curr, rules);
            EXPECT_EQ(sp_audio.last_triggered_count(), 1u);
            EXPECT_EQ(sp_audio.last_triggered_cue(), SoundCue::ItemPickup);

            // TIMBER! transition with kSpecialFlagSpecialBurst (frame 8 to isolate from frame-7 hatchet spark)
            GameState tf_prev = base;
            tf_prev.fighters[0].action_state = ActionState::Attack;
            tf_prev.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
            tf_prev.fighters[0].special_phase = 2u;
            tf_prev.fighters[0].state_frame = 7u;
            tf_prev.projectiles[0].active = 1u;
            tf_prev.projectiles[0].owner = 0;
            tf_prev.projectiles[0].move_id = kProjMoveIdHoloTree;
            tf_prev.projectiles[0].flags = make_proj_flags(CharacterId::Civic, kProjFlagTreeChipped);
            GameState tf_curr = tf_prev;
            tf_curr.fighters[0].state_frame = 8u;
            tf_curr.fighters[0].special_flags = kSpecialFlagSpecialBurst;
            tf_curr.projectiles[0].move_id = kProjMoveIdHoloTreeFall;
            tf_curr.projectiles[0].lifetime_frames = 22u;
            FeelAudio tf_audio{};
            tf_audio.on_state_step(tf_prev, tf_curr, rules);
            EXPECT_EQ(tf_audio.last_triggered_count(), 1u);
            EXPECT_EQ(tf_audio.last_triggered_cue(), SoundCue::MonolithSlam);
            EXPECT_EQ(tf_audio.active_callout_cue(), FighterCalloutCue::CivicTimber);

            // DroneRocket frame-0 entry emits callout without early ThrusterIgnite; frame-12 spawn emits ThrusterIgnite once
            GameState rk_enter = base;
            rk_enter.fighters[0].action_state = ActionState::Attack;
            rk_enter.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::SideSpecial);
            rk_enter.fighters[0].state_frame = 0u;
            FeelAudio rk0_audio{};
            rk0_audio.on_state_step(base, rk_enter, rules);
            EXPECT_EQ(rk0_audio.last_triggered_count(), 0u);
            EXPECT_TRUE(rk0_audio.is_callout_active());
            EXPECT_EQ(rk0_audio.active_callout_cue(), FighterCalloutCue::CivicRocket);

            GameState rk_prev = rk_enter;
            rk_prev.fighters[0].state_frame = 11u;
            GameState rk_curr = rk_prev;
            rk_curr.fighters[0].state_frame = 12u;
            rk_curr.fighters[0].special_flags = kSpecialFlagSpecialBurst;
            rk_curr.projectiles[0].active = 1u;
            rk_curr.projectiles[0].owner = 0;
            rk_curr.projectiles[0].move_id = kProjMoveIdDroneRocket;
            rk_curr.projectiles[0].flags = make_proj_flags(CharacterId::Civic, 0u);
            FeelAudio rk_audio{};
            rk_audio.on_state_step(rk_prev, rk_curr, rules);
            EXPECT_EQ(rk_audio.last_triggered_count(), 1u);
            EXPECT_EQ(rk_audio.last_triggered_cue(), SoundCue::ThrusterIgnite);

            // PocketVault kProjMoveIdPocketShot spawn does NOT re-trigger "POCK-ET!" callout
            GameState pk_prev = base;
            pk_prev.fighters[0].action_state = ActionState::Attack;
            pk_prev.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
            pk_prev.fighters[0].special_phase = 2u;
            pk_prev.fighters[0].state_frame = 7u;
            pk_prev.fighters[0].weapon_holstered = static_cast<uint8_t>(0x80u | 0u);
            GameState pk_curr = pk_prev;
            pk_curr.fighters[0].state_frame = 8u;
            pk_curr.fighters[0].weapon_holstered = 0u;
            pk_curr.projectiles[0].active = 1u;
            pk_curr.projectiles[0].owner = 0;
            pk_curr.projectiles[0].move_id = kProjMoveIdPocketShot;
            pk_curr.projectiles[0].flags = make_proj_flags(CharacterId::Civic, 0u);
            FeelAudio pk_audio{};
            pk_audio.on_state_step(pk_prev, pk_curr, rules);
            EXPECT_TRUE(!pk_audio.is_callout_active());
            EXPECT_EQ(pk_audio.last_triggered_count(), 1u);
            EXPECT_EQ(pk_audio.last_triggered_cue(), SoundCue::ArcBlaster);
        }

        // Tower Blitz frame-41 overload detonation VFX: silent on whiff (special_aux == 0),
        // centered at trapped victim's pos when special_aux > 0.
        {
            const std::array<uint8_t, kMaxPlayers> cols{3u, 1u, 2u, 0u, 4u, 5u};
            GameState w0 = base;
            w0.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
            w0.fighters[0].action_state = ActionState::Ultimate;
            w0.fighters[0].special_phase = 1u;
            w0.fighters[0].special_aux = 0u;
            w0.fighters[0].state_frame = 40u;
            GameState w1 = w0;
            w1.fighters[0].state_frame = 41u;

            VfxSystem whiff_vfx{};
            whiff_vfx.on_state_step(w0, w1, rules, cols);
            EXPECT_EQ(whiff_vfx.active_ring_count(), static_cast<std::size_t>(0u));
            EXPECT_EQ(whiff_vfx.active_particle_count(), static_cast<std::size_t>(0u));

            GameState h0 = w0;
            h0.fighters[0].special_aux = 2u;  // victim slot index 1 (P2)
            h0.fighters[1].active = 1u;
            h0.fighters[1].pos = Vec2{Fixed32::from_int(5), Fixed32::from_int(1)};
            GameState h1 = h0;
            h1.fighters[0].state_frame = 41u;

            VfxSystem hit_vfx{};
            hit_vfx.on_state_step(h0, h1, rules, cols);
            EXPECT_EQ(hit_vfx.active_ring_count(), static_cast<std::size_t>(2u));
            EXPECT_EQ(hit_vfx.active_particle_count(), static_cast<std::size_t>(14u));
            for (const VfxRing& r : hit_vfx.rings()) {
                if (r.active) {
                    EXPECT_TRUE(std::fabs(r.pos.x - 5.0f) < 0.01f);
                    EXPECT_TRUE(std::fabs(r.pos.y - 2.40f) < 0.01f);
                }
            }
        }
    }
}

EDGECASE_TEST(CivicMoveListTwoColumnFitKoLabelsAndCustomSlotBadges) {
    // 1. Fighter profile metadata & chartreuse accent (#B4F82A)
    const FighterProfileMeta& meta = fighter_profile_meta(CharacterId::Civic);
    EXPECT_EQ(meta.id, CharacterId::Civic);
    EXPECT_EQ(std::string(meta.name), std::string("Civic"));
    EXPECT_EQ(std::string(meta.archetype), std::string("URBAN ARCHITECT"));
    EXPECT_TRUE(meta.blurb != nullptr && meta.blurb[0] != '\0');
    EXPECT_TRUE(std::fabs(meta.accent_rgb[0] - 0.706f) < 0.005f);
    EXPECT_TRUE(std::fabs(meta.accent_rgb[1] - 0.973f) < 0.005f);
    EXPECT_TRUE(std::fabs(meta.accent_rgb[2] - 0.165f) < 0.005f);

    // 2. Ultimate & all 7 Civic projectile sentinels + 4 special MoveIds
    EXPECT_EQ(std::string(ultimate_display_name(CharacterId::Civic)), std::string("Tower Blitz"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdUltimate, CharacterId::Civic)), std::string("Tower Blitz"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdSlingshot, CharacterId::Civic)), std::string("Holo-Slingshot"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdBowlingCore, CharacterId::Civic)), std::string("Gravity Bowling Core"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdDroneRocket, CharacterId::Civic)), std::string("Drone Rocket"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdHoloTreeSeed, CharacterId::Civic)), std::string("Holo-Tree Seed"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdHoloTree, CharacterId::Civic)), std::string("Holo-Tree Sprout"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdHoloTreeFall, CharacterId::Civic)), std::string("Timber! Holo-Tree"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdPocketShot, CharacterId::Civic)), std::string("Pocket Vault"));
    EXPECT_EQ(std::string(move_id_display_name(static_cast<uint16_t>(MoveId::NeutralSpecial), CharacterId::Civic)), std::string("Pocket Vault"));
    EXPECT_EQ(std::string(move_id_display_name(static_cast<uint16_t>(MoveId::SideSpecial), CharacterId::Civic)), std::string("Drone Rocket"));
    EXPECT_EQ(std::string(move_id_display_name(static_cast<uint16_t>(MoveId::UpSpecial), CharacterId::Civic)), std::string("Balloon Lift"));
    EXPECT_EQ(std::string(move_id_display_name(static_cast<uint16_t>(MoveId::DownSpecial), CharacterId::Civic)), std::string("Holo-Tree"));

    // 3. Bespoke Civic Move List entries + 2-column 1280x720 zero-scroll height budget for all 8 fighters
    const ControlsConfig cfg = ControlsConfig::defaults();
    const auto civic_moves = get_fighter_move_list(CharacterId::Civic, cfg, 0u, false);
    auto has_entry = [&](MoveListCategory cat, const char* name, const char* tip_substr = nullptr) -> bool {
        for (const MoveListEntry& e : civic_moves) {
            if (e.category == cat && e.name == name) {
                return (tip_substr == nullptr) || (e.tip.find(tip_substr) != std::string::npos);
            }
        }
        return false;
    };
    EXPECT_TRUE(has_entry(MoveListCategory::Aerials, "Spinning Tool (Nair)"));
    EXPECT_TRUE(has_entry(MoveListCategory::Aerials, "Holo-Slingshot (Fair)"));
    EXPECT_TRUE(has_entry(MoveListCategory::Aerials, "Rear Slingshot (Bair)"));
    EXPECT_TRUE(has_entry(MoveListCategory::Aerials, "Data-Pod Arc (Uair)"));
    EXPECT_TRUE(has_entry(MoveListCategory::Aerials, "Data-Pod Meteor (Dair)"));
    EXPECT_TRUE(has_entry(MoveListCategory::Strongs, "Gravity Bowling Core (F-Strong)", "rolls"));
    EXPECT_TRUE(has_entry(MoveListCategory::Strongs, "Gravity Bowling Core (F-Strong)", "ledges"));
    EXPECT_TRUE(has_entry(MoveListCategory::Strongs, "Skyward Flare (U-Strong)"));
    EXPECT_TRUE(has_entry(MoveListCategory::Strongs, "Excavator Shovel (D-Strong)"));
    EXPECT_TRUE(has_entry(MoveListCategory::Throws, "Holo-Net"));
    EXPECT_TRUE(has_entry(MoveListCategory::Specials, "Pocket Vault", "1.5x"));
    EXPECT_TRUE(has_entry(MoveListCategory::Specials, "Drone Rocket", "ride"));
    EXPECT_TRUE(has_entry(MoveListCategory::Specials, "Balloon Lift", "balloon"));
    EXPECT_TRUE(has_entry(MoveListCategory::Specials, "Holo-Tree", "Timber"));
    EXPECT_TRUE(has_entry(MoveListCategory::Ultimate, "Tower Blitz"));

    // Conservative 1280x720 Move List modal budget (940x600 modal -> 495px table height, 432px column width)
    auto est_lines = [](const std::string& s, float px, float max_w) -> int {
        const float avg_char_w = px * 0.56f;
        const std::size_t chars_per_line = std::max<std::size_t>(1u, static_cast<std::size_t>(max_w / avg_char_w));
        return static_cast<int>((s.size() + chars_per_line - 1u) / chars_per_line);
    };
    constexpr float kMaxTableHeight1280x720 = 495.0f;
    constexpr float kColWidth1280x720 = 432.0f;
    for (std::size_t ci = 0u; ci < kBuiltInCharacterCount; ++ci) {
        const auto cid = static_cast<CharacterId>(ci);
        const auto all = get_fighter_move_list(cid, cfg, 0u, false);
        const MoveListColumnSplit split = split_move_list_two_columns(all);
        float left_h = 18.0f;  // SPECIALS section header
        for (const MoveListEntry& e : split.left_specials_and_ult) {
            if (e.category == MoveListCategory::Ultimate) {
                const int lines = std::max(1, est_lines(e.tip, 12.0f, kColWidth1280x720 - 18.0f));
                left_h += 6.0f + 7.0f + 11.5f + 2.0f + 14.1f + 2.0f + static_cast<float>(lines) * 12.5f + 7.0f;
            } else {
                const int lines = std::max(1, est_lines(e.tip, 12.0f, kColWidth1280x720 - 6.0f));
                left_h += 13.5f + static_cast<float>(lines) * 12.5f + 2.5f;
            }
        }
        float right_h = 18.0f + 5.0f + 18.0f + 5.0f + 18.0f;  // 3 section headers + 2 dummy gaps
        for (const MoveListEntry& e : split.right_normals_strongs_aerials) {
            if (e.category == MoveListCategory::Aerials) {
                const int lines = std::max(1, est_lines(e.tip, 11.7f, kColWidth1280x720 - 6.0f));
                right_h += 13.5f + static_cast<float>(lines) * 12.2f + 2.0f;
            } else {
                right_h += 15.2f;
            }
        }
        EXPECT_TRUE(left_h <= kMaxTableHeight1280x720);
        EXPECT_TRUE(right_h <= kMaxTableHeight1280x720);
    }

    // 4. KO feed sentinel formatting for Civic
    MatchResult mr{};
    mr.player_count = 2u;
    mr.characters = {CharacterId::Civic, CharacterId::Base, CharacterId::Base,
                     CharacterId::Base, CharacterId::Base, CharacterId::Base};
    const std::array<std::string, 6> names = {"P1", "P2", "P3", "P4", "P5", "P6"};
    EXPECT_EQ(
        format_ko_feed_line(KoEvent{1800u, kProjMoveIdHoloTreeFall, 1250u, 0, 1u, 2u, 0u}, mr, names, false),
        std::string("0:30  Civic KO'd Vanguard (Timber! Holo-Tree \xC2\xB7 125%)"));
    EXPECT_EQ(
        format_ko_feed_line(KoEvent{2400u, kProjMoveIdDroneRocket, 980u, 0, 1u, 2u, 0u}, mr, names, false),
        std::string("0:40  Civic KO'd Vanguard (Drone Rocket \xC2\xB7 98%)"));
    EXPECT_EQ(
        format_ko_feed_line(KoEvent{3000u, kProjMoveIdUltimate, 1400u, 0, 1u, 3u, 0u}, mr, names, false),
        std::string("0:50  Civic KO'd Vanguard (Tower Blitz \xC2\xB7 140%)"));
    EXPECT_EQ(
        format_ko_feed_line(KoEvent{3600u, kProjMoveIdBowlingCore, 1120u, 0, 1u, 2u, 0u}, mr, names, false),
        std::string("1:00  Civic KO'd Vanguard (Gravity Bowling Core \xC2\xB7 112%)"));

    // 5. Custom slot badges map Custom1..Custom6 (9..14) to "C1".."C6" (never "C2".."C7")
    for (std::size_t ci = 0u; ci < kBuiltInCharacterCount; ++ci) {
        EXPECT_EQ(format_custom_slot_badge(ci), std::string(""));
    }
    const std::array<const char*, 6> expected_custom_badges = {{"C1", "C2", "C3", "C4", "C5", "C6"}};
    for (std::size_t k = 0u; k < expected_custom_badges.size(); ++k) {
        EXPECT_EQ(
            format_custom_slot_badge(static_cast<std::size_t>(CharacterId::Custom1) + k),
            std::string(expected_custom_badges[k]));
    }
    EXPECT_EQ(format_custom_slot_badge(kCharacterCount), std::string(""));

    // 6. Portrait picker column selection produces balanced 9x1 / 3x3 grids (never orphan row)
    EXPECT_EQ(compute_portrait_picker_columns(597.0f, 62.0f, 4.0f, kBuiltInCharacterCount), 9);
    EXPECT_EQ(compute_portrait_picker_columns(492.0f, 58.0f, 4.0f, kBuiltInCharacterCount), 3);
    EXPECT_EQ(compute_portrait_picker_columns(388.0f, 50.0f, 4.0f, kBuiltInCharacterCount), 3);
    EXPECT_EQ(compute_portrait_picker_columns(428.0f, 58.0f, 4.0f, kBuiltInCharacterCount), 3);
    EXPECT_EQ(compute_portrait_picker_columns(180.0f, 50.0f, 4.0f, kBuiltInCharacterCount), 3);
}

EDGECASE_TEST(FluxoThreeMeshKitsCopiedGearAccentAndTeleportGuard) {
    EXPECT_EQ(TelemetryRenderer::kBuiltInArchetypeCount, static_cast<std::size_t>(11u));
    EXPECT_EQ(TelemetryRenderer::kFighterMeshKitCount, static_cast<std::size_t>(11u));
    EXPECT_EQ(TelemetryRenderer::kPortraitCount, static_cast<std::size_t>(9u));

    const FighterSilhouetteSpec sil_h = fighter_silhouette_for(AnimStyle::FluxHydro);
    const FighterSilhouetteSpec sil_b = fighter_silhouette_for(AnimStyle::FluxBio);
    const FighterSilhouetteSpec sil_p = fighter_silhouette_for(AnimStyle::FluxPyro);
    EXPECT_EQ(sil_h.accessory, HeadAccessory::HydroFins);
    EXPECT_EQ(sil_b.accessory, HeadAccessory::BioPetals);
    EXPECT_EQ(sil_p.accessory, HeadAccessory::PyroHorns);
    EXPECT_TRUE(!sil_h.round_core && !sil_b.round_core && !sil_p.round_core);
    EXPECT_TRUE(sil_h.chest_rz < sil_b.chest_rz && sil_b.chest_rz < sil_p.chest_rz);

    EXPECT_EQ(
        projectile_visual_style_for(CharacterId::Fluxo, AnimStyle::FluxHydro),
        ProjectileVisualStyle::FluxPrism);
    EXPECT_EQ(
        projectile_visual_style_for(CharacterId::Fluxo, AnimStyle::FluxBio),
        ProjectileVisualStyle::FluxPrism);
    EXPECT_EQ(
        projectile_visual_style_for(CharacterId::Fluxo, AnimStyle::FluxPyro),
        ProjectileVisualStyle::FluxPrism);

    auto check_submeshes = [](const std::vector<SculptedSubMesh>& parts) {
        EXPECT_TRUE(!parts.empty());
        std::size_t total_verts = 0u;
        for (const SculptedSubMesh& sm : parts) {
            EXPECT_TRUE(!sm.vertices.empty());
            EXPECT_TRUE((sm.vertices.size() % 3u) == 0u);
            for (const MeshVertex& v : sm.vertices) {
                EXPECT_TRUE(std::isfinite(v.px) && std::isfinite(v.py) && std::isfinite(v.pz));
                EXPECT_TRUE(std::isfinite(v.nx) && std::isfinite(v.ny) && std::isfinite(v.nz));
                const float nlen = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
                EXPECT_TRUE(std::fabs(nlen - 1.0f) < 1e-2f);
            }
            total_verts += sm.vertices.size();
        }
        EXPECT_TRUE(total_verts >= 12u);
    };
    auto has_role = [](const std::vector<SculptedSubMesh>& parts, ArmorMaterialRole r) {
        for (const SculptedSubMesh& sm : parts) {
            if (sm.role == r) {
                return true;
            }
        }
        return false;
    };

    const AnimStyle kFluxStyles[3] = {
        AnimStyle::FluxHydro, AnimStyle::FluxBio, AnimStyle::FluxPyro,
    };
    for (AnimStyle st : kFluxStyles) {
        const ArchetypeMeshKitData kit = build_archetype_mesh_kit(st);
        check_submeshes(kit.head);
        check_submeshes(kit.head_accessory);
        check_submeshes(kit.chest);
        check_submeshes(kit.back_gear);
        check_submeshes(kit.pelvis);
        check_submeshes(kit.pauldron_l);
        check_submeshes(kit.pauldron_r);
        check_submeshes(kit.upper_arm);
        check_submeshes(kit.forearm);
        check_submeshes(kit.hand);
        check_submeshes(kit.thigh);
        check_submeshes(kit.knee_guard);
        check_submeshes(kit.shin);
        check_submeshes(kit.foot);

        EXPECT_TRUE(has_role(kit.chest, ArmorMaterialRole::Shell));
        EXPECT_TRUE(has_role(kit.chest, ArmorMaterialRole::Obsidian));
        EXPECT_TRUE(has_role(kit.chest, ArmorMaterialRole::Emissive));
        EXPECT_TRUE(has_role(kit.head, ArmorMaterialRole::Emissive));
        EXPECT_TRUE(has_role(kit.head_accessory, ArmorMaterialRole::Emissive));
        EXPECT_TRUE(has_role(kit.back_gear, ArmorMaterialRole::Emissive));

        float shin_max_y = -10.0f;
        for (const SculptedSubMesh& sm : kit.shin) {
            for (const MeshVertex& v : sm.vertices) {
                shin_max_y = std::max(shin_max_y, v.py);
            }
        }
        EXPECT_TRUE(shin_max_y >= 0.42f);

        float foot_min_y = 10.0f;
        for (const SculptedSubMesh& sm : kit.foot) {
            for (const MeshVertex& v : sm.vertices) {
                foot_min_y = std::min(foot_min_y, v.py);
            }
        }
        EXPECT_TRUE(foot_min_y >= -0.002f && foot_min_y <= 0.002f);

        const std::vector<SculptedSubMesh> gear_round = build_copied_headgear_meshes(st, true);
        const std::vector<SculptedSubMesh> gear_std = build_copied_headgear_meshes(st, false);
        check_submeshes(gear_round);
        check_submeshes(gear_std);
        EXPECT_TRUE(has_role(gear_round, ArmorMaterialRole::Emissive));
        for (const SculptedSubMesh& sm : gear_round) {
            for (const MeshVertex& v : sm.vertices) {
                EXPECT_TRUE(v.py >= -0.002f);
            }
        }
    }

    // Electric Prism-Azure (#3B82F6) distinct in RGB distance (>= 0.25) from all 8 other built-ins
    const auto flux_col = character_signature_accent(CharacterId::Fluxo);
    EXPECT_TRUE(std::fabs(flux_col[0] - 0.231f) < 0.01f);
    EXPECT_TRUE(std::fabs(flux_col[1] - 0.510f) < 0.01f);
    EXPECT_TRUE(std::fabs(flux_col[2] - 0.965f) < 0.01f);
    const CharacterId others[] = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Blitz, CharacterId::Zephyr,
        CharacterId::Titan, CharacterId::Quake, CharacterId::Esper, CharacterId::Civic,
    };
    for (CharacterId oc : others) {
        const auto c = character_signature_accent(oc);
        const float dr = flux_col[0] - c[0];
        const float dg = flux_col[1] - c[1];
        const float db = flux_col[2] - c[2];
        EXPECT_TRUE(std::sqrt(dr * dr + dg * dg + db * db) >= 0.25f);
    }

    // Pose interpolation teleport guard snaps on Fluxo stance switch without stretching bones
    const SimRules rules = SimRules::defaults();
    FighterState f_prev{};
    f_prev.active = 1u;
    f_prev.character_id = CharacterId::Fluxo;
    f_prev.action_state = ActionState::Attack;
    f_prev.active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
    f_prev.state_frame = 7u;
    f_prev.facing = 1;
    f_prev.grounded = 1u;
    f_prev.weapon_holstered = make_fluxo_state(kFluxoFormHydro, 0u);
    FighterState f_curr = f_prev;
    f_curr.state_frame = 8u;
    f_curr.weapon_holstered = make_fluxo_state(kFluxoFormBio, kFluxoSwapCooldownTicks);

    const RenderSkeletonPose morphed = interpolate_fighter_pose(f_prev, f_curr, rules, 0.5f);
    EXPECT_TRUE(morphed.snapped);

    FighterState f_same = f_prev;
    f_same.state_frame = 8u;
    const RenderSkeletonPose unmorphed = interpolate_fighter_pose(f_prev, f_same, rules, 0.5f);
    EXPECT_TRUE(!unmorphed.snapped);
}

EDGECASE_TEST(FluxoVoiceCalloutsAudioIsolationAndMorphVfx) {
    struct CalloutExpect {
        FighterCalloutCue cue;
        uint8_t raw_id;
        const char* label;
    };
    const CalloutExpect kFluxoCallouts[] = {
        {FighterCalloutCue::FluxoShift, 21u, "PHASE SHIFT!"},
        {FighterCalloutCue::FluxoHydro, 22u, "HY-DRO!"},
        {FighterCalloutCue::FluxoBio, 23u, "BI-O WHIP!"},
        {FighterCalloutCue::FluxoPyro, 24u, "FLARE BLITZ!"},
        {FighterCalloutCue::FluxoUltimate, 25u, "TRI-CORE!"},
    };
    for (const CalloutExpect& ce : kFluxoCallouts) {
        EXPECT_EQ(static_cast<uint8_t>(ce.cue), ce.raw_id);
        EXPECT_EQ(std::string(fighter_callout_label(ce.cue)), std::string(ce.label));
        VoiceSynth vs{};
        vs.trigger_callout(ce.cue);
        EXPECT_TRUE(vs.is_active());
        EXPECT_EQ(vs.active_callout(), ce.cue);
        float peak = 0.0f;
        for (int i = 0; i < 4096; ++i) {
            float l = 0.0f, r = 0.0f;
            vs.render_frame(l, r);
            EXPECT_TRUE(std::isfinite(l) && std::isfinite(r));
            EXPECT_TRUE(l >= -1.0f && l <= 1.0f && r >= -1.0f && r <= 1.0f);
            peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
        }
        EXPECT_TRUE(peak > 0.01f);
    }

    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Fluxo, CharacterId::Base, CharacterId::Zephyr,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const GameState base = init_game_state(1u, 3u, roster, 4u, StageId::Arena, rules);
    const std::array<uint8_t, kMaxPlayers> colors = {0u, 1u, 2u, 3u, 4u, 5u};

    // weapon_holstered form & cooldown changes on Fluxo and Zephyr copying Fluxo NEVER trigger HolsterToggle
    {
        FeelAudio audio{};
        GameState bio = base;
        bio.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, kFluxoSwapCooldownTicks);
        audio.on_state_step(base, bio, rules);
        EXPECT_EQ(audio.last_triggered_count(), 0u);

        GameState cd_tick = bio;
        cd_tick.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, kFluxoSwapCooldownTicks - 1u);
        audio.on_state_step(bio, cd_tick, rules);
        EXPECT_EQ(audio.last_triggered_count(), 0u);

        GameState z_prev = base;
        z_prev.fighters[2].copied_character = static_cast<int8_t>(CharacterId::Fluxo);
        GameState z_curr = z_prev;
        z_curr.fighters[2].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        audio.on_state_step(z_prev, z_curr, rules);
        EXPECT_EQ(audio.last_triggered_count(), 0u);
    }

    // PhaseShift cooldown fizzle (special_phase == 2u) stays silent and spawns zero morph VFX
    {
        FeelAudio audio{};
        VfxSystem vfx{};
        GameState p = base;
        p.fighters[0].action_state = ActionState::Attack;
        p.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        p.fighters[0].state_frame = 0u;
        p.fighters[0].special_phase = 0u;
        GameState c = p;
        c.fighters[0].state_frame = 1u;
        c.fighters[0].special_phase = 2u;
        audio.on_state_step(base, p, rules);
        EXPECT_EQ(audio.last_triggered_count(), 0u);
        EXPECT_TRUE(!audio.is_callout_active());
        audio.on_state_step(p, c, rules);
        EXPECT_EQ(audio.last_triggered_count(), 0u);
        EXPECT_TRUE(!audio.is_callout_active());
        vfx.on_state_step(p, c, rules, colors);
        EXPECT_EQ(vfx.active_ring_count(), 0u);
        EXPECT_EQ(vfx.active_particle_count(), 0u);
    }

    // PhaseShift frame 8 morph emits single clean audio cue + FluxoShift callout + morph VFX rings/particles
    {
        FeelAudio audio{};
        VfxSystem vfx{};
        GameState p = base;
        p.fighters[0].action_state = ActionState::Attack;
        p.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        p.fighters[0].state_frame = 7u;
        p.fighters[0].special_phase = 0u;
        p.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormHydro, 0u);
        GameState c = p;
        c.fighters[0].state_frame = 8u;
        c.fighters[0].special_phase = 1u;
        c.fighters[0].special_flags = kSpecialFlagSpecialBurst;
        c.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, kFluxoSwapCooldownTicks);
        audio.on_state_step(p, c, rules);
        EXPECT_EQ(audio.last_triggered_count(), 1u);
        EXPECT_TRUE(audio.is_callout_active());
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::FluxoShift);
        vfx.on_state_step(p, c, rules, colors);
        EXPECT_TRUE(vfx.active_ring_count() >= 1u);
        EXPECT_TRUE(vfx.active_particle_count() >= 6u);
    }

    // HydroStream release, Bio VineTether, Pyro FlareBlitz, and Tri-Core Convergence callouts (no double triggers!)
    {
        FeelAudio audio{};
        GameState p = base;
        p.fighters[0].action_state = ActionState::Attack;
        p.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        p.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormHydro, 0u);
        GameState c = p;
        c.fighters[0].special_phase = 1u;
        c.fighters[0].special_flags = kSpecialFlagSpecialBurst;
        c.projectiles[0].active = 1u;
        c.projectiles[0].owner = 0;
        c.projectiles[0].move_id = kProjMoveIdHydroStream;
        c.projectiles[0].flags = make_proj_flags(CharacterId::Fluxo, kProjFlagHydroCharged);
        audio.on_state_step(p, c, rules);
        EXPECT_EQ(audio.last_triggered_count(), 1u);
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::FluxoHydro);
    }
    {
        FeelAudio audio{};
        GameState p = base;
        p.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
        GameState c = p;
        c.fighters[0].action_state = ActionState::Attack;
        c.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
        audio.on_state_step(p, c, rules);
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::FluxoBio);
    }
    {
        FeelAudio audio{};
        GameState p = base;
        p.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        GameState c = p;
        c.fighters[0].action_state = ActionState::Attack;
        c.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::SideSpecial);
        audio.on_state_step(p, c, rules);
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::FluxoPyro);
    }
    {
        FeelAudio audio{};
        GameState c = base;
        c.fighters[0].action_state = ActionState::Ultimate;
        audio.on_state_step(base, c, rules);
        EXPECT_EQ(audio.active_callout_cue(), FighterCalloutCue::FluxoUltimate);
    }

    // VineTether ledge snap transitions Attack -> LedgeHang on the burst tick and still emits Bio emerald VFX
    {
        VfxSystem vfx{};
        GameState p = base;
        p.fighters[0].action_state = ActionState::Attack;
        p.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
        p.fighters[0].state_frame = 9u;
        p.fighters[0].special_phase = 0u;
        p.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
        GameState c = p;
        c.fighters[0].action_state = ActionState::LedgeHang;
        c.fighters[0].special_flags = kSpecialFlagSpecialBurst;
        vfx.on_state_step(p, c, rules, colors);
        EXPECT_EQ(vfx.active_ring_count(), 1u);
        EXPECT_EQ(vfx.active_particle_count(), 8u);
        bool found_emerald_ring = false;
        for (const VfxRing& r : vfx.rings()) {
            if (!r.active) continue;
            EXPECT_TRUE(std::fabs(r.color[0] - 0.063f) < 1e-3f);
            EXPECT_TRUE(std::fabs(r.color[1] - 0.725f) < 1e-3f);
            EXPECT_TRUE(std::fabs(r.color[2] - 0.506f) < 1e-3f);
            EXPECT_TRUE(std::fabs(r.end_radius - 1.70f) < 1e-3f);
            found_emerald_ring = true;
        }
        EXPECT_TRUE(found_emerald_ring);
    }
}

EDGECASE_TEST(FluxoNineFighterThreeByThreeGridFitMoveListAndCustomBadges) {
    // 1. Portrait picker columns return strictly 9 (wide) or 3 (compact) for 9 built-ins (never orphan rows)
    EXPECT_EQ(compute_portrait_picker_columns(597.0f, 62.0f, 4.0f, kBuiltInCharacterCount), 9);
    EXPECT_EQ(compute_portrait_picker_columns(567.0f, 62.0f, 4.0f, kBuiltInCharacterCount), 3);
    EXPECT_EQ(compute_portrait_picker_columns(492.0f, 58.0f, 4.0f, kBuiltInCharacterCount), 3);
    EXPECT_EQ(compute_portrait_picker_columns(388.0f, 50.0f, 4.0f, kBuiltInCharacterCount), 3);
    EXPECT_EQ(compute_portrait_picker_columns(120.0f, 50.0f, 4.0f, kBuiltInCharacterCount), 3);
    for (float w = 60.0f; w <= 700.0f; w += 17.0f) {
        const int cols = compute_portrait_picker_columns(w, 58.0f, 4.0f, kBuiltInCharacterCount);
        EXPECT_TRUE(cols == 9 || cols == 3);
    }

    // 2. Portrait picker cell height keeps 3 rows cleanly within 256px (2P) and 268px (3-6P) card heights
    const PortraitPickerCellHeight cell_3_compact = compute_portrait_picker_cell_height(3, true);
    EXPECT_TRUE(std::fabs(cell_3_compact.port_h - 30.0f) < 0.01f);
    EXPECT_TRUE(std::fabs(cell_3_compact.label_h - 13.0f) < 0.01f);
    EXPECT_TRUE(std::fabs(cell_3_compact.gap - 3.0f) < 0.01f);
    const float three_row_compact_h =
        3.0f * (cell_3_compact.port_h + cell_3_compact.label_h) + 2.0f * cell_3_compact.gap;
    EXPECT_TRUE(std::fabs(three_row_compact_h - 135.0f) < 0.01f);
    EXPECT_TRUE(three_row_compact_h <= 268.0f);
    EXPECT_TRUE(268.0f - three_row_compact_h >= 120.0f);

    const PortraitPickerCellHeight cell_3_wide = compute_portrait_picker_cell_height(3, false);
    EXPECT_TRUE(std::fabs(cell_3_wide.port_h - 38.0f) < 0.01f);
    EXPECT_TRUE(std::fabs(cell_3_wide.label_h - 13.0f) < 0.01f);
    EXPECT_TRUE(std::fabs(cell_3_wide.gap - 3.0f) < 0.01f);
    const float three_row_wide_h =
        3.0f * (cell_3_wide.port_h + cell_3_wide.label_h) + 2.0f * cell_3_wide.gap;
    EXPECT_TRUE(std::fabs(three_row_wide_h - 159.0f) < 0.01f);
    EXPECT_TRUE(three_row_wide_h <= 256.0f);
    EXPECT_TRUE(256.0f - three_row_wide_h >= 90.0f);

    const PortraitPickerCellHeight cell_1_compact = compute_portrait_picker_cell_height(1, true);
    EXPECT_TRUE(std::fabs(cell_1_compact.port_h - 44.0f) < 0.01f);
    const PortraitPickerCellHeight cell_1_wide = compute_portrait_picker_cell_height(1, false);
    EXPECT_TRUE(std::fabs(cell_1_wide.port_h - 54.0f) < 0.01f);

    // 3. Custom slot badges map Custom1..Custom6 (9..14) to "C1".."C6" (never "C2".."C7")
    for (std::size_t ci = 0u; ci < kBuiltInCharacterCount; ++ci) {
        EXPECT_EQ(format_custom_slot_badge(ci), std::string(""));
    }
    const std::array<const char*, 6> expected_custom_badges = {{"C1", "C2", "C3", "C4", "C5", "C6"}};
    for (std::size_t k = 0u; k < expected_custom_badges.size(); ++k) {
        EXPECT_EQ(
            format_custom_slot_badge(static_cast<std::size_t>(CharacterId::Custom1) + k),
            std::string(expected_custom_badges[k]));
    }
    EXPECT_EQ(format_custom_slot_badge(kCharacterCount), std::string(""));

    // 4. Fluxo profile metadata & Electric Prism-Azure accent (#3B82F6)
    const FighterProfileMeta& meta = fighter_profile_meta(CharacterId::Fluxo);
    EXPECT_EQ(meta.id, CharacterId::Fluxo);
    EXPECT_EQ(std::string(meta.name), std::string("Fluxo"));
    EXPECT_EQ(std::string(meta.archetype), std::string("PRISM EXO-SHIFTER"));
    EXPECT_TRUE(meta.blurb != nullptr && meta.blurb[0] != '\0');
    EXPECT_TRUE(std::fabs(meta.accent_rgb[0] - 0.231f) < 0.005f);
    EXPECT_TRUE(std::fabs(meta.accent_rgb[1] - 0.510f) < 0.005f);
    EXPECT_TRUE(std::fabs(meta.accent_rgb[2] - 0.965f) < 0.005f);

    // 5. Ultimate, all 9 Fluxo sentinels (0x8010..0x8018), and all 4 special MoveIds
    EXPECT_EQ(std::string(ultimate_display_name(CharacterId::Fluxo)), std::string("Tri-Core Convergence"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdUltimate, CharacterId::Fluxo)), std::string("Tri-Core Convergence"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdHydroStream, CharacterId::Fluxo)), std::string("Hydro Stream"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdBioDisc, CharacterId::Fluxo)), std::string("Bio Razor Disc"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdSolarBurst, CharacterId::Fluxo)), std::string("Solar Burst"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdPyroFlame, CharacterId::Fluxo)), std::string("Pyro Flame"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdHydroSlide, CharacterId::Fluxo)), std::string("Hydro Slide"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdHydroSpiral, CharacterId::Fluxo)), std::string("Hydro Spiral"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdVineTether, CharacterId::Fluxo)), std::string("Vine Tether"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdFlareBlitz, CharacterId::Fluxo)), std::string("Flare Blitz"));
    EXPECT_EQ(std::string(move_id_display_name(kProjMoveIdPyroAscent, CharacterId::Fluxo)), std::string("Pyro Ascent"));
    EXPECT_EQ(std::string(move_id_display_name(static_cast<uint16_t>(MoveId::NeutralSpecial), CharacterId::Fluxo)), std::string("Tri-Elemental Burst"));
    EXPECT_EQ(std::string(move_id_display_name(static_cast<uint16_t>(MoveId::SideSpecial), CharacterId::Fluxo)), std::string("Stance Rush / Disc"));
    EXPECT_EQ(std::string(move_id_display_name(static_cast<uint16_t>(MoveId::UpSpecial), CharacterId::Fluxo)), std::string("Stance Recovery"));
    EXPECT_EQ(std::string(move_id_display_name(static_cast<uint16_t>(MoveId::DownSpecial), CharacterId::Fluxo)), std::string("Phase Shift"));

    // 6. KO feed formatting for Fluxo sentinels
    MatchResult mr{};
    mr.player_count = 2u;
    mr.characters = {CharacterId::Fluxo, CharacterId::Base, CharacterId::Base,
                     CharacterId::Base, CharacterId::Base, CharacterId::Base};
    const std::array<std::string, 6> names = {"P1", "P2", "P3", "P4", "P5", "P6"};
    EXPECT_EQ(
        format_ko_feed_line(KoEvent{1800u, kProjMoveIdHydroStream, 1100u, 0, 1u, 2u, 0u}, mr, names, false),
        std::string("0:30  Fluxo KO'd Vanguard (Hydro Stream \xC2\xB7 110%)"));
    EXPECT_EQ(
        format_ko_feed_line(KoEvent{2400u, kProjMoveIdVineTether, 1280u, 0, 1u, 2u, 0u}, mr, names, false),
        std::string("0:40  Fluxo KO'd Vanguard (Vine Tether \xC2\xB7 128%)"));
    EXPECT_EQ(
        format_ko_feed_line(KoEvent{3000u, kProjMoveIdFlareBlitz, 1020u, 0, 1u, 2u, 0u}, mr, names, false),
        std::string("0:50  Fluxo KO'd Vanguard (Flare Blitz \xC2\xB7 102%)"));
    EXPECT_EQ(
        format_ko_feed_line(KoEvent{3600u, kProjMoveIdPyroAscent, 1340u, 0, 1u, 3u, 0u}, mr, names, false),
        std::string("1:00  Fluxo KO'd Vanguard (Pyro Ascent \xC2\xB7 134%)"));
    EXPECT_EQ(
        format_ko_feed_line(KoEvent{4200u, kProjMoveIdUltimate, 1450u, 0, 1u, 3u, 0u}, mr, names, false),
        std::string("1:10  Fluxo KO'd Vanguard (Tri-Core Convergence \xC2\xB7 145%)"));

    // 7. Fluxo 2-column Move List content + 1280x720 zero-scroll vertical fit
    const ControlsConfig cfg = ControlsConfig::defaults();
    const auto all = get_fighter_move_list(CharacterId::Fluxo, cfg, 0u, false);
    auto has_entry = [&](MoveListCategory cat, const char* name_substr, const char* tip_substr = nullptr) -> bool {
        for (const MoveListEntry& e : all) {
            if (e.category == cat && e.name.find(name_substr) != std::string::npos) {
                return (tip_substr == nullptr) || (e.tip.find(tip_substr) != std::string::npos);
            }
        }
        return false;
    };
    EXPECT_TRUE(has_entry(MoveListCategory::Specials, "Hydro Stance", "Hydro Stream"));
    EXPECT_TRUE(has_entry(MoveListCategory::Specials, "Bio Stance", "Bio Razor Disc"));
    EXPECT_TRUE(has_entry(MoveListCategory::Specials, "Pyro Stance", "Flare Blitz"));
    EXPECT_TRUE(has_entry(MoveListCategory::Specials, "Phase Shift", "KO"));
    EXPECT_TRUE(has_entry(MoveListCategory::Ultimate, "Tri-Core Convergence"));

    const MoveListColumnSplit split = split_move_list_two_columns(all);
    EXPECT_TRUE(split.left_specials_and_ult.size() >= 5u && split.left_specials_and_ult.size() <= 7u);
    auto est_lines = [](const std::string& s, float px, float max_w) -> int {
        const float avg_char_w = px * 0.56f;
        const std::size_t chars_per_line = std::max<std::size_t>(1u, static_cast<std::size_t>(max_w / avg_char_w));
        return static_cast<int>((s.size() + chars_per_line - 1u) / chars_per_line);
    };
    constexpr float kMaxTableHeight1280x720 = 495.0f;
    constexpr float kColWidth1280x720 = 432.0f;
    float left_h = 18.0f;
    for (const MoveListEntry& e : split.left_specials_and_ult) {
        if (e.category == MoveListCategory::Ultimate) {
            const int lines = std::max(1, est_lines(e.tip, 12.0f, kColWidth1280x720 - 18.0f));
            left_h += 6.0f + 7.0f + 11.5f + 2.0f + 14.1f + 2.0f + static_cast<float>(lines) * 12.5f + 7.0f;
        } else {
            const int lines = std::max(1, est_lines(e.tip, 12.0f, kColWidth1280x720 - 6.0f));
            left_h += 13.5f + static_cast<float>(lines) * 12.5f + 2.5f;
        }
    }
    float right_h = 18.0f + 5.0f + 18.0f + 5.0f + 18.0f;
    for (const MoveListEntry& e : split.right_normals_strongs_aerials) {
        if (e.category == MoveListCategory::Aerials) {
            const int lines = std::max(1, est_lines(e.tip, 11.7f, kColWidth1280x720 - 6.0f));
            right_h += 13.5f + static_cast<float>(lines) * 12.2f + 2.0f;
        } else {
            right_h += 15.2f;
        }
    }
    EXPECT_TRUE(left_h <= kMaxTableHeight1280x720);
    EXPECT_TRUE(right_h <= kMaxTableHeight1280x720);
}

int main() {
    return edgecase::test::run_all();
}
