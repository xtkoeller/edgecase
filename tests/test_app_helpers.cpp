#include "app/audio.hpp"
#include "app/camera.hpp"
#include "app/input_driver.hpp"
#include "app/renderer.hpp"
#include "sim/fixed.hpp"
#include "sim/rules.hpp"
#include "sim/sim.hpp"
#include "sim/stage.hpp"
#include "sim/state.hpp"
#include "tests/test_harness.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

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

EDGECASE_TEST(test_smash_camera_framing_clamping_and_zero_viewport) {
    const SimRules rules = SimRules::defaults();
    const StageDef& stage = rules.stage(StageId::Arena);
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    GameState close_s = init_game_state(1u, 2u, roster, 0u, rules);
    close_s.fighters[0].pos = Vec2{Fixed32::from_int(-1), Fixed32::zero()};
    close_s.fighters[1].pos = Vec2{Fixed32::from_int(1), Fixed32::zero()};

    SmashCamera cam_close{};
    for (int i = 0; i < 60; ++i) {
        cam_close.update(close_s, stage, 1.0f / 60.0f);
    }

    GameState wide_s = close_s;
    wide_s.fighters[0].pos = Vec2{Fixed32::from_int(-14), Fixed32::zero()};
    wide_s.fighters[1].pos = Vec2{Fixed32::from_int(14), Fixed32::from_int(8)};

    SmashCamera cam_wide{};
    for (int i = 0; i < 60; ++i) {
        cam_wide.update(wide_s, stage, 1.0f / 60.0f);
    }

    EXPECT_TRUE(cam_wide.eye().z > cam_close.eye().z + 4.0f);
    EXPECT_TRUE(cam_close.eye().z >= 14.0f && cam_close.eye().z <= 44.0f);
    EXPECT_TRUE(cam_wide.eye().z >= 14.0f && cam_wide.eye().z <= 44.0f);

    // Extreme off-screen positions stay clamped inside z <= 44.0f
    GameState extreme_s = close_s;
    extreme_s.fighters[0].pos = Vec2{Fixed32::from_int(-31), Fixed32::from_int(-17)};
    extreme_s.fighters[1].pos = Vec2{Fixed32::from_int(31), Fixed32::from_int(27)};
    SmashCamera cam_ext{};
    for (int i = 0; i < 60; ++i) {
        cam_ext.update(extreme_s, stage, 1.0f / 60.0f);
    }
    EXPECT_TRUE(cam_ext.eye().z >= 14.0f && cam_ext.eye().z <= 44.0f);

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
}

int main() {
    return edgecase::test::run_all();
}
