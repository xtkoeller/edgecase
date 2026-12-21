#include "app/audio.hpp"
#include "app/camera.hpp"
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

int main() {
    return edgecase::test::run_all();
}
